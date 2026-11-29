#pragma once
#include "dect2/multi_receiver.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <map>
#include <sstream>

// Called only by the receiver control loop. No browser connection owns this state.
struct AutoCandidate { double mhz, rate, strength; };
// floorOut: the common noise floor the strengths are counted from
inline std::vector<AutoCandidate> detectAutoCarriers(const std::vector<uint16_t>& fft, double* floorOut = nullptr) {
    if (fft.size() < 32) return {};
    std::vector<double> smooth(fft.size());
    for (size_t i=0;i<fft.size();++i) {
        double sum=0; int count=0;
        for (int k=-3;k<=3;++k) { auto j=(int)i+k; if(j>=0&&j<(int)fft.size()) {sum+=fft[j];++count;} }
        smooth[i]=sum/count;
    }
    // The noise floor is a smooth curve fitted to the quiet bins: the real band floor tilts by several thousand counts
    // across 9 MHz, so one fixed threshold would see stations in plain noise on the high side. Signals and the cliffs at
    // the band edges are rejected from the fit and iterated away.
    const size_t count=smooth.size();
    const double step=9.0/(count-1);
    std::vector<double> floorAt(count);
    {
        auto sorted=smooth; std::sort(sorted.begin(),sorted.end());
        double c[3]={sorted[count/2],0,0};   // quadratic in x=0..1; start flat at the median
        std::vector<char> keep(count,0);
        for(size_t i=0;i<count;++i)keep[i]=smooth[i]<=c[0]?1:0;
        for(int pass=0;pass<5;++pass) {
            double m[3][4]={};   // normal equations
            size_t used=0;
            for(size_t i=0;i<count;++i) {
                if(!keep[i])continue;
                ++used;
                const double x=(double)i/(count-1),p[3]={1,x,x*x};
                for(int r=0;r<3;++r){for(int k=0;k<3;++k)m[r][k]+=p[r]*p[k];m[r][3]+=p[r]*smooth[i];}
            }
            if(used<16)break;
            // Gauss elimination with partial pivoting
            bool ok=true;
            for(int col=0;col<3&&ok;++col) {
                int piv=col;for(int r=col+1;r<3;++r)if(std::abs(m[r][col])>std::abs(m[piv][col]))piv=r;
                if(std::abs(m[piv][col])<1e-12){ok=false;break;}
                for(int k=0;k<4;++k)std::swap(m[col][k],m[piv][k]);
                for(int r=0;r<3;++r){if(r==col)continue;const double f=m[r][col]/m[col][col];for(int k=col;k<4;++k)m[r][k]-=f*m[col][k];}
            }
            if(!ok)break;
            for(int r=0;r<3;++r)c[r]=m[r][3]/m[r][r];
            for(size_t i=0;i<count;++i) {
                const double x=(double)i/(count-1),fit=c[0]+c[1]*x+c[2]*x*x,residual=smooth[i]-fit;
                keep[i]=residual<1000&&residual>-1500?1:0;   // neither a signal nor an edge cliff
            }
        }
        for(size_t i=0;i<count;++i){const double x=(double)i/(count-1);floorAt[i]=c[0]+c[1]*x+c[2]*x*x;}
    }
    // Strength is measured above one common floor, so a station on the high side of the tilted band is not made to look
    // weaker than the plateau drawn on the chart. (Detection itself still uses the local floor.)
    double commonFloor;
    {
        auto levels=floorAt;auto nth=levels.begin()+levels.size()/10;
        std::nth_element(levels.begin(),nth,levels.end());commonFloor=*nth;
    }
    if(floorOut)*floorOut=commonFloor;
    const double rates[]={25000,33000,50000,66000,125000,250000,333000,500000,1000000,1500000,2000000};
    std::vector<AutoCandidate> result;
    for(size_t i=0;i<smooth.size();) {
        if(smooth[i]<floorAt[i]+2000) {++i;continue;}
        size_t begin=i,peak=i;
        while(i<smooth.size()&&smooth[i]>=floorAt[i]+2000) {if(smooth[i]>smooth[peak])peak=i;++i;}
        if(begin==0||i==smooth.size()||i-begin<3) continue;
        const double noise=floorAt[peak], half=noise+(smooth[peak]-noise)*.5; size_t l=peak,r=peak;
        while(l>begin&&smooth[l-1]>half)--l;
        while(r+1<i&&smooth[r+1]>half)++r;
        double mhz=10490.5+(l+r)*.5*step, measured=(r-l+1)*step*1e6;
        if(measured<18000||measured>2800000)continue;
        double rate=rates[0]; for(double v:rates)if(std::abs(std::log(v/measured))<std::abs(std::log(rate/measured)))rate=v;
        if(std::abs(mhz-10491.5)<.3) {mhz=10491.5;rate=1500000;}
        result.push_back({mhz,rate,smooth[peak]-commonFloor});
    }
    std::sort(result.begin(),result.end(),[](auto a,auto b){return a.strength>b.strength;});
    return result;
}
// Which transmissions the BATC spectrum shows. The rules for a station worth decoding: from 10492 MHz (above the
// beacon), the centre inside the BATC frame (its last bins are a roll-off), a plateau of at least 60% of the beacon's.
inline constexpr double kBeaconMhz = 10491.5, kBeaconRate = 1500000, kScanFromMhz = 10492.0, kScanToMhz = 10499.4, kMinBeaconRatio = .6;

// The transmissions in one BATC frame for the receiver page: the beacon and the stations above it, in order of frequency. Empty without
// the beacon in the frame, which is the reference.
// ratio: how much of the beacon's height a station needs (the decode level the user may move)
inline std::vector<AutoCandidate> stationsOnAir(const std::vector<uint16_t>& fft, double ratio = kMinBeaconRatio) {
    const auto found = detectAutoCarriers(fft);
    double beacon = 0;
    for (const auto& c : found) if (std::abs(c.mhz - kBeaconMhz) < .01 && c.rate == kBeaconRate) beacon = c.strength;
    std::vector<AutoCandidate> stations;
    if (beacon <= 0) return stations;
    stations.push_back({kBeaconMhz, kBeaconRate, beacon});
    for (const auto& c : found)
        if (c.mhz >= kScanFromMhz && c.mhz <= kScanToMhz && c.strength >= ratio * beacon) stations.push_back(c);
    std::sort(stations.begin(), stations.end(), [](const AutoCandidate& a, const AutoCandidate& b) { return a.mhz < b.mhz; });
    return stations;
}

// The level, in BATC frame units, that a station must reach to get a channel; 0 without the beacon. For the line on the page.
inline double stationThreshold(const std::vector<uint16_t>& fft, double ratio, double* floorOut) {
    double floor = 0;
    const auto found = detectAutoCarriers(fft, &floor);
    if (floorOut) *floorOut = floor;
    for (const auto& c : found)
        if (std::abs(c.mhz - kBeaconMhz) < .01 && c.rate == kBeaconRate) return floor + ratio * c.strength;
    return 0;
}
