#include "version.h"
#include "multi_web.h"
#include "heard_log.h"
#include "service_label.h"
#include "auto_monitor.h"
#include "band_follow.h"
#include "gain_optimise.h"
#include "mirror_detect.h"
#include "multi_udp.h"
#include "multi_record.h"
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#endif
#include "update_check.h"
#include "multi_load.h"
#include "browser_stream.h"
#include "dect2/open_url.h"
#include "dect2/platform.h"
#include <atomic>
#include <chrono>
#include <cmath>
#include <csignal>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <thread>

using namespace dect2;
namespace fs = std::filesystem;
namespace {
std::atomic<bool> quit{false};
void interrupted(int) { quit = true; }
struct Settings {
    MultiConfig capture;
    int port = 47321, videoBase = 18900, rtspBase = 18560, iceBase = 18290;
    // the untouched TS of every running channel over UDP (host:base+id-1), for VLC / ffplay / OBS / recording
    bool udpOutput = true;
    bool checkUpdates = true;   // ask GitHub, a few seconds after the start, whether a newer release is out
    std::string udpHost = "127.0.0.1";
    int udpBase = 19000;
    // The frequency correction measured on the beacon, per radio (its serial): what that radio plus the LNB are off by
    struct Calibration { std::string key; double correctionHz = 0; long long when = 0; };
    std::vector<Calibration> calibrations;
    std::map<std::string,bool> calibrationPromptSeen;
    std::map<std::string,double> rxPositions; // preferred satellite centre MHz, keyed by radio identity
    std::map<std::string,double> manualGains;  // gain set by hand (dB), keyed by radio identity; a radio without an entry runs on automatic gain
    std::map<std::string,int> mirrors;   // mirrored spectrum per radio: 0 / 1 as found on the beacon, 2 / 3 switched off / on by hand
    std::map<std::string,double> lnbs;   // LNB local oscillator (MHz) keyed by radio identity; a radio without an entry uses lnb_mhz
    double defaultLnbHz = 9750e6;        // lnb_mhz of the file (capture.lnbHz follows the radio in use)
    double legacyCorrection = 0;   // correction_hz of the file: for a radio that was never calibrated
    std::string lastRadio;         // the radio (as listed) of the last capture: selected again at the next start
    double gain = 30;
    bool automaticGain = true;
    double decodeLevel = kMinBeaconRatio;   // decode_level of the file: moved with the slider on the BATC spectrum
    std::vector<ChannelConfig> channels{{10491.5,1500000,0,false},{10492.75,500000,0,false},{10493.5,333000,0,false},{10494.0,333000,0,false}};
};
// Shows a folder to the user: on Windows by starting Explorer on it (ShellExecute "open" on a folder does nothing without COM, a program does not need it)
void showFolder(const fs::path& folder) {
#ifdef _WIN32
    const std::wstring argument = L"\"" + folder.wstring() + L"\"";
    ShellExecuteW(nullptr, L"open", L"explorer.exe", argument.c_str(), nullptr, SW_SHOWNORMAL);
#else
    openUrl(folder.string());
#endif
}
std::string trim(std::string value) {
    auto first = value.find_first_not_of(" \t\r\n"); if (first == std::string::npos) return {};
    return value.substr(first, value.find_last_not_of(" \t\r\n") - first + 1);
}
double number(const std::string& value) {
    size_t end = 0; double result = std::stod(value, &end);
    if (end != value.size() || !std::isfinite(result)) throw std::runtime_error("Invalid numeric configuration value: " + value);
    return result;
}
Settings load(const fs::path& path) {
    Settings settings; std::ifstream input(path); std::string line; bool channelsSeen = false;
    while (std::getline(input, line)) {
        line = trim(line); if (line.empty() || line[0] == '#') continue;
        auto equal = line.find('='); if (equal == std::string::npos) throw std::runtime_error("Expected key=value in multi-receiver.ini");
        auto key = trim(line.substr(0, equal)), value = trim(line.substr(equal + 1));
        if (key == "udp_host") {
            sockaddr_in probe{}; if (inet_pton(AF_INET, value.c_str(), &probe.sin_addr) != 1) throw std::runtime_error("udp_host must be an IPv4 address");
            settings.udpHost = value;
        } else if (key == "calibration") {   // calibration=<radio key>,<correction Hz>,<unix time>
            const auto a = value.find(","), b = value.rfind(",");
            if (a == std::string::npos || b == a) throw std::runtime_error("calibration=radio,correction_Hz,unix_time");
            settings.calibrations.push_back({trim(value.substr(0, a)), number(trim(value.substr(a + 1, b - a - 1))), (long long)number(trim(value.substr(b + 1)))});
        } else if (key == "calibration_prompt_seen") {
            settings.calibrationPromptSeen[value] = true;
        } else if (key == "rx_position") {
            const auto split = value.rfind(',');
            if (split == std::string::npos) throw std::runtime_error("rx_position=radio,centre_MHz");
            const double centre = number(trim(value.substr(split + 1)));
            if (centre < 10490.5 || centre > 10499.5) throw std::runtime_error("Invalid saved RX window centre");
            settings.rxPositions[trim(value.substr(0, split))] = centre;
        } else if (key == "manual_gain") {
            const auto split = value.rfind(',');
            if (split == std::string::npos) throw std::runtime_error("manual_gain=radio,gain_dB");
            const double manual = number(trim(value.substr(split + 1)));
            if (manual < 0 || manual > 100) throw std::runtime_error("Invalid saved manual gain");
            settings.manualGains[trim(value.substr(0, split))] = manual;
        } else if (key == "mirrored") {
            const auto split = value.rfind(',');
            if (split == std::string::npos) throw std::runtime_error("mirrored=radio,0..3");
            const double how = number(trim(value.substr(split + 1)));
            if (how != 0 && how != 1 && how != 2 && how != 3) throw std::runtime_error("Invalid mirrored value");
            settings.mirrors[trim(value.substr(0, split))] = (int)how;
        } else if (key == "lnb") {   // lnb=<radio key>,<MHz>
            const auto split = value.rfind(',');
            if (split == std::string::npos) throw std::runtime_error("lnb=radio,MHz");
            const double mhz = number(trim(value.substr(split + 1)));
            if (mhz < 7500 || mhz > 10400) throw std::runtime_error("Invalid saved LNB frequency");
            settings.lnbs[trim(value.substr(0, split))] = mhz;
        } else if (key == "radio") {
            settings.lastRadio = value;
        } else if (key == "channel") {
            if (!channelsSeen) { settings.channels.clear(); channelsSeen = true; }
            std::istringstream fields(value); std::vector<double> parameters; std::string field;
            while (std::getline(fields, field, ',')) parameters.push_back(number(trim(field)));
            if (parameters.size() != 3 || parameters[2] != std::floor(parameters[2])) throw std::runtime_error("channel=frequency_MHz,symbol_rate_kSps,standard_0_auto_1_S_2_S2");
            settings.channels.push_back({parameters[0],parameters[1]*1000,(int)parameters[2],false});
        } else {
            double v = number(value);
            auto integer = [&](int low, int high) { if (v != std::floor(v) || v < low || v > high) throw std::runtime_error("Invalid " + key); return (int)v; };
            if (key == "max_channels") settings.capture.maxChannels = integer(1,16);
            else if (key == "sample_rate") settings.capture.sampleRate = v;
            else if (key == "center_if_mhz") settings.capture.centerIfHz = v * 1e6;
            else if (key == "lnb_mhz") settings.capture.lnbHz = v * 1e6;
            else if (key == "correction_hz") settings.capture.correctionHz = v;
            else if (key == "filter_mhz") { if (v < 0 || v > 56) throw std::runtime_error("Invalid filter_mhz"); settings.capture.filterHz = v * 1e6; }
            else if (key == "pluto_cs8") settings.capture.cs8 = integer(0,1) != 0;
            else if (key == "auto_gain") settings.automaticGain = integer(0,1) != 0;
            else if (key == "decode_level") { if (v < 0.15 || v > 0.95) throw std::runtime_error("Invalid decode_level"); settings.decodeLevel = v; }
            else if (key == "gain_db") { if (v < 0 || v > 100) throw std::runtime_error("Invalid gain_db"); settings.gain = v; }
            else if (key == "http_port") settings.port = integer(1024,65000);
            else if (key == "video_port_base") settings.videoBase = integer(1024,65000);
            else if (key == "rtsp_port_base") settings.rtspBase = integer(1024,65000);
            else if (key == "ice_port_base") {   // 18190 was the default until 0.3.0; HB9 MultiTiouner uses it
                settings.iceBase = integer(1024,65000); if (settings.iceBase == 18190) settings.iceBase = 18290; }
            else if (key == "udp_output") settings.udpOutput = integer(0,1) != 0;
            else if (key == "check_updates") settings.checkUpdates = integer(0,1) != 0;
            else if (key == "udp_port_base") settings.udpBase = integer(1024,65000);
            else throw std::runtime_error("Unknown configuration key: " + key);
        }
    }
    settings.legacyCorrection = settings.capture.correctionHz;
    settings.defaultLnbHz = settings.capture.lnbHz;
    // Default for radios without an explicitly saved RX window position.
    settings.capture.centerIfHz = 10495.0e6 - settings.capture.lnbHz;
    // a settings file of the two-channel version: the slots up to the four of this version are added (stopped, at free places of the band)
    if (settings.capture.maxChannels == 2) settings.capture.maxChannels = 4;
    else if (settings.capture.maxChannels == 8) settings.capture.maxChannels = 10;   // 8 was the default up to 0.2.0
    for (const double spare : {10493.0, 10498.0, 10494.5, 10497.0})
        if (settings.channels.size() < std::min<size_t>(settings.capture.maxChannels, 4)) settings.channels.push_back({spare, 333000, 0, false});
    if (settings.channels.size() > settings.capture.maxChannels) throw std::runtime_error("Configured channel count exceeds max_channels");
    return settings;
}
void save(const fs::path& path, const Settings& settings) {
    std::ofstream out(path); out.precision(12);
    out << "# SDR-Tiouner settings. Frequencies are satellite MHz.\n"
        << "max_channels=" << settings.capture.maxChannels << "\nsample_rate=" << settings.capture.sampleRate
        << "\ncenter_if_mhz=" << settings.capture.centerIfHz / 1e6 << "\nlnb_mhz=" << settings.defaultLnbHz / 1e6
        << "\ncorrection_hz=" << settings.legacyCorrection << "\nfilter_mhz=" << settings.capture.filterHz / 1e6 << "\npluto_cs8=" << (settings.capture.cs8 ? 1 : 0) << "\ngain_db=" << settings.gain
        << "\nauto_gain=" << (settings.automaticGain ? 1 : 0) << "\nhttp_port=" << settings.port << "\nvideo_port_base=" << settings.videoBase
        << "\nrtsp_port_base=" << settings.rtspBase << "\nice_port_base=" << settings.iceBase
        << "\ncheck_updates=" << (settings.checkUpdates ? 1 : 0) << "\nudp_output=" << (settings.udpOutput ? 1 : 0) << "\nudp_host=" << settings.udpHost << "\nudp_port_base=" << settings.udpBase << '\n';
    if (settings.decodeLevel != kMinBeaconRatio) out << "decode_level=" << settings.decodeLevel << '\n';
    if (!settings.lastRadio.empty()) out << "radio=" << settings.lastRadio << '\n';
    for (const auto& c : settings.calibrations) out << "calibration=" << c.key << ',' << c.correctionHz << ',' << c.when << '\n';
    for (const auto& entry : settings.calibrationPromptSeen) if (entry.second) out << "calibration_prompt_seen=" << entry.first << '\n';
    for (const auto& position : settings.rxPositions) out << "rx_position=" << position.first << ',' << position.second << '\n';
    for (const auto& gain : settings.manualGains) out << "manual_gain=" << gain.first << ',' << gain.second << '\n';
    for (const auto& mirror : settings.mirrors) out << "mirrored=" << mirror.first << ',' << mirror.second << '\n';
    for (const auto& lnb : settings.lnbs) out << "lnb=" << lnb.first << ',' << lnb.second << '\n';
    // the start list of the file stays as it is: at every start the channels come back on it, whatever was tuned while the program ran
    for (const auto& channel : settings.channels) out << "channel=" << channel.satelliteMhz << ',' << channel.symbolRate / 1000 << ',' << channel.standard << '\n';
    if (!out) throw std::runtime_error("Cannot save " + path.string());
}
// How a radio is told apart in the settings: its serial, else its name (no commas or line ends: it is a field of the .ini)
std::string radioKey(const DeviceInfo& d) {
    std::string key = !d.serial.empty() ? d.board + ":" + d.serial : d.name;
    for (auto& c : key) if (c == ',' || c == '\n' || c == '\r') c = ' ';
    return key;
}
// The radio as the page lists it (the entry, e.g. the antenna port included): what the settings remember
std::string radioLabel(const DeviceInfo& d) {
    std::string label = d.name;
    for (auto& c : label) if (c == ',' || c == '\n' || c == '\r') c = ' ';
    return label;
}
const Settings::Calibration* findCalibration(const Settings& settings, const std::string& key) {
    for (const auto& c : settings.calibrations) if (c.key == key) return &c;
    return nullptr;
}
// One run of the calibration on the beacon: the first channel is tuned to 10491.500 MHz, its carrier offset is averaged for a few seconds,
// the correction is moved by that much, and the channel gets its own settings back.
struct CalibrationRun {
    int phase = 0;   // 0 idle, 1 waiting for the beacon to lock, 2 measuring
    bool automatic = false;   // started by the app for a radio without a saved offset
    unsigned id = 0;
    ChannelConfig saved;
    double windowMhz = 0;   // where the RX window was (satellite MHz) when it had to be moved to the beacon, else 0
    std::chrono::steady_clock::time_point since;
    double sum = 0;
    int n = 0;
    uint64_t seq = 0;
    std::string failure;   // the last failure (shown until the next start)
};
struct Publisher {
    BrowserStream stream;
    uint64_t revision = 0;
    std::chrono::steady_clock::time_point retryAt{};
};
}
// The stations received now, for the log of stations heard: the locked channels other than the beacon. The strength is the one of the BATC
// spectrum against its beacon, measured as the page measures it (the mean over the middle of the signal).
static std::vector<HeardSample> heardSamples(const std::vector<ChannelStatus>& channels, const std::vector<uint16_t>& fft) {
    auto level = [&](double mhz, double rateKs) {
        if (fft.size() < 32) return 0.0;
        const double per = (fft.size() - 1) / 9.0, half = std::max(.01, rateKs / 1000 * .25);
        const long a = std::max(0L, std::lround((mhz - half - 10490.5) * per)), b = std::min((long)fft.size() - 1, std::lround((mhz + half - 10490.5) * per));
        double sum = 0; long n = 0;
        for (long i = a; i <= b; ++i) { sum += fft[i]; ++n; }
        return n ? sum / n : 0.0;
    };
    constexpr double kPerDb = 65536.0 * 19 / 360;   // BATC frame units per dB
    const double beacon = level(kBeaconMhz, 1500);
    std::vector<HeardSample> samples;
    for (const auto& ch : channels) {
        const auto& tel = ch.telemetry;
        if (!ch.config.enabled || !tel.tsLock || ch.packetAgeSeconds < 0 || ch.packetAgeSeconds >= 3 || std::fabs(ch.config.satelliteMhz - kBeaconMhz) < .3) continue;
        const auto* service = stationService(ch.transport);
        if (!service || service->name.empty()) continue;
        HeardSample s;
        s.callsign = recordingCallsign(ch.transport); s.name = service->name; s.info = service->provider;
        for (auto& c : s.callsign) if (c == '_') c = '/';
        const size_t portable = s.callsign.find('/');
        if (portable != std::string::npos) s.callsign.resize(portable);
        s.mode = std::string(tel.standard == 1 ? "DVB-S" : tel.standard == 3 ? "DVB-S2X" : "DVB-S2") + " " + tel.modulationName + " " + tel.codeRate;
        s.codecs = stationCodecs(ch.transport); s.mer = tel.merDb;
        s.mhz = ch.config.satelliteMhz; s.symbolRateKs = ch.config.symbolRate / 1000;
        const double here = level(s.mhz, s.symbolRateKs);
        if (beacon > 0 && here > 0) s.dbb = (here - beacon) / kPerDb;
        samples.push_back(s);
    }
    return samples;
}
// Why a radio runs below the full band, in words the user can act on (the link was measured, or the radio is simply narrow)
// A notice is "title\ntext": the page shows the first line as the title.
static const char* kPositionHint = "Drag the shaded area on the BATC spectrum to choose which part you see.";
std::string slowBandNotice(const DeviceInfo& d, double rateHz) {
    char b[400];
    const double mhz = rateHz / 1e6 * 0.98;
    if (d.board == "pluto")   // (USB and network cannot be told apart reliably: the Pluto also shows up as a network device over USB)
        std::snprintf(b, sizeof b, "Pluto: part of the band only\nThis connection delivers %.1f MHz of the 9 MHz band.\n%s\nA faster link (gigabit Ethernet) gives the full band.", mhz, kPositionHint);
    else if (d.board == "lime")
        std::snprintf(b, sizeof b, "Lime: part of the band only\nThis USB port delivers %.1f MHz of the 9 MHz band.\n%s\nA USB 3 port and cable give the full band.", mhz, kPositionHint);
    else
        std::snprintf(b, sizeof b, "Part of the band only\nThis radio's connection delivers %.1f MHz of the 9 MHz band.\n%s", mhz, kPositionHint);
    return b;
}

