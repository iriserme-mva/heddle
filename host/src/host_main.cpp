// heddle-host — the standalone live JUCE VST3 chain host.
//
//   heddle-host <chain.json> [--audio null|system|ring] [--device NAME]
//             [--ring PREFIX] [--osc-port N] [--duration SECONDS]
//             [--gui] [--version]
//
// Loads the chain described by the config JSON, instantiates the plugins
// via JuceBackend, and runs them live:
//
//   * --audio system (default): a real output device via AudioDeviceManager;
//     the JUCE audio callback drives the chain at the device's rate/block.
//   * --audio null: no audio device is touched; a software clock thread
//     drives the chain at the config's sample rate / block size. Used for
//     headless (CI) testing and OSC-only use.
//   * --audio ring: no audio device is touched; instead the host owns two
//     named shared-memory audio rings (PREFIX.in / PREFIX.out, default
//     heddle.bridge.in / heddle.bridge.out) and a pump thread. The HeddleRack
//     VST3 (or the bridge round-trip test) writes interleaved float32 frames
//     into PREFIX.in and reads the processed audio back from PREFIX.out. The
//     pump paces the chain at the config's sample rate / block size, exactly
//     one ring block at a time. This is the audio path the DAW-facing bridge
//     VST3 uses.
//
// OSC control protocol (see docs/OSC.md; the same framing core/src/osc.cpp
// implements for the offline tooling — every message is carried with a
// 4-byte big-endian length header, which the core's OscUdp adds/strips):
//
//   /chain/query                           -> /reply/chain (one string; one
//                                            line per slot:
//                                            "index<TAB>slotId<TAB>path<TAB>enabled")
//   /chain/<slot>/<param>  (no args)       -> /reply/<slot>/<param> ... (one
//                                            string line per param:
//                                            "id<TAB>title<TAB>norm<TAB>min<TAB>max<TAB>steps<TAB>kind")
//   /chain/<slot>/<param>  (float)         set param by name
//                                            -> /reply/<slot>/<param> (float ack)
//   /chain/<slot>/<param>  (int id, float) set param by id
//                                            -> /reply/<slot>/<param> (float ack)
//   /chain/<slot>/reset                    reset one slot to plugin defaults
//                                            -> /status (string)
//   /chain/reset                           reset all slots -> /status
//   /chain/apply    (string path)          hot-(re)load a config file
//   /chain/config   (string json)          hot-(re)load config from JSON text
//   /chain/status                          -> /reply/status (host status line)
//   /chain/quit                            -> /reply/status "quitting" + exit 0
//   /chain/<slot>/note   (int key[,vel])   00041: latch a MIDI note (held
//                                            until notoff) -> /reply/note
//   /chain/<slot>/notoff [int key]         00041: release the latched note
//                                            (v1: any key clears it) -> /reply/note
//   /chain/<slot>/trig   (key,vel,dur_ms)  00041: one-shot note, auto note-off
//                                            -> /reply/note
//   /chain/{note,notoff,trig}              00041: same, broadcast to every
//                                            enabled slot (rack DAW feed)
//   /heddle/vst-down  [who, chainPrefix] auto
//                         -> the bridge plugin of this chain reported it is
//                            gone (unloaded from the DAW, or its editor
//                            closed). The control plugin stays SILENT by
//                            design (user spec 2026-12-09: it may be
//                            restarted freely). chainPrefix must equal this
//                            host's --ring prefix, else ignored (another
//                            chain's host). auto=1 -> close now, no
//                            confirmation; auto=0 -> console Y/N prompt with
//                            a 30 s timeout (timeout = stay open).
//   closehost.txt next to the host exe -> unconditional close (polled every
//                            500 ms, file deleted on detection; works with
//                            no console at all).
//
//   /change/<slot>/<param>                 push: the plugin changed a param itself
//
// Threading model
// ---------------
// The audio side (device callback, or the null/ring pump thread) NEVER
// waits or skips on message-thread activity. Parameter changes are
// lock-free end to end: an OSC/GUI set calls the backend's
// setValueNotifyingHost from the message thread, which JUCE's VST3 host
// wrapper turns into atomic cached-value stores + a thread-safe
// parameter-dispatcher queue; the audio callback drains that queue into
// VST3 IParameterChanges at the top of each process() and the plugin
// latches the values inside its own process context. No shared lock
// exists on the param path — the same model every DAW host uses, so a
// param write mid-block can never stall, skip, or silence an audio
// block. Continuous param adjustment costs the audio path ~0
// (measured: see docs/PERFORMANCE.md).
//
// The ONE cross-thread meeting point is structural change (hot-apply:
// config swap / plugin (re)load, which destroys/recreates plugin
// instances). For those, the message thread calls quiesceAudio() — it
// spins until the in-flight audio block completes (bounded by one block,
// ~1-21 ms), then performs the swap while no callback can be running.
// The audio thread never waits for the message thread.
//
// Shared state after the rework:
//   * cfg_ / curve tables / chain model: written only on the message
//     thread, and only after quiesceAudio(); the audio callback reads
//     cfg_.slots concurrently (concurrent reads are fine; the only
//     writer quiesces first).
//   * backend_ param calls (setParams/paramValue/setValue): JUCE
//     thread-safe (atomics + dispatcher), callable from either thread.
//   * backend_.process / setProcessSpec: audio thread; setProcessSpec
//     only on spec change (first block / device change).
//   * chainFrame_: atomic, audio thread increments, message thread reads
//     (status line, curve evaluation).
//   * work buffers + ring scratch: audio thread only.
//
// An OSC set marks the param "user-locked": curve automation stops
// touching it until /chain/<slot>/reset or a hot-apply. Curve automation
// itself is evaluated on the message-thread timer, not in the audio
// callback: the interval is dynamic at 2*sampleRate/blockSize Hz (2 ticks
// per block, 5 ms floor to protect the OSC poll), and a param is only ever
// pushed while its curve still has an upcoming keyframe. This keeps the
// audio callback a pure DSP consumer and keeps hundreds of plugin controls
// essentially free.
//
// Headless pattern: plain main() + juce::initialiseJuce_GUI() — the same
// shape heddle_smoke / heddle-render already build with in CI (no
// JUCEApplication, no window). Timers are serviced by the
// MessageManager dispatch loop in run().
//
// --gui (default OFF)
// -------------------
// Opens a JUCE window listing every slot and its params as sliders. The
// sliders set params through the same path as the OSC set (Chain::setParam,
// user-locked against curve automation); the window tracks plugin-side
// changes via the same 5 ms refreshModel() poll. Off by default: headless
// OSC-only is the normal mode; the window is for interactive use.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#if !defined(_WIN32)
#include <sys/stat.h>
#include <unistd.h>
#endif
#include <map>
#include <set>        // 0.1.34 (task 00032): once-per-key OSC diagnostics
#include <memory>
#include <mutex>      // 00034 M2: morphTargets_ / trim-state guards
#include <string>
#include <thread>
#include <utility>
#include <vector>

// 0.1.16f: console API for the vst-down Y/N prompt -- Windows: Win32
// (GetStdHandle / WaitForSingleObject / ReadConsoleA); POSIX: isatty +
// select() (consoleAskClose below carries both variants). The Windows
// header is included BEFORE the JUCE headers so JUCE's own guarded
// <windows.h> (WIN32_LEAN_AND_MEAN) cannot shadow it; NOMINMAX keeps the
// min/max macros away from std::min/std::max users. Must stay _WIN32-
// guarded: the Linux/macOS host jobs have no windows.h (CI run
// 48281125582, host/ubuntu + host/macos both fatal on this include).
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/select.h>
#include <unistd.h>
#endif

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_formats/juce_audio_formats.h>  // 00033 P3: match capture WAV reading
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_core/juce_core.h>

#include "JuceBackend.hpp"
#include "InBlockCurve.hpp"
#include "RawVst3.hpp"
#include "heddle/chain.hpp"
#include "heddle/config.hpp"
#include "heddle/mo_morph.hpp"   // 00034 M2: morphInterp spec + classifier
#include "heddle/mo_fitting.hpp" // 00033 P3: correction curve -> bells -> band apply
#include "nlohmann/json.hpp"   // 0.1.31: values sidecar (task 00028)
#include <cctype>              // 00033 P3: value-text parsing
#include <fstream>
#include <cmath>
#include <ctime>
#include <set>                 // 0.1.35: once-per-slot raw-failure logging
#include "heddle/osc.hpp"
#include "heddle/osc_io.hpp"
#include "heddle/ring.hpp"
#include "heddle/cpustats.hpp"
#include "heddle/paths.hpp"   // 0.1.32 (task 00029): single user-data home

// Stamped by CMake (configure_file -> heddle_version.hpp on this target's
// include path), same as heddle_smoke / heddle-render.
#include "heddle_version.hpp"
#ifndef HEDDLE_VERSION_STRING
#define HEDDLE_VERSION_STRING "unknown"
#endif

using heddle::Chain;
using heddle::ChainConfig;
using heddle::OscMsg;
using heddle::OscUdp;
using heddle::Param;
using heddle::ParamSet;
using heddle::ParamSpec;
using heddle::SlotConfig;
namespace osc_addr = heddle::osc_addr;

namespace {

// 0.1.24: portable pid -- GetCurrentProcessId is Win32-only and the CI
// builds the host on Linux/macOS too (unguarded use broke both POSIX jobs).
static long currentPid() {
#if JUCE_WINDOWS
    return (long)::GetCurrentProcessId();
#else
    return (long)::getpid();
#endif
}

// 0.1.24: file tee. Hidden spawns (rack launcher: CREATE_NO_WINDOW) and
// double-click runs leave NO stderr, so field errors ("OSC bind failed"
// especially -- a port clash makes the host exit instantly and silently)
// were unrecoverable. Every logInfo/logErr line ALSO appends to
// <HEDDLE_HOME or %USERPROFILE%\Heddle>\logs\host-<pid>.log (per-pid file:
// no unbounded growth, no rotation needed). 0.1.32 (task 00029): the
// HEDDLE_LOGDIR override is GONE -- the single-home resolver is
// heddle::paths (header-only).
static std::string hostLogPath() {
    static std::string cached;
    if (!cached.empty()) return cached;
    cached = heddle::paths::hostLogFile(currentPid());
    return cached;
}

static void logTee(const char* level, const std::string& msg) {
    std::time_t tt = std::time(nullptr);
    std::tm tmv;
#if JUCE_WINDOWS
    localtime_s(&tmv, &tt);
#else
    localtime_r(&tt, &tmv);
#endif
    char ts[32];
    std::strftime(ts, sizeof ts, "%Y-%m-%d %H:%M:%S", &tmv);
    FILE* f = std::fopen(hostLogPath().c_str(), "a");
    if (f != nullptr) {
        std::fprintf(f, "%s %s %s\n", ts, level, msg.c_str());
        std::fclose(f);
    }
}

void logInfo(const std::string& msg) {
    std::fprintf(stderr, "[heddle-host] %s\n", msg.c_str());
    std::fflush(stderr);
    logTee("INFO ", msg);
}

void logErr(const std::string& msg) {
    std::fprintf(stderr, "[heddle-host] ERROR: %s\n", msg.c_str());
    std::fflush(stderr);
    logTee("ERROR", msg);
}

// 0.1.26: CPU work-interval stats (core/include/heddle/cpustats.hpp).
// The host is STANDALONE, so process totals (user+kernel ms via
// GetProcessTimes) are meaningful here -- unlike the DAW-hosted plugins,
// where only per-section attribution is. Env: HEDDLE_CPULOG=0 disables;
// HEDDLE_CPULOG_SEC sets the flush interval (default 10 s). Flushed from
// the 5 ms OSC timer.
namespace cphost {
struct Slots {
    heddle::CpSlot oscTimer;   // 5 ms message-thread tick (whole body)
    heddle::CpSlot oscHandle;  // handleOsc dispatch (inside the poll loop)
    heddle::CpSlot pace;       // audioDeviceIOCallbackWithContext (whole
                               // callback: ring de-interleave + runBlock)
    heddle::CpSlot audio;      // runBlock -- audio-thread DSP
    heddle::CpSlot automation; // curveAutomationTick
    heddle::CpSlot model;      // refreshModel + guiPull (--gui)
};
Slots S;
std::int64_t lastMs = 0;
int intervalSec = -1;
}

#if JUCE_WINDOWS
static bool procCpuMs(double& userMs, double& kernMs) {
    static ULARGE_INTEGER prevU{0}, prevK{0};
    static bool have = false;
    FILETIME ftU{}, ftK{}, ftI1{}, ftI2{};
    // NOTE the argument order: (creation, exit, KERNEL time, USER time).
    if (!::GetProcessTimes(::GetCurrentProcess(), &ftI1, &ftI2, &ftK, &ftU))
        return false;
    ULARGE_INTEGER u, k;
    u.LowPart = ftU.dwLowDateTime; u.HighPart = ftU.dwHighDateTime;
    k.LowPart = ftK.dwLowDateTime; k.HighPart = ftK.dwHighDateTime;
    if (!have) { prevU = u; prevK = k; have = true; return false; }
    userMs = double(u.QuadPart - prevU.QuadPart) / 10000.0;   // 100 ns units
    kernMs = double(k.QuadPart - prevK.QuadPart) / 10000.0;
    prevU = u; prevK = k;
    return true;
}
#else
static bool procCpuMs(double& userMs, double& kernMs) {
    (void)userMs; (void)kernMs;
    return false;   // process totals: Windows for now (sections still log)
}
#endif

// 0.1.34 (task 00032 D4): OSC sets that reached the curve scheduler.
// Namespace scope: cpFlushHost is a free function defined before HeddleHost.
static std::atomic<unsigned long> g_curveSets{0};
// 0.1.35 (task 00032): raw VST3 process outcomes. The silent
// raw-fail-then-JUCE-fallback hid the FabFilter break for three releases;
// these counters + the once-per-slot log make it visible in CPU-STATS.
static std::atomic<unsigned long long> g_rawOk{0};
static std::atomic<unsigned long long> g_rawFail{0};

static void cpFlushHost() {
    using namespace cphost;
    if (intervalSec < 0) {
        intervalSec = 10;
        const char* dis = ::getenv("HEDDLE_CPULOG");
        if (dis != nullptr && dis[0] == '0') intervalSec = 0;
        const char* sec = ::getenv("HEDDLE_CPULOG_SEC");
        if (sec != nullptr && sec[0] != '\0') {
            int v = ::atoi(sec);
            if (v < 1) v = 1;
            if (v > 3600) v = 3600;
            intervalSec = v;
        }
    }
    if (intervalSec == 0) return;
    const std::int64_t now = juce::Time::getMillisecondCounter();
    if (lastMs == 0) { lastMs = now; return; }
    const double wall = double(now - lastMs) / 1000.0;
    if (wall < double(intervalSec)) return;
    lastMs = now;
    char line[512];
    int len = std::snprintf(line, sizeof line, "CPU-STATS host wall=%.1fs", wall);
    std::int64_t ns;
    std::uint32_t n;
    auto add = [&](const char* name, heddle::CpSlot& s) {
        s.take(ns, n);
        const double msps = heddle::cpMsPerSec(ns, wall);
        if (msps > 0.0 || n > 0)
            len += std::snprintf(line + len, sizeof line - (size_t) len,
                                 " %s=%.2fms/s(%.2f%%,n=%u)", name, msps,
                                 msps / 10.0, n);
    };
    add("oscTimer", S.oscTimer);
    add("oscHandle", S.oscHandle);
    add("pace", S.pace);
    add("audio", S.audio);
    add("automation", S.automation);
    add("model", S.model);
    {   // 0.1.34 (task 00032 D4): OSC sets that reached the curve scheduler.
        const unsigned long cs = g_curveSets.load(std::memory_order_relaxed);
        len += std::snprintf(line + len, sizeof line - (size_t) len,
                             " curveSets=%lu", cs);
    }
    {   // 0.1.35: raw VST3 process outcomes (ok/fail) for the in-block path.
        const unsigned long long rok = g_rawOk.load(std::memory_order_relaxed);
        const unsigned long long rfl = g_rawFail.load(std::memory_order_relaxed);
        len += std::snprintf(line + len, sizeof line - (size_t) len,
                             " raw=%llu/%llu", rok, rfl);
    }
    {   // 0.1.39: plugin-reported parameter changes relayed into the mirrors
        // (perf question answered from field logs, not theory).
        const unsigned long long rly = heddle::heddle_relayCount();
        len += std::snprintf(line + len, sizeof line - (size_t) len,
                             " relay=%llu", rly);
    }
    {   // 0.1.41: host->GUI edit-path relays (controller store updates via
        // setParamNormalized - the display path's health counter).
        const unsigned long long drly = heddle::heddle_displayRelayCount();
        len += std::snprintf(line + len, sizeof line - (size_t) len,
                             " dispRelay=%llu", drly);
    }
    double u = 0.0, k = 0.0;
    if (procCpuMs(u, k)) {
        const double tot = (u + k) / wall;   // ms per wall-second
        len += std::snprintf(line + len, sizeof line - (size_t) len,
                             " process=%.2fms/s(%.2f%%) user=%.1f kern=%.1f",
                             tot, tot / 10.0, u, k);
    }
    if (len >= (int) sizeof line) len = (int) sizeof line - 1;
    line[len] = '\0';
    logInfo(line);
}

// 0.1.16f: is there a console/stdin to prompt on? Windows: a real stdin
// handle (Link-spawned hidden hosts run CREATE_NO_WINDOW -> null handles,
// so they take the desktop-dialog path). POSIX: stdin is a tty. Drives the
// console-vs-dialog choice in onVstDown.
bool stdinIsConsole() {
#if defined(_WIN32)
    const HANDLE hin = GetStdHandle(STD_INPUT_HANDLE);
    return hin != nullptr && hin != INVALID_HANDLE_VALUE;
#else
    return ::isatty(::fileno(stdin)) != 0;
#endif
}

// 0.1.17 build token (product version 0.1.17 -- the rename round: HeddleRack
// -> HeddleControl, HeddleLink -> HeddleRack; letters tracked fix rounds
// before the version bump -- same convention as the plugin's kBuildRevision).
static const char kBuildTag[] = "0.1.46";

// 0.1.17: host registry table -- HKCU\Software\Heddle\Hosts, value name =
// this host's --ring prefix, data = "<boundPort>,<pid>". The bridge launcher
// spawns hosts with --osc-port 0 (ephemeral) and polls this table for its
// prefix to learn the real port: multiple racks then each get a guaranteed-
// unique host port (no SO_REUSEADDR scan races). Clean exit deletes the
// value; a crashed host leaves a stale entry (harmless -- prefixes are
// random per launch and never reused).
static void writeHostRegistry(const std::string& valueName, int port,
                              const std::string& name = "") {
#if JUCE_WINDOWS
    HKEY k = nullptr;
    if (::RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Heddle\\Hosts", 0,
                          nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr) != ERROR_SUCCESS)
        return;
    // 0.1.19: data = "<port>,<pid>,<name>" -- the optional third field is the
    // chain name from the rack config (HeddleControl discovers hosts by it).
    // Names may contain commas; readers parse the first two fields only.
    std::wstring wname;
    if (!name.empty()) {
        const int nw = ::MultiByteToWideChar(CP_UTF8, 0, name.c_str(),
                                             (int)name.size(), nullptr, 0);
        if (nw > 0) {
            wname.resize((size_t)nw);
            ::MultiByteToWideChar(CP_UTF8, 0, name.c_str(), (int)name.size(),
                                  &wname[0], nw);
        }
    }
    const std::wstring data = std::to_wstring(port) + L"," +
                              std::to_wstring(::GetCurrentProcessId()) +
                              (wname.empty() ? std::wstring() : L"," + wname);
    const std::wstring wvname(valueName.begin(), valueName.end());
    ::RegSetValueExW(k, wvname.c_str(), 0, REG_SZ,
                     reinterpret_cast<const BYTE*>(data.c_str()),
                     static_cast<DWORD>((data.size() + 1) * sizeof(wchar_t)));
    ::RegCloseKey(k);
    logInfo("registry: published " + valueName + " = " +
            std::to_string(port) + "," +
            std::to_string((long)::GetCurrentProcessId()) +
            (name.empty() ? std::string() : "," + name));
#else
    (void)valueName; (void)port; (void)name;
#endif
}

static void removeHostRegistry(const std::string& valueName) {
#if JUCE_WINDOWS
    HKEY k = nullptr;
    if (::RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Heddle\\Hosts", 0,
                        KEY_SET_VALUE, &k) != ERROR_SUCCESS)
        return;
    const std::wstring wname(valueName.begin(), valueName.end());
    ::RegDeleteValueW(k, wname.c_str());
    ::RegCloseKey(k);
#else
    (void)valueName;
#endif
}

std::string fmtF(float v) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.6f", v);
    return buf;
}

// Software clock for --audio null: paces the NULL form of
// audioDeviceIOCallbackWithContext (numSamples == 0, null buffers) at the
// config's rate/block. The callback itself decides the block size from its
// config when numSamples <= 0.
class NullClockThread : public juce::Thread {
public:
    NullClockThread() : juce::Thread("heddle-null-clock") {}

    // Set before startThread(); cb must outlive the thread (the host owns
    // both and stops the thread in stopAll()).
    void setPace(juce::AudioIODeviceCallback* cb, int sampleRate, int blockSize) {
        cb_ = cb;
        blockMs_ = std::max(
            1, static_cast<int>(std::ceil(static_cast<double>(blockSize) * 1000.0 /
                                          std::max(1, sampleRate))));
    }

    void stopClock() { running_ = false; }

private:
    void run() override {
        while (running_) {
            const int64_t target = juce::Time::getMillisecondCounter() + blockMs_;
            if (cb_ != nullptr)
                cb_->audioDeviceIOCallbackWithContext(nullptr, 0, nullptr, 0, 0, {});
            const int64_t now = juce::Time::getMillisecondCounter();
            if (target > now)
                std::this_thread::sleep_for(
                    std::chrono::milliseconds(target - now));
        }
    }

    juce::AudioIODeviceCallback* cb_ = nullptr;
    int blockMs_ = 11;
    std::atomic<bool> running_{true};
};

// Audio-ring pump for --audio ring: paces the ring form of
// audioDeviceIOCallbackWithContext (numSamples == 0, null buffers) at the
// config's rate/block, but only when the producer actually has a full block
// of data in the input ring AND the consumer has room for a full block in
// the output ring. The callback itself decides the block size from its
// config when numSamples <= 0 (identical to the null-clock tick); the
// ring-mode run() override in HeddleHost feeds the real audio in/out through
// the rings. When the input ring is empty the callback is NOT invoked (no
// chain processing, no output written), so the consumer side (the DAW-side
// bridge or the round-trip test) simply sees no new output until input
// arrives.
//
// Backpressure (the output-space check): the callback's ringOut write is
// best-effort (a full ring returns 0 and DROPS the block). Checking
// spaceAvailable() >= frames_ before every tick makes the ring pair a true
// lossless FIFO in both directions: a slow consumer stalls the pump
// (backpressure) instead of silently eating output samples. Both rings are
// SPSC, so these two cursor reads are lock-free and race-safe.
class AudioRingPumpThread : public juce::Thread {
public:
    AudioRingPumpThread() : juce::Thread("heddle-ring-pump") {}

    // Set before startThread(); the rings are owned by the host and outlive
    // the thread (the host stops the thread in stopAll() before closing the
    // rings).
    void setPace(juce::AudioIODeviceCallback* cb, heddle::AudioRing* inRing,
                 heddle::AudioRing* outRing, int sampleRate, int blockSize) {
        cb_ = cb;
        inRing_ = inRing;
        outRing_ = outRing;
        const int bs = blockSize > 0 ? blockSize : 512;
        frames_ = bs;
        // Real-time pacing (exactly like NullClockThread): one block's worth of
        // audio takes bs*1000/sampleRate ms. A fixed 1 ms poll instead would
        // pump ~(1000*bs/sr) blocks/s — for the default 1024@48k that is 1000
        // blocks/s vs 46.9/s in real time, i.e. the pump runs the chain 21x
        // faster than real time, the input ring backlogs to full, and the
        // output offset drifts. Pacing at the block's real-time duration keeps
        // input write rate ~= pump rate, the pipeline depth stable, and the
        // round-trip offset measurable.
        blockNs_ = (long long)(std::ceil(
            (double)bs * 1e9 / (double)std::max(1, sampleRate)));
    }

    void stopPump() { running_ = false; }

private:
    void run() override {
        auto target = std::chrono::steady_clock::now();
        while (running_) {
            const bool busy = (cb_ != nullptr && inRing_ != nullptr && outRing_ != nullptr &&
                               inRing_->dataAvailable() >= frames_ &&
                               outRing_->spaceAvailable() >= frames_);
            if (busy) {
                cb_->audioDeviceIOCallbackWithContext(nullptr, 0, nullptr, 0, 0, {});
                // Advance the real-time schedule by one block AFTER processing
                // (never before, and only when a block actually went through —
                // otherwise a backpressure stall would eat time and the pump
                // would run slower than real time).
                target += std::chrono::nanoseconds(blockNs_);
            } else {
                // Blocked on input/output: re-anchor so a long stall doesn't
                // accumulate into a catch-up burst -- and give the inner
                // wait a REAL 2 ms deadline. 0.1.26 fix: a bare re-anchor
                // (target = now) made the inner sleep loop break instantly,
                // so an idle ring SPUN A FULL CORE in user mode (measured
                // 2026-12-10: one thread ~100% user, every instrumented
                // section <0.5% -- i.e. every idle/orphaned host burned a
                // core). 2 ms keeps producer-arrival wake latency under one
                // block and costs ~500 wakeups/s at microsecond scale.
                target = std::chrono::steady_clock::now() +
                         std::chrono::milliseconds(2);
            }
            // Sleep until the target — no busy-spin. The earlier version
            // spun the last 2 ms of every block for sub-millisecond wake-up
            // accuracy, but on Windows that was ~1 ms of spin per 21 ms block
            // (48k/1024), i.e. ~9% of a core at idle with no traffic. The
            // absolute schedule plus the 16-block ring capacity absorb the
            // ~15.6 ms timer granularity; a late wake just delays one block,
            // it never desyncs the round-trip accounting (target only ever
            // advances when a block actually ran, and stalls re-anchor it).
            while (running_) {
                const auto now = std::chrono::steady_clock::now();
                if (now >= target) break;
                const auto rem = std::chrono::duration_cast<std::chrono::nanoseconds>(target - now);
                // Woken within 50 ms of the target -> sleep the remainder;
                // further out -> sleep in <=50 ms chunks so a stop() is picked
                // up promptly. (Compare durations, not .count(): rep type of
                // nanoseconds differs across stdlibs — long vs long long —
                // and std::min demands exact type match.)
                const auto maxChunk = std::chrono::nanoseconds(50000000);
                std::this_thread::sleep_for(rem < maxChunk ? rem : maxChunk);
            }
        }
    }

