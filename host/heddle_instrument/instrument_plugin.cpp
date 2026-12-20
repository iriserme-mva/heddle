// HeddleInstrument VST3 (0.1.16 rename: was HeddleBridge) -- routes DAW audio to/from a running heddle-host over a
// pair of named shared-memory rings (heddle::AudioRing) AND acts as the
// self-contained GUI launcher for a chain.
//
// This is the DAW-facing half of the "bridge" architecture. The companion
// half is heddle-host --audio ring, which creates the two rings (heddle.bridge.in
// / heddle.bridge.out by default) and pumps audio through the chain:
//
//     DAW -> HeddleBridge --write-->  [ring heddle.bridge.in]  (SPSC, interleaved f32)
//                                        |
//                                        v
//                              heddle-host pump thread (runBlockLocked)
//                                        |
//     DAW <-- HeddleInstrument <--read-- [ring heddle.bridge.out]
//
// The editor is a LAUNCHER, not just a status box:
//   * Drag .vst3 bundles (or .vst/.dll/.so plugins) from Explorer anywhere onto
//     the window, or use "Add plugin..." to browse. Drop a .json config to
//     load a chain into the editor.
//   * The chain order is the list order (slot 0 -> slot 1 -> ...), with
//     up / down / remove / rename controls.
//   * "Save config..." writes a Heddle chain JSON (heddle::config::dump) so
//     the user never hand-edits config.
//   * "Start host" spawns `heddle-host <config> --audio ring` hidden
//     (CreateProcessW CREATE_NO_WINDOW -- no terminal). The host exe is
//     auto-located (scan of the install roots + walk-up from the plugin,
//     see locateHostExe) with a Browse override + last-used persistence.
//   * The live status line keeps its old role: "waiting for heddle-host"
//     until the rings appear, then "connected".
//
// Threading model (the important part):
//   * AudioRing::open() does CreateFileMappingW/MapViewOfFile (Win32) or
//     shm_open + a futex wait (POSIX). Neither is legal on an audio thread,
//     so the plugin attaches to the rings from a 1 s message-thread Timer
//     (timerCallback), NOT from processBlock. The host is a long-lived
//     process, so attach latency (a few ms, one-shot at plugin activation)
//     is acceptable.
//   * Once attached, the ring write/read path is lock-free (two atomic frame
//     cursors + memcpy), exactly as the host's own audio-thread pump uses it,
//     so processBlock may read/write the rings directly on the audio thread.
//
// DSP:
//   * "Bypass" param = 1  -> dry passthrough (ring untouched).
//   * "Bypass" = 0 and both rings attached:
//         de-interleave the DAW block -> ringIn.write()
//         ringOut.read() -> interleave into the DAW block.
//       If the host has not yet produced a full block (startup lag, or the
//       host is gone), the unread tail is zeroed. The ring itself is a FIFO,
//       so a short read never loses data -- it only adds latency.
//   * "Bypass" = 0 but rings NOT attached (host not running):
//         dry passthrough -- the buffer is left completely untouched, which
//         is what makes this plugin safe to drop into any session.
//
// Mono / channel handling: the host chain and the rings are fixed 2-channel
// (see examples/chain.json). A 1-channel DAW buffer is duplicated to stereo
// going in and down-mixed (mean) coming out; channels beyond 2 are passed
// through untouched.
//
// NOTE (Windows stale-ring caveat): a live named Win32 mapping cannot be
// deleted, so if heddle-host crashes, ringOut keeps existing (valid() stays
// true) but stops producing frames; the plugin then zeros its output tail
// (silence) rather than misrouting audio. A host-side OSC heartbeat that
// could flip the status line is future work.

#include <cmath>
#include <functional>   // 0.1.33 (task 00030): SlotListModel double-click hook
#include <string>
#include <vector>

#include "heddle/config.hpp"
#include "heddle/ring.hpp"
#include "heddle/osc.hpp"
#include "heddle/osc_io.hpp"
#include "heddle/cpustats.hpp"
#include "heddle/paths.hpp"   // 0.1.32 (task 00029): single user-data home
#include "JuceHeader.h"

#if JUCE_WINDOWS
#include <windows.h>
#include <tlhelp32.h>
#else
#include <unistd.h>
#endif

#if JUCE_WINDOWS
// Same WIN32_LEAN_AND_MEAN situation as the proxy plugin (see its
// fieldPid comment): the <windows.h> include at the top of this file already
// brought in the SDK declaration; the extern below is compatible with it.
extern "C" unsigned long __stdcall GetCurrentProcessId();
static unsigned int bridgePid() { return static_cast<unsigned int>(GetCurrentProcessId()); }
#else
static unsigned int bridgePid() { return 0; }
#endif

namespace heddle_bridge {

// Default ring names. Must match the heddle-host --ring PREFIX (default
// "heddle.bridge"), which builds <prefix>.in / <prefix>.out. Kept as compile-
// time constants; a runtime override (plugin param or state) is future work.
static const char* kInName  = "heddle.bridge.in";
static const char* kOutName = "heddle.bridge.out";

// ---- 0.1.16f: vst-down lifecycle (host auto-close) ------------------------
// When THIS plugin (the bridge -- the control plugin stays silent by design,
// user spec 2026-12-09) goes away (editor closed, DAW unloaded us) we tell
// the heddle-host of THIS chain: "/heddle/vst-down" [who, chainPrefix] auto.
// The host closes straight away when auto=1 (editor "AUTO-CLOSE HOST"
// checkbox) or asks its user on the console (30 s, timeout = stay open).
// chainPrefix scopes the message: the host ignores byes for another
// chain's prefix, so several chains (each with its own host) never close
// each other. Best-effort fire-and-forget UDP; never blocks meaningfully.
static void sendVstDownOsc(const char* who, const std::string& chainPrefix,
                           int oscPort, bool autoClose) {
    heddle::OscMsg m = heddle::OscMsg::make("/heddle/vst-down");
    m.typeTags = {'s', 's', 'i'};   // oscEncode iterates typeTags -- set them!
    m.strs.push_back(who);
    m.strs.push_back(chainPrefix);
    m.ints.push_back(autoClose ? 1 : 0);
    if (oscPort <= 0) return;   // 0.1.17: host port unpublished -> no byes
    heddle::OscUdp u;
    std::string err;
    if (!u.bind("127.0.0.1", 0, &err)) return;          // ephemeral source port
    if (u.openOut("127.0.0.1", oscPort, &err))
        u.sendRaw(heddle::oscEncode(m));
    u.close();
}

// ---- 00041: runtime DAW MIDI feed ------------------------------------------
// Forward one DAW note event to the chain's heddle-host as a CHAIN-LEVEL
// broadcast command (/chain/note | /chain/notoff); the host injects it into
// every enabled slot. v1 rationale: the rack carries no slot ids (the chain
// json lives host-side), and the broadcast form is exactly right for the
// optimization-use-case chain (one synth slot; FX slots ignore note events).
// Best-effort fire-and-forget UDP, same pattern as sendVstDownOsc -- notes
// are discrete events (sparse), never a per-sample path.
static void sendNoteOsc(int oscPort, const char* cmd, int key, int vel) {
    if (oscPort <= 0) return;   // host port unpublished -> nowhere to feed
    heddle::OscMsg m = heddle::OscMsg::make(cmd);
    m.typeTags = {'i', 'i'};
    m.ints.push_back(key);
    m.ints.push_back(vel);
    heddle::OscUdp u;
    std::string err;
    if (!u.bind("127.0.0.1", 0, &err)) return;
    if (u.openOut("127.0.0.1", oscPort, &err))
        u.sendRaw(heddle::oscEncode(m));
    u.close();
}

// (0.1.16f had a registry handoff here -- HKCU\Software\Heddle\HostLink --
// so the control plugin could bye the chain's host; removed per user spec
// 2026-12-09: ONLY the bridge sends vst-down byes now, and it already knows
// its own host's prefix/port/auto. The control plugin may be restarted
// freely and stays silent.)

static const int kHostChannels = 2;  // ring + host-chain channel count

// Launcher defaults. The OSC port matches the host's own default (9001), so a
// freshly-saved config always starts with a reachable control port. (The host
// ABORTS startup if the OSC port is already taken -- see setupOsc() in
// host_main.cpp.) Sample rate is pre-filled from the DAW's actual rate captured
// in prepareToPlay, because the rings are created by the host at the CONFIG's
// rate, so a mismatch is a real audio-rate disagreement the user should see.
static const int    kDefaultSampleRate = 48000;
static const int    kDefaultOscPort    = 9001;
// 0.1.32 (task 00029): the legacy kAppName/kSettingsFileName/
// kDefaultConfigDir constants are GONE -- settings, logs and chain configs
// resolve through heddle::paths (single home, %USERPROFILE%\Heddle).
// Warning dialogs are titled "HeddleInstrument" (the real plugin name since the
// 0.1.16 rename).

// The host exe name, per platform.
#if JUCE_WINDOWS
static const char* kHostExeName = "heddle-host.exe";
#else
static const char* kHostExeName = "heddle-host";
#endif

// Is a heddle-host running right now? Windows: Toolhelp snapshot matched
// against the real process image name (kHostExeName — note the ".exe":
// pe.szExeFile on Windows is the image name WITH the extension, so matching
// the extension-less name would never fire and stop-host would report
// "No running heddle-host found." while a zombie kept holding the rings).
// POSIX: pgrep -x (exact name; best effort).
// 0.1.17: read one entry of the registry host table (the host publishes
// "<port>,<pid>" under its ring prefix at startup, removes it on clean
// exit). Returns false when there is no entry.
static bool registryHostEntry(const std::string& prefix, int& port, long& pid,
                              std::string* name = nullptr) {
#if JUCE_WINDOWS
    HKEY k = nullptr;
    if (::RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Heddle\\Hosts", 0,
                        KEY_READ, &k) != ERROR_SUCCESS)
        return false;
    const std::wstring vname(prefix.begin(), prefix.end());
    wchar_t buf[256] = {};   // 0.1.19: values carry "<port>,<pid>,<name>"
    DWORD cb = sizeof(buf) - 2, type = 0;
    const bool have = ::RegQueryValueExW(k, vname.c_str(), nullptr, &type,
                                         reinterpret_cast<BYTE*>(buf), &cb) == ERROR_SUCCESS;
    ::RegCloseKey(k);
    if (!have) return false;
    const std::wstring data(buf);
    const size_t comma = data.find(L',');
    const size_t comma2 = (comma == std::wstring::npos)
                              ? std::wstring::npos
                              : data.find(L',', comma + 1);
    port = 0; pid = 0;
    if (name) name->clear();
    for (size_t i = 0; comma != std::wstring::npos && i < comma; ++i)
        if (data[i] >= L'0' && data[i] <= L'9')
            port = port * 10 + (int)(data[i] - L'0');
    if (comma != std::wstring::npos) {
        // 0.1.19: the pid lives BETWEEN the first two commas -- a trailing
        // name field may contain digits and must not corrupt it.
        const size_t pEnd = (comma2 == std::wstring::npos) ? data.size() : comma2;
        for (size_t i = comma + 1; i < pEnd; ++i)
            if (data[i] >= L'0' && data[i] <= L'9')
                pid = pid * 10 + (long)(data[i] - L'0');
    }
    if (name && comma2 != std::wstring::npos) {
        const std::wstring rest = data.substr(comma2 + 1);
        char mb[256] = {};
        const int nw = ::WideCharToMultiByte(CP_UTF8, 0, rest.c_str(),
                                             (int)rest.size(), mb, 254,
                                             nullptr, nullptr);
        if (nw > 0) { mb[nw] = 0; *name = mb; }
    }
    return true;
#else
    (void)prefix; (void)port; (void)pid; (void)name;
    return false;   // POSIX: no registry table
#endif
}