int main(int argc, char** argv) {
    try {
        if (!cpuSupportsBuild()) { std::cerr << "This build requires an AVX2 CPU.\n"; return 1; }
        {   // the greeting
            std::cout << "\n"
                "  ===============================================================\n"
                "   SDR-Tiouner  v" SDR_TIOUNER_VERSION "   -   MULTI CHANNEL  -  QO-100 DATV\n"
                "   by HB9IIU        (built " __DATE__ ")\n"
                "  ===============================================================\n"
                "   Hello, and welcome! Several DATV channels from one radio.\n"
                "   Free software (GPL-3.0-or-later), based on OnAir.\n"
                "   Contact: qrz.com/db/HB9IIU\n"
                "   73 and happy DATV watching!\n"
                "  ---------------------------------------------------------------\n\n" << std::flush;
        }
        bool demo = false, open = true, bothS2 = false;
        bool detectMax = false;   // --detect-max: measure the fastest rate each plugged-in radio keeps up with, print it and exit
        std::string iqFile; double iqRate = 0;   // --iq-file <cf32 file> <Msps>: a recording offered as a radio (tests)
        fs::path executable = fs::absolute(argv[0]).parent_path(), configPath = executable / "multi-receiver.ini";
        for (int i = 1; i < argc; ++i) {
            std::string arg = argv[i];
            if (arg == "--demo") demo = true;
            else if (arg == "--demo-s2") { demo = true; bothS2 = true; }
            else if (arg == "--no-open") open = false;
            else if (arg == "--detect-max") detectMax = true;
            else if (arg == "--iq-file" && i + 2 < argc) { iqFile = argv[++i]; iqRate = std::atof(argv[++i]) * 1e6; }   // a cf32 recording (tests): listed as a radio
            else if (arg == "--config" && i + 1 < argc) configPath = fs::path(std::u8string(reinterpret_cast<const char8_t*>(argv[++i])));
            else { std::cerr << "Usage: SDR-Tiouner.exe [--demo | --demo-s2] [--no-open] [--config file]\n"; return 1; }
        }
        if (detectMax) {   // a read-only look at what each radio can do: nothing is started or saved
            std::string scanError; const auto found = listRadios(scanError);
            if (found.empty()) std::cout << "No radio found. " << scanError << '\n';
            for (const auto& d : found) {
                std::string note; const double hz = measureMaxRate(d, note);
                std::cout << "  " << d.name << ": ";
                if (hz > 0) std::cout << hz / 1e6 << " Msps (" << note << ")\n"; else std::cout << "unknown (" << note << ")\n";
            }
            return 0;
        }
        auto settings = load(configPath);
        if (demo) {
            if (settings.capture.maxChannels < 2) throw std::runtime_error("The two-carrier demo needs max_channels >= 2");
            settings.channels = {{10491.5,1500000,0,false},{10496.5,1500000,0,false}};
        }
        MultiReceiver receiver(settings.capture);
        auto persist = [&] { save(configPath,settings); };
        receiver.setGain(settings.automaticGain,settings.gain);
        for (const auto& channel : settings.channels)   // a saved channel outside this capture is left out, not a reason to stop
            if (!receiver.create(channel)) std::cerr << "Channel at " << channel.satelliteMhz << " MHz does not fit the IQ capture: left out" << std::endl;
        MultiWeb web(receiver); std::string error;
        web.setInfoFolder(executable / "tested-devices");
        // beside the settings: the program folder holds everything
        const fs::path heardPath = configPath.parent_path() / "heard.csv";
        web.setHeardFile(heardPath);
        HeardLog heard;
        heard.open(heardPath, SDR_TIOUNER_VERSION);
        auto nextHeard = std::chrono::steady_clock::now();
        if (!web.start(settings.port, settings.videoBase, error)) {
            if (open && error.rfind("Already running", 0) == 0) openUrl("http://127.0.0.1:" + std::to_string(settings.port) + "/");   // a second double-click: show the one that runs
            throw std::runtime_error(error);
        }
        web.setUdpSettings(settings.udpOutput, settings.udpHost, settings.udpBase);
        std::vector<DeviceInfo> radios;
        int selected = -1;
        auto lnbFor = [&](const DeviceInfo& d) {   // Hz
            const auto saved = settings.lnbs.find(radioKey(d));
            return saved != settings.lnbs.end() ? saved->second * 1e6 : settings.defaultLnbHz;
        };
        auto publishLnbs = [&] {
            std::vector<double> mhz;
            for (const auto& d : radios) mhz.push_back(lnbFor(d) / 1e6);
            web.setLnbs(mhz);
        };
        auto refresh = [&] {
            std::string scanError; radios = listRadios(scanError); selected = -1;
            if (!iqFile.empty() && iqRate > 0) {
                DeviceInfo f; f.kind = DeviceInfo::File; f.name = "IQ file " + iqFile; f.serial = iqFile; f.maxRateHz = iqRate; f.minRateHz = iqRate;
                radios.push_back(f);
            }
            // settings saved under a former name of a radio (a Pluto used to be told apart by its address) move to the radio
            bool moved = false;
            for (const auto& d : radios) {
                const std::string key = radioKey(d);
                for (std::string old : d.formerNames) {
                    for (auto& c : old) if (c == ',' || c == '\n' || c == '\r') c = ' ';
                    if (old == key) continue;
                    auto carry = [&](auto& map) {
                        const auto it = map.find(old);
                        if (it == map.end()) return;
                        map.emplace(key, it->second); map.erase(old); moved = true;
                    };
                    carry(settings.rxPositions); carry(settings.manualGains); carry(settings.mirrors); carry(settings.lnbs); carry(settings.calibrationPromptSeen);
                    for (size_t i = settings.calibrations.size(); i-- > 0;) {
                        if (settings.calibrations[i].key != old) continue;
                        if (findCalibration(settings, key)) settings.calibrations.erase(settings.calibrations.begin() + i);
                        else settings.calibrations[i].key = key;
                        moved = true;
                    }
                    if (settings.lastRadio == old) { settings.lastRadio = key; moved = true; }
                }
            }
            if (moved) try { persist(); } catch (const std::exception& e) { std::cerr << e.what() << '\n'; }
            // The radio picked when the page opens: the first that can do the full band (9+ Msps): SDRplay, Airspy, PlutoSDR, HackRF, then the rest.
            auto rank = [](const DeviceInfo& d) {
                auto has = [&](const char* name) { return d.board.find(name) != std::string::npos || d.soapyArgs.find(name) != std::string::npos; };
                if (d.maxRateHz > 0 && d.maxRateHz < 9e6) return 99;   // too slow for the whole transponder
                if (has("sdrplay")) return 0;
                if (has("airspy")) return 1;
                if (has("pluto")) return 2;
                if (has("lime")) return 3;
                if (d.kind == DeviceInfo::HackRF) return 3;
                return 4;
            };
            int best = 99;
            for (size_t i = 0; i < radios.size(); ++i) { const int r = rank(radios[i]); if (r < best) { best = r; selected = (int)i; } }
            // the radio used last time, when it is still there, wins over the ranking (even a slow one: it was the user's own choice)
            if (!settings.lastRadio.empty())
                for (size_t i = 0; i < radios.size(); ++i) if (radioLabel(radios[i]) == settings.lastRadio || radioKey(radios[i]) == settings.lastRadio) selected = (int)i;
            // nothing chosen yet (only a radio too slow for the whole band, such as an RTL-SDR, is connected): it is still the one to offer
            if (selected < 0 && !radios.empty()) selected = 0;
            publishLnbs();
            web.setRadios(radios, selected, settings.gain);
            if (!scanError.empty()) std::cerr << scanError << '\n';
        };
        // Demo/testing never enumerates or opens the user's physical radio.
        if (!demo) refresh(); else web.setRadios({}, -1);
        if (demo) {
            if (!receiver.startDemo(error,bothS2 ? 2 : 1)) throw std::runtime_error(error);
            for (auto channel : receiver.channels()) { channel.config.enabled = true; receiver.configure(channel.id,channel.config,error); }
            web.setMessage(std::string("Synthetic IQ test: DVB-S2 at 10491.500 and ") + (bothS2 ? "DVB-S2" : "DVB-S") + " at 10496.500 MHz, both 1500 kS/s.");
        }
        std::signal(SIGINT, interrupted); std::signal(SIGTERM, interrupted);
#ifndef _WIN32
        std::signal(SIGHUP, interrupted);   // the terminal window was closed: end like Quit, so everything is written
        std::signal(SIGPIPE, SIG_IGN);      // writing to a connection the other side has closed is an error, not the end of the program
#endif
        const std::string url = "http://127.0.0.1:" + std::to_string(settings.port) + "/";
        std::cout << "SDR-Tiouner: " << url << "\nOne wideband radio; cap " << settings.capture.maxChannels << " channels.\nOpen the page in your browser; use Quit on the page or press Ctrl+C here to exit. Closing the page also quits, after 15 seconds.\n" << std::flush;
        if (open) openUrl(url);
        std::map<unsigned, std::unique_ptr<Publisher>> publishers;
        UdpTsOutputs udpOutputs;   // declared after the receiver: its senders end first
        TsRecorder recorder;       // the same for its writers
        UpdateCheck updates;       // is a newer release out?
        if (settings.checkUpdates) updates.start(SDR_TIOUNER_VERSION);
        bool recording = false;    // the Record button: not remembered, a new start never begins by recording
        const fs::path recordDir = executable / "recordings";
        CalibrationRun calibration;
        auto beaconStableSince = std::chrono::steady_clock::time_point{};
        int beaconRadio = -1;
        uint64_t beaconRevision = 0;
        LoadMeter loadMeter;
        auto nextLoad = std::chrono::steady_clock::now();
        unsigned loadSeq = 0;
        BandFollower follower;   // the receiver page's channels: the beacon and every transmission on the air
        follower.ratio = settings.decodeLevel; web.setDecodeRatio(settings.decodeLevel);
        GainOptimiser optimiser;   // "Optimise gain": what it borrows is given back when it ends
        struct { unsigned channel = 0; uint64_t seq = 0, overloads = 0; double windowMhz = 0, gain = 0; bool automatic = true; } optimising;
        // a mirrored spectrum is looked for after each start, until the beacon shows which way round it is
        struct { bool looking = false; double until = 0; uint64_t seq = 0; int side = 0, count = 0; } mirrorCheck;
        unsigned optimiseResultSeq = 0; std::string optimiseResult;   // shown on the page when a run has ended
        auto steady = [] { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); };
        auto windowBack = [&] {
            if (optimising.windowMhz > 0 && receiver.running()) receiver.setCenterIf(optimising.windowMhz * 1e6 - receiver.config().lnbHz + receiver.config().correctionHz);
            optimising.windowMhz = 0;
        };
        bool offsetTried = false;   // one automatic offset measurement per capture
        auto startCalibration = [&](bool automatic) {
            const auto list = receiver.channels();
            if (!receiver.running()) error = "Start receiving first";
            else if (calibration.phase) error = "The offset measurement is already running";
            else if (list.empty()) error = "There is no channel to measure with";
            else {
                calibration.id = list.front().id; calibration.saved = list.front().config; calibration.failure.clear();
                // The window goes to the beacon when the beacon does not fit in it (a narrow radio: always, centred on it), and
                // comes back afterwards.
                const auto& capture = receiver.config();
                const double rate = receiver.sampleRate(), lnb = capture.lnbHz, correction = capture.correctionHz;
                const double beaconIf = kBeaconMhz * 1e6 - lnb + correction;
                calibration.windowMhz = 0;
                if (rate < 3e6 || std::fabs(beaconIf - capture.centerIfHz) + kBeaconRate * 1.35 / 2 > rate * receiver.config().usableHalf) {
                    calibration.windowMhz = (capture.centerIfHz + lnb - correction) / 1e6;
                    receiver.setCenterIf(rate < 3e6 ? beaconIf : receiver.alignTargetsMhz()[0] * 1e6 - lnb + correction);
                }
                if (receiver.configure(calibration.id, ChannelConfig{kBeaconMhz, kBeaconRate, 0, true}, error)) {
                    calibration.automatic = automatic; calibration.phase = 1; calibration.since = std::chrono::steady_clock::now();
                    web.setMessage("Measuring the frequency offset on the beacon at 10491.500 MHz...");
                } else if (calibration.windowMhz > 0) receiver.setCenterIf(calibration.windowMhz * 1e6 - lnb + correction);
            }
        };
        while (!quit) {
            // The page was closed and none came back (a reload or a change of page takes a second or so): quit, also while recording
            if (web.pagesClosed(std::chrono::seconds(15))) { std::cout << "The page was closed: SDR-Tiouner is quitting." << std::endl; break; }
            MultiCommand command;
            if (web.takeCommand(command)) {
                try {
                error.clear();
                if (optimiser.active() && (command.action == MultiCommand::GainSet || command.action == MultiCommand::RadioStop || command.action == MultiCommand::Calibrate ||
                                           command.action == MultiCommand::PositionCapture || command.action == MultiCommand::AlignCapture)) {
                    optimiser.cancel(); windowBack();
                    if (receiver.running()) receiver.setGain(optimising.automatic, optimising.gain);
                }
                if (command.action == MultiCommand::ResetSettings) {
                    // the old file is kept as .backup, the shipped values are written (the ports stay: the page is reached on them) and the app ends
                    if (fs::exists(configPath)) { fs::path backup = configPath; backup += ".backup"; fs::copy_file(configPath, backup, fs::copy_options::overwrite_existing); }
                    Settings fresh; fresh.capture.maxChannels = 10;
                    fresh.port = settings.port; fresh.videoBase = settings.videoBase; fresh.rtspBase = settings.rtspBase; fresh.iceBase = settings.iceBase;
                    save(configPath, fresh);
                    std::cout << "All settings were reset: SDR-Tiouner is closing." << std::endl;
                    quit = true; continue;   // nothing after this may write the old settings back
                }
                if (command.action == MultiCommand::Shutdown) quit = true;
                else if (command.action == MultiCommand::RadioStop) { receiver.stop(); web.setMessage("Shared capture stopped"); }
                else if (command.action == MultiCommand::RadioRefresh) { if (!receiver.running()) refresh(); }
                else if (command.action == MultiCommand::RadioStart) {
                    if (receiver.running()) error = "Stop capture before changing radios";
                    else {
                        selected = command.device; settings.gain = command.gain;
                        bool started = false;
                        if (selected >= 0 && selected < (int)radios.size()) {
                            TuneSettings tune; tune.gainDb = command.gain; tune.biasTee = false;
                            // Automatic gain starts in the middle of this radio's own range (Airspy 0-21, PlutoSDR 0-73, SDRplay/HackRF 0-100) and
                            // finds its level from there: the page no longer asks for a number.
                            // a radio whose gain was set by hand comes back on that gain, any other on automatic gain
                            const auto savedGain = settings.manualGains.find(radioKey(radios[selected]));
                            settings.automaticGain = savedGain == settings.manualGains.end();
                            if (!settings.automaticGain) { tune.gainDb = savedGain->second; settings.gain = savedGain->second; }
                            if (settings.automaticGain) {
                                const auto& d = radios[selected];
                                const double lo = d.isGeneric() ? d.gainMinDb : 0, hi = d.isGeneric() && d.gainMaxDb > 0 ? d.gainMaxDb : 100;
                                tune.gainDb = std::round(lo + 0.5 * (hi - lo));
                                settings.gain = tune.gainDb;
                            }
                            receiver.setGain(settings.automaticGain, settings.gain);
                            {
                                const auto saved = settings.mirrors.find(radioKey(radios[selected]));
                                const int how = saved != settings.mirrors.end() ? saved->second : 0;
                                receiver.setMirrored(how == 1 || how == 3);
                                offsetTried = false;
                                mirrorCheck = {how < 2, std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count() + 30, 0, 0, 0};
                            }
                            // the LNB used with this radio (before anything that turns satellite frequencies into IF)
                            settings.capture.lnbHz = lnbFor(radios[selected]);
                            receiver.setLnb(settings.capture.lnbHz);
                            // the correction measured on this radio, or the one of the file for a radio never calibrated
                            const auto* known = findCalibration(settings, radioKey(radios[selected]));
                            receiver.setCorrection(known ? known->correctionHz : settings.legacyCorrection);
                            const auto savedPosition = settings.rxPositions.find(radioKey(radios[selected]));
                            const double startCentre = savedPosition != settings.rxPositions.end() ? savedPosition->second : 10495.0;
                            const double startIf = startCentre * 1e6 - settings.capture.lnbHz + receiver.config().correctionHz;
                            receiver.setCenterIf(startIf); settings.capture.centerIfHz = startIf;
                            calibration.failure.clear();
                            // The LimeSDR takes its time (it is calibrated and its USB link measured): say so before the page waits
                            if (radios[selected].board == "lime")
                                web.setNotice("The LimeSDR is slow to start: it calibrates itself and checks its USB connection. Please be patient, this takes a few seconds...", true);
                            started = receiver.start(radios[selected], tune, error);
                        } else error = "Radio is no longer listed; refresh radios";
                        web.setRadios(radios, selected, settings.gain);
                        if (started) {
                            // a radio with former names changes its listed name with its address: remembered by its key instead
                            settings.lastRadio = radios[selected].formerNames.empty() ? radioLabel(radios[selected]) : radioKey(radios[selected]);
                            // The window is at the saved position (else the middle of the band), set above. A radio narrower than the band says so.
                            const double actualRate = receiver.sampleRate();
                            const bool rtlRadio = radios[selected].board == "rtlsdr";
                            if (rtlRadio) {
                                if (!settings.rxPositions.count(radioKey(radios[selected])))   // a saved RX window: the user knows this already
                                    web.setNotice("RTL-SDR: narrow window\nYou see about 2.3 MHz of the band at a time.\nDrag the shaded area to move it.\nStations inside it are shown; the others wait until you move there.");
                            } else if (actualRate > 0 && actualRate < 9.5e6) web.setNotice(slowBandNotice(radios[selected], actualRate));
                            // Channel 1 on the beacon; the others are added as transmissions are found (BandFollower, in the loop below)
                            bool first = true;
                            for (const auto& slot : receiver.channels()) {
                                ChannelConfig cfg = slot.config; std::string ignored;
                                if (first) { cfg.satelliteMhz = kBeaconMhz; cfg.symbolRate = kBeaconRate; cfg.standard = 0; }
                                cfg.enabled = first || (demo && slot.id <= settings.channels.size());
                                receiver.configure(slot.id, cfg, ignored, true);
                                first = false;
                            }
                            follower.reset();
                            persist();
                            {
                                char text[220];
                                if (receiver.sampleRate() < 3e6) std::snprintf(text, sizeof text, "Capture running at %.1f Msps: %.1f to %.1f MHz. Drag the shaded area to move the window.",
                                    receiver.sampleRate() / 1e6, receiver.config().centerIfHz / 1e6 + settings.capture.lnbHz / 1e6 - receiver.sampleRate() * receiver.config().usableHalf / 1e6, receiver.config().centerIfHz / 1e6 + settings.capture.lnbHz / 1e6 + receiver.sampleRate() * receiver.config().usableHalf / 1e6);
                                else if (receiver.sampleRate() < 9.5e6) std::snprintf(text, sizeof text, "Capture running at %.1f Msps (the most this radio can do here): %.1f to %.1f MHz. Channels outside it wait; drag the shaded area to move the window.",
                                    receiver.sampleRate() / 1e6, receiver.config().centerIfHz / 1e6 + settings.capture.lnbHz / 1e6 - receiver.sampleRate() / 2e6, receiver.config().centerIfHz / 1e6 + settings.capture.lnbHz / 1e6 + receiver.sampleRate() / 2e6);
                                else std::snprintf(text, sizeof text, "Capture running: looking for transmissions.");
                                web.setMessage(text);
                            }
                        }
                    }
                } else if (command.action == MultiCommand::GainSet) {
                    settings.automaticGain = command.automaticGain; settings.gain = command.gain;
                    if (selected >= 0 && selected < (int)radios.size()) {   // remembered for this radio: by hand, or back to automatic
                        if (settings.automaticGain) settings.manualGains.erase(radioKey(radios[selected]));
                        else settings.manualGains[radioKey(radios[selected])] = settings.gain;
                    }
                    receiver.setGain(settings.automaticGain,settings.gain); persist();
                    web.setMessage(settings.automaticGain ? "Automatic gain enabled for the shared radio" : "Manual gain selected");
                } else if (command.action == MultiCommand::GainOptimise && command.cancel) {
                    if (optimiser.active()) { optimiser.cancel(); windowBack(); receiver.setGain(optimising.automatic, optimising.gain); web.setMessage("Gain optimisation cancelled: the gain is as before"); }
                } else if (command.action == MultiCommand::GainOptimise) {
                    const auto status = receiver.gainStatus();
                    unsigned beacon = 0;
                    for (const auto& ch : receiver.channels()) if (ch.config.enabled && std::abs(ch.config.satelliteMhz - kBeaconMhz) < .01) beacon = ch.id;
                    // asked for on the page: the beacon, switched off, is switched on again; the measuring then waits for it to lock
                    double lockSeconds = 0;
                    if (!beacon && command.beaconOn && receiver.running() && !calibration.phase && !optimiser.active()) {
                        follower.ignore(receiver, kBeaconMhz, false, steady());
                        web.setIgnored(follower.ignoredJson());
                        const auto list = receiver.channels();
                        unsigned slot = 0;
                        for (const auto& ch : list) if (!ch.config.enabled) { slot = ch.id; break; }
                        if (!slot) slot = receiver.create({kBeaconMhz, kBeaconRate, 0, false});
                        if (!slot && !list.empty()) slot = list.front().id;
                        std::string problem;
                        if (slot && receiver.configure(slot, {kBeaconMhz, kBeaconRate, 0, true}, problem, true)) { beacon = slot; lockSeconds = 3; }
                    }
                    if (!receiver.running()) error = "Start receiving first";
                    else if (calibration.phase) error = "Wait for the offset measurement to finish";
                    else if (optimiser.active()) error = "The gain is already being optimised";
                    else if (!status.available) error = "This radio's gain cannot be set";
                    else if (!beacon) error = "The beacon is needed: tick its box first";
                    else {
                        optimising = {beacon, 0, status.overloads, 0, status.gain, status.automatic};
                        // as for the offset measurement: a window that does not hold the beacon goes there and comes back afterwards
                        const auto& capture = receiver.config();
                        const double rate = receiver.sampleRate(), lnb = capture.lnbHz, correction = capture.correctionHz;
                        const double beaconIf = kBeaconMhz * 1e6 - lnb + correction;
                        if (rate < 3e6 || std::fabs(beaconIf - capture.centerIfHz) + kBeaconRate * 1.35 / 2 > rate * capture.usableHalf) {
                            optimising.windowMhz = (capture.centerIfHz + lnb - correction) / 1e6;
                            receiver.setCenterIf(rate < 3e6 ? beaconIf : receiver.alignTargetsMhz()[0] * 1e6 - lnb + correction);
                        }
                        optimiser.start(steady() + lockSeconds, status.minimum, status.maximum);
                        receiver.setGain(false, optimiser.gain());
                    }
                } else if (command.action == MultiCommand::MirrorSet) {
                    receiver.setMirrored(command.mirrored); mirrorCheck.looking = false;
                    if (selected >= 0 && selected < (int)radios.size()) settings.mirrors[radioKey(radios[selected])] = command.mirrored ? 3 : 2;
                    persist();
                    web.setMessage(command.mirrored ? "Spectrum flipped for this radio" : "Spectrum as the radio delivers it");
                } else if (command.action == MultiCommand::LnbSet) {
                    if (receiver.running()) error = "Stop receiving before changing the LNB frequency";
                    else if (command.device < 0 || command.device >= (int)radios.size()) error = "Radio is no longer listed; refresh radios";
                    else {
                        const auto& d = radios[command.device];
                        const auto key = radioKey(d);
                        const bool changed = std::fabs(lnbFor(d) - command.lnbMhz * 1e6) > 0.5;
                        if (std::fabs(command.lnbMhz * 1e6 - settings.defaultLnbHz) > 0.5) settings.lnbs[key] = command.lnbMhz;
                        else settings.lnbs.erase(key);
                        if (changed) {   // the measured correction belonged to the other LNB
                            for (size_t i = settings.calibrations.size(); i-- > 0;)
                                if (settings.calibrations[i].key == key) settings.calibrations.erase(settings.calibrations.begin() + i);
                            settings.calibrationPromptSeen.erase(key);
                        }
                        publishLnbs(); persist();
                        char text[96]; std::snprintf(text, sizeof text, "LNB frequency %.3f MHz saved for this radio", command.lnbMhz);
                        web.setMessage(text);
                    }
                } else if (command.action == MultiCommand::CalibrationPromptSeen) {
                    if (command.device == selected && selected >= 0 && selected < (int)radios.size()) {
                        const auto key = radioKey(radios[selected]);
                        settings.calibrationPromptSeen[key] = true;
                        persist();
                    }
                } else if (command.action == MultiCommand::AlignCapture || command.action == MultiCommand::PositionCapture) {
                    // left / centre / right of the band for the window the radio really runs (receiver.alignTargetsMhz); the correction moves the
                    // real window, so it is added to the IF that is set
                    const auto targets = receiver.alignTargetsMhz();
                    const double satMhz = command.action == MultiCommand::PositionCapture ? command.centreMhz : targets[command.align < 0 ? 1 : command.align > 2 ? 2 : command.align];
                    const double halfMhz = (receiver.running() && receiver.sampleRate() > 0 ? receiver.sampleRate() : settings.capture.sampleRate)
                        * (selected >= 0 && selected < (int)radios.size() && radios[selected].board == "rtlsdr" ? receiver.config().usableHalf : .5) / 1e6;   // as the shaded window on the page
                    const double ifHz = satMhz * 1e6 - settings.capture.lnbHz + receiver.config().correctionHz;
                    if (!receiver.setCenterIf(ifHz)) error = "That capture centre is not possible";
                    else {
                        settings.capture.centerIfHz = ifHz;
                        // where the user put the window is remembered for this radio: the next Start receiving opens it there
                        if (receiver.running() && selected >= 0 && selected < (int)radios.size()) settings.rxPositions[radioKey(radios[selected])] = satMhz;
                        persist();
                        char range[96]; std::snprintf(range, sizeof range, "%.1f to %.1f MHz", satMhz - halfMhz, satMhz + halfMhz);
                        web.setMessage(std::string("RX window: ") + range);
                    }
                } else if (command.action == MultiCommand::Calibrate) {
                    startCalibration(false);
                } else if (command.action == MultiCommand::DecodeSet) {
                    settings.decodeLevel = command.decodeRatio;
                    // not while the offset measurement borrows a channel
                    if (receiver.running() && !calibration.phase) follower.setRatio(receiver, web.batcFrame(), settings.decodeLevel);
                    else follower.ratio = settings.decodeLevel;
                    web.setDecodeRatio(settings.decodeLevel); persist();
                } else if (command.action == MultiCommand::IgnoreSet) {
                    if (receiver.running()) follower.ignore(receiver, command.centreMhz, command.ignore, std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count());
                    web.setIgnored(follower.ignoredJson());
                } else if (command.action == MultiCommand::UdpSet) {
                    settings.udpOutput = command.udpEnabled; settings.udpHost = command.udpHost; settings.udpBase = command.udpPort;
                    udpOutputs.stopAll();   // the senders start again, to the new address, on the next pass
                    web.setUdpSettings(settings.udpOutput, settings.udpHost, settings.udpBase); persist();
                    web.setMessage(settings.udpOutput ? "Stream out to " + settings.udpHost + ":" + std::to_string(settings.udpBase) : std::string("Stream out switched off"));
                } else if (command.action == MultiCommand::RecordOpen) {
                    std::error_code ignored; fs::create_directories(recordDir, ignored);
                    fs::path shown = recordDir; shown.make_preferred();
                    showFolder(shown);
                } else if (command.action == MultiCommand::RecordSet) {
                    const bool was = recording;
                    recording = command.record && receiver.running();
                    fs::path shown = recordDir; shown.make_preferred();   // the folder as Windows writes it
                    if (recording && !was)
                        web.setNotice("Recording started\nThe files are saved in:\n" + shown.string() + "\nOne file per channel, named with the date, the frequency and the station. The beacon is not recorded.");
                    else if (!recording && was) {
                        const double mb = recorder.bytes() / 1e6;
                        char size[32]; std::snprintf(size, sizeof size, mb < 1000 ? "%.1f MB" : "%.2f GB", mb < 1000 ? mb : mb / 1000);
                        web.setNotice("Recording stopped\n" + std::to_string(recorder.files()) + (recorder.files() == 1 ? " file, " : " files, ") + size + ", saved in:\n" + shown.string());
                    }
                    web.setMessage(recording ? "Recording the transport streams to " + recordDir.generic_string() : std::string("Recording stopped"));
                } else if (command.action == MultiCommand::ChannelCreate) {
                    if (!receiver.create(command.channel)) error = "Channel pool is full or the carrier falls outside the capture";
                    else { persist(); web.setMessage("Channel created"); }
                } else if (command.action == MultiCommand::ChannelSet) {
                    if (command.channel.enabled && !receiver.running()) error = "Start shared receiving first";
                    // tuning never moves the RX window: a channel put outside it is accepted and waits for the window
                    else if (receiver.configure(command.id,command.channel,error,true)) { persist(); web.setMessage(command.channel.enabled ? "Channel tuning" : "Channel stopped"); }
                }
                if (!error.empty()) { web.setMessage(error); std::cerr << error << '\n'; }
                } catch (const std::exception& e) {
                    // A channel command or settings-write failure must not tear down
                    // the shared source or the unaffected channel.
                    web.setMessage(e.what()); std::cerr << e.what() << '\n';
                }
            }
            // not while the offset measurement or the gain optimisation needs the channels; the demo keeps its two
            if (!demo && !calibration.phase && !optimiser.active())
                follower.tick(receiver, web.batcFrame(), std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count());
            if (!receiver.running()) follower.reset();
            if (!demo && std::chrono::steady_clock::now() >= nextHeard) {   // once a second: who is on the air
                nextHeard = std::chrono::steady_clock::now() + std::chrono::seconds(1);
                std::vector<HeardSample> samples;
                if (receiver.running() && !calibration.phase && !optimiser.active()) {
                    samples = heardSamples(receiver.channels(), web.batcFrame());
                    heard.listening((long long)std::time(nullptr));
                }
                heard.feed(samples, (long long)std::time(nullptr), selected >= 0 && selected < (int)radios.size() ? radios[selected].name : std::string());
                web.setHeardOnAir(heard.onAirCsv());
            }
            web.setIgnored(follower.ignoredJson());
            for (const auto& channel : receiver.channels()) {
                auto& publisher = publishers[channel.id];
                if (!publisher) publisher = std::make_unique<Publisher>();
                if (!publisher->stream.active() && std::chrono::steady_clock::now() >= publisher->retryAt) {
                    auto path = configPath.parent_path() / "multi-cache" / ("channel-" + std::to_string(channel.id));
                    const auto pathUtf8 = path.u8string(); std::string workDir((const char*)pathUtf8.data(), pathUtf8.size());
                    // Each publisher has independent processes and ports; a failure stays local to its channel.
                    publisher->stream.start("",true,workDir,settings.videoBase + channel.id - 1,
                        settings.rtspBase + channel.id - 1,settings.iceBase + channel.id - 1,true);
                    publisher->revision = 0;
                    publisher->retryAt = std::chrono::steady_clock::now() + std::chrono::seconds(3);
                }
                if (channel.revision != publisher->revision) {
                    std::string source;
                    if (channel.config.enabled && receiver.running()) source = "http://127.0.0.1:" + std::to_string(settings.port) + "/stream/" + std::to_string(channel.id);
                    publisher->stream.setSource(source,std::to_string(channel.revision)); publisher->revision = channel.revision;
                }
                web.setPublisher(channel.id,publisher->stream.status());
            }
            if (optimiser.active()) {
                DvbsTelemetry tel; double age = -1;
                for (const auto& ch : receiver.channels()) if (ch.id == optimising.channel && ch.config.enabled) { tel = ch.telemetry; age = ch.packetAgeSeconds; }
                const bool fresh = tel.tsLock && age >= 0 && age < 2 && tel.seq != optimising.seq;
                if (fresh) optimising.seq = tel.seq;
                const auto overloads = receiver.gainStatus().overloads;
                const bool overload = overloads > optimising.overloads; optimising.overloads = overloads;
                if (!receiver.running()) { optimiser.cancel(); optimising.windowMhz = 0; }
                else if (optimiser.update(steady(), fresh, tel.merDb, overload)) {
                    if (optimiser.active()) receiver.setGain(false, optimiser.gain());
                    else {
                        windowBack();
                        char text[200];
                        if (optimiser.ok()) {
                            settings.automaticGain = false; settings.gain = optimiser.chosenGain();
                            if (selected >= 0 && selected < (int)radios.size()) settings.manualGains[radioKey(radios[selected])] = settings.gain;
                            receiver.setGain(false, settings.gain);
                            try { persist(); } catch (const std::exception& e) { std::cerr << e.what() << '\n'; }
                            std::snprintf(text, sizeof text, "Gain optimised\n%.0f dB (beacon MER %.1f dB), saved for this radio.", settings.gain, optimiser.chosenMer());
                        } else {
                            receiver.setGain(optimising.automatic, optimising.gain);
                            std::snprintf(text, sizeof text, "Gain not optimised\nThe beacon was not received well enough on any step. The gain is as before.");
                        }
                        optimiseResult = text; ++optimiseResultSeq; std::cout << text << std::endl;
                    }
                }
            }
            {
                std::string escaped;
                for (char c : optimiseResult) { if (c == '\n') escaped += "\\n"; else { if (c == '"' || c == '\\') escaped += '\\'; escaped += c; } }
                std::ostringstream o;
                o << "{\"running\":" << (optimiser.active() ? "true" : "false") << ",\"step\":" << optimiser.step() << ",\"steps\":" << optimiser.steps() << ",\"gain\":" << optimiser.gain()
                  << ",\"progress\":" << optimiser.progress(steady()) << ",\"seq\":" << optimiseResultSeq << ",\"result\":\"" << escaped << "\"}";
                web.setGainOptimise(o.str());
            }
            if (mirrorCheck.looking && receiver.running() && !calibration.phase && !optimiser.active()) {
                SpectrumFrame frame;
                if (steady() > mirrorCheck.until) mirrorCheck.looking = false;
                else if (receiver.spectrum(frame, mirrorCheck.seq)) {
                    mirrorCheck.seq = frame.seq;
                    const auto& capture = receiver.config();
                    const double offset = kBeaconMhz * 1e6 - capture.lnbHz + capture.correctionHz - capture.centerIfHz;
                    const int side = beaconSide(frame.dbfs, receiver.sampleRate(), offset);
                    mirrorCheck.count = side && side == mirrorCheck.side ? mirrorCheck.count + 1 : side ? 1 : 0;
                    mirrorCheck.side = side;
                    if (mirrorCheck.count >= 15) {   // a second and a half of the same answer
                        mirrorCheck.looking = false;
                        if (side < 0) {
                            const bool mirrored = !receiver.mirrored();
                            receiver.setMirrored(mirrored);
                            if (selected >= 0 && selected < (int)radios.size()) settings.mirrors[radioKey(radios[selected])] = mirrored ? 1 : 0;
                            try { persist(); } catch (const std::exception& e) { std::cerr << e.what() << '\n'; }
                            web.setNotice("Spectrum turned round\nThe beacon showed that this radio delivers a mirrored spectrum. It is turned back and remembered for this radio. The switch is in Select your SDR.");
                            std::cout << "Mirrored spectrum detected on the beacon: turned back" << std::endl;
                        }
                    }
                }
            }
            if (calibration.phase) {
                const auto now = std::chrono::steady_clock::now();
                DvbsTelemetry tel; double age = -1; bool found = false;
                for (const auto& ch : receiver.channels()) if (ch.id == calibration.id) { tel = ch.telemetry; age = ch.packetAgeSeconds; found = true; }
                const double elapsed = std::chrono::duration<double>(now - calibration.since).count();
                const bool locked = found && receiver.running() && tel.tsLock && age >= 0 && age < 2 && std::isfinite(tel.cfoHz);
                bool done = false, ok = false; std::string why; double mean = 0;
                if (!found || !receiver.running()) { done = true; why = "Capture stopped during the measurement."; }
                else if (calibration.phase == 1) {
                    if (locked) { calibration.phase = 2; calibration.since = now; calibration.sum = 0; calibration.n = 0; calibration.seq = tel.seq; }
                    else if (elapsed > 30) { done = true; why = "The beacon could not lock. Check the dish and the gain, then retry."; }
                } else {
                    if (locked && tel.seq != calibration.seq) { calibration.seq = tel.seq; calibration.sum += tel.cfoHz; ++calibration.n; }
                    if (elapsed >= 5) {
                        done = true;
                        if (calibration.n < 5) why = "The beacon was lost during the measurement. Try again.";
                        else {
                            mean = calibration.sum / calibration.n;
                            if (std::fabs(mean) > 200e3) why = "The measured offset is too large (over 200 kHz): is this really the beacon?";
                            else ok = true;
                        }
                    }
                }
                if (done) {
                    std::string ignored;
                    if (ok) {
                        // the carrier sat `mean` Hz away from where the correction put it: the correction moves by that much
                        const double corrected = receiver.config().correctionHz + mean;
                        receiver.setCorrection(corrected);
                        settings.capture.correctionHz = corrected;
                        const std::string key = selected >= 0 && selected < (int)radios.size() ? radioKey(radios[selected]) : std::string("unknown");
                        bool updated = false;
                        for (auto& c : settings.calibrations) if (c.key == key) { c.correctionHz = corrected; c.when = (long long)std::time(nullptr); updated = true; }
                        if (!updated) settings.calibrations.push_back({key, corrected, (long long)std::time(nullptr)});
                        try { persist(); } catch (const std::exception& e) { std::cerr << e.what() << '\n'; }
                        char text[160]; std::snprintf(text, sizeof text, "Frequency offset %.1f kHz, measured on the beacon (moved by %+.1f kHz)", corrected / 1e3, mean / 1e3);
                        web.setMessage(text);
                    } else { calibration.failure = why; web.setMessage(why); }
                    if (calibration.windowMhz > 0 && receiver.running())   // the RX window goes back, with the new correction
                        receiver.setCenterIf(calibration.windowMhz * 1e6 - receiver.config().lnbHz + receiver.config().correctionHz);
                    receiver.configure(calibration.id, calibration.saved, ignored, true);   // the channel gets its own settings back
                    calibration.phase = 0;
                }
            }
            {
                std::ostringstream o; o.precision(12);
                const auto* known = selected >= 0 && selected < (int)radios.size() ? findCalibration(settings, radioKey(radios[selected])) : nullptr;
                if (calibration.phase) o << "{\"state\":\"running\",\"auto\":" << (calibration.automatic ? "true" : "false") << ",\"step\":" << calibration.phase << "}";
                else if (!calibration.failure.empty()) o << "{\"state\":\"failed\",\"message\":\"" << calibration.failure << "\"}";
                else if (known) o << "{\"state\":\"ok\",\"correctionHz\":" << known->correctionHz << ",\"when\":" << known->when << "}";
                else o << "{\"state\":\"none\"}";
                bool prompt = false;
                const bool eligible = !offsetTried && receiver.running() && !calibration.phase && !optimiser.active() && !known && selected >= 0 && selected < (int)radios.size();
                const ChannelStatus* beacon = nullptr;
                const auto channels = receiver.channels();
                if (eligible) for (const auto& channel : channels)
                    if (channel.config.enabled && std::abs(channel.config.satelliteMhz - 10491.5) < .01 && std::abs(channel.config.symbolRate - 1500000) < 1000 &&
                        channel.telemetry.tsLock && channel.packetAgeSeconds >= 0 && channel.packetAgeSeconds < 1) { beacon = &channel; break; }
                const auto now = std::chrono::steady_clock::now();
                if (!beacon) { beaconStableSince = {}; beaconRadio = -1; }
                else {
                    if (beaconRadio != selected || beaconRevision != beacon->revision || beaconStableSince == std::chrono::steady_clock::time_point{}) {
                        beaconStableSince = now; beaconRadio = selected; beaconRevision = beacon->revision;
                    }
                    // the beacon has been locked for a moment: measure now; if it fails, the next start tries again
                    if (now - beaconStableSince >= std::chrono::seconds(3)) { offsetTried = true; error.clear(); startCalibration(true); if (!error.empty()) std::cerr << error << '\n'; }
                }
                auto json = o.str(); json.pop_back();
                json += std::string(",\"prompt\":") + (prompt ? "true" : "false") + "}";
                web.setCalibration(json);
            }
            if (std::chrono::steady_clock::now() >= nextLoad) {   // once a second
                web.setLoad(LoadMeter::json(loadMeter.sample(), ++loadSeq));
                nextLoad = std::chrono::steady_clock::now() + std::chrono::seconds(1);
            }
            udpOutputs.service(receiver, settings.udpHost, settings.udpBase, settings.udpOutput);
            for (const auto& channel : receiver.channels()) web.setUdpOutput(channel.id, udpOutputs.address(channel.id));
            if (recording && !receiver.running()) recording = false;   // the radio stopped: nothing left to record
            recorder.service(receiver, recording, recordDir);
            if (recording && !recorder.problem().empty()) { web.setNotice(recorder.problem()); recording = false; recorder.service(receiver, false, recordDir); }
            web.setRecording(recorder.json(recording, recordDir));
            web.setUpdate(updates.json());
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        heard.close((long long)std::time(nullptr), true);   // what is on the air now is written too
        updates.stop(); recorder.stopAll(); udpOutputs.stopAll(); publishers.clear(); web.stop(); receiver.stop(); return 0;
    } catch (const std::exception& e) { std::cerr << "SDR-Tiouner: " << e.what() << '\n'; return 1; }
}
