HeddleProxy standalone VST3 loader - test WITHOUT Ableton
=========================================================
WHY THIS EXISTS
  The drag-and-drop crash in Ableton left no minidump: Ableton appears to
  kill the process without a catchable in-DLL exception, so the 0.1.14c
  in-DLL dump handler never fires. This loader hosts the REAL
  HeddleProxy.vst3 in its own process. Any real fatal exception now writes a
  minidump from OUTSIDE the plugin:
    - crash-host-<pid>-<t>.dmp   (the loader's own SEH handler)
    - crash-<pid>-<t>.dmp        (the plugin's own 0.1.14c handler, which is
                                  also armed in-process and catches more)
  Both land next to debug.log.

WHAT IT DOES
  1. Installs nothing else; loads the real HeddleProxy.vst3 AND
     HeddleBridge.vst3 in the same process (the full Ableton setup).
     Each is found in this order (first hit wins):
       a. HKCU\Software\Heddle\Remembered\Vst3Dir - the path your Heddle
          installer saved when you picked the VST3 folder (e.g.
          "D:\Program Files\VST Plug-ins x64\VST3"). This is the record
          the loader trusts; remember.log is only its trace.
       b. the last "Vst3Dir=" line in %USERPROFILE%\Heddle\remember.log
       c. C:\Program Files\Common Files\VST3 (and the x86 variant)
       d. the fallback bundle shipped with the loader
     If a bundle is not found it is skipped (a missing bridge never blocks
     the proxy, which is the crash target).
  2. Pre-configures it exactly like a DAW save does (setStateInformation):
     listen on 127.0.0.1:9100, only-control mode, no targets. Nothing is sent
     anywhere - the traffic is local loopback only.
  3. Runs a built-in fake OSC surface (10 addresses, ~8 messages/s,
     loopback) so the editor's RECEIVED list fills on its own. No TouchOSC,
     no Ableton, no network.
  4. Opens the plugin editor on your desktop plus a small loader window
     (STOP button). A crash-dump handler is armed BEFORE the plugin loads.

HOW TO TEST
  1. Run  C:\Program Files\Heddle\loader\run-loader-test.bat
     (or:  heddle_loader.exe [port=9100] [extra-VST3-bundle ...]
            with no paths, discovery runs automatically)
  2. Wait for the editor window. The RECEIVED list should start filling.
  3. Drag rows from RECEIVED onto the route table, exactly as in Ableton.
     Repeat many times. IMPORTANT: do a second trial after the first - the
     field crash has hit on the second trial, after release.
  4. When done, click STOP (or close the loader window) for a clean exit.

IF IT CRASHES - SEND ME (from %USERPROFILE%\HeddleProxy\):
    crash-host-*.dmp   (if present)
    crash-*.dmp        (if present)
    debug.log
  I keep the matching PDBs (loader + plugin) on my side, so I can
  symbolicate both host-side and plugin-side frames from your dumps.

INTERPRETING THE OUTCOME
  - Crashes in the loader   -> we get a dump with the exact faulting stack;
                                root cause identified, fixed in the next build.
  - Many clean drags, never -> the fault localizes to Ableton's
    crashes here               drag-and-drop glue (or its interaction with our
                                editor), not the plugin logic.

NOTES
  - The loader is a plain GUI process; close it with STOP, no DAW state.
  - If the editor's RECEIVED list stays empty, check that port 9100 is free
    (or pass a different port) and look at debug.log for
    "LOADER fake-surface start port=...".
  - Everything (loader + fallback VST3) is a diagnostic build matching the
    0.1.14c field binary, so dump symbolication is exact.
