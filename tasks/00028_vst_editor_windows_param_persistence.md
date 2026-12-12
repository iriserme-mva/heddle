# 00028 — Double-click a rack VST → host opens its editor window; param persistence per chain

Status: **APPROVED + DECIDED (user 2026-12-12): (1) save ALL params,
(2) save ONLY on editor-window close (user narrowed it: "saved config is
always user driven" — consequence accepted: OSC-only sessions that never
close an editor do not persist), (3) one window per slot. Building now.**
Requested 2026-12-12 (field message after 0.1.30 tests all green: TouchOSC
works — `oscRecv=646 raw=646 last=/fader2`; reopen/rows ✓; lifecycle ✓).

## Goal (user's words, condensed)
Double-clicking a VST in the rack's list should make the HOST open that
plugin's own editor window, so we can:
- **A.** watch its controls move (OSC sets visible live — debugging/usability);
- **B.** preconfigure it manually, and have manual (non-OSC) parameter
  changes stored in the current rack's settings so they survive reloads.

## Why it's doable (existing seams, verified in code 2026-12-12)
- The host already loads the real plugins; `IPluginBackend`
  (core/include/heddle/chain.hpp) is the JUCE-side seam: `load()` enumerates
  params, **`setParams(slotId, namedValues)` already pushes named values into
  a live slot — that IS the restore path** (values file → backend per slot).
- The host's OSC server + address parsing (core/src/osc.cpp) is the command
  seam; the rack already sends OSC to the host (sets, vst-down) — one more
  address, same path (`sendVstDownOsc`-style helper generalized).
- Per-chain isolation ANSWERS the coexistence worry: every rack has its own
  `chain-<prefix>.json` + own host process + own ring. Values persist in a
  per-chain sidecar → multiple racks/chains can never cross-talk. The rack's
  own settings file (hostExe/autoStart/…) stays global as today.
- JUCE: `AudioProcessor::createAudioProcessorEditor()` gives the plugin's UI
  as a Component; host wraps it in a `juce::DocumentWindow`. The host runs
  with a hidden CONSOLE (CREATE_NO_WINDOW) but is a GUI-capable process —
  real windows open fine (same as --gui). Editors live on the message
  thread (host already has one: the 200 Hz timer).

## Design (recommended defaults — veto any)
1. **Command**: `/chain/ui/<slotToken>` + int arg (1 = open/toggle,
   0 = close). Rack double-click sends toggle. New `ParamAction::Op::Ui`
   in osc.cpp (+ unit test).
2. **Window model**: one window per slot, title = plugin name; re-open
   toggles focus/closes. Closing the window = the save trigger.
3. **Values sidecar**: `<chainConfig>.values.json` next to the chain config
   (e.g. `chain-heddle.3f8d2cbe.values.json`):
   `{"values": {"<slotId>": {"<paramName>": <normalized 0..1>, ...}}}`.
   **DECIDED: written ONLY when an editor window is closed** (user: every
   save must be a deliberate user act). Loaded + applied at startup AFTER
   chain load, BEFORE audio starts (via backend.setParams — existing
   path), logged ("restore: N value(s) applied to M slot(s)").
   NOTE: when task 00029 lands, chain configs move to
   `%USERPROFILE%\Heddle\configs\host\` — the sidecar follows automatically
   (its path is derived from the host's argv, never hardcoded).
4. **Save scope — DECIDED: ALL params** (last state wins; OSC-set positions
   also resume; no cross-plugin protocol needed).
5. **Backend extensions** (host-side JUCE backend impl):
   `getParams(slotId) -> vector<pair<name, normValue>>` (live snapshot) and
   native processor access for editor creation (per-slot map already exists
   in the backend impl — expose `AudioProcessor*` by slotId).
6. **Rack UI**: slot-list row double-click → `/chain/ui/<slotToken>` toggle
   (mouseDoubleClick on the row's label/list; rows already know slot ids).

## Tasks
- [x] T1 osc.cpp/osc.hpp: `/chain/ui/<slot>[/<int>]` parse + unit test.
      **CHANGED during build: used top-level `/heddle/ui` [slot:string]
      [action:int] instead (follows the /heddle/vst-down precedent, zero
      collision with /chain/<slot>/<param>) -- NO core changes needed.**
- [x] T2 host backend: ~~getParams()~~ NOT NEEDED (chain model carries
      id/title; backend.paramValue() reads live) + `processorFor()` added
      (native AudioProcessor accessor for editor creation).
- [x] T3 host: UiWindow (DocumentWindow subclass; fork API is
      closeButtonPressed(), NOT buttonClicked(Button*)), open/toggle/close,
      deferred removal via the 200 Hz timer (pendingUiClose_ -- a window
      must not delete itself inside its own handler), /heddle/ui handling.
- [x] T4 host: sidecar `<chain>.values.json` (nlohmann) -- save on editor
      close ONLY (+ the OSC action=0 close path, same deliberateness);
      restore at startup after chain.load via backend.setParams.
- [x] T5 rack: DblClickListBox (fork: getRowContainingPosition) ->
      proc_.sendUiRequest(slotId) -> /heddle/ui [id, 1].
- [x] T6 tests LIVE (chain slot = built HeddleControl.vst3, port 9112):
      open -> window "HeddleControl (Heddle)" 860x760 enumerated via
      EnumWindows; OSC close -> "values: saved 2 param(s) across 1 slot(s)"
      + sidecar `{"values":{"ctl":{"Bypass":0.0,"Config Slot":0.0}}}`;
      restart -> "values: restored 2 value(s) to 1 slot(s)". Bug found and
      fixed en route: the OSC action=0 close path skipped the save (only
      the button lambda saved). Rack double-click: code-reviewed, NOT
      headless-testable -> user field-test.
- [ ] T7 docs: docs/OSC.md command table, STATUS, version bump,
      ship + email per standing flow.

## Verification log (2026-12-12)
Build green; core tests pass; live cycle above PASS; smoke plugin has no
editor (hasEditor=false) -- used HeddleControl.vst3 as the test slot.

## Risks / notes
- VST3 editors under a non-DAW JUCE host: generally fine (JUCE supports
  it), but per-plugin quirks exist — smoke-plugin test first, then the
  user's real chain (ProQ3) in the field. If a plugin's editor refuses,
  log it loudly and keep the host alive (window failure != chain failure).
- Editors must not disturb audio: creation/teardown on the message thread;
  process() untouched.
- Values are NORMALIZED (0..1) — stable across reloads of the same plugin;
  unknown names after a plugin swap are skipped silently (backend contract).
- NOT detectable: whether the user wants per-slot enable/disable of
  persistence — sidecar presence per chain is already the switch (delete
  file = off).

## Decision points for the user
1. Save scope: ALL params (recommended) vs only-non-OSC (needs Control
   protocol work)?
2. Save triggers: editor-close + shutdown (recommended) — also periodically
   while a window is open?
3. Window model: one-per-slot toggle (recommended) vs single window with
   slot tabs?