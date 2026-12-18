// heddle-proxy (passthrough VST3) — routes one OSC surface to ANY number
// of Heddle targets (engine unbounded; the old "up to 5" was stale - see
// docs/PROXY.md "targets": [ // unbounded). Audio passes through UNCHANGED
// (this plugin adds no DSP);
// the OSC router (heddle_core's ProxyEngine) runs on a juce::Timer on the
// message thread, so the audio callback is never touched. See docs/PROXY.md.
//
// The editor exposes the full routing table:
//   * 3-state mode button: OFF / ONLY-CONTROL / FULL
//   * listen port (the port the surface / TouchOSC sends to)
//   * any number of targets (id / ip / port / enabled; the panel shows at
//     most 4 rows with an ID label on the left, then scrolls internally)
//   * any number of routes (surface addr -> target idx / slot / param; no
//     engine cap - the old "up to 64" was stale; the panel
//     shows at most 12 rows with a continuous # index on the left, then
//     scrolls), each with
//     a value mapping: arg (which float of the surface message is the value),
//     in_min / in_max (rescale to 0..1) and curve (identity/exp/invexp/scurve)
//   * DISCOVER: query a target via the Heddle OSC protocol and list its
//     slots/params; drag a line onto a route row to fill it.
//   * RECEIVED: live list of the addresses the proxy actually got from the
//     surface (the "learn" list); drag a line onto a route row to fill its
//     surface address and arg index.
//   * live counters (received / forwarded / dropped)
//
// The routing table is persisted in the plugin state (getStateInformation /
// setStateInformation) so it follows the DAW's save.
#include <mutex>   // 0.1.29: cfg_ guard
#include <atomic>  // 0.1.29: resync flag
#include <algorithm>
#include <cctype>
#include <cmath>
#include <functional>
#include <set>        // 0.1.34 (task 00032): logged reply keys
#include <string>

#if defined(WIN32) || defined(_WIN32)
// Windows only: MUST be guarded on WIN32 (the project's defined macro), NOT
// JUCE_WINDOWS — JUCE_WINDOWS is only defined inside juce_TargetPlatform.h,
// i.e. AFTER JuceHeader.h, so a #if JUCE_WINDOWS here is silently FALSE and
// this block is skipped (that bug cost one 0.1.14c build round: C2065
// PEXCEPTION_POINTERS / LONG undeclared in the crash-dump block below).
// Included before JuceHeader.h because JUCE defines WIN32_LEAN_AND_MEAN
// around its own <windows.h>; including it first keeps the full API
// (GetCurrentProcessId) available. Must stay guarded — the Linux / macOS
// host jobs have no windows.h (run 45458546552, host/ubuntu failure).
#include <windows.h>
// 0.1.14c crash-dump forensics: dbghelp.h for MiniDumpWriteDump. Global
// scope (not inside namespace heddle_proxy), before JuceHeader.h.
#include <dbghelp.h>
#pragma comment(lib, "dbghelp.lib")
#endif

#include "JuceHeader.h"
#include "heddle/proxy.hpp"
#include "heddle/proxy_engine.hpp"
#include "heddle/cpustats.hpp"
#include "heddle/paths.hpp"   // 0.1.32 (task 00029): single user-data home

namespace heddle_proxy {

// The OSC router types live in heddle (the JUCE-free core); pull them into
// this namespace so the processor/editor can name them unqualified.
using namespace heddle;
using RecentMsg = heddle::ProxyEngine::RecentMsg;  // nested type, not covered by the using-directive

// JUCE String from a std::string (String::fromUTF8 takes const char*; the
// std::string ctor is not used so the char-set is explicit).
inline juce::String jstr(const std::string& x) { return juce::String::fromUTF8(x.data()); }

// Build revision, logged on every RUN-START / RUN-END. Since 0.1.15 the
// banner version, the PE version resource and the MSI product version all
// carry the same number (0.1.14/.b/.c used to share one product version,
// so the banner was the only way to tell builds apart - kept as history).
static const char* kBuildRevision = "0.1.45";

// ---------------------------------------------------------------------------
// Field-forensics log (0.1.12): the 0.1.11 drag guard was falsified in the
// field, and this box has no Ableton / no synthetic-OS-drag repro, so the next
// test must be able to tell us the EXACT sequence around a crash. Every drag
// source event and every learn-list rebuild is appended (best-effort, guarded)
// to the field log with a millisecond + wall-clock timestamp. Cheap, and it
// survives the crash (the line is flushed per write) so we can read what the
// user was doing at drag start even if the host dies.
//
// Log location (0.1.14): defaults to ~\HeddleProxy\debug.log. The test
// harness overrides it via the HEDDLE_LOGDIR env var (inherited by the DAW
// and every plugin it loads, proxy AND bridge) so a whole test run's logs
// land in one known place: temp\run_v.X.Y.Z\logs\*.log — HEDDLE_LOGNAME
// (default "debug.log") picks the file name, so the harness can ask for
// 03d_debug.log (task 00001) while the bridge keeps its own debug.log in
// the same dir. The file is APPENDED across runs by design, so each plugin
// instance writes RUN-START / RUN-END banners (with PID + version) that
// split one file into runs — the last RUN-START before a crash line is the
// run that crashed.
// ---------------------------------------------------------------------------
static juce::File fieldLogFile() {
    // 0.1.32 (task 00029): single home -- <HEDDLE_HOME or %USERPROFILE%\Heddle>
    // \logs\control.log. HEDDLE_LOGDIR/HEDDLE_LOGNAME and the ~\HeddleProxy
    // default are GONE (user decision 2026-12-12); migrate_to_heddle_home.ps1
    // copies existing files to the new home.
    return juce::File(juce::String(heddle::paths::controlLogFile().c_str()));
}

#if JUCE_WINDOWS
// The <windows.h> include at the top of this file (deliberately BEFORE
// JuceHeader.h, see there) already brought in the SDK declaration; the extern
// keeps the call independent of that if the includes ever get reordered.
extern "C" unsigned long __stdcall GetCurrentProcessId();
static unsigned int fieldPid() { return static_cast<unsigned int>(GetCurrentProcessId()); }
#else
static unsigned int fieldPid() { return 0; }
#endif

// ---- 0.1.19: registry host discovery (named rack configs) ------------------
// The rack's host publishes "<port>,<pid>,<name>" under HKCU\Software\
// Heddle\Hosts\<ringPrefix> (name optional, may contain commas -- readers
// parse the first two fields only). Enumerate the table, keep live hosts
// (pid check). POSIX has no registry -> empty list.
struct RegHost {
    int port = 0;
    std::string name;
    std::string prefix;   // registry value name (ring prefix)
    long pid = 0;
    bool alive = false;
};

// 0.1.22: drop a registry host-table entry (sweep of dead hosts).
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

static bool regPidAlive(long pid) {
#if JUCE_WINDOWS
    if (pid <= 0) return true;   // no pid recorded: trust the entry
    const HANDLE h = ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE,
                                   (DWORD)pid);
    if (h == nullptr) return false;
    // 0.1.23: pid-reuse guard -- Windows recycles pids aggressively, so a
    // stale entry whose pid now belongs to an unrelated process passes a
    // bare OpenProcess check (phantom "live" hosts). Verify the image.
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
    (void)pid;
    return false;
#endif
}

// 0.1.22: enumerate the host table -- ALL entries, each flagged alive/dead
// (pid check), with prefix/pid/name parsed. The discover sweep deletes the
// dead ones; the fieldLog shows the full table. POSIX: no registry -> empty.
static std::vector<RegHost> enumerateHostEntries() {
    std::vector<RegHost> out;
#if JUCE_WINDOWS
    HKEY k = nullptr;
    if (::RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Heddle\\Hosts", 0,
                        KEY_READ, &k) != ERROR_SUCCESS)
        return out;
    for (DWORD i = 0;; ++i) {
        DWORD nlen = 255, vlen = 511;
        wchar_t vname[256] = {};
        wchar_t vbuf[512] = {};
        if (::RegEnumValueW(k, i, vname, &nlen, nullptr, nullptr,
                            reinterpret_cast<BYTE*>(vbuf), &vlen) != ERROR_SUCCESS)
            break;
        RegHost h;
        const std::wstring vws(vname);
        h.prefix.assign(vws.begin(), vws.end());
        const std::wstring data(vbuf);
        const size_t c1 = data.find(L',');
        if (c1 == std::wstring::npos) continue;
        const size_t c2 = data.find(L',', c1 + 1);
        for (size_t j = 0; j < c1; ++j)
            if (data[j] >= L'0' && data[j] <= L'9')
                h.port = h.port * 10 + (int)(data[j] - L'0');
        // 0.1.23: the pid lives BETWEEN the first two commas -- or, for
        // 2-field entries ("port,pid", written when the chain name is
        // empty), to the END of the string (same rule as the rack's
        // registryHostEntry). Parsing 2-field entries as pid=0 made
        // regPidAlive "trust" every one of them: immortal phantom targets
        // (the field-reported fake entries).
        const size_t pEnd = (c2 == std::wstring::npos) ? data.size() : c2;
        long pid = 0;
        for (size_t j = c1 + 1; j < pEnd; ++j)
            if (data[j] >= L'0' && data[j] <= L'9')
                pid = pid * 10 + (long)(data[j] - L'0');
        h.pid = pid;
        h.alive = (h.port > 0) && regPidAlive(pid);
        if (c2 != std::wstring::npos) {
            const std::wstring rest = data.substr(c2 + 1);
            char mb[256] = {};
            const int nw = ::WideCharToMultiByte(CP_UTF8, 0, rest.c_str(),
                                                 (int)rest.size(), mb, 254,
                                                 nullptr, nullptr);
            if (nw > 0) { mb[nw] = 0; h.name = mb; }
        }
        if (h.port > 0) out.push_back(std::move(h));
    }
    ::RegCloseKey(k);
#endif
    return out;
}

static void fieldLog(const juce::String& what);   // 0.1.26 fwd (defined below)

// 0.1.26: CPU work-interval stats (core/include/heddle/cpustats.hpp).
// Sections are named work units, not threads: the plugin shares the DAW's
// message thread, so only per-section attribution is meaningful. Env:
// HEDDLE_CPULOG=0 disables; HEDDLE_CPULOG_SEC sets the flush interval
// (default 10 s). Flushed from the 200 Hz processor tick (runs even with
// the editor closed).
namespace cpctl {
// 0.1.34 (task 00032 D2): engine counter MIRRORS for cpFlushCtl -- a free
// function, it cannot see the processor's engine_. The class-side timer
// (same thread) refreshes them every tick.
inline std::atomic<long long> fwdSeen{0}, dropSeen{0}, replySeen{0};
struct Slots {
    heddle::CpSlot timer;     // 200 Hz processor tick (whole body)
    heddle::CpSlot pump;      // engine_.pump -- OSC forwarding hot path
    heddle::CpSlot start;     // engine_.start/stop re-bind
    heddle::CpSlot readIn;    // readInputs (field -> cfg_ commit)
    heddle::CpSlot save;      // settings-file write
    heddle::CpSlot discover;  // engine_.discover probe (bounded 1.5 s)
    heddle::CpSlot uiTick;    // 4 Hz editor tick
};
Slots S;
std::int64_t lastMs = 0;
int intervalSec = -1;
// 0.1.27: OSC arrival probe state (the definitive "did the surface's
// packets reach the socket" answer for the TouchOSC-learn-silence report).
long long rxSeen = 0;          // engine received() mirror (engine resets it)
long long rawSeen = 0;         // 0.1.29: wire-level datagram mirror
std::int64_t rxLastMs = 0;     // wall clock of the last arrival
juce::String rxLastAddr;       // newest address seen
int rxFirstLogged = 0;         // FIRST-arrival log fires once per process
}

static void cpFlushCtl() {
    using namespace cpctl;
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
    juce::String line = "CPU-STATS ctl wall=" + juce::String(wall, 1) + "s";
    const struct { const char* name; heddle::CpSlot* s; } rows[] = {
        {"timer", &S.timer}, {"pump", &S.pump}, {"start", &S.start},
        {"readInputs", &S.readIn}, {"save", &S.save},
        {"discover", &S.discover}, {"uiTick", &S.uiTick},
    };
    for (const auto& r : rows) {
        r.s->take(ns, n);
        const double msps = heddle::cpMsPerSec(ns, wall);
        if (msps > 0.0 || n > 0)
            line += " " + juce::String(r.name) + "=" + juce::String(msps, 2)
                    + "ms/s(" + juce::String(msps / 10.0, 2) + "%,n="
                    + juce::String(n) + ")";
    }
    // 0.1.27: OSC arrival stats on the same line -- "oscRecv=N last=/addr
    // ageMs=X" or the flat silence statement.
    if (cpctl::rxLastMs != 0) {
        line += " oscRecv=" + juce::String(cpctl::rxSeen)
                + " last=" + cpctl::rxLastAddr
                + " ageMs=" + juce::String(juce::Time::getMillisecondCounter()
                                           - cpctl::rxLastMs)
                + " raw=" + juce::String(cpctl::rawSeen);
    } else {
        line += " oscRecv=0 raw=" + juce::String(cpctl::rawSeen)
                + " (NO OSC ever received on the listen socket)";
    }
    // 0.1.34 (task 00032 D2): forwarding counters + reply visibility --
    // "fwd= drop= reply=" tells at a glance whether mapped sets left and
    // whether targets answered (answers are logged as "osc reply: ..." lines).
    line += " fwd=" + juce::String(cpctl::fwdSeen.load())
            + " drop=" + juce::String(cpctl::dropSeen.load())
            + " reply=" + juce::String(cpctl::replySeen.load());
    fieldLog(line);
}

static void fieldLog(const juce::String& what) {
    try {
        const juce::File f = fieldLogFile();
        if (f.getParentDirectory().exists() || f.getParentDirectory().createDirectory())
            f.appendText(juce::String(juce::Time::currentTimeMillis()) + "  "
                         + juce::Time::getCurrentTime().toString(true, true) + "  "
                         + what + juce::newLine);
    } catch (...) {}
}

// ===========================================================================
// Crash-dump forensics (0.1.14c, 2026-11-24).
//
// The 0.1.14b "learn-list freeze" fix was FALSIFIED by the field log
// (doc_9aeedae, 4 runs, 22:05-23:21): every drag now dies MID-drag,
// button still down (last line buttonDown=1 dragSrc=1), 0.13-0.72 s
// after DRAG-OP-START — including DISCOVERED drags (run 2: discRows=517,
// empty learn list). That rules out the learn-list refresh (frozen by the
// guard in that very log) as the cause, and the crash moved from release
// (doc_75129f6c) to mid-drag. No further guessing: this build writes a
// Windows minidump on the fatal exception (SEH vector handler ->
// MiniDumpWriteDump) into the HeddleProxy log dir, so the next crash
// yields the exact faulting stack. Symbolicated with the PDB next to the
// built HeddleProxy.vst3 in this repo's build tree. (dbghelp.h is included
// at the top of this file, see there.)
// ===========================================================================
#if JUCE_WINDOWS
static juce::File crashDumpFile() {
    // 0.1.32 (task 00029): dumps live in <root>\dumps (not "next to the log").
    juce::File dir(juce::String(heddle::paths::dumpsDir().c_str()));
    return dir.getChildFile(
        "crash-" + juce::String(fieldPid()) + "-"
        + juce::String(juce::Time::currentTimeMillis()) + ".dmp");
}

static LONG __stdcall crashDumpSehHandler(PEXCEPTION_POINTERS info) {
    if (info == nullptr) return EXCEPTION_CONTINUE_SEARCH;
    const DWORD c = info->ExceptionRecord->ExceptionCode;
    // Fatal codes that reach a top-level handler: the process is about to
    // die no matter what; writing the dump here is safe.
    if (c != 0xC0000005 && c != 0xC000001D && c != 0xC0000409 &&
        c != 0x80000003 && c != 0x40010006)
        return EXCEPTION_CONTINUE_SEARCH;
    try {
        const juce::File d = crashDumpFile();
        if (d.getParentDirectory().exists() || d.getParentDirectory().createDirectory()) {
            // FIX 2026-12-09: getFileName() is the BASENAME - a relative
            // CreateFileW landed the dump in the process CWD while the log
            // printed the intended full path. Use the full path.
            HANDLE h = CreateFileW(
                d.getFullPathName().toWideCharPointer(), FILE_WRITE_DATA,
                FILE_SHARE_READ, nullptr, CREATE_ALWAYS,
                FILE_ATTRIBUTE_NORMAL, nullptr);
            if (h != INVALID_HANDLE_VALUE) {
                // Layout (minidumpapiset.h): {ThreadId, ExceptionPointers,
                // ClientPointers} — the pointers struct is `info` itself.
                MINIDUMP_EXCEPTION_INFORMATION mi{
                    static_cast<DWORD>(GetCurrentThreadId()), info, FALSE};
                BOOL ok = MiniDumpWriteDump(
                    GetCurrentProcess(), fieldPid(), h, MiniDumpNormal,
                    &mi, nullptr, nullptr);
                CloseHandle(h);
                // toHexString is int64-based, so 0xC0000409 (> INT_MAX)
                // survives (the (int) ctor would render it negative).
                fieldLog("CRASH-DUMP code=0x" +
                         juce::String::toHexString(static_cast<juce::int64>(c)) +
                         (ok ? " written " : " FAILED ") + d.getFullPathName());
            }
        }
    } catch (...) {}
    return EXCEPTION_CONTINUE_SEARCH;
}

static void installCrashDumpHandlers() {
    static bool done = false;
    if (done) return;
    done = true;
    fieldLog("CRASH-DUMP-ARMED (SEH vector handler) dump dir=" +
             crashDumpFile().getParentDirectory().getFullPathName());
    AddVectoredExceptionHandler(1, crashDumpSehHandler);  // highest priority
}
#else
static void installCrashDumpHandlers() {}
#endif

// Forward decl: the editor is defined after the processor (createEditor()
// returns a new one).
class ProxyEditor;

// ===========================================================================
// Processor
// ===========================================================================
class ProxyEditor;

