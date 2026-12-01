#include "dect2/open_url.h"
#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#else
#include <spawn.h>
#include <sys/wait.h>
#include <cerrno>
#include <thread>
extern char** environ;
#endif
namespace dect2 {
void openUrl(const std::string& url) {
#ifdef _WIN32
    ShellExecuteA(nullptr, "open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#else
#ifdef __APPLE__
    const char* command = "/usr/bin/open";
#else
    const char* command = "xdg-open";
#endif
    char* args[] = {const_cast<char*>(command), const_cast<char*>(url.c_str()), nullptr};
    pid_t child;
    posix_spawnattr_t attributes;
    posix_spawnattr_init(&attributes);
#ifdef POSIX_SPAWN_SETSID
    posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETSID);   // closing the terminal or Ctrl+C must not take the browser with it
#endif
    if (posix_spawnp(&child, command, nullptr, &attributes, args, environ) == 0) {
        // the command may stay as long as the browser it started: wait for it aside, not here
        std::thread([child] { while (waitpid(child, nullptr, 0) < 0 && errno == EINTR) {} }).detach();
    }
    posix_spawnattr_destroy(&attributes);
#endif
}
} // namespace dect2
