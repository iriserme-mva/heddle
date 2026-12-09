// heddle_loader — standalone VST3 loader: hosts the REAL HeddleControl.vst3
// OUTSIDE Ableton, pre-configured through the same setStateInformation path a
// DAW save uses, with a fake OSC surface that populates the RECEIVED/learn
// list so you can perform real drags, and an in-process crash-dump handler.
//
//   usage: heddle_loader [listenPort=9100] [extra-VST3-bundle ...]
//
//   With no explicit bundle arguments the HeddleControl.vst3 location is
//   discovered in the same order the MSI installer uses: the
//   HKCU\Software\Heddle\Remembered\Vst3Dir registry value (written by the
//   installer's remember-paths custom action), the last Vst3Dir= entry of
//   %USERPROFILE%\Heddle\remember.log (the same CA's forensic trace — a
//   single line, trailing slashes included), then the Common Files\VST3
//   defaults. Any extra bundle argument (e.g. HeddleRack.vst3) is loaded
//   in the same process for a fuller Ableton-like setup.
//
// WHY THIS EXISTS
//   The 0.1.14b "learn-list freeze" fix was falsified by the field log and the
//   crash moved from release (doc_75129f6c) to mid-drag and back to release.
//   0.1.14c added an in-DLL SEH minidump handler, but the field crash left NO
//   dump — consistent with Ableton terminating the process (TerminateProcess /
//   ExitProcess) WITHOUT an in-DLL exception, so the in-DLL vector handler
//   never fires. This loader runs the real plugin in OUR process, where there
//   is no external killer: any genuine fatal exception (access violation,
//   stack-buffer-overrun 0xC0000409, uncaught C++ 0x40010006) reaches the
//   in-process SEH vector handler and writes a minidump.
//
// DECISION RULE
//   crash reproduces in-process  =>  minidump captured (crash-host-<pid>-<t>.dmp
//       and/or the plugin's own crash-<pid>-<t>.dmp) — symbolicate with
//       HeddleControl.pdb (plugin frames) + heddle_loader.pdb (host frames).
//   no repro over many drags      =>  fault localizes to Ableton's DnD glue.
//
// FAITHFULNESS
//   * The plugin's own 200 Hz processor timer pumps the OSC engine (drains
//     incoming surface OSC into the learn list) on the message thread — this
//     loader pumps the same message loop continuously, so that timer ticks
//     exactly as it does in a DAW.
//   * The plugin's editor 4 Hz timer calls refreshLearn() (rebuilds / recycles
//     the RECEIVED ListBox rows), and that code is frozen while a drag image is
//     alive. This is the exact code the field crash sits in, now in our process.
//   * Pre-config goes through setStateInformation (the DAW-save path), not a
//     duplicated engine setup: the single source of truth stays in core.
//   * The fake surface sends bare OSC 1.0 datagrams (the external-surface
//     norm); the proxy's oscDecode auto-detects framing, so both this and a
//     real TouchOSC would be learned identically.
//
// The window stays OPEN (no timed exit): drag rows from the plugin editor's
// RECEIVED list onto route rows exactly as in Ableton. Click STOP (or close
// the loader window) to quit cleanly.

#include <atomic>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>
#include <thread>
#include <vector>

#if defined(WIN32) || defined(_WIN32)
// Windows includes BEFORE JUCE. JUCE wraps its own <windows.h> in
// WIN32_LEAN_AND_MEAN; including first keeps the full API. Must be guarded on
// WIN32 (the project macro), NOT JUCE_WINDOWS (only defined after
// juce_TargetPlatform.h, i.e. after the JUCE headers) — see plugin.cpp for the
// build round cost of getting this wrong.
//
// <winsock2.h> MUST precede <windows.h> (windows.h pulls in the legacy
// <winsock.h>, which conflicts). dbghelp.h for MiniDumpWriteDump.
#include <winsock2.h>
#include <windows.h>
#include <dbghelp.h>
#pragma comment(lib, "dbghelp.lib")
#pragma comment(lib, "ws2_32.lib")
#endif

#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>
#include <juce_graphics/juce_graphics.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>

// ===========================================================================
// Field log (ported from plugin.cpp) — one coherent log per run. The loader
// hosts the plugin in-process, so the loader's and the plugin's log lines
// share the same file + PID and interleave; the LOADER- prefix keeps them
// distinguishable. Dump + log dir resolution is identical to the plugin so a
// crash lands where the harness looks (HEDDLE_LOGDIR, else ~\HeddleProxy).
// ===========================================================================
static juce::File fieldLogFile() {
    const juce::String dir =
        juce::SystemStats::getEnvironmentVariable("HEDDLE_LOGDIR", "");
    if (!dir.isEmpty()) {
        juce::File d(dir);
        if (d.isDirectory())
            return d.getChildFile(juce::SystemStats::getEnvironmentVariable(
                "HEDDLE_LOGNAME", "debug.log"));
    }
    return juce::File::getSpecialLocation(juce::File::userHomeDirectory)
        .getChildFile("HeddleProxy").getChildFile("debug.log");
}