// 0.1.17: drop a stale table entry (a crashed host never removed it).
static void removeRegistryEntry(const std::string& prefix) {
#if JUCE_WINDOWS
    HKEY k = nullptr;
    if (::RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Heddle\\Hosts", 0,
                        KEY_WRITE, &k) == ERROR_SUCCESS) {
        const std::wstring vname(prefix.begin(), prefix.end());
        ::RegDeleteValueW(k, vname.c_str());
        ::RegCloseKey(k);
    }
#else
    (void)prefix;
#endif
}

// 0.1.17: is the host for this ring prefix still alive? Missing entry =
// dead; present entry is validated by pid (a crashed host leaves a stale
// entry -- the pid check catches it).
static bool hostPrefixAlive(const std::string& prefix) {
#if JUCE_WINDOWS
    int port = 0; long pid = 0;
    if (!registryHostEntry(prefix, port, pid)) return false;
    if (pid <= 0) return true;   // no pid recorded: trust the entry
    const HANDLE h = ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE,
                                   (DWORD)pid);
    if (h == nullptr) return false;
    // 0.1.23: pid-reuse guard (same as control's regPidAlive) -- a recycled
    // pid must not make a stale entry look alive.
    wchar_t img[520] = {};
    DWORD n = 519;
    bool ok = false;
    if (::QueryFullProcessImageNameW(h, 0, img, &n) != 0) {
        const std::wstring w(img);
        const size_t slash = w.find_last_of(L"\\/");
        const std::wstring base =
            (slash == std::wstring::npos) ? w : w.substr(slash + 1);
        ok = (_wcsicmp(base.c_str(), L"heddle-host.exe") == 0);
    }
    ::CloseHandle(h);
    return ok;
#else
    (void)prefix;
    return false;
#endif
}

// ---- 0.1.17: chain-host launcher (shared by the editor's "Start host"
// button and the processor's AUTO-START path) --------------------------------
// Fresh per-launch ring prefix + per-instance config file + hidden spawn with
// --osc-port 0; the host publishes its REAL bound port in the registry host
// table (HKCU\Software\Heddle\Hosts, value = prefix, data = "<port>,<pid>")
// and we handshake for it. Multiple racks therefore each get their OWN host
// with a guaranteed-unique port (no SO_REUSEADDR scan races).
struct LaunchResult {
    bool ok = false;          // the host process was launched
    std::string prefix;       // fresh ring prefix for this launch
    int port = 0;             // host's real port (0 = unpublished in time)
    std::string cfgPath;      // per-instance config file written
    std::string err;          // reason when !ok
};

// 0.1.40: launch artifacts piled up forever -- every Start/auto-start wrote
// a chain-heddle.<random>.json and nothing deleted them (field report: "the
// old hash name is still preserved"). The host consumes the config ONCE at
// startup (host_main parseFile) and never re-reads it, so stale artifacts are
// always safe to delete. Sweep the dir after a confirmed spawn: keep the
// current file; delete launcher artifacts older than 2 minutes (the grace
// window protects a concurrent launch's config it may not have opened yet).
// Pattern is exactly 8 chars (the %08x hash) so name-keyed sidecars and user
// saves never match.
static void sweepLaunchArtifacts(const juce::File& dir,
                                 const juce::String& keepPath) {
    if (!dir.exists()) return;
    const auto files = dir.findChildFiles(
        juce::File::findFiles, false, "chain-heddle.????????.json");
    const juce::Time cutoff =
        juce::Time::getCurrentTime() - juce::RelativeTime::seconds(120);
    for (const auto& f : files) {
        if (f.getFullPathName() == keepPath) continue;
        if (f.getLastModificationTime() < cutoff) f.deleteFile();
    }
}

static LaunchResult launchChainHost(const std::string& configText,
                                    const std::string& hostExePath,
                                    const juce::String& lastConfigPath,
                                    bool waitForPort = true,
                                    const juce::String& chainName
                                        = juce::String()) {
    LaunchResult r;
    if (configText.empty()) { r.err = "empty config text"; return r; }
    if (hostExePath.empty() || !juce::File(hostExePath).existsAsFile()) {
        r.err = "heddle-host exe not found"; return r;
    }
    r.prefix = "heddle." + juce::String::formatted(
        "%08x", juce::Random::getSystemRandom().nextInt(0x7fffffff)).toStdString();

    juce::File dir;
    if (lastConfigPath.isNotEmpty()
        && juce::File(lastConfigPath).getParentDirectory().exists())
        dir = juce::File(lastConfigPath).getParentDirectory();
    else
        // 0.1.32 (task 00029): <root>\configs\host\ (was ~\Documents\Heddle;
        // the ps1 migration script copies the old chain files here).
        dir = juce::File(juce::String(heddle::paths::chainConfigsDir().c_str()));
    // 0.1.42 (task 00031 D3): one config per REGISTERED NAME -
    // <sanitized chainName>.json, OVERWRITTEN per launch (nothing
    // accumulates; resolves by the same name the registry publishes).
    // Sanitize <>:"/\|*? + control chars -> '_'; spaces kept. Empty name
    // -> the old chain-<prefix>.json fallback. The ring prefix stays
    // random per launch (shared-memory + registry identity); the FILENAME
    // is the cosmetic/resolvable part.
    juce::String cfgName;
    if (!chainName.isEmpty()) {
        juce::String sanitized;   // chain names are short; no preallocation needed
        for (int i = 0; i < chainName.length(); ++i) {
            const juce_wchar c = chainName[i];
            sanitized += (c < 32 || c == '<' || c == '>' || c == ':'
                          || c == '"' || c == '/' || c == '\\' || c == '|'
                          || c == '*' || c == '?')
                       ? juce_wchar('_') : c;
        }
        cfgName = sanitized + ".json";
    } else {
        cfgName = juce::String("chain-") + r.prefix.c_str() + ".json";
    }
    const juce::File cfgFile = dir.getChildFile(cfgName);
    if (!cfgFile.replaceWithText(
            juce::String(configText.data(), configText.size()))) {
        r.err = "could not write " + cfgFile.getFullPathName().toStdString();
        return r;
    }
    r.cfgPath = cfgFile.getFullPathName().toStdString();

    // 0.1.28: --parent-pid = OUR process (the rack runs inside the DAW), so
    // the host self-closes when the DAW is gone -- clean exit, crash or kill
    // -- covering what no plugin-side bye can (a DAW that dies without
    // destructors used to orphan every host it launched).
#if JUCE_WINDOWS
    const long parentPid = (long) ::GetCurrentProcessId();
#else
    const long parentPid = (long) ::getpid();
#endif

    const juce::String full = "\""
        + juce::File(hostExePath).getFullPathName() + "\" \""
        + cfgFile.getFullPathName() + "\" --audio ring --ring "
        + juce::String(r.prefix.c_str()) + " --osc-port 0"
        + " --parent-pid " + juce::String(parentPid);
    bool launched = false;
#if JUCE_WINDOWS
    {
        // CreateProcessW's lpCommandLine is a MUTABLE wide buffer; copy out
        // of the JUCE String (its wide form is valid while `full` lives) and
        // null-terminate explicitly.
        std::wstring wcmd(full.toWideCharPointer());
        wcmd.push_back(L'\0');
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        const BOOL ok = ::CreateProcessW(nullptr, &wcmd[0], nullptr, nullptr,
                                         FALSE, CREATE_NO_WINDOW, nullptr, nullptr,
                                         &si, &pi);
        launched = (ok != FALSE);
        if (launched) {
            ::CloseHandle(pi.hThread);
            ::CloseHandle(pi.hProcess);
        } else {
            r.err = "CreateProcessW failed (Win32 error "
                    + std::to_string((int)::GetLastError()) + ")";
        }
    }
#else
    {
        // POSIX detached spawn (best effort -- primary target is Windows).
        const std::string cmdS = full.toStdString();
        const pid_t pid = ::fork();
        if (pid == 0) {
            ::execlp("/bin/sh", "sh", "-c", cmdS.c_str(), (char*)nullptr);
            _exit(127);
        }
        launched = (pid > 0);
        if (!launched) r.err = "fork failed";
    }
#endif
    if (!launched) return r;
    r.ok = true;
    sweepLaunchArtifacts(dir, cfgFile.getFullPathName());   // 0.1.40

#if JUCE_WINDOWS
    // Registry handshake: the host writes "<port>,<pid>" under our prefix.
    // waitForPort=false (AUTO-START path) returns immediately -- the caller
    // polls non-blocking from its timer instead of freezing the shared JUCE
    // message thread.
    const std::wstring vname(r.prefix.begin(), r.prefix.end());
    for (int i = 0; waitForPort && i < 60 && r.port <= 0; ++i) {   // ~15 s max
        ::Sleep(250);
        HKEY k = nullptr;
        if (::RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Heddle\\Hosts", 0,
                            KEY_READ, &k) == ERROR_SUCCESS) {
            wchar_t buf[64] = {};
            DWORD cb = sizeof(buf) - 2, type = 0;
            if (::RegQueryValueExW(k, vname.c_str(), nullptr, &type,
                                   reinterpret_cast<BYTE*>(buf), &cb) == ERROR_SUCCESS) {
                const std::wstring data(buf);
                const size_t comma = data.find(L',');
                if (comma != std::wstring::npos) {
                    int port = 0;
                    for (size_t j = 0; j < comma; ++j)
                        if (data[j] >= L'0' && data[j] <= L'9')
                            port = port * 10 + (int)(data[j] - L'0');
                    r.port = port;
                }
            }
            ::RegCloseKey(k);
        }
    }
    if (waitForPort && r.port <= 0)
        r.err = "host launched but did not publish its port in time "
                "(rings work; lifecycle off until relaunch)";
#endif
    return r;
}

static bool heddleHostRunning() {
#if JUCE_WINDOWS
    const HANDLE snap = ::CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;
    bool found = false;
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    if (::Process32FirstW(snap, &pe)) {
        do {
            if (juce::String(pe.szExeFile).equalsIgnoreCase(kHostExeName)) {
                found = true;
                break;
            }
        } while (::Process32NextW(snap, &pe));
    }
    ::CloseHandle(snap);
    return found;
#else
    return std::system("pgrep -x heddle-host >/dev/null 2>&1") == 0;
#endif
}

class BridgeProcessor;
class BridgeEditor;  // forward decls (editor ctor takes BridgeProcessor&)
// Field-forensics logger (defined with BridgeSettings below; the processor's
// ctor/dtor banners fire before that point in translation order).
void bridgeLog(const juce::String& what);

// 0.1.26: CPU work-interval stats (core/include/heddle/cpustats.hpp). Env:
// HEDDLE_CPULOG=0 disables; HEDDLE_CPULOG_SEC sets the interval (default
// 10 s). Flushed from the 1 Hz processor tick.
namespace cprk {
struct Slots {
    heddle::CpSlot procTimer;  // 1 Hz processor tick (handshake + rings)
    heddle::CpSlot uiTick;     // 2 Hz editor tick (status + live port)
    heddle::CpSlot launch;     // launchNewHost (spawn + config write)
};
Slots S;
std::int64_t lastMs = 0;
int intervalSec = -1;
}

