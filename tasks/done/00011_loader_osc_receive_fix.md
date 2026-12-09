# Loader OSC receive chain: fake-surface NUL bug + swallowed preconfig

**Status:** DONE (2026-12-09, shipped as 0.1.16b, commit edb2403)

**Description:** User field report on 0.1.16: loader runs, Rack editor opens
(console-proven), but RECEIVED/DISCOVERED lists stay empty, DISCOVER does
nothing, TouchOSC "can't connect", and heddle_loader.exe vanishes between bat
runs.

**Root causes (proven with DBG instrumentation):**
1. `bareOscFloat()` in loader.cpp omitted the NUL terminator (inserted
   `n4 - n` pad zeros instead of `n4 - addr.size()`), so every fake-surface
   datagram was one byte short → address ran into type tags → `oscDecode`
   failed → engine silently dropped everything. The learn list never filled
   in ANY loader build (Dec 3 field log: `learnRows=0` throughout).
2. JUCE's VST3 host wrapper does not forward `setStateInformation` to the
   processor — the loader's preconfig never arrived; the engine always bound
   its constructor default `0.0.0.0:9100` while the fake surface sent to the
   CLI port. Fix: `HEDDLE_RACK_PRECONFIG` env-var injection (loader sets it
   before instantiation; ProxyProcessor parses it in the constructor).
   DAW state path untouched.

**Also fixed:** Defender quarantine of the unsigned exe in the field (user
action: restore + folder exclusion — documented in the ship email); editor
label rename residue ("Heddle Proxy" → "HeddleRack"); loader window parked
bottom-right (was covering the editor, which has an empty window title and
is therefore invisible in Task Manager).

**Verification:** DBG-START on the CLI port; DBG-PUMP decodes `/fader1`;
learn rows 0→13 (exact expected count); core tests 79/79; bat 7/7; silent
cycle 30/30; dark check of the ship MSI.
