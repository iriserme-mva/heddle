# 00031 — slot dropdown UI + full-mode guard + chain-config retention

Status: PLANNED (user field round 2026-12-14 after installing 0.1.33;
items 1+3 are asks, item 2 is a diagnostic hardening born from the
same round). Build on his go — the OSC routing "bug" from that round
was CONFIG (mode=full), fixed in the UI, no code needed.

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

- [ ] T1 **Slot dropdown with in-use icons** (user: "not sure how to use
      slots, mb have instead a dropdown, showing with icon next to id is
      whether it's already in use"): replace the SLOT TextEditor with a
      ComboBox 0..99. Item text prefixed with a status glyph:
      `● <n>` = that slot's table file exists on disk
      (configs\slot-<n>.json; slot 0 = settings_control.json), `○ <n>` =
      empty. Refresh on popup open + after any save that creates/removes
      a file. Selection -> the existing slotParam_ path (VST3-persisted
      per project). Keep the numeric entry as an "Other..." affordance?
      (decide at build; default: dropdown only, per his "instead").
- [ ] T2 **Full-mode guard/diagnosis** (prevents the exact confusion of
      this round): status line shows `full (RAW passthrough — routes
      inactive)` when mode=full; and the HOST logs unknown OSC addresses
      rate-limited (`osc: unknown address '/fader1' (x12)` once per
      unique address per run) so a full-mode misconfig is visible in the
      host log instead of silent.
- [ ] T3 **Chain-config retention** (user: "not sure why so many
      chain-heddle configs"): every auto-launch writes a fresh
      chain-<random>.json (by design — unique ring prefix per launch;
      old files are inert, never re-read). Add retention on write: keep
      the newest 5 `chain-heddle.*.json` per directory, delete older
      ones; NEVER touch manually-saved files (pq3.json etc.) or files
      referenced by lastConfig. Explain-and-offer: he can delete all but
      the current one safely today.

## Acceptance
- Slots: dropdown lists 0..99 with ●/○ per file existence; switching
  works as the text field did (param + file per project).
- Full mode: status says routes are inactive; host log names unknown
  OSC addresses once per address.
- Retention: configs\host keeps <=5 chain-heddle.*.json after launches;
  pq3.json and lastConfig target survive.