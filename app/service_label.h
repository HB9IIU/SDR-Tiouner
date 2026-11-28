#pragma once
#include "dect2/ts.h"
#include <algorithm>
#include <cctype>
#include <regex>
#include <string>

inline const dect2::TsService* stationService(const dect2::TsSnapshot& transport) {
    const dect2::TsService *video = nullptr, *named = nullptr;
    size_t videos = 0, names = 0;
    for (const auto& service : transport.services) {
        if (service.havePmt && std::any_of(service.streams.begin(), service.streams.end(),
                [](const dect2::TsStream& stream) { return stream.kind == "video"; })) {
            if (!video) video = &service;
            ++videos;
        }
        if (service.haveSdt && !service.name.empty()) { named = &service; ++names; }
    }
    if (video && !video->name.empty()) return video;
    // Single-program DATV encoders can use different SDT and PAT/PMT service ids.
    return videos == 1 && names == 1 ? named : video;
}

// The picture and sound codecs of the station, e.g. "H.265 \xC2\xB7 AAC". Empty until the stream has announced them.
inline std::string stationCodecs(const dect2::TsSnapshot& transport) {
    const auto* station = stationService(transport);
    auto first = [&](const char* kind) -> std::string {
        if (station) for (const auto& stream : station->streams) if (stream.kind == kind) return stream.codec;
        // the station's name can come from a service without streams (see above)
        for (const auto& service : transport.services) for (const auto& stream : service.streams) if (stream.kind == kind) return stream.codec;
        return {};
    };
    std::string video = first("video"), audio = first("audio");
    if (video == "HEVC") video = "H.265";
    if (audio == "MPEG-1 audio") audio = "MPEG audio";
    if (video.empty() || audio.empty()) return video + audio;
    return video + " \xC2\xB7 " + audio;
}

inline std::string recordingCallsign(const dect2::TsSnapshot& transport) {
    const auto* service = stationService(transport);
    if (!service) return {};
    std::string name = service->name;
    for (char& c : name) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    static const std::regex callsign(R"(\b([A-Z0-9]{1,3}[0-9][A-Z]{1,4}(?:/[A-Z0-9]+)?)\b)");
    std::smatch match;
    if (!std::regex_search(name, match, callsign)) return {};
    name = match[1].str();
    std::replace(name.begin(), name.end(), '/', '_');
    return name;
}