    juce::AudioIODeviceCallback* cb_ = nullptr;
    heddle::AudioRing* inRing_ = nullptr;
    heddle::AudioRing* outRing_ = nullptr;
    int frames_ = 512;
    long long blockNs_ = 21333;  // 1024 @ 48k
    std::atomic<bool> running_{true};
};

}  // namespace

// 0.1.31 (task 00028): the per-slot plugin editor window. The close button
// SAVES SYNCHRONOUSLY (user decision 2026-12-12: every save is a deliberate
// act -- editor close is the only trigger) and hides itself; the actual
// window deletion is deferred to the host timer, because deleting a window
// inside its own button handler is a classic use-after-free.
class UiWindow : public juce::DocumentWindow {
public:
    UiWindow(const juce::String& title, std::function<void()> onSave)
        : DocumentWindow(title, juce::Colours::black,
                         DocumentWindow::closeButton),
          onSave_(std::move(onSave)) {}
    // This JUCE fork (8.x) reports window buttons via closeButtonPressed()
    // (the older buttonClicked(Button*) API is gone). NOT calling the base:
    // the base would delete the window inside its own handler -- the host
    // timer does the deletion instead (see pendingUiClose_).
    void closeButtonPressed() override {
        if (onSave_) onSave_();
        setVisible(false);
    }
private:
    std::function<void()> onSave_;
};

class HeddleHostWindow;  // --gui window; defined after HeddleHost (its content
                       // callbacks need the complete HeddleHost type)

// ----------------------------------------------------------------------------
// HeddleHost
// ----------------------------------------------------------------------------
class HeddleHost : public juce::AudioIODeviceCallback,
                 public juce::Timer {
public:
    HeddleHost() = default;
    ~HeddleHost() override { stopAll(); }

    int run(int argc, char** argv) {
        // 0.1.24: launch forensics -- the exact invocation, logged BEFORE
        // anything can fail (parseArgs usage errors included).
        {
            std::string argStr;
            for (int i = 1; i < argc; ++i) { argStr += argv[i]; argStr += ' '; }
            logInfo("launch: pid=" + std::to_string(currentPid())
                    + " args:" + argStr);
        }
        if (!parseArgs(argc, argv))
            return 1;
        if (args_.printVersion)
            return 0;

        // The main thread becomes the JUCE message thread; all JuceBackend
        // (plugin) calls below happen on it.
        juce::initialiseJuce_GUI();

        std::string err;
        if (!heddle::config::parseFile(args_.configPath, cfg_, &err)) {
            logErr("config: " + err);
            return 1;
        }
        if (cfg_.slots.empty()) {
            logErr("config has no slots");
            return 1;
        }
        // 0.1.16f: closehost.txt watcher (unconditional close, no console
        // needed) -- own thread, 500 ms poll, file deleted on detection.
        startCloseMarkerWatch();
        // In-block curve scheduling mode (message-thread-only writes, before
        // the audio thread starts, so no synchronisation is needed).
        // Resolution: an explicit --substep N wins; otherwise the config's
        // curve_resolution. 0 = whole-queue in-block path: one raw process()
        // call per block carrying a two-point IParamValueQueue per active param
        // (the plugin interpolates per-sample -> smooth chord). N > 0 =
        // oversample: the block is split into N-sample sub-slices, each latching
        // one control point (a finer staircase that converges to the chord).
        curveSubstep_ =
            args_.substep >= 0 ? args_.substep : cfg_.curveResolution;
        inblock_ = args_.inblock;
        dbgWin_ = (std::getenv("HEDDLE_DBG_WIN") != nullptr);
        if (dbgWin_) {
            const char* dp = std::getenv("HEDDLE_DBG_FILE");
            dbgWinFile_ = std::fopen(dp ? dp : "dbg_win.txt", "w");
            if (dbgWinFile_)
                setvbuf(dbgWinFile_, nullptr, _IONBF, 0);  // unbuffered
        }
        if (!chain.load(cfg_, &err)) {
            logErr("chain load failed: " + err);
            return 1;
        }
        // 0.1.31 (task 00028): per-chain saved values (sidecar written when
        // an editor window was closed) apply BEFORE audio starts.
        restoreSavedValues();
        // 00034 M1: morph states load into memory (NOT applied - they are
        // material for the M2 morph engine / explicit /morph/load).
        restoreMorphStates();
        // 0.1.38: one-line param id-space summary per slot. The FabFilter
        // field break hinges on the ids the enumeration produces (negative
        // VST3 ids used to fall back to indexes -> the raw queue carried
        // wrong ids). Seeing the real range in the host log settles it
        // without another probe round.
        for (int i = 0; i < chain.numSlots(); ++i) {
            const ParamSet* ps = chain.slot(i);
            if (ps == nullptr || ps->params.empty()) continue;
            uint32_t mn = UINT32_MAX, mx = 0;
            std::string firsts;
            for (size_t k = 0; k < ps->params.size(); ++k) {
                const uint32_t pid = ps->params[k].id;
                if (pid < mn) mn = pid;
                if (pid > mx) mx = pid;
                if (k < 3) {
                    if (!firsts.empty()) firsts += ", ";
                    firsts += std::to_string(pid) + "/"
                            + std::to_string((int32_t) pid);
                }
            }
            logInfo("params: slot '" + chain.slotName(i) + "' "
                    + std::to_string(ps->params.size()) + " param(s), ids "
                    + std::to_string(mn) + ".." + std::to_string(mx)
                    + " (u32; first u32/int32: " + firsts + ")");
            // (0.1.42: the ctrl display-path summary moved to refreshModel's
            // one-shot - this point runs BEFORE resolveRaw, so a ctrl log
            // here would report the pre-resolution state.)
        }
        // Build the in-block curve scheduler's fixed-size entry table (one per
        // enabled slot's param) from the now-loaded chain. Message thread,
        // before the audio side starts, so the vector's layout is stable for
        // the audio thread's later lock-free iteration.
        if (inblock_) initCurveSlots();
        buildAutomationTables();
        // Plugin-internal changes (detected by refreshModel()) are pushed to
        // the last OSC peer as /change/<slot>/<param>.
        chain.onChange([this](int slotIndex, const Param& p) {
            osc_.sendTo(OscMsg::make(osc_addr::makeChangeAddr(slotIndex, p.title), p.value),
                        lastSrc_);
        });

        // Open the GUI window BEFORE starting the audio thread. The chain
        // model is message-thread-only (the audio callback no longer reads
        // it), so no lock-ordering hazard remains; the ordering is kept
        // because the window's initial snapshot is cheapest before the
        // audio side starts mutating plugin state.
        if (args_.gui)
            guiStart();  // open the param-control window (message thread)

        if (args_.audioMode == "system") {
            if (!initAudioDevice(&err)) {
                logErr(err);
                return 1;
            }
        } else if (args_.audioMode == "ring") {
            // Create the two shared-memory rings and start the pump thread.
            // The bridge (or the round-trip test) attaches via AudioRing::open.
            const int nch = 2;  // fixed stereo bridge bus
            const int cap = (cfg_.blockSize > 0 ? cfg_.blockSize : 512) * 16;
            ringInName_ = args_.ringPrefix + ".in";
            ringOutName_ = args_.ringPrefix + ".out";
            if (heddle::AudioRing::exists(ringInName_))
                heddle::AudioRing::remove(ringInName_);
            if (heddle::AudioRing::exists(ringOutName_))
                heddle::AudioRing::remove(ringOutName_);
            // Retry briefly on "already exists": on Windows a named section
            // is only destroyed when its LAST handle closes, so a still-open
            // HeddleRack (its 1 Hz timer releases stale handles within a
            // second of the host dying) can keep the old section alive for
            // an instant after a stop/kill. Waiting out that window makes
            // stop -> start seamless instead of failing once.
            auto createWithRetry = [&](const std::string& name) {
                for (int attempt = 0; attempt < 40; ++attempt) {
                    std::string cerr;
                    heddle::AudioRing r = heddle::AudioRing::create(
                        name, cap, nch, cfg_.sampleRate, &cerr);
                    if (r.valid()) return r;
                    const bool stale =
                        cerr.find("already exists") != std::string::npos;
                    if (!stale) {
                        err = cerr;
                        return heddle::AudioRing();
                    }
                    if (attempt == 0)
                        logInfo("ring " + name +
                                " still held by a previous bridge; "
                                "waiting for it to release...");
                    std::this_thread::sleep_for(std::chrono::milliseconds(150));
                }
                err = "a ring named '" + name +
                      "' already exists (a previous HeddleRack or "
                      "heddle-host is still holding it)";
                return heddle::AudioRing();
            };
            ringIn_ = createWithRetry(ringInName_);
            if (!ringIn_.valid()) {
                logErr("ring create " + ringInName_ + ": " + err);
                return 1;
            }
            ringOut_ = createWithRetry(ringOutName_);
            if (!ringOut_.valid()) {
                logErr("ring create " + ringOutName_ + ": " + err);
                ringIn_.close();
                return 1;
            }
            logInfo("audio=ring (shared memory: " + ringInName_ + " / " + ringOutName_ +
                    ", " + std::to_string(nch) + " ch, " + std::to_string(cfg_.sampleRate) +
                    " Hz, " + std::to_string(cfg_.blockSize) + "-sample blocks, capacity " +
                    std::to_string(cap) + " frames); no audio device opened");
            ringPump_ = std::make_unique<AudioRingPumpThread>();
            ringPump_->setPace(this, &ringIn_, &ringOut_, cfg_.sampleRate, cfg_.blockSize);
            ringPump_->startThread();
        } else {  // null
            logInfo("audio=null (software clock @ " + std::to_string(cfg_.sampleRate) +
                    " Hz, " + std::to_string(cfg_.blockSize) +
                    "-sample blocks); no audio device opened");
            clock_ = std::make_unique<NullClockThread>();
            clock_->setPace(this, cfg_.sampleRate, cfg_.blockSize);
            clock_->startThread();
        }

        if (!setupOsc()) {
            logErr("OSC bind failed: " + oscErr_);
            return 1;
        }

        logInfo(std::string("ready, v") + HEDDLE_VERSION_STRING + " bld=" + kBuildTag
                + ", " + std::to_string(chain.numSlots()) +
                " slot(s), OSC UDP " + bindHost_ + ":" + std::to_string(osc_.localPort()) +
                (args_.durationSec > 0.0 ? ", stopping in " + fmtF(args_.durationSec) + " s"
                                         : ""));

        startTimer(5);  // 5 ms OSC poll from the message thread
        updateAutomationPeriod();  // scale automation cadence to the block size

        const int64_t startMs = juce::Time::getMillisecondCounter();
        const int64_t endMs =
            (args_.durationSec > 0.0)
                ? startMs + static_cast<int64_t>(args_.durationSec * 1000.0)
                : -1;
        // Pump the JUCE message loop: services the OSC Timer and any async
        // JUCE updates. The loop exits on /chain/quit or --duration.
        while (!quit_.load()) {
            juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
            if (endMs > 0 && juce::Time::getMillisecondCounter() >= endMs)
                break;
        }

        stopAll();
        return 0;
    }

    // ---- juce::AudioIODeviceCallback --------------------------------------
    // numSamples <= 0 (and null buffers) is the null-clock tick: process one
    // config-size block. numSamples > 0 is a real device callback.
    void audioDeviceIOCallbackWithContext(const float* const* inData, int numIns,
                                          float* const* outData, int numOuts,
                                          int numSamples,
                                          const juce::AudioIODeviceCallbackContext& ctx) override {
        // 0.1.26: the audio thread's whole per-block cost (device or pump
        // driven; ring de-interleave + runBlock + output write).
        heddle::CpScope _cpPace(cphost::S.pace);
        (void)ctx;  // only carries hostTimeNs; rate/block come from the device
        const bool nullTick = (numSamples <= 0);
        // --audio ring: the pump thread drives the same null-form tick, but
        // the real audio flows through the shared-memory rings (ringIn_ /
        // ringOut_ are valid only in ring mode).
        const bool ringTick = nullTick && ringIn_.valid() && ringOut_.valid();
        const int frames =
            nullTick ? (cfg_.blockSize > 0 ? cfg_.blockSize : 512) : numSamples;
        const double rate =
            nullTick ? (cfg_.sampleRate > 0 ? static_cast<double>(cfg_.sampleRate) : 44100.0)
                     : (devRate_ > 0.0 ? devRate_ : static_cast<double>(cfg_.sampleRate));

        // The audio side never waits or skips (the old try-lock + silence
        // policy is gone — see the threading-model comment at the top of
        // this file). Parameter changes are lock-free end to end, so there
        // is nothing to contend on. blockInFlight_ only serialises
        // structural swaps (quiesceAudio) — it is never waited on by the
        // audio side.
        blockInFlight_.store(true, std::memory_order_seq_cst);

        if (specRate_ != rate || specBlock_ != frames) {
            specRate_ = rate;
            specBlock_ = frames;
            backend_.setProcessSpec(rate, frames);
        }

        // In ring mode the real input comes from ringIn_ (the pump thread is
        // its sole consumer — SPSC). De-interleave a full block into a planar
        // scratch and feed it to runBlockLocked exactly like device input;
        // runBlockLocked() clears workIn_ itself, so the audio must arrive via
        // inData, not by pre-filling workIn_.
        const float* const* runIn = inData;
        int runIns = numIns;
        if (ringTick) {
            const size_t nch = (size_t)ringIn_.numChannels();
            if (nch > 0) {
                // Read interleaved from the ring, de-interleave into planar
                // scratch, and hand the planar pointers to runBlockLocked.
                const size_t n = (size_t)frames;
                ringInInter_.resize(nch * n);
                const size_t got = ringIn_.read(ringInInter_.data(), n);
                if (got < n)
                    std::fill(ringInInter_.begin() + got * nch, ringInInter_.end(), 0.f);
                ringInBuf_.resize(nch * n);
                ringInPtrs_.resize(nch);
                for (size_t f = 0; f < got; ++f) {
                    for (size_t c = 0; c < nch; ++c)
                        ringInBuf_[c * n + f] = ringInInter_[f * nch + c];
                }
                for (size_t f = got; f < n; ++f)
                    for (size_t c = 0; c < nch; ++c)
                        ringInBuf_[c * n + f] = 0.f;
                for (size_t c = 0; c < nch; ++c)
                    ringInPtrs_[c] = ringInBuf_.data() + c * n;
                runIn = ringInPtrs_.data();
                runIns = (int)nch;
            }
        }

        runBlock(runIn, runIns, frames);

        // 00034 M2: constant-volume trim - in-place on workOut_ BEFORE the
        // outData/ringOut_ staging, so device output, ring output and the
        // trim measurement all see the same signal (see the function comment).
        morphTrimUpdateAndApply(frames);

        // 00035 live capture (00033 P1): dry = this block's input, wet = the
        // final post-trim output. Fixed-capacity buffers, no allocation here.
        if (matchCapState_.load(std::memory_order_acquire) == 1) {
            const int ch = std::max(1, std::min(matchCapCh_,
                             std::min(runIns, workOut_.getNumChannels())));
            const uint64_t w = matchCapWritten_.load(std::memory_order_relaxed);
            const uint64_t capHalf = kMatchCapMaxFrames;
            for (int c = 0; c < ch; ++c) {
                const float* dry = (c < runIns) ? runIn[c] : nullptr;
                const float* wet = (c < workOut_.getNumChannels())
                                       ? workOut_.getReadPointer(c) : nullptr;
                for (uint64_t f = 0; f < (uint64_t) frames; ++f) {
                    const uint64_t idx = (w + f) * 2u + (uint64_t) c;
                    if (idx >= capHalf * 2u) break;
                    matchDryBuf_[idx] = dry ? dry[f] : 0.f;
                    matchWetBuf_[idx] = wet ? wet[f] : 0.f;
                }
            }
            const uint64_t nw = std::min(w + (uint64_t) frames, capHalf);
            matchCapWritten_.store(nw, std::memory_order_relaxed);
            const uint64_t left = matchCapTotal_ > nw ? matchCapTotal_ - nw : 0;
            matchCapFramesLeft_.store(left, std::memory_order_relaxed);
            if (left == 0) {
                matchCapCh_ = ch;
                matchCapTotal_ = nw;
                matchCapState_.store(2, std::memory_order_release);
            }
        }

        if (outData != nullptr) {
            const int width = std::max(1, numOuts);
            for (int c = 0; c < width; ++c) {
                if (outData[c] == nullptr)
                    continue;
                const float* src = (c < workOut_.getNumChannels())
                                       ? workOut_.getReadPointer(c)
                                       : nullptr;
                if (src != nullptr)
                    std::memcpy(outData[c], src, static_cast<size_t>(frames) * sizeof(float));
                else
                    std::fill(outData[c], outData[c] + frames, 0.f);
            }
        }

        if (ringTick) {
            // Interleave workOut_ into ringOut_ (the pump thread is its sole
            // producer — SPSC). Channels beyond the ring width are dropped.
            const size_t nch = (size_t)ringOut_.numChannels();
            if (nch > 0) {
                ringOutBuf_.resize(nch * (size_t)frames);
                for (int c = 0; c < (int)nch; ++c)
                    for (int f = 0; f < frames; ++f)
                        ringOutBuf_[(size_t)f * nch + c] =
                            (c < workOut_.getNumChannels())
                                ? workOut_.getReadPointer(c)[f] : 0.f;
                ringOut_.write(ringOutBuf_.data(), (size_t)frames);
            }
        }

        blockInFlight_.store(false, std::memory_order_seq_cst);
    }

    void audioDeviceAboutToStart(juce::AudioIODevice* device) override {
        if (device != nullptr) {
            devRate_ = device->getCurrentSampleRate();
            devBlock_ = device->getCurrentBufferSizeSamples();
        }
        running_ = true;
        logInfo("audio device started (" + std::to_string((int)devRate_) + " Hz, " +
                std::to_string(devBlock_) + "-sample blocks)");
        updateAutomationPeriod();  // the device's real block size wins
    }

    void audioDeviceStopped() override {
        running_ = false;
        logInfo("audio device stopped");
    }

    void audioDeviceError(const juce::String& message) override {
        logErr("audio device error: " + message.toStdString());
    }

    // ---- juce::Timer (OSC poll, message thread) ----------------------------
    void timerCallback() override {
        // 00035 live capture: write-pending handoff (message thread; keeps
        // the WAV file I/O off the audio thread).
        if (matchCapState_.load(std::memory_order_acquire) == 2)
            matchCaptureWriteOut();
        heddle::CpScope _cpTimer(cphost::S.oscTimer);
        OscMsg msg;
        OscUdp::SourceAddr src;
        for (;;) {
            if (!osc_.poll(msg, &src))
                break;
            lastSrc_ = src;
            {
                heddle::CpScope _cpH(cphost::S.oscHandle);
                handleOsc(msg, src);
            }
        }
        // Curve automation at its dynamic period (2x per audio block, 5 ms
        // floor): gated inside the constant 5 ms OSC timer so a long block
        // period never slows OSC polling.
        const int64_t nowMs = juce::Time::getMillisecondCounter();
        if (lastAutoMs_ == 0) {
            lastAutoMs_ = nowMs;
        } else if (nowMs - lastAutoMs_ >= automationPeriodMs_) {
            lastAutoMs_ = nowMs;
            {
                heddle::CpScope _cpAuto(cphost::S.automation);
                curveAutomationTick();
            }
        }
        // 0.1.27: guiPull exists for the --gui window ONLY. Field data
        // (2026-12-11, user's 517-param chain): refreshModel+guiPull ran
        // EVERY 5 ms tick with no GUI open and burned ~95% of a core
        // (CPU-STATS model=956ms/s). Gated on the window; while open,
        // refreshed at 10 Hz (a param list does not need 200 Hz -- 517
        // params x ~40us poll would still cost ~20% of a core at tick rate).
        // 0.1.42: SPLIT - refreshModel now runs unconditionally at 10 Hz:
        // the UI-edit -> DSP relay must work with the main window closed
        // (plugin edits happen in EDITOR windows, which are independent of
        // it), and its real cost is sub-ms per pass on a 517-param chain
        // (the 40us/param figure above included guiPull's work). guiPull
        // (GUI rebuild) keeps the 0.1.27 gate.
        // 0.1.43: cadence gate - 10 Hz while any UI is live (main window
        // or a plugin editor: that's when UI edits can happen and the
        // drift relay must be live), 1 Hz otherwise (keeps the model
        // honest against plugin reports for ~nothing). The 0.1.42 ungated
        // 10 Hz was field-measured at 72-86% of the message thread on a
        // 676-param chain (the O(n^2) paramValue is fixed too, but the
        // cadence is the semantic gate).
        const bool uiLive = (guiWindow_ != nullptr) || !uiWins_.empty();
        if (nowMs - lastGuiRefreshMs_ >= (uiLive ? 100 : 1000)) {
            lastGuiRefreshMs_ = nowMs;
            heddle::CpScope _cpModel(cphost::S.model);
            refreshModel();
            if (guiWindow_ != nullptr)
                guiPull();
        }
        // 0.1.28 lifecycle: parent-pid watch, 1 Hz -- the DAW is gone (any
        // way), so close gracefully: same path as /chain/quit (stopAll,
        // registry cleanup, file log).
        if (parentPid_.load() > 0 && nowMs - lastParentCheckMs_ >= 1000) {
            lastParentCheckMs_ = nowMs;
            bool parentAlive = false;
#if JUCE_WINDOWS
            {
                // A handle alone does NOT mean alive: a terminated process
                // still answers OpenProcess while any handle to it exists
                // (zombie) -- the exit code is the truth (field test
                // 2026-12-11: kill-with-open-handle never fired the watch).
                const HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,
                                             FALSE, (DWORD) parentPid_.load());
                if (h != nullptr) {
                    DWORD exitCode = 0;
                    if (GetExitCodeProcess(h, &exitCode) != 0)
                        parentAlive = (exitCode == STILL_ACTIVE);
                    else
                        parentAlive = true;   // cannot tell -- assume alive
                    CloseHandle(h);
                }
            }
#else
            parentAlive = ::kill(static_cast<pid_t>(parentPid_.load()), 0) == 0;
#endif
            if (!parentAlive) {
                logInfo("lifecycle: parent pid "
                        + std::to_string(parentPid_.load())
                        + " is gone (DAW closed/crashed) -- self-closing");
                quit_.store(true);
            }
        }
        // 0.1.31: deferred editor-window removal (see UiWindow).
        if (!pendingUiClose_.empty()) {
            for (size_t i = 0; i < uiWins_.size(); ++i)
                if (uiWins_[i].slotId == pendingUiClose_) {
                    logInfo("ui: editor window for '" + pendingUiClose_ + "' closed");
                    uiWins_.erase(uiWins_.begin() + (std::ptrdiff_t) i);
                    break;
                }
            pendingUiClose_.clear();
        }
        cpFlushHost();
    }

    // The --gui content reads the chain model directly (message thread; the
    // model is message-thread-only after the lock-free rework); see
    // ChainGuiContent below.
    friend class ChainGuiContent;

    // ---- --gui entry points (message thread) --------------------------------
    // hostGuiSet: set a param by name the same way the OSC set path does and
    // mark it user-locked (manual control outranks curve automation).
    bool hostGuiSet(int slotIndex, const std::string& name, double norm);
    // requestQuit: window close (same as /chain/quit).
    void requestQuit();