static void cpFlushRack() {
    using namespace cprk;
    if (intervalSec < 0) {
        intervalSec = 10;
        if (juce::SystemStats::getEnvironmentVariable("HEDDLE_CPULOG", "1") == "0")
            intervalSec = 0;
        const auto sec =
            juce::SystemStats::getEnvironmentVariable("HEDDLE_CPULOG_SEC", "");
        if (!sec.isEmpty()) intervalSec = juce::jlimit(1, 3600, sec.getIntValue());
    }
    if (intervalSec == 0) return;
    const std::int64_t now = juce::Time::getMillisecondCounter();
    if (lastMs == 0) { lastMs = now; return; }
    const double wall = double(now - lastMs) / 1000.0;
    if (wall < double(intervalSec)) return;
    lastMs = now;
    std::int64_t ns;
    std::uint32_t n;
    juce::String line = "CPU-STATS rack wall=" + juce::String(wall, 1) + "s";
    const struct { const char* name; heddle::CpSlot* s; } rows[] = {
        {"procTimer", &S.procTimer}, {"uiTick", &S.uiTick}, {"launch", &S.launch},
    };
    for (const auto& r : rows) {
        r.s->take(ns, n);
        const double msps = heddle::cpMsPerSec(ns, wall);
        if (msps > 0.0 || n > 0)
            line += " " + juce::String(r.name) + "=" + juce::String(msps, 2)
                    + "ms/s(" + juce::String(msps / 10.0, 2) + "%,n="
                    + juce::String(n) + ")";
    }
    bridgeLog(line);
}

// ---------------------------------------------------------------------------
// Launcher model: the ordered list of chain slots the user is building.
// Lives on the message thread only (the editor reads/writes it from UI
// callbacks). A slot maps 1:1 to a heddle::SlotConfig when we dump config.
struct SlotEntry {
    juce::String id;        // unique slot id (also the OSC address token)
    juce::String path;      // absolute path to the .vst3 bundle / .dll / .vst
};

// ---------------------------------------------------------------------------
// BridgeProcessor: audio ring routing + a message-thread status string the
// editor renders. No state persistence here -- the editor owns that.
class BridgeProcessor : public juce::AudioProcessor,
                        private juce::Timer {
public:
    // 00046: instrument form - OUTPUT-ONLY bus layout (no audio input):
    // DAWs list MIDI-input + audio-output plugins under instruments.
    BridgeProcessor()
        : AudioProcessor(juce::AudioProcessor::BusesProperties()
                             .withOutput("Output", juce::AudioChannelSet::stereo())),
          Timer() {
        // CRITICAL (JUCE 8.0.4): addParameter() transfers ownership of the
        // parameter to the AudioProcessor (it wraps the raw pointer in a
        // unique_ptr and the parameterTree deletes it in ~AudioProcessor).
        // Hold ONLY a raw pointer -- a second owner is a use-after-free.
        // See host/test_plugin/plugin.cpp for the full rationale.
        bypassParameter = new juce::AudioParameterBool("byp", "Bypass", false);
        addParameter(bypassParameter);

        // 1 s poll is plenty: the host's rings either exist (host is up) or
        // they appear within a second or two of the user starting the host.
        startTimerHz(1);
        // 0.1.14: instance-level run banner (the DAW may create processors
        // without opening the editor — enumeration scan included — so the
        // processor, not the editor, is the true "app start" marker).
        bridgeLog("RUN-START plugin=HeddleInstrument ver=" JucePlugin_VersionString
                  " pid=" + juce::String(bridgePid()) + " instance created");
    }

    ~BridgeProcessor() override {
        stopTimer();
        ringIn_.close();   // safe on an invalid ring (no-op)
        ringOut_.close();
        if (prepared_) sendVstDown("HeddleInstrument-dtor");   // 0.1.16f: hard teardowns
        bridgeLog("RUN-END plugin=HeddleInstrument ver=" JucePlugin_VersionString
                  " pid=" + juce::String(bridgePid()) + " instance destroyed");
    }

    static juce::AudioProcessor* createPluginFilter() {
        return new BridgeProcessor();
    }

    const juce::String getName() const override { return "HeddleInstrument"; }
    bool hasEditor() const override { return true; }
    // 00046: instrument form - the DAW routes MIDI here; processBlock relays
    // note events to the host as broadcast OSC note commands (00041 path).
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    // JUCE 8.0.4: these are pure-virtual on AudioProcessor (no defaults) --
    // must all be overridden. HeddleInstrument has no programs / no state.
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    // 0.1.17: per-instance IPC identity ("<ringPrefix>\n<port>\n"), saved
    // with the project: on reopen this instance re-attaches to the host that
    // SURVIVED the restart instead of spawning a second one.
    void getStateInformation(juce::MemoryBlock& dest) override {
        const std::string s = statePrefix_ + "\n" + std::to_string(statePort_) + "\n";
        dest = juce::MemoryBlock(s.data(), s.size());
    }
    void setStateInformation(const void* data, int sizeInBytes) override {
        if (data == nullptr || sizeInBytes <= 0) return;
        const juce::String s = juce::String::fromUTF8(
            static_cast<const char*>(data), static_cast<size_t>(sizeInBytes));
        const juce::StringArray lines = juce::StringArray::fromLines(s);
        if (lines.size() >= 2) {
            statePrefix_ = lines[0].toStdString();
            statePort_ = lines[1].getIntValue();
        }
    }

    // State / status ------------------------------------------------------
    // Read by the editor's own timer (message thread). Written here by
    // timerCallback (also message thread) -- no lock.
    juce::String getBridgeStatus() const { return status_; }
    // 0.1.22: the host's LIVE OSC port (handshake-completed; 0 until known)
    // so the editor shows the port the host actually listens on.
    int liveOscPort() const { return hostOscPort_; }
    // The DAW's current sample rate (set in prepareToPlay) so the launcher can
    // pre-fill the config's sample_rate with the session's actual rate.
    int getDaWSampleRate() const { return daWSampleRate_; }

    // Audio ----------------------------------------------------------------
    void prepareToPlay(double sampleRate, int samplesPerBlock) override {
        prepared_ = true;   // 0.1.16f: real-instance gate for the vst-down bye
        daWSampleRate_ = static_cast<int>(std::lround(sampleRate));
        // Force a fresh attach on (re)activation: if the host died since the
        // last session, close our (possibly stale) mappings so the timer
        // re-opens them.
        ringIn_.close();
        ringOut_.close();
        status_ = "waiting for heddle-host";

        const size_t need = static_cast<size_t>(samplesPerBlock) * kHostChannels;
        if (inInter_.size() < need)  inInter_.resize(need);
        if (outInter_.size() < need) outInter_.resize(need);
    }

    // 0.1.16f: adopt a chain identity (editor: settings load / Start host).
    // A changed prefix drops the current ring attachments so the next timer
    // tick re-attaches to the new chain's rings.
    void setChain(const std::string& prefix, int port, bool autoClose) {
        hostOscPort_   = port;
        autoCloseHost_ = autoClose;
        if (prefix.empty() || prefix == ringPrefix_) return;
        ringIn_.close();
        ringOut_.close();
        ringPrefix_  = prefix;
        ringInName_  = prefix + ".in";
        ringOutName_ = prefix + ".out";
    }
    const std::string& chainPrefix() const { return ringPrefix_; }
    // 0.1.17 identity + lifecycle ownership (editor Start host / checkbox).
    void setIdentity(const std::string& prefix, int port) {
        statePrefix_ = prefix; statePort_ = port;
    }
    bool hostLaunched() const { return hostLaunched_; }
    void setHostLaunched() { hostLaunched_ = true; }
    void setAutoCloseFlag(bool v) { autoCloseHost_ = v; }
    // 0.1.17 identity resolution (defined out-of-line below: needs BridgeSettings)
    void resolveIdentity();
    void launchNewHost();

    // 0.1.16f: "I'm going away" bye to this chain's host (public: the editor
    // sends its own bye from its destructor).
    void sendVstDown(const char* who) {
        sendVstDownOsc(who, ringPrefix_, hostOscPort_, autoCloseHost_);
    }

    // 0.1.31 (task 00028): ask this chain's host to open (or focus) the
    // plugin editor window of a slot -- same fire-and-forget UDP shape as
    // the vst-down bye.
    // 0.1.33 (task 00030 F1): resolve the port from the REGISTRY first (the
    // authoritative record for THIS rack's ring prefix; hostOscPort_'s
    // default 9001 was a silent black hole when never learned) and log
    // every outcome to rack.log so field reports self-diagnose.
    void sendUiRequest(const std::string& slotId) {
        int port = 0;
        long pid = 0;
        const bool fromReg = registryHostEntry(ringPrefix_, port, pid);
        if (!fromReg || port <= 0)
            port = hostOscPort_;   // fall back to the launch-time cache
        if (port <= 0) {
            bridgeLog(juce::String("ui: no host for prefix '")
                      + juce::String(ringPrefix_.c_str()) + "' (registry "
                      + (fromReg ? "miss" : "unreadable") + ", cached port "
                      + juce::String(hostOscPort_) + ") -- start the chain");
            return;
        }
        heddle::OscMsg m = heddle::OscMsg::make("/heddle/ui");
        m.typeTags = {'s', 'i'};
        m.strs.push_back(slotId);
        m.ints.push_back(1);   // open / focus
        heddle::OscUdp u;
        std::string err;
        if (!u.bind("127.0.0.1", 0, &err)) {
            bridgeLog("ui: bind failed: " + juce::String(err.c_str()));
            return;
        }
        if (u.openOut("127.0.0.1", port, &err))
            u.sendRaw(heddle::oscEncode(m));
        else
            bridgeLog("ui: send failed: " + juce::String(err.c_str()));
        u.close();
        bridgeLog(juce::String("ui: requested editor for slot '")
                  + juce::String(slotId.c_str()) + "' -> port "
                  + juce::String(port)
                  + (fromReg ? " (registry)" : " (cached)"));
    }

    void releaseResources() override {
        // 0.1.16f: bye only from a REAL instance (scans/probes never prepare).
        if (prepared_) sendVstDown("HeddleInstrument-release");
    }

    void processBlock(juce::AudioBuffer<float>& buffer,
                      juce::MidiBuffer& midiBuffer) override {
        // Dry passthrough: bypassed, or the host is not attached. Leaving the
        // buffer untouched is the safe default and matches the smoke plugin's
        // "passthrough = don't touch the buffer" contract.
        if (bypassParameter->get() || !ringIn_.valid() || !ringOut_.valid())
            return;

        // 00041: runtime DAW MIDI feed -- the DAW's note events go to the
        // chain's host as broadcast OSC note commands (the host injects them
        // into every enabled slot). Audio-thread safe: event iteration +
        // sparse UDP sends, no locks. Bypassed/disconnected (early return
        // above) -> no feed, consistent with the dry audio path.
        for (const auto meta : midiBuffer) {
            const juce::MidiMessage mm = meta.getMessage();
            if (mm.isNoteOn())
                sendNoteOsc(hostOscPort_, "/chain/note",
                            mm.getNoteNumber(), (int) mm.getVelocity());
            else if (mm.isNoteOff())
                sendNoteOsc(hostOscPort_, "/chain/notoff",
                            mm.getNoteNumber(), 0);
        }

        const int numCh  = buffer.getNumChannels();
        const int frames = buffer.getNumSamples();
        if (frames <= 0)
            return;

        // 1) 00046: instrument form has NO audio input bus - the buffer IS
        // the output. ringIn gets silence so the host's ring protocol stays
        // fed (source-slot chains ignore input audio; an FX-first chain
        // receives silence, never garbage read back from the output buffer).
        float* in = inInter_.data();
        for (int s = 0; s < frames; ++s) {
            in[2 * s]     = 0.f;
            in[2 * s + 1] = 0.f;
        }
        ringIn_.write(in, static_cast<size_t>(frames));

        // 2) ringOut -> 2-channel interleaved -> DAW block. A short read
        //    (host startup lag / host gone) zeroes the unread tail; the ring
        //    keeps the remainder for the next block (no data loss).
        const float* out = outInter_.data();
        const size_t got = ringOut_.read(outInter_.data(),
                                         static_cast<size_t>(frames));
        if (numCh >= 2) {
            float* L = buffer.getWritePointer(0);
            float* R = buffer.getWritePointer(1);
            for (int s = 0; s < frames; ++s) {
                if (s < static_cast<int>(got)) {
                    L[s] = out[2 * s];
                    R[s] = out[2 * s + 1];
                } else {
                    L[s] = 0.f;
                    R[s] = 0.f;
                }
            }
        } else {  // stereo -> mean to mono
            float* M = buffer.getWritePointer(0);
            for (int s = 0; s < frames; ++s) {
                M[s] = (s < static_cast<int>(got))
                           ? (out[2 * s] + out[2 * s + 1]) * 0.5f
                           : 0.f;
            }
        }
    }

    // Editor ---------------------------------------------------------------
    // Defined out-of-line (below BridgeEditor): `new BridgeEditor` needs the
    // complete editor type, which is only known after its definition.
    juce::AudioProcessorEditor* createEditor() override;

    // Timer ----------------------------------------------------------------
    void timerCallback() override {
        heddle::CpScope _cpProc(cprk::S.procTimer);
        cpFlushRack();
        // Stale-handle release: if both rings were attached but the host
        // process is gone, our file-mapping handles keep the Windows named
        // sections alive (a section only dies when its LAST handle closes),
        // so a fresh heddle-host would fail with "ring already exists". Drop
        // the handles so the section can be reclaimed; the lazy attach below
        // then re-opens once a live host recreates it.
        if (ringIn_.valid() && ringOut_.valid() && !heddleHostRunning()) {
            ringIn_.close();
            ringOut_.close();
        }
        // Lazy attach. 0.1.26: GATED ON HOST LIVENESS. The old unconditional
        // open() burned 2 x 100 ms of the SHARED DAW MESSAGE THREAD every
        // tick while no host existed (measured with the new CPU-STATS:
        // procTimer=217 ms/s = 21.75% of a core, in Ableton that is a
        // 200 ms freeze every second while "waiting for heddle-host").
        // The liveness check is a registry read (microseconds); the open
        // attempt now only happens when a host actually exists -- or just
        // launched and not yet published its rings (next tick retries).
        const bool hostUp = heddleHostRunning();
        if (hostUp && !ringIn_.valid()) {
            std::string err;
            ringIn_ = heddle::AudioRing::open(ringInName_.c_str(), &err, 100);
        }
        if (hostUp && !ringOut_.valid()) {
            std::string err;
            ringOut_ = heddle::AudioRing::open(ringOutName_.c_str(), &err, 100);
        }
        // 0.1.17 IDENTITY + AUTO-START (details in resolveIdentity below):
        // the first prepared tick resolves this instance's host (re-attach
        // to a survivor, fresh launch when AUTO-START is on); the grace watch
        // falls back to a fresh launch if a re-attached host dies.
        if (hsActive_) {
            // Non-blocking handshake completion (AUTO-START launches).
            int port = 0; long pid = 0; std::string hname;
            if (registryHostEntry(hsPrefix_, port, pid, &hname) && port > 0) {
                hsActive_ = false;
                statePort_ = port;
                setChain(hsPrefix_, port, autoCloseHost_);
                bridgeLog("auto-start handshake: port="
                          + juce::String(std::to_string(port).c_str())
                          + " name=" + juce::String(hname.c_str()));
            } else if (juce::Time::getMillisecondCounter() > hsDeadlineMs_) {
                hsActive_ = false;
                bridgeLog("auto-start: port unpublished after 15 s "
                          "(rings work; lifecycle off until relaunch)");
            }
        }
        if (prepared_ && !identityDone_) {
            resolveIdentity();
        } else if (reattaching_) {
            if (ringIn_.valid() && ringOut_.valid()) {
                reattaching_ = false;
            } else if (prepared_ && ++reattachTicks_ >= 10 && autoStartWanted_) {
                reattaching_ = false;
                resolveIdentity();   // host died: re-resolve (launches if on)
            }
        }
        status_ = (ringIn_.valid() && ringOut_.valid())
                      ? "connected"
                      : "waiting for heddle-host";
    }

private:
    // Owned by the AudioProcessor (see ctor comment) -- raw pointer.
    juce::AudioParameterBool* bypassParameter = nullptr;

    // Message-thread-owned; written by timerCallback, read by the editor.
    juce::String status_ = "waiting for heddle-host";

    // DAW sample rate. prepareToPlay runs on the audio thread; the editor
    // reads it on the message thread and tolerates a stale value (an int is
    // atomic-sized on every supported ABI and only moves at activation).
    int daWSampleRate_ = kDefaultSampleRate;

    // Attach state (valid()/close() are thread-agnostic here because the
    // attach happens on the message thread and the audio thread only ever
    // observes valid()==true and then uses the lock-free read/write path).
    heddle::AudioRing ringIn_;
    heddle::AudioRing ringOut_;

    // 0.1.16f per-chain identity (setChain from the editor): ring names derive
    // from the prefix so each chain's host gets its OWN rings; the port +
    // auto-close flag route the vst-down bye.
    std::string ringPrefix_  = "heddle.bridge";
    std::string ringInName_  = "heddle.bridge.in";
    std::string ringOutName_ = "heddle.bridge.out";
    int  hostOscPort_   = kDefaultOscPort;
    bool autoCloseHost_ = false;
    bool prepared_ = false;          // bye-gate: DAW scans / loader type
                                     // probes never prepare -> stay silent
    // 0.1.17 per-instance IPC identity (VST3 state, saved with the project):
    std::string statePrefix_;
    int  statePort_ = 0;
    bool identityDone_ = false;      // first prepared tick resolved identity
    bool autoStartWanted_ = false;   // snapshot of the persisted AUTO-START flag
    bool reattaching_ = false;       // re-attached to a surviving host
    int  reattachTicks_ = 0;         // grace counter before relaunch fallback
    bool hostLaunched_ = false;      // this instance owns a launched/surviving host
    // 0.1.17 non-blocking handshake (AUTO-START launches): the host publishes
    // "<port>,<pid>" under the prefix; each timer tick looks once (~15 s cap).
    bool  hsActive_ = false;
    std::string hsPrefix_;
    juce::int64 hsDeadlineMs_ = 0;

    // Audio-thread scratch (sized in prepareToPlay).
    std::vector<float> inInter_;
    std::vector<float> outInter_;
};

