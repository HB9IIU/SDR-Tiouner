// The load this program puts on the PC: CPU (as a share of the whole machine, all logical cores) and memory of the receiver itself and of the
// helper programs it started (ffmpeg for the browser video, MediaMTX for WebRTC). Called about once a second from the main loop.
#pragma once
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <map>
#include <sstream>
#include <string>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>
#elif defined(__linux__)
#include <filesystem>
#include <fstream>
#include <unistd.h>
#endif

struct LoadSample {
    double receiverPct = 0, ffmpegPct = 0, mediamtxPct = 0;   // share of the whole PC, percent
    double receiverMb = 0, ffmpegMb = 0, mediamtxMb = 0;      // working set
    int processes = 0;
    bool valid = false;
    double totalPct() const { return receiverPct + ffmpegPct + mediamtxPct; }
    double totalMb() const { return receiverMb + ffmpegMb + mediamtxMb; }
};

class LoadMeter {
public:
    LoadSample sample() {
        LoadSample out;
#ifdef _WIN32
        const auto now = std::chrono::steady_clock::now();
        const double dt = std::chrono::duration<double>(now - last_).count();
        SYSTEM_INFO info; GetSystemInfo(&info);
        const double cores = info.dwNumberOfProcessors > 0 ? info.dwNumberOfProcessors : 1;

        struct Entry { DWORD pid, parent; std::wstring exe; };
        std::map<DWORD, Entry> all;
        if (HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0); snap != INVALID_HANDLE_VALUE) {
            PROCESSENTRY32W pe{}; pe.dwSize = sizeof pe;
            for (BOOL ok = Process32FirstW(snap, &pe); ok; ok = Process32NextW(snap, &pe)) all[pe.th32ProcessID] = {pe.th32ProcessID, pe.th32ParentProcessID, pe.szExeFile};
            CloseHandle(snap);
        }
        // this process and everything below it (the helpers are its children)
        const DWORD self = GetCurrentProcessId();
        std::map<DWORD, bool> mine; mine[self] = true;
        for (bool grew = true; grew;) {
            grew = false;
            for (const auto& [pid, e] : all) if (!mine.count(pid) && mine.count(e.parent) && pid != e.parent) { mine[pid] = true; grew = true; }
        }
        std::map<DWORD, uint64_t> cpu;
        for (const auto& [pid, flag] : mine) {
            HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
            if (!h) continue;
            FILETIME created, exited, kernel, user;
            uint64_t used = 0;
            if (GetProcessTimes(h, &created, &exited, &kernel, &user))
                used = ((uint64_t(kernel.dwHighDateTime) << 32) | kernel.dwLowDateTime) + ((uint64_t(user.dwHighDateTime) << 32) | user.dwLowDateTime);   // 100 ns
            PROCESS_MEMORY_COUNTERS counters{}; double mb = 0;
            if (K32GetProcessMemoryInfo(h, &counters, sizeof counters)) mb = counters.WorkingSetSize / 1048576.0;
            CloseHandle(h);
            cpu[pid] = used;
            double pct = 0;
            const auto before = previous_.find(pid);
            if (valid_ && dt > 0.05 && before != previous_.end() && used >= before->second) pct = (used - before->second) / 1e7 / dt / cores * 100.0;
            std::wstring exe = all.count(pid) ? all[pid].exe : L"";
            for (auto& c : exe) c = (wchar_t)towlower(c);
            if (pid == self) { out.receiverPct += pct; out.receiverMb += mb; }
            else if (exe.find(L"ffmpeg") != std::wstring::npos) { out.ffmpegPct += pct; out.ffmpegMb += mb; }
            else if (exe.find(L"mediamtx") != std::wstring::npos) { out.mediamtxPct += pct; out.mediamtxMb += mb; }
            else { out.receiverPct += pct; out.receiverMb += mb; }   // any other helper counts with the receiver
            ++out.processes;
        }
        previous_ = std::move(cpu);
        last_ = now;
        out.valid = valid_;
        valid_ = true;
#elif defined(__linux__)
        const auto now = std::chrono::steady_clock::now();
        const double dt = std::chrono::duration<double>(now - last_).count();
        const double cores = std::max(1L, sysconf(_SC_NPROCESSORS_ONLN)), tick = std::max(1L, sysconf(_SC_CLK_TCK));
        const double pageMb = sysconf(_SC_PAGESIZE) / 1048576.0;