private:
    // ---- args ---------------------------------------------------------------
    struct Args {
        std::string configPath;
        std::string audioMode = "system";
        std::string deviceName;
        std::string ringPrefix = "heddle.bridge";  // --ring: PREFIX.in / PREFIX.out
        int oscPort = 0;            // 0 = not given on the CLI
        bool oscPortExplicit = false; // 0.1.17: --osc-port 0 = ephemeral (registry handshake)
        long parentPid = 0;           // 0.1.28: DAW pid to watch (0 = off)
        bool printVersion = false;
        double durationSec = 0.0;
        bool gui = false;           // --gui: open the param-control window
        bool inblock = true;        // --no-inblock: legacy immediate latch
        int substep = -1;           // --substep: in-block curve segment size;
                                    // -1 = use config curve_resolution (0 =
                                    // one control point per block = default)
    };

    bool parseArgs(int argc, char** argv) {
        for (int i = 1; i < argc; ++i) {
            const std::string a = argv[i];
            auto need = [&](const char* flag) -> const char* {
                if (i + 1 >= argc) {
                    logErr(std::string(flag) + " needs a value");
                    return nullptr;
                }
                return argv[++i];
            };
            if (a == "--version" || a == "-V") {
                args_.printVersion = true;
            } else if (a == "--audio") {
                const char* v = need("--audio");
                if (v == nullptr) return false;
                args_.audioMode = v;
            } else if (a == "--device") {
                const char* v = need("--device");
                if (v == nullptr) return false;
                args_.deviceName = v;
            } else if (a == "--ring") {
                const char* v = need("--ring");
                if (v == nullptr) return false;
                args_.ringPrefix = v;
            } else if (a == "--parent-pid") {
                const char* v = need("--parent-pid");
                if (v == nullptr) return false;
                args_.parentPid = std::atol(v);
                parentPid_.store(args_.parentPid);   // 0.1.28 lifecycle watch
            } else if (a == "--osc-port") {
                const char* v = need("--osc-port");
                if (v == nullptr) return false;
                args_.oscPort = std::atoi(v);
                args_.oscPortExplicit = true;   // 0.1.17: 0 = ephemeral
            } else if (a == "--duration") {
                const char* v = need("--duration");
                if (v == nullptr) return false;
                args_.durationSec = std::atof(v);
            } else if (a == "--gui") {
                args_.gui = true;
            } else if (a == "--no-inblock") {
                // Legacy behaviour: an OSC set latches the plugin immediately
                // (one value per set, no in-block curve). Used as the
                // baseline in the rate sweep so the curve's benefit is
                // measurable.
                args_.inblock = false;
            } else if (a == "--substep") {
                const char* v = need("--substep");
                if (v == nullptr) return false;
                const int s = std::atoi(v);
                // 0 = whole-queue in-block path (one raw process()/block,
                // 2-point queue per active param, plugin interpolates);
                // N > 0 = N-sample oversampled sub-slices.
                if (s < 0) { logErr("--substep must be >= 0"); return false; }
                args_.substep = s;
            } else if (a == "--help" || a == "-h") {
                usage(argv[0]);
                args_.printVersion = true;  // handled in run(): exit 0
            } else if (!a.empty() && a[0] == '-') {
                logErr("unknown option: " + a);
                usage(argv[0]);
                return false;
            } else if (args_.configPath.empty()) {
                args_.configPath = a;
            } else {
                logErr("unexpected argument: " + a);
                usage(argv[0]);
                return false;
            }
        }
        if (args_.printVersion) {
            std::printf("heddle-host %s\n", HEDDLE_VERSION_STRING);
            return true;
        }
        if (args_.configPath.empty()) {
            logErr("missing config path");
            usage(argv[0]);
            return false;
        }
        if (args_.audioMode != "system" && args_.audioMode != "null" &&
            args_.audioMode != "ring") {
            logErr("unknown --audio '" + args_.audioMode +
                   "' (want 'system', 'null', or 'ring')");
            return false;
        }
        return true;
    }

    static void usage(const char* prog) {
        std::fprintf(stderr,
            "usage: %s <chain.json> [--audio null|system|ring] [--device NAME]\n"
            "       [--ring PREFIX] [--osc-port N] [--duration SECONDS] [--gui]\n"
            "       [--no-inblock] [--substep N] [--parent-pid N] [--version]\n"
            "  Live VST3 chain host (JUCE). OSC control over UDP; the config's\n"
            "  osc.port/bind_host are the defaults, --osc-port overrides the port\n"
            "  (0 = ephemeral, published under HKCU\\Software\\Heddle\\Hosts for the\n"
            "  bridge launcher's handshake).\n"
            "  --audio ring serves the HeddleRack VST3 over the shared-memory rings\n"
            "  PREFIX.in / PREFIX.out (default heddle.bridge.in / heddle.bridge.out).\n"
            "  --gui opens a window with per-slot param sliders (default off,\n"
            "  headless).\n"
            "  In-block curve scheduling is ON by default: every OSC set is a\n"
            "  sample-accurate waypoint (2-block lookahead). --no-inblock restores\n"
            "  the legacy immediate-latch behavior. --substep N sets the in-block\n"
            "  resolution: 0 = whole queue (default; one raw process() per block,\n"
            "  two control points per active param, plugin interpolates); N > 0 =\n"
            "  oversample (N-sample sub-slices). Omitting it uses the config's\n"
            "  curve_resolution.\n",
            prog);
    }

    // ---- audio setup ---------------------------------------------------------
    bool initAudioDevice(std::string* err) {
        const juce::String initErr = adm_.initialise(
            0, 2, nullptr, true,
            juce::String(args_.deviceName.c_str()), nullptr);
        if (!initErr.isEmpty()) {
            if (err) *err = "audio device init failed: " + initErr.toStdString();
            return false;
        }
        if (adm_.getCurrentAudioDevice() == nullptr) {
            if (err) *err = "no audio output device available";
            return false;
        }
        adm_.addAudioCallback(this);
        if (adm_.getCurrentAudioDevice() == nullptr) {
            if (err) *err = "audio device would not start";
            return false;
        }
        logInfo("audio device: " + adm_.getCurrentAudioDevice()->getName().toStdString());
        return true;
    }

    // OSC config is the source of truth for port/bind; --osc-port overrides
    // the port. A port of 0 after that falls back to 9001.
    bool setupOsc() {
        // 0.1.17: an explicit --osc-port 0 means EPHEMERAL (the OS picks).
        // The bridge launcher uses it + the registry host table (below) so
        // every rack's host gets a guaranteed-unique port.
        const int port = args_.oscPortExplicit
                             ? args_.oscPort
                             : ((args_.oscPort > 0) ? args_.oscPort
                                                    : ((cfg_.osc.port > 0) ? cfg_.osc.port : 9001));
        bindHost_ = cfg_.osc.bindHost.empty() ? std::string("127.0.0.1") : cfg_.osc.bindHost;
        // 0.1.24: say WHICH port and WHERE it came from -- the field report
        // "not real 9100" was a port-expectation gap (auto-start hosts are
        // ephemeral; manual hosts use the chain config's port, fallback
        // 9001 -- 9100 only ever lived in the rack settings UI).
        logInfo("osc: bind " + bindHost_ + ":" + std::to_string(port) +
                (args_.oscPortExplicit
                     ? " (source: --osc-port; 0=ephemeral -> real port in the ready line)"
                 : (args_.oscPort > 0 ? " (source: --osc-port)"
                  : (cfg_.osc.port > 0 ? " (source: chain config osc.port)"
                                       : " (source: default 9001)"))));
        if (!osc_.bind(bindHost_, port, &oscErr_)) {
            logErr("OSC bind FAILED on " + bindHost_ + ":" + std::to_string(port) +
                   " (" + oscErr_ + ") -- another process holds the port? "
                   "exiting; nothing registered, nothing listening.");
            return false;
        }
        writeHostRegistry(args_.ringPrefix, osc_.localPort(), cfg_.name);   // 0.1.17 handshake (+0.1.19 name)
        return true;
    }

    // ---- per-block processing (audio thread; no locks) ----------------------
    // Pure DSP consumer. Param values are normally latched by the plugins
    // themselves via VST3 IParameterChanges (JUCE drains the atomic cached-value
    // queue inside each process()). In in-block mode, instead, the host pushes a
    // chord value for every active param at the start of each sub-block and runs
    // that sub-block, so a block becomes a fine staircase converging on the true
    // in-block curve (see the curve scheduler below).
    void runBlock(const float* const* inData, int numIns, int frames) {
        // 0.1.26: audio-thread section. CpScope is allocation-free and
        // lock-free (two relaxed atomics + two clock reads) -- safe here.
        heddle::CpScope _cpAudio(cphost::S.audio);
        const int width = std::max(2, backend_.busWidth());
        if ((int)workIn_.getNumChannels() < width || workIn_.getNumSamples() < frames) {
            workIn_.setSize(width, frames);
            workA_.setSize(width, frames);
            workB_.setSize(width, frames);
            workOut_.setSize(width, frames);
        }
        workIn_.clear();
        workA_.clear();
        workB_.clear();
        workOut_.clear();

        // Chain input: device input when present (system mode), else silence.
        if (inData != nullptr)
            for (int c = 0; c < std::min(numIns, width); ++c)
                if (inData[c] != nullptr)
                    std::memcpy(workIn_.getWritePointer(c), inData[c],
                                static_cast<size_t>(frames) * sizeof(float));

        // In-block curve scheduling: drain the waypoint rings for THIS block and
        // rebuild the per-slot working set. runBlock is the sole audio entry
        // point, so no lock. With no active curve, slotsCurve_ is empty and we
        // take the fast single-pass path (identical to the legacy behaviour).
        // 00034 M2: morph push FIRST - before the counter advances, so
        // scheduleCurveSet's internal block index matches this block's drain.
        morphPushBlock();
        const uint32_t curBlock = audioBlock_.fetch_add(1, std::memory_order_relaxed);
        if (inblock_) prepareCurvesForBlock(curBlock);
        const bool haveCurve = !slotsCurve_.empty();

        const uint32_t S = static_cast<uint32_t>(frames);
        // Fast path: no curve active -> one process() per slot, full block.
        if (!haveCurve) {
            juce::AudioBuffer<float>* cur = &workIn_;
            for (const auto& sc : cfg_.slots) {
                if (!sc.enabled) continue;
                juce::AudioBuffer<float>* next = (cur == &workA_) ? &workB_ : &workA_;
                const int processed =
                    backend_.process(sc.id, cur->getWritePointer(0, 0),
                                     next->getWritePointer(0, 0), width, frames);
                if (processed != frames) {
                    logErr("slot '" + sc.id + "' failed to process " + std::to_string(frames) +
                           " frames (got " + std::to_string(processed) + ")");
                    cur = nullptr;
                    break;
                }
                cur = next;
            }
            if (cur != nullptr) {
                const int n = std::min(workOut_.getNumChannels(), cur->getNumChannels());
                for (int c = 0; c < n; ++c)
                    workOut_.copyFrom(c, 0, *cur, c, 0, frames);
            }
            chainFrame_.fetch_add(frames, std::memory_order_relaxed);
            return;
        }

        // ---- curve_resolution == 0 : whole-queue in-block path -------------
        // Instead of latching one value and stepping the block in sub-slices
        // (the staircase), hand each slot a single IParameterChanges holding
        // a ONE-point queue per active param (offset 0, the block-start chord
        // value held across the block -- the JUCE-identical shape, 0.1.36) and
        // drive its raw Vst::IAudioProcessor once for the whole block. The
        // parameter steps per block (a staircase at the pace rate). This is
        // the DEFAULT in-block behaviour. A slot whose
        // plugin is not a VST3 (no raw IAudioProcessor) latches the block-start
        // chord and runs the block through the JUCE path (its best we can do).
        if (curveSubstep_ == 0) {
            std::vector<float*> inPtrs(width, nullptr);
            std::vector<float*> outPtrs(width, nullptr);
            heddle::rawv::RawParamChanges changes;
            // SDK types live in Steinberg/Vst (aliased into heddle::rawv); the
            // queue-building code below uses them unqualified.
            using heddle::rawv::int32;
            using heddle::rawv::ParamValue;
            using Wp = heddle_InBlockCurve::Wp;
            struct Pt { uint32_t paramId; size_t idx; float v1; };
            std::vector<Pt> pts;
            juce::AudioBuffer<float>* cur = &workIn_;
            for (size_t s = 0; s < cfg_.slots.size(); ++s) {
                const auto& sc = cfg_.slots[s];
                if (!sc.enabled) continue;
                juce::AudioBuffer<float>* next = (cur == &workA_) ? &workB_ : &workA_;
                for (int c = 0; c < width; ++c) {
                    inPtrs[c]  = cur->getWritePointer(c);
                    outPtrs[c] = next->getWritePointer(c);
                }
                changes.clear();
                pts.clear();
                for (const auto& scv : slotsCurve_) {
                    if (scv.first != (int) s) continue;
                    for (const auto& c : scv.second) {
                        CurveEntry& e = curveSlots_[c.idx];
                        // 0.1.36: ONE-point queue (offset 0, the block-start
                        // chord value held across the block) -- the exact
                        // shape JUCE's own host wrapper sends to every VST3
                        // plugin in every DAW. The previous multi-point
                        // (2-point + in-block kinks) queues rendered
                        // kResultOk yet were silently ignored by FabFilter
                        // (0.1.35 field logs: raw=OK/0, curveSets climbing,
                        // plugin never moved). Block-quantised staircase at
                        // the pace rate; smooth per-sample interpolation was
                        // the bonus, correctness first.
                        const double b = static_cast<double>(curBlock);
                        const float v0 = heddle_InBlockCurve::evalCurve(
                            e.window.data(), e.window.size(), b, e.carry);
                        changes.appendOne(c.paramId, (ParamValue) v0);
                        pts.push_back({c.paramId, c.idx, v0});
                        // Debug window: per-block SEND log. The env-gated
                        // dbgWinFile_ is nullptr in normal (non-debug) runs,
                        // so EVERY write in this block must be guarded -- the
                        // loop and trailing newline previously ran unguarded
                        // and dereferenced a null FILE* on the first curve
                        // block, killing the host (0xC0000409) in non-debug.
                        if (dbgWin_ && dbgWinFile_) {
                            std::fprintf(dbgWinFile_, "SEND blk=%u p=%u npts=1"
                                         " (0,%.6f)\n",
                                         curBlock, c.paramId, (double) v0);
                        }
                    }
                }
                const int processed = backend_.rawProcess(
                    sc.id, inPtrs.data(), outPtrs.data(), width,
                    static_cast<int>(S),
                    static_cast<void*>(&changes));  // 0.1.40: always a valid object (JUCE parity)
                if (processed == static_cast<int>(S)) {
                    g_rawOk.fetch_add(1, std::memory_order_relaxed);  // 0.1.35
                    for (const Pt& p : pts)
                        curveSlots_[p.idx].carry = p.v1;  // plugin latches v1
                } else {
                    g_rawFail.fetch_add(1, std::memory_order_relaxed); // 0.1.35
                    // 0.1.35: one log per slot. The silent fallback hid the
                    // FabFilter break for three releases -- never again.
                    // (Audio thread only; no lock needed.)
                    static std::set<std::string> rawFailLogged;
                    if (rawFailLogged.insert(sc.id).second)
                        logInfo("raw: VST3 raw process failed for slot '"
                                + sc.id + "' (processed="
                                + std::to_string(processed) + ", want "
                                + std::to_string(S)
                                + ") -- JUCE fallback latch for this block");
                }
                if (processed != static_cast<int>(S)) {
                    // No raw interface (non-VST3) or raw call failed: latch the
                    // block-start chord and run the whole block via JUCE.
                    pushCurveAtSlot((int) s, curBlock, S, 0);
                    const int p2 = backend_.processChannels(
                        sc.id, inPtrs.data(), outPtrs.data(), width,
                        static_cast<int>(S));
                    if (p2 != static_cast<int>(S)) {
                        logErr("slot '" + sc.id + "' failed to process " +
                               std::to_string(S) + " frames (got " +
                               std::to_string(p2) + ")");
                        return;
                    }
                }
                cur = next;
            }
            // Output: after the last slot, `cur` holds the fully-rendered block.
            {
                juce::AudioBuffer<float>* out = &workIn_;
                for (const auto& sc : cfg_.slots)
                    if (sc.enabled) out = (out == &workA_) ? &workB_ : &workA_;
                const int n = std::min(workOut_.getNumChannels(), out->getNumChannels());
                for (int c = 0; c < n; ++c)
                    workOut_.copyFrom(c, 0, *out, c, 0, frames);
            }
            chainFrame_.fetch_add(frames, std::memory_order_relaxed);
            return;
        }

        // ---- curve_resolution > 0 : sub-block staircase path ---------------
        // Segment the block into sub-blocks of `seg` samples; at each sub-block,
        // push every active param for each enabled slot at the chord value for
        // its first sample, then run the slot ping-pong for that slice via
        // processChannels (explicit per-channel pointers at offset `done`, since
        // the work buffers' channel stride is the full block, not `seg`).
        const uint32_t seg =
            std::max<uint32_t>(1, static_cast<uint32_t>(curveSubstep_));
        std::vector<const float*> inPtrs(width, nullptr);
        std::vector<float*> outPtrs(width, nullptr);
        uint32_t done = 0;
        while (done < S) {
            const uint32_t n = std::min(seg, S - done);
            // Push the chord for this sub-block before processing it.
            for (int s = 0; s < (int)cfg_.slots.size(); ++s)
                if (cfg_.slots[s].enabled)
                    pushCurveAtSlot(s, curBlock, S, done);
            // Ping-pong this slice.
            juce::AudioBuffer<float>* cur = &workIn_;
            for (const auto& sc : cfg_.slots) {
                if (!sc.enabled) continue;
                juce::AudioBuffer<float>* next = (cur == &workA_) ? &workB_ : &workA_;
                for (int c = 0; c < width; ++c) {
                    inPtrs[c] = cur->getWritePointer(c);   // + done below
                    outPtrs[c] = next->getWritePointer(c);
                }
                for (int c = 0; c < width; ++c) inPtrs[c] += done;
                for (int c = 0; c < width; ++c) outPtrs[c] += done;
                const int processed =
                    backend_.processChannels(sc.id, inPtrs.data(), outPtrs.data(),
                                             width, static_cast<int>(n));
                if (processed != static_cast<int>(n)) {
                    logErr("slot '" + sc.id + "' failed to process sub-block of " +
                           std::to_string(n) + " frames (got " + std::to_string(processed) + ")");
                    return;  // abort the block; caller treats it as done
                }
                cur = next;
            }
            done += n;
        }
        // Output: after the last segment, `cur` holds the fully-rendered block
        // (each segment wrote its disjoint slice). Copy all of it to workOut_.
        {
            juce::AudioBuffer<float>* cur = &workIn_;
            for (const auto& sc : cfg_.slots)
                if (sc.enabled) cur = (cur == &workA_) ? &workB_ : &workA_;
            const int n = std::min(workOut_.getNumChannels(), cur->getNumChannels());
            for (int c = 0; c < n; ++c)
                workOut_.copyFrom(c, 0, *cur, c, 0, frames);
        }
        chainFrame_.fetch_add(frames, std::memory_order_relaxed);
    }

    // ---- curve automation (message thread, dynamic timer) -------------------
    // Moved out of the audio callback: it only touches the chain model, the
    // user-lock map, and backend_ param pushes (all JUCE thread-safe). The
    // timer runs at 2 ticks per audio block (2*sampleRate/blockSize Hz,
    // floored at 5 ms to protect the OSC poll): one tick per block is the
    // minimum rate at which the plugin keeps up with a block-changing curve,
    // two gives margin, and at 48 kHz / 1024 that is ~94 Hz.
    //
    // Push discipline (plugins expose hundreds of controls): a param is
    // only pushed while its curve still has an UPKOMING keyframe. Static
    // params and finished curves cost exactly nothing; the work scales with
    // the number of curves currently in motion, not the plugin's parameter
    // count.
    void curveAutomationTick() {
        const int64_t frame = chainFrame_.load(std::memory_order_relaxed);
        for (const auto& kv : curveTables_) {
            const int slotIdx = kv.first;
            if (slotIdx < 0 || slotIdx >= (int)cfg_.slots.size()) continue;
            const SlotConfig& sc = cfg_.slots[slotIdx];
            if (!sc.enabled) continue;
            std::vector<std::pair<std::string, float>> changed;
            for (const auto& name : kv.second) {
                const ParamSpec* spec = sc.paramSpec(name);
                if (spec == nullptr) continue;
                // No keyframe after the playhead: the curve is finished, the
                // plugin already holds the last value, and nothing will move
                // it again. Skip the push entirely (and the bookkeeping).
                if (!spec->hasUpcoming(frame)) continue;
                const Param* pp = chain.slot(slotIdx) ? chain.slot(slotIdx)->findByName(name) : nullptr;
                // In in-block mode a param under an active in-block curve is
                // owned by the audio staircase (pushed per sub-block); the tick
                // must not race it. (In legacy mode isCurveActive is false.)
                if (pp != nullptr && isCurveActive(slotIdx, pp->id)) {
                    prevCurve_[std::make_pair(slotIdx, name)] =
                        Param::clamp01(spec->at(frame));
                    continue;
                }
                const float v = Param::clamp01(spec->at(frame));
                const auto key = std::make_pair(slotIdx, name);
                auto it = prevCurve_.find(key);
                if (it == prevCurve_.end() || std::fabs(v - it->second) > 1e-6f) {
                    const auto lk = userLocked_.find(key);
                    if (lk == userLocked_.end() || !lk->second)
                        changed.emplace_back(name, v);
                    prevCurve_[key] = v;
                }
            }
            if (!changed.empty())
                backend_.setParams(sc.id, changed);
        }
    }

    // Message thread: the automation cadence is 2 ticks per audio block at
    // the current sample rate (period = blockSize / (2*sampleRate) seconds;
    // 5 ms floor). It is computed as a PERIOD, not as the timer interval:
    // the JUCE timer keeps polling OSC at a constant 5 ms and
    // curveAutomationTick() is gated inside timerCallback() by this period,
    // so a large block (long period) never slows the OSC poll, and a tiny
    // block never starves it.
    void updateAutomationPeriod() {
        const double sr =
            (devRate_ > 0.0) ? devRate_ :
            (cfg_.sampleRate > 0 ? static_cast<double>(cfg_.sampleRate) : 48000.0);
        const int blk =
            (devBlock_ > 0) ? devBlock_ :
            (cfg_.blockSize > 0 ? cfg_.blockSize : 512);
        int periodMs = (int)std::lround(1000.0 * blk / (2.0 * sr));
        if (periodMs < 5) periodMs = 5;
        if (periodMs != automationPeriodMs_) {
            automationPeriodMs_ = periodMs;
            lastAutoMs_ = 0;  // re-arm the gate
        }
    }

    // ---- structural swap quiesce (message thread) ----------------------------
    // Waits until the in-flight audio block (if any) finishes, so the
    // message thread can swap cfg_ / plugin instances with no callback
    // running. Bounded by one block (~1-21 ms at 48 kHz; ~1 ms in
    // null/ring mode). The audio side NEVER waits for the message thread —
    // only this direction exists.
    void quiesceAudio() {
        while (blockInFlight_.load(std::memory_order_acquire))
            juce::Thread::yield();
    }

    // Map slot index -> param names that are curves (automation only touches
    // these; static params were pushed once at load/apply time).
    void buildAutomationTables() {
        curveTables_.clear();
        prevCurve_.clear();
        for (size_t s = 0; s < cfg_.slots.size(); ++s) {
            std::vector<std::string> names;
            for (const auto& kv : cfg_.slots[s].params)
                if (kv.second.isCurve())
                    names.push_back(kv.first);
            if (!names.empty())
                curveTables_[static_cast<int>(s)] = std::move(names);
        }
    }

    void clearOverrides() {
        userLocked_.clear();
        prevCurve_.clear();
    }

    // True if (slotIdx, paramId) currently has an active in-block curve. Used
    // by curveAutomationTick to defer to the audio staircase (which owns the
    // plugin value) instead of racing it from the message-thread tick.
    bool isCurveActive(int slotIdx, uint32_t paramId) const {
        if (!inblock_) return false;
        const auto it = curveIndex_.find(std::make_pair(slotIdx, paramId));
        return it != curveIndex_.end() &&
               curveSlots_[it->second].active.load(std::memory_order_acquire);
    }

    // ---- in-block curve scheduler -------------------------------------------
    // Message thread: an OSC set is a WAYPOINT, not an immediate latch. Stamp
    // it at the block the audio thread has NOT started yet (audioBlock_ + 2)
    // and push it into the per-(slot,param) SPSC ring; the audio thread drains
    // the ring at the start of each block and renders the block as a
    // sample-accurate sub-block staircase. The model value is updated
    // (no plugin latch) so /chain queries reflect the request; the plugin's
    // live value is owned solely by the audio staircase.
    //
    // curveSlots_ is a fixed-size vector built once in initCurveSlots() (one
    // entry per enabled slot's param). After init its size/pointer are stable,
    // so the audio thread may iterate it while the message thread pushes
    // waypoints. Each entry is single-owner: ring = SPSC (msg push / audio
    // drain), window+carry = audio thread (seeded by the msg thread BEFORE the
    // atomic active flag is published), active = atomic (msg sets / audio
    // reads). No locks anywhere.
    void initCurveSlots() {
        curveSlots_.clear();
        curveIndex_.clear();
        for (int s = 0; s < (int)cfg_.slots.size(); ++s) {
            if (!cfg_.slots[s].enabled) continue;
            const ParamSet* ps = chain.slot(s);
            if (ps == nullptr) continue;
            for (const Param& p : ps->params) {
                curveIndex_[std::make_pair(s, p.id)] = curveSlots_.size();
                // emplace (in-place default construction): CurveEntry is
                // non-movable (atomics), so push_back of a temporary won't
                // compile; deque emplace constructs the node in place.
                curveSlots_.emplace_back();
                curveSlots_.back().slotIdx = s;
                curveSlots_.back().paramId = p.id;
            }
        }
    }

    // delay/duration semantics (sub-block scheduling):
    //   anchorPos = curBlock + delay     (delay=0 -> curBlock: EXACTLY the
    //             committed click-verified behaviour; delay shifts FRACTIONALLY,
    //             so 0.5 = mid-block),
    //   targetPos = anchorPos + duration (duration = -1 sentinel / missing ->
    //             kLookahead blocks: the legacy two-block ramp, byte-identical
    //             to the committed code for the default single-float set).
    // delay >= 0 keeps every set at/after the current block, so blocks already
    // committed never bend retroactively (no click at "now").
    void scheduleCurveSet(int slotIdx, uint32_t paramId, float v01,
                          float delay = 0.f, float duration = -1.f) {
        if (slotIdx < 0 || slotIdx >= (int)cfg_.slots.size()) return;
        const auto it = curveIndex_.find(std::make_pair(slotIdx, paramId));
        if (it == curveIndex_.end()) return;
        g_curveSets.fetch_add(1, std::memory_order_relaxed);  // 0.1.34 (D4)
        CurveEntry& e = curveSlots_[it->second];
        const float v = Param::clamp01(v01);
        const uint32_t curBlock = audioBlock_.load(std::memory_order_acquire);
        const ParamSet* ps = chain.slot(slotIdx);
        const Param* pp = (ps != nullptr) ? ps->find(paramId) : nullptr;
        // Push TWO waypoints: an ANCHOR at anchorPos and the TARGET at
        // targetPos. The anchor's pushed value is the current model value; the
        // audio thread RE-RESOLVES it at drain time against the up-to-date
        // window (evalCurve at anchorPos) so a late set that lands inside a
        // running ramp bends forward from the ACTUAL held value, never backward
        // (the per-set anchor that killed the retroactive-bend click). Byte-
        // identical to the committed model-value anchor whenever the set lands
        // at a ramp boundary (the verified two-block case).
        // duration < 0 is the core-layer sentinel for "default ramp length"
        // (kLookahead is a host constant core cannot know); duration == 0 is a
        // HARD SNAP: anchor and target collapse to one position -> a one-sample
        // value jump, the fastest change the raw per-sample queue can express.
        const float d = (delay > 0.f) ? delay : 0.f;
        const float dur = (duration < 0.f) ? (float) kLookahead : duration;
        const double anchorPos = (double) curBlock + (double) d;
        const double targetPos = anchorPos + (double) dur;
        const float old = (pp != nullptr) ? pp->value : v;  // drain re-resolves
        e.ring.push(anchorPos, old, /*anchor=*/true);
        if (!e.active.load(std::memory_order_relaxed))
            e.active.store(true, std::memory_order_release);
        e.ring.push(targetPos, v, /*anchor=*/false);
        if (dbgWin_ && dbgWinFile_)
            std::fprintf(dbgWinFile_, "SET slot=%d cur=%u anchor(%.2f,?) "
                       "target(%.2f,%.4f) dur=%.2f\n", slotIdx, curBlock,
                       (double)anchorPos, (double)targetPos, v, (double)dur);
        chain.setParamModelById(slotIdx, paramId, v);
        // 0.1.41 DISPLAY path: the queue waypoints above move the DSP; the
        // plugin's GUI reads the CONTROLLER store, which queue application
        // does not sync (field-verified: freshly created editors read stale
        // values). setParamNormalized is the spec'd host->GUI lever ("update
        // the according GUI element(s) only!" - no echo, so no loop with the
        // queue). Target value on the message thread: the display snaps to
        // the target while the audio ramps. No-op when the plugin's controller
        // is not QI-able from the component (logged at startup per slot).
        // 0.1.42: throttled (~4 Hz per param, final value always delivered)
        // - see JuceBackend::noteParamDisplay/flushParamDisplays.
        backend_.noteParamDisplay(chain.slotName(slotIdx), paramId, v);
    }

    void clearCurvesForSlot(int slotIdx) {
        // Called with audio quiesced (handleReset / hot-apply), so deactivating
        // entries here cannot race a concurrent drain.
        for (auto& e : curveSlots_)
            if (e.slotIdx == slotIdx)
                e.active.store(false, std::memory_order_relaxed);
    }

    void clearAllCurves() {
        for (auto& e : curveSlots_)
            e.active.store(false, std::memory_order_relaxed);
    }

    // Audio thread (start of block `block`): drain every active curve's SPSC
    // ring into its ordered waypoint window and keep only the last waypoint
    // at/BEFORE the current block (the continuity anchor) plus all future
    // waypoints -- everything older is dead weight for evalCurve, which uses
    // the nearest-left waypoint only. This bounds the window to ~one ring of
    // pending waypoints regardless of how long a curve has been running.
    //
    // The batch is in ARRIVAL order and each set contributes a consecutive
    // (anchor, target) pair (the ring is FIFO and scheduleCurveSet pushes
    // them back to back); anchor positions are non-decreasing (the message
    // thread stamps from the monotonic audio-block counter). For each anchor
    // the value is RE-RESOLVED against the window state BEFORE the pair:
    // evalCurve(window, anchorPos) with hold = the pushed model value (the
    // plugin's current value when nothing is scheduled). That is the
    // click-free bend: a late set bends the curve forward from the TRUE
    // staircase value at its anchor, never from a stale requested value;
    // a same-position burst collapses to the last set starting from the true
    // value (the earlier set's in-flight target is superseded, not chained
    // to). Superseded targets are left in the window harmlessly: evalCurve's
    // nearest-left scan can only pick a later-arrived wp at the same or an
    // earlier position, and the block's queue value (0.1.36: the single
    // offset-0 point) comes from evalCurve, which only ever picks a later-
    // arrived waypoint at the same or an earlier position.
    void prepareCurvesForBlock(uint32_t block) {
        slotsCurve_.clear();
        for (size_t i = 0; i < curveSlots_.size(); ++i) {
            CurveEntry& e = curveSlots_[i];
            if (!e.active.load(std::memory_order_acquire)) continue;
            heddle_InBlockCurve::Wp buf[512];
            const size_t n = e.ring.takeAll(buf, 512);
            if (n > 0) {
                auto& w = e.window;
                w.reserve(w.size() + n);
                for (size_t j = 0; j < n; ++j) {
                    if (buf[j].anchor) {
                        // Resolve against the window state before this set's
                        // pair (the anchor is not in w yet); the hold is the
                        // pushed model value (valid for positions before the
                        // first scheduled point = the plugin's current value).
                        buf[j].value = heddle_InBlockCurve::evalCurve(
                            w.data(), w.size(), buf[j].block, buf[j].value);
                    }
                    w.push_back(buf[j]);
                }
                // Drop everything older than the last completed waypoint.
                size_t keepFrom = w.size();
                for (size_t j = w.size(); j-- > 0;) {
                    if (w[j].block <= block) { keepFrom = j; break; }
                }
                if (keepFrom > 0) w.erase(w.begin(), w.begin() + keepFrom);
            }
            if (dbgWin_ && dbgWinFile_) {
                const float modelVal = (chain.slot(e.slotIdx) != nullptr)
                    ? (chain.slot(e.slotIdx)->find(e.paramId)
                           ? chain.slot(e.slotIdx)->find(e.paramId)->value : -1.f)
                    : -2.f;
                std::fprintf(dbgWinFile_, "B %u drain=%zu win=[", block, n);
                for (size_t j = 0; j < e.window.size(); ++j)
                    std::fprintf(dbgWinFile_, "%s(%.1f,%.4f)",
                        j ? " " : "", (double)e.window[j].block, e.window[j].value);
                std::fprintf(dbgWinFile_, "] carry=%.6f model=%.6f\n", e.carry, modelVal);
            }
            // 0.1.36: retire the curve once its whole waypoint window lies in
            // the past -- the ramp is complete and the plugin holds the final
            // value via carry. Without this, active entries never retired: the
            // 0.1.35 field log showed raw= counting EVERY block for minutes
            // after curveSets plateaued (pointless raw spins at block rate).
            // A new scheduleCurveSet re-activates the entry.
            if (!e.window.empty()
                && (double) e.window.back().block + 1.0 < (double) block) {
                e.active.store(false, std::memory_order_release);
                continue;
            }
            slotsCurve_.push_back(
                {e.slotIdx, {{e.paramId, i}}});
        }
    }

    // Audio thread: push every active param of `slotIdx` to the plugin at the
    // chord value for sub-block sample `p` (of `S`) within block `block`.
    void pushCurveAtSlot(int slotIdx, uint32_t block, uint32_t S, uint32_t p) {
        for (const auto& sc : slotsCurve_) {
            if (sc.first != slotIdx) continue;
            for (const auto& c : sc.second) {
                CurveEntry& e = curveSlots_[c.idx];
                const float v = heddle_InBlockCurve::chordAt(
                    e.window.data(), e.window.size(), block, S, p, e.carry);
                e.carry = v;                 // the plugin now latches v
                backend_.setParam(cfg_.slots[slotIdx].id, c.paramId, v);
            }
        }
    }

    // ---- OSC (message thread; model state is message-thread-only) ------------
    // No locks: the chain model, cfg_, curve tables, and the user-lock map
    // are written only on this thread. The one structural mutation (hot
    // apply, which swaps plugin instances) first quiesces the audio side.
    void reply(const std::string& addr, const std::string& text,
               const OscUdp::SourceAddr& src) {
        osc_.sendTo(OscMsg::make(addr, text), src);
    }

    void handleOsc(const OscMsg& msg, const OscUdp::SourceAddr& src) {
        // 00035 live capture (00033 P1 folded in): routed BEFORE the core
        // classify(), which would read /chain/match/* as slot "match".
        if (msg.addr.rfind("/chain/match/", 0) == 0) {
            onMatchRequest(msg);
            return;
        }
        // 00040(a): host command catalog for control-surface discovery.
        if (msg.addr == "/chain/commands") {
            handleCommands(src);
            return;
        }
        // 00041: MIDI note feed - /chain/<slot>/{note,notoff,trig} and the
        // chain-level broadcast /chain/{note,notoff,trig} (the rack's DAW
        // passthrough uses the broadcast form). Routed BEFORE classify(),
        // which would read them as param sets on a slot/param named
        // "note"/"trig" (reserved words, like quit/status).
        if (msg.addr.rfind("/chain/", 0) == 0) {
            std::string slotTok, cmd;
            if (parseNoteAddr(msg.addr, slotTok, cmd)) {
                handleNoteRequest(msg, slotTok, cmd, src);
                return;
            }
        }
        const osc_addr::ParamAction a = osc_addr::classify(msg);
        switch (a.op) {
        case osc_addr::ParamAction::Op::QueryChain:
            handleQueryChain(src);
            return;
        case osc_addr::ParamAction::Op::QueryAll:
            handleQuerySlot(a.slotToken, src);
            return;
        case osc_addr::ParamAction::Op::SetByName:
        case osc_addr::ParamAction::Op::SetById:
            handleSet(a, src);
            return;
        case osc_addr::ParamAction::Op::ResetSlot:
            handleReset(a.slotToken, src);
            return;
        case osc_addr::ParamAction::Op::ResetAll:
            handleResetAll(src);
            return;
        case osc_addr::ParamAction::Op::ApplyPath:
            handleApply(a.blob, src, true);
            return;
        case osc_addr::ParamAction::Op::ApplyBlob:
            handleApply(a.blob, src, false);
            return;
        default:
            break;
        }
        // Host extensions (not part of the core classify() surface).
        if (msg.addr == "/chain/status") {
            reply("/reply/status", statusLine(), src);
        } else if (msg.addr == "/chain/quit") {
            reply("/reply/status", "quitting", src);
            quit_.store(true);
        } else if (msg.addr == "/heddle/vst-down") {
            onVstDown(msg);   // 0.1.16f: a VST of this chain went away
        } else if (msg.addr == "/heddle/ui") {
            onUiRequest(msg); // 0.1.31 (task 00028): rack double-click
        } else if (msg.addr.rfind("/morph/", 0) == 0) {
            onMorphRequest(msg); // 00034 M1: morph state capture/load/status
        } else if (warnedUnknownAddr_.insert(msg.addr).second) {
            // 0.1.34 (task 00032 D4): unknown addresses were dropped silently.
            // (A "full"/"raw" mode misconfig lands here: raw /fader1 etc.)
            logInfo("osc: unknown address '" + msg.addr
                    + "' ignored (once per address)");
        }
    }

    // ---- 00041: MIDI note feed OSC surface --------------------------------
    //   /chain/<slot>/note   [key] [vel]           latch (held until notoff)
    //   /chain/<slot>/notoff [key]                 release (v1: any key clears)
    //   /chain/<slot>/trig   [key] [vel] [dur_ms]  one-shot, auto note-off
    //   /chain/{note,notoff,trig} ...              broadcast to all enabled
    //                                              slots (rack DAW passthrough)
    // Args are OSC ints (floats accepted, rounded). Reply: /reply/note with
    // an "ok=" summary, or "error: ..." on bad input / unknown slot.
    static bool noteCmdWord(const std::string& s) {
        return s == "note" || s == "notoff" || s == "trig";
    }

    // Split "/chain/..." into (slotTok, cmd) when it is a note command;
    // slotTok empty = chain-level broadcast. Returns false for everything
    // else (the caller then falls through to classify()).
    static bool parseNoteAddr(const std::string& addr, std::string& slotTok,
                              std::string& cmd) {
        const std::string pfx = "/chain/";
        if (addr.rfind(pfx, 0) != 0) return false;
        const std::string rest = addr.substr(pfx.size());
        std::vector<std::string> toks;
        size_t i = 0;
        while (true) {
            const size_t j = rest.find('/', i);
            toks.push_back(rest.substr(i, (j == std::string::npos
                                               ? rest.size() : j) - i));
            if (j == std::string::npos) break;
            i = j + 1;
        }
        if (toks.size() == 1) {
            if (!noteCmdWord(toks[0])) return false;
            slotTok.clear();
            cmd = toks[0];
            return true;
        }
        if (toks.size() == 2 && noteCmdWord(toks[1])) {
            slotTok = toks[0];
            cmd = toks[1];
            return true;
        }
        return false;
    }

    void handleNoteRequest(const OscMsg& msg, const std::string& slotTok,
                           const std::string& cmd,
                           const OscUdp::SourceAddr& src) {
        std::vector<int> nums;
        for (auto v : msg.ints) nums.push_back((int) v);
        if (nums.empty())
            for (auto v : msg.floats) nums.push_back((int) std::lround(v));
        auto arg = [&nums](size_t i, int dflt) -> int {
            return i < nums.size() ? nums[i] : dflt;
        };
        const int key = arg(0, -1), vel = arg(1, 100), durMs = arg(2, 0);
        if (cmd != "notoff" && (key < 0 || key > 127)) {
            reply("/reply/note", "error: key required (int 0..127)", src);
            return;
        }
        if (cmd == "trig" && (durMs < 0 || durMs > 60000)) {
            reply("/reply/note", "error: dur_ms out of range (0..60000)", src);
            return;
        }
        // Targets: one named slot, or every enabled SOURCE slot (broadcast).
        // 00044: note commands address source slots only - processors have
        // no note input, so targeting one is an explicit error, not a no-op.
        std::vector<std::string> targets;
        if (slotTok.empty()) {
            for (const auto& sc : cfg_.slots)
                if (sc.enabled && sc.isSourceSlot()) targets.push_back(sc.id);
        } else {
            const int idx = chain.resolveSlot(slotTok);
            if (idx < 0) {
                reply("/reply/note", "error: no such slot '" + slotTok + "'",
                      src);
                return;
            }
            if (idx >= 0 && idx < (int)cfg_.slots.size() &&
                !cfg_.slots[idx].isSourceSlot()) {
                reply("/reply/note", "error: slot '" + slotTok +
                      "' is a processor (note commands need a source slot)",
                      src);
                return;
            }
            targets.push_back(slotTok);
        }
        if (targets.empty()) {
            reply("/reply/note", "error: no enabled source slots", src);
            return;
        }
        int ok = 0;
        for (const auto& sid : targets) {
            bool done = false;
            if (cmd == "note")         done = backend_.noteOn(sid, key, vel);
            else if (cmd == "notoff")  done = backend_.noteOff(sid, key);
            else                       done = backend_.noteTrig(sid, key, vel, durMs);
            if (done) ok++;
        }
        std::string detail;
        if (cmd == "note")
            detail = " key=" + std::to_string(key) + " vel=" + std::to_string(vel);
        else if (cmd == "trig")
            detail = " key=" + std::to_string(key) + " vel=" + std::to_string(vel)
                     + " dur_ms=" + std::to_string(durMs);
        reply("/reply/note",
              cmd + ":" + (slotTok.empty() ? "all" : slotTok) + detail
                  + " ok=" + std::to_string(ok) + "/" + std::to_string(targets.size()),
              src);
        logInfo("osc: note feed " + cmd + (slotTok.empty() ? " (all)" : " " + slotTok)
                + detail + " -> " + std::to_string(ok) + "/"
                + std::to_string(targets.size()));
    }

    // ---- 0.1.31 (task 00028): /heddle/ui + values sidecar ----------------
    // Wire: "/heddle/ui" [slotToken:string] [action:int]  (action 1/absent =
    // open-or-focus, 0 = close). Fire-and-forget from the rack's slot-list
    // double-click; same send shape as the vst-down bye.
    // 0.1.35: the sidecar is keyed by the CHAIN NAME, not by the per-launch
    // config file. Every rack launch writes a fresh chain-<prefix>.json, so a
    // sidecar beside it was orphaned on every restart -- the exact
    // "settings I set in the Pro-Q3 UI are not restored" report. With a name
    // the path is stable across launches (and follows the config dir after
    // the HEDDLE_HOME migration). Empty name -> legacy per-launch keying.
    static std::string sanitizeFileName(std::string s) {
        std::string out;
        for (const char c : s)
            if (c >= 32 && std::string("<>:\"/\\|?*").find(c) == std::string::npos)
                out += c;
        while (!out.empty() && (out.back() == ' ' || out.back() == '.'))
            out.pop_back();
        return out;
    }

    std::string configDir() const {
        const std::string p = args_.configPath;
        const size_t slash = p.find_last_of("/\\");
        return slash == std::string::npos ? std::string(".")
                                          : p.substr(0, slash);
    }

    std::string valuesFilePath() const {
        const std::string name = sanitizeFileName(cfg_.name);
        if (name.empty()) {
            std::string p = args_.configPath;   // legacy: per-launch keying
            const std::string ext = ".json";
            if (p.size() > ext.size()
                && p.compare(p.size() - ext.size(), ext.size(), ext) == 0)
                p.erase(p.size() - ext.size());
            return p + ".values.json";
        }
        std::string p = configDir();
        if (!p.empty() && p.back() != '/' && p.back() != '\\')
            p += '/';
        return p + name + ".values.json";
    }

    // 0.1.35 one-shot bootstrap: before name-keyed sidecars existed, values
    // lived beside the per-launch chain config. If the name-keyed file is
    // missing, adopt the NEWEST legacy sidecar whose chain config carries
    // this exact chain name -- the user's saved settings survive the upgrade,
    // and the next editor close re-saves under the stable name.
    std::string legacySidecarForChainName() const {
        const juce::File dir(configDir());
        const juce::Array<juce::File> files =
            dir.findChildFiles(juce::File::findFiles, false, "chain-*.values.json");
        juce::File best;
        bool haveBest = false;
        for (const juce::File& f : files) {
            const juce::String fn = f.getFileName();
            if (!fn.endsWith(".values.json")) continue;
            const juce::String cfgName =
                fn.substring(0, fn.length() - 12) + ".json";   // strip suffix
            const juce::File cfgFile = dir.getChildFile(cfgName);
            if (!cfgFile.existsAsFile()) continue;
            std::ifstream cf(cfgFile.getFullPathName().toStdString());
            nlohmann::json j;
            try { cf >> j; } catch (const std::exception&) { continue; }
            if (!j.contains("name") || !j["name"].is_string()) continue;
            if (j["name"].get<std::string>() != cfg_.name) continue;
            if (!haveBest
                || f.getLastModificationTime() > best.getLastModificationTime()) {
                best = f;
                haveBest = true;
            }
        }
        return haveBest ? best.getFullPathName().toStdString() : std::string();
    }

    void onUiRequest(const OscMsg& msg) {
        if (msg.strs.empty()) {
            reply("/reply/status", "ui: needs a slot token", lastSrc_);
            return;
        }
        const int idx = chain.resolveSlot(msg.strs[0]);
        if (idx < 0) {
            reply("/reply/status", "ui: unknown slot: " + msg.strs[0], lastSrc_);
            logInfo("ui: unknown slot '" + msg.strs[0] + "'");
            return;
        }
        const std::string sid = chain.slotName(idx);
        const bool open = msg.ints.empty() || msg.ints[0] != 0;
        if (!open) {
            for (auto& w : uiWins_)
                if (w.slotId == sid) {
                    // A deliberate close -- save exactly like the window's
                    // own close button (user decision 2026-12-12: every
                    // save is a deliberate act; this is one).
                    saveEditorValues();
                    pendingUiClose_ = sid;
                }
            return;
        }
        for (auto& w : uiWins_)
            if (w.slotId == sid) {
                w.win->toFront(true);
                logInfo("ui: focusing existing editor window for '" + sid + "'");
                return;
            }
        createUiWindow(sid);
    }

    void createUiWindow(const std::string& sid) {
        auto* proc = backend_.processorFor(sid);
        if (proc == nullptr) {
            logInfo("ui: slot '" + sid + "' is not loaded");
            return;
        }
        if (!proc->hasEditor()) {
            logInfo("ui: plugin '" + sid + "' has no editor");
            return;
        }
        juce::AudioProcessorEditor* ed = proc->createEditor();
        if (ed == nullptr) {
            logInfo("ui: editor creation failed for '" + sid + "'");
            return;
        }
        auto win = std::make_unique<UiWindow>(
            juce::String(proc->getName()) + juce::String(" (Heddle)"),
            [this, sid] {
                saveEditorValues();          // deliberate user act (decision 2)
                pendingUiClose_ = sid;       // timer removes the window
            });
        win->setContentNonOwned(ed, true);   // window owns the editor
        win->setSize(ed->getWidth(),
                     ed->getHeight() + win->getTitleBarHeight());
        win->setResizable(false, true);
        win->setVisible(true);
        win->toFront(true);
        uiWins_.push_back(UiWin{sid, std::move(win)});
        logInfo(std::string("ui: opened editor window for '") + sid + "' ("
                + juce::String(ed->getWidth()).toStdString() + "x"
                + juce::String(ed->getHeight()).toStdString() + ")");
    }

    // Snapshot EVERY loaded slot's live (normalized) values into the sidecar.
    // Called ONLY from the editor-window close path.
    void saveEditorValues() {
        nlohmann::json j;
        int n = 0, slotCount = 0;
        for (int i = 0; i < chain.numSlots(); ++i) {
            const std::string sid = chain.slotName(i);
            const ParamSet* ps = chain.slot(i);
            if (ps == nullptr || ps->params.empty()) continue;
            bool any = false;
            for (const auto& p : ps->params) {
                const float v = backend_.paramValue(sid, p.id);
                if (v < 0.f) continue;
                // 0.1.37: key = "<paramId>:<title>" -- the VST3 ParamID is
                // collision-free by construction; the title stays for humans
                // and for the legacy fallback on restore. Title-only keys
                // collapsed FabFilter's duplicate titles (517 saved values
                // -> 387 distinct keys in the user's field sidecar).
                j["values"][sid][std::to_string(p.id) + ":" + p.title]
                    = (double) v;
                ++n;
                any = true;
            }
            if (any) ++slotCount;
        }
        const std::string path = valuesFilePath();
        std::ofstream f(path, std::ios::trunc);
        if (!f) {
            logErr("values: cannot write " + path);
            return;
        }
        f << j.dump(2);
        logInfo("values: saved " + std::to_string(n) + " param(s) across "
                + std::to_string(slotCount) + " slot(s) -> " + path);
    }

    // Startup restore: apply the sidecar BEFORE audio starts. 0.1.37:
    // two key formats -- "<paramId>:<title>" (current, applied by ID,
    // collision-free) and bare title (legacy files, applied by name via the
    // backend's setParams path). Unknown ids/names are skipped by the
    // backend contract (e.g. after a plugin swap).
    void restoreSavedValues() {
        std::string path = valuesFilePath();
        if (!juce::File(path).existsAsFile()) {
            // 0.1.35: pre-name-keying sidecar bootstrap (see helper).
            const std::string legacy = legacySidecarForChainName();
            if (!legacy.empty()) {
                logInfo("values: adopting legacy sidecar " + legacy
                        + " (chain '" + cfg_.name + "'; re-saved on next "
                          "editor close under the stable name)");
                path = legacy;
            }
        }
        std::ifstream f(path);
        if (!f) return;   // no sidecar -> plugin defaults (the old behaviour)
        nlohmann::json j;
        try {
            f >> j;
        } catch (const std::exception& e) {
            logErr(std::string("values: sidecar parse failed (") + e.what()
                   + ") -- using plugin defaults");
            return;
        }
        if (!j.contains("values") || !j["values"].is_object()) return;
        int n = 0, slotCount = 0;
        for (auto& [sid, vals] : j["values"].items()) {
            std::vector<std::pair<std::string, float>> named;   // legacy titles
            int byId = 0;                                       // "<id>:<title>"
            for (auto& [pname, v] : vals.items()) {
                if (!v.is_number()) continue;
                const float fv = (float) v.get<double>();
                const size_t colon = pname.find(':');
                // Explicit digit scan -- do NOT use find_first_not_of(str,
                // pos, count) here: its `count` constrains the ARGUMENT set,
                // not `this` (the 0.1.37 first cut read it the other way,
                // every id-key fell to the legacy path, and setParams'
                // slot-exists-true contract made bogus ids "apply").
                bool idKey = colon != std::string::npos && colon > 0;
                for (size_t k = 0; idKey && k < colon; ++k)
                    if (pname[k] < '0' || pname[k] > '9') idKey = false;
                if (idKey) {
                    // 0.1.37 format: apply by ParamID (collision-free); the
                    // title after the colon is informational.
                    const uint32_t pid =
                        (uint32_t) std::stoul(pname.substr(0, colon));
                    if (backend_.setParam(sid, pid, fv)) {
                        ++byId;
                        // 0.1.41: restored values go to the controller store
                        // too, so a freshly opened editor shows them. (Legacy
                        // title keys skip this -- setParams doesn't map back;
                        // 0.1.37+ files are id-keyed and always relay.)
                        backend_.noteParamDisplay(sid, pid, fv);
                        // 00034 M1: model in lockstep as well - capture reads
                        // the model, so a startup restore must not leave it
                        // at config defaults.
                        const int sidx = chain.resolveSlot(sid);
                        if (sidx >= 0) chain.setParamModelById(sidx, pid, fv);
                    }
                } else {
                    named.emplace_back(pname, fv);   // legacy title key
                }
                ++n;
            }
            bool applied = false;
            if (!named.empty() && backend_.setParams(sid, named)) applied = true;
            if (byId > 0) applied = true;
            if (applied) ++slotCount;
        }
        logInfo("values: restored " + std::to_string(n) + " value(s) to "
                + std::to_string(slotCount) + " slot(s) from " + path);
    }

    // ---- 00034 M1: three-state morph capture + persistence ------------------
    // A morph state = a snapshot of the live normalized values across all
    // loaded slots (same "<paramId>:<title>" keyspace as the values sidecar,
    // 0.1.37 id-space). States A/B/C are captured via OSC /morph/capture
    // <A|B|C>, auto-saved to <configDir>/<chainName>.morph.json, and restored
    // (NOT applied) at launch. Managed set = union of keys where the captured
    // states DISAGREE - params nobody touched stay untouched (00034 decision:
    // auto-detect, no allowlist). Topology warnings flag managed params with
    // a normalized jump > 0.5 (suspected categorical - cannot interpolate).
    struct MorphStates {
        bool has[3] = {false, false, false};
        std::string at[3];           // capture stamp (local time, human)
        nlohmann::json values[3];    // {sid: {"<id>:<title>": double}}
    };
    MorphStates morph_;
    // 00040(c) slice 1: named collections of ORDERED state snapshots.
    // Purely additive - A/B/C + the legacy morph commands + the audio push
    // path stay untouched; the audio thread never reads these (stateless
    // compute+apply only; live engine morph across a collection = slice 2).
    struct MorphCollState {
        std::string name;            // s1..sN or explicit
        std::string at;              // capture stamp
        nlohmann::json values;       // {sid: {"<id>:<title>": double}}
    };
    struct MorphCollection {
        std::vector<MorphCollState> states;
        int selected = -1;
    };
    std::map<std::string, MorphCollection> morphColls_;
    static constexpr size_t kMorphCollMaxStates = 64;
    static constexpr size_t kMorphCollMaxColls = 32;
    // 00034 M2: morph engine state. Position: atomic double (OSC thread
    // writes via /morph/set, audio thread reads per block - same pattern as
    // the curve machinery). Targets: rebuilt under morphMtx_ on activation
    // and on capture-while-active; the audio push iterates under the same
    // mutex (holds are short, no allocation on the push path).
    std::atomic<double> morphPos_{0.0};
    std::atomic<bool>   morphActive_{false};
    struct MorphTarget {
        int slotIdx = -1;
        uint32_t pid = 0;
        double a = 0.0, b = 0.0, c = 0.0;   // anchor normalized values [A,B,C]
        heddle::mo::MorphParamClass cls = heddle::mo::MorphParamClass::Linear;
        float minV = 0.f, maxV = 1.f;       // raw range (domain transforms)
    };
    std::vector<MorphTarget> morphTargets_;
    std::mutex morphMtx_;
    // Constant-volume trim (M2 decision 4): windowed RMS on the final output
    // steers a slow trim gain toward the RMS measured at activation (the
    // first real-signal window re-arms the target). Unity with no signal -
    // null-audio hosts never trim. State guarded by morphTrimMtx_ (callback
    // thread updates; /morph/stop resets from the OSC thread).
    std::atomic<double> morphTrimGain_{1.0};
    std::mutex morphTrimMtx_;
    double morphTrimTargetDb_ = -200.0;
    double morphTrimDb_ = 0.0;
    double morphTrimAccum_ = 0.0;
    uint64_t morphTrimFrames_ = 0;
    uint64_t morphTrimChCount_ = 0;
    // 250 ms window @ 44.1 kHz; other SRs scale proportionally (v1 note).
    static constexpr uint64_t kMorphTrimWindow = 11025;
    // ---- 00035 live capture mode (00033 P1 folded in) ----------------------
    // Dry/wet window taps for the match workflow: the audio thread fills
    // fixed-capacity buffers (stride-2 interleaved, max stereo); the message
    // thread (timerCallback) writes 16-bit WAV + meta once the window
    // elapses. State: 0 idle -> 1 capturing -> 2 write-pending -> 0.
    // Plain buffer writes happen-before the release stores of state 2; the
    // writer acquires on state, so the audio path needs no lock.
    static constexpr uint64_t kMatchCapMaxFrames = 44100ull * 30;  // spec 5-30 s
    std::atomic<int>      matchCapState_{0};
    std::atomic<uint64_t> matchCapFramesLeft_{0};
    std::atomic<uint64_t> matchCapWritten_{0};
    std::vector<float>    matchDryBuf_;   // capacity kMatchCapMaxFrames * 2
    std::vector<float>    matchWetBuf_;
    int      matchCapCh_ = 2;
    uint64_t matchCapTotal_ = 0;          // audio-written before state=2 (release)
    std::string matchRefPath_;
    std::string matchCapLast_ = "none";   // last written capture prefix (status)
    std::string matchApplyLast_ = "none"; // 00033 P3: last fit&apply summary (status)
    bool matchRunPending_ = false;      // 00040(a): /chain/match/run auto-apply handoff
    std::mutex  matchMtx_;                // buffer alloc + ref/last metadata

    std::string morphFilePath() const {
        const std::string name = sanitizeFileName(cfg_.name);
        if (!name.empty()) {
            std::string p = configDir();
            if (!p.empty() && p.back() != '/' && p.back() != '\\') p += '/';
            return p + name + ".morph.json";
        }
        std::string q = args_.configPath;   // unnamed: per-launch keying
        const std::string ext = ".json";
        if (q.size() > ext.size()
            && q.compare(q.size() - ext.size(), ext.size(), ext) == 0)
            q.erase(q.size() - ext.size());
        return q + ".morph.json";
    }

    // Snapshot of the live values (parallel to saveEditorValues, which is
    // deliberately left untouched - the 0.1.37 id-space path is user-critical).
    // Source = the MODEL (Param.value), NOT backend_.paramValue: under the
    // default in-block mode an OSC set becomes a curve waypoint whose chord
    // reaches the plugin through the raw VST3 queue, which never touches the
    // JUCE param cache - and a plugin that does not report back
    // (outputParameterChanges empty; e.g. the smoke plugin) leaves paramValue
    // frozen at load-time values. The 0.1.41 refreshModel guard encodes the
    // same fact for the mirror. The model is current on every host-initiated
    // path: scheduleCurveSet writes it, morphLoad/restoreSavedValues write it,
    // and refreshModel catches up on genuine plugin reports (mirror movement).
    nlohmann::json snapshotLiveValues(int* outN = nullptr) {
        nlohmann::json j;
        int n = 0;
        for (int i = 0; i < chain.numSlots(); ++i) {
            const std::string sid = chain.slotName(i);
            const ParamSet* ps = chain.slot(i);
            if (ps == nullptr || ps->params.empty()) continue;
            for (const auto& p : ps->params) {
                const float v = p.value;   // model = the host's record of truth
                j[sid][std::to_string(p.id) + ":" + p.title] = (double) v;
                ++n;
            }
        }
        if (outN) *outN = n;
        return j;
    }

    static std::string morphStamp() {
        const std::time_t t = std::time(nullptr);
        char buf[32];
        std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", std::localtime(&t));
        return buf;
    }

    // Managed set: "sid|key" entries where the captured states disagree.
    std::vector<std::string> morphManagedKeys() const {
        std::vector<std::string> all, managed;
        for (int s = 0; s < 3; ++s) {
            if (!morph_.has[s] || !morph_.values[s].is_object()) continue;
            for (auto& [sid, vals] : morph_.values[s].items()) {
                if (!vals.is_object()) continue;
                for (auto& [k, val] : vals.items()) {
                    const std::string full = sid + "|" + k;
                    if (std::find(all.begin(), all.end(), full) == all.end())
                        all.push_back(full);
                }
            }
        }
        for (const auto& full : all) {
            const size_t bar = full.find('|');
            const std::string sid = full.substr(0, bar), k = full.substr(bar + 1);
            std::vector<double> vals;
            for (int s = 0; s < 3; ++s) {
                if (!morph_.has[s]) continue;
                // values[s] = {slot: {paramKey: number}} - the [k] level is
                // the number; [sid] alone is an object and get<double> on it
                // throws type_error.302 (uncaught in the timer -> terminate).
                if (morph_.values[s].contains(sid)
                    && morph_.values[s][sid].is_object()
                    && morph_.values[s][sid].contains(k))
                    vals.push_back(morph_.values[s][sid][k].get<double>());
            }
            bool differs = false;
            for (size_t i = 1; i < vals.size(); ++i)
                if (std::fabs(vals[i] - vals[0]) > 1e-9) differs = true;
            if (differs) managed.push_back(full);
        }
        return managed;
    }

    void morphSaveSidecar() {
        nlohmann::json j;
        j["name"] = cfg_.name;
        j["version"] = 1;
        for (int s = 0; s < 3; ++s) {
            const std::string w(1, static_cast<char>('A' + s));
            j["states"][w] = {{"captured", morph_.has[s]},
                              {"at", morph_.at[s]},
                              {"values", morph_.has[s] ? morph_.values[s]
                                                       : nlohmann::json::object()}};
        }
        const auto managed = morphManagedKeys();
        j["managed"] = managed;
        // 00040(c): collections v2 (v1 files load as empty - key optional).
        {
            nlohmann::json collJ = nlohmann::json::object();
            for (const auto& [nm, c] : morphColls_) {
                nlohmann::json statesJ = nlohmann::json::array();
                for (const auto& s : c.states)
                    statesJ.push_back({{"name", s.name}, {"at", s.at},
                                       {"values", s.values}});
                collJ[nm] = {{"states", statesJ}, {"selected", c.selected}};
            }
            j["collections"] = collJ;
        }
        std::vector<std::string> warnings;
        for (const auto& full : managed) {
            const size_t bar = full.find('|');
            const std::string sid = full.substr(0, bar), k = full.substr(bar + 1);
            double lo = 2.0, hi = -1.0;
            for (int s = 0; s < 3; ++s) {
                if (!morph_.has[s]) continue;
                if (morph_.values[s].contains(sid)
                    && morph_.values[s][sid].is_object()
                    && morph_.values[s][sid].contains(k)) {
                    const double v = morph_.values[s][sid][k].get<double>();
                    lo = std::min(lo, v);
                    hi = std::max(hi, v);
                }
            }
            if (hi - lo > 0.5)
                warnings.push_back("large jump (suspected categorical): " + full);
        }
        j["warnings"] = warnings;
        const std::string path = morphFilePath();
        std::ofstream f(path, std::ios::trunc);
        if (!f) {
            logErr("morph: cannot write " + path);
            return;
        }
        f << j.dump(2);
        logInfo("morph: sidecar saved (" + std::to_string(managed.size())
                + " managed, " + std::to_string(warnings.size())
                + " warnings) -> " + path);
    }

    void morphCapture(const std::string& which) {
        if (which.empty()
            || (which[0] != 'A' && which[0] != 'B' && which[0] != 'C')) {
            reply("/reply/morph", "morph: capture needs A|B|C", lastSrc_);
            return;
        }
        const int s = which[0] - 'A';
        int n = 0;
        morph_.values[s] = snapshotLiveValues(&n);
        morph_.has[s] = true;
        morph_.at[s] = morphStamp();
        morphSaveSidecar();
        // 00034 M2: a capture while the engine is live re-anchors the targets.
        if (morphActive_.load()) rebuildMorphTargets();
        reply("/reply/morph",
              "morph: captured " + std::string(1, which[0]) + " ("
                  + std::to_string(n) + " params, "
                  + std::to_string(morphManagedKeys().size()) + " managed)",
              lastSrc_);
        logInfo("morph: state " + std::string(1, which[0]) + " captured ("
                + std::to_string(n) + " params)");
    }

    // Apply a captured state through the same id-keyed contract as
    // restoreSavedValues (0.1.37: "<id>:<title>" applied by ParamID +
    // display relay; morph files are always id-keyed).
    void morphLoad(const std::string& which) {
        if (which.empty()
            || (which[0] != 'A' && which[0] != 'B' && which[0] != 'C')) {
            reply("/reply/morph", "morph: load needs A|B|C", lastSrc_);
            return;
        }
        const int s = which[0] - 'A';
        if (!morph_.has[s]) {
            reply("/reply/morph",
                  "morph: state " + std::string(1, which[0]) + " not captured",
                  lastSrc_);
            return;
        }
        int n = 0;
        for (auto& [sid, vals] : morph_.values[s].items()) {
            if (!vals.is_object()) continue;
            for (auto& [pname, v] : vals.items()) {
                if (!v.is_number()) continue;
                const size_t colon = pname.find(':');
                bool idKey = colon != std::string::npos && colon > 0;
                for (size_t k = 0; idKey && k < colon; ++k)
                    if (pname[k] < '0' || pname[k] > '9') idKey = false;
                if (!idKey) continue;
                const uint32_t pid = (uint32_t) std::stoul(pname.substr(0, colon));
                const float fv = (float) v.get<double>();
                if (backend_.setParam(sid, pid, fv)) {
                    backend_.noteParamDisplay(sid, pid, fv);
                    // Keep the model in lockstep (morph capture reads it -
                    // see snapshotLiveValues): a load is a host-initiated
                    // change like any OSC set.
                    const int sidx = chain.resolveSlot(sid);
                    if (sidx >= 0) chain.setParamModelById(sidx, pid, fv);
                    ++n;
                }
            }
        }
        reply("/reply/morph",
              "morph: loaded " + std::string(1, which[0]) + " ("
                  + std::to_string(n) + " params applied)",
              lastSrc_);
        logInfo("morph: state " + std::string(1, which[0]) + " loaded ("
                + std::to_string(n) + " applied)");
    }

    void morphStatus() {
        std::string line;
        for (int s = 0; s < 3; ++s)
            line += std::string(1, static_cast<char>('A' + s))
                    + (morph_.has[s] ? ("@ " + morph_.at[s] + "; ")
                                     : ": not captured; ");
        const auto managed = morphManagedKeys();
        line += "managed=" + std::to_string(managed.size());
        line += " coll=" + std::to_string(morphColls_.size());
        // 00034 M2: engine state + current interpolated values (same scalar
        // math as the audio push - the E2E reads these across a sweep).
        line += " pos=" + std::to_string(morphPos_.load());
        line += " active=" + std::string(morphActive_.load() ? "1" : "0");
        line += " trimDb=" + std::to_string(morphTrimDb_);
        std::string vals;
        {
            std::lock_guard<std::mutex> g(morphMtx_);
            const double p = morphPos_.load();
            int shown = 0;
            for (const auto& t : morphTargets_) {
                if (shown++ >= 24) break;
                std::string sid = (t.slotIdx >= 0 && t.slotIdx < chain.numSlots())
                                      ? chain.slotName(t.slotIdx)
                                      : std::string("?");
                if (!vals.empty()) vals += ";";
                vals += sid + "|" + std::to_string(t.pid) + "="
                      + std::to_string(morphEvalTarget(t, p));
            }
        }
        if (!vals.empty()) line += " vals=" + vals;
        reply("/reply/morph", line, lastSrc_);
        for (const auto& k : managed) logInfo("morph managed: " + k);
    }

    // ---- 00034 M2: morph engine (targets, eval, push, trim) ---------------

    // Scalar mirror of mo::morphInterp - allocation-free so the per-block
    // audio push stays allocation-free. Domain rules (M2 plan decision 2):
    // LogFreq/DbGain interpolate in the RAW space (native Hz / native dB;
    // VST3 normalized maps linearly to raw, so for linear-mapped params
    // DbGain == Linear by construction - the class documents intent and
    // future-proofs non-linear mappings), Linear/Categorical interpolate in
    // normalized space. Categorical snaps by thirds. The core helper
    // (mo_morph) stays the tested spec; the M2 E2E pins host<->core parity.
    static double morphLerp3(double a, double b, double c, double p) {
        return p < 0.5 ? a + (b - a) * (2.0 * p)
                       : b + (c - b) * (2.0 * p - 1.0);
    }

    double morphEvalTarget(const MorphTarget& t, double p) const {
        p = std::min(1.0, std::max(0.0, p));
        const double span = (double) (t.maxV - t.minV);
        double v;
        switch (t.cls) {
        case heddle::mo::MorphParamClass::LogFreq: {
            const double ra = t.minV + t.a * span;
            const double rb = t.minV + t.b * span;
            const double rc = t.minV + t.c * span;
            if (ra > 0.0 && rb > 0.0 && rc > 0.0) {
                const double raw = std::exp(morphLerp3(std::log(ra),
                                                       std::log(rb),
                                                       std::log(rc), p));
                v = span > 0.0 ? (raw - t.minV) / span : t.a;
            } else {
                v = morphLerp3(t.a, t.b, t.c, p);   // non-positive fallback
            }
            break;
        }
        case heddle::mo::MorphParamClass::DbGain: {
            const double raw = morphLerp3(t.minV + t.a * span,
                                          t.minV + t.b * span,
                                          t.minV + t.c * span, p);
            v = span > 0.0 ? (raw - t.minV) / span : t.a;
            break;
        }
        case heddle::mo::MorphParamClass::Categorical:
            v = p < 1.0 / 3.0 ? t.a : (p < 2.0 / 3.0 ? t.b : t.c);
            break;
        case heddle::mo::MorphParamClass::Linear:
        default:
            v = morphLerp3(t.a, t.b, t.c, p);
            break;
        }
        return std::min(1.0, std::max(0.0, v));
    }

    // Build the target list from the managed set + the live chain's param
    // metadata (min/max for the raw-domain transforms, stepCount for
    // categorical detection, title for the name heuristic). Called on
    // activation and on capture-while-active (OSC thread).
    void rebuildMorphTargets() {
        std::vector<MorphTarget> t;
        if (morph_.has[0] && morph_.has[1] && morph_.has[2]) {
            for (const auto& full : morphManagedKeys()) {
                const size_t bar = full.find('|');
                if (bar == std::string::npos) continue;
                const std::string sid = full.substr(0, bar);
                const std::string key = full.substr(bar + 1);  // "<id>:<title>"
                const size_t colon = key.find(':');
                if (colon == std::string::npos || colon == 0) continue;
                bool digits = true;
                for (size_t k = 0; k < colon; ++k)
                    if (key[k] < '0' || key[k] > '9') digits = false;
                if (!digits) continue;
                const uint32_t pid = (uint32_t) std::stoul(key.substr(0, colon));
                const std::string title = key.substr(colon + 1);
                const int sidx = chain.resolveSlot(sid);
                if (sidx < 0) continue;
                const ParamSet* ps = chain.slot(sidx);
                const Param* pp = (ps != nullptr) ? ps->find(pid) : nullptr;
                if (pp == nullptr) continue;
                MorphTarget mt;
                mt.slotIdx = sidx;
                mt.pid = pid;
                auto anchorAt = [&](int s) -> double {
                    if (morph_.values[s].contains(sid)
                        && morph_.values[s][sid].is_object()
                        && morph_.values[s][sid].contains(key)
                        && morph_.values[s][sid][key].is_number())
                        return morph_.values[s][sid][key].get<double>();
                    return (double) pp->value;   // missing anchor -> current
                };
                mt.a = anchorAt(0);
                mt.b = anchorAt(1);
                mt.c = anchorAt(2);
                mt.cls = (pp->stepCount > 0)
                             ? heddle::mo::MorphParamClass::Categorical
                             : heddle::mo::classifyMorphParam(title);
                mt.minV = pp->minValue;
                mt.maxV = pp->maxValue;
                t.push_back(mt);
            }
        }
        std::lock_guard<std::mutex> g(morphMtx_);
        morphTargets_ = std::move(t);
    }

    // /morph/set <pos 0..1> - activate (or reposition) the engine.
    void morphSetPos(const std::string& arg) {
        if (!(morph_.has[0] && morph_.has[1] && morph_.has[2])) {
            reply("/reply/morph", "morph: set needs states A+B+C captured",
                  lastSrc_);
            return;
        }
        double p = 0.0;
        try {
            p = std::stod(arg);
        } catch (const std::exception&) {
            reply("/reply/morph", "morph: set needs a position 0..1", lastSrc_);
            return;
        }
        p = std::min(1.0, std::max(0.0, p));
        rebuildMorphTargets();
        morphPos_.store(p);
        const bool wasActive = morphActive_.exchange(true);
        if (!wasActive) {
            // Re-arm the trim target: the first real-signal window sets it.
            std::lock_guard<std::mutex> g(morphTrimMtx_);
            morphTrimTargetDb_ = -200.0;
            morphTrimDb_ = 0.0;
            morphTrimGain_.store(1.0, std::memory_order_relaxed);
        }
        size_t nt = 0;
        {
            std::lock_guard<std::mutex> g(morphMtx_);
            nt = morphTargets_.size();
        }
        reply("/reply/morph",
              "morph: p=" + std::to_string(p) + " active ("
                  + std::to_string(nt) + " managed targets)",
              lastSrc_);
        logInfo("morph: active at p=" + std::to_string(p) + " ("
                + std::to_string(nt) + " targets)");
    }

    // /morph/stop - deactivate; values hold where they are; trim resets.
    void morphStop() {
        morphActive_.store(false);
        {
            std::lock_guard<std::mutex> g(morphTrimMtx_);
            morphTrimDb_ = 0.0;
            morphTrimTargetDb_ = -200.0;
            morphTrimGain_.store(1.0, std::memory_order_relaxed);
        }
        reply("/reply/morph", "morph: stopped (trim reset)", lastSrc_);
        logInfo("morph: stopped");
    }

    // Per-block morph push (runBlock, before the block counter advances):
    // one curve waypoint per managed target - the proven raw-queue path
    // (anchor re-resolves the held value at drain; duration = 1 block =>
    // the ramp spans exactly this block; scheduleCurveSet keeps the model
    // in lockstep, so captures/E2E read current values).
    void morphPushBlock() {
        if (!morphActive_.load(std::memory_order_relaxed)) return;
        const double p = morphPos_.load(std::memory_order_relaxed);
        std::lock_guard<std::mutex> g(morphMtx_);
        for (const auto& t : morphTargets_) {
            if (t.slotIdx < 0) continue;
            scheduleCurveSet(t.slotIdx, t.pid, (float) morphEvalTarget(t, p),
                             0.f, 1.f);
        }
    }

    // 00034 M2 constant volume (decision 4): windowed RMS on the final
    // output steers a slow trim gain (5% per 250 ms window => ~1-2 s
    // settle - no pumping on fast morphs). Target = the first real-signal
    // window after activation ("the running signal's own recent RMS at
    // load"). No signal -> unity (null-audio hosts never trim). Applied
    // in-place on workOut_ BEFORE the outData/ringOut_ staging so device
    // output, ring output and the measurement all agree.
    void morphTrimUpdateAndApply(int frames) {
        if (!morphActive_.load(std::memory_order_relaxed)) return;
        const int nch = workOut_.getNumChannels();
        if (nch <= 0 || frames <= 0) return;
        float gain;
        {
            std::lock_guard<std::mutex> g(morphTrimMtx_);
            for (int c = 0; c < nch; ++c) {
                const float* ptr = workOut_.getReadPointer(c);
                for (int f = 0; f < frames; ++f)
                    morphTrimAccum_ += (double) ptr[f] * (double) ptr[f];
                morphTrimChCount_ += (uint64_t) frames;
            }
            morphTrimFrames_ += (uint64_t) frames;
            if (morphTrimFrames_ >= kMorphTrimWindow) {
                const double meanSq = morphTrimAccum_
                    / (double) std::max<uint64_t>(1, morphTrimChCount_);
                const double rmsDb =
                    meanSq > 0.0 ? 10.0 * std::log10(meanSq) : -200.0;
                if (rmsDb > -60.0) {
                    if (morphTrimTargetDb_ < -100.0)
                        morphTrimTargetDb_ = rmsDb;   // first real window
                    morphTrimDb_ += (morphTrimTargetDb_ - rmsDb) * 0.05;
                    morphTrimDb_ = std::min(12.0, std::max(-12.0, morphTrimDb_));
                }
                const double ng = std::pow(10.0, morphTrimDb_ / 20.0);
                morphTrimGain_.store(ng, std::memory_order_relaxed);
                morphTrimAccum_ = 0.0;
                morphTrimFrames_ = 0;
                morphTrimChCount_ = 0;
                gain = (float) ng;
            } else {
                gain = (float) morphTrimGain_.load(std::memory_order_relaxed);
            }
        }
        if (gain != 1.0f) {
            for (int c = 0; c < nch; ++c)
                workOut_.applyGain(c, 0, frames, gain);
        }
    }

    // ---- 00035 live capture mode (00033 P1 folded in): OSC surface ---------

    // Minimal 16-bit PCM WAV writer (interleaved float input, x86 little-endian
    // host ints written raw). Capacity buffers may hold up to kMatchCapMaxFrames
    // frames; only `frames` are written.
    static bool writeWav16(const std::string& path, const std::vector<float>& buf,
                           uint64_t frames, int ch, uint32_t sr) {
        std::ofstream f(path, std::ios::binary);
        if (!f) return false;
        const uint32_t dataBytes = (uint32_t) (frames * (uint64_t) ch * 2u);
        auto u32 = [&f](uint32_t v) { f.write((const char*) &v, 4); };
        auto u16 = [&f](uint16_t v) { f.write((const char*) &v, 2); };
        u32(0x46464952u); u32(8u + 36u + dataBytes); u32(0x45564157u);   // RIFF/WAVE
        u32(0x20746d66u); u32(16u); u16(1); u16((uint16_t) ch);          // fmt PCM
        u32(sr); u32((uint32_t) ((uint64_t) sr * ch * 2u)); u16((uint16_t) (ch * 2u)); u16(16);
        u32(0x61746164u); u32(dataBytes);                                // data
        for (uint64_t i = 0; i < frames * (uint64_t) ch; ++i) {
            float s = buf[i];
            s = s < -1.f ? -1.f : (s > 1.f ? 1.f : s);
            const int32_t v = (int32_t) std::llround((double) s * 2147483647.0);
            u16((uint16_t) (int16_t) v);
        }
        return (bool) f;
    }

    // state==2 handoff (message thread): the buffers are complete (the audio
    // thread's plain writes happen-before its release store of state 2; this
    // acquire-load sees them). Writes dry/wet WAV + meta JSON, then back to 0.
    void matchCaptureWriteOut() {
        const uint64_t frames = matchCapTotal_;
        const int ch = std::max(1, matchCapCh_);
        const uint32_t sr = (uint32_t) std::max(1, cfg_.sampleRate);
        std::lock_guard<std::mutex> g(matchMtx_);
        char ts[32];
        const std::time_t t = std::time(nullptr);
        std::strftime(ts, sizeof(ts), "%Y%m%d-%H%M%S", std::localtime(&t));
        const std::string dir = heddle::paths::matchDir();
        const std::string dryPath = dir + "/capture-" + ts + "-dry.wav";
        const std::string wetPath = dir + "/capture-" + ts + "-wet.wav";
        const std::string metaPath = dir + "/capture-" + ts + ".json";
        if (!writeWav16(dryPath, matchDryBuf_, frames, ch, sr)
            || !writeWav16(wetPath, matchWetBuf_, frames, ch, sr)) {
            logErr("match: capture WAV write failed -> " + dir);
            matchCapLast_ = "write-failed";
            matchRunPending_ = false;   // 00040(a): run aborted, don't fire later
            matchCapState_.store(0, std::memory_order_release);
            return;
        }
        std::ofstream m(metaPath, std::ios::trunc);
        // JSON-safe path form (matchDir joins with backslashes on Windows;
        // forward slashes are universally accepted by the consumers).
        auto jpath = [](const std::string& s) {
            std::string o = s;
            for (auto& c : o) if (c == '\\') c = '/';
            return o;
        };
        m << "{\n  \"kind\": \"match-capture\",\n  \"version\": 1,\n"
          << "  \"at\": \"" << ts << "\",\n"
          << "  \"frames\": " << frames << ",\n"
          << "  \"sample_rate\": " << sr << ",\n"
          << "  \"channels\": " << ch << ",\n"
          << "  \"chain\": \"" << cfg_.name << "\",\n"
          << "  \"ref\": \"" << matchRefPath_ << "\",\n"
          << "  \"dry\": \"" << jpath(dryPath) << "\",\n"
          << "  \"wet\": \"" << jpath(wetPath) << "\"\n}\n";
        // 00040(a): close BEFORE the run handoff - matchApply("") reads this
        // file synchronously below, and an open ofstream's buffer is not on
        // disk yet (the E2E caught exactly this: "meta parse failed: empty").
        m.close();
        matchCapLast_ = std::string("capture-") + ts;
        logInfo("match: captured " + std::to_string(frames) + " frames ("
                + std::to_string(ch) + " ch, " + std::to_string(sr)
                + " Hz) -> " + dir);
        matchCapState_.store(0, std::memory_order_release);
        // 00040(a): /chain/match/run handoff - auto fit&apply on the capture
        // just written (message thread; matchApply("") = newest meta).
        if (matchRunPending_) {
            matchRunPending_ = false;
            logInfo("match: run - capture complete, auto fit&apply");
            matchApply(std::string());
        }
    }

    void matchCaptureStart(const std::string& secsArg) {
        if (matchCapState_.load() != 0) {
            reply("/reply/match", "match: capture already running", lastSrc_);
            return;
        }
        double secs = 10.0;
        try {
            secs = std::stod(secsArg);
        } catch (const std::exception&) {
            reply("/reply/match", "match: capture needs seconds (1..30)",
                  lastSrc_);
            return;
        }
        secs = std::min(30.0, std::max(1.0, secs));
        {
            std::lock_guard<std::mutex> g(matchMtx_);
            if (matchDryBuf_.empty()) {
                matchDryBuf_.assign(kMatchCapMaxFrames * 2u, 0.f);
                matchWetBuf_.assign(kMatchCapMaxFrames * 2u, 0.f);
            }
            const int wch = workOut_.getNumChannels();
            matchCapCh_ = std::max(1, std::min(2, wch > 0 ? wch : 2));
        }
        matchCapTotal_ = (uint64_t) (secs * (double) std::max(1, cfg_.sampleRate));
        matchCapWritten_.store(0);
        matchCapFramesLeft_.store(matchCapTotal_);
        matchCapState_.store(1, std::memory_order_release);
        reply("/reply/match", "match: capturing " + std::to_string(secs)
              + " s (dry+wet)", lastSrc_);
        logInfo("match: capture started (" + std::to_string(secs) + " s)");
    }

    // 00040(a): host command catalog for control-surface discovery - the
    // commands the host understands BEYOND the VST param surface, so the
    // control plugin can list them as BUTTON entries (drag-to-route like
    // params). One TAB-separated line per command:
    //   address<TAB>args<TAB>description
    void handleCommands(const OscUdp::SourceAddr& src) {
        static const char* const kCmds[] = {
            "/morph/capture\tA|B|C\tSnapshot live values as morph state",
            "/morph/load\tA|B|C\tApply a captured morph state (jump)",
            "/morph/set\t0..1\tMorph position (piecewise A->B->C)",
            "/morph/stop\t-\tDeactivate morph (values hold, trim resets)",
            "/morph/status\t-\tStamps + managed count + pos/active/trimDb/vals",
            "/chain/match/capture\tsecs 1..30\tRecord dry+wet window to matchDir",
            "/chain/match/ref\tpath\tSet the reference WAV for fitting",
            "/chain/match/run\tsecs\tCapture window then auto fit&apply (one-shot)",
            "/chain/match/apply\t[metaPath]\tFit&apply newest (or given) capture",
            "/chain/match/status\t-\tCapture/apply state summary",
            "/morph/collections/add\t<name>[/<state>]\tSnapshot live values into a named collection",
            "/morph/collections/list\t-\tList collections (name, count, selected)",
            "/morph/collections/select\t<name>[/<idx>]\tJump-apply a collection state",
            "/morph/collections/interp\t<name> <0..1>\tPiecewise-interp a collection (manifold surface params)",
            "/morph/collections/delete\t<name>\tDelete a collection",
            "/chain/<slot>/note\tkey [vel]\tLatch a MIDI note on a slot (held until notoff)",
            "/chain/<slot>/notoff\t[key]\tRelease the latched note (v1: any key clears it)",
            "/chain/<slot>/trig\tkey vel dur_ms\tOne-shot note, auto note-off after dur_ms",
            "/chain/note\tkey [vel]\tBroadcast latch note to all enabled slots",
            "/chain/notoff\t-\tBroadcast note-off to all enabled slots",
            "/chain/trig\tkey vel dur_ms\tBroadcast one-shot note to all enabled slots",
        };
        std::string out;
        for (const char* c : kCmds) {
            out += c;
            out += "\n";
        }
        reply("/reply/commands", out, src);
    }

    void onMatchRequest(const OscMsg& msg) {
        std::string rest = msg.addr.substr(std::string("/chain/match/").size());
        const size_t slash = rest.find('/');
        const std::string cmd =
            slash == std::string::npos ? rest : rest.substr(0, slash);
        std::string arg;
        if (slash != std::string::npos) arg = rest.substr(slash + 1);
        else if (!msg.strs.empty()) arg = msg.strs[0];
        else if (!msg.floats.empty()) arg = std::to_string(msg.floats[0]);
        if (cmd == "capture") {
            matchCaptureStart(arg);
        } else if (cmd == "ref") {
            {
                std::lock_guard<std::mutex> g(matchMtx_);
                matchRefPath_ = arg;
            }
            reply("/reply/match", "match: ref set to " + arg, lastSrc_);
            logInfo("match: ref -> " + arg);
        } else if (cmd == "apply") {
            // 00033 P3: one-shot fit&apply. arg = capture-meta JSON path,
            // empty = the newest capture in the match dir.
            matchApply(arg);
        } else if (cmd == "run") {
            // 00040(a): one-shot /chain/match/run <secs> = capture the
            // window, then fit&apply automatically when the write completes
            // (chained in matchCaptureWriteOut - the fresh capture is the
            // newest meta, so matchApply("") picks exactly it up).
            if (matchCapState_.load() != 0) {
                reply("/reply/match", "match: capture already running",
                      lastSrc_);
            } else {
                matchRunPending_ = true;
                matchCaptureStart(arg);
                if (matchCapState_.load() != 1) matchRunPending_ = false;
            }
        } else if (cmd == "status") {
            std::string s = "match: state=" + std::to_string(matchCapState_.load())
                + " framesLeft=" + std::to_string(matchCapFramesLeft_.load())
                + " ref=" + matchRefPath_ + " last=" + matchCapLast_
                + " apply=" + matchApplyLast_;
            reply("/reply/match", s, lastSrc_);
        } else {
            reply("/reply/match",
                  "match: unknown command '" + cmd
                      + "' (capture|ref|run|apply|status)",
                  lastSrc_);
        }
    }

    // ---- 00033 P3: one-shot fit&apply (capture -> bells -> band params) ----
    // Parse a plugin value string ("1.25 kHz", "+3.5 dB", "1.40") into a
    // physical value + unit family. strtod takes the numeric prefix (C
    // locale; ',' is accepted as a decimal point first - some plugins
    // format with the system locale); the unit is the first alphabetic run
    // after it (case-insensitive). Families: "hz" (Hz-normalized), "db",
    // "none" (plain number), "other" (unusable). No number -> false.
    static bool parseParamText(const std::string& text, double* outValue,
                               std::string* outUnit) {
        std::string t = text;
        for (auto& c : t)
            if (c == ',') c = '.';
        char* end = nullptr;
        const double v = std::strtod(t.c_str(), &end);
        if (end == t.c_str()) return false;
        std::string unit;
        for (const char* p = end;; ++p) {
            if (*p == '\0') break;
            if (std::isspace((unsigned char) *p)) continue;
            if (std::isalpha((unsigned char) *p)) {
                unit += (char) std::tolower((unsigned char) *p);
                continue;
            }
            break;   // trailing junk after the unit: ignore
        }
        if (unit == "hz")       { *outValue = v;       *outUnit = "hz"; }
        else if (unit == "khz"
                 || unit == "k"){ *outValue = v * 1e3; *outUnit = "hz"; }
        else if (unit == "mhz") { *outValue = v * 1e6; *outUnit = "hz"; }
        else if (unit == "db")  { *outValue = v;       *outUnit = "db"; }
        else if (unit.empty())  { *outValue = v;       *outUnit = "none"; }
        else                    { *outValue = v;       *outUnit = "other"; }
        return true;
    }

    // One parameter's physical mapping, probed through the plugin's OWN
    // value strings (9 evenly spaced norms). A hosted VST3 parameter
    // surface carries no raw min/max, so the plugin's text conversion is
    // the only plugin-agnostic source of truth for the physical range.
    struct ParamCalib {
        std::vector<double> norms;      // strictly increasing, 0..1
        std::vector<double> physicals;  // plugin-reported Hz / dB / value
        std::string unit;               // "hz" | "db" | "none"
    };

    // Probe + validate one parameter's mapping. Fails (err names the
    // reason) when the text is unparseable, the units are inconsistent, or
    // the mapping is not strictly monotone.
    // expectedUnit: the unit the param TITLE declares ("hz" for Frequency,
    // "db" for Gain, "none" for Q). Plugins differ: FabFilter-style texts
    // carry explicit units ("1.25 kHz"), TDR Nova reports bare numbers on
    // its native scale (field-verified: Nova Band Frequency at norm 0.5 =
    // "632" = sqrt(20*20000), the geometric mean -> geometric Hz scale).
    // A bare number is therefore read in the title's unit; an EXPLICIT
    // unit in the text must match it (a "kHz" on a gain param is a bug,
    // not a tolerance).
    bool calibrateParam(int slotIdx, uint32_t paramId, ParamCalib* out,
                        std::string* err, const char* expectedUnit) const {
        out->norms.clear();
        out->physicals.clear();
        const std::string slotName = chain.slotName(slotIdx);
        static const double kProbes[9] = {0.0,   0.125, 0.25,  0.375,
                                          0.5,   0.625, 0.75,  0.875,
                                          1.0};
        std::string unit;
        for (double n : kProbes) {
            const std::string text =
                backend_.paramText(slotName, paramId, (float) n);
            double v = 0.0;
            std::string u;
            if (text.empty() || !parseParamText(text, &v, &u)) {
                if (err != nullptr)
                    *err = "value text unparseable at norm "
                           + std::to_string(n) + " ('" + text + "')";
                return false;
            }
            if (u == "none") u = expectedUnit;   // bare number: title unit
            if (unit.empty()) unit = u;
            else if (u != unit) {
                if (err != nullptr)
                    *err = "inconsistent units (" + unit + " vs " + u
                           + ", text '" + text + "')";
                return false;
            }
            out->norms.push_back(n);
            out->physicals.push_back(v);
        }
        out->unit = unit;
        if (unit == "other") {
            if (err != nullptr)
                *err = "unsupported unit (text '"
                     + backend_.paramText(slotName, paramId, 0.5f) + "')";
            return false;
        }
        // Strict monotonicity is solveNormForPhysical's contract; probing
        // the first physical value exercises exactly that check.
        double probe = 0.0;
        bool clamped = false;
        if (!heddle::mo::solveNormForPhysical(out->norms, out->physicals,
                                              out->physicals.front(),
                                              &probe, &clamped)) {
            if (err != nullptr) *err = "mapping not strictly monotone";
            return false;
        }
        return true;
    }

    // "Band <n> <What>" (case-insensitive) -> band number + lowercased
    // kind ("frequency", "gain", "q", "active", "enabled", ...).
    static bool parseBandTitle(const std::string& title, int* bandNo,
                               std::string* kind) {
        std::string t;
        t.reserve(title.size());
        for (char c : title)
            t += (char) std::tolower((unsigned char) c);
        size_t i = 0;
        while (i < t.size() && std::isspace((unsigned char) t[i])) ++i;
        if (t.compare(i, 5, "band ") != 0) return false;
        i += 5;
        while (i < t.size() && std::isspace((unsigned char) t[i])) ++i;
        long n = 0;
        bool any = false;
        while (i < t.size() && std::isdigit((unsigned char) t[i])) {
            n = n * 10 + (t[i] - '0');
            if (n > 64) return false;   // absurd band number
            ++i;
            any = true;
        }
        if (!any) return false;
        while (i < t.size() && std::isspace((unsigned char) t[i])) ++i;
        *bandNo = (int) n;
        *kind = t.substr(i);
        return n >= 1;
    }

    struct BandIds {
        uint32_t freq = 0, gain = 0, q = 0, active = 0;  // 0 = absent
    };
    struct EqSlot {
        int slotIdx = -1;
        std::map<int, BandIds> bands;
    };

    // The chain's band-EQ slot = the slot with the most "Band <n>
    // Frequency" params (tie -> first).
    EqSlot findBandEqSlot() const {
        EqSlot best;
        int bestCount = 0;
        for (int s = 0; s < chain.numSlots(); ++s) {
            const heddle::ParamSet* ps = chain.slot(s);
            if (ps == nullptr || !cfg_.slots[s].enabled) continue;
            std::map<int, BandIds> bands;
            for (const heddle::Param& p : ps->params) {
                int n = 0;
                std::string kind;
                if (!parseBandTitle(p.title, &n, &kind)) continue;
                BandIds& b = bands[n];
                if (kind == "frequency") b.freq = p.id;
                else if (kind == "gain") b.gain = p.id;
                else if (kind == "q") b.q = p.id;
                else if (kind == "active" || kind == "enabled") b.active = p.id;
            }
            int freqCount = 0;
            for (const auto& kv : bands)
                if (kv.second.freq != 0) ++freqCount;
            if (freqCount > bestCount) {
                bestCount = freqCount;
                best.slotIdx = s;
                best.bands = bands;
            }
        }
        return best;
    }

    // 00033 P3: latch one normalized value through the handleSet apply
    // path: in-block -> hard-snap waypoint (audio-safe, one block later);
    // legacy -> immediate model + backend set. Manual control outranks
    // curve automation for the param (same as a user OSC set).
    void applyMatchParam(int slotIdx, uint32_t paramId, float norm) {
        if (inblock_) {
            scheduleCurveSet(slotIdx, paramId, norm, 0.f, 0.f);
        } else {
            chain.setParamById(chain.slotName(slotIdx), paramId, norm);
        }
        if (const heddle::ParamSet* ps = chain.slot(slotIdx))
            if (const heddle::Param* p = ps->find(paramId))
                userLocked_[std::make_pair(slotIdx, p->title)] = true;
    }

    static std::string fmtDb2(double v) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%+.2f", v);
        return buf;
    }

    // One-shot fit&apply: read a capture (dry+wet+ref), fit the correction
    // curve to bells (P2 core), map the bells onto the chain's band-EQ
    // plugin params (calibrated through the plugin's own value strings),
    // clamp to the plugin's expressible range, latch, report. Persistence
    // is the existing values sidecar (written on editor close). arg =
    // capture-meta JSON path; empty = newest capture in the match dir.
    void matchApply(const std::string& arg) {
        // ---- 1. input capture meta -----------------------------------
        std::string metaPath = arg;
        if (metaPath.empty()) {
            // Newest capture-*.json (the name carries the timestamp).
            const juce::File dir(heddle::paths::matchDir());
            std::string newestName;
            if (dir.exists()) {
                for (const juce::File& f : dir.findChildFiles(
                         juce::File::findFiles, false, "capture-*.json")) {
                    const std::string name = f.getFileName().toStdString();
                    if (name > newestName) {
                        newestName = name;
                        metaPath = f.getFullPathName().toStdString();
                    }
                }
            }
            if (metaPath.empty()) {
                reply("/reply/match",
                      "match: no captures in " + heddle::paths::matchDir()
                      + " (send /chain/match/capture <secs> first)",
                      lastSrc_);
                return;
            }
        }
        std::string dryPath, wetPath, refPath;
        {
            std::ifstream in(metaPath);
            if (!in) {
                reply("/reply/match",
                      "match: cannot read meta " + metaPath, lastSrc_);
                return;
            }
            try {
                const auto j = nlohmann::json::parse(in);
                dryPath = j.value("dry", std::string());
                wetPath = j.value("wet", std::string());
                refPath = j.value("ref", std::string());
            } catch (const std::exception& e) {
                reply("/reply/match",
                      std::string("match: meta parse failed: ") + e.what(),
                      lastSrc_);
                return;
            }
        }
        if (dryPath.empty() || wetPath.empty() || refPath.empty()) {
            reply("/reply/match",
                  "match: meta incomplete (need dry+wet+ref; set the ref "
                  "with /chain/match/ref <path> before capturing)",
                  lastSrc_);
            return;
        }
        // ---- 2. read the three WAVs (mono downmix) --------------------
        std::vector<float> dryM, wetM, refM;
        double dryR = 0, wetR = 0, refR = 0;
        std::string err;
        auto readMono = [&](const std::string& path, std::vector<float>& out,
                            double& rate) -> bool {
            juce::AudioFormatManager formats;
            formats.registerBasicFormats();
            auto reader = std::unique_ptr<juce::AudioFormatReader>(
                formats.createReaderFor(juce::File(path.c_str())));
            if (reader == nullptr) {
                err = "cannot read audio: " + path;
                return false;
            }
            const int ch = (int) reader->numChannels;
            const int64_t total = reader->lengthInSamples;
            if (ch < 1 || total < 1) {
                err = "empty/invalid audio: " + path;
                return false;
            }
            rate = reader->sampleRate;
            out.assign((size_t) total, 0.f);
            juce::AudioBuffer<float> buf(ch, 1024);
            int64_t pos = 0;
            while (pos < total) {
                const int n = (int) std::min<int64_t>(1024, total - pos);
                buf.clear();
                if (!reader->read(&buf, 0, n, pos, true, true)) {
                    err = "read failed at sample " + std::to_string(pos)
                        + " of " + path;
                    return false;
                }
                for (int c = 0; c < ch; ++c) {
                    const float* src = buf.getReadPointer(c);
                    for (int i = 0; i < n; ++i)
                        out[(size_t) pos + i] += src[i] / (float) ch;
                }
                pos += n;
            }
            return true;
        };
        if (!readMono(dryPath, dryM, dryR) || !readMono(wetPath, wetM, wetR)
            || !readMono(refPath, refM, refR)) {
            reply("/reply/match", "match: " + err, lastSrc_);
            return;
        }
        if (std::fabs(dryR - wetR) > 1e-6 || std::fabs(dryR - refR) > 1e-6) {
            reply("/reply/match",
                  "match: dry/wet/ref sample rates differ", lastSrc_);
            return;
        }
        // ---- 3. correction curve -> bell fit (P2 core) ----------------
        heddle::mo::SpectrumConfig scfg;
        scfg.sampleRate = (int) dryR;
        scfg.bands = 24;
        scfg.fMin = 20.0;
        scfg.fMax = 20000.0;
        const auto mc = heddle::mo::matchCorrectionCurve(refM, wetM, scfg);
        const auto fit = heddle::mo::fitBellChain(
            mc.correctionDb, mc.freqsHz, heddle::mo::BellFitConfig{});
        const std::string head =
            "match: fit levelOffset=" + fmtDb2(mc.levelOffsetDb)
            + " dB residual=" + fmtDb2(fit.residualRmsDb) + " dB bells="
            + std::to_string(fit.bands.size());
        if (fit.bands.empty()) {
            reply("/reply/match",
                  head + " - nothing to apply (chain already matches)",
                  lastSrc_);
            logInfo(head + " (no bands)");
            return;
        }
        // ---- 4. find the band-EQ slot ---------------------------------
        const EqSlot eq = findBandEqSlot();
        if (eq.slotIdx < 0) {
            reply("/reply/match",
                  head + " - no band-EQ slot in the chain (need 'Band N "
                         "Frequency' params)",
                  lastSrc_);
            return;
        }
        std::vector<int> bandNos;
        for (const auto& kv : eq.bands)
            if (kv.second.freq != 0) bandNos.push_back(kv.first);
        std::sort(bandNos.begin(), bandNos.end());
        const int bandCount = (int) bandNos.size();
        // ---- 5. calibrate every band's freq/gain (+ optional Q) --------
        // freq/gain MUST declare hz/db units (a dimensionless "gain" text
        // could be linear amplitude - a dB target on it would be wrong).
        // BandRange comes from the first calibratable band (bands of one
        // plugin share their range; per-band solves use each band's own
        // curve anyway).
        struct BandCal {
            ParamCalib freq, gain, q;
            bool freqOk = false, gainOk = false, qOk = false;
            std::string freqErr, gainErr, qErr;
        };
        std::map<int, BandCal> cals;
        heddle::mo::BandRange range;
        bool haveRange = false;
        std::string firstErr;
        for (int n : bandNos) {
            BandCal& c = cals[n];
            const BandIds& b = eq.bands.at(n);
            c.freqOk = calibrateParam(eq.slotIdx, b.freq, &c.freq,
                                      &c.freqErr, "hz");
            if (c.freqOk && c.freq.unit != "hz") {
                c.freqOk = false;
                c.freqErr = "unit '" + c.freq.unit + "' (need Hz; text '"
                          + backend_.paramText(chain.slotName(eq.slotIdx),
                                               b.freq, 0.5f) + "')";
            }
            if (b.gain != 0) {
                c.gainOk = calibrateParam(eq.slotIdx, b.gain, &c.gain,
                                          &c.gainErr, "db");
                if (c.gainOk && c.gain.unit != "db") {
                    c.gainOk = false;
                    c.gainErr = "unit '" + c.gain.unit + "' (need dB; text '"
                              + backend_.paramText(chain.slotName(eq.slotIdx),
                                                   b.gain, 0.5f) + "')";
                }
            } else {
                c.gainErr = "no Band " + std::to_string(n) + " Gain param";
            }
            if (b.q != 0)
                c.qOk = calibrateParam(eq.slotIdx, b.q, &c.q, &c.qErr,
                                       "none");
            if (firstErr.empty() && !c.freqOk) firstErr = c.freqErr;
            if (firstErr.empty() && !c.gainOk) firstErr = c.gainErr;
            if (c.freqOk && c.gainOk && !haveRange) {
                range.freqMinHz = *std::min_element(c.freq.physicals.begin(),
                                                    c.freq.physicals.end());
                range.freqMaxHz = *std::max_element(c.freq.physicals.begin(),
                                                    c.freq.physicals.end());
                range.gainMinDb = *std::min_element(c.gain.physicals.begin(),
                                                    c.gain.physicals.end());
                range.gainMaxDb = *std::max_element(c.gain.physicals.begin(),
                                                    c.gain.physicals.end());
                haveRange = true;
            }
        }
        if (!haveRange) {
            reply("/reply/match",
                  head + " - slot '" + chain.slotName(eq.slotIdx)
                  + "': no band params could be calibrated; first: "
                  + firstErr,
                  lastSrc_);
            logInfo("match: apply failed - calibration (" + firstErr + ")");
            return;
        }
        // ---- 6. assign bells -> bands, solve norms, apply --------------
        const auto plan = heddle::mo::assignBellsToBands(fit.bands,
                                                         bandCount, range);
        std::string report = head + " -> slot '"
                           + chain.slotName(eq.slotIdx) + "' ("
                           + std::to_string(range.freqMinHz) + ".."
                           + std::to_string(range.freqMaxHz) + " Hz, "
                           + fmtDb2(range.gainMinDb) + ".."
                           + fmtDb2(range.gainMaxDb) + " dB)";
        int appliedBands = 0, qApplied = 0;
        std::string notes;
        for (const auto& as : plan.assigned) {
            const int n = bandNos[(size_t) as.band - 1];
            const BandIds& b = eq.bands.at(n);
            BandCal& c = cals[n];
            if (!c.freqOk || !c.gainOk) {
                notes += " band " + std::to_string(n) + " skipped ("
                       + (!c.freqOk ? c.freqErr : c.gainErr) + ")";
                continue;
            }
            double nf = 0, ng = 0;
            bool cf = false, cg = false;
            if (!heddle::mo::solveNormForPhysical(
                    c.freq.norms, c.freq.physicals, as.freqHzClamped,
                    &nf, &cf)
                || !heddle::mo::solveNormForPhysical(
                    c.gain.norms, c.gain.physicals, as.gainDbClamped,
                    &ng, &cg)) {
                notes += " band " + std::to_string(n) + " solve failed";
                continue;
            }
            applyMatchParam(eq.slotIdx, b.freq, (float) nf);
            applyMatchParam(eq.slotIdx, b.gain, (float) ng);
            // Q: only when the plugin exposes a plain-number Q param
            // (a unit-bearing Q text could be an octave/bandwidth scale).
            if (c.qOk && c.q.unit == "none") {
                double nq = 0;
                bool cq = false;
                if (heddle::mo::solveNormForPhysical(c.q.norms,
                                                     c.q.physicals,
                                                     as.bell.q, &nq, &cq)) {
                    applyMatchParam(eq.slotIdx, b.q, (float) nq);
                    ++qApplied;
                }
            }
            if (b.active != 0)
                applyMatchParam(eq.slotIdx, b.active, 1.0f);
            ++appliedBands;
            char line[192];
            std::snprintf(line, sizeof(line),
                          "\n  band %d: %.6g Hz %+.2f dB%s%s%s",
                          n, as.freqHzClamped, as.gainDbClamped,
                          as.freqClamped ? " (freq clamped)" : "",
                          as.gainClamped ? " (gain clamped)" : "",
                          (cf || cg) ? " (endpoint clamped)" : "");
            report += line;
        }
        if (plan.droppedBells > 0)
            report += "\n  dropped " + std::to_string(plan.droppedBells)
                    + " weaker bells (band budget "
                    + std::to_string(bandCount) + ")";
        if (qApplied == 0)
            report += "\n  Q: plugin defaults (no plain-number Band Q "
                      "calibrated)";
        if (!notes.empty()) report += "\n " + notes;
        if (appliedBands == 0) {
            reply("/reply/match", report + "\n  NOTHING applied", lastSrc_);
            logInfo("match: apply applied nothing: " + report);
            return;
        }
        // ---- 7. report + state -----------------------------------------
        matchApplyLast_ = std::to_string(appliedBands) + " bells -> "
                        + chain.slotName(eq.slotIdx) + ", residual "
                        + fmtDb2(fit.residualRmsDb) + " dB";
        reply("/reply/match", report, lastSrc_);
        logInfo("match: apply " + matchApplyLast_);
    }

    // ---- 00040(c) slice 1: morph collections -------------------------------

    // Two-anchor domain lerp - same rules as morphEvalTarget (LogFreq
    // geometric in raw space, DbGain raw space, Linear normalized,
    // Categorical nearest). Piecewise over N ordered states, N=3 reproduces
    // /morph/set's morphLerp3 segment-for-segment (design-verified; the E2E
    // pins the boundary semantics).
    static double morphLerp2(const Param& pp, double a, double b, double t) {
        t = std::min(1.0, std::max(0.0, t));
        const double span = (double) (pp.maxValue - pp.minValue);
        const auto cls = pp.stepCount > 0
            ? heddle::mo::MorphParamClass::Categorical
            : heddle::mo::classifyMorphParam(pp.title);
        switch (cls) {
        case heddle::mo::MorphParamClass::LogFreq: {
            const double ra = pp.minValue + a * span;
            const double rb = pp.minValue + b * span;
            if (ra > 0.0 && rb > 0.0 && span > 0.0) {
                const double raw = std::exp(std::log(ra)
                    + (std::log(rb) - std::log(ra)) * t);
                return std::min(1.0, std::max(0.0, (raw - pp.minValue) / span));
            }
            return a + (b - a) * t;
        }
        case heddle::mo::MorphParamClass::DbGain: {
            if (span <= 0.0) return a;
            const double ra = pp.minValue + a * span;
            const double raw = ra + ((pp.minValue + b * span) - ra) * t;
            return std::min(1.0, std::max(0.0, (raw - pp.minValue) / span));
        }
        case heddle::mo::MorphParamClass::Categorical:
            return t < 0.5 ? a : b;
        case heddle::mo::MorphParamClass::Linear:
        default:
            return a + (b - a) * t;
        }
    }

    // Apply a {sid: {"<id>:<title>": double}} snapshot through the morphLoad
    // contract (backend_.setParam + display note + model sync). Message
    // thread only (same rule as every /morph handler). Returns #applied.
    int morphApplySnapshot(const nlohmann::json& vals) {
        int n = 0;
        for (auto& [sid, v] : vals.items()) {
            if (!v.is_object()) continue;
            for (auto& [pname, pv] : v.items()) {
                if (!pv.is_number()) continue;
                const size_t colon = pname.find(':');
                bool idKey = colon != std::string::npos && colon > 0;
                for (size_t k = 0; idKey && k < colon; ++k)
                    if (pname[k] < '0' || pname[k] > '9') idKey = false;
                if (!idKey) continue;
                const uint32_t pid = (uint32_t) std::stoul(pname.substr(0, colon));
                const float fv = (float) pv.get<double>();
                if (backend_.setParam(sid, pid, fv)) {
                    backend_.noteParamDisplay(sid, pid, fv);
                    const int sidx = chain.resolveSlot(sid);
                    if (sidx >= 0) chain.setParamModelById(sidx, pid, fv);
                    ++n;
                }
            }
        }
        return n;
    }

    // /morph/collections/<sub> ... - token stream = address-remainder pieces
    // + OSC strs + floats-as-string (works for bare OSC, address-encoded
    // args, and the control route's fixed cmdArg / surface passthrough).
    void onMorphCollections(const std::string& rem, const OscMsg& msg) {
        std::vector<std::string> toks;
        {
            size_t pos = 0;
            while (pos <= rem.size()) {
                const size_t sl = rem.find('/', pos);
                toks.push_back(sl == std::string::npos ? rem.substr(pos)
                                                       : rem.substr(pos, sl - pos));
                if (sl == std::string::npos) break;
                pos = sl + 1;
            }
            while (!toks.empty() && toks.back().empty()) toks.pop_back();
        }
        if (toks.empty() || toks[0].empty()) {
            for (const auto& s : msg.strs) toks.push_back(s);
            if (toks.empty() && !msg.floats.empty())
                toks.push_back(std::to_string(msg.floats[0]));
        }
        auto replyColl = [&](const std::string& s) {
            reply("/reply/morph", s, lastSrc_);
        };
        if (toks.empty()) {
            replyColl("coll: usage: collections/{add <name>[/<state>], list, "
                      "select <name>[/<idx>], interp <name> <0..1>, "
                      "delete <name>}");
            return;
        }
        const std::string sub = toks[0];
        if (sub == "add") {
            if (toks.size() < 2 || toks[1].empty()) {
                replyColl("coll: add needs a name");
                return;
            }
            const std::string name = toks[1];
            const bool isNew = morphColls_.find(name) == morphColls_.end();
            if (isNew && morphColls_.size() >= kMorphCollMaxColls) {
                replyColl("coll: cap reached ("
                          + std::to_string(kMorphCollMaxColls) + " collections)");
                return;
            }
            MorphCollection& c = morphColls_[name];
            if (c.states.size() >= kMorphCollMaxStates) {
                replyColl("coll: cap reached ("
                          + std::to_string(kMorphCollMaxStates) + " states)");
                return;
            }
            std::string stName = (toks.size() >= 3 && !toks[2].empty())
                                     ? toks[2] : std::string();
            if (stName.empty()) {
                // First unused sN (delete-then-add safe).
                for (size_t k = 1;; ++k) {
                    stName = "s" + std::to_string(k);
                    bool used = false;
                    for (const auto& s : c.states) if (s.name == stName) used = true;
                    if (!used) break;
                }
            }
            MorphCollState st;
            int n = 0;
            st.values = snapshotLiveValues(&n);
            st.name = stName;
            st.at = morphStamp();
            for (auto& s : c.states) {
                if (s.name == stName) {   // explicit name already present: replace
                    s = st;
                    morphSaveSidecar();
                    replyColl("coll: replaced " + stName + " in " + name + " ("
                              + std::to_string(n) + " params)");
                    return;
                }
            }
            c.states.push_back(std::move(st));
            morphSaveSidecar();
            replyColl("coll: added " + stName + " to " + name + " ("
                      + std::to_string(n) + " params, "
                      + std::to_string(c.states.size()) + " states)");
            logInfo("coll: add " + name + "/" + stName + " ("
                    + std::to_string(n) + " params)");
        } else if (sub == "list") {
            if (morphColls_.empty()) { replyColl("coll: none"); return; }
            std::string out = "coll:";
            for (const auto& [nm, c] : morphColls_) {
                out += "\n" + nm + " k=" + std::to_string(c.states.size())
                     + " sel=" + std::to_string(c.selected);
                for (const auto& s : c.states) out += " [" + s.name + "]";
            }
            replyColl(out);
        } else if (sub == "select") {
            if (toks.size() < 2) { replyColl("coll: select needs a name"); return; }
            auto it = morphColls_.find(toks[1]);
            if (it == morphColls_.end()) {
                replyColl("coll: no such collection: " + toks[1]);
                return;
            }
            MorphCollection& c = it->second;
            int idx = -1;
            if (toks.size() >= 3 && !toks[2].empty()) {
                bool numeric = !toks[2].empty();
                for (char ch : toks[2])
                    if (ch < '0' || ch > '9') numeric = false;
                if (numeric) {
                    idx = std::atoi(toks[2].c_str()) - 1;   // 1-based
                } else {
                    for (size_t k = 0; k < c.states.size(); ++k)
                        if (c.states[k].name == toks[2]) { idx = (int) k; break; }
                }
                if (idx < 0 || idx >= (int) c.states.size()) {
                    replyColl("coll: no such state in " + toks[1] + ": " + toks[2]);
                    return;
                }
            } else if (c.selected >= 0 && c.selected < (int) c.states.size()) {
                idx = c.selected;
            } else if (!c.states.empty()) {
                idx = 0;
            } else {
                replyColl("coll: " + toks[1] + " is empty");
                return;
            }
            const int n = morphApplySnapshot(c.states[idx].values);
            c.selected = idx;
            morphSaveSidecar();
            replyColl("coll: selected " + toks[1] + "/" + c.states[idx].name
                      + " (" + std::to_string(n) + " params applied)");
            logInfo("coll: select " + toks[1] + "/" + c.states[idx].name);
        } else if (sub == "interp") {
            if (toks.size() < 3) {
                replyColl("coll: interp needs <name> <0..1>");
                return;
            }
            auto it = morphColls_.find(toks[1]);
            if (it == morphColls_.end()) {
                replyColl("coll: no such collection: " + toks[1]);
                return;
            }
            const MorphCollection& c = it->second;
            const size_t N = c.states.size();
            if (N == 0) { replyColl("coll: " + toks[1] + " is empty"); return; }
            double p = 0.0;
            try { p = std::stod(toks[2]); }
            catch (const std::exception&) {
                replyColl("coll: interp position must be 0..1");
                return;
            }
            p = std::min(1.0, std::max(0.0, p));
            nlohmann::json out = nlohmann::json::object();
            std::string vals;
            int shown = 0;
            if (N == 1) {
                out = c.states[0].values;
            } else {
                const double seg = p * (double) (N - 1);
                size_t i = (size_t) seg;
                if (i > N - 2) i = N - 2;
                const double t = seg - (double) i;
                const nlohmann::json& A = c.states[i].values;
                const nlohmann::json& B = c.states[i + 1].values;
                for (auto& [sid, va] : A.items()) {
                    if (!va.is_object()) continue;
                    const int sidx = chain.resolveSlot(sid);
                    const ParamSet* ps = (sidx >= 0) ? chain.slot(sidx) : nullptr;
                    out[sid] = nlohmann::json::object();
                    for (auto& [key, av] : va.items()) {
                        if (!av.is_number()) continue;
                        const double a = av.get<double>();
                        double b = a;
                        if (B.contains(sid) && B[sid].is_object()
                            && B[sid].contains(key) && B[sid][key].is_number())
                            b = B[sid][key].get<double>();
                        double v = a;
                        if (ps != nullptr) {
                            const size_t colon = key.find(':');
                            if (colon != std::string::npos && colon > 0) {
                                const uint32_t pid =
                                    (uint32_t) std::stoul(key.substr(0, colon));
                                const Param* pp = ps->find(pid);
                                if (pp != nullptr) v = morphLerp2(*pp, a, b, t);
                            }
                        }
                        out[sid][key] = v;
                        if (shown < 24) {
                            if (!vals.empty()) vals += ";";
                            vals += sid + "|" + key + "=" + std::to_string(v);
                            ++shown;
                        }
                    }
                }
            }
            const int n = morphApplySnapshot(out);
            replyColl("coll: interp " + toks[1] + " p=" + std::to_string(p)
                      + " -> applied " + std::to_string(n) + " params"
                      + (shown > 0 ? " vals=" + vals : ""));
            logInfo("coll: interp " + toks[1] + " p=" + std::to_string(p)
                    + " (" + std::to_string(n) + " applied)");
        } else if (sub == "delete") {
            if (toks.size() < 2) { replyColl("coll: delete needs a name"); return; }
            if (morphColls_.erase(toks[1]) == 0) {
                replyColl("coll: no such collection: " + toks[1]);
                return;
            }
            morphSaveSidecar();
            replyColl("coll: deleted " + toks[1]);
            logInfo("coll: delete " + toks[1]);
        } else {
            replyColl("coll: unknown subcommand '" + sub
                      + "' (add|list|select|interp|delete)");
        }
    }

    void onMorphRequest(const OscMsg& msg) {
        // /morph/<cmd>[/<arg>] or /morph/<cmd> with the arg in strs[0];
        // float fallback: a plain float arg (floats[0]) also counts, so
        // surface faders that send /morph/set 0.5 (float, OSC-native) work
        // without wrapping the value in a string.
        std::string rest = msg.addr.substr(std::string("/morph/").size());
        const size_t slash = rest.find('/');
        const std::string cmd =
            slash == std::string::npos ? rest : rest.substr(0, slash);
        std::string arg;
        if (slash != std::string::npos) arg = rest.substr(slash + 1);
        else if (!msg.strs.empty()) arg = msg.strs[0];
        else if (!msg.floats.empty())
            arg = std::to_string(static_cast<double>(msg.floats[0]));
        if (rest.rfind("collections", 0) == 0) {
            // 00040(c): /morph/collections/<sub>... - the whole remainder
            // is the token stream (address-encoded args and/or OSC strs).
            onMorphCollections(slash != std::string::npos
                                   ? rest.substr(slash + 1) : std::string(),
                               msg);
        } else if (cmd == "capture") morphCapture(arg);
        else if (cmd == "load") morphLoad(arg);
        else if (cmd == "set") morphSetPos(arg);          // 00034 M2
        else if (cmd == "stop") morphStop();              // 00034 M2
        else if (cmd == "status") morphStatus();
        else reply("/reply/morph",
                   "morph: unknown command '" + cmd
                       + "' (capture|load|set|stop|status)",
                   lastSrc_);
    }

    // Launch: load the morph sidecar into memory (NOT applied).
    void restoreMorphStates() {
        const std::string path = morphFilePath();
        std::ifstream f(path);
        if (!f) return;
        nlohmann::json j;
        try {
            f >> j;
        } catch (const std::exception& e) {
            logErr(std::string("morph: sidecar parse failed (") + e.what() + ")");
            return;
        }
        if (!j.contains("states") || !j["states"].is_object()) return;
        for (int s = 0; s < 3; ++s) {
            const std::string w(1, static_cast<char>('A' + s));
            if (!j["states"].contains(w)) continue;
            const auto& st = j["states"][w];
            morph_.has[s] = st.contains("captured") && st["captured"].get<bool>();
            morph_.at[s] = st.contains("at") ? st["at"].get<std::string>()
                                             : std::string();
            morph_.values[s] = st.contains("values") ? st["values"]
                                                     : nlohmann::json::object();
        }
        // 00040(c): collections v2 - optional key; v1 files load as empty.
        try {
            if (j.contains("collections") && j["collections"].is_object()) {
                for (auto& [nm, cj] : j["collections"].items()) {
                    if (!cj.is_object() || !cj.contains("states")
                        || !cj["states"].is_array())
                        continue;
                    MorphCollection mc;
                    for (const auto& sj : cj["states"]) {
                        if (!sj.is_object()) continue;
                        MorphCollState s;
                        s.name = sj.contains("name") && sj["name"].is_string()
                                     ? sj["name"].get<std::string>()
                                     : std::string();
                        s.at = sj.contains("at") && sj["at"].is_string()
                                    ? sj["at"].get<std::string>()
                                    : std::string();
                        s.values = sj.contains("values") ? sj["values"]
                                                         : nlohmann::json::object();
                        mc.states.push_back(std::move(s));
                    }
                    if (cj.contains("selected") && cj["selected"].is_number_integer())
                        mc.selected = cj["selected"].get<int>();
                    if (!mc.states.empty()) morphColls_[nm] = std::move(mc);
                }
            }
        } catch (const std::exception& e) {
            logErr(std::string("morph: collections restore skipped (")
                   + e.what() + ")");
        }
        int captured = 0;
        for (int s = 0; s < 3; ++s) if (morph_.has[s]) ++captured;
        if (captured > 0)
            logInfo("morph: restored " + std::to_string(captured)
                    + " state(s) from " + path);
    }

    // ---- 0.1.16f: vst-down lifecycle -------------------------------------
    // The bridge plugin (the one that started this host) told us it is gone.
    // chainPrefix scopes the message to this host's --ring prefix (another
    // chain's bye is ignored). auto=1 closes straight away (user's AUTO-CLOSE
    // HOST checkbox, no confirmation); auto=0 asks -- console Y/N with a 30 s
    // wait when a console exists, desktop dialog when hidden (timeout = stay
    // open). The control plugin never sends byes (restartable at will).
    // closehost.txt next to the exe closes unconditionally (marker watch).
    void onVstDown(const OscMsg& msg) {
        const std::string who = msg.strs.size() > 0 ? msg.strs[0] : "a VST";
        const std::string chain = msg.strs.size() > 1 ? msg.strs[1] : std::string();
        const bool autoClose = !msg.ints.empty() && msg.ints[0] != 0;
        if (!chain.empty() && chain != args_.ringPrefix) {
            logInfo(who + " vst-down for chain '" + chain + "' (this host: '"
                    + args_.ringPrefix + "') - ignored");
            return;
        }
        if (vstDownAsked_.exchange(true)) {
            logInfo(who + " vst-down (repeat while the prompt is pending)");
            return;
        }
        vstDownWho_ = who;
        if (autoClose) {
            logInfo(who + " shut down - AUTO-CLOSE: closing host");
            quit_.store(true);
            vstDownAsked_.store(false);
            return;
        }
        logInfo(who + " shut down - asking whether to close the host");
        // Console ask when one exists; Link-spawned hosts run CREATE_NO_WINDOW
        // (no console at all) -> desktop dialog instead.
        if (stdinIsConsole())
            std::thread([this] { consoleAskClose(); }).detach();
        else
            guiAskClose();
    }

    // GUI ask (0.1.16f): non-modal desktop dialog via AlertWindow::showAsync.
    // Button 0 = "Close host", 1 = "Keep running". A 30 s monitor logs the
    // timeout and re-arms the debounce; the dialog itself stays for a late
    // answer (a late "Close host" click still closes -- deliberate intent).
    // Runs on the message thread (the OSC pump timer owns this call path).
    void guiAskClose() {
        const std::string who = vstDownWho_;
        juce::AlertWindow::showAsync(
            juce::MessageBoxOptions()
                .withIconType(juce::MessageBoxIconType::QuestionIcon)
                .withTitle("Heddle host")
                .withMessage(who + " shut down.\nClose the host?")
                .withButton("Close host")
                .withButton("Keep running"),
            [this](int buttonIndex) {
                if (buttonIndex == 0) {
                    logInfo("user confirmed (dialog) - closing host");
                    quit_.store(true);
                } else {
                    logInfo("user declined (dialog) - staying open");
                }
                vstDownAsked_.store(false);
            });
        std::thread([this] {
            std::this_thread::sleep_for(std::chrono::seconds(30));
            if (!quit_.load())
                logInfo("30 s timeout (dialog) - staying open; "
                        "closehost.txt still closes");
        }).detach();
    }

    // Console Y/N with a 30 s wait (CLI runs and GUI-launched-from-console
    // both have one; a double-clicked GUI with no console keeps running --
    // closehost.txt is the no-console escape hatch). Own thread: the OSC
    // pump and the main loop keep working while we wait. Only ever called
    // when stdinIsConsole() says a console exists.