// ---------------------------------------------------------------------------
// Host-exe discovery. The MSI installs heddle-host.exe under
// C:\Program Files\Heddle_vX\bin\ while the plugin .vst3 goes to a separate
// (often C:\Program Files\Common Files\VST3) tree, so auto-locate scans the
// install roots AND walks up from the plugin's own module path. A user browse
// override + last-used persistence (BridgeSettings.hostExe) always wins.
static juce::File locateHostExe() {
#if JUCE_WINDOWS
    // 1) Walk up from our own module (the plugin .dll inside the .vst3
    //    bundle, or a dev build where bin/ sits a few levels up).
    {
        wchar_t buf[MAX_PATH] = {};
        const DWORD n = ::GetModuleFileNameW(::GetModuleHandleW(nullptr),
                                             buf, MAX_PATH);
        if (n > 0 && n < MAX_PATH) {
            juce::File d = juce::File(juce::String(buf, n)).getParentDirectory();
            for (int i = 0; i < 8; ++i) {
                const juce::File direct = d.getChildFile(kHostExeName);
                if (direct.existsAsFile()) return direct;
                const juce::File inBin = d.getChildFile("bin").getChildFile(kHostExeName);
                if (inBin.existsAsFile()) return inBin;
                d = d.getParentDirectory();
            }
        }
    }
    // 2) Scan Program Files (x86) for Heddle_v* install roots -> bin\.
    for (const juce::String pf :
         { "C:\\Program Files", "C:\\Program Files (x86)" }) {
        const juce::File root(pf);
        if (!root.exists()) continue;
        const juce::RangedDirectoryIterator sentinel;  // default-ctor = end sentinel
        for (auto it = juce::RangedDirectoryIterator(root, /*isRecursive*/ false,
                                                     "Heddle*",
                                                     juce::File::findDirectories);
             it != sentinel; ++it) {
            const juce::File cand = it->getFile()
                .getChildFile("bin").getChildFile(kHostExeName);
            if (cand.existsAsFile()) return cand;
        }
    }
#else
    // POSIX best-effort: current working directory. Primary target is Windows.
    const juce::File inCwd =
        juce::File::getCurrentWorkingDirectory().getChildFile(kHostExeName);
    if (inCwd.existsAsFile()) return inCwd;
#endif
    return juce::File();
}

// ---------------------------------------------------------------------------
// Field-forensics log (0.1.14): same discipline as the control plugin.
// 0.1.32 (task 00029): <root>\logs\rack.log via heddle::paths (the
// HEDDLE_LOGDIR override and the ~\HeddleBridge\debug.log default are GONE;
// per-component log names remove the collision the harness used to work
// around with HEDDLE_LOGNAME). Appended across runs; each instance writes
// RUN-START / RUN-END banners (PID + version) that split one file into runs
// — the last RUN-START before a crash line is the run that died. Every line
// is ms-epoch + wall-clock.
// ---------------------------------------------------------------------------
static juce::File bridgeLogFile() {
    return juce::File(juce::String(heddle::paths::rackLogFile().c_str()));
}

void bridgeLog(const juce::String& what) {
    try {
        const juce::File f = bridgeLogFile();
        if (f.getParentDirectory().exists() || f.getParentDirectory().createDirectory())
            f.appendText(juce::String(juce::Time::currentTimeMillis()) + "  "
                         + juce::Time::getCurrentTime().toString(true, true) + "  "
                         + what + juce::newLine);
    } catch (...) {}
}

// ---------------------------------------------------------------------------
// Editor-side launcher settings, persisted as a tiny key=value text file in
// the user's home dir (no app-data quirks, works under DAW UAC too).
struct BridgeSettings {
    juce::String hostExe;      // user override for the host exe ("" = auto)
    juce::String lastConfig;   // last config path (Save/Start reuse it)
    int sampleRate = kDefaultSampleRate;
    int oscPort = kDefaultOscPort;
    // The launcher's module list, so it survives closing the editor / the DAW.
    // Stored as base64 of the Heddle chain JSON (id + absolute path per slot)
    // — one line, so the key=value file parser needs no change. Empty = none.
    juce::String chainJson;

    // 0.1.16f: "AUTO-CLOSE HOST" editor checkbox -- the vst-down bye carries
    // auto=1 and the host closes without asking. lastRingPrefix = ring prefix
    // of the host started by the last "Start host" (per-chain isolation:
    // rings + OSC port are unique per launch so chains never cross).
    bool autoCloseHost = false;
    bool autoStartHost = false;     // 0.1.17: launch this instance's OWN host
                                    // on DAW activation (AUTO-START checkbox)
    juce::String chainName;         // 0.1.19: human-readable chain name --
                                    // published by the host in the registry
                                    // host table for HeddleControl discovery
    juce::String lastRingPrefix;

    // 0.1.12 "VST list disappears" fix: set true only when the user actually
    // changed something (added/removed/moved/renamed a slot, saved/loaded a
    // config, browsed the host exe, or started the host). The editor's
    // destructor stores ONLY when dirty.
    //
    // Why this is the fix: Ableton can keep more than one Bridge editor alive
    // (a second instance from an old project, or a pooled/pre-created one).
    // The 0.1.11-and-earlier destructor called settings_.store() UNCONDITIONALLY.
    // So a stale second instance that had loaded when the file was still empty
    // (or predates the current chain) destroyed its own empty slots_ into
    // settings.json the moment the DAW closed or tore it down — silently
    // clobbering the real editor's saved chain. The write path and the parser
    // are both clean/atomic (verified in 0.1.11); the clobber was purely the
    // unconditional dtor store from an instance that never edited anything.
    // Gating the dtor on dirty means a viewer-only instance never writes.
    mutable bool dirty_ = false;

