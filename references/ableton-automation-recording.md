# Ableton automation recording workflow (VST params, no import path)

Context: Heddle-side exports (plugin presets / state chunks / values sidecar)
carry STATIC settings + plugin-internal mod state. Ableton has NO automation
import — automation clips/envelopes only exist inside .als projects, so the
Ableton-side landing spot for parameter MOVES is real-time recording.
Verified against the Ableton Live 12 reference manual (ableton.com/en/manual/
automation + /using-plug-ins), 2026-12-15.

## Why re-riding is manual

TouchOSC speaks OSC; Ableton receives neither OSC nor (without a MIDI source +
MIDI Map) can be driven from the Heddle control path. The Ableton-side VST
instance is not under Heddle control. So: ride with mouse/trackpad inside
Ableton while recording, mirroring the moves made on the chain side.

## Recording workflow (Arrangement View)

1. Open the track with the VST (e.g. Pro-Q3).
2. Enable **Automation Arm** (Control Bar button — line with two circles).
3. Optional prep for plugins with >64 parameters (Pro-Q3 exposes ~517, so the
   Live panel starts EMPTY):
   - Device header → **Configure** → click parameters in the plugin's own
     window to add them to the Live panel; or
   - just ride the plugin's floating window during recording — adjusted
     parameters are captured automatically and get added to the Live panel
     afterwards.
4. Press transport **Record** (starts playback + recording).
5. Ride the parameters:
   - plugin's own window (float it next to the chain editor for reference), or
   - Live panel sliders, or
   - the panel's **X-Y field** — assign any two parameters via the dropdowns
     under it. This mirrors a TouchOSC XY pad exactly (e.g. Band 1 Frequency +
     Band 1 Gain).
6. Stop. Envelopes land in the track's automation lane (**A** key = Automation
   mode). Red LED next to a parameter = automated.

## Recording workflow (Session View)

1. Enable **Automation Arm**, arm the track.
2. **Session Record** → ride → stop. Envelopes land in the CLIP (view/edit:
   Clip View → Envelope Editor → **Aut** toggle → Device/Control choosers).
3. Bonus: Record, Warp & Launch settings → "Record Session automation in:
   All Tracks" captures automation in playing clips even if the track isn't
   armed (overdub automation without recording notes).
4. Copying the clip to Arrangement carries the automation with it.

## Behavior notes (manual-verified)

- Mouse rides = **touch** behavior (parameter snaps back to the recorded value
  on mouse release). MIDI-controller rides = **latch** (holds last value).
- First-time Session-clip recording is latch regardless of input method.
- Adjusting a parameter WITHOUT recording = override (LED goes gray);
  re-enable via the Control Bar "Re-Enable Automation" button or the
  parameter's context menu.
- New adjustments while recording OVERWRITE existing automation on the same
  parameter.
- Check what got recorded: Automation mode (**A**) → Device/Control choosers
  per track; "Show Adjusted Envelopes Only" trims the list.

## Full settings migration (static + moves)

1. Static dials: plugin's own preset (chain editor → Save Preset → load in the
   Ableton instance) or Heddle state-chunk export (not yet built — ask).
2. Moves: record on top, per above.
3. Verify correspondence: the chain's values sidecar
   (`%USERPROFILE%\Heddle\configs\<chain>.values.json`) lists every parameter
   value the chain holds — cross-check against the Ableton instance's panel
   after loading the preset.