#if defined(_WIN32)
    void consoleAskClose() {
        HANDLE hin = GetStdHandle(STD_INPUT_HANDLE);
        if (hin == nullptr || hin == INVALID_HANDLE_VALUE) {
            logInfo("no console - staying open "
                    "(drop closehost.txt next to the exe to close)");
            vstDownAsked_.store(false);
            return;
        }
        std::fprintf(stderr, "[heddle-host] %s shut down - close the host? "
                             "[y/N, 30 s] ", vstDownWho_.c_str());
        std::fflush(stderr);
        const DWORD wr = WaitForSingleObject(hin, 30000);
        char ch = 0;
        DWORD got = 0;
        if (wr == WAIT_OBJECT_0
            && ReadConsoleA(hin, &ch, 1, &got, nullptr) && got == 1
            && (ch == 'y' || ch == 'Y')) {
            logInfo("user confirmed - closing host");
            quit_.store(true);
            vstDownAsked_.store(false);
            return;
        }
        logInfo(wr == WAIT_OBJECT_0
                    ? "user declined - staying open"
                    : "30 s timeout - staying open (closehost.txt still closes)");
        vstDownAsked_.store(false);
    }
#else
    // POSIX counterpart: 30 s select() on stdin, then one byte. Same
    // semantics: y/Y closes; anything else, EOF or timeout keeps running.
    void consoleAskClose() {
        std::fprintf(stderr, "[heddle-host] %s shut down - close the host? "
                             "[y/N, 30 s] ", vstDownWho_.c_str());
        std::fflush(stderr);
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(STDIN_FILENO, &rfds);
        timeval tv {};
        tv.tv_sec = 30;
        const int ready =
            ::select(STDIN_FILENO + 1, &rfds, nullptr, nullptr, &tv);
        char ch = 0;
        if (ready == 1 && ::read(STDIN_FILENO, &ch, 1) == 1
            && (ch == 'y' || ch == 'Y')) {
            logInfo("user confirmed - closing host");
            quit_.store(true);
            vstDownAsked_.store(false);
            return;
        }
        logInfo(ready == 1
                    ? "user declined - staying open"
                    : "30 s timeout - staying open (closehost.txt still closes)");
        vstDownAsked_.store(false);
    }
