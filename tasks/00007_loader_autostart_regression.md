# Loader auto-start regression: bridge not launched, no dual VST instances

**Status:** Root-caused + fixed + locally verified (2026-12-08). The off-by-one:
in the no-args case the discovered primary was never pushed into `bundlePaths`
(it lived in the separate `proxyFile` variable), so the auto-added bridge sat at
index 0 while BOTH the print and load loops start at index 1 → bridge silently
skipped on every bat run. Fix in `host/src/loader.cpp` main(): push the
discovered primary into `bundlePaths[0]` first; explicit-arg behavior unchanged.
Rebuilt + local run now shows `extra VST3: ...HeddleBridge.vst3` +
`instantiate ok (extra)` + `prepareToPlay ok (extra)`; UDP bind confirmed
(0.0.0.0:9100). Standing test: `scripts/osc_loader_probe.py`. Field proof
waits for the 0.1.15 MSI.
**Target version:** 0.1.15
**Description:** User field test of the last shipped build: the loader/bat does NOT
auto-start the bridge and does NOT open two separate VST-runner instances (bridge +
proxy), despite `39e0afa` ("load proxy AND bridge for the full test"). Hypothesis to
check first: the loader's VST3 discovery depends on `HKCU\Software\Heddle\Remembered\
Vst3Dir` — which the remember-paths CA NEVER wrote (fixed 2026-12-08, `6da6fcd`) — so
on the user's box discovery fell back to remember.log/defaults and may have found only
one bundle. If so, the regression is partly downstream of the fixed bug; still needs
local reproduction + proof of dual auto-load before shipping.
**References:** commit `39e0afa`; installer/heddle_loader.msi.wxs; host/src/loader.cpp
(discovery order registry → remember.log → defaults → bundled); user audio 2026-12-08.
**Next steps:** run run-loader-test.bat locally; verify both instances auto-load and
log lines; fix whatever fails; fold into the 0.1.15 single MSI.
