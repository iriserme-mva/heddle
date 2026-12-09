Heddle VST3 test loader - drag-and-drop testing WITHOUT Ableton
===============================================================
(0.1.15: the loader now ships INSIDE the main Heddle MSI - no separate
loader installer. It lives in <install dir>\loader\, default
C:\Program Files\Heddle\loader\, and moves with your chosen install path.)

WHY THIS EXISTS
  The drag-and-drop crash in Ableton left no minidump: Ableton appears to
  kill the process without a catchable in-DLL exception, so the in-DLL dump
  handler never fires. This loader hosts the REAL HeddleControl.vst3 in its
  own process. Any real fatal exception writes a minidump from OUTSIDE the
  plugin:
    - crash-host-<pid>-<t>.dmp   (the loader's own SEH handler)
    - crash-<pid>-<t>.dmp        (the plugin's own handler, also armed
                                  in-process, catches more)
  Both land next to debug.log.

WHAT IT DOES
  1. Loads the real HeddleControl.vst3 AND HeddleRack.vst3 in the same
     process (the full Ableton setup). Each is found in this order
     (first hit wins):
       a. HKCU\Software\Heddle\Remembered\Vst3Dir - the path your Heddle
          installer saved when you picked the VST3 folder. The 0.1.15+
          installer writes this record reliably (and appends a
          "reg=ok" line to remember.log as proof).
       b. the last "Vst3Dir=" line in %USERPROFILE%\Heddle\remember.log
       c. C:\Program Files\Common Files\VST3 (and the x86 variant)
       d. the fallback bundle shipped under loader\vst3\
     If a bundle is not found it is skipped (a missing bridge never blocks
     the proxy, which is the crash target).
  2. Pre-configures the proxy exactly like a DAW save does
     (setStateInformation): listen on 127.0.0.1:9100, only-control mode,
     no targets. Nothing is sent anywhere - loopback only.
  3. Runs a built-in fake OSC surface (10 addresses, ~8 messages/s,
     loopback) so the editor's RECEIVED list fills on its own.
  4. Opens the plugin editor on your desktop plus a loader window (STOP
     button). A crash-dump handler is armed BEFORE the plugin loads.

HOW TO TEST
  1. Run  <install dir>\loader\run-loader-test.bat
     (default: C:\Program Files\Heddle\loader\run-loader-test.bat;
      or: heddle_loader.exe [port=9100] [extra-VST3-bundle ...] -
      with no paths, discovery runs automatically)
  2. Wait for the editor window. The RECEIVED list should start filling.
     The loader stdout must show BOTH "using VST3: ...HeddleControl.vst3"
     and "extra VST3: ...HeddleRack.vst3" (0.1.15 fixed an off-by-one
     that silently skipped the bridge on no-args runs).
  3. Drag rows from RECEIVED onto the route table, exactly as in Ableton.
     Repeat many times. IMPORTANT: do a second trial after the first - the
     field crash has hit on the second trial, after release.
  4. When done, click STOP (or close the loader window) for a clean exit.

FIREWALL (OSC devices / TouchOSC)
  The plugin binds UDP 0.0.0.0 (all interfaces) on its listen port, so a
  device or phone on the LAN can reach it - but Windows Firewall asks per
  EXECUTABLE. Ableton's rule does NOT cover heddle_loader.exe. On the first
  run, allow access on Private networks when the prompt appears, or check
  Firewall > Allow an app: "heddle_loader" must be ticked. A blocked
  loader shows as: loopback works, LAN devices never connect.

IF IT CRASHES - SEND ME (from %USERPROFILE%\HeddleProxy\):
    crash-host-*.dmp   (if present)
    crash-*.dmp        (if present)
    debug.log
  I keep the matching PDBs (loader + plugin) on my side, so I can
  symbolicate both host-side and plugin-side frames from your dumps.

NOTES
  - The loader is a plain GUI process; close it with STOP, no DAW state.
  - If the editor's RECEIVED list stays empty, check that port 9100 is free
    (or pass a different port) and look at debug.log for
    "LOADER fake-surface start port=...".
  - Loader + fallback VST3 bundles are the same build as the MSI's main
    binaries (one commit), so dump symbolication is exact.

RENAME MAP (0.1.16)
  HeddleProxy  -> HeddleControl   (the chain-hosting main plugin)
  HeddleBridge -> HeddleRack   (the DAW-facing shared-memory bridge)
  The loader discovers BOTH name pairs (current first, legacy fallback), so
  older bundles keep working. KEPT on legacy names on purpose: the field-log
  directories ~\HeddleProxy\ and ~\HeddleBridge\ (debug.log lives there),
  the ring names heddle.bridge.in/out, and the heddle-proxy.exe tool.
  Field-log banners now read "plugin=HeddleControl"/"plugin=HeddleRack"
  (older logs say plugin=HeddleProxy/plugin=HeddleBridge).
