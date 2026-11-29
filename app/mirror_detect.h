#pragma once
#include <algorithm>
#include <cmath>
#include <vector>

// Some radios (HackRF clones) deliver a mirrored spectrum: I and Q the other way round. The QO-100 beacon, 1.5 MS/s and always on, gives
// it away: it is then found mirrored about the centre of the capture instead of at its place.
// dbfs: the capture's spectrum, centre in the middle; offsetHz: where the beacon belongs, from the centre.
// +1: the beacon is at its place, -1: it is at the mirrored place, 0: cannot tell.
inline int beaconSide(const std::vector<float>& dbfs, double rateHz, double offsetHz) {
    constexpr double kHalfHz = 600e3;     // the flat middle of the beacon
    if (dbfs.size() < 64 || rateHz <= 0 || std::fabs(offsetHz) < 700e3 || std::fabs(offsetHz) + kHalfHz > rateHz / 2) return 0;
    auto mean = [&](double centre) {
        const size_t from = (size_t)(((centre - kHalfHz) / rateHz + .5) * (dbfs.size() - 1));
        const size_t to = (size_t)(((centre + kHalfHz) / rateHz + .5) * (dbfs.size() - 1));
        double sum = 0;
        for (size_t i = from; i <= to; ++i) sum += dbfs[i];
        return sum / (to - from + 1);
    };
    auto sorted = dbfs;
    std::nth_element(sorted.begin(), sorted.begin() + sorted.size() * 3 / 10, sorted.end());
    const double noise = sorted[sorted.size() * 3 / 10];
    const double here = mean(offsetHz) - noise, there = mean(-offsetHz) - noise;
    // the two sides are compared with each other: that holds however the noise of the spectrum is distributed
    if (here >= 3 && here - there >= 3) return 1;
    if (there >= 3 && there - here >= 3) return -1;
    return 0;
}
