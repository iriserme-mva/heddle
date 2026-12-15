// 0.1.32 (task 00029): the single-home path resolver.
// Tests run with HEDDLE_HOME redirected into a scratch dir (the silent
// harness does the same), then verify the default fallback shape.
#include "heddle/paths.hpp"

#include <doctest/doctest.h>

#include <cstdlib>
#include <fstream>
#include <string>

#if defined(_WIN32)
#define SEP "\\"
#define UPVAR "USERPROFILE"
#else
#define SEP "/"
#define UPVAR "HOME"
#endif

#if defined(_WIN32)
#include <io.h>
#include <direct.h>
static int dirExists(const std::string& d) { return _access(d.c_str(), 0) == 0; }
static void setEnv(const char* k, const char* v) {
    if (v) _putenv_s(k, v); else _putenv_s(k, "");
}
static std::string tmpBase() {
    const char* t = std::getenv("TEMP");
    return std::string(t ? t : ".") + "\\";
}
#else
#include <sys/stat.h>
static int dirExists(const std::string& d) {
    struct stat st;
    return stat(d.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}
static void setEnv(const char* k, const char* v) {
    if (v) setenv(k, v, 1); else unsetenv(k);
}
static std::string tmpBase() { return "/tmp/"; }
#endif

TEST_CASE("paths: HEDDLE_HOME override wins and dirs are created") {
    const std::string tmp = tmpBase() + "heddle_paths_t1";
    setEnv("HEDDLE_HOME", tmp.c_str());
    const std::string sep = SEP;
    CHECK(heddle::paths::root() == tmp);
    CHECK(heddle::paths::logsDir() == tmp + sep + "logs");
    CHECK(heddle::paths::dumpsDir() == tmp + sep + "dumps");
    CHECK(heddle::paths::configsDir() == tmp + sep + "configs");
    CHECK(heddle::paths::chainConfigsDir() == tmp + sep + "configs" + sep + "host");
    CHECK(dirExists(heddle::paths::logsDir()));
    CHECK(dirExists(heddle::paths::dumpsDir()));
    CHECK(dirExists(heddle::paths::configsDir()));
    CHECK(dirExists(heddle::paths::chainConfigsDir()));
    // EXACT file-name contracts (the old find()-style checks let a join()
    // bug through that produced "C:\Users\boimaaHeddle")
    CHECK(heddle::paths::rackSettingsFile()
          == tmp + sep + "configs" + sep + "settings_rack.json");
    const std::string cs = tmp + sep + "configs" + sep + "settings_control.json";
    CHECK(heddle::paths::controlSettingsFile() == cs);
    // 0.1.42 (task 00031 D2): UNIFIED - every slot, 0 included, lives in
    // slot-<N>.json; the old "slot <= 0 -> settings_control.json" special
    // case is gone (legacy settings_control.json is a read-only slot-0
    // fallback inside the control plugin's loader, not in paths). Slot
    // inputs are clamped 0..99 by the caller (slotParam_), so negatives
    // are not part of the contract.
    CHECK(heddle::paths::controlSlotFile(0)
          == tmp + sep + "configs" + sep + "slot-0.json");
    CHECK(heddle::paths::controlSlotFile(2)
          == tmp + sep + "configs" + sep + "slot-2.json");
    CHECK(heddle::paths::hostLogFile(4242)
          == tmp + sep + "logs" + sep + "host-4242.log");
    CHECK(heddle::paths::controlLogFile() == tmp + sep + "logs" + sep + "control.log");
    CHECK(heddle::paths::rackLogFile() == tmp + sep + "logs" + sep + "rack.log");
    CHECK(heddle::paths::loaderLogFile() == tmp + sep + "logs" + sep + "loader.log");
    setEnv("HEDDLE_HOME", nullptr);
}

TEST_CASE("paths: default root is <user profile>\\Heddle (or $HOME/Heddle)") {
    // no HEDDLE_HOME set here
    const std::string r = heddle::paths::root();
    CHECK(!r.empty());
    CHECK(r.find("Heddle") != std::string::npos);
    // EXACT fallback: <USERPROFILE|HOME> + separator + "Heddle"
    const char* up = std::getenv(UPVAR);
    if (up != nullptr && *up != '\0')
        CHECK(r == std::string(up) + SEP + "Heddle");
    CHECK(dirExists(r));
}

TEST_CASE("paths: host log file is written through (round trip)") {
    const std::string tmp = tmpBase() + "heddle_paths_t2";
    setEnv("HEDDLE_HOME", tmp.c_str());
    const std::string f = heddle::paths::hostLogFile(9999);
    {
        std::ofstream out(f, std::ios::trunc);
        out << "roundtrip";
    }
    std::ifstream in(f);
    std::string s;
    std::getline(in, s);
    CHECK(s == "roundtrip");
    setEnv("HEDDLE_HOME", nullptr);
}