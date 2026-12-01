#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

// The stations heard: one line per transmission in heard.csv beside the settings, so the program folder holds everything.
// The file's first line names the columns. Later versions only ADD columns; lines are written in the order of the file's own header, so a
// file from a newer version keeps its columns when an older one adds to it.
// Called only by the receiver control loop.

// What is seen of one station, once a second while it is received
struct HeardSample {
    std::string callsign, name, info, mode, codecs;   // callsign: cleaned up; name and info: as the station sends them
    double mhz = 0, symbolRateKs = 0;
    double dbb = std::nan("");   // strength against the beacon on the BATC spectrum; NaN: not known
    double mer = 0;
};

class HeardLog {
public:
    static constexpr long long kGoneSeconds = 180;   // back within this: still the same transmission
    static constexpr int kWorthSeconds = 20;         // received for less: not written
    static constexpr double kOverDb = .2;            // this much above the beacon counts as too strong (as the page flags it)
    static constexpr int kOverLooks = 3;             // ... when it stays there for this many looks in a row

    static const std::vector<std::string>& columns() {
        static const std::vector<std::string> names{"start_utc", "callsign", "name", "info", "seconds", "avg_dbb", "max_dbb", "over_seconds",
                                                    "avg_mer", "mhz", "sr_ks", "mode", "codecs", "radio", "app"};
        return names;
    }

    void open(const std::filesystem::path& file, std::string appVersion) { path_ = file; app_ = std::move(appVersion); }

    // One look, about once a second: what is received now. now: unix seconds.
    void feed(const std::vector<HeardSample>& samples, long long now, const std::string& radio) {
        for (const auto& s : samples) {
            const std::string key = s.callsign.empty() ? s.name : s.callsign;
            if (key.empty()) continue;
            auto& t = open_[key];
            if (t.looks && now <= t.last) continue;   // the same station on two channels
            if (!t.looks) t.start = now;
            t.last = now; ++t.looks; t.sample = s; t.radio = radio;
            if (std::isfinite(s.dbb)) {
                t.max = t.strengths ? std::max(t.max, s.dbb) : s.dbb; t.sum += s.dbb; ++t.strengths;
                t.overRun = s.dbb >= kOverDb ? t.overRun + 1 : 0;
                if (t.overRun == kOverLooks) t.over += kOverLooks;
                else if (t.overRun > kOverLooks) ++t.over;
            } else t.overRun = 0;
            t.merSum += s.mer;
        }
        close(now, false);
    }

    // Call about once a second while receiving. listening.csv gets one line per period (from, to), so that a time without a station can be
    // told from a time when nothing was listening. The current line is brought up to date once a minute.
    void listening(long long now) {
        if (!from_ || now - to_ > 60 || now < to_) { saveListening(); from_ = now; at_ = -1; saved_ = 0; }
        to_ = now;
        if (now - saved_ >= 60) { saveListening(); saved_ = now; }
    }

    // Writes the transmissions that have ended; all: also the ones still on the air (the program is closing)
    void close(long long now, bool all) {
        for (auto it = open_.begin(); it != open_.end();) {
            if (!all && now - it->second.last < kGoneSeconds) { ++it; continue; }
            if (it->second.looks >= kWorthSeconds) waiting_.push_back(row(it->second));
            it = open_.erase(it);
        }
        write();
        if (all) saveListening();
    }

    // The transmissions still going on, as a small CSV of their own with the same columns
    std::string onAirCsv() const {
        std::string out = line(columns());
        for (const auto& entry : open_) {
            if (entry.second.looks < kWorthSeconds) continue;
            const auto values = row(entry.second);
            std::vector<std::string> cells;
            for (const auto& name : columns()) cells.push_back(values.at(name));
            out += line(cells);
        }
        return out;
    }

private:
    struct Open {
        long long start = 0, last = 0;
        int looks = 0, strengths = 0, over = 0, overRun = 0;
        double sum = 0, max = 0, merSum = 0;
        HeardSample sample;
        std::string radio;
    };
    using Row = std::map<std::string, std::string>;

    static std::string utc(long long seconds) {
        const std::time_t time = (std::time_t)seconds;
        std::tm parts{};
#ifdef _WIN32
        gmtime_s(&parts, &time);
#else
        gmtime_r(&time, &parts);
#endif
        char text[32]; std::strftime(text, sizeof text, "%Y-%m-%dT%H:%M:%SZ", &parts);
        return text;
    }

    // Replaces the current period's line, which is the last one; the lines before it are never rewritten
    void saveListening() {
        if (!from_ || path_.empty()) return;
        const auto file = path_.parent_path() / "listening.csv";
        std::error_code ec;
        long long size = std::filesystem::exists(file, ec) ? (long long)std::filesystem::file_size(file, ec) : 0;
        if (ec) return;
        if (at_ >= 0 && at_ <= size) {
            std::filesystem::resize_file(file, (std::uintmax_t)at_, ec);
            if (ec) return;
            size = at_;
        }
        bool complete = true;
        if (size) { std::ifstream in(file, std::ios::binary); in.seekg(-1, std::ios::end); complete = in.get() == '\n'; }
        std::ofstream out(file, std::ios::binary | std::ios::app);
        if (!out) return;
        const std::string head = size ? (complete ? "" : "\n") : "start_utc,end_utc\n";
        out << head << utc(from_) << ',' << utc(to_) << '\n';
        out.flush();
        if (out) at_ = size + (long long)head.size();
    }

