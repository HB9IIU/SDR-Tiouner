// The log of stations heard: when a line is written, what is in it, and that a file of another version keeps its columns.
#include "../app/heard_log.h"
#include <algorithm>
#include <cstdio>
#include <string>

static int failures = 0;
static void check(bool ok, const char* what) { if (!ok) { std::printf("FAIL: %s\n", what); ++failures; } }

static std::string read(const std::filesystem::path& p) {
    std::ifstream in(p, std::ios::binary); std::stringstream s; s << in.rdbuf(); return s.str();
}

int main() {
    const auto dir = std::filesystem::temp_directory_path() / "sdrtiouner_heard_test";
    std::filesystem::create_directories(dir);
    const auto file = dir / "heard.csv";
    std::filesystem::remove(file);
    std::filesystem::remove(dir / "listening.csv");

    HeardSample s;
    s.callsign = "F8TRT"; s.name = "F8TRT_Pascal"; s.info = "=SUM(1,2)"; s.mhz = 10496.25; s.symbolRateKs = 333; s.mer = 7;
    const long long t0 = 1796000000;

    HeardLog log;
    log.open(file, "test");
    // 100 s on the air, 10 of them above the beacon, with a gap of a minute that does not split it
    for (int i = 0; i < 50; ++i) { s.dbb = i < 10 ? 1.0 : -2.0; log.feed({s}, t0 + i, "radio, one"); }
    for (int i = 110; i < 160; ++i) { s.dbb = -2.0; log.feed({s}, t0 + i, "radio, one"); }
    check(!std::filesystem::exists(file), "nothing is written while it is on the air");
    check(log.onAirCsv().find("F8TRT") != std::string::npos, "it is listed as on the air");
    log.feed({}, t0 + 159 + HeardLog::kGoneSeconds, "radio, one");
    std::string text = read(file);
    check(text.rfind("start_utc,callsign,", 0) == 0, "the first line names the columns");
    check(text.find(",F8TRT,F8TRT_Pascal,\"'=SUM(1,2)\",160,") != std::string::npos, "callsign, name, harmless text and duration");
    check(text.find(",1.0,10,7.0,10496.250,333,") != std::string::npos, "strongest, seconds too strong, MER, frequency, symbol rate");
    check(text.find("\"radio, one\"") != std::string::npos, "a comma stays inside its field");

    // a short spike above the beacon does not count, and a short transmission is not written
    const auto before = read(file);
    for (int i = 0; i < 5; ++i) log.feed({s}, t0 + 1000 + i, "r");
    log.close(t0 + 2000, true);
    check(read(file) == before, "a few seconds are not worth a line");

    // a file with a column this version does not know, and without some it does: nothing is lost
    { std::ofstream out(file, std::ios::binary | std::ios::trunc); out << "callsign,future,seconds\nOLD1AA,keep,5"; }
    for (int i = 0; i < 30; ++i) log.feed({s}, t0 + 3000 + i, "r");
    log.close(t0 + 3100, true);
    text = read(file);
    check(text.rfind("callsign,future,seconds,start_utc,", 0) == 0, "missing columns are added after the existing ones");
    check(text.find("\nOLD1AA,keep,5\n") != std::string::npos, "the old line is kept, and closed with a line end");
    check(text.find("\nF8TRT,,30,") != std::string::npos, "the new line follows the file's order");
    check(std::filesystem::exists(dir / "heard.csv.backup"), "a copy was made before the header changed");

    // listening periods: one line each, the current one brought up to date; a break of more than a minute starts another
    for (int i = 0; i <= 150; ++i) log.listening(t0 + i);
    for (int i = 500; i <= 530; ++i) log.listening(t0 + i);
    log.close(t0 + 531, true);
    text = read(dir / "listening.csv");
    check(text.rfind("start_utc,end_utc\n", 0) == 0, "the periods file names its columns");
    check(std::count(text.begin(), text.end(), '\n') == 3, "two periods, one line each");
    check(text.find(":53:20Z,") != std::string::npos && text.find(":55:50Z\n") != std::string::npos, "the first period runs from its start to its end");

    std::filesystem::remove_all(dir);
    std::printf(failures ? "%d failure(s)\n" : "ok\n", failures);
    return failures ? 1 : 0;
}