        // /proc/<pid>/stat: "pid (name) state parent ... user system ... resident-pages ..."
        struct Entry { long parent = 0; uint64_t used = 0; long pages = 0; std::string name; };
        std::map<long, Entry> all;
        std::error_code ec;
        for (std::filesystem::directory_iterator it("/proc", ec), end; !ec && it != end; it.increment(ec)) {
            const long pid = std::atol(it->path().filename().c_str());
            if (pid <= 0) continue;
            std::ifstream in(it->path() / "stat");
            std::string line;
            if (!std::getline(in, line)) continue;
            const auto open = line.find('('), close = line.rfind(')');
            if (open == std::string::npos || close == std::string::npos) continue;
            std::istringstream fields(line.substr(close + 1));
            std::string word;
            Entry e; e.name = line.substr(open + 1, close - open - 1);
            for (int field = 3; field <= 24 && fields >> word; ++field) {
                if (field == 4) e.parent = std::atol(word.c_str());
                else if (field == 14 || field == 15) e.used += std::strtoull(word.c_str(), nullptr, 10);
                else if (field == 24) e.pages = std::atol(word.c_str());
            }
            all[pid] = e;
        }
        // this process and the video helpers below it (not the web browser, which may also have been started from here)
        const long self = getpid();
        std::map<long, uint64_t> cpu;
        for (const auto& [pid, e] : all) {
            const bool ffmpeg = e.name == "ffmpeg", mediamtx = e.name == "mediamtx";
            if (pid != self && !((ffmpeg || mediamtx) && e.parent == self)) continue;
            cpu[pid] = e.used;
            double pct = 0;
            const auto before = previous_.find(pid);
            if (valid_ && dt > 0.05 && before != previous_.end() && e.used >= before->second) pct = (e.used - before->second) / tick / dt / cores * 100.0;
            const double mb = e.pages * pageMb;
            if (ffmpeg) { out.ffmpegPct += pct; out.ffmpegMb += mb; }
            else if (mediamtx) { out.mediamtxPct += pct; out.mediamtxMb += mb; }
            else { out.receiverPct += pct; out.receiverMb += mb; }
            ++out.processes;
        }
        previous_ = std::move(cpu);
        last_ = now;
        out.valid = valid_;
        valid_ = true;
#endif
        return out;
    }

    // {"seq":N,"receiver":%,"ffmpeg":%,"mediamtx":%,"total":%,"mb":MB,"receiverMb":..,"ffmpegMb":..,"mediamtxMb":..,"processes":N}
    static std::string json(const LoadSample& s, unsigned seq) {
        std::ostringstream o; o.precision(4);
        o << "{\"seq\":" << seq << ",\"valid\":" << (s.valid ? "true" : "false") << ",\"receiver\":" << s.receiverPct << ",\"ffmpeg\":" << s.ffmpegPct
          << ",\"mediamtx\":" << s.mediamtxPct << ",\"total\":" << s.totalPct() << ",\"mb\":" << s.totalMb() << ",\"receiverMb\":" << s.receiverMb
          << ",\"ffmpegMb\":" << s.ffmpegMb << ",\"mediamtxMb\":" << s.mediamtxMb << ",\"processes\":" << s.processes << "}";
        return o.str();
    }

private:
#ifdef _WIN32
    std::map<DWORD, uint64_t> previous_;
#elif defined(__linux__)
    std::map<long, uint64_t> previous_;
#endif
    std::chrono::steady_clock::time_point last_ = std::chrono::steady_clock::now();
    bool valid_ = false;
};