    static juce::File file() {
        // 0.1.32 (task 00029): <root>\configs\settings_rack.json
        // (key=value CONTENTS unchanged -- only the location moved).
        return juce::File(juce::String(heddle::paths::rackSettingsFile().c_str()));
    }
    void load() {
        const juce::File f = file();
        if (!f.existsAsFile()) return;
        const juce::StringArray lines =
            juce::StringArray::fromLines(f.loadFileAsString().trim());
        for (int i = 0; i < lines.size(); ++i) {
            const juce::String& line = lines[i];
            const juce::int64 eq = line.indexOf("=");
            if (eq <= 0) continue;
            const juce::String k = line.substring(0, eq).trim();
            const juce::String v = line.substring((juce::int64)eq + 1).trim();
            if (k == "hostExe")            hostExe = v;
            else if (k == "lastConfig")    lastConfig = v;
            else if (k == "sampleRate") { int x = v.getIntValue(); if (x > 0) sampleRate = x; }
            else if (k == "oscPort")    { int x = v.getIntValue(); if (x > 0) oscPort = x; }
            else if (k == "chainJson")  chainJson = v;
            else if (k == "autoCloseHost")   autoCloseHost = (v == "1" || v.equalsIgnoreCase("true"));
            else if (k == "autoStartHost")    autoStartHost = (v == "1" || v.equalsIgnoreCase("true"));
            else if (k == "chainName")      chainName = v;
            else if (k == "lastRingPrefix")  lastRingPrefix = v;
        }
        // Field-forensics (0.1.12): record that an instance loaded the file and
        // what it read, so we can see if two instances are loading different
        // contents (the clobber signature).
        bridgeLog("load chainJsonBytes=" + juce::String(chainJson.getNumBytesAsUTF8())
                 + " hostExe=" + hostExe);
    }
    bool store() const {
        // Any editor that persists is, by definition, one the user has used —
        // mark it dirty so a later dtor re-persist is safe. (The dtor is gated
        // on dirty(), so a viewer-only instance that never reaches here keeps
        // its flag false and never overwrites the file on teardown.)
        dirty_ = true;
        juce::String out;
        out << "hostExe="    << hostExe << juce::newLine;
        out << "lastConfig=" << lastConfig << juce::newLine;
        out << "sampleRate=" << sampleRate << juce::newLine;
        out << "oscPort="    << oscPort << juce::newLine;
        out << "chainJson="  << chainJson << juce::newLine;
        out << "autoCloseHost=" << (autoCloseHost ? "1" : "0") << juce::newLine;
        out << "autoStartHost=" << (autoStartHost ? "1" : "0") << juce::newLine;
        out << "chainName="      << chainName << juce::newLine;
        if (lastRingPrefix.isNotEmpty())
            out << "lastRingPrefix=" << lastRingPrefix << juce::newLine;
        const juce::File f = file();
        if (!f.getParentDirectory().exists()) f.getParentDirectory().createDirectory();
        const bool ok = f.replaceWithText(out);
        bridgeLog("store chainJsonBytes=" + juce::String(chainJson.getNumBytesAsUTF8())
                 + " dirty=" + juce::String((int) dirty_)
                 + " ok=" + juce::String((int) ok));
        return ok;
    }
    bool dirty() const { return dirty_; }
    void setDirty(bool d) { dirty_ = d; }
};

// 0.1.17: identity resolution + AUTO-START launch (out-of-line: the settings
// struct is declared below the processor class).
inline void BridgeProcessor::resolveIdentity() {
    identityDone_ = true;
    BridgeSettings s;
    s.load();
    autoStartWanted_ = s.autoStartHost;
    int livePort = 0;
    long livePid = 0;
    std::string liveName;
    bool alive = false;
    if (!statePrefix_.empty()
        && registryHostEntry(statePrefix_, livePort, livePid, &liveName)) {
        alive = (livePid <= 0) || hostPrefixAlive(statePrefix_);
        if (!alive && livePid > 0)
            removeRegistryEntry(statePrefix_);   // crashed host: stale entry
    }
    if (alive) {
        // The host SURVIVED the restart (registry table + live pid): take it
        // over -- same rings, its CURRENT port -- not a duplicate.
        statePort_ = livePort;
        setChain(statePrefix_, livePort, s.autoCloseHost);
        hostLaunched_ = true;
        reattaching_ = true;
        reattachTicks_ = 0;
        bridgeLog("reattached to surviving host prefix="
                  + juce::String(statePrefix_.c_str())
                  + " oscPort=" + std::to_string(livePort)
                  + " name=" + juce::String(liveName.c_str()));
        return;
    }
    if (autoStartWanted_)
        launchNewHost();
}

inline void BridgeProcessor::launchNewHost() {
    heddle::CpScope _cpLaunch(cprk::S.launch);
    BridgeSettings s;
    s.load();
    if (s.chainJson.isEmpty()) {
        bridgeLog("auto-start skipped: no saved chain (chainJson empty)");
        return;
    }
    juce::MemoryOutputStream mb;
    std::string cfgText;
    if (juce::Base64::convertFromBase64(mb, s.chainJson))
        cfgText.assign(static_cast<const char*>(mb.getData()), mb.getDataSize());
    if (!cfgText.empty() && !s.chainName.isEmpty()) {
        // 0.1.19: stamp the CURRENT chain name into the persisted chain --
        // settings saved before names existed carry no "name" key, and
        // AUTO-START must still publish the name in the registry.
        heddle::ChainConfig cc;
        std::string perr;
        if (heddle::config::parse(cfgText, cc, &perr)) {
            cc.name = s.chainName.toStdString();
            cfgText = heddle::config::dump(cc);
        }
    }
    juce::String exe = s.hostExe;
    if (exe.isEmpty() || !juce::File(exe).existsAsFile())
        exe = locateHostExe().getFullPathName();
    if (exe.isEmpty()) {
        bridgeLog("auto-start skipped: heddle-host exe not found");
        return;
    }
    const LaunchResult lr = launchChainHost(cfgText, exe.toStdString(),
                                            s.lastConfig,
                                            /*waitForPort=*/false,
                                            s.chainName);
    if (!lr.ok) {
        bridgeLog("auto-start FAILED: " + juce::String(lr.err.c_str()));
        return;
    }
    hostLaunched_ = true;
    statePrefix_ = lr.prefix;
    statePort_ = 0;                     // filled by the handshake below
    setChain(lr.prefix, 0, s.autoCloseHost);
    hsActive_ = true;
    hsPrefix_ = lr.prefix;
    hsDeadlineMs_ = juce::Time::getMillisecondCounter() + 15000;
    bridgeLog("auto-start host prefix=" + juce::String(lr.prefix.c_str())
              + " (handshake pending)");
}

// Build the heddle ChainConfig from the launcher model and serialise it.
// Returns the JSON text, or an empty string + *err on validation failure
// (round-tripped through the canonical parser so the editor reports the SAME
// error the host would -- see core/src/config.cpp).
static juce::String buildConfigJson(const juce::Array<SlotEntry>& slots,
                                    int sampleRate, int oscPort,
                                    const juce::String& name,
                                    juce::String* err) {
    heddle::ChainConfig cfg;
    cfg.name = name.toStdString();   // 0.1.19: registry-discovery name
    cfg.sampleRate = sampleRate > 0 ? sampleRate : kDefaultSampleRate;
    cfg.blockSize  = 1024;
    cfg.osc.port   = oscPort;
    cfg.osc.bindHost = "127.0.0.1";
    for (const auto& s : slots) {
        heddle::SlotConfig sc;
        sc.id = s.id.toStdString();
        sc.pluginPath = s.path.toStdString();
        sc.enabled = true;
        cfg.slots.push_back(std::move(sc));
    }
    const std::string text = heddle::config::dump(cfg);
    heddle::ChainConfig check;
    std::string perr;
    if (!heddle::config::parse(text, check, &perr)) {
        if (err) *err = perr;
        return {};
    }
    return juce::String(text.c_str());
}

// Parse existing Heddle chain JSON text into the launcher model (drop/load).
static bool parseConfigText(const juce::String& text,
                            juce::Array<SlotEntry>& slots,
                            int& rate, int& port,
                            juce::String* name,
                            juce::String& err) {
    heddle::ChainConfig cfg;
    std::string perr;
    if (!heddle::config::parse(text.toStdString(), cfg, &perr)) {
        err = perr;
        return false;
    }
    if (name) *name = juce::String(cfg.name.c_str());   // 0.1.19
    slots.clear();
    for (const auto& s : cfg.slots) {
        SlotEntry e;
        e.id = juce::String(s.id.c_str());
        e.path = juce::String(s.pluginPath.c_str());
        slots.add(e);
    }
    if (cfg.sampleRate > 0) rate = cfg.sampleRate;
    if (cfg.osc.port > 0) port = cfg.osc.port;
    return true;
}

// ---------------------------------------------------------------------------
// 0.1.33 (task 00030 F1): the 0.1.31 DblClickListBox is DELETED. This
// fork's ListBox rows are internal CHILD components: a double-click is
// delivered to the Row, whose mouseDoubleClick calls the MODEL's
// listBoxItemDoubleClicked (base impl = no-op). A mouseDoubleClick override
// on the ListBox itself never fires -- the field-reported "double-click on
// a vst does nothing" was exactly this dead hook. SlotListModel carries
// the hook now.

// ListBoxModel: renders the ordered module list (chain order).
class SlotListModel : public juce::ListBoxModel {
public:
    explicit SlotListModel(juce::Array<SlotEntry>* slots) : slots_(slots) {}
    // 0.1.33 (task 00030 F1): row double-click hook. The fork's ListBox
    // rows are child components; Row::mouseDoubleClick calls THIS model's
    // listBoxItemDoubleClicked (base = no-op). The editor wires the
    // callback to sendUiRequest (open the plugin's own editor window).
    std::function<void(int)> onItemDoubleClicked;
    void listBoxItemDoubleClicked(int row, const juce::MouseEvent&) override {
        if (onItemDoubleClicked) onItemDoubleClicked(row);
    }
    int getNumRows() override {
        return slots_ ? static_cast<int>(slots_->size()) : 0;
    }
    void paintListBoxItem(int row, juce::Graphics& g, int w, int h,
                          bool selected) override {
        if (slots_ == nullptr || row < 0 || row >= static_cast<int>(slots_->size()))
            return;
        const SlotEntry& s = (*slots_)[row];
        if (selected)
            g.fillAll(juce::Colour(0xff2d4d6b));
        else if (row % 2 == 0)
            g.fillAll(juce::Colour(0xff232323));
        else
            g.fillAll(juce::Colour(0xff1c1c1c));
        g.setColour(juce::Colour(0xffd8e6f0));
        const juce::String idx = juce::String(row + 1) + ".  ";
        const juce::String name = s.id + "    " + juce::File(s.path).getFileName();
        juce::Font f(13.0f);
        g.setFont(f);
        const int idxW = f.getStringWidth(idx);
        g.drawText(idx, 8, 0, idxW + 4, h, juce::Justification::left);
        g.drawText(name, 12 + idxW, 0, w - idxW - 20, h,
                   juce::Justification::left, 1);
    }
    juce::String getNameForRow(int row) override {
        if (slots_ == nullptr || row < 0 || row >= static_cast<int>(slots_->size()))
            return {};
        return (*slots_)[row].id;
    }
private:
    juce::Array<SlotEntry>* slots_;
};

