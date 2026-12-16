#pragma once

// 0.1.32 (task 00029): ONE user-data home for every Heddle component.
//
//   root = %HEDDLE_HOME% if set and non-empty, else %USERPROFILE%\Heddle
//          (POSIX: $HOME/Heddle)
//
//   root\logs\            host-<pid>.log  control.log  rack.log  loader.log
//   root\dumps\           crash-*.dmp
//   root\configs\         settings_rack.json  settings_control.json  slot-<N>.json
//   root\configs\host\    chain-<prefix>.json  (+ .values.json sidecars)
//
// The legacy surface is GONE (user decision 2026-12-12): HEDDLE_LOGDIR /
// HEDDLE_LOGNAME and the per-component dirs (~\HeddleControl, ~\HeddleBridge,
// ~\HeddleProxy, ~\Documents\Heddle) are no longer read or written. The
// one-shot scripts/dev/migrate_to_heddle_home.ps1 COPIES existing files into
// this layout; the user deletes the old locations by hand.
//
// HEADER-ONLY on purpose: heddle_loader deliberately does NOT link
// heddle_core (raw-OSC design), yet must resolve the same home -- it adds
// core/include to its include path instead. Pure functions (no caching), so
// tests/harnesses can redirect via the env var at any time; hot callers
// (the host's per-log-line path) cache on their own.
//
// Every directory accessor creates its directory on first use.

#include <cstdlib>
#include <string>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/stat.h>
#include <sys/types.h>
#endif

namespace heddle::paths {
namespace detail {

inline std::string envVar(const char* name) {
    const char* v = std::getenv(name);
    return (v != nullptr && *v != '\0') ? std::string(v) : std::string();
}

inline void ensureDir(const std::string& d) {
    if (d.empty()) return;
#if defined(_WIN32)
    ::CreateDirectoryA(d.c_str(), nullptr);  // no-op when it exists
#else
    ::mkdir(d.c_str(), 0755);
#endif
}

inline std::string join(const std::string& a, const std::string& b) {
    if (a.empty()) return b;
    const char s = a.back();
    if (s == '\\' || s == '/') return a + b;
    // BUGFIX 0.1.32: this used to append `s` (the path's LAST CHARACTER)
    // as the separator -- join("C:\Users\boima","Heddle") yielded
    // "C:\Users\boimaaHeddle". Append the platform separator instead.
#if defined(_WIN32)
    return a + "\\" + b;
#else
    return a + "/" + b;
#endif
}

}  // namespace detail

inline std::string root() {
    std::string r = detail::envVar("HEDDLE_HOME");
    if (r.empty()) {
#if defined(_WIN32)
        const std::string up = detail::envVar("USERPROFILE");
        r = up.empty() ? std::string(".\\Heddle") : detail::join(up, "Heddle");
#else
        const std::string up = detail::envVar("HOME");
        r = up.empty() ? std::string("/tmp/Heddle") : detail::join(up, "Heddle");
#endif
    }
    detail::ensureDir(r);
    return r;
}

inline std::string logsDir() {
    const std::string d = detail::join(root(), "logs");
    detail::ensureDir(d);
    return d;
}

inline std::string dumpsDir() {
    const std::string d = detail::join(root(), "dumps");
    detail::ensureDir(d);
    return d;
}

// 00035 live capture mode (00033 P1 folded in): dry/wet match-capture
// windows + refs land here (user-data home, task 00029).
inline std::string matchDir() {
    const std::string d = detail::join(root(), "match");
    detail::ensureDir(d);
    return d;
}

inline std::string configsDir() {
    const std::string d = detail::join(root(), "configs");
    detail::ensureDir(d);
    return d;
}

inline std::string chainConfigsDir() {
    const std::string d = detail::join(configsDir(), "host");
    detail::ensureDir(d);
    return d;
}

inline std::string hostLogFile(int pid) {
    return detail::join(logsDir(), "host-" + std::to_string(pid) + ".log");
}

inline std::string controlLogFile() { return detail::join(logsDir(), "control.log"); }
inline std::string rackLogFile()    { return detail::join(logsDir(), "rack.log"); }
inline std::string loaderLogFile()  { return detail::join(logsDir(), "loader.log"); }

inline std::string rackSettingsFile() {
    return detail::join(configsDir(), "settings_rack.json");
}

inline std::string controlSettingsFile() {
    return detail::join(configsDir(), "settings_control.json");
}

inline std::string controlSlotFile(int slot) {
    // 0.1.42 (task 00031 D2): UNIFIED - every slot, 0 included, lives in
    // slot-<N>.json ("used" = the file exists -> the dropdown glyph). The
    // legacy settings_control.json is a READ-ONLY slot-0 fallback handled
    // by the control plugin's loader; the first save writes slot-0.json.
    return detail::join(configsDir(), "slot-" + std::to_string(slot) + ".json");
}

}  // namespace heddle::paths