#endif

    // closehost.txt next to the host exe = unconditional close (deleted on
    // detection). Polled every 500 ms on its own thread; works headless.
    void startCloseMarkerWatch() {
        std::thread([this] {
            const juce::File marker =
                juce::File::getSpecialLocation(juce::File::currentExecutableFile)
                    .getParentDirectory()
                    .getChildFile("closehost.txt");
            while (!quit_.load()) {
                if (marker.existsAsFile()) {
                    marker.deleteFile();
                    logInfo("closehost.txt present next to the exe - closing host");
                    quit_.store(true);
                    return;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(500));
            }
        }).detach();
    }

    void handleQueryChain(const OscUdp::SourceAddr& src) {
        std::string out;
        for (int i = 0; i < chain.numSlots(); ++i) {
            if (i > 0) out += "\n";
            std::string path;
            if (const ParamSet* ps = chain.slot(i))
                path = ps->loadedPath;
            if (path.empty())
                path = cfg_.slots[i].pluginPath;
            out += std::to_string(i) + "\t" + chain.slotName(i) + "\t" + path + "\t" +
                   (cfg_.slots[i].enabled ? "true" : "false");
        }
        reply("/reply/chain", out, src);
    }

    void handleQuerySlot(const std::string& token, const OscUdp::SourceAddr& src) {
        const int idx = chain.resolveSlot(token);
        const ParamSet* ps = idx >= 0 ? chain.slot(idx) : nullptr;
        if (ps == nullptr) {
            reply("/reply/" + token, "error: no such slot: " + token, src);
            return;
        }
        if (ps->params.empty()) {
            reply("/reply/" + ps->pluginId, "(no params)", src);
            return;
        }
        // One string message per param, at /reply/<slotId>/<paramTitle>.
        for (const OscMsg& m : osc_addr::paramSetToOsc(*ps))
            osc_.sendTo(m, src);
    }

    void handleSet(const osc_addr::ParamAction& a, const OscUdp::SourceAddr& src) {
        // In in-block mode the set becomes a WAYPOINT (the audio staircase owns
        // the plugin value); in legacy mode it latches immediately via
        // chain.setParam -> backend_.setParam (JUCE atomic cached value).
        const int idx = chain.resolveSlot(a.slotToken);
        const ParamSet* ps = idx >= 0 ? chain.slot(idx) : nullptr;
        if (ps == nullptr) {
            // 0.1.34 (task 00032 D4): once per slot token.
            if (warnedParamMisses_.insert("slot|" + a.slotToken).second)
                logInfo("osc: no such slot '" + a.slotToken
                        + "' -- replying to sender; check the route's slot id");
            reply("/reply/" + a.slotToken, "error: param not found", src);
            return;
        }
        const Param* p = (a.op == osc_addr::ParamAction::Op::SetByName)
                             ? ps->findByName(a.param)
                             : ps->find(a.paramId);
        if (p == nullptr) {
            // 0.1.34 (task 00032 D4): once per (slot, param) -- the field
            // case: route param name vs the plugin's real title.
            if (warnedParamMisses_.insert(a.slotToken + "|" + a.param).second)
                logInfo("osc: param not found: slot '" + a.slotToken + "' param '"
                        + a.param + "' -- replying to sender; compare the "
                        "route's param name with the DISCOVER list");
            reply("/reply/" + a.slotToken, "error: param not found", src);
            return;
        }
        const std::string name = p->title;
        const float v = Param::clamp01(a.value);
        if (inblock_) {
            // Sub-block timing: a.delay (hold, blocks, fractional) and
            // a.duration (ramp, blocks; 0 = hard snap, <0 = default) ride
            // straight through to the curve scheduler.
            scheduleCurveSet(idx, p->id, v, a.delay, a.duration);
        } else if (chain.setParamById(a.slotToken, p->id, v) < 0.f) {
            // 0.1.34 (task 00032 D4): the legacy latch failed -- visible now.
            if (warnedParamMisses_.insert("latch|" + a.slotToken).second)
                logInfo("osc: setParamById FAILED for slot '" + a.slotToken + "'");
        }
        // Manual control outranks curve automation for this param.
        userLocked_[std::make_pair(idx, name)] = true;
        // Float ack at /reply/<slotId>/<paramTitle> (the documented contract).
        osc_.sendTo(OscMsg::make("/reply/" + ps->pluginId + "/" + name, v), src);
    }

    void handleReset(const std::string& token, const OscUdp::SourceAddr& src) {
        const int idx = chain.resolveSlot(token);
        if (idx < 0) {
            reply("/status", "error: no such slot", src);
            return;
        }
        const SlotConfig& sc = cfg_.slots[idx];
        // Model back to plugin defaults, then push the values into the live
        // plugin instance (a model-only reset would be inaudible).
        chain.resetSlot(idx);
        if (sc.enabled) {
            std::vector<std::pair<std::string, float>> vals;
            if (const ParamSet* ps = chain.slot(idx))
                for (const Param& p : ps->params)
                    vals.emplace_back(p.title, p.defaultValue);
            if (!vals.empty())
                backend_.setParams(sc.id, vals);
        }
        // Drop the user-lock / automation state for this slot.
        for (auto it = userLocked_.begin(); it != userLocked_.end();)
            it = (it->first.first == idx) ? userLocked_.erase(it) : ++it;
        for (auto it = prevCurve_.begin(); it != prevCurve_.end();)
            it = (it->first.first == idx) ? prevCurve_.erase(it) : ++it;
        // Drop any active in-block curve for this slot (atomic flag only; the
        // audio thread sees active=false on its next prepare and skips it).
        clearCurvesForSlot(idx);
        reply("/status", "ok slot reset: " + sc.id, src);
    }

    void handleResetAll(const OscUdp::SourceAddr& src) {
        chain.resetToDefaults();
        for (size_t i = 0; i < cfg_.slots.size(); ++i) {
            const SlotConfig& sc = cfg_.slots[i];
            if (!sc.enabled) continue;
            std::vector<std::pair<std::string, float>> vals;
            if (const ParamSet* ps = chain.slot(static_cast<int>(i)))
                for (const Param& p : ps->params)
                    vals.emplace_back(p.title, p.defaultValue);
            if (!vals.empty())
                backend_.setParams(sc.id, vals);
        }
        clearOverrides();
        clearAllCurves();
        prevMirror_.clear();   // 0.1.41: mirror state is being rebuilt
        reply("/status", "ok chain reset", src);
    }

    void handleApply(const std::string& payload, const OscUdp::SourceAddr& src, bool isPath) {
        std::string err;
        ChainConfig next;
        if (isPath) {
            if (!heddle::config::parseFile(payload, next, &err)) {
                reply("/status", "error: apply: " + err, src);
                return;
            }
        } else {
            if (!heddle::config::parse(payload, next, &err)) {
                reply("/status", "error: apply: " + err, src);
                return;
            }
        }
        // Structural swap: the hot-apply may destroy/recreate plugin
        // instances and replace cfg_, so wait for the in-flight audio block
        // (bounded by one block) before mutating. No audio frame is ever
        // skipped or silenced by this — the swap simply waits its turn.
        quiesceAudio();
        if (!chain.apply(next, &err)) {
            reply("/status", "error: apply: " + err, src);
            return;
        }
        cfg_ = next;
        buildAutomationTables();
        clearOverrides();
        // cfg_ just swapped (quiesced, audio not running): drop stale curves and
        // rebuild the curve entry table against the new config's param surface.
        clearAllCurves();
        prevMirror_.clear();   // 0.1.41: cfg_ just swapped; mirrors are new
        if (inblock_) initCurveSlots();
        reply("/status", "ok chain applied (" + std::to_string(next.slots.size()) + " slots)",
              src);
    }

    std::string statusLine() const {
        return std::string("heddle-host v") + HEDDLE_VERSION_STRING + " slots=" +
               std::to_string(chain.numSlots()) + " audio=" + args_.audioMode +
               " frame=" + std::to_string(chainFrame_.load(std::memory_order_relaxed)) +
               " rate=" + std::to_string((int)specRate_) +
               " block=" + std::to_string(specBlock_);
    }

    // ---- model refresh (message thread): poll plugin param values ------------
    // The backend has no change callback in this build; plugin-internal
    // changes (in-plugin automation, an editor touched in a DAW) are picked
    // up here by polling the live values and mirrored into the model via
    // Chain::onPluginParamChanged (which also fires the /change push).
    // backend_.paramValue reads are JUCE thread-safe (atomic cache).
    void refreshModel() {
        // 0.1.42: one-shot display-path summary. hasRawProcessor(slot 0) is
        // the reliable "resolveRaw has run" signal (it runs inside the audio
        // start, AFTER the startup config logs) - logging before that would
        // report the pre-resolution state (the 0.1.41 field lines' artifact).
        if (!ctrlLogged_ && chain.numSlots() > 0
            && backend_.hasRawProcessor(chain.slotName(0))) {
            ctrlLogged_ = true;
            for (int i = 0; i < chain.numSlots(); ++i) {
                const int csrc = backend_.slotControllerSource(chain.slotName(i));
                logInfo("ctrl: slot '" + chain.slotName(i) + "' edit-controller "
                        + std::string(csrc == 1 ? "QI=ok (unified component)"
                                      : csrc == 2 ? "accessor=ok (JUCE-created, borrowed)"
                                                  : "UNREACHABLE (display relay disabled)"));
            }
        }
        for (int idx = 0; idx < chain.numSlots(); ++idx) {
            const ParamSet* ps = chain.slot(idx);
            if (ps == nullptr || ps->params.empty())
                continue;
            const SlotConfig& sc = cfg_.slots[idx];
            if (!sc.enabled)
                continue;
            for (const Param& modelP : ps->params) {
                // In-block mode: a param under an active curve is owned by the
                // audio staircase (which latches the live value sample-accurately,
                // lagging the scheduled target by up to kLookahead blocks). The
                // model value is the SCHEDULED (last-requested) value, not the
                // live value, so polling the plugin and mirroring it here would
                // clobber the scheduled value. The per-set anchor then reads a
                // stale live value and the next ramp clicks. Skip it -- the same
                // guard curveAutomationTick uses.
                if (isCurveActive(idx, modelP.id))
                    continue;
                const float v = backend_.paramValue(sc.id, modelP.id);
                if (v < 0.f)
                    continue;
                // 0.1.41: external-change detection by MIRROR MOVEMENT. The
                // mirror only moves when something outside the queue path
                // changed a value: the user edited the plugin's GUI (JUCE's
                // performEdit handler -> setValueNotifyingHost) or the plugin
                // reported through outputParameterChanges (0.1.39 relay). A
                // stationary-but-stale mirror (non-reporting plugins after an
                // OSC set) is NOT an external change -- pre-0.1.41 the
                // drift-vs-model check clobbered the model back to it after
                // every ramp (audio stayed right, which hid it; it also made
                // the sidecars save load-time values).
                const uint64_t mkey =
                    ((uint64_t)(uint32_t) idx << 32) | modelP.id;
                const auto mit = prevMirror_.find(mkey);
                const bool moved = mit != prevMirror_.end()
                                && std::fabs(v - mit->second) > 1e-5f;
                prevMirror_[mkey] = v;
                if (!moved)
                    continue;
                if (std::fabs(v - modelP.value) > 1e-5f) {
                    if (dbgWin_ && dbgWinFile_)
                        std::fprintf(dbgWinFile_, "UI-RELAY slot=%d id=%u v=%.4f\n",
                                     idx, modelP.id, (double)v);
                    // Model catch-up + OSC /change notification first...
                    chain.onPluginParamChanged(sc.id, modelP.id, v);
                    // ...then the DSP: hard snap so the sound follows a GUI
                    // edit immediately (the queue path is the truth source).
                    scheduleCurveSet(idx, modelP.id, v, 0.f, 0.f);
                }
            }
        }
        // 0.1.42: send due display relays (throttled ~4 Hz per param; the
        // final value of every stream is delivered here).
        backend_.flushParamDisplays();
    }

    // ---- GUI (--gui; defined after the window classes at the bottom) ---------
    void guiStart();
    void guiPull();
    void guiContentChanged();

    // ---- teardown (idempotent) -------------------------------------------------
    void stopAll();  // out-of-line: guiWindow_ needs the complete
                     // HeddleHostWindow type (defined at the bottom).

    // ---- members ---------------------------------------------------------------
    Args args_;
    ChainConfig cfg_;
    heddle::JuceBackend backend_;
    // 0.1.41: last-polled mirror value per (slotIdx<<32|paramId) - the
    // external-change detector for refreshModel (UI-edit -> DSP relay and
    // the phantom-drift gate). Message thread only. Cleared on reset/apply.
    std::map<uint64_t, float> prevMirror_;
    bool ctrlLogged_ = false;   // 0.1.42: one-shot ctrl summary in refreshModel
    Chain chain{backend_};
    juce::AudioDeviceManager adm_;
    OscUdp osc_;
    std::string oscErr_;
    std::string bindHost_ = "127.0.0.1";
    OscUdp::SourceAddr lastSrc_{};

    std::unique_ptr<NullClockThread> clock_;

    // Lock-free param path: no cross-thread mutex. Structural swaps
    // (hot-apply) instead use quiesceAudio(): the message thread spins
    // until the in-flight audio block (if any) finishes, then mutates
    // cfg_ / the backend. blockInFlight_ is set/cleared around the
    // callback body; the wait is bounded by one block (~1-21 ms).
    std::atomic<bool> blockInFlight_{false};

    juce::AudioBuffer<float> workIn_, workA_, workB_, workOut_;
    double specRate_ = 0.0;
    int specBlock_ = 0;
    double devRate_ = 0.0;
    int devBlock_ = 0;
    int automationPeriodMs_ = 5;   // dynamic: blockSize / (2*sampleRate), >= 5
    int64_t lastAutoMs_ = 0;       // 0 = re-arm the automation gate
    // Atomic: audio thread increments per processed block; the message
    // thread reads it (status line, curve evaluation).
    std::atomic<int64_t> chainFrame_{0};
    // Monotonic audio-block counter (audio thread increments once per
    // processed block; message thread reads it to stamp OSC sets 2 blocks
    // ahead). Distinct from chainFrame_ (which counts samples) because the
    // in-block curve scheduler reasons in block units.
    std::atomic<uint32_t> audioBlock_{0};

    // ---- in-block OSC curve scheduler (VST3 IParamValueQueue model) --------
    // A /chain/<slot>/<param> OSC set does NOT latch the plugin immediately;
    // it is stamped at block = audioBlock_ + kLookahead and pushed into a
    // per-(slot,param) SPSC ring. The audio thread drains the ring at the
    // start of each block, rebuilds the ordered waypoint window, and renders
    // the block as sub-block segments: at each segment boundary it pushes the
    // chord value for that sample to the plugin (setParam), then processes the
    // segment. This is what lets a single block carry a smooth in-block ramp
    // even though a VST3 plugin latches one value per processBlock call.
    // kLookahead = 2 keeps the current block (b) and next (b+1) committed
    // while every block >= b+2 stays bendable by a late-arriving set.
    static constexpr uint32_t kLookahead = 2;
    struct CurveEntry {
        int slotIdx = -1;                // immutable after init (audio reads)
        uint32_t paramId = 0;            // immutable after init (audio reads)
        heddle_InBlockCurve ring;        // SPSC waypoint ring (msg push / audio drain)
        std::vector<heddle_InBlockCurve::Wp> window;  // audio-thread ordered window
        float carry = 0.f;               // audio-thread carried value (hold)
        std::atomic<bool> active{false}; // under curve control (msg sets / audio reads)
    };
    // Fixed-size, built once in initCurveSlots() after chain.load (message
    // thread, audio not started). A deque (not a vector): CurveEntry contains
    // atomics and is non-movable, and deque element addresses are stable across
    // growth, so the audio thread's iteration stays valid. Each entry's fields
    // are single-owner (ring = SPSC; window/carry = audio thread; active =
    // atomic), so the audio thread may iterate while the message thread pushes
    // waypoints with no lock and no race.
    std::deque<CurveEntry> curveSlots_;
    // (slotIdx, paramId) -> index into curveSlots_. Message-thread-ONLY
    // (built at init, looked up in scheduleCurveSet) -- the audio thread never
    // reads it, so it needs no synchronisation.
    std::map<std::pair<int, uint32_t>, size_t> curveIndex_;
    // Audio-thread working set for the current block, rebuilt each block from
    // curveSlots_: slotIdx -> {paramId, index into curveSlots_} for every
    // ACTIVE curve. Rebuilt at the start of every block (prepareCurvesForBlock)
    // before any pushCurveAtSlot reads it. Index-based (not pointer-based) so a
    // hot-apply that reallocates curveSlots_ cannot dangle a captured address.
    struct SlotCurve { uint32_t paramId; size_t idx; };
    std::vector<std::pair<int, std::vector<SlotCurve>>> slotsCurve_;  // audio-thread rebuilt
    // In-block curve resolution (from cfg_.curveResolution / --substep).
    //   0  = whole-queue path: ONE raw process() per block with a two-point
    //        IParamValueQueue per active param; the plugin interpolates per-
    //        sample (smooth). The DEFAULT -- no oversampling.
    //   N>0 = oversample: split the block into N-sample sub-slices, each
    //        latching one control point (finer staircase -> chord).
    int curveSubstep_ = 4;
    // true = in-block curve scheduling (OSC sets become waypoints); false =
    // legacy immediate latch (an OSC set pushes the plugin value at once).
    bool inblock_ = true;
    // Debug: when set (env HEDDLE_DBG_WIN), the audio thread logs the per-block
    // waypoint window + v0/v1 to stderr for in-block scheduling forensics.
    bool dbgWin_ = false;
    std::FILE* dbgWinFile_ = nullptr;  // unbuffered; HEDDLE_DBG_FILE path

    // --audio ring: the two shared-memory rings (host owns both; the HeddleRack
    // VST3 or the round-trip test attaches to them). ringIn_ = DAW -> host,
    // ringOut_ = host -> DAW. Only the pump thread touches the rings, so the
    // per-block scratch below needs no locking.
    heddle::AudioRing ringIn_, ringOut_;
    std::unique_ptr<AudioRingPumpThread> ringPump_;
    // ringInInter_ = interleaved samples read from ringIn_; de-interleaved into
    // the planar ringInBuf_ (ringInPtrs_[c] = channel-c pointer) for the chain.
    // ringOutBuf_ = interleaved samples written to ringOut_.
    std::vector<float> ringInInter_, ringInBuf_, ringOutBuf_;
    std::vector<const float*> ringInPtrs_;
    std::string ringInName_, ringOutName_;

    // slot index -> curved param names (automation only touches these).
    std::map<int, std::vector<std::string>> curveTables_;
    // (slot index, param name) -> last pushed curve value / user-locked flag.
    std::map<std::pair<int, std::string>, float> prevCurve_;
    std::map<std::pair<int, std::string>, bool> userLocked_;

    std::unique_ptr<HeddleHostWindow> guiWindow_;
    // 0.1.27: 10 Hz gate for the GUI-only model refresh (see timerCallback).
    int64_t lastGuiRefreshMs_ = 0;

    std::atomic<bool> quit_{false};
    bool running_ = false;
    bool stopped_ = false;

    // 0.1.28 lifecycle: the DAW pid passed at launch (--parent-pid). When it
    // dies -- clean exit, crash or kill -- the host closes itself gracefully
    // (registry cleaned): no plugin-side bye can cover a DAW that dies
    // without running destructors. 0 = watch off (manual launches).
    std::atomic<long> parentPid_{0};
    std::int64_t lastParentCheckMs_ = 0;
    // 0.1.34 (task 00032 D4): once-per-key diagnostics for the OSC path
    // (all were silent drops before -- the field round of 2026-12-14 could
    // not tell "never arrived" from "arrived, name mismatch").
    std::set<std::string> warnedParamMisses_;   // "slot|<tok>" / "<slot>|<param>"
    std::set<std::string> warnedUnknownAddr_;   // unknown OSC addresses

    // ---- 0.1.31 (task 00028): per-slot plugin editor windows -------------
    struct UiWin { std::string slotId; std::unique_ptr<UiWindow> win; };
    std::vector<UiWin> uiWins_;       // message thread only
    std::string pendingUiClose_;      // message thread only; timer removes

    // 0.1.16f vst-down state (debounce: one prompt per burst; reset when the
    // prompt resolves so a later vst-down can ask again).
    std::atomic<bool> vstDownAsked_{false};
    std::string vstDownWho_;
};