// ---------------------------------------------------------------------------
// A tiny modal rename dialog: a text field + OK/Cancel. Built as a plain
// Component added to the desktop and driven with enterModalState/runModalLoop
// (the canonical JUCE modal pattern; JUCE_MODAL_LOOPS_PERMITTED is set for
// this target because the launcher runs on the host message thread).
class RenameBox : public juce::Component {
public:
    explicit RenameBox(const juce::String& initialValue) {
        setOpaque(true);
        editor_.setText(initialValue, juce::dontSendNotification);
        editor_.setFont(juce::FontOptions(14.0f));
        editor_.setBounds(12, 34, 256, 26);
        addAndMakeVisible(editor_);

        ok_ = new juce::TextButton("OK");
        cancel_ = new juce::TextButton("Cancel");
        for (juce::TextButton* b : { ok_, cancel_ }) {
            b->setColour(juce::TextButton::buttonColourId, juce::Colour(0xff2b2f36));
            b->setColour(juce::TextButton::textColourOffId, juce::Colours::white);
            b->setColour(juce::TextButton::textColourOnId, juce::Colours::white);
            addAndMakeVisible(b);
        }
        ok_->onClick = [this] {
            result_ = editor_.getText();
            exitModalState(kOk);
        };
        cancel_->onClick = [this] { exitModalState(kCancel); };
        setSize(280, 110);
    }
    void paint(juce::Graphics& g) override {
        g.fillAll(juce::Colour(0xff242424));
        g.setColour(juce::Colours::lightgrey);
        g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
        g.drawText("Slot id", 12, 10, 256, 20, juce::Justification::left);
    }
    void resized() override {
        ok_->setBounds(72, 68, 90, 28);
        cancel_->setBounds(170, 68, 98, 28);
    }
    // Returns the new id, or an empty string on Cancel.
    static juce::String ask(const juce::String& current) {
        RenameBox box(current);
        box.addToDesktop(0);
        box.enterModalState(true);
        const int r = box.runModalLoop();
        return r == kOk ? box.result_ : juce::String();
    }
private:
    static constexpr int kOk = 1;
    static constexpr int kCancel = 0;
    juce::TextEditor editor_;
    juce::TextButton *ok_ = nullptr, *cancel_ = nullptr;
    juce::String result_;
};