#if JUCE_WINDOWS
extern "C" unsigned long __stdcall GetCurrentProcessId();
extern "C" int __stdcall SetEnvironmentVariableA(const char*, const char*);
static unsigned int fieldPid() {
    return static_cast<unsigned int>(GetCurrentProcessId());
}
#else
static unsigned int fieldPid() { return 0; }
#endif

static void fieldLog(const juce::String& what) {
    try {
        const juce::File f = fieldLogFile();
        if (f.getParentDirectory().exists() || f.getParentDirectory().createDirectory())
            f.appendText(juce::String(juce::Time::currentTimeMillis()) + "  " +
                         juce::Time::getCurrentTime().toString(true, true) + "  " +
                         what + juce::newLine);
    } catch (...) {}
}

// ===========================================================================
// Crash-dump handler — verbatim port of the 0.1.14c plugin handler
// (plugin.cpp:138-196), installed at main start (BEFORE initialiseJuce_GUI)
// so it also covers a fatal event during JUCE init or plugin instantiation.
// Distinct dump name (crash-host-*) so it coexists with the plugin's own
// in-process handler (crash-*), which is also active in this process.
// ===========================================================================
#if JUCE_WINDOWS
static juce::File crashDumpFile() {
    juce::File dir = fieldLogFile().getParentDirectory();
    if (!dir.exists())
        dir = juce::File::getSpecialLocation(juce::File::userHomeDirectory)
                .getChildFile("HeddleProxy");
    return dir.getChildFile("crash-host-" + juce::String(fieldPid()) + "-" +
                            juce::String(juce::Time::currentTimeMillis()) + ".dmp");
}