// ----------------------------------------------------------------------------
// --gui: Row - one line in the param list (a slot header, or a param slider)
// ----------------------------------------------------------------------------
// A param row copies the param's display metadata (title/units/range/labels)
// at build time, so it never points into the chain model (which is replaced on
// load/apply). The slider's onValueChange routes through
// HeddleHost::hostGuiSet (the OSC set path, user-locked); the row's value is
// re-synced from the model by ChainGuiContent::tick() every 5 ms tick.
class Row : public juce::Component {
public:
    // Param row.
    Row(HeddleHost& host, int slotIndex, const Param& p)
        : juce::Component("heddle-row"),
          host_(&host),
          slotIndex_(slotIndex),
          title_(p.title),
          units_(p.units),
          minRaw_(p.minValue),
          maxRaw_(p.maxValue),
          stepCount_(p.stepCount) {
        listItems_ = p.listItems;

        label.setText(title_, juce::dontSendNotification);
        label.setFont(juce::Font(juce::FontOptions(13.0f, juce::Font::plain)));
        label.setJustificationType(juce::Justification::centredLeft);
        addAndMakeVisible(label);

        const double interval = (p.stepCount > 1) ? (1.0 / (p.stepCount - 1)) : 0.0;
        slider.setRange(0.0, 1.0, interval);
        slider.setSliderStyle(juce::Slider::LinearHorizontal);
        slider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 90, 22);
        slider.setValue(p.value, juce::dontSendNotification);
        slider.textFromValueFunction = [this](double norm) -> juce::String {
            return displayText(norm);
        };
        slider.valueFromTextFunction = [this](const juce::String& text) -> double {
            return parseText(text);
        };
        slider.onValueChange = [this]() {
            if (host_ != nullptr)
                host_->hostGuiSet(slotIndex_, title_, slider.getValue());
        };
        addAndMakeVisible(slider);
    }

    // Slot header row.
    explicit Row(const juce::String& text)
        : juce::Component("heddle-header"),
          host_(nullptr),
          isHeader_(true) {
        label.setText(text, juce::dontSendNotification);
        label.setFont(juce::Font(juce::FontOptions(13.5f, juce::Font::bold)));
        label.setJustificationType(juce::Justification::centredLeft);
        addAndMakeVisible(label);
    }

    void resized() override {
        if (isHeader_) {
            label.setBounds(4, 0, std::max(1, getWidth() - 8), getHeight());
        } else {
            const int labelW = 130;
            label.setBounds(4, 0, labelW, getHeight());
            slider.setBounds(labelW + 8, 0,
                             std::max(1, getWidth() - labelW - 8), getHeight());
        }
    }

    bool isParamRow() const { return !isHeader_; }
    int slotIndex() const { return slotIndex_; }
    const std::string& title() const { return title_; }

    // Pull the model value into the slider (no onValueChange feedback).
    void setValueNoNotify(float norm) {
        slider.setValue(static_cast<double>(norm), juce::dontSendNotification);
    }