class ProxyProcessor : public juce::AudioProcessor,
                       public juce::Timer {
public:
    ProxyProcessor()
        : AudioProcessor(BusesProperties()
                             .withInput("Input", juce::AudioChannelSet::stereo())
                             .withOutput("Output", juce::AudioChannelSet::stereo())) {
        // Default (no state) config: listen on 9100 on ALL interfaces (a
        // TouchOSC surface usually sits on the LAN, not loopback),
        // only-control, empty table. The engine is started lazily from the
        // message thread (see timerCallback) so a throwaway instance created
        // during VST3 factory enumeration never binds a socket or touches
        // the audio thread.
        // 0.1.24/0.1.25: file-based settings keyed by the per-project
        // CONFIG SLOT. Order: defaults < slot file < preconfig env (loader
        // tests). VST3 state still wins where a host provides it
        // (setStateInformation -> resyncFromState -> re-save).
        resetDefaults();
        slotParam_ = new juce::AudioParameterInt(
            juce::ParameterID("heddle.ctl.slot", 1), "Config Slot", 0, 99, 0);
        addParameter(slotParam_);
        {
            const auto es = juce::SystemStats::getEnvironmentVariable(
                "HEDDLE_CONTROL_SLOT", "");
            if (!es.isEmpty()) {
                const int s = juce::jlimit(0, 99, es.getIntValue());
                // setValueNotifyingHost takes the NORMALISED (0..1) value --
                // passing the raw number clamps to 1.0 -> raw max (field
                // test: env slot 3 became "slot -> 99").
                slotParam_->setValueNotifyingHost(
                    slotParam_->convertTo0to1((float) s));
                slotLoaded_ = s;
            }
        }
        loadSettingsFile(slotLoaded_, false);
        // Loader preconfig (heddle_loader.exe): JUCE's VST3 host wrapper
        // swallows setStateInformation, so the loader injects its JSON via
        // this env var instead (see loader.cpp preJson). Never set in a DAW.
        {
            const auto pre = juce::SystemStats::getEnvironmentVariable(
                "HEDDLE_RACK_PRECONFIG", "");
            if (!pre.isEmpty()) {
                std::string perr;
                ProxyConfig next;
                if (proxy::parse(pre.toStdString(), next, &perr)) {
                    cfg_ = std::move(next);
                    fieldLog(juce::String("DBG-PRECONFIG applied from env -> ") +
                             juce::String(cfg_.listenHost.c_str()) + ":" +
                             juce::String(cfg_.listenPort));
                } else {
                    fieldLog("DBG-PRECONFIG parse FAILED: " +
                             juce::String(perr.c_str()));
                }
            }
        }
        // 0.1.33 (task 00030 F2): startup repopulate pass (the bounded
        // +3 s/+8 s retries live in timerCallback -- the rack's host
        // publishes ~1 s after this constructor runs, so this pass alone
        // usually sees only stale entries).
        repopulateNamedTargets("startup");
        startTimerHz(200);  // pump OSC ~5ms (non-blocking) on the msg thread
        installCrashDumpHandlers();  // 0.1.14c: minidump on fatal exception
        // 0.1.14: instance-level run banner (the DAW may create processors
        // without opening the editor — enumeration scan included — so the
        // processor, not the editor, is the true "app start" marker).
        fieldLog("RUN-START plugin=HeddleControl ver=" JucePlugin_VersionString " bld="
                 + juce::String(kBuildRevision) + " pid=" + juce::String(fieldPid())
                 + " instance created");
    }

    ~ProxyProcessor() override {
        stopTimer();
        engine_.stop();
        fieldLog("RUN-END plugin=HeddleControl ver=" JucePlugin_VersionString " bld="
                 + juce::String(kBuildRevision) + " pid=" + juce::String(fieldPid())
                 + " instance destroyed");
    }

    static juce::AudioProcessor* createPluginFilter() { return new ProxyProcessor(); }

    const juce::String getName() const override { return "HeddleControl"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    // ------------------------------------------------------------------
    // Audio: pure passthrough. The router lives on the message thread; this
    // callback must stay free of any engine access.
    // ------------------------------------------------------------------
    void prepareToPlay(double, int) override {}
    void releaseResources() override {}
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override {
        // Nothing: input == output, unchanged.
    }

    bool hasEditor() const override { return true; }
    // Defined out-of-line (after ProxyEditor is complete) — the editor class
    // is only forward-declared at this point.
    juce::AudioProcessorEditor* createEditor() override;

    // ------------------------------------------------------------------
    // Message-thread OSC pump. Starts the engine on the first tick (after the
    // MessageManager is up and state has been applied), then drains.
    // ------------------------------------------------------------------
    void timerCallback() override {
        heddle::CpScope _cpTimer(cpctl::S.timer);
        // 0.1.25: poll the CONFIG SLOT parameter (host restore or editor
        // field) -- an int compare per 5 ms tick, switches tables on change.
        if (slotParam_ != nullptr) {
            const int want = juce::jlimit(0, 99,
                                          (int) std::lround(slotParam_->get()));
            if (want != slotLoaded_) switchSlot(want);
        }
        // 0.1.33 (task 00030 F2): bounded repopulate retries -- the rack's
        // host publishes to the registry ~1 s AFTER this plugin loads, so
        // the startup pass usually sees only stale entries. Exactly two
        // more one-shot passes at +3 s / +8 s (NOT a polling loop); stops
        // as soon as one pass repopulates something.
        if (!repopDone_ && repopRetriesLeft_ > 0) {
            const int64_t nowMs = juce::Time::getMillisecondCounter();
            if (nextRepopMs_ == 0)
                nextRepopMs_ = nowMs + (repopRetriesLeft_ == 2 ? 3000 : 8000);
            else if (nowMs >= nextRepopMs_) {
                --repopRetriesLeft_;
                nextRepopMs_ = 0;
                if (repopulateNamedTargets("retry") > 0) {
                    repopDone_ = true;
                    commitConfig("repopulated targets");
                }
            }
        }
        if (!engine_.running())
            ensureStarted();
        {
            heddle::CpScope _cpPump(cpctl::S.pump);
            engine_.pump();
        }
        // 0.1.34 (task 00032 D2): mirror the engine counters for cpFlushCtl
        // (200 Hz; same thread -- the engine counters are owner-thread plain).
        cpctl::fwdSeen   = engine_.forwarded();
        cpctl::dropSeen  = engine_.dropped();
        cpctl::replySeen = engine_.replies();
        // 0.1.34 (task 00032 D3): log target replies to forwarded sets, each
        // unique addr+text once ("error: param not found" from the host used
        // to vanish into the never-read output socket).
        for (const auto& rep : engine_.recentReplies()) {
            const std::string key = rep.addr + " " + rep.text;
            if (!loggedReplies_.insert(key).second) continue;
            fieldLog("osc reply: " + juce::String(rep.addr.c_str())
                     + (rep.text.empty() ? juce::String()
                                         : " \"" + juce::String(rep.text.c_str()) + "\""));
        }
        // 0.1.27: OSC arrival probe. Field report 2026-12-11: TouchOSC on
        // the same machine, destination 127.0.0.1:9100, engine listening --
        // yet ZERO learn rows. The probe makes arrival (or silence) visible:
        // FIRST arrival logs immediately; count/last-addr/age ride every
        // CPU-STATS line. received() is per engine lifetime (start() zeroes
        // it), so a shrink just re-syncs the mirror.
        {
            cpctl::rawSeen = engine_.rawReceived();   // 0.1.29: wire truth
            const long long rx = engine_.received();
            if (rx != cpctl::rxSeen) {
                const bool grew = rx > cpctl::rxSeen;
                cpctl::rxSeen = rx;
                if (grew) {
                    cpctl::rxLastMs = juce::Time::getMillisecondCounter();
                    const auto& rec = engine_.recent();
                    cpctl::rxLastAddr = rec.empty() ? juce::String()
                                                    : jstr(rec.front().addr);
                    if (cpctl::rxFirstLogged == 0) {
                        cpctl::rxFirstLogged = 1;
                        fieldLog("osc-recv FIRST: " + cpctl::rxLastAddr
                                 + " (total=" + juce::String(rx) + ")");
                    }
                }
            }
        }
        cpFlushCtl();
    }

    void ensureStarted() {
        if (engine_.running()) return;
        // Back off after a failed start: a held listen port (e.g. a second
        // Heddle instance) otherwise costs a full stop()+re-bind of the
        // socket set every 5 ms tick — that is the idle-CPU leak, and it
        // also hammers WSAStartup/socket syscalls for no reason. Retry
        // exponentially: 1 s, 2 s, 4 s, ... capped at 30 s. An explicit
        // commitConfig (APPLY button) resets the backoff and retries now.
        const int64_t now = juce::Time::getMillisecondCounter();
        if (startFailed_ && now - lastStartAttemptMs_ < startBackoffMs_)
            return;
        lastStartAttemptMs_ = now;
        std::string err;
        if (!engine_.start(cfg_, &err)) {
            startFailed_ = true;
            statusMsg_ = "start failed: " + err;
            startBackoffMs_ = juce::jmin<int64_t>(startBackoffMs_ * 2, 30000);
            fieldLog("DBG-START engine start FAILED: " + juce::String(err.c_str()));
        } else {
            startFailed_ = false;
            startBackoffMs_ = 1000;
            statusMsg_ = "running";
            fieldLog(juce::String("DBG-START engine STARTED on ") +
                     juce::String(cfg_.listenHost.c_str()) + ":" +
                     juce::String(cfg_.listenPort));
        }
    }

    // ---- 0.1.24: file-based settings (Ableton persistence workaround) ----
    // ~/HeddleControl/settings.json, mirroring the rack's proven
    // ~/HeddleBridge/settings.json pattern. Multi-instance: ONE shared
    // file, last writer wins (same semantics as the rack settings).
    void resetDefaults() {
        cfg_.listenPort = 9100;
        cfg_.listenHost = "0.0.0.0";
        cfg_.mode = "only-control";
        cfg_.targets.clear();
        cfg_.routes.clear();
    }

    // 0.1.42 (task 00031 D2): UNIFIED - every slot, 0 included, lives in
    // slot-<N>.json ("used" = the file exists -> dropdown glyph). The
    // legacy settings_control.json is a read-only slot-0 fallback in the
    // loader. (0.1.32/task 00029 moved all of these to <root>\configs\.)
    static juce::File settingsFileForSlot(int slot) {
        return juce::File(
            juce::String(heddle::paths::controlSlotFile(slot).c_str()));
    }

    void loadSettingsFile(int slot, bool resetIfMissing) {
        if (resetIfMissing) resetDefaults();
        juce::File f = settingsFileForSlot(slot);
        if (!f.existsAsFile() && slot == 0) {
            // 0.1.42 (task 00031 D2): read-only legacy fallback - the old
            // settings_control.json IS slot 0's history. Never written
            // again; the first save produces slot-0.json.
            const juce::File legacy(
                juce::String(heddle::paths::controlSettingsFile().c_str()));
            if (legacy.existsAsFile())
                f = legacy;
        }
        if (!f.existsAsFile()) {
            if (slot != 0)
                fieldLog("settings slot " + juce::String(slot)
                         + ": no file -- defaults");
            return;
        }
        ProxyConfig next;
        std::string err;
        if (!proxy::parse(f.loadFileAsString().toStdString(), next, &err)) {
            fieldLog("settings file: parse FAILED (" + juce::String(err.c_str())
                     + ") -- keeping current");
            return;
        }
        {   // 0.1.29: cfg_ under the lock (switchSlot runs off the msg thread
            // in some JUCE timer configurations; getStateInformation reads it).
            std::lock_guard<std::mutex> g(cfgMtx_);
            cfg_ = std::move(next);
        }
        fieldLog("settings slot " + juce::String(slot) + ": loaded "
                 + juce::String((int) cfg_.targets.size()) + " target(s), "
                 + juce::String((int) cfg_.routes.size()) + " route(s), listen "
                 + juce::String(cfg_.listenHost.c_str()) + ":"
                 + juce::String(cfg_.listenPort));
    }

    // 0.1.33 (task 00030 F2): same-name target auto-repopulation. A fresh
    // rack launch = new ring prefix + new port but the SAME chain name; a
    // saved target whose name matches a LIVE registry entry (pid check
    // inside enumerateHostEntries) adopts that entry's port in place.
    // Called one-shot: startup, bounded retries in timerCallback (+3 s/+8 s
    // -- the rack's host publishes ~1 s after this plugin loads), and slot
    // switches. NEVER a polling loop. Unnamed targets and targets without a
    // live namesake are untouched (manual hosts stay valid); the first live
    // match wins when several entries share a name.
    int repopulateNamedTargets(const char* why) {
        const std::vector<RegHost> hosts = enumerateHostEntries();
        int updated = 0;
        {
            std::lock_guard<std::mutex> g(cfgMtx_);
            for (auto& t : cfg_.targets) {
                if (t.name.empty()) continue;
                for (const auto& h : hosts) {
                    if (!h.alive || h.name != t.name) continue;
                    if (h.port != t.port) {
                        fieldLog(juce::String("targets: repopulated '")
                                 + juce::String(t.name.c_str()) + "' port "
                                 + juce::String(t.port) + " -> "
                                 + juce::String(h.port) + " (" + why + ")");
                        t.port = h.port;
                        ++updated;
                    }
                    break;   // first live namesake wins
                }
            }
        }
        return updated;
    }

    void storeSettingsFile() {
        heddle::CpScope _cpSave(cpctl::S.save);
        // 0.1.29: dump under the lock, write outside it.
        const juce::String body = [&]{ std::lock_guard<std::mutex> g(cfgMtx_);
                                       return jstr(proxy::dump(cfg_)); }();
        const juce::File f = settingsFileForSlot(slotLoaded_);
        f.getParentDirectory().createDirectory();
        if (!f.replaceWithText(body))
            fieldLog("settings file: SAVE FAILED (" + f.getFileName() + ")");
    }

    // 0.1.25: the host restores the slot parameter with the project (and
    // the editor's SLOT field writes it) -- poll in the 200 Hz timer and
    // switch tables: load the new slot, resync a live editor, restart the
    // engine on the new config. Edits to the OLD slot were already saved
    // on every commit, so no save happens here (and a host-driven restore
    // can never clobber the target slot's file).
    void switchSlot(int k) {
        fieldLog("slot -> " + juce::String(k));
        slotLoaded_ = k;
        loadSettingsFile(k, true);
        // 0.1.33 (task 00030 F2): a slot switch usually follows an Ableton
        // restart -- the live namesakes in the registry are the fresh hosts.
        repopulateNamedTargets("slot switch");
        applyStateToEditor();
        commitConfig("slot " + juce::String(k));
    }

    // (Re)bind with the current config. Called by the editor on APPLY / mode
    // change / discovered-route insertion.
    void commitConfig(const juce::String& label) {
        // Explicit user intent: retry immediately even mid-backoff.
        startFailed_ = false;
        startBackoffMs_ = 1000;
        lastStartAttemptMs_ = juce::Time::getMillisecondCounter();
        std::string err;
        bool startOk = false;
        ProxyConfig forEngine;
        {   // 0.1.29: snapshot cfg_ under the lock; the engine runs on the copy.
            std::lock_guard<std::mutex> g(cfgMtx_);
            forEngine = cfg_;
        }
        {
            heddle::CpScope _cpStart(cpctl::S.start);
            startOk = engine_.start(forEngine, &err);
        }
        if (!startOk) {
            startFailed_ = true;
            statusMsg_ = "start failed: " + err;
        } else {
            // 0.1.42 (task 00031 D1): the status line names the raw trap.
            statusMsg_ = label + " ("
                + (forEngine.mode == "raw" || forEngine.mode == "full"
                       ? "passthrough - routes inactive" : forEngine.mode)
                + ")";
        }
        storeSettingsFile();   // 0.1.24: every commit hits the file
    }

    ProxyConfig cfg_;
    juce::String statusMsg_ = "not started";
    ProxyEngine engine_;
    // 0.1.33 (task 00030 F2): bounded repopulate retries (see timerCallback).
    int  repopRetriesLeft_ = 2;
    int64_t nextRepopMs_ = 0;
    bool repopDone_ = false;
    // 0.1.34 (task 00032 D3): unique target replies already logged.
    std::set<std::string> loggedReplies_;

    // ensureStarted() backoff state (see ensureStarted for the contract).
    bool startFailed_ = false;
    int64_t lastStartAttemptMs_ = 0;
    int64_t startBackoffMs_ = 1000;

    // ------------------------------------------------------------------
    // State: the routing table as JSON (round-trips through proxy::dump).
    // ------------------------------------------------------------------
    // 0.1.22: the live editor (state-resync target) + out-of-line notify.
    ProxyEditor* editor_ = nullptr;
    void applyStateToEditor();
    // 0.1.29 (crash-25312 fix): cfg_ is written from the host thread
    // (setStateInformation) and the message thread (readInputs) -- guard it.
    // And the editor resync is MARSHALLED: foreign threads only raise the
    // flag; the editor's 4 Hz tick (message thread) does the widget work.
    std::mutex cfgMtx_;
    std::atomic<bool> resyncRequested_{false};

    // 0.1.25: per-project CONFIG SLOT. Ableton persisted neither the state
    // blob (field report) nor -- possibly -- anything else, but device
    // PARAMETERS are what Live always stores with a project, so the slot
    // number rides a parameter: one table per project, keyed by the number
    // the user assigns (0 = legacy settings.json). Public: the editor
    // reads/writes it.
    juce::AudioParameterInt* slotParam_ = nullptr;
    int slotLoaded_ = 0;

    void getStateInformation(juce::MemoryBlock& dest) override {
        // 0.1.29: cfg_ under the lock (the msg thread mutates it).
        const juce::String j = [&]{ std::lock_guard<std::mutex> g(cfgMtx_);
                                    return jstr(proxy::dump(cfg_)); }();
        dest.replaceAll(j.toRawUTF8(), j.getNumBytesAsUTF8());
        // 0.1.23: log what the host persisted. If Ableton never calls this
        // (or calls it with an empty cfg_), the "table resets" report is a
        // SAVE-side problem, not an editor-side one -- the DBG-STATE pair
        // (save/load) settles it from one field session.
        fieldLog("DBG-STATE getStateInformation bytes="
                 + juce::String((long) j.getNumBytesAsUTF8())
                 + " targets=" + juce::String((int) cfg_.targets.size())
                 + " routes=" + juce::String((int) cfg_.routes.size()));
    }
    void setStateInformation(const void* data, int sizeInBytes) override {
        fieldLog("DBG-STATE setStateInformation called bytes=" + juce::String(sizeInBytes));
        if (data == nullptr || sizeInBytes <= 0) return;
        const juce::String j(reinterpret_cast<const char*>(data), sizeInBytes);
        std::string err;
        ProxyConfig next;
        if (proxy::parse(j.toStdString(), next, &err)) {
            ProxyConfig snap;
            {   // 0.1.29: cfg_ write under the lock; the engine runs on a copy.
                std::lock_guard<std::mutex> g(cfgMtx_);
                cfg_ = std::move(next);
                snap = cfg_;
            }
            // 0.1.22: rebuild the live editor from the restored config --
            // 0.1.29: via the resync FLAG; the widget work happens on the
            // editor's message-thread tick (crash-25312: a foreign-thread
            // resyncFromState freed widgets under the 4 Hz tick's feet).
            applyStateToEditor();
            statusMsg_ = "state loaded";
            // Re-apply immediately (idempotent; a no-op bind if already up).
            std::string serr;
            if (!engine_.start(snap, &serr)) {
                statusMsg_ = "state loaded (start failed: " + serr + ")";
                fieldLog("DBG-STATE parse OK but engine start FAILED: " + juce::String(serr.c_str()));
            } else {
                fieldLog(juce::String("DBG-STATE parse OK, engine start OK -> ") +
                         juce::String(snap.listenHost.c_str()) + ":" +
                         juce::String(snap.listenPort));
            }
        } else {
            fieldLog("DBG-STATE parse FAILED: " + juce::String(err.c_str()));
        }
    }

private:
    // dest.replace overloads: replace(j.getData(),0,bytes) is the documented
    // MemoryBlock::replace(const void*, size_t start, size_t length) — it
    // overwrites the whole block when start=0 and length covers the old size.
};

// ===========================================================================
// Drag-and-drop payload types.
//
// The editor is a DragAndDropContainer (the whole window), and the two
// source lists — DISCOVERED PARAMS and RECEIVED — are ListBoxes, which JUCE
// turns into drag sources when the model overrides
// ListBoxModel::getDragSourceDescription (JUCE 8.0.4, juce_ListBox.cpp
// mouseDrag -> startDragging). The payload is a var with a `type` property:
//   type = "discovered"  : targetIdx, slot, param (a /chain/slot/param line)
//   type = "command"     : targetIdx, addr (a host-extension command from
//                          the /chain/commands catalog — 00040(a))
//   type = "received"    : addr, numFloats (an address the proxy got live)
//
// Drop targets are the per-cell highlight zones drawn by RouteTableZone
// (below) — the user drags ANY line onto ANY route row and sets SURFACE /
// SLOT / PARAM (and TGT / ARG) from one gesture. No double-click anywhere.
// ===========================================================================
inline juce::var dragVarDiscovered(int targetIdx, const std::string& slot,
                                   const std::string& param) {
    // OWNERSHIP: JUCE's ReferenceCountedObjectPtr is the right smart pointer
    // here — it INCREMENTS on adoption and DECREMENTS on destruction, so the
    // payload is exception-safe during construction; then var(obj.get())
    // takes exactly one JUCE reference (incReferenceCount) which the last
    // var copy releases (cleanUp -> decReferenceCount -> delete at zero).
    // NEVER wrap this payload in std::shared_ptr: its control block calls
    // `delete` directly, bypassing JUCE's refcount — the var is left holding
    // a dangling DynamicObject* and the first property read mid-drag
    // (RouteTable::isInterestedInDragSource -> isDragDescription ->
    // var::getProperty -> var::getDynamicObject -> dynamic_cast) hits
    // freed/reused heap. That was the drag crash (field dump pid 44232,
    // 0.1.16b: AV in __RTDynamicCast+0x32; chain DragImageComponent::mouseDrag
    // -> updateLocation -> isInterestedInDragSource -> var::getProperty ->
    // var::getDynamicObject). Note ~ReferenceCountedObject jasserts
    // getReferenceCount()==0 — release builds silently dangle instead.
    juce::ReferenceCountedObjectPtr<juce::DynamicObject> obj =
        new juce::DynamicObject();
    obj->setProperty("type", "discovered");
    obj->setProperty("targetIdx", targetIdx);
    obj->setProperty("slot", juce::String::fromUTF8(slot.data()));
    obj->setProperty("param", juce::String::fromUTF8(param.data()));
    return juce::var(obj.get());
}
inline juce::var dragVarReceived(const std::string& addr, int numFloats) {
    // Same ownership rule as dragVarDiscovered — ReferenceCountedObjectPtr
    // during construction, exactly one var reference afterwards, never
    // std::shared_ptr.
    juce::ReferenceCountedObjectPtr<juce::DynamicObject> obj =
        new juce::DynamicObject();
    obj->setProperty("type", "received");
    obj->setProperty("addr", juce::String::fromUTF8(addr.data()));
    obj->setProperty("numFloats", numFloats);
    return juce::var(obj.get());
}
// 00040(a): a host-extension command line from the discovery catalog
// (/morph/*, /chain/match/*). Dropping it on a route row turns the row into
// a COMMAND route: the SLOT column carries the command address, PARAM the
// optional fixed arg (ProxyRoute::cmd / ::cmdArg).
inline juce::var dragVarCommand(int targetIdx, const std::string& addr) {
    juce::ReferenceCountedObjectPtr<juce::DynamicObject> obj =
        new juce::DynamicObject();
    obj->setProperty("type", "command");
    obj->setProperty("targetIdx", targetIdx);
    obj->setProperty("addr", juce::String::fromUTF8(addr.data()));
    return juce::var(obj.get());
}
inline bool isDragDescription(const juce::var& d) {
    const juce::var t = d.getProperty("type", juce::var());
    return t.isString() && (t.toString() == "discovered" ||
                            t.toString() == "received" ||
                            t.toString() == "command");
}

// ===========================================================================
// Discovered-params list model (drag a line onto a route row)
// ===========================================================================
class DiscoveredModel : public juce::ListBoxModel {
public:
    struct Entry {
        int targetIdx = 0;
        ProxyDiscovered::Param p;
        // 00040(a): a COMMAND entry (host-extension command from the
        // /chain/commands catalog) instead of a VST param. Parallel list
        // entries — both drag onto route rows the same way.
        bool isCmd = false;
        ProxyDiscovered::Command c;
    };

    int getNumRows() override { return (int) entries_.size(); }
    int entriesSize() const { return (int) entries_.size(); }  // field-forensics
    void paintListBoxItem(int row, juce::Graphics& g, int, int height, bool selected) override {
        if (row < 0 || row >= (int) entries_.size()) return;
        const auto& e = entries_[row];
        // The ListBox RowComponent does not set a text colour before calling
        // us, so drawText would use Graphics' default (black) — invisible on
        // the dark list background. Use the palette's colours (hex inlined:
        // HeddlePalette is declared after this class in the file).
        const juce::Colour accent(0xff34c3a4);   // HeddlePalette::accent
        const juce::Colour text(0xffe9edf3);     // HeddlePalette::text
        const juce::Colour dim(0xffaeb9c8);      // HeddlePalette::textDim
        if (selected) {
            g.setColour(juce::Colour(0xff2c4a44));
            g.fillRect(0, 0, 2000, height);
        }
        if (e.isCmd) {
            // 00040(a): command line — amber bullet + the verbatim address,
            // the documented arg spec, and the description on the right.
            g.setColour(juce::Colour(0xffe0a640));   // command amber
            g.fillRect(6, (height - 8) / 2, 3, 8);   // accent bullet
            g.setColour(text);
            g.setFont(juce::FontOptions("Segoe UI", 14.4f, juce::Font::plain));
            juce::String main = e.c.addr.empty() ? juce::String()
                                 : juce::String(e.c.addr.c_str());
            if (!e.c.args.empty())
                main << "  [" << juce::String(e.c.args.c_str()) << "]";
            g.drawText(main, 16, 1, 2000, height, juce::Justification::left);
            g.setColour(dim);
            g.setFont(juce::FontOptions("Segoe UI", 13.2f, juce::Font::plain));
            g.drawText(juce::String(e.c.desc.c_str())
                           + "   (drag onto a route row)",
                       16, 1, 2000, height, juce::Justification::right);
            return;
        }
        g.setColour(accent);
        g.fillRect(6, (height - 8) / 2, 3, 8);   // accent bullet
        const juce::String path = juce::String("/chain/") + jstr(e.p.slot) + "/" +
                                  jstr(e.p.param);
        g.setColour(text);
        g.setFont(juce::FontOptions("Segoe UI", 14.4f, juce::Font::plain));
        g.drawText(path, 16, 1, 2000, height, juce::Justification::left);
        g.setColour(dim);
        g.setFont(juce::FontOptions("Segoe UI", 13.2f, juce::Font::plain));
        g.drawText("t" + juce::String(e.targetIdx) + "  #" + juce::String(e.p.paramId)
                       + "   (drag onto a route row)",
                   16, 1, 2000, height, juce::Justification::right);
    }
    // Row -> drag payload. The ListBox drags the row on mouseDrag; the
    // description carries everything the drop target needs.
    juce::var getDragSourceDescription(
        const juce::SparseSet<int>& rows) override {
        if (rows.size() <= 0) return juce::var();
        const int row = rows[0];
        if (row < 0 || row >= (int) entries_.size()) return juce::var();
        const auto& e = entries_[row];
        if (e.isCmd) {
            fieldLog("DRAG-START source=command row=" + juce::String(row)
                     + " rowsInList=" + juce::String(entries_.size())
                     + " tgt=" + juce::String(e.targetIdx)
                     + " addr=" + jstr(e.c.addr));
            return dragVarCommand(e.targetIdx, e.c.addr);
        }
        fieldLog("DRAG-START source=discovered row=" + juce::String(row)
                 + " rowsInList=" + juce::String(entries_.size())
                 + " tgt=" + juce::String(entries_[row].targetIdx)
                 + " slot=" + jstr(entries_[row].p.slot)
                 + " param=" + jstr(entries_[row].p.param));
        return dragVarDiscovered(e.targetIdx, e.p.slot, e.p.param);
    }
    // KEEP THE DRAG IMAGE A CHILD OF THE EDITOR — never let JUCE promote it to a
    // desktop (top-level) window. With the base-class default (true),
    // startDragging() calls dragImageComponent->addToDesktop(windowIgnoresMouseClicks
    // | windowIsTemporary), which spawns a brand-new semi-transparent always-on-top
    // Win32 window INSIDE the DAW process for every row drag; its creation / per-move
    // repaints / destruction during a drag are what crashes Ableton (repro: drag a row,
    // it "flies back" on a failed drop, then the process dies ~200ms later). DAWs are
    // hostile to new top-level windows appearing under their own window. Returning
    // false routes startDragging() to addChildComponent() instead: the drag image is a
    // normal child of the ProxyEditor, and in-editor hit-testing (findTarget ->
    // getComponentAt -> parent walk) still resolves RouteTable for the drop. We never
    // drag to other windows, so nothing is lost.
    bool mayDragToExternalWindows() const override { return false; }
    // JUCE 8.0.4 ListBoxModel has no begin/endUpdate; repaint() alone does NOT
    // refresh the ListBox's cached row count, so use updateContent().
    void refresh(const std::vector<Entry>& e, juce::ListBox* list) {
        list_ = list;
        entries_ = e;
        if (list != nullptr) list->updateContent();
    }

private:
    std::vector<Entry> entries_;
    juce::ListBox* list_ = nullptr;
};

// ===========================================================================
// Received-address ("learn") list model (drag a line onto a route row)
// ===========================================================================
class RecentModel : public juce::ListBoxModel {
public:
    struct Entry {
        std::string addr;
        int numFloats = 0;
    };

    int getNumRows() override { return (int) entries_.size(); }
    int entriesSize() const { return (int) entries_.size(); }  // field-forensics
    void paintListBoxItem(int row, juce::Graphics& g, int, int height, bool selected) override {
        if (row < 0 || row >= (int) entries_.size()) return;
        const auto& e = entries_[row];
        const juce::Colour accent(0xff34c3a4);
        const juce::Colour text(0xffe9edf3);
        const juce::Colour dim(0xffaeb9c8);
        if (selected) {
            g.setColour(juce::Colour(0xff2c4a44));
            g.fillRect(0, 0, 2000, height);
        }
        g.setColour(accent);
        g.fillRect(6, (height - 8) / 2, 3, 8);
        g.setColour(text);
        g.setFont(juce::FontOptions("Segoe UI", 14.4f, juce::Font::plain));
        g.drawText(jstr(e.addr), 16, 1, 2000, height, juce::Justification::left);
        g.setColour(dim);
        g.setFont(juce::FontOptions("Segoe UI", 13.2f, juce::Font::plain));
        g.drawText((e.numFloats > 1 ? juce::String(e.numFloats) + " floats" : "1 float")
                       + "   (drag onto a route row)",
                   16, 1, 2000, height, juce::Justification::right);
    }
    juce::var getDragSourceDescription(
        const juce::SparseSet<int>& rows) override {
        if (rows.size() <= 0) return juce::var();
        const int row = rows[0];
        if (row < 0 || row >= (int) entries_.size()) return juce::var();
        fieldLog("DRAG-START source=learn row=" + juce::String(row)
                 + " rowsInList=" + juce::String(entries_.size())
                 + " addr=" + jstr(entries_[row].addr));
        const auto& e = entries_[row];
        return dragVarReceived(e.addr, e.numFloats);
    }
    // Same DAW-safety guard as DiscoveredModel: keep the drag image a child of the
    // editor (never a desktop top-level window). See the comment there for the full
    // root cause (addToDesktop in-process Win32 window kills Ableton mid-drag).
    bool mayDragToExternalWindows() const override { return false; }
    void refresh(const std::vector<RecentMsg>& rec, juce::ListBox* list) {
        list_ = list;
        const int before = (int) entries_.size();
        entries_.clear();
        entries_.reserve(rec.size());
        for (const auto& m : rec) entries_.push_back({m.addr, m.numFloats});
        if (list != nullptr) list->updateContent();
        // Only log when the row COUNT actually changes — that's the only
        // rebuild that can remap a row index under a held button. (A
        // value-only refresh repaints in place and is harmless.)
        if (before != (int) entries_.size())
            fieldLog("learn-rebuild rows " + juce::String(before) + " -> "
                     + juce::String(entries_.size())
                     + " buttonDown=" + juce::String(
                         (int) juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown()));
    }

private:
    std::vector<Entry> entries_;
    juce::ListBox* list_ = nullptr;
};

// ===========================================================================
// Editor
// ===========================================================================
// Shared dark palette for the proxy editor. Every child gets its colours set
// explicitly so the panel looks the same under the default host LAF, the
// headless capture harness, or any third-party VST host.
struct HeddlePalette {
    static juce::Colour base()         { return juce::Colour(0xff171b21); }
    static juce::Colour baseTop()      { return juce::Colour(0xff1f252e); }
    static juce::Colour panel()        { return juce::Colour(0xff232a35); }
    static juce::Colour panelFocus()   { return juce::Colour(0xff2c3644); }
    static juce::Colour accent()       { return juce::Colour(0xff34c3a4); }
    static juce::Colour accentHover()  { return juce::Colour(0xff46d6b7); }
    static juce::Colour accentDown()   { return juce::Colour(0xff27a98b); }
    static juce::Colour neutral()      { return juce::Colour(0xff2c3441); }
    static juce::Colour neutralHover() { return juce::Colour(0xff3a4453); }
    static juce::Colour neutralDown()  { return juce::Colour(0xff1f252e); }
    static juce::Colour text()         { return juce::Colour(0xffe9edf3); }
    static juce::Colour textDim()      { return juce::Colour(0xffaeb9c8); }
    static juce::Colour textFaint()    { return juce::Colour(0xff8b98ab); }
    static juce::Colour divider()      { return juce::Colour(0xff2b333f); }
    static juce::Colour listBg()       { return juce::Colour(0xff1a1f27); }
    static juce::Colour listSel()      { return juce::Colour(0xff2c4a44); }
};

// Small UI font: Segoe UI where available (it is, on Windows), falling back to
// JUCE's default typeface otherwise.
static juce::Font hf(float size, int style = juce::Font::plain) {
    return juce::FontOptions("Segoe UI", size, style);
}

// Rounded, flat action button. Accent kind = the primary call-to-action (teal
// fill, dark label); Neutral kind = secondary controls (slate fill, light
// label). Derives from juce::Button so triggerClick()/onClick work exactly
// like the stock TextButton it replaces.
class HeddleButton : public juce::Button {
public:
    enum class Kind { Accent, Neutral };
    HeddleButton(const juce::String& nm, const juce::String& txt, Kind kind)
        : juce::Button(nm), kind_(kind) {
        setButtonText(txt);
    }
    void paintButton(juce::Graphics& g, bool over, bool down) override {
        const bool accent = kind_ == Kind::Accent;
        const juce::Colour base  = accent ? HeddlePalette::accent()      : HeddlePalette::neutral();
        const juce::Colour hover = accent ? HeddlePalette::accentHover() : HeddlePalette::neutralHover();
        const juce::Colour dn    = accent ? HeddlePalette::accentDown()  : HeddlePalette::neutralDown();
        const juce::Colour label = accent ? HeddlePalette::base()        : HeddlePalette::text();
        const juce::Colour fill  = down ? dn : (over ? hover : base);
        g.setColour(fill);
        g.fillRoundedRectangle(getLocalBounds().toFloat().reduced(0.5f), 5.0f);
        g.setColour(label);
        g.setFont(hf(14.4f, juce::Font::bold));  // +20% (was 12)
        g.drawText(getButtonText(), getLocalBounds().reduced(4, 0),
                   juce::Justification::centred);
    }
    void mouseEnter(const juce::MouseEvent&) override { repaint(); }
    void mouseExit(const juce::MouseEvent&) override  { repaint(); }

private:
    Kind kind_;
};

// ===========================================================================
// Shared route-table defaults. The route table is DYNAMIC (resizable
// std::vectors, exactly like the core's unbounded std::vector<ProxyRoute>);
// kDefaultRoutes only sets the starting size. File-scope so HeddleContent
// (below) can use it before ProxyEditor exists.
// ===========================================================================
constexpr int kDefaultRoutes = 8;

// ===========================================================================
// Shared layout constants — the editor, its content component and the route
// table all derive their geometry from these (single source of truth).
// #8: the content is sized from contentH() and the editor window is capped
// at winCapH with a JUCE Viewport scrolling the overflow instead of the
// whole window growing off-screen.
// ===========================================================================
struct HeddleLayout {
    static constexpr int W = 860;
    static constexpr int headerH = 108;  // fixed top band in the editor (title bar + mode/listen row)
    // Content coordinates (the scrollable area starts below the fixed band):
    static constexpr int t0 = 16;        // TARGETS header top
    static constexpr int tRowH = 30;
    // Panel caps (the user's spec): the targets panel shows at most 4 rows
    // and the routes table at most 12; beyond that each scrolls internally.
    static constexpr int kTgtPanelMax = 4;
    static constexpr int kRoutePanelMax = 12;
    static int targetsVisibleH(int tRows) {
        return juce::jmin(tRows, kTgtPanelMax) * tRowH + 4;
    }
    // Gap below the "+ Add target" button before the routes header. Must be big
    // enough that routesHdr_ (placed at r0-30, h16) clears the add-target
    // button (top tvTop+tvh+8, h28, i.e. bottom 88+tvh): with a 46px gap the
    // "ROUTES" label painted at 68+tvh overlapped the button on every layout.
    static int r0(int tRows) { return t0 + 36 + targetsVisibleH(tRows) + 72; }
    static constexpr int rHeaderH = 40;  // route-table header zone (hdr + cols)
    static constexpr int rRowH = 36;
    static int tableH(int rRows) {
        return rHeaderH + juce::jmin(rRows, kRoutePanelMax) * rRowH + 6;
    }
    static int addRouteY(int tRows, int rRows) { return r0(tRows) + tableH(rRows); }
    static int d0(int tRows, int rRows) { return addRouteY(tRows, rRows) + 36 + 12; }
    static int contentH(int tRows, int rRows) { return d0(tRows, rRows) + 250 + 16; }
    static constexpr int winCapH = 760;  // window cap; the Viewport scrolls beyond
};

// ===========================================================================
// HeddleContent — the scrollable content (child of the editor's Viewport).
// Owns the background and the section dividers, which must travel with the
// content when it scrolls (#8). The title bar / mode / listen row live in the
// editor's FIXED header above the viewport and never scroll.
// ===========================================================================
class HeddleContent : public juce::Component {
public:
    HeddleContent() { setName("hcontent"); }
    void setCounts(int tRows, int rRows) {
        tRows_ = tRows;
        rRows_ = rRows;
        setSize(HeddleLayout::W, HeddleLayout::contentH(tRows, rRows));
    }
    void paint(juce::Graphics& g) override {
        g.setColour(HeddlePalette::base());
        g.fillRect(0, 0, getWidth(), getHeight());
        // Section dividers (positions from the same HeddleLayout the layout
        // code uses, so they can never drift out of sync).
        const int r0 = HeddleLayout::r0(tRows_);
        const int d0 = HeddleLayout::d0(tRows_, rRows_);
        g.setColour(HeddlePalette::divider());
        g.fillRect(16, HeddleLayout::t0 - 10, getWidth() - 32, 1);
        g.fillRect(16, r0 - 12, getWidth() - 32, 1);
        g.fillRect(16, d0 - 12, getWidth() - 32, 1);
        g.fillRect(668, d0 + 8, 1, 180);  // discover block | learn panel
    }

private:
    int tRows_ = 1;
    int rRows_ = kDefaultRoutes;
};

// ===========================================================================
// RouteTable — the routes table (header + rows) as ONE component that is
// ALSO the drag-and-drop target for the whole table.
//
// Drag-and-drop route editing (replaces double-click filling, #6): the
// DISCOVERED and RECEIVED ListBoxes are the drag sources (their models
// override ListBoxModel::getDragSourceDescription; JUCE's ListBox starts the
// drag on mouseDrag). The payload is a var (dragVarDiscovered /
// dragVarReceived). Dropping anywhere on a route row fills that row:
//   discovered line -> TGT (the line's target), SLOT, PARAM
//   command line    -> TGT + SLOT (the command ADDRESS rides in SLOT; the
//                      PARAM column becomes the route's fixed cmdArg —
//                      00040(a))
//   received line   -> SURFACE ADDR, ARG (1 when the msg carries floats)
// JUCE's DragAndDropContainer::findTarget does getComponentAt() and walks UP
// the parent chain to the first interested DragAndDropTarget, so the row
// editors (TextEditor/ComboBox children of this component) never block the
// drop — the hit lands on an editor, walks up to this table.
//
// While a drag is over the table the hovered row is banded in the accent
// colour and the hovered column is boxed — the user sees exactly which cell
// will be set. The global LOCK switch (the editor's) rejects drops and
// disables every input at once.
// ===========================================================================
class RouteTable : public juce::Component,
                   public juce::DragAndDropTarget {
public:
    using DropCb = std::function<void(int /*row*/, const juce::var& /*payload*/)>;

    RouteTable() {
        setName("rt");
        // The rows live in an INNER viewport: the table shows at most
        // kRoutePanelMax rows and scrolls the overflow (the user's spec).
        // The column header labels stay fixed on this component above it.
        rowsHost_ = new juce::Component("rth");
        rowsVp_ = new juce::Viewport("rvp");
        rowsVp_->getVerticalScrollBar().setColour(juce::ScrollBar::thumbColourId,
                                                  HeddlePalette::panelFocus());
        rowsVp_->getVerticalScrollBar().setColour(juce::ScrollBar::trackColourId,
                                                  HeddlePalette::baseTop());
        rowsVp_->setViewedComponent(rowsHost_, false);
        addAndMakeVisible(rowsVp_);
    }

    void setDropCallback(DropCb cb) { cb_ = std::move(cb); }
    // The row controls (and the # index labels) live here, inside the inner
    // viewport — the editor adds its row editors to this component.
    juce::Component* rowsHost() const { return rowsHost_; }
    void setLocked(bool l) {
        locked_ = l;
        if (l) {
            hoverRow_ = -1;
            hoverCol_ = -1;
            repaint();
        }
    }
    // The editor owns the row controls and adds them to this table; it
    // registers them here (in row order) so layout() can position them
    // (table-local coords). The continuous # index label is created here too
    // (this table owns it): row i always shows #(i+1) — rows are numbered
    // from the top and renumbered after a removal (renumberIndex()).
    void pushRow(juce::TextEditor* src, juce::ComboBox* tgt,
                 juce::TextEditor* slot, juce::TextEditor* param,
                 juce::TextEditor* arg, juce::TextEditor* min,
                 juce::TextEditor* max, juce::ComboBox* curve,
                 juce::TextEditor* k, juce::Button* clr) {
        auto* id = new juce::Label("ri" + juce::String(idx_.size()),
                                   "#" + juce::String(idx_.size() + 1));
        id->setFont(hf(10.8f, juce::Font::bold));
        id->setColour(juce::Label::textColourId, HeddlePalette::textDim());
        id->setJustificationType(juce::Justification::centred);
        rowsHost_->addAndMakeVisible(id);
        idx_.push_back(id);
        src_.push_back(src); tgt_.push_back(tgt); slot_.push_back(slot);
        param_.push_back(param); arg_.push_back(arg); min_.push_back(min);
        max_.push_back(max); curve_.push_back(curve); kEd_.push_back(k);
        clr_.push_back(clr);
        // 0.1.30: the reorder grip -- content owns it like the # label.
        auto* grip = new RowGrip(this);
        rowsHost_->addAndMakeVisible(grip);
        grip_.push_back(grip);
    }
    // Drop the last row's registered controls. The # index label is deleted
    // here (this table owns it); the 10 row controls are deleted by the
    // editor (removeRouteRow) before it calls this.
    void popRow() {
        if (!idx_.empty()) {
            delete idx_.back();
            idx_.pop_back();
        }
        if (!grip_.empty()) {   // 0.1.30
            delete grip_.back();
            grip_.pop_back();
        }
        if (!src_.empty()) {
            src_.pop_back(); tgt_.pop_back(); slot_.pop_back();
            param_.pop_back(); arg_.pop_back(); min_.pop_back();
            max_.pop_back(); curve_.pop_back(); kEd_.pop_back();
            clr_.pop_back();
        }
    }
    // Rows shifted up after a removal — refresh the # labels.
    void renumberIndex() {
        for (size_t i = 0; i < idx_.size(); ++i)
            idx_[i]->setText("#" + juce::String(i + 1), juce::dontSendNotification);
    }
    void attachHeaderLabels(juce::Label* hdr, juce::Label* cSrc, juce::Label* cTgt,
                            juce::Label* cSlot, juce::Label* cParam, juce::Label* cArg,
                            juce::Label* cMin, juce::Label* cMax, juce::Label* cCurve,
                            juce::Label* cK) {
        hdr_ = hdr; cSrc_ = cSrc; cTgt_ = cTgt; cSlot_ = cSlot; cParam_ = cParam;
        cArg_ = cArg; cMin_ = cMin; cMax_ = cMax; cCurve_ = cCurve; cK_ = cK;
        layout();
    }
    void setActiveRows(int n) {
        activeRows_ = n;
        layout();
    }
    // 0.1.30: the editor wires the reorder commit here (public API; the drag
    // state itself stays private).
    void setReorderCallback(std::function<void(int, int)> f) { onReorder_ = std::move(f); }
    // Table-local column geometry — the single source for both layout() and
    // the drop-hover highlight. 11 columns: # index + 9 data + the "x"
    // remove button. Total span 12..768 (content is 860 wide).
    struct Col { int x, w; };
    static const Col& col(int idx) {
        static const Col cols[12] = {
            {12, 20},     // GRIP -- 0.1.30: drag-to-reorder dots
            {32, 36},     // # index
            {74, 150},    // SURFACE ADDR
            {224, 90},    // TGT -- 0.1.29: 50px could not show target NAMES
            {314, 96},    // SLOT
            {410, 128},   // PARAM
            {538, 38},    // ARG
            {576, 34},    // MIN
            {610, 44},    // MAX
            {654, 84},    // CURVE
            {738, 38},    // K (scurve curvature)
            {776, 44},    // x
        };
        return cols[idx];
    }

    // 0.1.30: the reorder grip ("the usual dots"). Mouse-drag a row to a
    // new position: JUCE keeps delivering drag/up events to the component
    // that got mouseDown (even out of bounds), so the drag survives leaving
    // the widget; rowFromY + jlimit clamp the target row.
    class RowGrip : public juce::Component, public juce::SettableTooltipClient {
    public:
        explicit RowGrip(RouteTable* o) : owner_(o) {
            setTooltip("drag to reorder the row");   // fork: single-arg, via SettableTooltipClient
        }
        void paint(juce::Graphics& g) override {
            g.setColour(owner_->reorderFrom_ >= 0 ? HeddlePalette::accent()
                                                  : HeddlePalette::textDim());
            const int w = getWidth(), h = getHeight();
            for (int r = 0; r < 3; ++r)
                for (int c = 0; c < 2; ++c)
                    g.fillEllipse(w / 2 + (c - 1) * 5 - 1.0f,
                                  h / 2 + (r - 1) * 5 - 1.0f, 2.5f, 2.5f);
        }
        void mouseDown(const juce::MouseEvent& e) override {
            // No SourceType filter: this fork's MouseEvent doesn't expose it
            // cleanly, and a touch-drag on the grip behaves identically.
            owner_->beginReorder(owner_->gripRowOf(this));
        }
        void mouseDrag(const juce::MouseEvent& e) override {
            owner_->updateReorder(owner_->getLocalPoint(this, e.getPosition()).y);
        }
        void mouseUp(const juce::MouseEvent&) override { owner_->endReorder(); }
    private:
        RouteTable* owner_;
    };

    void layout() {
        // The header labels are FIXED on the table (they do not scroll).
        if (hdr_ != nullptr) hdr_->setBounds(12, 3, 700, 16);
        if (cSrc_ != nullptr) {
            // 0.1.30: column indices shifted +1 (grip column at 0).
            cSrc_->setBounds(col(2).x, 24, col(2).w, 14);
            cTgt_->setBounds(col(3).x, 24, col(3).w, 14);
            cSlot_->setBounds(col(4).x, 24, col(4).w, 14);
            cParam_->setBounds(col(5).x, 24, col(5).w, 14);
            cArg_->setBounds(col(6).x, 24, col(6).w, 14);
            cMin_->setBounds(col(7).x, 24, col(7).w, 14);
            if (cMax_ == cMin_)
                // One combined "MIN  MAX" header label: span both columns.
                cMin_->setBounds(col(7).x, 24, col(8).x + col(8).w - col(7).x, 14);
            else
                cMax_->setBounds(col(8).x, 24, col(8).w, 14);
            cCurve_->setBounds(col(9).x, 24, col(9).w, 14);
            cK_->setBounds(col(10).x, 24, col(10).w, 14);
        }
        // Inner viewport: at most kRoutePanelMax rows visible, then scroll.
        if (rowsVp_ != nullptr) {
            const int vis = juce::jmin(activeRows_, HeddleLayout::kRoutePanelMax);
            rowsVp_->setBounds(0, HeddleLayout::rHeaderH, getWidth(),
                               vis * HeddleLayout::rRowH + 4);
            rowsHost_->setSize(getWidth(), activeRows_ * HeddleLayout::rRowH + 4);
        }
        // Row controls are HOST-local (the viewport applies its scroll
        // offset itself); row i sits at y = i * rRowH inside the host. The
        // rows are dynamic (std::vector), so never index past the end even
        // if activeRows_ and the registered rows briefly disagree.
        const int n = juce::jmin(activeRows_, (int) src_.size());
        for (int i = 0; i < n; ++i) {
            const int y = i * HeddleLayout::rRowH;
            if (i < (int) grip_.size())   // 0.1.30: grip column
                grip_[i]->setBounds(col(0).x, y + 2, col(0).w, 22);
            idx_[i]->setBounds(col(1).x, y + 5, col(1).w, 24);
            src_[i]->setBounds(col(2).x, y, col(2).w, 24);
            tgt_[i]->setBounds(col(3).x, y, col(3).w, 26);
            slot_[i]->setBounds(col(4).x, y, col(4).w, 24);
            param_[i]->setBounds(col(5).x, y, col(5).w, 24);
            arg_[i]->setBounds(col(6).x, y, col(6).w - 2, 24);
            min_[i]->setBounds(col(7).x, y, col(7).w - 2, 24);
            max_[i]->setBounds(col(8).x, y, col(8).w - 2, 24);
            curve_[i]->setBounds(col(9).x, y, col(9).w, 26);
            kEd_[i]->setBounds(col(10).x, y, col(10).w - 2, 24);
            clr_[i]->setBounds(col(11).x, y + 2, col(11).w, 26);
        }
    }

    // ---- DragAndDropTarget ------------------------------------------------
    bool isInterestedInDragSource(const juce::DragAndDropTarget::SourceDetails& s)
        override {
        return !locked_ && isDragDescription(s.description);
    }
    void itemDragEnter(const juce::DragAndDropTarget::SourceDetails& s) override {
        updateHover(s.localPosition);
        repaint();
        // 0.1.13 field-forensics: the drag crash reproduces on a RECEIVED
        // ("sensor surface") element drag despite the 0.1.12 learn-rebuild
        // guard. Nothing between DRAG-START and DROP was logged, so a crash
        // mid-drag left no trace. Log every drop-target event (move throttled)
        // to the crash-surviving field log; the last line before the freeze is
        // the crash site.
        fieldLog("DRAG-ENTER row=" + juce::String(hoverRow_)
                 + " col=" + juce::String(hoverCol_)
                 + " x=" + juce::String(s.localPosition.x)
                 + " y=" + juce::String(s.localPosition.y)
                 + " activeRows=" + juce::String(activeRows_));
    }
    void itemDragMove(const juce::DragAndDropTarget::SourceDetails& s) override {
        updateHover(s.localPosition);
        repaint();
        // Throttled (move fires many times per frame). A full log at drag-end
        // isn't available (a crash IS the failure), so a few throttled samples
        // are enough to bound the crash window without flooding the file.
        const int64_t now = juce::Time::currentTimeMillis();
        if (now - lastMoveLogMs_ >= 120) {
            lastMoveLogMs_ = now;
            fieldLog("DRAG-MOVE row=" + juce::String(hoverRow_)
                     + " col=" + juce::String(hoverCol_)
                     + " x=" + juce::String(s.localPosition.x)
                     + " y=" + juce::String(s.localPosition.y));
        }
    }
    void itemDragExit(const juce::DragAndDropTarget::SourceDetails&) override {
        hoverRow_ = -1;
        hoverCol_ = -1;
        repaint();
        fieldLog("DRAG-EXIT (left route table)");
    }
    void itemDropped(const juce::DragAndDropTarget::SourceDetails& s) override {
        const int row = rowFromY(s.localPosition.y);
        hoverRow_ = -1;
        hoverCol_ = -1;
        repaint();
        if (row < 0 || row >= activeRows_ || locked_) return;
        fieldLog("DROP row=" + juce::String(row) + " activeRows=" + juce::String(activeRows_));
        if (cb_) cb_(row, s.description);
        fieldLog("DROP-CB-DONE row=" + juce::String(row));
    }

    void paint(juce::Graphics& g) override {
        // Subtle panel background behind the rows + row dividers.
        g.setColour(juce::Colour(0xff1d232c));
        g.fillRect(getLocalBounds());
        const int vpTop = rowsVp_ != nullptr ? rowsVp_->getViewPositionY() : 0;
        g.setColour(HeddlePalette::divider());
        for (int i = 0; i <= activeRows_; ++i) {
            const int y = HeddleLayout::rHeaderH + i * HeddleLayout::rRowH - vpTop;
            if (y < HeddleLayout::rHeaderH || y > getHeight()) continue;
            g.fillRect(2, y - 1, getWidth() - 4, 1);
        }
        // 0.1.30: reorder insertion line (grip drag) -- before the hover
        // early-return so it shows even when the pointer is off-row.
        if (reorderFrom_ >= 0 && reorderTo_ >= 0) {
            const int y = HeddleLayout::rHeaderH + reorderTo_ * HeddleLayout::rRowH - vpTop;
            g.setColour(HeddlePalette::accent());
            g.fillRect(2, y - 1, getWidth() - 4, 2);
        }
        if (hoverRow_ < 0 || hoverRow_ >= activeRows_) return;
        const int y = HeddleLayout::rHeaderH + hoverRow_ * HeddleLayout::rRowH - vpTop;
        const juce::Colour accent = HeddlePalette::accent();
        g.setColour(accent.withAlpha(0.14f));
        g.fillRect(0, y, getWidth(), HeddleLayout::rRowH);
        if (hoverCol_ >= 0) {
            const Col& c = col(hoverCol_);
            g.setColour(accent.withAlpha(0.30f));
            g.fillRect(c.x - 2, y + 1, c.w + 4, HeddleLayout::rRowH - 2);
            g.setColour(accent);
            g.drawRect((float) (c.x - 2), (float) (y + 1), (float) (c.w + 4),
                       (float) (HeddleLayout::rRowH - 2), 1.5f);
        }
    }

private:
    int rowFromY(int y) const {
        // The rows scroll inside the inner viewport: map table-local y to a
        // row index past the viewport's vertical offset.
        const int y0 = HeddleLayout::rHeaderH
                       + (rowsVp_ != nullptr ? rowsVp_->getViewPositionY() : 0);
        if (y < y0) return -1;
        return (y - y0) / HeddleLayout::rRowH;
    }
    void updateHover(const juce::Point<int>& p) {
        hoverRow_ = rowFromY(p.y);
        if (hoverRow_ < 0 || hoverRow_ >= activeRows_) {
            hoverRow_ = -1;
            hoverCol_ = -1;
            return;
        }
        hoverCol_ = -1;
        for (int i = 0; i < 12; ++i) {   // 0.1.30: 12 columns (grip at 0)
            const Col& c = col(i);
            if (p.x >= c.x - 2 && p.x <= c.x + c.w + 2) {
                hoverCol_ = i;
                break;
            }
        }
    }

    DropCb cb_;
    int activeRows_ = 0;
    bool locked_ = false;
    int hoverRow_ = -1;
    int hoverCol_ = -1;
    int64_t lastMoveLogMs_ = 0;  // throttling for DRAG-MOVE field-forensics

    // ---- 0.1.30: drag-to-reorder (grip column) ----
    std::vector<RowGrip*> grip_;
    int reorderFrom_ = -1;
    int reorderTo_ = -1;
    std::function<void(int, int)> onReorder_;
    int gripRowOf(const juce::Component* g) const {
        for (size_t i = 0; i < grip_.size(); ++i)
            if (grip_[i] == g) return (int) i;
        return -1;
    }
    void beginReorder(int row) {
        if (locked_ || row < 0 || row >= (int) grip_.size()) return;
        reorderFrom_ = reorderTo_ = row;
        repaint();
    }
    void updateReorder(int tableY) {
        if (reorderFrom_ < 0 || grip_.empty()) return;
        reorderTo_ = juce::jlimit(0, (int) grip_.size() - 1, rowFromY(tableY));
        repaint();
    }
    void endReorder() {
        const int from = reorderFrom_, to = reorderTo_;
        reorderFrom_ = reorderTo_ = -1;
        repaint();
        if (from >= 0 && to >= 0 && to != from && onReorder_)
            onReorder_(from, to);
    }

    juce::Label* hdr_ = nullptr;
    juce::Label* cSrc_ = nullptr;
    juce::Label* cTgt_ = nullptr;
    juce::Label* cSlot_ = nullptr;
    juce::Label* cParam_ = nullptr;
    juce::Label* cArg_ = nullptr;
    juce::Label* cMin_ = nullptr;
    juce::Label* cMax_ = nullptr;
    juce::Label* cCurve_ = nullptr;
    juce::Label* cK_ = nullptr;
    // Dynamic rows (std::vector, unbounded — the core's
    // std::vector<ProxyRoute> is unbounded too, so the editor is not
    // artificially capped at 64).
    std::vector<juce::TextEditor*> src_;
    std::vector<juce::ComboBox*> tgt_;
    std::vector<juce::TextEditor*> slot_;
    std::vector<juce::TextEditor*> param_;
    std::vector<juce::TextEditor*> arg_;
    std::vector<juce::TextEditor*> min_;
    std::vector<juce::TextEditor*> max_;
    std::vector<juce::ComboBox*> curve_;
    std::vector<juce::TextEditor*> kEd_;
    std::vector<juce::Button*> clr_;
    juce::Component* rowsHost_ = nullptr;
    juce::Viewport* rowsVp_ = nullptr;
    std::vector<juce::Label*> idx_;
};

// ===========================================================================
// HeddleViewport — not needed: JUCE 8.0.4's stock Viewport registers a
// ComponentListener on the viewed component (setViewedComponent ->
// addComponentListener; componentMovedOrResized -> updateVisibleArea), so it
// already re-flows its scrollbars when the CONTENT resizes. A plain
// juce::Viewport is used for #8.
// ===========================================================================

// ===========================================================================
// #9 dirty tracking: this JUCE build has NO TextEditorListener and its
// TextEditor::textChanged() is not virtual, so event hooks are out. Instead
// the 4 Hz tick snapshots every field (fieldSnapshot()) and only runs
// readInputs() when the snapshot actually changed — "not if nothing changes".
// Programmatic field writes (drops, row add/remove) also change the
// snapshot, so they sync on the next tick automatically.
// ===========================================================================

class ProxyEditor : public juce::AudioProcessorEditor,
                    public juce::Timer,
                    public juce::DragAndDropContainer {
public:
    explicit ProxyEditor(ProxyProcessor& owner)
        : juce::AudioProcessorEditor(owner), owner_(owner) {
        // The tables are dynamic: routes start with the stored routes (min
        // kDefaultRoutes so the default layout is familiar), targets with the
        // stored targets (min 1); ADD ROUTE / ADD TARGET grow them from
        // there. The route count is UNBOUNDED — the core's
        // std::vector<ProxyRoute> has no cap, so the editor matches it.
        // 0.1.29: routeRows/targetRows record the EXACT editor row counts
        // (empty rows included); 0 = not recorded -> the old derivations
        // (kDefaultRoutes floor / filled targets only).
        numRows_ = owner_.cfg_.routeRows > 0
            ? (int) std::max<size_t>((size_t) owner_.cfg_.routeRows,
                                     owner_.cfg_.routes.size())
            : (int) std::max<size_t>((size_t) kDefaultRoutes,
                                     owner_.cfg_.routes.size());
        // 0.1.20: EXACT last-used row count -- "more or less than default"
        // (zero included) must survive the project round-trip (user ask).
        numTargets_ = owner_.cfg_.targetRows > 0
            ? (int) std::max<size_t>((size_t) owner_.cfg_.targetRows,
                                     owner_.cfg_.targets.size())
            : (int) owner_.cfg_.targets.size();
        // The window is capped (HeddleLayout::winCapH); when the content
        // outgrows it the Viewport scrolls the overflow instead of the whole
        // window growing off-screen (#8).
        setSize(HeddleLayout::W, HeddleLayout::winCapH);
        toBack();

        // Scrollable content: everything below the fixed header band scrolls
        // with it (background + section dividers live on HeddleContent). The
        // window is capped; the viewport scrolls the overflow (#8).
        content_ = new HeddleContent();
        content_->setCounts(numTargets_, numRows_);
        viewport_ = new juce::Viewport("vp");
        viewport_->getVerticalScrollBar().setColour(juce::ScrollBar::thumbColourId,
                                                    HeddlePalette::panelFocus());
        viewport_->getVerticalScrollBar().setColour(juce::ScrollBar::trackColourId,
                                                    HeddlePalette::baseTop());
        viewport_->setViewedComponent(content_, false);
        addAndMakeVisible(viewport_);

        title_ = new juce::Label("t", "HeddleControl - OSC fan-out");
        title_->setFont(hf(15.0f, juce::Font::bold));
        title_->setColour(juce::Label::textColourId, HeddlePalette::text());
        addAndMakeVisible(title_);

        status_ = new juce::Label("s", owner_.statusMsg_.toRawUTF8());
        status_->setFont(hf(11.0f));
        status_->setJustificationType(juce::Justification::centredRight);
        status_->setColour(juce::Label::textColourId, HeddlePalette::textFaint());
        addAndMakeVisible(status_);

        // Mode 3-state button (OFF / ONLY-CONTROL / RAW).
        mode_ = new HeddleButton("mode", "MODE: " + modeLabel(owner_.cfg_.mode),
                                 HeddleButton::Kind::Neutral);
        mode_->onClick = [this] {
            cycleMode();
            owner_.commitConfig("mode -> " + modeLabel(owner_.cfg_.mode).toStdString());
            mode_->setButtonText("MODE: " + modeLabel(owner_.cfg_.mode));
        };
        addAndMakeVisible(mode_);

        apply_ = new HeddleButton("apply", "APPLY", HeddleButton::Kind::Accent);
        apply_->onClick = [this] {
            readInputs();
            owner_.commitConfig("applied");
            refreshStatus();
        };
        addAndMakeVisible(apply_);

        listenLbl_ = new juce::Label("ll", "LISTEN PORT");
        styleFaintLabel(listenLbl_);
        addAndMakeVisible(listenLbl_);
        listenEd_ = new juce::TextEditor("lpe");
        listenEd_->setText(juce::String(owner_.cfg_.listenPort));
        listenEd_->setJustification(juce::Justification::centredLeft);
        styleInput(listenEd_);
        addAndMakeVisible(listenEd_);

        // Listen HOST: which interfaces the listen socket binds. Default
        // 0.0.0.0 (all) — required for a LAN surface (TouchOSC on a phone);
        // 127.0.0.1 for loopback-only setups.
        hostLbl_ = new juce::Label("lhst", "LISTEN HOST");
        styleFaintLabel(hostLbl_);
        addAndMakeVisible(hostLbl_);
        hostEd_ = new juce::TextEditor("lhp");
        hostEd_->setText(owner_.cfg_.listenHost.empty() ? juce::String("0.0.0.0")
                                                        : jstr(owner_.cfg_.listenHost));
        hostEd_->setJustification(juce::Justification::centredLeft);
        styleInput(hostEd_);
        addAndMakeVisible(hostEd_);

        // 0.1.42 (task 00031 D2): SLOT -- unified dropdown, one table per
        // Ableton project, slot 0 no longer special. The number lives in a
        // host-visible parameter (Live persists parameters with the
        // project); the combo commits on selection and the 5 ms processor
        // poll switches the table. Items carry the used-glyph: filled =
        // slot-<N>.json exists (settings saved), empty = defaults.
        slotLbl_ = new juce::Label("sl", "SLOT");
        styleFaintLabel(slotLbl_);
        addAndMakeVisible(slotLbl_);
        slotCombo_ = new juce::ComboBox("slc");
        for (int n = 0; n <= 99; ++n) {
            const juce::File f(juce::String(
                heddle::paths::controlSlotFile(n).c_str()));
            slotCombo_->addItem(
                (f.existsAsFile() ? juce::String::fromUTF8("\xe2\x97\x8f")
                                  : juce::String::fromUTF8("\xe2\x97\x8b"))
                + " " + juce::String(n), n + 1);
        }
        slotCombo_->setSelectedId(owner_.slotParam_ != nullptr
                                      ? juce::jlimit(1, 100,
                                            (int) owner_.slotParam_->get() + 1)
                                      : 1,
                                  juce::dontSendNotification);
        styleCombo(slotCombo_);
        slotCombo_->setTooltip("Per-project table slot - one settings table "
                               "per Ableton project. Filled circle = that "
                               "slot's file exists (settings saved), empty "
                               "circle = defaults. Targets, routes and "
                               "listen fields follow the selection.");
        slotCombo_->onChange = [this] {
            const int v = juce::jlimit(0, 99, slotCombo_->getSelectedId() - 1);
            if (owner_.slotParam_ != nullptr)
                // Normalised (0..1) -- see the ctor env hook note.
                owner_.slotParam_->setValueNotifyingHost(
                    owner_.slotParam_->convertTo0to1((float) v));
            glyphMs_ = 0;          // force the next tick's glyph refresh
        };
        addAndMakeVisible(slotCombo_);

        // Global lock switch (prevents accidental edits, #6): ON disables
        // every input and rejects drag drops; the user asked for it together
        // with the drag-and-drop route filling.
        lockBtn_ = new HeddleButton("lock", "LOCK OFF", HeddleButton::Kind::Neutral);
        lockBtn_->onClick = [this] {
            locked_ = !locked_;
            lockBtn_->setButtonText(locked_ ? "LOCK ON" : "LOCK OFF");
            applyLock();
        };
        addAndMakeVisible(lockBtn_);

        buildTargets();
        buildRoutes();
        buildDiscover();
        buildLearn();

        // Poll the live counters + status; the 4 Hz tick also keeps cfg_
        // in sync with the typed fields so the DAW's state save
        // (getStateInformation) always captures the latest content (#9).
        // The ENGINE is only restarted on APPLY (commitConfig), so this is
        // cheap and never disturbs a running engine.
        // 0.1.25: pin the snapshot BEFORE the first tick. The fields were
        // just built FROM cfg_, so there is nothing to sync until the user
        // edits -- an unpinned (empty) lastSnap_ made tick #1 run
        // readInputs() and immediately re-save cfg_, which clobbered the
        // settings file whenever cfg_ was transient (loader preconfig).
        lastSnap_ = fieldSnapshot();
        startTimerHz(4);
        applyLock();
        refreshStatus();
        resized();  // layout now that all children exist (first setSize skipped it)
        // 0.1.14: run banner — the field log is appended across DAW/plugin
        // lifetimes, so every editor instance marks its own span. The last
        // RUN-START before a crash line is the run that died; a RUN-START
        // without a matching RUN-END = the DAW (and this plugin instance)
        // was killed, not closed cleanly.
        fieldLog("RUN-START plugin=HeddleControl ver=" JucePlugin_VersionString " bld="
                 + juce::String(kBuildRevision) + " pid=" + juce::String(fieldPid())
                 + " editor open (DAW instance start)");
        // 0.1.20: discovery is BUTTON-ONLY now (user directive: no auto
        // discover on open). Log what the state restored instead -- names
        // included, so a field run proves the table survived the project.
        {
            juce::String nm;
            for (const auto& n : targetNames_)
                if (!n.isEmpty()) {
                    if (nm.isNotEmpty()) nm << ", ";
                    nm << n;
                }
            fieldLog("table restored: " + juce::String(numTargets_) + " target row(s), "
                     + juce::String(numRows_) + " route(s) from state"
                     + (nm.isEmpty() ? juce::String() : " [" + nm + "]"));
        }
        // 0.1.22: read-only registry hygiene on open -- dump the host table
        // (field diagnostics) and sweep DEAD entries (a crashed/killed host
        // never removed its row; they would otherwise linger as phantom
        // targets). NO rows are appended: discovery stays button-only (user
        // directive, 0.1.20).
        {
            const std::vector<RegHost> hosts = enumerateHostEntries();
            juce::String dump;
            for (const auto& h : hosts) {
                if (!dump.isEmpty()) dump << " | ";
                dump << (h.name.empty() ? jstr(h.prefix) : jstr(h.name))
                     << ":" << h.port << "/pid" << (long) h.pid
                     << (h.alive ? " live" : " DEAD");
                if (!h.alive) removeRegistryEntry(h.prefix);
            }
            fieldLog("reg-table on open: "
                     + (dump.isEmpty() ? juce::String("(empty)") : dump));
        }
    }

    // ---- DragAndDropContainer lifecycle (0.1.14 drag-crash fix) -----------
    // The editor is the DragAndDropContainer. These two hooks let the field log
    // show the FULL drag lifecycle: DRAG-START (from the list model) ->
    // DRAG-OP-START (here) -> DRAG-ENTER/DROP or DRAG-EXIT -> DRAG-OP-END (here).
    // Before 0.1.14 the log always died at DRAG-START because JUCE promoted the
    // drag image to a desktop top-level window (mayDragToExternalWindows()==true),
    // which crashes Ableton. Now the drag image is a child, so a successful test
    // must log DRAG-OP-START and then DRAG-OP-END cleanly.
    void dragOperationStarted(
        const juce::DragAndDropTarget::SourceDetails& s) override {
        fieldLog("DRAG-OP-START (container, drag image = child) desc=" +
                 (s.description.isString() ? s.description.toString() : "<var>"));
    }
    void dragOperationEnded(
        const juce::DragAndDropTarget::SourceDetails& s) override {
        fieldLog("DRAG-OP-END (container teardown clean) desc=" +
                 (s.description.isString() ? s.description.toString() : "<var>"));
    }

    // #6 global lock: ON makes every field read-only and rejects drag drops,
    // so a running rig can't be re-pointed by an accidental keystroke or
    // drag. (This JUCE build has no setEditable; setReadOnly is the API.)
    void applyLock() {
        const bool on = locked_;
        if (listenEd_ != nullptr) listenEd_->setReadOnly(on);
        if (hostEd_ != nullptr) hostEd_->setReadOnly(on);
        if (slotCombo_ != nullptr) slotCombo_->setEnabled(!on);
        for (size_t i = 0; i < targetIp_.size(); ++i) {
            if (targetIp_[i] != nullptr) targetIp_[i]->setReadOnly(on);
            if (targetPort_[i] != nullptr) targetPort_[i]->setReadOnly(on);
            if (targetEn_[i] != nullptr) targetEn_[i]->setEnabled(!on);
        }
        for (size_t i = 0; i < routeSrc_.size(); ++i) {
            routeSrc_[i]->setReadOnly(on);
            routeSlot_[i]->setReadOnly(on);
            routeParam_[i]->setReadOnly(on);
            routeArg_[i]->setReadOnly(on);
            routeMin_[i]->setReadOnly(on);
            routeMax_[i]->setReadOnly(on);
            routeK_[i]->setReadOnly(on);
            routeTgt_[i]->setEnabled(!on);
            routeCurve_[i]->setEnabled(!on);
        }
        if (routeTable_ != nullptr) routeTable_->setLocked(on);
        if (addTargetBtn_ != nullptr) addTargetBtn_->setEnabled(!on);
        if (addRouteBtn_ != nullptr) addRouteBtn_->setEnabled(!on);
        if (morphBtn_ != nullptr) morphBtn_->setEnabled(!on);
    }

    ~ProxyEditor() override {
        // 0.1.14: closing run banner (pairs with the RUN-START in the ctor).
        fieldLog("RUN-END plugin=HeddleControl ver=" JucePlugin_VersionString " bld="
                 + juce::String(kBuildRevision) + " pid=" + juce::String(fieldPid())
                 + " editor closed (clean)");
        // 0.1.22: NO final readInputs() here. When the DAW re-applies state
        // while this editor is closing, syncing STALE rows would wipe the
        // restored cfg_ (the reported "table resets on reopen"). The 4 Hz
        // tick keeps cfg_ current, and resyncFromState() covers the state
        // race in the other direction.
        if (owner_.editor_ == this) owner_.editor_ = nullptr;
    }

    void timerCallback() override {
        heddle::CpScope _cpUi(cpctl::S.uiTick);
        // 0.1.29: apply any state the host thread staged -- ALL widget work
        // happens on this (message) thread (the crash-25312 fix).
        if (owner_.resyncRequested_.exchange(false))
            resyncFromState();
        // Keep target dropdowns inside the live row count (a route row's TGT
        // or the DISCOVER combo may predate a removed target row).
        const int tN = std::max(1, (int) targetEn_.size());
        for (size_t i = 0; i < routeTgt_.size(); ++i)
            if (routeTgt_[i]->getSelectedId() > tN)
                routeTgt_[i]->setSelectedId(tN, juce::dontSendNotification);
        if (discTgt_->getSelectedId() > tN)
            discTgt_->setSelectedId(tN, juce::dontSendNotification);
        // #9: keep cfg_ in sync with the fields the user is looking at, so
        // ANY DAW state save (getStateInformation) captures the current
        // route content and count — but ONLY when a field actually changed
        // ("not if nothing changes"): snapshot every field and compare.
        const std::string snap = fieldSnapshot();
        if (snap != lastSnap_) {
            lastSnap_ = std::move(snap);
            readInputs();
        }
        refreshStatus();
        // Do NOT rebuild the learn list for the ENTIRE window a mouse button
        // is held down — not just once the drag has registered.
        //
        // Why isAnyMouseButtonDown() and not getNumDraggingMouseSources():
        //   JUCE's row drag begins inside RowComponent::mouseDrag, i.e. the
        //   instant e.mouseWasDraggedSinceMouseDown() first goes true. From
        //   mouse-DOWN until that drag threshold crosses, there is still NO
        //   registered drag source, so getNumDraggingMouseSources() == 0 and
        //   a getNumDraggingMouseSources()==0 guard is a no-op exactly in the
        //   "just start to drag" window. During that same window this 4 Hz
        //   tick runs learnModel_.refresh() -> list->updateContent(), which
        //   re-maps the POOLED row components (RowComponent::row / selection
        //   are rewritten via updateRowAndSelection) under the held button —
        //   the row the user is about to drag has its index remapped /
        //   repainted mid-gesture, which is the drag-start crash. (The fork's
        //   ListViewport recycles rows in a ring buffer; it never destroys
        //   them, so the hazard is state remap, not destruction — but the
        //   fix is the same: no list mutation while the button is down.)
        //   ModifierKeys::currentModifiers.isAnyMouseButtonDown() is true from
        //   the moment any button goes down until it comes up, so the learn
        // list is frozen for the whole press->release span AND through the
        // drag-image teardown (0.1.14b, field log doc_75129f6c).
        //
        // 0.1.14b lesson: the OLD gate treated a drag as "over" as soon as
        // (anyButtonHeld && draggingSources == 0) was false. For an in-app
        // JUCE drag, MouseInputSource::isDragging() is just
        // "any button down" (juce_MouseInputSourceImpl.h L49-52), so the
        // instant the button comes up BOTH read 0 while the
        // DragImageComponent still lives ~120 ms (fadeOut) + 200 ms (delete
        // timer, juce_DragAndDropContainer.cpp L68/L187-209). The first tick
        // after release then ran refreshLearn(); with live traffic the
        // learned list changes -> updateContent() recycles the learn rows
        // the drag is still tearing down over -> process died ~250 ms after
        // the mouse-up (no DRAG-OP-END, no RUN-END in the field log).
        // isDragAndDropActive() is true exactly while a drag image exists,
        // so it closes that window; refreshLearn() catches up next clean tick.
        const bool anyButtonHeld =
            juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown();
        const int draggingSources =
            juce::Desktop::getInstance().getNumDraggingMouseSources();
        // 0.1.13 field-forensics: heartbeat during any press/drag. The drop
        // target only logs while the pointer is OVER the route table; this
        // covers the span from DRAG-START (row picked up) until the pointer
        // enters the table, and - because it keeps ticking while the button is
        // held - the last heartbeat logged before a crash pins which phase the
        // process died in (pre-table vs in-table vs dropped). Edge-logged on
        // the press/drag transition, then sampled every 120 ms.
        const bool dragActive = anyButtonHeld || draggingSources > 0 ||
                                isDragAndDropActive();
        if (dragActive != lastDragActive_ ||
            (dragActive && juce::Time::currentTimeMillis() - lastDragHeartMs_ >= 120)) {
            if (dragActive && !lastDragActive_)
                fieldLog("TICK-DRAG-START buttonDown=" + juce::String((int)anyButtonHeld)
                         + " dragSrc=" + juce::String(draggingSources));
            lastDragActive_ = dragActive;
            lastDragHeartMs_ = juce::Time::currentTimeMillis();
            if (draggingSources > 0)
                fieldLog("TICK-DRAG buttonDown=" + juce::String((int)anyButtonHeld)
                         + " dragSrc=" + juce::String(draggingSources)
                         + " learnRows=" + juce::String((int)learnModel_.entriesSize())
                         + " discRows=" + juce::String((int)discModel_.entriesSize()));
        }
        // 0.1.14b: defer (never run) refreshLearn() while a drag image is
        // alive - see the guard comment above. Edge-log the deferral so a
        // field log shows the guard fired around a release (then
        // DRAG-OP-END, then the deferred learn lines, in that order).
        if (dragActive) {
            if (!lastLearnDeferred_) {
                lastLearnDeferred_ = true;
                fieldLog("learn-refresh-DEFERRED drag-image alive (0.1.14b guard)");
            }
        } else {
            if (lastLearnDeferred_) lastLearnDeferred_ = false;
            refreshLearn();
        }
    }

    void paint(juce::Graphics& g) override {
        // The editor only paints its FIXED header band (0..headerH). Everything
        // below scrolls inside the Viewport and is drawn by HeddleContent (its
        // own background + section dividers travel with the scroll, #8).
        const int h = HeddleLayout::headerH;
        g.setColour(HeddlePalette::base());
        g.fillRect(0, 0, getWidth(), h);
        // Subtle top gradient over the header band (1px interpolated lines —
        // this JUCE build's Graphics has no brush/gradient fill API).
        const juce::Colour top = HeddlePalette::baseTop();
        const juce::Colour bot = HeddlePalette::base();
        for (int y = 0; y < h; ++y) {
            const float t = (float)y / (float)h;
            const juce::uint8 r  = (juce::uint8)(top.getRed()   + t * (bot.getRed()   - top.getRed()));
            const juce::uint8 gr = (juce::uint8)(top.getGreen() + t * (bot.getGreen() - top.getGreen()));
            const juce::uint8 b  = (juce::uint8)(top.getBlue()  + t * (bot.getBlue()  - top.getBlue()));
            g.setColour(juce::Colour::fromRGB(r, gr, b));
            g.fillRect(0, y, getWidth(), 1);
        }
        // Title-bar accent underline + the divider between the fixed header
        // and the scrollable content.
        g.setColour(HeddlePalette::accent());
        g.fillRoundedRectangle(16, 44, 44, 4, 2.0f);
        g.setColour(HeddlePalette::divider());
        g.fillRect(0, h - 1, getWidth(), 1);
    }

    void resized() override {
        // The editor is a FIXED window (capped at winCapH). Only the header
        // band (title/status/mode/listen/lock) is laid out here; the rest of
        // the controls are children of HeddleContent, which lives inside the
        // Viewport below the band and scrolls when the content outgrows the
        // window (#8).
        if (title_ == nullptr || targetsHdr_ == nullptr ||
            routesHdr_ == nullptr || discLbl_ == nullptr)
            return;

        const int hh = HeddleLayout::headerH;
        // ---- Fixed header band (0 .. headerH) ------------------------------
        title_->setBounds(74, 12, 380, 24);
        status_->setBounds(getWidth() - 332, 14, 316, 18);
        mode_->setBounds(16, 62, 170, 30);
        lockBtn_->setBounds(196, 62, 104, 30);
        apply_->setBounds(getWidth() - 106, 62, 90, 30);
        listenLbl_->setBounds(320, 68, 96, 20);
        listenEd_->setBounds(420, 66, 74, 24);
        hostLbl_->setBounds(512, 68, 92, 20);
        hostEd_->setBounds(612, 66, 96, 24);
        // 0.1.25: the empty strip between the title row and the mode row.
        slotLbl_->setBounds(320, 40, 56, 18);
        slotCombo_->setBounds(380, 38, 56, 22);

        // ---- Scrollable content (viewport below the band) ------------------
        // content_ owns the targets/routes/discover/learn controls; position
        // the viewport to fill the area under the fixed band. The content is
        // already sized by setCounts() (contentH), so if it is taller than
        // the viewport JUCE shows the scrollbars (HeddleViewport re-flows it
        // on every content resize, not just its own).
        viewport_->setBounds(0, hh, getWidth(), getHeight() - hh);
        content_->setSize(HeddleLayout::W, HeddleLayout::contentH(numTargets_, numRows_));

        // Targets block: the rows live inside the inner viewport (host-local
        // coordinates; the viewport applies the scroll offset itself). At
        // most kTgtPanelMax rows are visible, then the panel scrolls.
        const int t0 = HeddleLayout::t0;
        const int tRowH = HeddleLayout::tRowH;
        targetsHdr_->setBounds(16, t0, 360, 16);
        tgtColId_->setBounds(16, t0 + 18, 56, 14);
        tgtColEn_->setBounds(76, t0 + 18, 60, 14);
        tgtColIp_->setBounds(136, t0 + 18, 150, 14);
        tgtColPt_->setBounds(292, t0 + 18, 64, 14);
        const int tvTop = t0 + 36;
        targetsVp_->setBounds(8, tvTop, 416, HeddleLayout::targetsVisibleH(numTargets_));
        targetsHost_->setSize(416, numTargets_ * tRowH + 4);
        for (size_t i = 0; i < targetEn_.size(); ++i) {
            const int y = (int) i * tRowH;
            targetId_[i]->setBounds(16, y + 5, 66, 24);   // 0.1.21: +10 for names
            targetEn_[i]->setBounds(86, y + 4, 44, 20);   // 0.1.21: shifted with the wider ID column
            targetIp_[i]->setBounds(136, y, 150, 24);
            targetPort_[i]->setBounds(292, y, 64, 24);
            targetClr_[i]->setBounds(364, y + 2, 44, 26);
        }
        addTargetBtn_->setBounds(16, tvTop + HeddleLayout::targetsVisibleH(numTargets_) + 8, 110, 28);
        if (regBtn_ != nullptr)
            regBtn_->setBounds(134, tvTop + HeddleLayout::targetsVisibleH(numTargets_) + 8,
                               190, 28);

        // Routes table: one component at r0, height = header + rows (+ pad).
        // The table lays out its own columns/rows (layout() in RouteTable).
        const int r0 = HeddleLayout::r0(numTargets_);
        routesHdr_->setBounds(12, r0 - 30, 700, 16);
        routeTable_->setBounds(0, r0, HeddleLayout::W,
                               HeddleLayout::tableH(numRows_));
        routeTable_->setActiveRows(numRows_);
        addRouteBtn_->setBounds(16, HeddleLayout::addRouteY(numTargets_, numRows_),
                                110, 28);
        if (morphBtn_ != nullptr)
            morphBtn_->setBounds(134, HeddleLayout::addRouteY(numTargets_, numRows_),
                                 140, 28);

        // Discover block + learn panel (both under the routes table).
        const int d0 = HeddleLayout::d0(numTargets_, numRows_);
        learnHdr_->setBounds(688, d0 + 8, 160, 16);
        learnList_->setBounds(688, d0 + 28, 156, 180);   // 3x taller (was 70)
        discHdr_->setBounds(16, d0 + 8, 400, 16);
        discBtn_->setBounds(16, d0 + 32, 120, 30);
        discTgt_->setBounds(152, d0 + 32, 104, 28);
        discList_->setBounds(16, d0 + 70, 300, 180);     // 3x taller (was 70)
        discLbl_->setBounds(332, d0 + 70, 320, 180);
    }

private:

    static juce::String modeLabel(const std::string& m) {
        if (m == "off") return "OFF";
        if (m == "raw" || m == "full") return "RAW";   // "full" = legacy alias
        return "ONLY-CONTROL";
    }
    void cycleMode() {
        if (owner_.cfg_.mode == "off") owner_.cfg_.mode = "only-control";
        else if (owner_.cfg_.mode == "only-control") owner_.cfg_.mode = "raw";
        else owner_.cfg_.mode = "off";   // "raw" (and legacy "full") -> off
    }

    // 0.1.42 (task 00031 D2): "used" (slot-<N>.json exists) gets the filled
    // glyph. Throttled to 1 s -- resyncFromState calls it on the editor
    // tick; saves change existence between ticks.
    void refreshSlotGlyphs() {
        if (slotCombo_ == nullptr) return;
        const uint32_t now = juce::Time::getMillisecondCounter();
        if (now - glyphMs_ < 1000) return;
        glyphMs_ = now;
        for (int n = 0; n <= 99; ++n) {
            const juce::File f(juce::String(
                heddle::paths::controlSlotFile(n).c_str()));
            slotCombo_->setText(
                (f.existsAsFile() ? juce::String::fromUTF8("\xe2\x97\x8f")
                                  : juce::String::fromUTF8("\xe2\x97\x8b"))
                + " " + juce::String(n), n + 1);
        }
    }

    // ---- Value-mapping field helpers --------------------------------------
    // The mapping inputs (arg / in_min / in_max) are free text; an empty or
    // invalid field falls back to the route default so a half-typed row never
    // breaks APPLY. Curves are a closed set, so the combo always yields one.
    static int parseArg(const juce::String& s, int def) {
        const juce::String t = s.trim();
        if (t.isEmpty()) return def;
        if (t[0] == '-' || t[0] == '+') return def;  // negative arg is invalid
        for (int i = 0; i < t.length(); ++i)
            if (!std::isdigit((unsigned char) t[i])) return def;
        return t.getIntValue();
    }
    static double parseDbl(const juce::String& s, double def) {
        const juce::String t = s.trim();
        if (t.isEmpty()) return def;
        bool ok = false;
        for (int i = 0; i < t.length(); ++i) {
            const char c = t[i];
            if (c == '-' || c == '+' || c == '.' || (c >= '0' && c <= '9') ||
                c == 'e' || c == 'E') { ok = true; }
            else return def;
        }
        return ok ? (double) t.getDoubleValue() : def;
    }
    // 0 -> "0", 0.5 -> "0.5", 1 -> "1" (3-decimal format, trailing zeros trimmed).
    static juce::String fmtDbl(double v) {
        juce::String s = juce::String(v, 3);
        while (s.endsWith("0")) s = s.dropLastCharacters(1);
        if (s.endsWith(".")) s = s.dropLastCharacters(1);
        return s;
    }
    // The curve combo offers identity/exp/invexp/scurve (ids 1..4); the enum
    // has an extra `linear` alias at index 1, so the id<->enum mapping is
    // explicit rather than an offset.
    static ProxyCurve curveFromId(int id) {
        switch (id) {
            case 2: return ProxyCurve::exp;
            case 3: return ProxyCurve::invexp;
            case 4: return ProxyCurve::scurve;
            case 1:
            default: return ProxyCurve::identity;
        }
    }
    static int idFromCurve(ProxyCurve c) {
        switch (c) {
            case ProxyCurve::exp: return 2;
            case ProxyCurve::invexp: return 3;
            case ProxyCurve::scurve: return 4;
            case ProxyCurve::linear:
            case ProxyCurve::identity:
            default: return 1;
        }
    }
    // 00040(a): fill a route's slot/param (or cmd/cmdArg) from the row's
    // SLOT/PARAM fields. A SLOT value starting with '/' is a COMMAND address
    // (slot tokens never start with '/', so the distinction is unambiguous):
    // it becomes ProxyRoute::cmd and PARAM becomes the fixed cmdArg.
    static void applySlotParam(const juce::String& slot,
                               const juce::String& param, ProxyRoute& r) {
        if (slot.startsWith("/")) {
            r.cmd = slot.toStdString();
            r.cmdArg = param.toStdString();
        } else {
            r.slot = slot.toStdString();
            r.param = param.toStdString();
        }
    }

    // ---- Shared control styling -------------------------------------------
    // Fonts are deliberately bigger and higher-contrast than 0.1.8: 9pt faint
    // labels on #171b21 were unreadable, and the list text was the same.
    static void styleFaintLabel(juce::Label* l) {
        l->setFont(hf(12.6f, juce::Font::bold));  // +20% (was 10.5)
        l->setColour(juce::Label::textColourId, HeddlePalette::textDim());
    }
    static void styleInput(juce::TextEditor* e) {
        // #4 fix: setFont() alone does NOT re-style text that was already
        // inserted — the section keeps the font it was added with, so a field
        // filled before its font was applied (or resized by a re-layout) shows
        // pre-existing text at the old size while newly typed characters use
        // the new one (the "little 0" bug). applyFontToAllText() re-styles
        // every section with the current font.
        e->setFont(hf(16.2f));   // +20% (was 13.5)
        e->applyFontToAllText(hf(16.2f));
        e->setColour(juce::TextEditor::textColourId, HeddlePalette::text());
        e->setColour(juce::TextEditor::backgroundColourId, HeddlePalette::panel());
        e->setColour(juce::TextEditor::highlightColourId, HeddlePalette::panelFocus());
    }
    static void styleCombo(juce::ComboBox* c) {
        // The combo font comes from the LookAndFeel (V4 default):
        // min(16, height*0.85) = ~15.6pt for our 26-28px combos, already the
        // +20% size — this fork's ComboBox has no setFont to override it.
        c->setColour(juce::ComboBox::textColourId, HeddlePalette::text());
        c->setColour(juce::ComboBox::outlineColourId, HeddlePalette::panelFocus());
        c->setColour(juce::ComboBox::backgroundColourId, HeddlePalette::panel());
        c->setColour(juce::ComboBox::buttonColourId, HeddlePalette::panelFocus());
        c->setColour(juce::ComboBox::arrowColourId, HeddlePalette::textDim());
        c->setColour(juce::ComboBox::focusedOutlineColourId, HeddlePalette::accent());
    }
    static void styleList(juce::ListBox* l) {
        l->setColour(juce::ListBox::backgroundColourId, HeddlePalette::listBg());
        l->setColour(juce::ListBox::outlineColourId, HeddlePalette::panelFocus());
        l->setColour(juce::ListBox::textColourId, HeddlePalette::text());
    }

    // ---- Dynamic target + route tables (add / remove / sizing) -----------
    // Keep every target dropdown (route TGT combos + the DISCOVER combo) in
    // sync with the live target rows. Row i always offers t0..t(i-1), so the
    // dropdowns only ever point at rows that exist; the 4 Hz timer applies the
    // same rule, so a stale selection is self-correcting.
    // 0.1.28 (user spec): the dropdowns refer to targets by NAME ("test 1"),
    // not the old t<N> ids. The selection VALUE stays the 1-based row index,
    // so routing/commit logic is untouched; "t<N>" remains the fallback for
    // a target that has no name yet.
    juce::String tgtItemText(int k) const {
        return (k >= 0 && k < (int) targetNames_.size() && !targetNames_[k].isEmpty())
                   ? targetNames_[k]
                   : "t" + juce::String(k);
    }
    void rebuildTargetItems() {
        for (size_t i = 0; i < routeTgt_.size(); ++i) {
            const int sel = routeTgt_[i]->getSelectedId();
            routeTgt_[i]->clear(juce::dontSendNotification);
            for (int k = 0; k < (int) targetEn_.size(); ++k)
                routeTgt_[i]->addItem(tgtItemText(k), k + 1);
            routeTgt_[i]->setSelectedId(juce::jlimit(1, (int) targetEn_.size(), sel),
                                        juce::dontSendNotification);
        }
        const int dSel = discTgt_->getSelectedId();
        discTgt_->clear(juce::dontSendNotification);
        for (int k = 0; k < (int) targetEn_.size(); ++k)
            discTgt_->addItem(tgtItemText(k), k + 1);
        discTgt_->setSelectedId(juce::jlimit(1, (int) targetEn_.size(), dSel),
                                juce::dontSendNotification);
    }
    // Append an empty target row.
    void addTargetRow() {
        targetId_.push_back(new juce::Label("tid" + juce::String(targetId_.size()),
                                            "t" + juce::String(targetId_.size())));
        auto* idL = targetId_.back();
        idL->setFont(hf(12.6f, juce::Font::bold));
        idL->setColour(juce::Label::textColourId, HeddlePalette::textDim());
        idL->setJustificationType(juce::Justification::centred);
        targetsHost_->addAndMakeVisible(idL);
        targetEn_.push_back(new juce::ToggleButton("te" + juce::String(targetEn_.size())));
        auto* en = targetEn_.back();
        en->setButtonText("ON");
        en->setToggleState(true, juce::dontSendNotification);
        en->setClickingTogglesState(true);
        en->setColour(juce::ToggleButton::textColourId, HeddlePalette::text());
        en->setColour(juce::ToggleButton::tickColourId, HeddlePalette::accent());
        targetsHost_->addAndMakeVisible(en);
        targetIp_.push_back(new juce::TextEditor("ti" + juce::String(targetIp_.size())));
        targetIp_.back()->setJustification(juce::Justification::centredLeft);
        styleInput(targetIp_.back());
        targetsHost_->addAndMakeVisible(targetIp_.back());
        targetPort_.push_back(new juce::TextEditor("tp" + juce::String(targetPort_.size())));
        targetPort_.back()->setJustification(juce::Justification::centredLeft);
        styleInput(targetPort_.back());
        targetsHost_->addAndMakeVisible(targetPort_.back());
        // The button resolves its row at CLICK time (pointer lookup) instead
        // of capturing the index: after any removal the rows below shift up
        // and a captured index would be stale (wrong row deleted / no-op).
        auto* txBtn = new HeddleButton("tx" + juce::String(targetClr_.size()), "x",
                                       HeddleButton::Kind::Neutral);
        txBtn->onClick = [this, txBtn] {
            if (locked_) return;
            for (size_t r = 0; r < targetClr_.size(); ++r)
                if (targetClr_[r] == txBtn) { removeTargetRow((int) r); break; }
        };
        targetClr_.push_back(txBtn);
        targetsHost_->addAndMakeVisible(txBtn);
        targetNames_.push_back(juce::String());   // 0.1.19: registry name slot
        ++numTargets_;
        refreshLayout();
        status_->setText("target row added - press APPLY", juce::dontSendNotification);
    }
    // Remove a target row: destroy its controls and shift the rows below up
    // (each keeps its contents). Routes pointing at removed/higher indexes
    // are clamped on APPLY.
    void removeTargetRow(int row) {
        if (row < 0 || row >= (int) targetEn_.size()) return;
        if (targetNames_.size() < targetEn_.size())
            targetNames_.resize(targetEn_.size(), juce::String());
        for (int i = row; i + 1 < (int) targetEn_.size(); ++i) {
            const bool en = targetEn_[i + 1]->getToggleState();
            const juce::String ip = targetIp_[i + 1]->getText();
            const juce::String pt = targetPort_[i + 1]->getText();
            targetEn_[i]->setToggleState(en, juce::dontSendNotification);
            targetIp_[i]->setText(ip);
            targetPort_[i]->setText(pt);
            targetNames_[i] = targetNames_[i + 1];   // 0.1.19
        }
        delete targetId_.back();
        delete targetEn_.back();
        delete targetIp_.back();
        delete targetPort_.back();
        delete targetClr_.back();
        targetId_.pop_back();
        targetEn_.pop_back();
        targetIp_.pop_back();
        targetPort_.pop_back();
        targetClr_.pop_back();
        targetNames_.pop_back();
        if (numTargets_ > 0) --numTargets_;
        // Renumber/rename the ID labels (0.1.21: via setTargetLabel, names
        // keep their full-name tooltips after shifts).
        for (size_t i = 0; i < targetId_.size(); ++i)
            setTargetLabel((int) i);
        refreshLayout();
        status_->setText("target row removed - press APPLY", juce::dontSendNotification);
    }
    // Re-layout everything after a row was added/removed. The window stays
    // capped; growing the content beyond it just shows the viewport's
    // scrollbars (HeddleViewport re-flows on the content resize).
    void refreshLayout() {
        rebuildTargetItems();
        content_->setCounts(numTargets_, numRows_);
        resized();
    }
    // Set every control of route row `row` from a config route (defaults if
    // null) — shared by ctor fill, ADD ROUTE and remove-row shifting.
    void setRouteRow(int row, const ProxyRoute* r) {
        // 0.1.30: "/" is the empty-row serialization (parse requires the
        // leading slash) -- never show it in the widget.
        const juce::String srcTxt = r ? jstr(r->srcAddr) : juce::String();
        routeSrc_[row]->setText(srcTxt == "/" ? juce::String() : srcTxt);
        const int tN = std::max(1, (int) targetEn_.size());
        routeTgt_[row]->setSelectedId(r ? juce::jlimit(1, tN, r->targetIdx + 1) : 1,
                                      juce::dontSendNotification);
        // 00040(a): command route -> the SLOT column shows the command
        // address (amber cue), PARAM the fixed arg.
        routeSlot_[row]->setText(r ? jstr(r->cmd.empty() ? r->slot : r->cmd)
                                   : juce::String());
        routeSlot_[row]->setColour(juce::TextEditor::textColourId,
                                   (r && !r->cmd.empty())
                                       ? juce::Colour(0xffe0a640)
                                       : HeddlePalette::text());
        routeParam_[row]->setText(r ? jstr(r->cmd.empty() ? r->param : r->cmdArg)
                                    : juce::String());
        routeArg_[row]->setText(r ? juce::String(r->arg) : juce::String("0"));
        routeMin_[row]->setText(r ? fmtDbl(r->inMin) : juce::String("0"));
        routeMax_[row]->setText(r ? fmtDbl(r->inMax) : juce::String("1"));
        routeCurve_[row]->setSelectedId(r ? idFromCurve(r->curve) : 1,
                                        juce::dontSendNotification);
        routeK_[row]->setText(r ? fmtDbl(r->curvature) : juce::String("1"));
    }
    // Create ONE route row (its 10 controls, registered with the table,
    // which also creates the row's # index label). `r` seeds the values
    // (null = defaults). Mirrors addTargetRow — the route table is a
    // resizable std::vector, unbounded like the core's
    // std::vector<ProxyRoute>.
    void buildRouteRow(const ProxyRoute* r) {
        const int i = numRows_;
        routeSrc_.push_back(new juce::TextEditor("rs" + juce::String(i)));
        routeSrc_.back()->setText(r ? jstr(r->srcAddr) : juce::String());
        routeSrc_.back()->setJustification(juce::Justification::centredLeft);
        styleInput(routeSrc_.back());
        routeTable_->rowsHost()->addAndMakeVisible(routeSrc_.back());

        routeTgt_.push_back(new juce::ComboBox("rt" + juce::String(i)));
        const int tN = std::max(1, (int) targetEn_.size());
        for (int k = 0; k < tN; ++k)
            routeTgt_.back()->addItem(tgtItemText(k), k + 1);   // 0.1.29: names
        routeTgt_.back()->setSelectedId(r ? juce::jlimit(1, tN, r->targetIdx + 1) : 1,
                                        juce::dontSendNotification);
        styleCombo(routeTgt_.back());
        routeTable_->rowsHost()->addAndMakeVisible(routeTgt_.back());

        routeSlot_.push_back(new juce::TextEditor("ro" + juce::String(i)));
        // 00040(a): command route -> SLOT column shows the command address
        // (amber cue), PARAM the fixed arg (styleInput resets the colour,
        // so the cue is applied after it).
        routeSlot_.back()->setText(r ? jstr(r->cmd.empty() ? r->slot : r->cmd)
                                     : juce::String());
        routeSlot_.back()->setJustification(juce::Justification::centredLeft);
        styleInput(routeSlot_.back());
        if (r && !r->cmd.empty())
            routeSlot_.back()->setColour(juce::TextEditor::textColourId,
                                         juce::Colour(0xffe0a640));
        routeTable_->rowsHost()->addAndMakeVisible(routeSlot_.back());

        routeParam_.push_back(new juce::TextEditor("rp" + juce::String(i)));
        routeParam_.back()->setText(r ? jstr(r->cmd.empty() ? r->param : r->cmdArg)
                                      : juce::String());
        routeParam_.back()->setJustification(juce::Justification::centredLeft);
        styleInput(routeParam_.back());
        routeTable_->rowsHost()->addAndMakeVisible(routeParam_.back());

        // Value mapping for this route (ARG / MIN / MAX / CURVE / K).
        routeArg_.push_back(new juce::TextEditor("ra" + juce::String(i)));
        routeArg_.back()->setText(r ? juce::String(r->arg) : juce::String("0"));
        routeArg_.back()->setJustification(juce::Justification::centred);
        styleInput(routeArg_.back());
        routeTable_->rowsHost()->addAndMakeVisible(routeArg_.back());

        routeMin_.push_back(new juce::TextEditor("rm" + juce::String(i)));
        routeMin_.back()->setText(r ? fmtDbl(r->inMin) : juce::String("0"));
        routeMin_.back()->setJustification(juce::Justification::centred);
        styleInput(routeMin_.back());
        routeTable_->rowsHost()->addAndMakeVisible(routeMin_.back());

        routeMax_.push_back(new juce::TextEditor("rxm" + juce::String(i)));
        routeMax_.back()->setText(r ? fmtDbl(r->inMax) : juce::String("1"));
        routeMax_.back()->setJustification(juce::Justification::centred);
        styleInput(routeMax_.back());
        routeTable_->rowsHost()->addAndMakeVisible(routeMax_.back());

        routeCurve_.push_back(new juce::ComboBox("rc" + juce::String(i)));
        static const char* kCurveNames[] = {"identity", "exp", "invexp", "scurve"};
        for (int c = 0; c < 4; ++c)
            routeCurve_.back()->addItem(kCurveNames[c], c + 1);
        routeCurve_.back()->setSelectedId(
            r ? juce::jlimit(1, 4, idFromCurve(r->curve)) : 1,
            juce::dontSendNotification);
        styleCombo(routeCurve_.back());
        routeTable_->rowsHost()->addAndMakeVisible(routeCurve_.back());

        // K: scurve curvature (#7). 0 = straight S (smoothstep once),
        // 1 = default, >1 = doubled smoothstep (sharper knee).
        routeK_.push_back(new juce::TextEditor("rk" + juce::String(i)));
        routeK_.back()->setText(r ? fmtDbl(r->curvature) : juce::String("1"));
        routeK_.back()->setJustification(juce::Justification::centred);
        styleInput(routeK_.back());
        routeTable_->rowsHost()->addAndMakeVisible(routeK_.back());

        // The button resolves its row at CLICK time (pointer lookup) instead
        // of capturing the index: after any removal the rows below shift up
        // and a captured index would be stale (wrong row deleted / no-op).
        auto* txBtn = new HeddleButton("rx" + juce::String(i), "x",
                                       HeddleButton::Kind::Neutral);
        txBtn->onClick = [this, txBtn] {
            if (locked_) return;
            for (size_t rw = 0; rw < routeClr_.size(); ++rw)
                if (routeClr_[rw] == txBtn) { removeRouteRow((int) rw); break; }
        };
        routeClr_.push_back(txBtn);
        routeTable_->rowsHost()->addAndMakeVisible(txBtn);

        routeTable_->pushRow(routeSrc_.back(), routeTgt_.back(), routeSlot_.back(),
                             routeParam_.back(), routeArg_.back(), routeMin_.back(),
                             routeMax_.back(), routeCurve_.back(), routeK_.back(),
                             routeClr_.back());
        ++numRows_;
    }
    // Append a new (empty) route row. The table is a resizable std::vector —
    // no cap, no pre-built spares (the core's std::vector<ProxyRoute> is
    // unbounded, so the editor matches it).
    void addRouteRow() {
        buildRouteRow(nullptr);
        refreshLayout();
        status_->setText("route row added - press APPLY", juce::dontSendNotification);
    }
    // Remove a row: shift the rows below it up (each keeps its contents),
    // then DESTROY the vacated last row's controls (a hidden-but-present
    // control would linger on screen — the "ghost row" bug) and shrink the
    // vectors. The # index labels are renumbered for the shifted rows.
    void removeRouteRow(int row) {
        if (row < 0 || row >= numRows_) return;
        for (int i = row; i + 1 < numRows_; ++i) {
            const ProxyRoute tmp = routeRowAt(i + 1);
            setRouteRow(i, &tmp);
        }
        delete routeSrc_.back();   routeSrc_.pop_back();
        delete routeTgt_.back();   routeTgt_.pop_back();
        delete routeSlot_.back();  routeSlot_.pop_back();
        delete routeParam_.back(); routeParam_.pop_back();
        delete routeArg_.back();   routeArg_.pop_back();
        delete routeMin_.back();   routeMin_.pop_back();
        delete routeMax_.back();   routeMax_.pop_back();
        delete routeCurve_.back(); routeCurve_.pop_back();
        delete routeK_.back();     routeK_.pop_back();
        delete routeClr_.back();   routeClr_.pop_back();
        routeTable_->popRow();
        --numRows_;
        routeTable_->renumberIndex();
        refreshLayout();
        status_->setText("route row removed - press APPLY", juce::dontSendNotification);
    }
    // 0.1.30: grip drag -> move a row. Reads every row into temp ProxyRoutes,
    // moves one, writes back via setRouteRow; the 4 Hz snapshot tick then
    // persists (readInputs keeps filled rows positional), APPLY routes live.
    void commitReorder(int from, int to) {
        if (locked_ || from < 0 || to < 0 || from >= numRows_ || to >= numRows_
            || from == to)
            return;
        std::vector<ProxyRoute> rows((size_t) numRows_);
        for (int i = 0; i < numRows_; ++i) {
            ProxyRoute& r = rows[(size_t) i];
            const juce::String src = routeSrc_[i]->getText().trim();
            r.srcAddr = src.isEmpty() ? "/"
                                      : (src.startsWith("/") ? src.toStdString()
                                                             : ("/" + src).toStdString());
            r.targetIdx = routeTgt_[i]->getSelectedId() - 1;   // readInputs clamps
            applySlotParam(routeSlot_[i]->getText().trim(),
                           routeParam_[i]->getText().trim(), r);
            r.arg = parseArg(routeArg_[i]->getText(), 0);
            r.inMin = parseDbl(routeMin_[i]->getText(), 0.0);
            r.inMax = parseDbl(routeMax_[i]->getText(), 1.0);
            r.curve = curveFromId(routeCurve_[i]->getSelectedId());
            r.curvature = parseDbl(routeK_[i]->getText(), 1.0);
        }
        const ProxyRoute mv = rows[(size_t) from];
        rows.erase(rows.begin() + from);
        rows.insert(rows.begin() + to, mv);
        for (int i = 0; i < numRows_; ++i) setRouteRow(i, &rows[(size_t) i]);
        routeTable_->renumberIndex();
        refreshLayout();
        status_->setText("route row moved - press APPLY to route it live",
                         juce::dontSendNotification);
    }
    // Read a row's controls back into a ProxyRoute (used when shifting).
    ProxyRoute routeRowAt(int i) {
        ProxyRoute r;
        const juce::String src = routeSrc_[i]->getText().trim();
        const juce::String slot = routeSlot_[i]->getText().trim();
        const juce::String param = routeParam_[i]->getText().trim();
        r.srcAddr = src.isEmpty() ? std::string()
                                  : (src.startsWith("/") ? src : ("/" + src)).toStdString();
        int ti = routeTgt_[i]->getSelectedId() - 1;
        if (ti < 0) ti = 0;
        r.targetIdx = ti;
        applySlotParam(slot, param, r);
        r.arg = parseArg(routeArg_[i]->getText(), 0);
        r.inMin = parseDbl(routeMin_[i]->getText(), 0.0);
        r.inMax = parseDbl(routeMax_[i]->getText(), 1.0);
        r.curve = curveFromId(routeCurve_[i]->getSelectedId());
        r.curvature = parseDbl(routeK_[i]->getText(), 1.0);
        return r;
    }

    // 0.1.19: discover heddle-hosts from the registry host table and append
    // every live host that is not yet a target (dedup by ip+port; the registry
    // only knows local hosts, so they append as 127.0.0.1). The rack config's
    // name labels the row; APPLY (the usual commit) routes with them.
    void discoverFromRegistry() {
        if (locked_) return;
        // Keep the name vector in lockstep with the rows (every creation path
        // pushes; a mismatch would index out of bounds).
        if (targetNames_.size() < targetPort_.size())
            targetNames_.resize(targetPort_.size(), juce::String());
        const std::vector<RegHost> hosts = enumerateHostEntries();
        // 0.1.22: sweep stale entries (a host killed/crashed never removed
        // its row) so dead hosts can never show up as targets again.
        for (const auto& h : hosts)
            if (!h.alive) {
                removeRegistryEntry(h.prefix);
                fieldLog("reg-discover: swept dead entry " + jstr(h.prefix)
                         + " (pid " + juce::String((long) h.pid) + ")");
            }
        if (hosts.empty()) {
            status_->setText("no live hosts in the registry host table",
                             juce::dontSendNotification);
            fieldLog("reg-discover: no live hosts");
            return;
        }
        int added = 0;
        juce::String names;
        juce::String ports;
        for (const auto& h : hosts) {
            if (h.port <= 0 || !h.alive) continue;
            bool known = false;
            for (size_t i = 0; i < targetPort_.size(); ++i) {
                const juce::String ip = targetIp_[i]->getText().trim();
                if ((ip.isEmpty() || ip == "127.0.0.1")
                    && targetPort_[i]->getText().getIntValue() == h.port) {
                    known = true;
                    break;
                }
            }
            if (known) continue;
            addTargetRow();
            const size_t r = targetPort_.size() - 1;
            targetIp_[r]->setText("127.0.0.1", juce::dontSendNotification);
            targetPort_[r]->setText(juce::String(h.port), juce::dontSendNotification);
            targetNames_[r] = juce::String(h.name.c_str());
            setTargetLabel((int) r);
            // 0.1.22: full identity in the tooltip (the narrow column clips
            // long names; the pid lets the user match Task Manager).
            targetId_[r]->setTooltip((targetNames_[r].isEmpty()
                                          ? juce::String("host")
                                          : targetNames_[r])
                                         + " | port " + juce::String(h.port)
                                         + " | pid " + juce::String((long) h.pid)
                                         + " | " + jstr(h.prefix));
            if (!ports.isEmpty()) ports << ", ";
            ports << juce::String(h.port);
            if (!names.isEmpty()) names << ", ";
            names << (targetNames_[r].isEmpty()
                          ? "t" + juce::String((int)r)
                          : targetNames_[r]);
            ++added;
        }
        if (added > 0) {
            readInputs();
            refreshLayout();
            status_->setText(juce::String(added) + " host(s) added (ports: "
                                 + ports + ") - press APPLY",
                             juce::dontSendNotification);
        } else {
            status_->setText("no live hosts to append (all listed or swept)",
                             juce::dontSendNotification);
        }
        {
            juce::String dump;
            for (const auto& h : hosts) {
                if (!dump.isEmpty()) dump << " | ";
                dump << (h.name.empty() ? jstr(h.prefix) : jstr(h.name))
                     << ":" << h.port << "/pid" << (long) h.pid
                     << (h.alive ? " live" : " DEAD");
            }
            rebuildTargetItems();   // 0.1.28: combos show the new names
            fieldLog("reg-discover: table=[" + dump + "] appended="
                     + juce::String(added) + " [" + names + "]");
        }
    }

    // 0.1.22: rebuild every field from owner_.cfg_ after a state load (the
    // DAW may apply state while this editor is already open -- without the
    // resync the 4 Hz snapshot tick would readInputs() the STALE rows over
    // the restored config). PUBLIC: called out-of-line by the processor.
    public:
    void resyncFromState() {
        // 0.1.29: cfg_ snapshot under the lock; ALL widget work stays on
        // this (message) thread.
        ProxyConfig c;
        {
            std::lock_guard<std::mutex> g(owner_.cfgMtx_);
            c = owner_.cfg_;
        }
        // 0.1.29: the exact row counts ride in the config -- a table with
        // extra EMPTY rows reopens with those rows, not just the filled ones.
        const int wantR = std::max(c.routeRows, (int) c.routes.size());
        const int wantT = std::max(c.targetRows, (int) c.targets.size());
        // Targets: exact row count, then rewrite each row from cfg.
        while ((int) targetEn_.size() > wantT)
            removeTargetRow((int) targetEn_.size() - 1);
        while ((int) targetEn_.size() < wantT)
            addTargetRow();
        for (size_t i = 0; i < c.targets.size(); ++i) {
            targetIp_[i]->setText(jstr(c.targets[i].ip), juce::dontSendNotification);
            targetPort_[i]->setText(juce::String(c.targets[i].port), juce::dontSendNotification);
            targetEn_[i]->setToggleState(c.targets[i].enabled, juce::dontSendNotification);
            targetNames_[i] = jstr(c.targets[i].name);
            setTargetLabel((int) i);
        }
        // 0.1.29: recorded-but-empty target rows (beyond the filled ones).
        for (size_t i = c.targets.size(); i < (size_t) wantT; ++i) {
            targetIp_[i]->setText(juce::String(), juce::dontSendNotification);
            targetPort_[i]->setText(juce::String(), juce::dontSendNotification);
            targetEn_[i]->setToggleState(true, juce::dontSendNotification);
            if (i < targetNames_.size()) targetNames_[i] = juce::String();
            setTargetLabel((int) i);
        }
        // Routes: fill the existing rows (empty rows stay empty -- readInputs
        // filters them); grow to the RECORDED row count (0.1.29).
        while (numRows_ < wantR) addRouteRow();
        for (int i = 0; i < numRows_; ++i) {
            if (i < (int) c.routes.size()) {
                const ProxyRoute& r = c.routes[(size_t) i];
                // "/" is how an empty row serializes (parse requires a
                // leading '/'); show it as empty again.
                routeSrc_[i]->setText(r.srcAddr == "/" ? juce::String()
                                                       : jstr(r.srcAddr),
                                      juce::dontSendNotification);
                routeTgt_[i]->setSelectedId(r.targetIdx + 1, juce::dontSendNotification);
                routeSlot_[i]->setText(jstr(r.slot), juce::dontSendNotification);
                routeParam_[i]->setText(jstr(r.param), juce::dontSendNotification);
                routeArg_[i]->setText(juce::String(r.arg), juce::dontSendNotification);
                routeMin_[i]->setText(juce::String(r.inMin), juce::dontSendNotification);
                routeMax_[i]->setText(juce::String(r.inMax), juce::dontSendNotification);
                routeCurve_[i]->setSelectedId(idFromCurve(r.curve), juce::dontSendNotification);
                routeK_[i]->setText(juce::String(r.curvature), juce::dontSendNotification);
            } else {
                routeSrc_[i]->setText(juce::String(), juce::dontSendNotification);
                routeTgt_[i]->setSelectedId(1, juce::dontSendNotification);
                routeSlot_[i]->setText(juce::String(), juce::dontSendNotification);
                routeParam_[i]->setText(juce::String(), juce::dontSendNotification);
                routeArg_[i]->setText(juce::String(), juce::dontSendNotification);
                routeMin_[i]->setText(juce::String(), juce::dontSendNotification);
                routeMax_[i]->setText(juce::String(), juce::dontSendNotification);
                routeCurve_[i]->setSelectedId(1, juce::dontSendNotification);
                routeK_[i]->setText(juce::String(), juce::dontSendNotification);
            }
        }
        // Slot display (0.1.42 D2): the ComboBox is the surface; the
        // parameter stays the source of truth. Glyphs refresh on this tick.
        if (slotCombo_ != nullptr && owner_.slotParam_ != nullptr) {
            refreshSlotGlyphs();
            const int want = juce::jlimit(0, 99, (int) owner_.slotParam_->get());
            if (slotCombo_->getSelectedId() != want + 1)
                slotCombo_->setSelectedId(want + 1, juce::dontSendNotification);
        }
        // Listen fields.
        listenEd_->setText(juce::String(c.listenPort), juce::dontSendNotification);
        hostEd_->setText(jstr(c.listenHost), juce::dontSendNotification);
        // Snapshot NOW so the next 4 Hz tick is a no-op until the user edits.
        lastSnap_ = fieldSnapshot();
        refreshLayout();
        owner_.storeSettingsFile();   // 0.1.24: file mirrors loaded state
        rebuildTargetItems();   // 0.1.28: combos show restored names
        fieldLog("resync: editor rebuilt from state ("
                 + juce::String((int) c.targets.size()) + " target(s), "
                 + juce::String((int) c.routes.size()) + " route(s))");
    }

    private:
    // 0.1.21: set a target row's ID label -- the chain name when known (full
    // name in the tooltip; the column is narrow), "t<N>" otherwise.
    void setTargetLabel(int row) {
        if (row < 0 || row >= (int) targetId_.size()) return;
        const bool named = row < (int) targetNames_.size()
                        && !targetNames_[row].isEmpty();
        targetId_[row]->setText(named ? targetNames_[row]
                                      : "t" + juce::String(row),
                                juce::dontSendNotification);
        targetId_[row]->setTooltip(named ? targetNames_[row] : juce::String());
    }

    // Copy editor field values into owner_.cfg_ (targets + routes + listen).
    void readInputs() {
        heddle::CpScope _cpRI(cpctl::S.readIn);
        std::string err;
        int port = listenEd_->getText().getIntValue();
        if (port > 0 && port <= 65535) owner_.cfg_.listenPort = port;
        // Listen host: empty field = all interfaces (0.0.0.0).
        const juce::String h = hostEd_->getText().trim();
        owner_.cfg_.listenHost = h.isEmpty() ? "0.0.0.0" : h.toStdString();

        // Targets: rebuild from the live rows (a row is present if it has an
        // ip or port value).
        std::vector<ProxyTarget> ts;
        for (size_t i = 0; i < targetEn_.size(); ++i) {
            const juce::String ip = targetIp_[i]->getText().trim();
            const int p = targetPort_[i]->getText().getIntValue();
            if (ip.isEmpty() && p <= 0) continue;
            ProxyTarget t;
            t.ip = ip.toStdString();
            t.port = p;
            t.enabled = targetEn_[i]->getToggleState();
            if (i < targetNames_.size())
                t.name = targetNames_[i].toStdString();   // 0.1.20: label -> state
            if (!t.ip.empty() && t.port > 0) ts.push_back(std::move(t));
        }
        // 0.1.29: cfg_ mutations under the lock (host-thread state loads
        // write it too); the routes loop clamps against the NEW target
        // count. Scoped block: the lock is RELEASED before the file write.
        {
            std::lock_guard<std::mutex> _cfgG(owner_.cfgMtx_);
        owner_.cfg_.targets = std::move(ts);

        // Routes: keep the target index but clamp it to the rebuilt target
        // count (removing a target may invalidate a route's target index).
        std::vector<ProxyRoute> rs;
        for (int i = 0; i < numRows_; ++i) {
            const juce::String src = routeSrc_[i]->getText().trim();
            const juce::String slot = routeSlot_[i]->getText().trim();
            const juce::String param = routeParam_[i]->getText().trim();
            if (src.isEmpty() && slot.isEmpty() && param.isEmpty()) continue;
            ProxyRoute r;
            r.srcAddr = src.startsWith("/") ? src.toStdString() : ("/" + src).toStdString();
            int ti = routeTgt_[i]->getSelectedId() - 1;
            if (ti < 0) ti = 0;
            if (ti >= (int) owner_.cfg_.targets.size())
                ti = std::max(0, (int) owner_.cfg_.targets.size() - 1);
            r.targetIdx = ti;
            applySlotParam(slot, param, r);
            // Value mapping (empty/invalid field -> route default).
            r.arg = parseArg(routeArg_[i]->getText(), 0);
            r.inMin = parseDbl(routeMin_[i]->getText(), 0.0);
            r.inMax = parseDbl(routeMax_[i]->getText(), 1.0);
            r.curve = curveFromId(routeCurve_[i]->getSelectedId());
            r.curvature = parseDbl(routeK_[i]->getText(), 1.0);
            // 00040(a): command routes (cmd set, slot/param empty) are kept
            // too -- validate() accepts them.
            if (!r.cmd.empty() || (!r.slot.empty() && !r.param.empty()))
                rs.push_back(std::move(r));
        }
        owner_.cfg_.routes = std::move(rs);
        // 0.1.29: the exact editor row counts ride along (empty rows can't
        // live in cfg_.routes -- they would fail validate()).
        owner_.cfg_.routeRows = numRows_;
        owner_.cfg_.targetRows = (int) targetEn_.size();
        }   // _cfgG scope ends here -- lock released
        (void) err;
        // 0.1.24: every committed edit persists to the settings file (the
        // DAW may never return state -- see loadSettingsFile).
        owner_.storeSettingsFile();
    }

    void buildTargets() {
        targetsHdr_ = new juce::Label("th", "TARGETS");
        styleFaintLabel(targetsHdr_);
        content_->addAndMakeVisible(targetsHdr_);
        // The target rows live in an INNER viewport: at most
        // kTgtPanelMax rows are visible, then the panel scrolls (the
        // user's spec). The column headers stay fixed above it.
        targetsHost_ = new juce::Component("thost");
        targetsVp_ = new juce::Viewport("tvp");
        targetsVp_->getVerticalScrollBar().setColour(juce::ScrollBar::thumbColourId,
                                                     HeddlePalette::panelFocus());
        targetsVp_->getVerticalScrollBar().setColour(juce::ScrollBar::trackColourId,
                                                     HeddlePalette::baseTop());
        targetsVp_->setViewedComponent(targetsHost_, false);
        content_->addAndMakeVisible(targetsVp_);
        tgtColId_ = new juce::Label("tci2", "ID");
        styleFaintLabel(tgtColId_);
        content_->addAndMakeVisible(tgtColId_);
        tgtColEn_ = new juce::Label("tce", "ON");
        styleFaintLabel(tgtColEn_);
        content_->addAndMakeVisible(tgtColEn_);
        tgtColIp_ = new juce::Label("tci", "HOST / IP");
        styleFaintLabel(tgtColIp_);
        content_->addAndMakeVisible(tgtColIp_);
        tgtColPt_ = new juce::Label("tcp", "PORT");
        styleFaintLabel(tgtColPt_);
        content_->addAndMakeVisible(tgtColPt_);
        // Target ID labels (t0, t1, ...) sit on the left of each row inside
        // the host; they travel with the scroll. Rows are created on demand,
        // so the labels are created with them (see addTargetRow/build loop).
        // One live row per stored target (0.1.20: EXACT stored count --
        // zero allowed); ADD TARGET appends more.
        for (int i = 0; i < numTargets_; ++i) {
            targetId_.push_back(new juce::Label("tid" + juce::String(i), "t" + juce::String(i)));
            auto* idL = targetId_.back();
            idL->setFont(hf(12.6f, juce::Font::bold));
            idL->setColour(juce::Label::textColourId, HeddlePalette::textDim());
            idL->setJustificationType(juce::Justification::centred);
            targetsHost_->addAndMakeVisible(idL);
            targetEn_.push_back(new juce::ToggleButton("te" + juce::String(i)));
            auto* en = targetEn_.back();
            en->setButtonText("ON");
            en->setToggleState(owner_.cfg_.targets.size() > i ? owner_.cfg_.targets[i].enabled : true,
                               juce::dontSendNotification);
            en->setClickingTogglesState(true);
            en->setColour(juce::ToggleButton::textColourId, HeddlePalette::text());
            en->setColour(juce::ToggleButton::tickColourId, HeddlePalette::accent());
            en->onClick = [this, i] { (void) i; };
            targetsHost_->addAndMakeVisible(en);
            targetIp_.push_back(new juce::TextEditor("ti" + juce::String(i)));
            targetIp_.back()->setJustification(juce::Justification::centredLeft);
            styleInput(targetIp_.back());
            targetsHost_->addAndMakeVisible(targetIp_.back());
            targetPort_.push_back(new juce::TextEditor("tp" + juce::String(i)));
            targetPort_.back()->setJustification(juce::Justification::centredLeft);
            styleInput(targetPort_.back());
            targetsHost_->addAndMakeVisible(targetPort_.back());
            if (owner_.cfg_.targets.size() > i) {
                targetIp_.back()->setText(jstr(owner_.cfg_.targets[i].ip));
                targetPort_.back()->setText(juce::String(owner_.cfg_.targets[i].port));
            }
            auto* txBtn = new HeddleButton("tx" + juce::String(targetClr_.size()), "x",
                                           HeddleButton::Kind::Neutral);
            txBtn->onClick = [this, txBtn] {
                if (locked_) return;
                for (size_t r = 0; r < targetClr_.size(); ++r)
                    if (targetClr_[r] == txBtn) { removeTargetRow((int) r); break; }
            };
            targetClr_.push_back(txBtn);
            targetsHost_->addAndMakeVisible(txBtn);
            // 0.1.20: the persisted name (state round-trip) becomes the label.
            targetNames_.push_back(owner_.cfg_.targets.size() > (size_t) i
                                       ? juce::String(owner_.cfg_.targets[i].name.c_str())
                                       : juce::String());
            setTargetLabel((int) targetId_.size() - 1);
        }
        addTargetBtn_ = new HeddleButton("atd", "+ ADD TARGET", HeddleButton::Kind::Neutral);
        addTargetBtn_->onClick = [this] {
            if (locked_) return;
            addTargetRow();
        };
        content_->addAndMakeVisible(addTargetBtn_);
        // 0.1.19: append every live host from the registry host table that
        // is not yet a target (names come from the rack configs).
        regBtn_ = new HeddleButton("rgd", "+ ADD FROM REGISTRY",
                                   HeddleButton::Kind::Neutral);
        regBtn_->onClick = [this] { discoverFromRegistry(); };
        content_->addAndMakeVisible(regBtn_);
    }

    void buildRoutes() {
        routesHdr_ = new juce::Label("rh", "ROUTES   (drag a line from DISCOVERED/RECEIVED onto a row, or type; LOCK stops edits)");
        styleFaintLabel(routesHdr_);
        content_->addAndMakeVisible(routesHdr_);
        // The table is one component = one drop target and the PARENT of all
        // row controls (see the RouteTable class note). Its column header
        // labels are children of the table so they scroll with it.
        routeTable_ = new RouteTable();
        // 0.1.30: grip drag -> row reorder.
        routeTable_->setReorderCallback(
            [this](int from, int to) { commitReorder(from, to); });
        content_->addAndMakeVisible(routeTable_);
        rtColSrc_ = new juce::Label("rcs", "SURFACE ADDR");
        styleFaintLabel(rtColSrc_);
        routeTable_->addAndMakeVisible(rtColSrc_);
        rtColTgt_ = new juce::Label("rct", "TGT");
        styleFaintLabel(rtColTgt_);
        routeTable_->addAndMakeVisible(rtColTgt_);
        rtColSlot_ = new juce::Label("rcsl", "SLOT");
        styleFaintLabel(rtColSlot_);
        routeTable_->addAndMakeVisible(rtColSlot_);
        rtColPar_ = new juce::Label("rcp", "PARAM");
        styleFaintLabel(rtColPar_);
        routeTable_->addAndMakeVisible(rtColPar_);
        rtColArg_ = new juce::Label("rca", "ARG");
        styleFaintLabel(rtColArg_);
        routeTable_->addAndMakeVisible(rtColArg_);
        rtColMM_ = new juce::Label("rcmm", "MIN  MAX");
        styleFaintLabel(rtColMM_);
        routeTable_->addAndMakeVisible(rtColMM_);
        rtColCv_ = new juce::Label("rcc", "CURVE");
        styleFaintLabel(rtColCv_);
        routeTable_->addAndMakeVisible(rtColCv_);
        rtColK_ = new juce::Label("rck", "K");
        styleFaintLabel(rtColK_);
        routeTable_->addAndMakeVisible(rtColK_);
        routeTable_->attachHeaderLabels(nullptr, rtColSrc_, rtColTgt_, rtColSlot_,
                                        rtColPar_, rtColArg_, rtColMM_, rtColMM_,
                                        rtColCv_, rtColK_);
        // Target combo items: t0..t(n-1) for the live target rows. Rows are
        // built after buildTargets(), so targetEn_.size() is final here;
        // ADD/REMOVE TARGET keeps the combos in sync via rebuildTargetItems().
        // The table is a DYNAMIC std::vector (no cap — the core's
        // std::vector<ProxyRoute> is unbounded): create exactly numRows_
        // rows, seeded from the stored routes. ADD ROUTE appends a row and
        // each row's "x" destroys it — no pre-built spares, so no null
        // control can ever be dereferenced (the old crash).
        //
        // BUGFIX (Ableton hangs/freezes on open — two faults the on-demand
        // vector refactor left behind, both in this one loop):
        //   1. buildRouteRow() bumps numRows_, so `for (i < numRows_)`
        //      re-reads the growing member each iteration and NEVER
        //      terminates: the UI thread pegged creating route rows forever
        //      (watched reaching 74,000+ rows), freezing the DAW on open.
        //      -> capture the bound up front.
        //   2. the ctor already set numRows_ to the desired count, and
        //      buildRouteRow() bumps it AGAIN, so without a reset the count
        //      ends up 2× the real row count; fieldSnapshot()/the 4 Hz tick
        //      then index route controls past the end of the vectors and
        //      segfault on the first editor tick. -> start counting from 0.
        // This keeps the invariant numRows_ == routeSrc_.size() that the
        // read loops (readInputs, fieldSnapshot, resized) rely on.
        const int nRows = numRows_;
        numRows_ = 0;
        for (int i = 0; i < nRows; ++i)
            buildRouteRow(owner_.cfg_.routes.size() > i
                              ? &owner_.cfg_.routes[i] : nullptr);
        routeTable_->setActiveRows(numRows_);
        routeTable_->setDropCallback(
            [this](int row, const juce::var& d) { dropOnRoute(row, d); });

        // ADD ROUTE — append a row below the table (the table was a fixed 8).
        addRouteBtn_ = new HeddleButton("addr", "+ ADD ROUTE", HeddleButton::Kind::Neutral);
        addRouteBtn_->onClick = [this] {
            if (locked_) return;
            addRouteRow();
        };
        content_->addAndMakeVisible(addRouteBtn_);

        // 00045: MORPH PRESETS - seed the six morph command routes (capture
        // A/B/C fixed-arg, /morph/set float passthrough, stop, status) so
        // morph needs no manual dragging. The surface side (TouchOSC or any
        // OSC tool) sends the documented srcAddrs; the proxy forwards each
        // command verbatim (command routes bypass remap; an EMPTY cmdArg
        // passes the surface's own args through, so a 0..1 slider rides
        // /morph/set directly). Press APPLY to persist, as with ADD ROUTE.
        morphBtn_ = new HeddleButton("mrb", "MORPH PRESETS", HeddleButton::Kind::Neutral);
        morphBtn_->onClick = [this] {
            if (locked_) return;
            seedMorphRoutes();
        };
        content_->addAndMakeVisible(morphBtn_);
    }
    // 00045: seed the morph command routes (idempotent - srcAddrs already
    // present are skipped). cfg_.routes is the store; rows are built from
    // it exactly like the ctor loop, so APPLY/fieldSnapshot round-trip
    // them unchanged. targetIdx 0 = first target (the host).
    void seedMorphRoutes() {
        struct Seed { const char* src; const char* cmd; const char* arg; };
        static const Seed kSeeds[] = {
            { "/morph/captureA", "/morph/capture", "A" },
            { "/morph/captureB", "/morph/capture", "B" },
            { "/morph/captureC", "/morph/capture", "C" },
            { "/morph/set",      "/morph/set",      ""  },
            { "/morph/stop",     "/morph/stop",     ""  },
            { "/morph/status",   "/morph/status",   ""  },
        };
        int added = 0;
        for (const auto& s : kSeeds) {
            bool exists = false;
            for (const auto& r : owner_.cfg_.routes)
                if (r.srcAddr == s.src) { exists = true; break; }
            if (exists) continue;
            ProxyRoute nr;
            nr.srcAddr = s.src;
            nr.targetIdx = 0;
            nr.cmd = s.cmd;
            nr.cmdArg = s.arg;
            owner_.cfg_.routes.push_back(nr);
            buildRouteRow(&owner_.cfg_.routes.back());
            ++added;
        }
        refreshLayout();
        status_->setText(added ? (juce::String(added) + " morph routes seeded - press APPLY")
                               : juce::String("morph routes already seeded"),
                         juce::dontSendNotification);
    }
    // Drop payload -> one route row. `discovered` fills TGT+SLOT+PARAM;
    // `received` fills SURFACE ADDR (+ARG when the msg carries several floats,
    // so a multi-value control routes on its second value — adjust if the
    // first float is the value you want).
    void dropOnRoute(int row, const juce::var& d) {
        const juce::var t = d.getProperty("type", juce::var());
        if (row < 0 || row >= numRows_) return;
        if (t == "discovered") {
            const int tIdx = (int) d.getProperty("targetIdx", 0);
            routeTgt_[row]->setSelectedId(juce::jlimit(1, std::max(1, (int) targetEn_.size()),
                                                      tIdx + 1),
                                          juce::dontSendNotification);
            routeSlot_[row]->setText(d.getProperty("slot", juce::String()));
            routeSlot_[row]->setColour(juce::TextEditor::textColourId,
                                       HeddlePalette::text());
            routeParam_[row]->setText(d.getProperty("param", juce::String()));
        } else if (t == "command") {
            // 00040(a): command entry -> the SLOT column carries the command
            // address (slot tokens never start with '/', so the read-back
            // paths in routeRowAt/readInputs/commitReorder recognise a
            // command route unambiguously); PARAM = the fixed arg. Clear
            // PARAM first: a stale param from an earlier drop would
            // otherwise ride along as the command's fixed arg.
            const int tIdx = (int) d.getProperty("targetIdx", 0);
            routeTgt_[row]->setSelectedId(juce::jlimit(1, std::max(1, (int) targetEn_.size()),
                                                      tIdx + 1),
                                          juce::dontSendNotification);
            routeSlot_[row]->setText(d.getProperty("addr", juce::String()));
            routeSlot_[row]->setColour(juce::TextEditor::textColourId,
                                       juce::Colour(0xffe0a640));   // command amber
            routeParam_[row]->setText(juce::String());
            routeParam_[row]->setColour(juce::TextEditor::textColourId,
                                        HeddlePalette::text());
            fieldLog("DROP route row=" + juce::String(row)
                     + " type=command addr="
                     + d.getProperty("addr", juce::String()).toString());
            status_->setText("route row " + juce::String(row)
                                 + " set — COMMAND (fixed arg in PARAM, "
                                   "empty = forward as-is)",
                             juce::dontSendNotification);
            return;
        } else if (t == "received") {
            routeSrc_[row]->setText(d.getProperty("addr", juce::String()));
            const int nf = (int) d.getProperty("numFloats", 0);
            routeArg_[row]->setText(juce::String(nf > 1 ? 1 : 0));
        } else {
            return;
        }
        status_->setText("route row " + juce::String(row) + " set",
                         juce::dontSendNotification);
    }

    void buildDiscover() {
        discHdr_ = new juce::Label("dh", "DISCOVERED PARAMS + COMMANDS");
        styleFaintLabel(discHdr_);
        content_->addAndMakeVisible(discHdr_);

        discBtn_ = new HeddleButton("db", "DISCOVER", HeddleButton::Kind::Accent);
        discBtn_->onClick = [this] {
            readInputs();  // use the currently-typed targets
            const int ti = discTgt_->getSelectedId() - 1;
            if (ti < 0 || ti >= (int) owner_.cfg_.targets.size()) {
                fieldLog("discover: no valid target (table size "
                         + juce::String((int) owner_.cfg_.targets.size()) + ")");
                status_->setText("discover: pick a valid target (set ip+port)", juce::dontSendNotification);
                return;
            }
            status_->setText("discovering " + jstr(owner_.cfg_.targets[ti].ip) + "...",
                             juce::dontSendNotification);
            // Run on the message thread (this is already it); a short block is
            // acceptable for a manual button press.
            const ProxyTarget& dt = owner_.cfg_.targets[(size_t) ti];
            fieldLog("discover: querying " + jstr(dt.ip) + ":"
                     + juce::String(dt.port)
                     + (dt.name.empty() ? juce::String() : " [" + dt.name + "]"));
            ProxyDiscovered d;
            {
                heddle::CpScope _cpDisc(cpctl::S.discover);
                d = owner_.engine_.discover(dt, 1500);
            }
            if (!d.ok) {
                fieldLog("discover: NO REPLY");
                status_->setText("discover: no reply", juce::dontSendNotification);
                return;
            }
            fieldLog("discover: " + juce::String((int) d.params.size())
                     + " params, " + juce::String((int) d.commands.size())
                     + " commands");
            std::vector<DiscoveredModel::Entry> ents;
            ents.reserve(d.params.size() + d.commands.size());
            for (const auto& p : d.params)
                ents.push_back({ti, p, false, ProxyDiscovered::Command{}});
            // 00040(a): host-extension commands (/morph/*, /chain/match/*)
            // ride the SAME list as draggable BUTTON entries, parallel to
            // the VST params. Hosts without the catalog: commands stay empty.
            for (const auto& cm : d.commands)
                ents.push_back({ti, ProxyDiscovered::Param{}, true, cm});
            discModel_.refresh(ents, discList_);
            status_->setText(juce::String(d.params.size()) + " params + "
                                 + juce::String(d.commands.size())
                                 + " commands discovered (drag a line onto a route row)",
                             juce::dontSendNotification);
        };
        content_->addAndMakeVisible(discBtn_);

        discTgt_ = new juce::ComboBox("dt");
        for (int k = 0; k < (int) targetEn_.size(); ++k)
            discTgt_->addItem("t" + juce::String(k), k + 1);
        discTgt_->setSelectedId(1, juce::dontSendNotification);
        styleCombo(discTgt_);
        content_->addAndMakeVisible(discTgt_);

        discList_ = new juce::ListBox("dl", &discModel_);
        discList_->setRowHeight(20);  // +20% (was 16)
        styleList(discList_);
        content_->addAndMakeVisible(discList_);

        discLbl_ = new juce::Label("dlb",
                                   "DISCOVER queries a target's slots / params AND its host\n"
                                   "command catalog (/chain/query + /chain/commands). Drag a\n"
                                   "line onto any route row — TGT, SLOT and PARAM are filled\n"
                                   "from that one gesture. COMMAND lines (amber): the command\n"
                                   "address lands in SLOT (it starts with '/'); type a fixed\n"
                                   "arg in PARAM (e.g. A for /morph/capture), or leave PARAM\n"
                                   "empty to forward the surface's own args as-is.");
        discLbl_->setFont(hf(12.6f));   // +20% (was 10.5)
        discLbl_->setColour(juce::Label::textColourId, HeddlePalette::textFaint());
        content_->addAndMakeVisible(discLbl_);
    }

    // ---- Learn panel -------------------------------------------------------
    // RECEIVED lists the OSC addresses the proxy has actually seen from the
    // surface (newest first, deduped) — so a user never has to guess what
    // TouchOSC sends. Double-click a line to fill the next empty route row's
    // SURFACE ADDR and ARG (arg = 1 when the message carries several floats,
    // so a multi-value control is routed on its second value — adjust if the
    // first float is the value you want).
    void buildLearn() {
        learnHdr_ = new juce::Label("lh", "RECEIVED (drag onto a route row)");
        styleFaintLabel(learnHdr_);
        content_->addAndMakeVisible(learnHdr_);

        learnList_ = new juce::ListBox("rl", &learnModel_);
        learnList_->setRowHeight(20);  // +20% (was 16)
        styleList(learnList_);
        content_->addAndMakeVisible(learnList_);
    }

    void refreshStatus() {
        const auto& cfg = owner_.cfg_;
        status_->setText(owner_.statusMsg_ + "   |   rec " + juce::String(owner_.engine_.received()) +
                            "  fwd " + juce::String(owner_.engine_.forwarded()) +
                            "  drop " + juce::String(owner_.engine_.dropped()),
                         juce::dontSendNotification);
    }

    // Poll the engine's received-address list and refresh the learn panel only
    // when it changed (the list is bounded and deduped, so comparison is cheap
    // and keeps the ListBox from redrawing every 250 ms tick).
    void refreshLearn() {
        const std::vector<RecentMsg> rec = owner_.engine_.recent();
        std::string sig;
        sig.reserve(rec.size() * 28);
        for (const auto& m : rec) {
            sig += m.addr;
            sig += "|";
            sig += std::to_string(m.numFloats);
            sig += ";";
        }
        if (sig == lastLearnSig_) return;
        lastLearnSig_ = std::move(sig);
        learnModel_.refresh(rec, learnList_);
    }

    ProxyProcessor& owner_;
    juce::Label* title_ = nullptr;
    juce::Label* status_ = nullptr;
    juce::Button* mode_ = nullptr;
    juce::Button* apply_ = nullptr;
    juce::Label* listenLbl_ = nullptr;
    juce::TextEditor* listenEd_ = nullptr;
    juce::Label* hostLbl_ = nullptr;
    juce::TextEditor* hostEd_ = nullptr;
    // 0.1.25: per-project config slot (commits to the host parameter).
    juce::Label* slotLbl_ = nullptr;
    juce::ComboBox* slotCombo_ = nullptr;
    uint32_t glyphMs_ = 0;   // 0.1.42: refreshSlotGlyphs throttle
    HeddleButton* lockBtn_ = nullptr;
    bool locked_ = false;
    HeddleContent* content_ = nullptr;
    juce::Viewport* viewport_ = nullptr;
    RouteTable* routeTable_ = nullptr;

    juce::Label* targetsHdr_ = nullptr;
    juce::Label* tgtColEn_ = nullptr;
    juce::Label* tgtColIp_ = nullptr;
    juce::Label* tgtColPt_ = nullptr;
    // Dynamic target rows (unbounded — a normal rig has hundreds). The row
    // controls are created/destroyed by ADD TARGET / row "x".
    juce::Label* tgtColId_ = nullptr;
    juce::Component* targetsHost_ = nullptr;
    juce::Viewport* targetsVp_ = nullptr;
    // Dynamic target rows (unbounded — a normal rig has hundreds). The row
    // controls are created/destroyed by ADD TARGET / row "x"; the ID label
    // (t0, t1, ...) is the first element of each row.
    std::vector<juce::Label*> targetId_;
    std::vector<juce::ToggleButton*> targetEn_;
    std::vector<juce::TextEditor*> targetIp_;
    std::vector<juce::TextEditor*> targetPort_;
    std::vector<juce::Button*> targetClr_;
    juce::Button* addTargetBtn_ = nullptr;
    std::vector<juce::String> targetNames_;  // 0.1.19: registry names (row labels)
    juce::Button* regBtn_ = nullptr;         // 0.1.19: "+ ADD FROM REGISTRY"
    int numTargets_ = 0;  // ACTIVE target rows

    juce::Label* routesHdr_ = nullptr;
    juce::Label* rtColSrc_ = nullptr;
    juce::Label* rtColTgt_ = nullptr;
    juce::Label* rtColSlot_ = nullptr;
    juce::Label* rtColPar_ = nullptr;
    juce::Label* rtColArg_ = nullptr;
    juce::Label* rtColMM_ = nullptr;
    juce::Label* rtColCv_ = nullptr;
    juce::Label* rtColK_ = nullptr;
    // Dynamic route rows (unbounded std::vectors — matches the core's
    // std::vector<ProxyRoute>, which has no cap). The row controls are
    // created/destroyed by ADD ROUTE / row "x"; the RouteTable registers
    // them (and owns the # index labels) via pushRow()/popRow().
    std::vector<juce::TextEditor*> routeSrc_;
    std::vector<juce::ComboBox*> routeTgt_;
    std::vector<juce::TextEditor*> routeSlot_;
    std::vector<juce::TextEditor*> routeParam_;
    std::vector<juce::TextEditor*> routeArg_;
    std::vector<juce::TextEditor*> routeMin_;
    std::vector<juce::TextEditor*> routeMax_;
    std::vector<juce::ComboBox*> routeCurve_;
    std::vector<juce::TextEditor*> routeK_;
    std::vector<juce::Button*> routeClr_;
    juce::Button* addRouteBtn_ = nullptr;
    juce::Button* morphBtn_ = nullptr;   // 00045: seed morph command routes
    int numRows_ = 0;  // ACTIVE route rows (== routeSrc_.size(); unbounded)

    juce::Button* discBtn_ = nullptr;
    juce::Label* discHdr_ = nullptr;
    juce::ComboBox* discTgt_ = nullptr;
    juce::ListBox* discList_ = nullptr;
    juce::Label* discLbl_ = nullptr;
    DiscoveredModel discModel_;

    juce::Label* learnHdr_ = nullptr;
    juce::ListBox* learnList_ = nullptr;
    RecentModel learnModel_;
    std::string lastLearnSig_;

    // 0.1.13 drag-crash field-forensics: heartbeat state for timerCallback.
    bool lastDragActive_ = false;   // (anyButtonHeld || dragSource>0 || drag active) last tick
    bool lastLearnDeferred_ = false;  // 0.1.14b: learn-refresh deferral in progress (edge-log)
    int64_t lastDragHeartMs_ = 0;    // last heartbeat ms (throttling)

    // #9: last field snapshot; timerCallback re-reads only when it changes.
    std::string lastSnap_;
    // Every field value concatenated with 0x1F separators. Raw UTF-8 is
    // appended straight to a std::string (no juce::String round-trip — that
    // constructor treats bytes as UTF-16). A few KB at typical route counts,
    // cheap at 4 Hz.
    std::string fieldSnapshot() {
        std::string s;
        s.reserve(4096);
        auto put = [&s](const juce::String& v) {
            s.append(v.toRawUTF8(), (size_t) v.getNumBytesAsUTF8());
            s.push_back('\x1f');
        };
        put(listenEd_->getText());
        put(hostEd_->getText());
        for (size_t i = 0; i < targetEn_.size(); ++i) {
            put(targetIp_[i]->getText());
            put(targetPort_[i]->getText());
            put(juce::String(targetEn_[i]->getToggleState() ? "1" : "0"));
        }
        put(juce::String(numRows_));
        for (int i = 0; i < numRows_; ++i) {
            put(routeSrc_[i]->getText());
            put(juce::String(routeTgt_[i]->getSelectedId()));
            put(routeSlot_[i]->getText());
            put(routeParam_[i]->getText());
            put(routeArg_[i]->getText());
            put(routeMin_[i]->getText());
            put(routeMax_[i]->getText());
            put(juce::String(routeCurve_[i]->getSelectedId()));
            put(routeK_[i]->getText());
        }
        return s;
    }
};

// Out-of-line definition: ProxyEditor is complete here.
juce::AudioProcessorEditor* ProxyProcessor::createEditor() {
    ProxyEditor* e = new ProxyEditor(*this);
    editor_ = e;
    return e;
}

// 0.1.22: out-of-line -- ProxyEditor is incomplete inside the class.
// 0.1.29 (crash-25312): FLAG ONLY. resyncFromState mutates and deletes
// JUCE components -- it must run on the editor's message thread (its 4 Hz
// tick consumes the flag), never on the host thread calling
// setStateInformation. The old direct call freed widgets under the tick's
// feet -> TextEditor::getText on a wild pointer (0xf0000000e) -> Ableton AV.
void ProxyProcessor::applyStateToEditor() {
    resyncRequested_.store(true);
}

}  // namespace heddle_proxy

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
    return heddle_proxy::ProxyProcessor::createPluginFilter();
}
// JucePlugin_CreateInstance is provided by the generated JuceHeader.h.