    static std::string number(double value, int decimals) {
        char text[32]; std::snprintf(text, sizeof text, "%.*f", decimals, value); return text;
    }
    // Text sent by a station: no line ends, and nothing a spreadsheet would take for a formula
    static std::string safe(std::string text) {
        for (auto& c : text) if ((unsigned char)c < 32) c = ' ';
        if (!text.empty() && std::string("=+-@").find(text[0]) != std::string::npos) text.insert(0, 1, '\'');
        return text;
    }
    static std::string line(const std::vector<std::string>& cells) {
        std::string out;
        for (size_t i = 0; i < cells.size(); ++i) {
            if (i) out += ',';
            if (cells[i].find_first_of(",\"") == std::string::npos) { out += cells[i]; continue; }
            out += '"';
            for (char c : cells[i]) { if (c == '"') out += '"'; out += c; }
            out += '"';
        }
        return out + "\n";
    }
    static std::vector<std::string> split(const std::string& text) {
        std::vector<std::string> cells(1);
        bool quoted = false;
        for (size_t i = 0; i < text.size(); ++i) {
            const char c = text[i];
            if (c == '"') { if (quoted && i + 1 < text.size() && text[i + 1] == '"') { cells.back() += '"'; ++i; } else quoted = !quoted; }
            else if (c == ',' && !quoted) cells.emplace_back();
            else if (c != '\r') cells.back() += c;
        }
        return cells;
    }

    Row row(const Open& t) const {
        const auto& s = t.sample;
        return {{"start_utc", utc(t.start)}, {"callsign", safe(s.callsign)}, {"name", safe(s.name)}, {"info", safe(s.info)},
                {"seconds", std::to_string(t.last - t.start + 1)},
                {"avg_dbb", t.strengths ? number(t.sum / t.strengths, 1) : ""}, {"max_dbb", t.strengths ? number(t.max, 1) : ""},
                {"over_seconds", std::to_string(t.over)}, {"avg_mer", number(t.looks ? t.merSum / t.looks : 0, 1)},
                {"mhz", number(s.mhz, 3)}, {"sr_ks", number(s.symbolRateKs, 0)}, {"mode", safe(s.mode)}, {"codecs", safe(s.codecs)},
                {"radio", safe(t.radio)}, {"app", app_}};
    }

    // The file's header. A file without some of our columns (an older version's) gets them added at the end, after a copy of it is made.
    // Empty when the file cannot be read or written now.
    std::vector<std::string> header() {
        std::error_code ec;
        if (!std::filesystem::exists(path_, ec) || std::filesystem::file_size(path_, ec) == 0) {
            std::ofstream out(path_, std::ios::binary);
            out << line(columns());
            return out ? columns() : std::vector<std::string>{};
        }
        std::ifstream in(path_, std::ios::binary);
        std::string first;
        if (!std::getline(in, first)) return {};
        if (first.rfind("\xEF\xBB\xBF", 0) == 0) first.erase(0, 3);
        auto names = split(first);
        bool added = false;
        for (const auto& name : columns())
            if (std::find(names.begin(), names.end(), name) == names.end()) { names.push_back(name); added = true; }
        if (!added) return names;
        std::stringstream rest;
        rest << in.rdbuf();
        in.close();
        auto backup = path_; backup += ".backup";
        if (!std::filesystem::copy_file(path_, backup, std::filesystem::copy_options::overwrite_existing, ec)) return {};
        std::ofstream out(path_, std::ios::binary | std::ios::trunc);
        out << line(names) << rest.str();
        return out ? names : std::vector<std::string>{};
    }

    // Lines that cannot be written now (the file is open in a spreadsheet that locks it) wait for the next time
    void write() {
        if (waiting_.empty() || path_.empty()) return;
        const auto names = header();
        if (names.empty()) return;
        bool complete = true;   // a line cut short by a power cut must not swallow the next one
        {
            std::ifstream in(path_, std::ios::binary | std::ios::ate);
            if (in && in.tellg() > 0) { in.seekg(-1, std::ios::end); complete = in.get() == '\n'; }
        }
        std::ofstream out(path_, std::ios::binary | std::ios::app);
        if (!out) return;
        if (!complete) out << '\n';
        for (const auto& values : waiting_) {
            std::vector<std::string> cells;
            for (const auto& name : names) { const auto found = values.find(name); cells.push_back(found == values.end() ? "" : found->second); }
            out << line(cells);
        }
        out.flush();
        if (out) waiting_.clear();
    }

    std::filesystem::path path_;
    std::string app_;
    std::map<std::string, Open> open_;   // by callsign, else by the name sent
    std::vector<Row> waiting_;
    long long from_ = 0, to_ = 0, saved_ = 0, at_ = -1;   // the listening period; at_: where its line starts in the file
};