private:
    juce::String displayText(double norm) const {
        if (!listItems_.empty()) {
            const int n = (stepCount_ > 1) ? (stepCount_ - 1) : 1;
            int idx = static_cast<int>(std::lround(norm * static_cast<double>(n)));
            idx = juce::jlimit(0, static_cast<int>(listItems_.size()) - 1, idx);
            return juce::String(listItems_[idx]);
        }
        const double span = maxRaw_ - minRaw_;
        const double raw = (span <= 0.0) ? minRaw_ : minRaw_ + norm * span;
        juce::String s = juce::String(raw, 3);
        if (!units_.empty())
            s = s + " " + juce::String(units_);
        return s;
    }

    double parseText(const juce::String& text) const {
        const double raw = text.getDoubleValue();
        const double span = maxRaw_ - minRaw_;
        if (span <= 0.0)
            return 0.0;
        return juce::jlimit(0.0, 1.0, (raw - minRaw_) / span);
    }

    juce::Label label;
    juce::Slider slider;
    HeddleHost* host_ = nullptr;
    int slotIndex_ = 0;
    bool isHeader_ = false;
    std::string title_;
    std::string units_;
    float minRaw_ = 0.f;
    float maxRaw_ = 1.f;
    int stepCount_ = 0;
    std::vector<std::string> listItems_;
};

