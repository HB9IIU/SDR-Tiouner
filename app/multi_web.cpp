#include "version.h"
#include "auto_monitor.h"
#include "service_label.h"
#include "multi_web.h"
#include "multi_web_page.h"
#include "playback_page.h"
#include "magic_eye.h"
#include "multi_bootstrap_css.h"
#include "batc_ws.h"
#include "batc_chat.h"
#include "netcompat.h"
#ifndef _WIN32
#include <fcntl.h>
#endif
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <map>
#include <set>
#include <random>
#include <sstream>
#include <thread>
#include <algorithm>
#include <limits>
#include <cctype>

using namespace dect2;
namespace {
std::string escape(const std::string& input) {
    std::string out;
    for (unsigned char c : input) {
        if (c == '\\' || c == '"') { out += '\\'; out += c; }
        else if (c == '\n') out += "\\n";
        else if (c < 32) out += ' ';
        else out += c;
    }
    return out;
}
bool sendAll(sock_t socket, const void* data, size_t count) {
    const char* bytes = static_cast<const char*>(data);
    while (count) {
#ifdef MSG_NOSIGNAL
        auto written = ::send(socket, bytes, count, MSG_NOSIGNAL);
#else
        auto written = sockSend(socket, bytes, count);
#endif
        if (written <= 0) return false;
        bytes += written; count -= written;
    }
    return true;
}
void timeout(sock_t socket) {
#ifdef _WIN32
    DWORD milliseconds = 1000;
    setsockopt(socket, SOL_SOCKET, SO_RCVTIMEO, (const char*)&milliseconds, sizeof milliseconds);
    setsockopt(socket, SOL_SOCKET, SO_SNDTIMEO, (const char*)&milliseconds, sizeof milliseconds);
#else
    timeval value{1, 0};
    setsockopt(socket, SOL_SOCKET, SO_RCVTIMEO, &value, sizeof value);
    setsockopt(socket, SOL_SOCKET, SO_SNDTIMEO, &value, sizeof value);
#endif
}
// True when SDR-Tiouner itself answers on this port: a second copy was started.
bool answersAsSdrTiouner(int port) {
    sock_t probe = socket(AF_INET, SOCK_STREAM, 0); if (probe == kBadSock) return false;
    timeout(probe);
    sockaddr_in address{}; address.sin_family = AF_INET; address.sin_addr.s_addr = htonl(INADDR_LOOPBACK); address.sin_port = htons(port);
    bool found = false;
    if (connect(probe, (sockaddr*)&address, sizeof address) == 0) {
        const std::string request = "GET /api/state HTTP/1.0\r\nHost: 127.0.0.1:" + std::to_string(port) + "\r\n\r\n";
        if (send(probe, request.data(), (int)request.size(), 0) > 0) {
            std::string reply; char piece[256];   // the headers and the body may arrive in separate pieces
            for (int i = 0; i < 6 && reply.size() < 400 && !found; ++i) {
                const int got = recv(probe, piece, sizeof piece, 0);
                if (got <= 0) break;
                reply.append(piece, got);
                found = reply.find("{\"version\":\"") != std::string::npos;
            }
        }
    }
    sockClose(probe);
    return found;
}
double jsonNumber(double value) { return std::isfinite(value) ? value : 0; }
}
struct MultiWeb::Impl {
    MultiReceiver& receiver;
    BatcSpectrum batc;
    int port = 47321, videoBase = 18900;
    std::string token;
    std::string playbackOwner, playbackPage;
    std::chrono::steady_clock::time_point playbackUntil{};
    // The pages now open (their id and when they were last heard from), the ones that said goodbye, and since when none is left
    std::map<std::string, std::chrono::steady_clock::time_point> openPages;
    std::set<std::string> closedPages;
    std::chrono::steady_clock::time_point lastPageClosed{};
    // Called with the mutex held. The countdown starts only on a goodbye: a minimised page may be heard from just once a minute.
    void notePage(const std::string& client, const std::string& command, std::chrono::steady_clock::time_point now) {
        if (command == "release") {
            if (!openPages.erase(client)) return;
            closedPages.insert(client);
            // a page that vanished without a goodbye (a crashed browser, a sleeping phone) does not count for ever
            for (auto i = openPages.begin(); i != openPages.end();) i = now - i->second > std::chrono::seconds(150) ? openPages.erase(i) : std::next(i);
            if (openPages.empty()) lastPageClosed = now;
        } else if (command == "claim" || (command == "heartbeat" && !closedPages.count(client))) {   // (not a heartbeat still on its way when the page closed)
            closedPages.erase(client);
            openPages[client] = now; lastPageClosed = {};
        }
    }
    sock_t listener = kBadSock;
    std::atomic<bool> running{false};
    std::thread acceptor;
    std::vector<std::thread> workers;
    std::mutex mutex;
    std::condition_variable cv;
    std::deque<sock_t> connections;
    std::vector<sock_t> active;
    std::deque<MultiCommand> commands;
    std::vector<DeviceInfo> radios;
    std::vector<double> lnbs;
    std::atomic<double> decodeRatio{kMinBeaconRatio};
    std::atomic<bool> everRan{false};   // receiving has run since the app started: no countdown to start it by itself any more
   // MHz, one per radio
    std::map<unsigned, std::string> publishers, udpOutputs;
    bool udpEnabled = true; std::string udpHost = "127.0.0.1"; int udpBase = 19000;
    std::string recording = "{\"on\":false}", update = "{\"available\":false}";
    std::string ignored = "[]", gainOptimise = "{}";
    std::string calibration = "{\"state\":\"none\"}", load = "{}";
    std::filesystem::path infoFolder;   // set before the server starts
    std::filesystem::path heardFile;    // likewise
    std::string heardOnAir;             // under the mutex
    int selected = -1; bool radiosScanned = false;   // false until the first scan of the radios has finished
    unsigned radioLists = 0;   // counts the lists handed over: the page waits for a new one after Refresh
    double gain = 30;
    std::string message;
    std::string notice;
    bool noticeCentred = false;
    unsigned noticeSeq = 0;
    explicit Impl(MultiReceiver& r) : receiver(r) {}
    std::string state() {
        std::ostringstream out; out.precision(12);
        const auto config = receiver.config();
        const auto gainState = receiver.gainStatus();
        bool rtlRadio = false, plutoRadio = false;
        { std::lock_guard<std::mutex> lock(mutex); rtlRadio = selected >= 0 && selected < (int)radios.size() && radios[selected].board == "rtlsdr"; plutoRadio = selected >= 0 && selected < (int)radios.size() && radios[selected].board == "pluto"; }
        // the width the PlutoSDR's analog filter really has (0 = not known for this radio): what was asked, at most 95% of the sample rate (as the radio driver sets it)
        const double filterMhz = plutoRadio && receiver.sampleRate() > 0 ? std::min(config.filterHz > 0 ? config.filterHz : 8e6, receiver.sampleRate() * 0.95) / 1e6 : 0;
        if (receiver.running()) everRan = true;
        out << "{\"version\":\"" << SDR_TIOUNER_VERSION << "\",\"beta\":" << (SDR_TIOUNER_BETA ? "true" : "false") << ",\"running\":" << (receiver.running() ? "true" : "false") << ",\"everRan\":" << (everRan ? "true" : "false") << ",\"mirrored\":" << (receiver.mirrored() ? "true" : "false")
            << ",\"sampleRate\":" << receiver.sampleRate() << ",\"usableMhz\":" << receiver.sampleRate() * config.usableHalf * 2 / 1e6 << ",\"filterMhz\":" << filterMhz << ",\"centerMhz\":" << (config.centerIfHz + config.lnbHz - config.correctionHz) / 1e6 << ",\"alignTargets\":[" << receiver.alignTargetsMhz()[0] << ","
              << receiver.alignTargetsMhz()[1] << "," << receiver.alignTargetsMhz()[2] << "]"
            << ",\"rtlRadio\":" << (rtlRadio ? "true" : "false") << ",\"maxChannels\":" << config.maxChannels << ",\"sourceDrops\":" << receiver.sourceDrops()
            << ",\"sourceError\":\"" << escape(receiver.sourceError()) << "\",\"channels\":[";
        auto channels = receiver.channels();
        std::map<unsigned, std::string> publisherCopy, udpCopy;
        { std::lock_guard<std::mutex> lock(mutex); publisherCopy = publishers; udpCopy = udpOutputs; }
        for (size_t i = 0; i < channels.size(); ++i) {
            const auto& ch = channels[i]; const auto& tel = ch.telemetry;
            std::string name, provider;
            if (const auto* service = stationService(ch.transport)) {
                name = service->name;
                provider = service->provider;
            }
            if (i) out << ',';
            out << "{\"id\":" << ch.id << ",\"revision\":" << ch.revision << ",\"frequency\":" << ch.config.satelliteMhz
                << ",\"symbolRate\":" << ch.config.symbolRate / 1000 << ",\"standardHint\":" << ch.config.standard
                << ",\"enabled\":" << (ch.config.enabled ? "true" : "false") << ",\"locked\":" << (receiver.running() && ch.config.enabled && tel.tsLock && ch.packetAgeSeconds >= 0 && ch.packetAgeSeconds < 3 ? "true" : "false")
                << ",\"cfoHz\":" << jsonNumber(tel.cfoHz) << ",\"snr\":" << jsonNumber(tel.snrDb) << ",\"mer\":" << jsonNumber(tel.merDb) << ",\"level\":" << jsonNumber(ch.levelDbfs)
                << ",\"actualSymbolRate\":" << jsonNumber(tel.symbolRate / 1000) << ",\"modulation\":\"" << escape(tel.modulationName)
                << "\",\"fec\":\"" << escape(tel.codeRate) << "\",\"standard\":" << tel.standard
                << ",\"service\":\"" << escape(name) << "\",\"provider\":\"" << escape(provider) << "\",\"codecs\":\"" << escape(stationCodecs(ch.transport)) << "\",\"bitrate\":" << jsonNumber(tel.netBitrate)
                << ",\"packets\":" << tel.packets << ",\"droppedSamples\":" << ch.droppedSamples
                << ",\"tsPackets\":" << ch.transport.totalPackets << ",\"tsCc\":" << ch.transport.ccErrors << ",\"tsTei\":" << ch.transport.teiPackets
                << ",\"lostFrames\":" << (tel.standard == 1 ? tel.rsFailed : tel.bchBad) << ",\"crcErrors\":" << tel.crcErrors
                << ",\"outputRate\":" << ch.outputRate << ",\"videoPort\":" << videoBase + ch.id - 1
                << ",\"error\":\"" << escape(ch.error) << "\",\"publisher\":\"" << escape(publisherCopy[ch.id]) << "\",\"udp\":\"" << escape(udpCopy[ch.id]) << "\"}";
        }
        SpectrumFrame spectrum; receiver.spectrum(spectrum);
        out << "],\"spectrumSeq\":" << spectrum.seq << ",\"spectrum\":[";
        // Peak-preserving grouping for a compact live display (1024 bins).
        for (size_t i = 0; i < spectrum.dbfs.size(); i += 4) {
            if (i) out << ',';
            float maximum = -140;
            for (size_t j = i; j < std::min(i + 4, spectrum.dbfs.size()); ++j) maximum = std::max(maximum, spectrum.dbfs[j]);
            out << jsonNumber(maximum);
        }
        out << "],\"batcSpectrum\":[";
        const auto batcFrame = batc.latest();
        for (size_t i = 0; i < batcFrame.size(); ++i) { if (i) out << ','; out << batcFrame[i]; }
        double batcFloor = 0; const double ratio = decodeRatio;
        out << "],\"batcThreshold\":" << std::llround(stationThreshold(batcFrame, ratio, &batcFloor));
        out << ",\"batcFloor\":" << std::llround(batcFloor) << ",\"decodeRatio\":" << ratio;
        out << ",\"batcConnected\":" << (batc.isConnected() ? "true" : "false");
        { std::lock_guard<std::mutex> lock(mutex);
          out << ",\"ignored\":" << ignored;
          out << ",\"gainOptimise\":" << gainOptimise;
          out << ",\"radiosScanned\":" << (radiosScanned ? "true" : "false") << ",\"radioLists\":" << radioLists << ",\"selectedRadio\":" << selected << ",\"gain\":" << gainState.gain << ",\"autoGain\":" << (gainState.automatic ? "true" : "false")
              << ",\"gainAvailable\":" << (gainState.available ? "true" : "false") << ",\"gainMin\":" << gainState.minimum
              << ",\"gainMax\":" << gainState.maximum << ",\"overloadEvents\":" << gainState.overloads
              << ",\"gainStatus\":\"" << escape(gainState.status) << "\",\"gainDetail\":\"" << escape(gainState.detail) << "\",\"noticeSeq\":" << noticeSeq << ",\"noticeCentred\":" << (noticeCentred ? "true" : "false") << ",\"notice\":\"" << escape(notice) << "\",\"message\":\"" << escape(message)
              << "\",\"udpEnabled\":" << (udpEnabled ? "true" : "false") << ",\"udpHost\":\"" << escape(udpHost) << "\",\"udpBase\":" << udpBase << ",\"correctionHz\":" << config.correctionHz << ",\"calibration\":" << calibration << ",\"load\":" << load << ",\"recording\":" << recording << ",\"update\":" << update <<",\"radios\":[";
          for (size_t i = 0; i < radios.size(); ++i) out << (i ? "," : "") << "{\"id\":" << i << ",\"name\":\"" << escape(radios[i].name) << "\",\"lnb\":" << (i < lnbs.size() ? lnbs[i] : 9750.0) << "}";
          out << "]}"; }
        return out.str();
    }
    void handle(sock_t socket) {
        timeout(socket);
        std::string request; char buffer[2048];
        while (request.find("\r\n\r\n") == std::string::npos && request.size() < 8192) {
            auto count = sockRecv(socket, buffer, sizeof buffer); if (count <= 0) return; request.append(buffer, count);
        }
        auto reply = [&](int code, const char* type, const std::string& body) {
            std::string header = "HTTP/1.1 " + std::to_string(code) + " Result\r\nContent-Type: " + type + "\r\nCache-Control: no-store\r\nConnection: close\r\nContent-Length: " + std::to_string(body.size()) + "\r\n\r\n";
            if (sendAll(socket, header.data(), header.size())) sendAll(socket, body.data(), body.size());
        };
        if (request.find("\r\n\r\n") == std::string::npos) { reply(400, "text/plain", "Invalid request"); return; }
        std::istringstream lines(request); std::string method, target, version; lines >> method >> target >> version;
        std::map<std::string, std::string> headers; std::string line; std::getline(lines, line);
        while (std::getline(lines, line) && line != "\r") {
            auto colon = line.find(':'); if (colon == std::string::npos) continue;
            auto name = line.substr(0, colon); for (auto& c : name) c = (char)std::tolower((unsigned char)c);
            auto value = line.substr(colon + 1); auto first = value.find_first_not_of(" \t");
            value = first == std::string::npos ? "" : value.substr(first); if (!value.empty() && value.back() == '\r') value.pop_back();
            headers[name] = value;
        }
        sockaddr_in local{}, peer{};
#ifdef _WIN32
        int localSize=sizeof local, peerSize=sizeof peer;
#else
        socklen_t localSize=sizeof local, peerSize=sizeof peer;
#endif
        if(getsockname(socket,(sockaddr*)&local,&localSize)!=0||getpeername(socket,(sockaddr*)&peer,&peerSize)!=0) {reply(403,"text/plain","Unknown receiver address");return;}
        const auto ip=ntohl(peer.sin_addr.s_addr);
        const bool privatePeer=(ip>>24)==127||(ip>>24)==10||(ip>>20)==0xAC1||(ip>>16)==0xC0A8||(ip>>16)==0xA9FE;
        char localIp[INET_ADDRSTRLEN]{};inet_ntop(AF_INET,&local.sin_addr,localIp,sizeof localIp);
        const auto suffix=":"+std::to_string(port);
        const bool validHost=headers["host"]==std::string(localIp)+suffix||((ip>>24)==127&&headers["host"]=="localhost"+suffix);
        if (!privatePeer||!validHost) {
            reply(403, "text/plain", "Use this receiver's local or LAN IPv4 address"); return;
        }
        const auto question = target.find('?'); const auto path = target.substr(0, question);
        std::map<std::string, std::string> query;
        if (question != std::string::npos) {
            std::istringstream fields(target.substr(question + 1)); std::string field;
            while (std::getline(fields, field, '&')) { auto equal = field.find('='); if (equal != std::string::npos) query[field.substr(0, equal)] = field.substr(equal + 1); }
        }
        auto number = [&](const std::string& key) {
            auto text = query[key]; char* tail = nullptr; double value = strtod(text.c_str(), &tail);
            return !text.empty() && tail && !*tail && std::isfinite(value) ? value : std::numeric_limits<double>::quiet_NaN();
        };
        if (method == "POST") {
            if (headers["x-onair-control"] != token || headers["origin"] != "http://" + headers["host"]) { reply(403, "text/plain", "Open the receiver page to control reception"); return; }
            if (path.rfind("/api/playback/",0)==0) {
                const auto client=query["client"], page=query["page"];
                if(client.empty()||client.size()>64||!std::all_of(client.begin(),client.end(),[](unsigned char c){return std::isalnum(c)||c=='-';})) {reply(400,"text/plain","Invalid playback client");return;}
                if(path!="/api/playback/release"&&(page!="receiver"&&page!="monitor")) {reply(400,"text/plain","Invalid playback page");return;}
                std::lock_guard<std::mutex> lock(mutex);
                const auto now=std::chrono::steady_clock::now();
                if(now>=playbackUntil){playbackOwner.clear();playbackPage.clear();}
                notePage(client,path.substr(std::string("/api/playback/").size()),now);
                if(path=="/api/playback/claim") {playbackOwner=client;playbackPage=page;playbackUntil=now+std::chrono::seconds(5);}
                else if(path=="/api/playback/heartbeat") {if(playbackOwner==client)playbackUntil=now+std::chrono::seconds(5);}
                else if(path=="/api/playback/release") {if(playbackOwner==client){playbackOwner.clear();playbackPage.clear();}}
                else {reply(404,"text/plain","Unknown playback command");return;}
                reply(200,"application/json",std::string("{\"active\":")+(playbackOwner==client?"true":"false")+",\"page\":\""+playbackPage+"\"}");return;
            }
            MultiCommand command{};
            if (path == "/api/radio/start") {
                double device = number("device");
                { std::lock_guard<std::mutex> lock(mutex);
                  if (!std::isfinite(device) || device != std::floor(device) || device < 0 || device >= (double)radios.size()) { reply(400, "text/plain", "Select a listed radio"); return; } }
                if (receiver.running()) { reply(409, "text/plain", "Stop capture before changing radios"); return; }
                double gain = number("gain");
                if (!std::isfinite(gain) || gain < 0 || gain > 100) { reply(400, "text/plain", "Gain must be from 0 to 100 dB"); return; }
                command.action = MultiCommand::RadioStart; command.device = (int)device; command.gain = gain;
            } else if (path == "/api/lnb") {
                const double device = number("device"), mhz = number("mhz");
                { std::lock_guard<std::mutex> lock(mutex);
                  if (!std::isfinite(device) || device != std::floor(device) || device < 0 || device >= (double)radios.size()) { reply(400, "text/plain", "Select a listed radio"); return; } }
                if (receiver.running()) { reply(409, "text/plain", "Stop receiving before changing the LNB frequency"); return; }
                // below the signal only (an oscillator above 10.5 GHz would mirror the band)
                if (!std::isfinite(mhz) || mhz < 7500 || mhz > 10400) { reply(400, "text/plain", "LNB frequency must be from 7500 to 10400 MHz"); return; }
                command.action = MultiCommand::LnbSet; command.device = (int)device; command.lnbMhz = mhz;
            } else if (path == "/api/calibrate/prompt-seen") {
                const double device = number("device");
                if (!std::isfinite(device) || device != std::floor(device) || device < 0) { reply(400, "text/plain", "Invalid radio"); return; }
                { std::lock_guard<std::mutex> lock(mutex); if (device != selected) { reply(409, "text/plain", "Radio changed"); return; } }
                command.action = MultiCommand::CalibrationPromptSeen; command.device = (int)device;
            } else if (path == "/api/capture/position") {
                const double centre = number("centre");
                const auto targets = receiver.alignTargetsMhz();
                const double lo = std::min(targets[0], targets[2]), hi = std::max(targets[0], targets[2]);
                if (!std::isfinite(centre) || centre < lo - 0.000001 || centre > hi + 0.000001) { reply(400, "text/plain", "RX window centre is outside the available range"); return; }
                command.action = MultiCommand::PositionCapture; command.centreMhz = centre;
            } else if (path == "/api/decode-level") {
                const double ratio = number("ratio");
                if (!std::isfinite(ratio) || ratio < 0.15 || ratio > 0.95) { reply(400, "text/plain", "Decode level is outside the range"); return; }
                command.action = MultiCommand::DecodeSet; command.decodeRatio = ratio;
            } else if (path == "/api/ignore") {
                const double mhz = number("frequency"), ignore = number("ignore");
                if (!std::isfinite(mhz) || mhz < 10490.5 || mhz > 10499.5 || (ignore != 0 && ignore != 1)) { reply(400, "text/plain", "Invalid station"); return; }
                command.action = MultiCommand::IgnoreSet; command.centreMhz = mhz; command.ignore = ignore == 1;
            } else if (path == "/api/capture/align") {
                const auto mode = number("mode");
                if (mode != 0 && mode != 1 && mode != 2) { reply(400, "text/plain", "Align must be left, centre or right"); return; }
                command.action = MultiCommand::AlignCapture; command.align = (int)mode;
            } else if (path == "/api/gain") {
                const auto gain = number("gain"), automatic = number("automatic");
                if (!std::isfinite(gain) || gain < 0 || gain > 100 || (automatic != 0 && automatic != 1)) { reply(400,"text/plain","Invalid gain mode or gain"); return; }
                command.action = MultiCommand::GainSet; command.gain = gain; command.automaticGain = automatic == 1;
            } else if (path == "/api/radio/stop") command.action = MultiCommand::RadioStop;
            else if (path == "/api/radio/refresh") {
                if (receiver.running()) { reply(409, "text/plain", "Stop capture before refreshing radios"); return; }
                command.action = MultiCommand::RadioRefresh;
            } else if (path == "/api/channel" || path == "/api/channel/create") {
                double id = number("id"), frequency = number("frequency"), sr = number("symbolRate"), standard = number("standard"), enabled = number("enabled");
                if (!std::isfinite(frequency) || !std::isfinite(sr) || !std::isfinite(standard) || standard != std::floor(standard) || standard < 0 || standard > 2 || (enabled != 0 && enabled != 1) || frequency < 10490.5 || frequency > 10499.5 || sr < 25 || sr > 4000) { reply(400, "text/plain", "Invalid channel parameters"); return; }
                command.channel = {frequency, sr * 1000, (int)standard, enabled == 1};
                if (path == "/api/channel/create") command.action = MultiCommand::ChannelCreate;
                else {
                    if (!std::isfinite(id) || id < 1 || id > 100000 || id != std::floor(id)) { reply(400, "text/plain", "Invalid channel ID"); return; }
                    command.action = MultiCommand::ChannelSet; command.id = (unsigned)id;
                    // two running channels must not receive the same station
                    if (enabled == 1)
                        for (const auto& other : receiver.channels())
                            if (other.id != command.id && other.config.enabled && std::fabs(other.config.satelliteMhz - frequency) < 0.05) {
                                reply(409, "text/plain", "This station already has a channel"); return;
                            }
                }
            } else if (path == "/api/udp") {
                // where the untouched TS goes: an IPv4 address (this PC, another PC, or a multicast group) and the first port
                const std::string host = query["host"]; const double port = number("port"), enabled = number("enabled");
                in_addr parsed{};
                if (host.empty() || host.size() > 15 || inet_pton(AF_INET, host.c_str(), &parsed) != 1 || parsed.s_addr == 0 || parsed.s_addr == 0xFFFFFFFFu) { reply(400, "text/plain", "Enter an IPv4 address such as 192.168.1.50"); return; }
                if (!std::isfinite(port) || port != std::floor(port) || port < 1024 || port > 65000 || (enabled != 0 && enabled != 1)) { reply(400, "text/plain", "Invalid port (1024-65000)"); return; }
                command.action = MultiCommand::UdpSet; command.udpHost = host; command.udpPort = (int)port; command.udpEnabled = enabled == 1;
            } else if (path == "/api/gain/optimise") {
                if (!receiver.running()) { reply(409, "text/plain", "Start receiving first: the beacon is needed"); return; }
                command.action = MultiCommand::GainOptimise;
                const double cancel = number("cancel");
                command.cancel = cancel == 1;
                command.beaconOn = number("beacon") == 1;
            } else if (path == "/api/mirror") {
                const double on = number("on");
                if (on != 0 && on != 1) { reply(400, "text/plain", "Invalid spectrum switch"); return; }
                if (!receiver.running()) { reply(409, "text/plain", "Start receiving first"); return; }
                command.action = MultiCommand::MirrorSet; command.mirrored = on == 1;
            } else if (path == "/api/calibrate") {
                if (!receiver.running()) { reply(409, "text/plain", "Start receiving first: the measurement needs the beacon"); return; }
                command.action = MultiCommand::Calibrate;
            } else if (path == "/api/record/open") command.action = MultiCommand::RecordOpen;   // shows the recordings folder on this PC
            else if (path == "/api/record") {
                const double enabled = number("enabled");
                if (enabled != 0 && enabled != 1) { reply(400, "text/plain", "Invalid recording switch"); return; }
                if (enabled == 1 && !receiver.running()) { reply(409, "text/plain", "Start receiving first: there is nothing to record"); return; }
                command.action = MultiCommand::RecordSet; command.record = enabled == 1;
            } else if (path == "/api/reset") command.action = MultiCommand::ResetSettings;
            else if (path == "/api/shutdown") command.action = MultiCommand::Shutdown;
            else { reply(404, "text/plain", "Unknown command"); return; }
            { std::lock_guard<std::mutex> lock(mutex);
              if (commands.size() >= 16) { reply(409, "text/plain", "Receiver commands are busy"); return; }
              commands.push_back(command); }
            reply(202, "application/json", "{\"accepted\":true}"); return;
        }
        if (method != "GET") { reply(405, "text/plain", "GET or POST required"); return; }
        if(path=="/assets/magic-eye.js") {reply(200,"application/javascript",magicEyeScript);return;}
        // the stations heard: the file, then "#on-air" and the transmissions still going on, then "#listening" and the periods listened
        if (path == "/api/heard") {
            std::ostringstream content;
            { std::ifstream file(heardFile, std::ios::binary); if (file) content << file.rdbuf(); }
            content << "\n#on-air\n";
            { std::lock_guard<std::mutex> lock(mutex); content << heardOnAir; }
            content << "\n#listening\n";
            { std::ifstream file(heardFile.parent_path() / "listening.csv", std::ios::binary); if (file) content << file.rdbuf(); }
            reply(200, "text/plain; charset=utf-8", content.str()); return;
        }
        // the "Tested radios" page: plain files of its one folder (a name with letters, digits, - and . only: nothing outside it)
        if (path.rfind("/tested-devices/", 0) == 0) {
            std::string name = path.substr(std::string("/tested-devices/").size());
            if (name.empty()) name = "index.html";
            const bool plain = name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-.") == std::string::npos && name[0] != '.';
            const auto dot = name.rfind('.');
            const std::string ext = dot == std::string::npos ? "" : name.substr(dot + 1);
            const char* type = ext == "html" ? "text/html; charset=utf-8" : ext == "jpg" ? "image/jpeg" : ext == "png" ? "image/png" : nullptr;
            if (plain && type) {
                std::ifstream file(infoFolder / name, std::ios::binary);
                if (file) { std::ostringstream content; content << file.rdbuf(); reply(200, type, content.str()); return; }
            }
            reply(404, "text/plain", "Not found"); return;
        }
        if(path=="/assets/playback.js") {reply(200,"application/javascript",playbackScript);return;}
        if (path == "/" || path == "/receiver") {
            std::string page = multiWebPage; auto offset = page.find("__CONTROL_TOKEN__"); page.replace(offset, 17, token);
            reply(200, "text/html; charset=utf-8", page); return;
        }
        if (path == "/api/state") { reply(200, "application/json", state()); return; }
        if (path == "/assets/batc-chat.js") { reply(200, "text/javascript; charset=utf-8", batcChatScript); return; }
        if (path == "/assets/bootstrap.css") { reply(200, "text/css; charset=utf-8", multiBootstrapCss); return; }
        if (path.rfind("/stream/", 0) == 0) {
            char* tail = nullptr; auto id = strtoul(path.c_str() + 8, &tail, 10);
            if (!tail || *tail || id < 1 || id > 100000) { reply(400, "text/plain", "Invalid channel"); return; }
            auto stream = receiver.subscribe((unsigned)id);
            if (!stream) { reply(409, "text/plain", "Channel stopped or subscriber limit reached"); return; }
            int one = 1; setsockopt(socket, IPPROTO_TCP, TCP_NODELAY, (const char*)&one, sizeof one);
            std::string header = "HTTP/1.0 200 OK\r\nContent-Type: video/mp2t\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n";
            if (!sendAll(socket, header.data(), header.size())) return;
            while (running) {
                std::vector<uint8_t> packets;
                { std::unique_lock<std::mutex> lock(stream->mutex);
                  stream->cv.wait_for(lock, std::chrono::milliseconds(200), [&] { return stream->closed || !stream->queue.empty() || !running; });
                  if (stream->closed) break;
                  if (!stream->queue.empty()) { packets = std::move(stream->queue.front()); stream->queue.pop_front(); stream->bytes -= packets.size(); } }
                if (!packets.empty() && !sendAll(socket, packets.data(), packets.size())) break;
                if (packets.empty() && sockPeekClosed(socket) == 0) break;
            }
            { std::lock_guard<std::mutex> lock(stream->mutex); stream->closed = true; }
            return;
        }
        reply(404, "text/plain", "Not found");
    }
};
MultiWeb::MultiWeb(MultiReceiver& receiver) : p_(std::make_unique<Impl>(receiver)) {}
MultiWeb::~MultiWeb() { stop(); }
bool MultiWeb::pagesClosed(std::chrono::seconds wait) const {
    std::lock_guard<std::mutex> lock(p_->mutex);
    return p_->lastPageClosed != std::chrono::steady_clock::time_point{} && std::chrono::steady_clock::now() - p_->lastPageClosed >= wait;
}
bool MultiWeb::start(int port, int videoBase, std::string& error) {
    stop(); netInit(); p_->port = port; p_->videoBase = videoBase;
    std::random_device random; p_->token.clear();
    for (int i = 0; i < 4; ++i) { char text[9]; snprintf(text, sizeof text, "%08x", (unsigned)random()); p_->token += text; }
    p_->listener = socket(AF_INET, SOCK_STREAM, 0); sockaddr_in address{};
    address.sin_family = AF_INET; address.sin_addr.s_addr = htonl(INADDR_ANY); address.sin_port = htons(port);
#ifndef _WIN32
    // Linux and macOS keep a just-closed port busy for about a minute: without this a quick restart fails. (A port that another program
    // is listening on is still refused. Not on Windows, where the same option would let two programs share the port.)
    const int reuse = 1;
    if (p_->listener != kBadSock) setsockopt(p_->listener, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof reuse);
#endif
#ifndef _WIN32
    if (p_->listener != kBadSock) fcntl(p_->listener, F_SETFD, FD_CLOEXEC);   // not for the browser and the helpers started from here
#endif
    if (p_->listener == kBadSock || bind(p_->listener, (sockaddr*)&address, sizeof address) != 0 || listen(p_->listener, 16) != 0) {
        if (p_->listener != kBadSock) sockClose(p_->listener); p_->listener = kBadSock;
        error = answersAsSdrTiouner(port) ? "Already running at http://127.0.0.1:" + std::to_string(port) + "/ : use that one, or close it first."
                                          : "Cannot open local web port " + std::to_string(port) + " (another program may be using it)";
        return false;
    }
    p_->running = true;
    p_->batc.start();
    const size_t workerCount = std::max<size_t>(8, p_->receiver.config().maxChannels + 4);
    for (size_t i = 0; i < workerCount; ++i) p_->workers.emplace_back([this] {
        while (p_->running) {
            sock_t socket;
            { std::unique_lock<std::mutex> lock(p_->mutex); p_->cv.wait(lock, [&] { return !p_->running || !p_->connections.empty(); });
              if (!p_->running) break;
              socket = p_->connections.front(); p_->connections.pop_front(); p_->active.push_back(socket); }
            try { p_->handle(socket); } catch (...) {} // a failed request cannot terminate DSP
            { std::lock_guard<std::mutex> lock(p_->mutex); p_->active.erase(std::remove(p_->active.begin(), p_->active.end(), socket), p_->active.end()); sockClose(socket); }
        }
    });
    p_->acceptor = std::thread([this] {
        while (p_->running) {
            auto socket = accept(p_->listener, nullptr, nullptr); if (socket == kBadSock) break;
#ifndef _WIN32
            fcntl(socket, F_SETFD, FD_CLOEXEC);
#endif
            std::lock_guard<std::mutex> lock(p_->mutex);
            if (!p_->running || p_->connections.size() >= 24) sockClose(socket);
            else { p_->connections.push_back(socket); p_->cv.notify_one(); }
        }
    }); return true;
}
void MultiWeb::stop() {
    p_->running = false;
    if (p_->listener != kBadSock) { sockShutdown(p_->listener); sockClose(p_->listener); }
    if (p_->acceptor.joinable()) p_->acceptor.join(); p_->listener = kBadSock;
    { std::lock_guard<std::mutex> lock(p_->mutex); for (auto socket : p_->active) sockShutdown(socket);
      for (auto socket : p_->connections) sockClose(socket); p_->connections.clear(); }
    p_->cv.notify_all(); for (auto& worker : p_->workers) if (worker.joinable()) worker.join(); p_->workers.clear();
    p_->batc.stop();
}
bool MultiWeb::takeCommand(MultiCommand& command) {
    std::lock_guard<std::mutex> lock(p_->mutex); if (p_->commands.empty()) return false;
    command = p_->commands.front(); p_->commands.pop_front(); return true;
}
void MultiWeb::setInfoFolder(const std::filesystem::path& folder) { p_->infoFolder = folder; }
void MultiWeb::setHeardFile(const std::filesystem::path& file) { p_->heardFile = file; }
void MultiWeb::setHeardOnAir(const std::string& csv) { std::lock_guard<std::mutex> lock(p_->mutex); p_->heardOnAir = csv; }
void MultiWeb::setRadios(const std::vector<DeviceInfo>& radios, int selected, double gain) { std::lock_guard<std::mutex> lock(p_->mutex); p_->radios = radios; p_->selected = selected; p_->radiosScanned = true; ++p_->radioLists; p_->gain = gain; }
void MultiWeb::setDecodeRatio(double ratio) { p_->decodeRatio = ratio; }
void MultiWeb::setGainOptimise(const std::string& json) { std::lock_guard<std::mutex> lock(p_->mutex); p_->gainOptimise = json; }
void MultiWeb::setLnbs(const std::vector<double>& mhz) { std::lock_guard<std::mutex> lock(p_->mutex); p_->lnbs = mhz; }
void MultiWeb::setMessage(const std::string& message) { std::lock_guard<std::mutex> lock(p_->mutex); p_->message = message; }
void MultiWeb::setNotice(const std::string& text, bool centred) { std::lock_guard<std::mutex> lock(p_->mutex); p_->notice = text; p_->noticeCentred = centred; ++p_->noticeSeq; }
void MultiWeb::setPublisher(unsigned id, const std::string& status) { std::lock_guard<std::mutex> lock(p_->mutex); p_->publishers[id] = status; }
void MultiWeb::setUdpOutput(unsigned id, const std::string& address) { std::lock_guard<std::mutex> lock(p_->mutex); p_->udpOutputs[id] = address; }
void MultiWeb::setLoad(const std::string& json) { std::lock_guard<std::mutex> lock(p_->mutex); p_->load = json; }
void MultiWeb::setCalibration(const std::string& json) { std::lock_guard<std::mutex> lock(p_->mutex); p_->calibration = json; }
void MultiWeb::setUdpSettings(bool enabled, const std::string& host, int basePort) { std::lock_guard<std::mutex> lock(p_->mutex); p_->udpEnabled = enabled; p_->udpHost = host; p_->udpBase = basePort; }
std::vector<uint16_t> MultiWeb::batcFrame() const { return p_->batc.latest(); }
void MultiWeb::setIgnored(const std::string& json) { std::lock_guard<std::mutex> lock(p_->mutex); p_->ignored=json; }
void MultiWeb::setRecording(const std::string& json) { std::lock_guard<std::mutex> lock(p_->mutex); p_->recording = json; }
void MultiWeb::setUpdate(const std::string& json) { std::lock_guard<std::mutex> lock(p_->mutex); p_->update = json; }