static LONG __stdcall crashDumpSehHandler(PEXCEPTION_POINTERS info) {
    if (info == nullptr) return EXCEPTION_CONTINUE_SEARCH;
    const DWORD c = info->ExceptionRecord->ExceptionCode;
    // Fatal codes that reach a top-level handler: the process is about to die
    // no matter what; writing the dump here is safe.
    if (c != 0xC0000005 && c != 0xC000001D && c != 0xC0000409 &&
        c != 0x80000003 && c != 0x40010006)
        return EXCEPTION_CONTINUE_SEARCH;
    try {
        const juce::File d = crashDumpFile();
        if (d.getParentDirectory().exists() || d.getParentDirectory().createDirectory()) {
            // FIX 2026-12-09: getFileName() is the BASENAME - a relative
            // CreateFileW landed the dump in the process CWD (the bat's
            // folder) while the log printed the intended full path. Use the
            // full path so dumps really sit next to the field log.
            HANDLE h = CreateFileW(d.getFullPathName().toWideCharPointer(),
                                   FILE_WRITE_DATA, FILE_SHARE_READ, nullptr,
                                   CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (h != INVALID_HANDLE_VALUE) {
                MINIDUMP_EXCEPTION_INFORMATION mi{
                    static_cast<DWORD>(GetCurrentThreadId()), info, FALSE};
                BOOL ok = MiniDumpWriteDump(GetCurrentProcess(), fieldPid(), h,
                                            MiniDumpNormal, &mi, nullptr, nullptr);
                CloseHandle(h);
                fieldLog("CRASH-DUMP(LOADER) code=0x" +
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
    fieldLog("CRASH-DUMP-ARMED(LOADER) (SEH vector handler) dump dir=" +
             crashDumpFile().getParentDirectory().getFullPathName());
    AddVectoredExceptionHandler(1, crashDumpSehHandler);  // highest priority
}
#else
static void installCrashDumpHandlers() {}
#endif

// ===========================================================================
// Console progress (mirrors repro.cpp). Flushed so the last line on a kill is
// the crash point.
// ===========================================================================
static void step(const char* s) {
    std::printf("[%s] %s\n", juce::Time::getCurrentTime().toString(true, true)
                                     .toRawUTF8(), s);
    std::fflush(stdout);
}

// ===========================================================================
// Fake OSC surface: a background thread that sends bare OSC 1.0 float
// datagrams to the proxy's listen port so the RECEIVED/learn list fills with
// distinct, live-looking rows to drag. Cycles a set of addresses (the learn
// list dedups by address => one row per address).
// ===========================================================================
static std::vector<unsigned char> bareOscFloat(const std::string& addr, float v) {
    std::vector<unsigned char> p;
    // Address (4-byte padded, NUL terminated).
    const size_t n = addr.size() + 1;
    const size_t n4 = (n + 3) & ~size_t(3);
    p.insert(p.end(), addr.begin(), addr.end());
    // FIX 2026-12-09: the NUL terminator itself was missing (old code
    // inserted only n4-n = pad zeros), so EVERY fake-surface datagram was
    // one byte short: the address ran into the type tags, oscDecode failed,
    // and the engine silently dropped all of them (learn list never filled).
    // Correct prefix = addr + NUL + pad-to-4 = n4 bytes total.
    p.insert(p.end(), n4 - addr.size(), 0);
    // Argument type tags: ",f" (comma + float), padded to 4.
    p.insert(p.end(), {0x2c, 0x66, 0x00, 0x00});
    // Float value, big-endian.
    uint32_t bits;
    std::memcpy(&bits, &v, sizeof(bits));
    bits = htonl(bits);
    p.insert(p.end(), {(unsigned char)((bits >> 24) & 0xff),
                       (unsigned char)((bits >> 16) & 0xff),
                       (unsigned char)((bits >> 8) & 0xff),
                       (unsigned char)(bits & 0xff)});
    return p;
}

static const char* kSurfaceAddrs[] = {
    "/fader1",  "/fader2",  "/fader3",  "/knob1",  "/knob2",
    "/sliderA", "/sliderB", "/bank1/f1","/bank1/f2","/bank2/k1",
};
static constexpr int kNumAddrs =
    int(std::size(kSurfaceAddrs));

struct Surface {
    int port = 9100;
    std::atomic<bool> stop{false};
    std::thread thread;
    void start() {
        thread = std::thread([this] { run(); });
    }
    void stopAll() {
        stop = true;
        if (thread.joinable()) thread.join();
    }
    void run() {
#if JUCE_WINDOWS
        WSADATA wsa;
        if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
            step("FAKE-SURFACE: WSAStartup failed");
            return;
        }
#endif
        int sock = -1;
        {
#if JUCE_WINDOWS
            sock = (int)socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
            if (sock < 0) { step("FAKE-SURFACE: socket failed"); }
#else
            sock = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
            if (sock < 0) { step("FAKE-SURFACE: socket failed"); }
#endif
        }
        if (sock >= 0) {
            step(("FAKE-SURFACE: sending bare OSC to 127.0.0.1:" +
                  std::to_string(port) + " (10 addrs, ~8/s)").c_str());
            fieldLog("LOADER fake-surface start port=" + juce::String(port));
            const auto t0 = std::chrono::steady_clock::now();
            int i = 0;
            while (!stop) {
                const double t = std::chrono::duration<double>(
                                     std::chrono::steady_clock::now() - t0)
                                     .count();
                const float v = 0.5f + 0.45f *
                    (float)std::sin(0.5 * t + (float)(i % kNumAddrs));
                const auto pkt = bareOscFloat(kSurfaceAddrs[i % kNumAddrs], v);
                sockaddr_in dst{};
                dst.sin_family = AF_INET;
                dst.sin_port = htons((uint16_t)port);
                dst.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
                (void)sendto(sock, (const char*)pkt.data(), (int)pkt.size(), 0,
                             (sockaddr*)&dst, sizeof(dst));
                ++i;
                std::this_thread::sleep_for(std::chrono::milliseconds(120));
            }
            fieldLog("LOADER fake-surface stop");
#if JUCE_WINDOWS
            closesocket(sock);
            WSACleanup();
#endif
        }
    }
};

// ===========================================================================
// Loader control window: instructions + STOP. The plugin editor is a separate
// desktop window (createEditor + addToDesktop) — this is the quit control.
// ===========================================================================
class LoaderPanel : public juce::Component, public juce::Button::Listener {
public:
    LoaderPanel(const std::vector<std::string>& vst3s, int port,
                std::function<void()> onStop)
        : onStop_(std::move(onStop)) {
        title_.setText("Heddle — standalone loader (no Ableton)",
                       juce::dontSendNotification);
        title_.setFont(juce::FontOptions("Segoe UI", 20.0f, juce::Font::bold));
        title_.setColour(juce::Label::textColourId, juce::Colour(0xffe9edf3));

        std::string hosting = "Hosting:";
        for (const auto& v : vst3s) hosting += "\n  " + v;
        const std::string body =
            hosting +
            "\nListen: 127.0.0.1:" + std::to_string(port) + "  (mode only-control)\n\n" +
            "The plugin editor opens in its own window. Its RECEIVED list fills\n" +
            "from the fake OSC surface. Drag rows from RECEIVED (or DISCOVERED)\n" +
            "onto the route table exactly as in Ableton — reproduce the crash.\n\n" +
            "If it crashes: a minidump is written next to the field log\n" +
            "(crash-host-<pid>-<t>.dmp and/or crash-<pid>-<t>.dmp). Keep the\n" +
            "console + the field log for me.";
        body_.setText(body, juce::dontSendNotification);
        body_.setFont(juce::FontOptions("Consolas", 13.5f, juce::Font::plain));
        body_.setJustificationType(juce::Justification::left);
        body_.setColour(juce::Label::textColourId, juce::Colour(0xffcdd6e2));

        stop_.setButtonText("STOP / QUIT");
        stop_.setClickingTogglesState(false);
        stop_.addListener(this);
        // Dark panel: give the button a visible (accent) fill so its label is
        // readable. TextButton has no separate setButtonTextColour — the fill
        // colour via setColour(buttonColourId) is the JUCE 8 API.
        stop_.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff2c4a44));

        addAndMakeVisible(title_);
        addAndMakeVisible(body_);
        addAndMakeVisible(stop_);
        setOpaque(true);
    }

    void buttonClicked(juce::Button* b) override {
        if (b == &stop_ && onStop_) onStop_();
    }

    void paint(juce::Graphics& g) override { g.fillAll(juce::Colour(0xff14181f)); }

    void resized() override {
        const int w = getWidth();
        title_.setBounds(20, 16, w - 40, 30);
        body_.setBounds(20, 52, w - 40, getHeight() - 52 - 70);
        stop_.setBounds(w - 20 - 140, getHeight() - 16 - 40, 140, 40);
    }

private:
    std::function<void()> onStop_;
    juce::Label title_;
    juce::Label body_;
    juce::TextButton stop_;
};

// Control window: instructions + STOP. Same proven pattern as the standalone
// heddle-host GUI (host_main.cpp's HeddleHostWindow): a ResizableWindow with a
// native title bar hosting a non-owned content component; the OS close button
// routes to userTriedToCloseWindow(). (This JUCE 8.0.4 has no DesktopWindow /
// setInterceptCloseButton — those are newer APIs.)
class LoaderWindow : public juce::ResizableWindow {
public:
    LoaderWindow(std::function<void()> onClose)
        : juce::ResizableWindow("Heddle VST3 loader (Control + Rack)", true),
          onClose_(std::move(onClose)) {
        setUsingNativeTitleBar(true);
        setResizable(true, false);
        setResizeLimits(420, 320, 900, 900);
    }
    void userTriedToCloseWindow() override {
        if (onClose_) onClose_();
    }
private:
    std::function<void()> onClose_;
};

static std::atomic<bool> g_stop{false};

static void onSignal(int) { g_stop = true; }

// ---------------------------------------------------------------------------
// Load one VST3 bundle and return an instantiated + prepared processor.
// Returns nullptr (with the failing step on the console) on any error.
// Shared by the primary HeddleControl and any extra bundles (HeddleRack).
// ---------------------------------------------------------------------------
static std::unique_ptr<juce::AudioProcessor> loadBundle(
    juce::AudioPluginFormatManager& mgr, const juce::File& file,
    const char* label) {
    step((("LOAD " + juce::String(label)).toStdString() + ": " +
          file.getFullPathName().toStdString()).c_str());
    if (!file.exists()) { step("VST3 FILE NOT FOUND"); return nullptr; }
    juce::AudioPluginFormat* format = nullptr;
    for (int i = 0; i < mgr.getNumFormats(); ++i) {
        auto* f = mgr.getFormat(i);
        if (f != nullptr &&
            f->fileMightContainThisPluginType(file.getFullPathName())) {
            format = f;
            break;
        }
    }
    if (format == nullptr) { step("NO FORMAT CAN LOAD"); return nullptr; }
    juce::OwnedArray<juce::PluginDescription> descs;
    format->findAllTypesForFile(descs, file.getFullPathName());
    if (descs.isEmpty()) { step("NO TYPES"); return nullptr; }
    step((("types ok: " + juce::String(descs[0]->name.toRawUTF8())).toStdString()
          + " (" + std::string(label) + ")").c_str());
    juce::String errStr;
    auto instance = mgr.createPluginInstance(*descs[0], 44100.0, 512, errStr);
    if (instance == nullptr) {
        step((("INstantiate FAILED: " + juce::String(errStr.toRawUTF8())).toStdString()
              + " (" + std::string(label) + ")").c_str());
        return nullptr;
    }
    step(("instantiate ok (" + std::string(label) + ")").c_str());
    instance->prepareToPlay(44100.0, 512);
    step(("prepareToPlay ok (" + std::string(label) + ")").c_str());
    return instance;
}

// ---------------------------------------------------------------------------
// The MSI remember-paths custom action's registry record (authoritative):
// HKCU\Software\Heddle\Remembered\Vst3Dir — the directory the user picked
// for the Heddle VST3 bundles on install/upgrade. remember.log is only the
// forensic trace of the same values; the registry wins.
// ---------------------------------------------------------------------------
static std::wstring rememberedVst3Dir() {
#if defined(WIN32) || defined(_WIN32)
    HKEY k = nullptr;
    if (::RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Heddle\\Remembered",
                        0, KEY_READ, &k) == ERROR_SUCCESS) {
        wchar_t buf[MAX_PATH] = {};
        DWORD sz = sizeof(buf) - 2, type = 0;
        const LSTATUS r = ::RegQueryValueExW(k, L"Vst3Dir", nullptr, &type,
                                             (LPBYTE)buf, &sz);
        ::RegCloseKey(k);
        if (r == ERROR_SUCCESS && sz > 0) return buf;
    }
#endif
    return {};
}

// 0.1.17 RENAME: HeddleRack (control) -> HeddleControl, HeddleLink (bridge)
// -> HeddleRack. Discovery tries the CURRENT bundle name first, then the
// LEGACY names, so bundles from older installs (or hand copies) keep
// working. Log and settings dirs (~\HeddleProxy, ~\HeddleBridge) deliberately
// keep their legacy names for field-log continuity - rename map in
// docs/README.txt.
// AMBIGUITY: "HeddleRack.vst3" means CONTROL on <=0.1.16 installs and BRIDGE
// from 0.1.17 on. The role is resolved from the bundle's PE file version
// (findControlIn/findBridgeIn below) so a mixed install can never load the
// wrong plugin under the wrong role.
static const char* const kControlBundles[] = {"HeddleControl.vst3", "HeddleProxy.vst3"};
static const char* const kBridgeBundles[]  = {"HeddleLink.vst3", "HeddleBridge.vst3"};
static const char* const kAmbiguousBundle  = "HeddleRack.vst3";

static juce::File findBundleIn(const juce::File& dir,
                               const char* const* names, int n) {
    for (int i = 0; i < n; ++i) {
        const juce::File c(dir.getChildFile(names[i]));
        if (c.isDirectory()) return c;
    }
    return {};
}

#if defined(WIN32) || defined(_WIN32)
// PE file version of a JUCE VST3 bundle directory
// (<name>.vst3/Contents/x86_64-win/<name>.vst3). False when the PE or its
// version resource cannot be read (callers then treat it as legacy).
static bool bundleVersionAtLeast(const juce::File& bundleDir, int major, int minor) {
    const juce::File pe = bundleDir.getChildFile("Contents/x86_64-win")
                              .getChildFile(bundleDir.getFileName());
    if (!pe.existsAsFile()) return false;
    const std::wstring path = pe.getFullPathName().toWideCharPointer();
    const DWORD sz = ::GetFileVersionInfoSizeW(path.c_str(), nullptr);
    if (sz == 0) return false;
    std::vector<char> buf(sz);
    if (::GetFileVersionInfoW(path.c_str(), 0, sz, buf.data()) == 0) return false;
    VS_FIXEDFILEINFO* ffi = nullptr;
    UINT cb = 0;
    if (::VerQueryValueW(buf.data(), L"\\", reinterpret_cast<LPVOID*>(&ffi), &cb) == 0
        || ffi == nullptr)
        return false;
    const int fMajor = static_cast<int>(HIWORD(ffi->dwFileVersionMS));
    const int fMinor = static_cast<int>(HIWORD(ffi->dwFileVersionLS));
    return fMajor > major || (fMajor == major && fMinor >= minor);
}
#endif

// CONTROL role: current names first; the ambiguous HeddleRack.vst3 counts as
// control only when its PE version is BELOW 0.1.17 (the old control build).
static juce::File findControlIn(const juce::File& dir) {
    const juce::File c = findBundleIn(dir, kControlBundles, 2);
    if (c.isDirectory()) return c;
    const juce::File amb(dir.getChildFile(kAmbiguousBundle));
    if (amb.isDirectory()
#if defined(WIN32) || defined(_WIN32)
        && !bundleVersionAtLeast(amb, 0, 17)
#endif
        )
        return amb;
    return {};
}

// BRIDGE role: unambiguous legacy bridge names first, then the ambiguous
// HeddleRack.vst3 -- accepted only at PE version >= 0.1.17 (the new bridge).
static juce::File findBridgeIn(const juce::File& dir) {
    const juce::File c = findBundleIn(dir, kBridgeBundles, 2);
    if (c.isDirectory()) return c;
    const juce::File amb(dir.getChildFile(kAmbiguousBundle));
    if (amb.isDirectory()
#if defined(WIN32) || defined(_WIN32)
        && bundleVersionAtLeast(amb, 0, 17)
#endif
        )
        return amb;
    return {};
}

static juce::File rememberedBridgePath() {
    const std::wstring dir = rememberedVst3Dir();
    if (!dir.empty()) {
        juce::File d(juce::String(dir.c_str()));
        const juce::File c = findBridgeIn(d);
        if (c.isDirectory()) return c;
    }
    // Fallback bundle shipped with the installer (same dir as the control
    // fallback): used only if the remembered dir has no bridge.
    const juce::File bundled = findBridgeIn(
        juce::File::getSpecialLocation(juce::File::currentExecutableFile)
            .getParentDirectory().getChildFile("vst3"));
    if (bundled.isDirectory()) return bundled;
    return {};
}

// ---------------------------------------------------------------------------
// HeddleControl.vst3 discovery (legacy: HeddleRack.vst3 <0.1.17 = old control,
// HeddleProxy.vst3). Resolution order (first hit wins):
//   1. HKCU\Software\Heddle\Remembered\Vst3Dir — the value the MSI installer's
//      remember-paths custom action writes on every install/upgrade. This is
//      the authoritative record of where the user's 0.1.14c VST3 lives; the
//      Common Files default below is just the installer's dialog default.
//   2. The LAST "Vst3Dir=" value in %USERPROFILE%\Heddle\remember.log — the
//      same custom action's forensic trace (one appended line per install, so
//      take the last one; trailing backslash is part of the stored value).
//      Covers a machine where the registry write failed but the log went.
//   3. The standard VST3 scan folders.
static juce::File discoverControlVst3() {
#if defined(WIN32) || defined(_WIN32)
    // HKCU\Software\Heddle\Remembered\Vst3Dir — raw Win32 (juce::Registry is
    // not exposed by this JUCE target set).
    {
        HKEY k = nullptr;
        if (::RegOpenKeyExW(HKEY_CURRENT_USER,
                            L"Software\\Heddle\\Remembered", 0,
                            KEY_READ, &k) == ERROR_SUCCESS) {
            wchar_t buf[MAX_PATH] = {};
            DWORD sz = sizeof(buf) - 2, type = 0;
            const LSTATUS r = ::RegQueryValueExW(k, L"Vst3Dir", nullptr, &type,
                                                 (LPBYTE)buf, &sz);
            ::RegCloseKey(k);
            if (r == ERROR_SUCCESS) {
                const juce::File c = findControlIn(juce::File(juce::String(buf)));
                if (c.isDirectory()) return c;
            }
        }
    }
    const juce::File log(juce::File::getSpecialLocation(
        juce::File::userHomeDirectory).getChildFile("Heddle")
        .getChildFile("remember.log"));
    if (log.existsAsFile()) {
        // Lines look like: "18-10-26 17:02  remember InstallDir=... Vst3Dir=..."
        // Vst3Dir is the last field, so its value runs to end-of-line (trailing
        // backslash included in the stored path). Take the LAST matching line
        // (the log is append-only, one line per install).
        const auto lines =
            juce::StringArray::fromLines(log.loadFileAsString().trim());
        for (int i = lines.size() - 1; i >= 0; --i) {
            const juce::String& l = lines[i];
            const juce::String marker("Vst3Dir=");
            const juce::int64 p = l.indexOf(marker);
            if (p < 0) continue;
            const juce::String val = l.substring(p + marker.length()).trim();
            if (val.isEmpty()) continue;
            const juce::File c = findControlIn(juce::File(val));
            if (c.isDirectory()) return c;
        }
    }
#endif
    for (const char* d : {
             "C:/Program Files/Common Files/VST3",
             "C:/Program Files (x86)/Common Files/VST3",
         }) {
        const juce::File c = findControlIn(juce::File(d));
        if (c.isDirectory()) return c;
    }
    // Last resort: the fallback bundle the installer ships next to the exe
    // (<install dir>\loader\vst3\HeddleControl.vst3\...). Makes the bat
    // a plain `heddle_loader.exe 9100` — all path logic lives here.
    {
        const juce::File bundled = findControlIn(
            juce::File::getSpecialLocation(juce::File::currentExecutableFile)
                .getParentDirectory().getChildFile("vst3"));
        if (bundled.isDirectory()) return bundled;
    }
    return {};
}

int main(int argc, char** argv) {
    // Arg handling: [listenPort=9100] [extra-VST3-bundle ...].
    // The primary HeddleControl.vst3 (legacy: HeddleProxy.vst3) is auto-discovered (registry -> remember.log
    // -> defaults); extra bundles are loaded after it for a fuller setup.
    std::vector<std::string> bundlePaths;
    int listenPort = 9100;
    bool first = true;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (first && a.find_first_not_of("0123456789") == std::string::npos
            && a.size() <= 5) {
            listenPort = (int)std::strtol(a.c_str(), nullptr, 10);
        } else {
            bundlePaths.push_back(a);
        }
        first = false;
    }

    juce::File proxyFile;
    if (!bundlePaths.empty()) {
        proxyFile = juce::File(bundlePaths[0].c_str());
    } else {
        proxyFile = discoverControlVst3();
        // OFF-BY-One FIX (2026-12-08, task 00007): the print/load loops below
        // start at index 1, assuming bundlePaths[0] == the primary proxy. In
        // the no-args case the primary was NEVER pushed (proxyFile is a
        // separate variable), so the auto-added bridge sat at index 0 and was
        // silently skipped — "the loader does not auto-start the bridge" on
        // every bat run. Push the discovered primary first, then the bridge:
        // no-args -> [proxy, bridge]; explicit args unchanged -> [primary,
        // extras...]. The guard below still means "no explicit bundles"
        // (size <= 1: just the primary we pushed).
        if (!proxyFile.getFullPathName().isEmpty())
            bundlePaths.push_back(proxyFile.getFullPathName().toStdString());
    }
    // Full-test setup: when the caller passes no explicit bundles, also load
    // the bridge bundle (HeddleRack.vst3 >=0.1.17 or legacy HeddleLink.vst3 —
    // same remembered Vst3Dir) — mirrors the Ableton session where control
    // and bridge live in one DAW process. Explicit args always take
    // precedence (power users can load exactly what they want).
    if (bundlePaths.size() <= 1) {
        const juce::File bridge = rememberedBridgePath();
        if (bridge.isDirectory()) {
            const std::string bp = bridge.getFullPathName().toStdString();
            if (bp != proxyFile.getFullPathName().toStdString())
                bundlePaths.push_back(bp);
        }
    }
    std::string vst3Path = proxyFile.getFullPathName().toStdString();
    if (vst3Path.empty()) {
        std::fprintf(stderr,
            "usage: %s [listenPort=9100] [extra-VST3-bundle ...]\n"
            "(no HeddleControl.vst3 found - legacy HeddleRack.vst3 (<0.1.17)"
            " / HeddleProxy.vst3 also tried; searched: HKCU remembered"
            " Vst3Dir, %%USERPROFILE%%\\Heddle\\remember.log, Common"
            " Files\\VST3)\n",
            argv[0]);
        return 2;
    }
    std::printf("using VST3: %s\n", vst3Path.c_str());
    for (std::size_t i = 1; i < bundlePaths.size(); ++i)
        std::printf("extra VST3: %s\n", bundlePaths[i].c_str());

    // Crash-dump handler FIRST (before any JUCE / plugin init), then the log.
    installCrashDumpHandlers();
    fieldLog("LOADER-START heddle_loader vst3=" + juce::String(vst3Path.c_str()) +
             " port=" + juce::String(listenPort) + " pid=" + juce::String(fieldPid()));
    step(("LOADER-START vst3=" + vst3Path + " port=" + std::to_string(listenPort) +
          " pid=" + std::to_string(fieldPid())).c_str());

    std::signal(SIGINT, onSignal);

    step("init JUCE GUI");
    juce::initialiseJuce_GUI();

    juce::File file(juce::String(vst3Path.c_str()));

    juce::AudioPluginFormatManager mgr;
    mgr.addDefaultFormats();

    // FIX 2026-12-09 preconfig injection: JUCE's VST3 host wrapper SWALLOWS
    // setStateInformation (instrumented run: the plugin's DBG-STATE entry
    // never fired through it), so the loader's port/host config never
    // reached the engine — it stayed on the constructor default
    // 0.0.0.0:9100 while the fake surface sent to the CLI port (nothing
    // listening -> empty learn list, dead DISCOVER, "TouchOSC won't
    // connect"). Inject the same JSON via an env var that ProxyProcessor
    // reads in its constructor. DAWs never set it -> normal state restore
    // is unaffected.
    const std::string preJson =
        "{\n"
        "  \"listen_port\": " + std::to_string(listenPort) + ",\n"
        "  \"listen_host\": \"127.0.0.1\",\n"
        "  \"mode\": \"only-control\",\n"
        "  \"targets\": [],\n"
        "  \"routes\": []\n"
        "}\n";
#if JUCE_WINDOWS
    ::SetEnvironmentVariableA("HEDDLE_RACK_PRECONFIG", preJson.c_str());
#else
    extern "C" int setenv(const char*, const char*, int);
    ::setenv("HEDDLE_RACK_PRECONFIG", preJson.c_str(), 1);
#endif

    // Owning vector (createPluginInstance hands back unique_ptr). The proxy
    // is allInstances[0]; extras follow.
    std::vector<std::unique_ptr<juce::AudioProcessor>> allInstances;
    {
        auto p = loadBundle(mgr, file, "HeddleControl");
        if (p == nullptr) return 3;
        allInstances.push_back(std::move(p));
    }
    juce::AudioProcessor* instance = allInstances[0].get();

    // Extra bundles (e.g. HeddleRack.vst3) in the SAME process: mirrors the
    // Ableton setup where both live in one DAW process, so cross-instance
    // teardown effects are covered too. A failed extra is non-fatal — the
    // crash-repro target is the proxy.
    for (std::size_t i = 1; i < bundlePaths.size(); ++i) {
        const juce::File extra(bundlePaths[i].c_str());
        if (!extra.exists()) {
            step((("EXTRA BUNDLE NOT FOUND (skipping): " +
                   bundlePaths[i]).c_str()));
            continue;
        }
        if (auto p = loadBundle(mgr, extra, "extra"))
            allInstances.push_back(std::move(p));
    }

    // Pump before pre-config so the processor's 200 Hz timer is already
    // ticking (a DAW's message loop runs from instantiation), and the lazy
    // engine-start (first tick) is exercised before the editor opens.
    {
        const auto end = std::chrono::steady_clock::now() +
                         std::chrono::duration<double>(2.0);
        while (std::chrono::steady_clock::now() < end)
            juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    }
    step("pump-before-config done (processor timer live)");

    // Pre-config: the env var (above) is what the processor actually read at
    // construction; this setStateInformation call is kept as a belt-and-
    // braces path (works if/when the host wrapper forwards state). Empty
    // targets/routes pass validate() (the loops no-op), so the engine binds
    // the listen port with no downstream targets — enough to pump the
    // RECEIVED/learn list.
    {
        const std::string& j = preJson;
        instance->setStateInformation(j.data(), (int)j.size());
        step(("setStateInformation ok (listen 127.0.0.1:" +
              std::to_string(listenPort) + " only-control)").c_str());
        fieldLog("LOADER pre-config applied port=" + juce::String(listenPort));
        // Let the engine bind + first pump before we start sending.
        const auto end = std::chrono::steady_clock::now() +
                         std::chrono::duration<double>(1.0);
        while (std::chrono::steady_clock::now() < end)
            juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    }

    Surface surface;
    surface.port = listenPort;
    surface.start();

    juce::AudioProcessorEditor* ed = instance->createEditor();
    step("createEditor returned");
    if (ed != nullptr) {
        ed->setSize(980, 720);
        ed->addToDesktop(0);
        // Once on the desktop the editor IS a window; setBounds moves it to a
        // visible spot (off the top-left corner).
        ed->setBounds(260, 60, 980, 720);
        step("editor on desktop (drag from RECEIVED onto route rows)");
    } else {
        step("createEditor returned NULL (no GUI editor)");
    }

    // Loader control window.
    auto* win = new LoaderWindow([] { g_stop = true; });
    std::vector<std::string> hostedNames{vst3Path};
    for (std::size_t i = 1; i < bundlePaths.size(); ++i)
        hostedNames.push_back(bundlePaths[i]);
    auto* panel = new LoaderPanel(hostedNames, listenPort, [] { g_stop = true; });
    win->setContentNonOwned(panel, true);
    win->setBounds(20, 40, 620, 470);
    // Park bottom-right so it never covers the plugin editor (which opens
    // top-left at 260,60) - 2026-12-09: user could not spot the editor.
    {
        const auto desk = juce::Desktop::getInstance()
                              .getDisplays().getTotalBounds(false);
        win->setBounds(desk.getRight() - 640, desk.getBottom() - 490, 620, 470);
    }
    win->setVisible(true);
    win->toFront(true);
    step("loader window up — interact with the plugin editor; STOP to quit");
    fieldLog("LOADER window up (ready for drags)");

    // Persistent pump: this IS the message thread, so the plugin's processor
    // timer (engine pump) and editor timer (learn refresh) tick here exactly
    // as in a DAW, and drag events are processed here. No timed exit.
    int ticks = 0;
    while (!g_stop) {
        juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
        if (++ticks % 40 == 0) {  // ~2 s
            step("pump alive");
        }
    }

    step("STOP requested — cleaning up");
    fieldLog("LOADER-STOP (clean) pid=" + juce::String(fieldPid()));
    surface.stopAll();
    if (ed != nullptr) {
        // The desktop owns the editor once added; closing it deletes it.
        // Just detach the window reference; do not double-free.
        ed = nullptr;
    }
    for (auto& p : allInstances) p->releaseResources();
    {
        // Let the processor's stopTimer()/engine_.stop() in its destructor
        // run on the message thread.
        const auto end = std::chrono::steady_clock::now() +
                         std::chrono::duration<double>(0.5);
        while (std::chrono::steady_clock::now() < end)
            juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    }
    delete panel;
    delete win;
    step("LOADER_EXIT_CLEAN");
    std::fflush(stdout);
    return 0;
}