// ---------------------------------------------------------------------------
// The launcher editor. FileDragAndDropTarget (drop .vst3/.vst/.dll/.so plugins
// or .json configs anywhere on the editor) + ListBox (the ordered module list)
// + sample-rate/OSC rows + host-exe row + Save config / Start host buttons.
// All state lives on the message thread.
class BridgeEditor : public juce::AudioProcessorEditor,
                     private juce::Timer,
                     public juce::FileDragAndDropTarget {
public:
    explicit BridgeEditor(BridgeProcessor& proc)
        : juce::AudioProcessorEditor(proc),
          proc_(proc),
          model_(&slots_),
          list_() {
        settings_.load();

        // 0.1.17: identity belongs to the PROCESSOR now (per-instance VST3
        // state + registry handshake, resolved on the first prepared tick).
        // The editor no longer pushes the shared settings prefix here --
        // that would cross-talk between multiple racks in one project.

        title_.setText("HeddleInstrument", juce::dontSendNotification);
        title_.setFont(juce::FontOptions(18.0f, juce::Font::bold));
        title_.setJustificationType(juce::Justification::centredLeft);
        addAndMakeVisible(title_);

        status_.setText(proc_.getBridgeStatus(), juce::dontSendNotification);
        status_.setFont(juce::FontOptions(14.0f));
        status_.setJustificationType(juce::Justification::centredLeft);
        status_.setColour(juce::Label::textColourId, juce::Colours::dodgerblue);
        addAndMakeVisible(status_);

        dropHint_.setText(
            "Drag .vst3 plugins (or a .json config) anywhere onto this window.",
            juce::dontSendNotification);
        styleDim(dropHint_);
        addAndMakeVisible(dropHint_);

        list_.setModel(&model_);
        list_.setRowHeight(26);
        list_.setColour(juce::ListBox::backgroundColourId, juce::Colour(0xff161616));
        list_.setColour(juce::ListBox::textColourId, juce::Colours::white);
        addAndMakeVisible(list_);
        // 0.1.33 (task 00030 F1): the fork routes row double-clicks to the
        // MODEL (listBoxItemDoubleClicked) -- wire the hook there. The old
        // ListBox-level override (0.1.31) was dead code: rows are child
        // components and consume the event before the ListBox sees it.
        model_.onItemDoubleClicked = [this](int row) {
            const juce::String id = model_.getNameForRow(row);
            if (id.isEmpty()) return;
            proc_.sendUiRequest(id.toStdString());
        };

        srLabel_.setText("Sample rate (Hz)", juce::dontSendNotification);
        styleDim(srLabel_);
        addAndMakeVisible(srLabel_);
        srValue_.setText(juce::String(settings_.sampleRate), juce::dontSendNotification);
        styleValue(srValue_);
        addAndMakeVisible(srValue_);

        oscLabel_.setText("OSC port", juce::dontSendNotification);
        styleDim(oscLabel_);
        addAndMakeVisible(oscLabel_);
        oscValue_.setText(juce::String(settings_.oscPort), juce::dontSendNotification);
        styleValue(oscValue_);
        addAndMakeVisible(oscValue_);

        // 0.1.19: chain name -- the host publishes it in the registry host
        // table so HeddleControl can discover and append this chain's host.
        nameLabel_.setText("Chain name", juce::dontSendNotification);
        styleDim(nameLabel_);
        addAndMakeVisible(nameLabel_);
        nameEd_.setText(settings_.chainName, juce::dontSendNotification);
        // The build-tree JUCE fork's TextEditor lacks setJustificationType /
        // setOutline / onTextStateChange -- style with what it has (same
        // applyFontToAllText lesson as the control's styleInput) and commit
        // on focus loss (idempotent: re-storing the same text is harmless).
        nameEd_.setFont(juce::FontOptions(12.5f));
        nameEd_.applyFontToAllText(juce::FontOptions(12.5f));
        nameEd_.setColour(juce::TextEditor::textColourId, juce::Colours::white);
        nameEd_.setColour(juce::TextEditor::backgroundColourId,
                          juce::Colours::transparentBlack);
        nameEd_.setColour(juce::TextEditor::outlineColourId,
                          juce::Colours::transparentBlack);
        nameEd_.onFocusLost = [this] {
            settings_.chainName = nameEd_.getText().trim();
            settings_.setDirty(true);
            persistSlots();   // re-encode chainJson so AUTO-START picks it up
        };
        addAndMakeVisible(nameEd_);

        exeLabel_.setText("heddle-host exe", juce::dontSendNotification);
        styleDim(exeLabel_);
        addAndMakeVisible(exeLabel_);
        exePath_.setEditable(false);
        exePath_.setFont(juce::FontOptions(11.0f));
        exePath_.setJustificationType(juce::Justification::centredLeft);
        addAndMakeVisible(exePath_);
        browseExe_ = makeButton("Browse...");
        browseExe_->onClick = [this] { onBrowseExe(); };
        addAndMakeVisible(browseExe_);

        // Pre-fill the sample rate from the DAW when it has already started,
        // so a freshly-saved config matches the running session.
        const int daw = proc_.getDaWSampleRate();
        if (daw >= 30000 && daw <= 200000) {
            settings_.sampleRate = daw;
            srValue_.setText(juce::String(daw), juce::dontSendNotification);
        }

        hostExe_ = settings_.hostExe;
        if (hostExe_.isEmpty()) refreshHostExe();
        updateExePathLabel();

        // Restore the module list from a previous session (before the DAW-rate
        // pre-fill below, which should win over a stale saved rate).
        restoreSlots();

        addBtn_     = makeButton("Add plugin...");
        removeBtn_  = makeButton("Remove");
        upBtn_      = makeButton("Up");
        downBtn_    = makeButton("Down");
        renameBtn_  = makeButton("Rename");
        saveBtn_    = makeButton("Save config...");
        startBtn_   = makeButton("Start host");
        stopBtn_    = makeButton("Stop host");
        autoCloseBtn_ = makeButton(autoCloseLabel());
        autoStartBtn_ = makeButton(autoStartLabel());
        addBtn_->onClick     = [this] { onAdd(); };
        removeBtn_->onClick  = [this] { onRemove(); };
        upBtn_->onClick      = [this] { onMove(-1); };
        downBtn_->onClick    = [this] { onMove(+1); };
        renameBtn_->onClick  = [this] { onRename(); };
        saveBtn_->onClick    = [this] { onSave(); };
        startBtn_->onClick   = [this] { onStart(); };
        stopBtn_->onClick    = [this] { onStop(); };
        autoCloseBtn_->onClick = [this] {
            // 0.1.16f: "AUTO-CLOSE HOST" -- the vst-down bye then carries
            // auto=1 and the host closes without asking its user.
            settings_.autoCloseHost = !settings_.autoCloseHost;
            settings_.setDirty(true);
            proc_.setAutoCloseFlag(settings_.autoCloseHost);
            autoCloseBtn_->setButtonText(autoCloseLabel());
            updateAutoCloseColour();
        };
        autoStartBtn_->onClick = [this] {
            // 0.1.17: "AUTO-START HOST" -- each prepared instance launches
            // its OWN host on DAW activation; the identity lives in the
            // plugin state, so a restart re-attaches instead of duplicating.
            // Enabling with no host owned yet starts one right away.
            settings_.autoStartHost = !settings_.autoStartHost;
            settings_.setDirty(true);
            autoStartBtn_->setButtonText(autoStartLabel());
            updateAutoStartColour();
            if (settings_.autoStartHost && !proc_.hostLaunched())
                onStart();
        };
        for (juce::TextButton* b : { addBtn_, removeBtn_, upBtn_, downBtn_,
                                     renameBtn_, saveBtn_, startBtn_, stopBtn_,
                                     autoCloseBtn_, autoStartBtn_ })
            addAndMakeVisible(b);
        startBtn_->setColour(juce::TextButton::buttonColourId,
                             juce::Colour(0xff1f6b3a));
        stopBtn_->setColour(juce::TextButton::buttonColourId,
                            juce::Colour(0xff7a2222));
        updateAutoCloseColour();
        updateAutoStartColour();

        setResizable(false, false);
        setSize(620, 546);   // 0.1.19: +36 for the CHAIN NAME row (0.1.16f: +40 AUTO-CLOSE row)
        startTimerHz(2);
        // 0.1.14: run banner (pairs with the processor's; the editor banner
        // marks when the user actually opened the window).
        bridgeLog("RUN-START plugin=HeddleInstrument ver=" JucePlugin_VersionString
                  " pid=" + juce::String(bridgePid())
                  + " editor open (DAW instance start)");
    }

    ~BridgeEditor() override {
        // 0.1.28 (user spec 2026-12-11): closing the editor window must NOT
        // close the host -- the chain keeps running and re-opening the window
        // re-attaches to it. The bye now goes ONLY from ~BridgeProcessor
        // (plugin unloaded / removed / project or Ableton closed) and from
        // the host's --parent-pid watch (DAW process gone, any way: clean
        // exit, crash or kill). 0.1.16f sent one here -- that made window
        // close kill the chain, the reported lifecycle bug.

        // 0.1.12: persist ONLY if this instance actually wrote something.
        // An unconditional store() here is what let a stale second instance
        // (empty slots_, loaded when the file was empty or before the chain
        // existed) clobber settings.json with an empty chain on teardown —
        // the "VST list disappears" bug. A viewer-only instance has dirty()==
        // false and must not touch the file.
        if (settings_.dirty())
            settings_.store();
        else {
            bridgeLog("dtor SKIP (not dirty; slots="
                     + juce::String(slots_.size()) + ")");
        }
        // 0.1.14: closing run banner (pairs with the RUN-START in the ctor).
        bridgeLog("RUN-END plugin=HeddleInstrument ver=" JucePlugin_VersionString
                  " pid=" + juce::String(bridgePid())
                  + " editor closed (clean)");
    }

    void paint(juce::Graphics& g) override {
        g.fillAll(juce::Colour(0xff1e1e1e));
        g.setColour(dragOver_ ? juce::Colour(0x6600e5ff) : juce::Colour(0xff2a2a2a));
        g.drawRect(list_.getBounds().expanded(4));
    }

    void timerCallback() override {
        heddle::CpScope _cpUi(cprk::S.uiTick);
        status_.setText(proc_.getBridgeStatus(), juce::dontSendNotification);
        // 0.1.22: show the host's LIVE port -- the handshake fills it even
        // on the AUTO-START path (the field used to lag behind and showed a
        // port the host was not actually listening on).
        const int live = proc_.liveOscPort();
        if (live > 0 && oscValue_.getText().getIntValue() != live)
            oscValue_.setText(juce::String(live), juce::dontSendNotification);
    }

    void resized() override {
        const int W = getWidth();
        const int margin = 16;
        title_.setBounds(margin, 10, W - 2 * margin, 26);
        status_.setBounds(margin, 40, W - 2 * margin, 22);
        dropHint_.setBounds(margin, 66, W - 2 * margin, 18);
        list_.setBounds(margin, 90, W - 2 * margin, 200);

        int y = 300;
        const int bh = 28;
        int bx = margin;
        addBtn_->setBounds(bx, y, 104, bh);   bx += 108;
        removeBtn_->setBounds(bx, y, 74, bh);  bx += 78;
        upBtn_->setBounds(bx, y, 48, bh);      bx += 52;
        downBtn_->setBounds(bx, y, 58, bh);    bx += 62;
        renameBtn_->setBounds(bx, y, 74, bh);  y += bh + 12;

        srLabel_.setBounds(margin, y, 120, 24);
        srValue_.setBounds(margin + 120, y, 90, 24);
        oscLabel_.setBounds(margin + 230, y, 80, 24);
        oscValue_.setBounds(margin + 310, y, 70, 24);
        y += 24 + 12;

        nameLabel_.setBounds(margin, y, 120, 24);
        nameEd_.setBounds(margin + 120, y, W - 2 * margin - 120, 24);
        y += 24 + 12;

        exeLabel_.setBounds(margin, y, 120, 24);
        exePath_.setBounds(margin + 120, y, W - 2 * margin - 120 - 90, 24);
        browseExe_->setBounds(W - margin - 80, y, 80, 24);
        y += 24 + 12;

        autoCloseBtn_->setBounds(margin, y, 240, bh);
        autoStartBtn_->setBounds(margin + 250, y, 240, bh);
        y += bh + 12;

        saveBtn_->setBounds(margin, y, 180, bh);
        stopBtn_->setBounds(W - margin - 250, y, 120, bh);
        startBtn_->setBounds(W - margin - 120, y, 120, bh);
    }

    // ---- FileDragAndDropTarget ------------------------------------------
    // JUCE drives every FileDragAndDropTarget callback from the OLE drag
    // manager with NO try/catch in between (verified in this JUCE's
    // juce_Windowing_windows.cpp FileDropTarget::DragEnter/DragOver/DragLeave/
    // Drop -> ComponentPeer::handleDragMove/handleDragDrop): enter/exit/move
    // run synchronously INSIDE the OLE COM callback, filesDropped on the
    // message thread via callAsync. An exception escaping ANY of them goes
    // straight into the OLE COM dispatch -- on most DAWs that is a fatal
    // crash (the "crash on drag-enter / on release" reports), and on others
    // it wedges the drag manager so the next drag never completes (the
    // "works twice then hangs" report). So every override is wrapped so that
    // no exception can ever leave the drop path, and every phase is
    // trace-logged to the same field-forensics debug.log so the next hang
    // self-reports exactly which phase it is stuck in (a "drop ..." line with
    // no "drop done" = the hang is inside one of the per-file handlers).
    void dragLog(const juce::String& phase) {
        bridgeLog("drag " + phase);
    }
    bool isInterestedInFileDrag(const juce::StringArray& files) override {
        try {
            for (const juce::String& f : files) {
                const juce::String ext = juce::File(f).getFileExtension().toLowerCase();
                if (isPluginPath(ext) || ext == ".json")
                    return true;
            }
            return false;
        } catch (...) {
            return false;   // never throw out of the OLE callback
        }
    }
    void fileDragEnter(const juce::StringArray& files, int, int) override {
        try {
            dragLog("enter n=" + juce::String(files.size()));
            dragOver_ = true;
            repaint();
        } catch (...) {}
    }
    void fileDragExit(const juce::StringArray&) override {
        try {
            dragLog("exit");
            dragOver_ = false;
            repaint();
        } catch (...) {}
    }
    void filesDropped(const juce::StringArray& files, int, int) override {
        try {
            dragLog("drop n=" + juce::String(files.size()));
            dragOver_ = false;
            for (int i = 0; i < files.size(); ++i) {
                const juce::File file(files[i]);
                const juce::String ext = file.getFileExtension().toLowerCase();
                dragLog("drop[" + juce::String(i) + "] "
                        + (ext == ".json" ? "json" : "vst"));
                if (ext == ".json") {
                    loadConfigFromFile(file);
                } else if (isPluginPath(ext)) {
                    addSlotFromPath(file.getFullPathName());
                }
            }
            list_.updateContent();
            repaint();
            dragLog("drop done slots=" + juce::String(slots_.size()));
        } catch (...) {
            dragOver_ = false;   // never leave the drop-highlight state stuck
        }
    }

private:
    // ---- small helpers ---------------------------------------------------
    static void styleDim(juce::Label& l) {
        l.setFont(juce::FontOptions(12.0f));
        l.setColour(juce::Label::textColourId, juce::Colours::lightgrey);
        l.setJustificationType(juce::Justification::centredLeft);
        l.setEditable(false);
    }
    static void styleValue(juce::Label& l) {
        l.setFont(juce::FontOptions(13.0f));
        l.setColour(juce::Label::textColourId, juce::Colours::white);
        l.setJustificationType(juce::Justification::centredLeft);
        l.setEditable(false);
    }
    juce::TextButton* makeButton(const juce::String& text) {
        juce::TextButton* b = new juce::TextButton(text);
        b->setColour(juce::TextButton::buttonColourId, juce::Colour(0xff2b2f36));
        b->setColour(juce::TextButton::textColourOffId, juce::Colours::white);
        b->setColour(juce::TextButton::textColourOnId, juce::Colours::white);
        return b;
    }
    static bool isPluginPath(const juce::String& ext) {
        return ext == ".vst3" || ext == ".vst" || ext == ".dll" || ext == ".so";
    }
    void showWarn(const juce::String& msg) {
        juce::AlertWindow::showMessageBox(juce::MessageBoxIconType::WarningIcon,
                                          "HeddleInstrument", msg);
    }
    int selectedRow() const { return list_.getSelectedRow(); }
    bool idInUse(const juce::String& id) const {
        for (const auto& s : slots_)
            if (s.id == id) return true;
        return false;
    }

    // ---- module-list persistence -----------------------------------------
    // The launcher's chain (slots_) is editor memory, so it used to vanish
    // every time the editor (or the DAW) closed. Persist it to settings.json
    // as base64 chain JSON and restore it on next open. Slots whose plugin
    // file no longer exists are dropped (stale path, nothing to load).
    // Append one line to the same field-forensics debug.log the load/store
    // paths use (settings file's parent dir), so a restore failure is visible
    // in the field instead of silent (the 0.1.12 bug was exactly this: a
    // silent early-return left the list empty with no trace).
    void logRestore(const juce::String& what) {
        bridgeLog("restore " + what);
    }
    void failRestore(const juce::String& what) {
        logRestore("FAIL " + what);
        status_.setText("could not restore saved module list: " + what,
                        juce::dontSendNotification);
        status_.setColour(juce::Label::textColourId, juce::Colours::red);
    }
    void restoreSlots() {
        if (settings_.chainJson.isEmpty()) return;
        // 0.1.13 fix: persistSlots() ENCODES with Base64::toBase64, which
        // produces RAW base64 (no prefix). The old code decoded with
        // MemoryBlock::fromBase64Encoding, which requires a "<bytecount>."
        // prefix and returns false for raw base64 — so EVERY restore of a
        // saved chain silently failed and the module list looked empty on
        // reopen. Decode with the matching raw-format Base64::convertFromBase64.
        juce::MemoryOutputStream mb;
        if (!juce::Base64::convertFromBase64(mb, settings_.chainJson)) {
            failRestore(juce::String("base64 decode failed (bytes=")
                        + juce::String(settings_.chainJson.getNumBytesAsUTF8()) + ")");
            return;
        }
        if (mb.getDataSize() == 0 || mb.getData() == nullptr) {
            failRestore("decoded 0 bytes");
            return;
        }
        const juce::String text =
            juce::String(reinterpret_cast<const char*>(mb.getData()), mb.getDataSize());
        if (text.trim().isEmpty()) {
            failRestore("decoded text empty");
            return;
        }
        int rate = settings_.sampleRate, port = settings_.oscPort;
        juce::String name, err;
        if (parseConfigText(text, slots_, rate, port, &name, err)) {
            // Keep every saved slot — even ones whose plugin file is missing
            // right now (the launcher is a VST3 whose install dir is versioned,
            // so an in-place upgrade makes the old paths stale; the user should
            // re-point or re-add them, and silently dropping them from the list
            // is what made the saved chain look "not to persist").
            int stale = 0;
            for (const auto& s : slots_)
                if (!juce::File(s.path).exists()) ++stale;
            if (rate > 0) { settings_.sampleRate = rate; srValue_.setText(juce::String(rate), juce::dontSendNotification); }
            if (port > 0) { settings_.oscPort = port; oscValue_.setText(juce::String(port), juce::dontSendNotification); }
            if (!name.isEmpty()) {
                settings_.chainName = name;
                nameEd_.setText(name, juce::dontSendNotification);
            }
            list_.updateContent();
            status_.setText("restored " + juce::String(slots_.size()) + " saved module(s)"
                               + (stale > 0 ? "  (" + juce::String(stale)
                                            + " plugin path(s) not found — re-point or remove)"
                                            : ""),
                            juce::dontSendNotification);
            if (stale > 0)
                status_.setColour(juce::Label::textColourId, juce::Colours::orange);
            logRestore("OK slots=" + juce::String(slots_.size())
                       + " stale=" + juce::String(stale)
                       + " decodedBytes=" + juce::String(mb.getDataSize()));
        } else {
            // parseConfigText left slots_ untouched (it only assigns on success),
            // so the list keeps whatever it had before this call.
            failRestore("config parse failed: " + err);
        }
    }
    void persistSlots() {
        juce::String err;
        const juce::String json = buildConfigJson(slots_, settings_.sampleRate,
                                                  settings_.oscPort,
                                                  settings_.chainName, &err);
        settings_.chainJson = json.isEmpty()
            ? juce::String()
            : juce::Base64::toBase64(json.toRawUTF8(), json.getNumBytesAsUTF8());
        settings_.store();
    }

    // ---- slot management -------------------------------------------------
    void addSlotFromPath(const juce::String& path) {
        const juce::File file(path);
        if (!file.exists()) return;
        for (const auto& s : slots_)
            if (s.path == file.getFullPathName()) return;  // no duplicates
        juce::String id = file.getFileNameWithoutExtension().replace(" ", "");
        if (id.isEmpty()) id = "slot";
        const juce::String base = id;
        int n = 1;
        while (idInUse(id)) { id = base + juce::String(n); ++n; }
        SlotEntry e;
        e.id = id;
        e.path = file.getFullPathName();
        slots_.add(e);
        persistSlots();
    }
    void onAdd() {
        juce::FileChooser chooser("Add a plugin", juce::File(),
                                  "*.vst3;*.vst;*.dll;*.so");
        if (!chooser.showDialog(juce::FileBrowserComponent::openMode
                                | juce::FileBrowserComponent::canSelectFiles,
                                nullptr))
            return;
        const juce::File result = chooser.getResult();
        if (result.exists()) {
            addSlotFromPath(result.getFullPathName());
            list_.updateContent();
        }
    }
    void onRemove() {
        const int r = selectedRow();
        if (r < 0) return;
        slots_.remove(r);
        list_.updateContent();
        persistSlots();
    }
    void onMove(int delta) {
        const int r = selectedRow();
        if (r < 0) return;
        const int to = r + delta;
        if (to < 0 || to >= slots_.size()) return;
        const SlotEntry e = slots_[r];
        slots_.remove(r);
        slots_.insert(to, e);
        list_.updateContent();
        persistSlots();
    }
    void onRename() {
        const int r = selectedRow();
        if (r < 0) return;
        const juce::String newId = RenameBox::ask(slots_[r].id).trim();
        if (newId.isEmpty())
            return;  // cancelled (or cleared) -- keep the old id
        if (idInUse(newId)) {
            showWarn("Slot id must be unique.");
            return;
        }
        slots_[r].id = newId;
        list_.updateContent();
        persistSlots();
    }

    // ---- config save / load ----------------------------------------------
    juce::String generateConfig(juce::String* err) {
        return buildConfigJson(slots_, settings_.sampleRate,
                               settings_.oscPort, settings_.chainName, err);
    }
    void onSave() {
        if (slots_.isEmpty()) {
            showWarn("Add at least one plugin first (drag .vst3 files onto this window).");
            return;
        }
        juce::File workDir;
        if (settings_.lastConfig.isNotEmpty()
            && juce::File(settings_.lastConfig).getParentDirectory().exists()) {
            workDir = juce::File(settings_.lastConfig).getParentDirectory();
        } else {
            // 0.1.32 (task 00029): default browse dir = <root>\configs\host\
            // (was ~\Documents\Heddle).
            workDir = juce::File(
                juce::String(heddle::paths::chainConfigsDir().c_str()));
        }
        juce::FileChooser chooser("Save Heddle chain config", workDir, "*.json");
        if (!chooser.showDialog(juce::FileBrowserComponent::saveMode
                                | juce::FileBrowserComponent::canSelectFiles
                                | juce::FileBrowserComponent::warnAboutOverwriting,
                                nullptr))
            return;
        juce::File result = chooser.getResult();
        if (result.getFileExtension() != ".json")
            result = result.withFileExtension("json");
        juce::String err;
        const juce::String text = generateConfig(&err);
        if (text.isEmpty()) { showWarn("Could not build config:\n" + err); return; }
        if (!result.replaceWithText(text)) {
            showWarn("Could not write " + result.getFullPathName());
            return;
        }
        settings_.lastConfig = result.getFullPathName();
        settings_.store();
        saveBtn_->setButtonText("Saved: " + result.getFileName());
        juce::Timer::callAfterDelay(1500, [this] {
            saveBtn_->setButtonText("Save config...");
        });
    }
    void loadConfigFromFile(const juce::File& file) {
        if (!file.existsAsFile()) return;
        juce::String name, err;
        int rate = settings_.sampleRate, port = settings_.oscPort;
        if (!parseConfigText(file.loadFileAsString(), slots_, rate, port, &name, err)) {
            showWarn("Could not parse config:\n" + err);
            return;
        }
        settings_.sampleRate = rate;
        srValue_.setText(juce::String(rate), juce::dontSendNotification);
        settings_.oscPort = port;
        oscValue_.setText(juce::String(port), juce::dontSendNotification);
        settings_.chainName = name;   // 0.1.19: file is authoritative
        nameEd_.setText(name, juce::dontSendNotification);
        settings_.lastConfig = file.getFullPathName();
        list_.updateContent();
        persistSlots();
    }

    // ---- host-exe resolution / start --------------------------------------
    void refreshHostExe() {
        if (!settings_.hostExe.isEmpty()
            && juce::File(settings_.hostExe).existsAsFile()) {
            hostExe_ = settings_.hostExe;
            return;
        }
        const juce::File found = locateHostExe();
        hostExe_ = found.existsAsFile() ? found.getFullPathName() : juce::String();
    }
    void updateExePathLabel() {
        const bool ok = hostExe_.isNotEmpty()
                        && juce::File(hostExe_).existsAsFile();
        exePath_.setText(ok ? hostExe_
                            : "(not found -- use Browse... to point at heddle-host[.exe])",
                         juce::dontSendNotification);
        exePath_.setColour(juce::Label::textColourId,
                           ok ? juce::Colours::lightgrey : juce::Colours::orange);
    }
    void onBrowseExe() {
#if JUCE_WINDOWS
        const juce::String filter = "*.exe";
#else
        const juce::String filter = "*";
#endif
        juce::FileChooser chooser("Choose the heddle-host executable",
                                  juce::File(), filter);
        if (!chooser.showDialog(juce::FileBrowserComponent::openMode
                                | juce::FileBrowserComponent::canSelectFiles,
                                nullptr))
            return;
        const juce::File result = chooser.getResult();
        if (!result.existsAsFile()) return;
        settings_.hostExe = result.getFullPathName();
        settings_.store();
        hostExe_ = settings_.hostExe;
        updateExePathLabel();
    }
    void onStart() {
        if (slots_.isEmpty()) {
            showWarn("Add at least one plugin first (drag .vst3 files onto this window).");
            return;
        }
        juce::String err;
        const juce::String text = generateConfig(&err);
        if (text.isEmpty()) { showWarn("Could not build config:\n" + err); return; }

        // Resolve the host exe (Browse override wins; else auto-locate).
        if (hostExe_.isEmpty() || !juce::File(hostExe_).existsAsFile()) {
            settings_.hostExe.clear();
            refreshHostExe();
            updateExePathLabel();
        }
        if (hostExe_.isEmpty() || !juce::File(hostExe_).existsAsFile()) {
            showWarn("heddle-host[.exe] not found.\nUse Browse... to point at the "
                     "executable (it is installed in Heddle's bin folder).");
            return;
        }

        // 0.1.17: the shared launcher -- fresh ring prefix per launch, a
        // per-instance config file (0.1.42 D3: <chainName>.json when the
        // chain is named, overwritten per launch), hidden spawn with
        // --osc-port 0, and the
        // registry handshake for the host's REAL port. Multiple racks each
        // get their OWN host with a guaranteed-unique port; the identity
        // goes into the plugin state so a restart re-attaches instead of
        // duplicating.
        const LaunchResult lr = launchChainHost(text.toStdString(),
                                                hostExe_.toStdString(),
                                                settings_.lastConfig,
                                                /*waitForPort=*/true,
                                                settings_.chainName);
        if (!lr.ok) {
            showWarn("Failed to start heddle-host:\n"
                     + juce::String(lr.err.c_str()));
            return;
        }
        proc_.setHostLaunched();
        proc_.setIdentity(lr.prefix, lr.port);
        settings_.lastRingPrefix = juce::String(lr.prefix.c_str());
        // 0.1.40: lastConfig tracks the USER's saved/loaded file -- it used to
        // be clobbered with the per-launch artifact on every Start, which is
        // why "last loaded is also not the saved one". Artifacts are swept by
        // launchChainHost instead; the browse-dir hint still works via the
        // saved file's parent.
        if (lr.port > 0) {
            settings_.oscPort = lr.port;
            oscValue_.setText(juce::String(lr.port), juce::dontSendNotification);
        }
        settings_.store();
        proc_.setChain(lr.prefix, lr.port, settings_.autoCloseHost);
        bridgeLog("start host prefix=" + juce::String(lr.prefix.c_str())
                  + " oscPort=" + std::to_string(lr.port)
                  + " autoClose=" + (settings_.autoCloseHost ? "1" : "0")
                  + (lr.port > 0 ? "" : " (port unpublished - lifecycle off)"));
        startBtn_->setEnabled(false);
        startBtn_->setButtonText("Started");
        juce::Timer::callAfterDelay(1800, [this] {
            startBtn_->setButtonText("Start host");
            startBtn_->setEnabled(true);
        });
    }

    // Stop the heddle-host we spawned (or any other heddle-host on this
    // machine — the exe name is specific to Heddle). Windows: Toolhelp
    // snapshot + TerminateProcess. POSIX: killall, best effort.
    void onStop() {
        int killed = 0;
#if JUCE_WINDOWS
        {
            const HANDLE snap = ::CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
            if (snap != INVALID_HANDLE_VALUE) {
                PROCESSENTRY32W pe{};
                pe.dwSize = sizeof(pe);
                if (::Process32FirstW(snap, &pe)) {
                    do {
                        if (juce::String(pe.szExeFile).equalsIgnoreCase(
                                kHostExeName)) {
                            HANDLE hProc =
                                ::OpenProcess(PROCESS_TERMINATE, FALSE,
                                              pe.th32ProcessID);
                            if (hProc != nullptr) {
                                ::TerminateProcess(hProc, 1);
                                ::CloseHandle(hProc);
                                ++killed;
                            }
                        }
                    } while (::Process32NextW(snap, &pe));
                }
                ::CloseHandle(snap);
            }
        }
#else
        {
            if (std::system("killall -9 heddle-host >/dev/null 2>&1") == 0)
                killed = 1;
        }
#endif
        if (killed > 0)
            showWarn("heddle-host stopped (" + juce::String(killed)
                     + " process" + (killed == 1 ? "" : "es") + ").");
        else
            showWarn("No running heddle-host found.");
    }

    // 0.1.16f: AUTO-CLOSE HOST checkbox helpers.
    juce::String autoCloseLabel() const {
        return juce::String("AUTO-CLOSE HOST: ")
             + (settings_.autoCloseHost ? "ON" : "OFF");
    }
    void updateAutoCloseColour() {
        if (autoCloseBtn_ == nullptr) return;
        autoCloseBtn_->setColour(juce::TextButton::buttonColourId,
            settings_.autoCloseHost ? juce::Colour(0xff1f6b3a)
                                    : juce::Colour(0xff3a3a3a));
    }

    // 0.1.17: AUTO-START HOST checkbox helpers.
    juce::String autoStartLabel() const {
        return juce::String("AUTO-START HOST: ")
             + (settings_.autoStartHost ? "ON" : "OFF");
    }
    void updateAutoStartColour() {
        if (autoStartBtn_ == nullptr) return;
        autoStartBtn_->setColour(juce::TextButton::buttonColourId,
            settings_.autoStartHost ? juce::Colour(0xff1f6b3a)
                                    : juce::Colour(0xff3a3a3a));
    }

    // ---- members ----------------------------------------------------------
    BridgeProcessor& proc_;
    juce::Array<SlotEntry> slots_;
    SlotListModel model_;
    juce::ListBox list_;
    BridgeSettings settings_;
    juce::String hostExe_;
    bool dragOver_ = false;

    juce::Label title_;
    juce::Label status_;
    juce::Label dropHint_;
    juce::Label srLabel_;
    juce::Label srValue_;
    juce::Label oscLabel_;
    juce::Label oscValue_;
    juce::Label nameLabel_;        // 0.1.19: chain name (registry discovery)
    juce::TextEditor nameEd_;      // 0.1.19: chain name field
    juce::Label exeLabel_;
    juce::Label exePath_;
    juce::TextButton *addBtn_ = nullptr, *removeBtn_ = nullptr, *upBtn_ = nullptr,
        *downBtn_ = nullptr, *renameBtn_ = nullptr, *saveBtn_ = nullptr,
        *startBtn_ = nullptr, *stopBtn_ = nullptr, *browseExe_ = nullptr,
        *autoCloseBtn_ = nullptr, *autoStartBtn_ = nullptr;
};

juce::AudioProcessorEditor* BridgeProcessor::createEditor() {
    return new BridgeEditor(*this);
}

}  // namespace heddle_bridge

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
    return heddle_bridge::BridgeProcessor::createPluginFilter();
}

// JucePlugin_CreateInstance is provided by the generated JuceHeader.h.
