#include "../app/gain_optimise.h"
#include "../app/mirror_detect.h"
#include "../app/band_follow.h"
#include <cstdio>
#define CHECK(c) do { if(!(c)){fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#c);return 1;} }while(0)
static std::vector<uint16_t> frame() {
    std::vector<uint16_t> bins(9001,10000);
    for(int i=850;i<=1150;++i)bins[i]=23000; // beacon is recognised as 1500 kS/s
    for(int i=5750;i<=6250;++i)bins[i]=22000; // 10496.5 MHz, about 500 kS/s, 92% of the beacon's plateau
    return bins;
}
static size_t enabledChannels(dect2::MultiReceiver& rx) {
    size_t n=0;for(const auto& ch:rx.channels())if(ch.config.enabled)++n;return n;
}
int main() {
    CHECK(detectAutoCarriers({}).empty());
    CHECK(detectAutoCarriers(std::vector<uint16_t>(9001,10000)).empty());
    auto carriers=detectAutoCarriers(frame());CHECK(carriers.size()==2);
    CHECK(carriers[0].mhz==10491.5&&carriers[0].rate==1500000);
    CHECK(std::abs(carriers[1].mhz-10496.5)<.003&&carriers[1].rate==500000);

    // The real BATC frame (922 bins) has a floor that tilts upward by about 4000 counts across the band: plain noise must
    // not become stations, and a real narrow carrier on the tilted floor must still be found.
    {
        std::vector<uint16_t> tilted(922);
        for(size_t i=0;i<tilted.size();++i)tilted[i]=(uint16_t)(9700+4000.0*i/921+((i*37)%11)*60-300);
        CHECK(detectAutoCarriers(tilted).empty());
        auto withSignal=tilted;for(int i=714;i<=760;++i)withSignal[i]=(uint16_t)(withSignal[i]+15000);   // about 10497.7 MHz, ~330 kS/s
        auto found=detectAutoCarriers(withSignal);
        CHECK(found.size()==1&&std::abs(found[0].mhz-10497.7)<.05&&found[0].rate>=250000&&found[0].rate<=500000);
    }
    // A station on the high side of the tilted floor that looks about 84% as tall as the beacon on the chart must
    // reach 80% of the beacon: strength is judged on the same footing as the chart, not above the local floor.
    {
        std::vector<uint16_t> band(922);
        for(size_t i=0;i<band.size();++i)band[i]=(uint16_t)(9700+4000.0*i/921);
        for(int i=25;i<=179;++i)band[i]=39000;      // the beacon, 10491.5 MHz, 1.5 MS/s
        for(int i=826;i<=872;++i)band[i]=34000;     // about 10498.8 MHz, ~330 kS/s
        double beacon=0,station=0;
        for(auto c:detectAutoCarriers(band)){if(c.mhz==10491.5)beacon=c.strength;else if(std::abs(c.mhz-10498.8)<.1)station=c.strength;}
        CHECK(beacon>0&&station>0&&station>=.8*beacon&&station<beacon);
    }
    // The receiver page: the beacon and every station above it that is strong enough, in order of frequency, whatever the window covers.
    {
        auto band=frame();                                   // the beacon and a station at 10496.5 MHz
        for(int i=3000;i<=3100;++i)band[i]=21000;            // ~10493.55 MHz
        for(int i=4200;i<=4300;++i)band[i]=16000;            // ~10494.75 MHz, only 46% of the beacon: not worth decoding
        const auto on=stationsOnAir(band);
        CHECK(on.size()==3);
        CHECK(on[0].mhz==10491.5&&std::abs(on[1].mhz-10493.55)<.05&&std::abs(on[2].mhz-10496.5)<.05);
        auto noBeacon=band;for(int i=850;i<=1150;++i)noBeacon[i]=10000;
        CHECK(stationsOnAir(noBeacon).empty());              // without the beacon there is no reference
        CHECK(stationsOnAir({}).empty());

        dect2::MultiConfig narrowWindow;narrowWindow.centerIfHz=746.5e6;narrowWindow.sampleRate=2.56e6;narrowWindow.maxChannels=3;
        dect2::MultiReceiver rx2(narrowWindow);CHECK(rx2.create({10496.5,500000,0,false}));
        std::string why;CHECK(rx2.startDemo(why));
        BandFollower follower;
        follower.tick(rx2,band,1);follower.tick(rx2,band,2);CHECK(enabledChannels(rx2)==0);   // seen twice: not believed yet
        follower.tick(rx2,band,3);CHECK(enabledChannels(rx2)==3);                              // all three, two of them outside the window
        auto gone=band;for(int i=3000;i<=3100;++i)gone[i]=10000;
        follower.tick(rx2,gone,4);follower.tick(rx2,gone,17);CHECK(enabledChannels(rx2)==3);  // missing for less than 15 s
        follower.tick(rx2,{},40);CHECK(enabledChannels(rx2)==3);                              // no BATC spectrum: nothing changes
        follower.tick(rx2,gone,56);CHECK(enabledChannels(rx2)==2);                            // gone for 15 s: released
        CHECK(stationsOnAir(gone,.4).size()==3);                                               // a lower decode level takes the weak one too
        follower.reset();follower.setRatio(rx2,gone,.4);
        follower.tick(rx2,gone,60);follower.tick(rx2,gone,61);follower.tick(rx2,gone,62);CHECK(enabledChannels(rx2)==3);
        follower.setRatio(rx2,gone,.6);CHECK(enabledChannels(rx2)==2);                         // raised: what is below it goes at once
        follower.reset();
        follower.ignore(rx2,10496.5,true,70);CHECK(enabledChannels(rx2)==1);                  // unticked: released
        follower.tick(rx2,gone,71);follower.tick(rx2,gone,72);follower.tick(rx2,gone,73);CHECK(enabledChannels(rx2)==1);   // and not taken again
        follower.ignore(rx2,10496.5,false,74);follower.tick(rx2,gone,75);CHECK(enabledChannels(rx2)==2);   // ticked again
        follower.ignore(rx2,10496.5,true,76);
        auto quiet=gone;for(int i=0;i<(int)quiet.size();++i)if(std::abs(10490.5+i*9.0/(quiet.size()-1)-10496.5)<.4)quiet[i]=10000;
        follower.tick(rx2,quiet,77);follower.tick(rx2,quiet,95);CHECK(follower.ignoredJson()=="[]");   // the transmission ended: forgotten
        rx2.stop();
    }
    // Optimise gain: the lowest gain that is practically as good as the best one.
    {
        auto run = [](double (*mer)(double), bool beacon) {
            GainOptimiser o; o.start(0, 0, 100);
            for (double t = 0; o.active() && t < 100; t += .25) o.update(t, beacon, mer(o.gain()), false);
            return o;
        };
        auto curve = [](double g) { return g < 62 ? 8.5 - (62 - g) * .15 : g > 78 ? 8.5 - (g - 78) * .2 : 8.5; };   // rises, flat, overloads
        const auto good = run(curve, true);
        CHECK(!good.active() && good.ok() && good.chosenGain() == 62);
        const auto none = run(curve, false);
        CHECK(!none.active() && !none.ok());
    }
    // A mirrored spectrum: the beacon is found on the other side of the centre.
    {
        std::vector<float> flat(4096, -70.f), there = flat;
        for (int i = 0; i < 4096; ++i) { const double mhz = (i / 4095.0 - .5) * 10; if (std::abs(mhz + 3.5) < .8) there[i] = -62; }   // beacon at -3.5 MHz
        CHECK(beaconSide(there, 10e6, -3.5e6) == 1);
        CHECK(beaconSide(there, 10e6, 3.5e6) == -1);
        CHECK(beaconSide(flat, 10e6, -3.5e6) == 0);
        CHECK(beaconSide(there, 10e6, 0) == 0);          // at the centre the two sides are the same
        CHECK(beaconSide(there, 2.56e6, -3.5e6) == 0);   // outside the capture
    }
    puts("PASS: carrier detection, band following, decode level, ignored stations, gain optimisation");
}
