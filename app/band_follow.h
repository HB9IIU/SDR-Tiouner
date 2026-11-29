#pragma once
#include "auto_monitor.h"

// The receiver page mirrors the band: a channel on the beacon and one on every transmission the BATC spectrum shows, whatever the radio
// window covers (a channel outside it waits until the window reaches it). A channel whose transmission has stopped is released.
// Called only by the receiver control loop, like the Auto Monitor.
class BandFollower {
    struct Track { double mhz = 0, lastSeen = 0; };
    std::map<unsigned, Track> tracks;                  // the running channels, by id
    std::vector<std::pair<double, int>> seen;          // (MHz, how many looks in a row) of the transmissions
    double nextTick = 0;
    static bool locked(const dect2::ChannelStatus& ch) { return ch.telemetry.tsLock && ch.packetAgeSeconds >= 0 && ch.packetAgeSeconds < 3; }
public:
    static constexpr double kGoneSeconds = 15;         // how long a transmission may be missing before its channel goes
    static constexpr int kLooksToBelieve = 3;          // one look a second: noise does not become a channel

    double ratio = kMinBeaconRatio;                    // the decode level, as a part of the beacon's height
    void reset() { tracks.clear(); seen.clear(); nextTick = 0; }

    // The user moved the decode level: the channels whose transmission is now below it are released at once, locked or not.
    void setRatio(dect2::MultiReceiver& receiver, const std::vector<uint16_t>& fft, double value) {
        ratio = value;
        const auto all = stationsOnAir(fft, 0);
        double beacon = 0;
        for (const auto& s : all) if (std::abs(s.mhz - kBeaconMhz) < .01) beacon = s.strength;
        if (beacon <= 0) return;
        for (const auto& ch : receiver.channels()) {
            if (!ch.config.enabled || std::abs(ch.config.satelliteMhz - kBeaconMhz) < .3) continue;
            for (const auto& s : all) {
                if (std::abs(s.mhz - ch.config.satelliteMhz) >= std::max(.025, ch.config.symbolRate / 2e6) || s.strength >= ratio * beacon) continue;
                auto off = ch.config; off.enabled = false; std::string error;
                receiver.configure(ch.id, off, error);
                tracks.erase(ch.id);
                break;
            }
        }
    }

    void tick(dect2::MultiReceiver& receiver, const std::vector<uint16_t>& fft, double now) {
        if (now < nextTick) return;
        nextTick = now + 1;
        if (!receiver.running()) { reset(); return; }
        const auto stations = stationsOnAir(fft, ratio);
        // Without the BATC spectrum, or without the beacon in it as the reference, nothing is added and nothing is taken away.
        if (stations.empty()) { for (auto& t : tracks) t.second.lastSeen = now; seen.clear(); return; }

        std::vector<std::pair<double, int>> looks;
        for (const auto& s : stations) {
            int count = 1;
            for (const auto& previous : seen) if (std::abs(s.mhz - previous.first) < .025) count = std::min(kLooksToBelieve, previous.second + 1);
            looks.push_back({s.mhz, count});
        }
        seen = looks;

        for (const auto& ch : receiver.channels()) {
            if (!ch.config.enabled) { tracks.erase(ch.id); continue; }
            auto& track = tracks[ch.id];
            if (std::abs(track.mhz - ch.config.satelliteMhz) > .001) track = {ch.config.satelliteMhz, now};   // new here, or retuned
            bool there = locked(ch) || std::abs(ch.config.satelliteMhz - kBeaconMhz) < .3;
            for (const auto& s : stations)
                if (std::abs(s.mhz - ch.config.satelliteMhz) < std::max(.025, ch.config.symbolRate / 2e6)) there = true;
            if (there) { track.lastSeen = now; continue; }
            if (now - track.lastSeen < kGoneSeconds) continue;
            auto off = ch.config; off.enabled = false; std::string error;
            receiver.configure(ch.id, off, error);
            tracks.erase(ch.id);
        }

        for (size_t i = 0; i < stations.size(); ++i) {   // in order of frequency
            const auto& s = stations[i];
            if (looks[i].second < kLooksToBelieve) continue;
            unsigned free = 0;
            bool received = false;
            for (const auto& ch : receiver.channels()) {
                if (!ch.config.enabled) { if (!free) free = ch.id; continue; }
                if (std::abs(s.mhz - ch.config.satelliteMhz) < std::max(.04, (s.rate + ch.config.symbolRate) * .35 / 1e6)) received = true;
            }
            if (received) continue;
            if (!free) free = receiver.create({kBeaconMhz, kBeaconRate, 0, false});
            if (!free) break;                            // all channels are in use
            std::string error;
            receiver.configure(free, {s.mhz, s.rate, 0, true}, error, true);   // true: also outside the radio window
        }
    }
};