// ----------------------------------------------------------------------------
// --gui: ChainGuiContent - the window content (a scrollable list of Rows)
// ----------------------------------------------------------------------------
// Everything here runs on the JUCE message thread. Model reads happen under
// chainLock_ with a try-lock (skip the tick when the audio thread is mid-block).
// Rows copy their display metadata, so a rebuild is only triggered by a
// structural change (slot or param count), not by value changes.
class ChainGuiContent : public juce::Component {
public:
    explicit ChainGuiContent(HeddleHost& host)
        : juce::Component("heddle-gui"), host_(&host) {
        setOpaque(false);
        page_ = std::make_unique<juce::Component>("heddle-page");
        viewport_ = std::make_unique<juce::Viewport>("heddle-viewport");
        viewport_->setViewedComponent(page_.get(), false);
        viewport_->setScrollBarsShown(true, false);
        addAndMakeVisible(viewport_.get());
        // Message thread; the chain model is message-thread-only, so the
        // initial snapshot needs no lock. (The window is opened before the
        // audio thread starts, so nothing else touches the model yet.)
        rebuildLocked();
    }

    // Called from HeddleHost::guiPull() (message thread).
    void tick() {
        rebuildIfStructureChanged();
        syncValues();
    }

    void resized() override {
        viewport_->setBounds(getLocalBounds());
        layoutPage(std::max(200, viewport_->getWidth()));
    }

    // Set an initial page size before the window is first laid out.
    void initialLayout() { layoutPage(420); }

private:
    void layoutPage(int width) {
        const int n = static_cast<int>(rows_.size());
        page_->setSize(width, std::max(1, n) * ROW_H);
        for (int i = 0; i < n; ++i)
            rows_[i]->setBounds(0, i * ROW_H, width, ROW_H);
    }

    // Rebuild the row list from the chain model. Message thread only.
    void rebuildLocked() {
        rows_.clear();  // deletes the rows; each auto-removes itself from page_
        const int nslots = host_->chain.numSlots();
        int nparams = 0;
        for (int i = 0; i < nslots; ++i) {
            const ParamSet* ps = host_->chain.slot(i);
            const std::string slotId =
                (ps != nullptr) ? ps->pluginId : host_->chain.slotName(i);
            const juce::String header =
                juce::String("Slot ") + juce::String(i) + juce::String(": ")
                + juce::String(slotId);
            auto row = std::make_unique<Row>(header);
            page_->addChildComponent(row.get());
            rows_.push_back(std::move(row));
            if (ps == nullptr)
                continue;
            for (const Param& p : ps->params) {
                auto prow = std::make_unique<Row>(*host_, i, p);
                page_->addChildComponent(prow.get());
                rows_.push_back(std::move(prow));
                ++nparams;
            }
        }
        sigSlots_ = nslots;
        sigParams_ = nparams;
    }

    void rebuildIfStructureChanged() {
        const int nslots = host_->chain.numSlots();
        int nparams = 0;
        for (int i = 0; i < nslots; ++i)
            if (const ParamSet* ps = host_->chain.slot(i))
                nparams += static_cast<int>(ps->params.size());
        if (nslots != sigSlots_ || nparams != sigParams_) {
            rebuildLocked();
            layoutPage(std::max(200, viewport_->getWidth()));
        }
    }

    void syncValues() {
        for (auto& row : rows_) {
            Row* r = row.get();
            if (!r->isParamRow())
                continue;
            const ParamSet* ps = host_->chain.slot(r->slotIndex());
            if (ps == nullptr)
                continue;
            const Param* p = ps->findByName(r->title());
            if (p == nullptr)
                continue;
            r->setValueNoNotify(p->value);
        }
    }

    HeddleHost* host_ = nullptr;
    std::unique_ptr<juce::Component> page_;
    std::unique_ptr<juce::Viewport> viewport_;
    std::vector<std::unique_ptr<Row>> rows_;
    int sigSlots_ = 0;
    int sigParams_ = 0;
    static constexpr int ROW_H = 28;
};

// ----------------------------------------------------------------------------
// --gui: HeddleHostWindow - the top-level resizable window
// ----------------------------------------------------------------------------
// Owns the ChainGuiContent (registered as the window's NON-owned content
// component). The window's tick() is driven by HeddleHost::guiPull() from the
// message thread. Closing the window requests a host quit (same as /chain/quit).
class HeddleHostWindow : public juce::ResizableWindow {
public:
    explicit HeddleHostWindow(HeddleHost& host)
        : juce::ResizableWindow("heddle-host", true), host_(&host) {
        setUsingNativeTitleBar(true);
        setResizable(true, false);
        setResizeLimits(320, 200, 1200, 1200);
        content_ = std::make_unique<ChainGuiContent>(host);
        setContentNonOwned(content_.get(), true);
        content_->initialLayout();
        centreWithSize(440, 520);
        setVisible(true);
    }

    ~HeddleHostWindow() override {
        // content_ is registered as a NON-owned content component. Drop the
        // window's reference BEFORE the unique_ptr member (and the base dtor)
        // run, so ~ResizableWindow's own clearContentComponent() is a no-op and
        // the content is deleted exactly once by content_.
        clearContentComponent();
    }

    void userTriedToCloseWindow() override {
        if (host_ != nullptr)
            host_->requestQuit();
    }

    // Message thread.
    void tick() {
        if (content_ != nullptr)
            content_->tick();
    }

private:
    HeddleHost* host_ = nullptr;
    std::unique_ptr<ChainGuiContent> content_;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(HeddleHostWindow)
};

// ----------------------------------------------------------------------------
// HeddleHost::stopAll - defined out of line because guiWindow_ is a unique_ptr
// to HeddleHostWindow, which is an incomplete type inside the class body.
// ----------------------------------------------------------------------------
void HeddleHost::stopAll() {
    if (stopped_)
        return;
    stopped_ = true;
    stopTimer();
    guiWindow_.reset();  // the window's listeners touch host state: first
    if (clock_ != nullptr) {
        clock_->stopClock();
        clock_->stopThread(3000);
        clock_.reset();
    }
    if (ringPump_ != nullptr) {
        ringPump_->stopPump();
        ringPump_->stopThread(3000);
        ringPump_.reset();
    }
    // Join the device audio thread so no callback can touch the backend
    // while it is destroyed.
    if (adm_.getCurrentAudioDevice() != nullptr)
        adm_.removeAudioCallback(this);
    // The pump and device callback no longer run: the rings can be closed.
    // (On Windows the named mappings can't be deleted while live; on
    // POSIX the host's close() unmaps but the mapping object persists for
    // attached bridges until they detach too.)
    ringIn_.close();
    ringOut_.close();
    removeHostRegistry(args_.ringPrefix);   // 0.1.17: leave no stale entry
    osc_.close();
    running_ = false;
    logInfo("stopped");
}

// ----------------------------------------------------------------------------
// HeddleHost --gui entry-point definitions (window classes need the complete
// HeddleHost type, so they sit here, after the class).
// ----------------------------------------------------------------------------
void HeddleHost::guiStart() {
    guiWindow_ = std::make_unique<HeddleHostWindow>(*this);
    logInfo("gui window open");
}

void HeddleHost::guiPull() {
    if (guiWindow_ != nullptr)
        guiWindow_->tick();
}

bool HeddleHost::hostGuiSet(int slotIndex, const std::string& name, double norm) {
    if (slotIndex < 0 || slotIndex >= chain.numSlots())
        return false;
    const std::string token = cfg_.slots[slotIndex].id;
    const ParamSet* ps = chain.slot(slotIndex);
    if (ps == nullptr)
        return false;
    const Param* p = ps->findByName(name);
    if (p == nullptr)
        return false;
    const float v = Param::clamp01((float)norm);
    // In in-block mode the GUI set becomes a waypoint (the audio staircase owns
    // the plugin value); otherwise latch immediately (JUCE thread-safe push).
    if (inblock_) {
        scheduleCurveSet(slotIndex, p->id, v);
    } else {
        chain.setParam(token, name, v);
    }
    // Manual control (GUI or OSC) outranks curve automation for this param.
    userLocked_[std::make_pair(slotIndex, name)] = true;
    return true;
}

void HeddleHost::requestQuit() {
    quit_.store(true);
}

int main(int argc, char** argv) {
    HeddleHost host;
    return host.run(argc, argv);
}
