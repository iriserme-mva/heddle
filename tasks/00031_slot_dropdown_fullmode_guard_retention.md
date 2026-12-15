# 00031 — slot dropdown (unified) + raw-mode rename + name-based chain configs

Status: IMPLEMENTED in 0.1.42 (`a4cbd7f`, 2026-12-15) — user design decisions confirmed 2026-12-14 (his reply
to the field-round analysis): "at least lets rename [full] to raw",
"slot drop down - why 0 is treated differently? lets unify, used means
something is saved", "lets maby have one per registered name, so they
are easy to resolve by name". Build on his go.

## Decisions (user, 2026-12-14)

- D1 mode "full" -> renamed **"raw"** (semantics unchanged: forward every
  received message as-is to all enabled targets). It stays a mode (it is
  the mirror/diagnostic path - this very round was diagnosed through it),
  but the name no longer implies "more than only-control". Config
  compatibility: parsing accepts legacy "full" as "raw" (old configs and
  VST3 states keep working; no migration).
- D2 slots UNIFIED: every slot, 0 included, uses `configs\slot-<N>.json`
  ("used" = that file exists -> the dropdown glyph). Legacy
  `settings_control.json` is read as a slot-0 fallback when `slot-0.json`
  is absent (read-only compat; the first save writes slot-0.json).
- D3 chain configs are **one per registered name**: the rack writes
  `configs\host\<sanitized chainName>.json` (e.g. "test 1" ->
  `test 1.json`), OVERWRITTEN per launch - no more per-launch
  accumulation, and files resolve by the same name the host publishes to
  the registry (repopulation matches on it). Empty chainName falls back
  to `chain-<prefix>.json`. The old retention idea is REPLACED by this
  (nothing accumulates; legacy chain-<prefix> files stay inert - safe to
  delete by hand).

## Field evidence from this round (2026-12-13/14 session, his logs)

- 0.1.33 F2 CONFIRMED IN THE FIELD: control.log
  `targets: repopulated 'test 1' port 56285 -> 54687 (retry)` — the
  bounded retry repointed the target at the fresh host (published
  `heddle.4c8499b8 = 54687,47252,test 1`).
- TouchOSC -> control WORKS: `oscRecv=161 raw=161 last=/fader2`
  (decoded fine).
- Host side: `oscHandle` bursts (n=1 @113ms, n=22) = messages ARRIVED
  and were dispatched — then silently dropped: the saved config had
  **mode="full"**, which forwards raw surface addresses (/fader1, /xy1)
  with no route mapping; the host knows no such addresses and drops
  them WITHOUT logging. The 4 routes (ProQ3 Band 1 Frequency/Gain/
  Shape/Enabled) only act in "only-control" mode. Default mode IS
  "only-control" (proxy.hpp) — his was switched by hand at some point.
- Fix for him: MODE dropdown -> "only-control" (mode change auto-commits
  and rebinds). No new binary needed.
- Side observation: the 10:55 launch wrote chain-heddle.4c8499b8.json
  into the OLD Documents\Heddle (rack reuses lastConfig's parent dir
  when it still exists) — resolves itself once the old dir is deleted
  (fallback = configs\host\).

## Tasks

- [x] T1 **Slot dropdown, unified naming** (D2): replace the SLOT
      TextEditor with a ComboBox 0..99; every item prefixed
      `● <n>` (slot file exists) / `○ <n>` (empty) - UNIFORM, slot 0 is
      no longer special: `configs\slot-0.json` like all others. Legacy
      `settings_control.json`: read-only fallback for slot 0 when
      `slot-0.json` is absent (paths::controlSlotFile(0) gains the
      fallback; first save writes slot-0.json). Refresh glyphs on popup
      open + after saves. Selection -> existing slotParam_ path
      (VST3-persisted per project).
- [x] T2 **Raw-mode rename + diagnosis** (host-side unknown-address logging already existed since 0.1.34: `warnedUnknownAddr_`, once per address) (D1): mode "full" -> "raw"
      (UI label + status text; proxy.cpp/parse accept legacy "full" =
      "raw"; engine behavior unchanged). Status line names the trap:
      `raw (passthrough - routes inactive)`. HOST logs unknown OSC
      addresses rate-limited (`osc: unknown address '/fader1' (x12)`,
      once per unique address per run) so a raw misconfig is visible in
      the host log instead of silent (this round's exact confusion).
- [x] T3 **Name-based chain configs** (D3): launchChainHost + onSave
      write `configs\host\<sanitized chainName>.json` (sanitized:
      <>:"/\|*? and control chars -> '_'; spaces kept), overwritten per
      launch - one file per registered name, resolving by the same name
      the registry publishes. chainName empty -> `chain-<prefix>.json`
      fallback. lastConfig reuse logic keeps working (parent dir +
      existence check). No retention pruning (nothing accumulates);
      legacy chain-<prefix> files stay inert (user deletes by hand).
      NOTE: the ring prefix itself stays random per launch (shared-memory
      ring names + registry value names are the collision-safe part; the
      config FILENAME is cosmetic/resolvable).

## Acceptance
- Slots: dropdown lists 0..99, uniform ●/○ (slot file exists), slot-0.json
  is the slot-0 file; a legacy settings_control.json still loads (and is
  superseded by slot-0.json on first save).
- Raw mode: UI + status say "raw"; legacy configs with "full" load and
  behave as raw; host log names unknown OSC addresses once per address.
- Chain configs: launching a named chain twice yields ONE file
  (`<name>.json`) with fresh content; unnamed chains still get
  chain-<prefix>.json; pq3.json-style manual saves untouched.