# 00044 — Typed chain slots: source (instrument) vs processor (FX)

Status: **PROPOSAL (2026-12-18, attended design discussion)**. Motivated by
the 00041-00043 evidence: synth vs FX behavior split across the whole
pipeline (note feed, determinism, optimizer policy, runtime role), currently
handled IMPLICITLY.

## Problem

The chain model has one slot shape for everything. In practice slots are two
kinds (the VST world's instrument/effect split):

- **source** (instrument): generates audio from MIDI notes; ignores audio
  input. Stochasticity lives here (Surge per-note randomness; Dexed needs
  key-sync pins + eval gaps). Optimizer policy: determinism apparatus.
- **processor** (FX): audio in -> audio out; ignores notes. Effectively
  deterministic (FX double-render bit-identical across processes).
  Optimizer policy: plain CMA (the 11.03 kick match).

Implicit typing caused real confusion today: note commands on FX slots are
no-ops, synth slots silently ignore input audio, and the optimizer's state
contamination hunt (00043) was a search for "which slot kind owns this
state". Nothing in the schema or docs states the kinds, so every consumer
(control UI, rack, match, augmentation) re-derives them.

## Plugin-level forms (the same split one level up)

The typing generalizes to Heddle's own plugin forms - the VST-world
trichotomy (user, msg 28632/28638: "audio processor & vst ... *and
instrument ... but otherwise both can load an further vsts"):

**Both forms are the SAME chain engine with a different front door, and
both host arbitrary further VSTs as chain slots** (synths and FX alike -
the capability set is identical; only the trigger differs):

1. **Audio processor** (= HeddleRack today): audio in -> chain -> audio
   out, with MIDI passthrough to inner slots (the 00041 runtime shape).
   Use: insert on a track to process material through a matched chain.
2. **Instrument** (new form, "HeddleInstrument"): MIDI in -> chain (source
   slots first-class: note feed, key/vel, polyphony limits) -> audio out.
   The DAW plays ONE plugin like a synth; the optimized settings ride
   inside (chain json / theta recall, program-change = preset switch).
   This is the runtime end-state of "at runtime we use the optimized
   settings, and feed notes from the DAW" (user, msg 28504) as a single
   artifact instead of rack + passthrough.
3. **Host / surface** (heddle-host, HeddleControl): unchanged -
   orchestration, discovery, and the command catalog layer.

v1 scope of THIS doc stays slot-level typing (the chain schema); the
instrument plugin form is a follow-up task sharing the same type semantics
plus: per-note velocity/polyphony handling, program-change = chain/theta
recall, and its own DAW field-test matrix.

## Design (v1, minimal)

1. **Schema**: optional `"type": "source" | "processor"` per slot in
   chain json. **Inference when absent (legacy compatibility)**:
   `note_key >= 0` -> source; else processor. Explicit type wins; conflict
   (type=source without note_key, or note_key on type=processor) -> parse
   warning, inference behavior preserved. Old chains round-trip unchanged
   (type omitted on serialize when it matches inference).
2. **Semantics**: source slots consume the note feed (00041) and produce
   audio; their audio input is ignored (v1: documented, not mixed).
   Processor slots unchanged. Chain order = signal order; a source may sit
   anywhere (its output feeds whatever follows).
3. **Validation**: `/chain/<slot>/note*` on a processor slot -> explicit
   error reply (currently silent no-op). `/chain/match/run` on a chain with
   source slots requires note fields (already enforced via the note feed).
4. **Optimizer policy (match.cpp)**: per-slot kind drives defaults -
   source slots: warn when neither key-sync-capable chain nor
   `--eval-gap-sec`/`--avg-renders` is set (the 00043 traps); processor
   slots: no apparatus needed. (Policy = warnings v1, hard rules later.)
5. **Typed augmentation sampling (the payoff)**: the parametrisation space
   becomes typed - notes x source params (timbre) x processor params
   (space/dynamics). The 00043 "next iterations" item (source -> processor
   hybrid chain: Dexed into Dragonfly Room, both parameter sets managed in
   one match) IS the first typed-chain run.

**Hybrid-chain rule (dexed6/7 evidence, 2026-12-17):** a hybrid chain MUST
manage its processor's blend params (levels/mix/size) AND start near the dry
anchor - otherwise the optimizer spends its budget escaping the factory
signal path before it can shape timbre. Measured: dexed6 (factory reverb,
blend unmanaged) initial 1088 -> final 774 (handicapped search); dexed7
(blend managed, "dry-ish" 0.25 initial) 1127 -> 16.42 vs pure-source
12.86. Reverb energy accumulates over the measurement window, so even 0.25
levels start wet; the fair test is Early/Late = 0.0 (dexed8).

**Riser-mapping ledger** (all: 3 seeds x 2000 evals unless noted, sigma
0.12, gap 2.0, seed 101, v3 features, keysync-pinned Dexed):

| run  | chain                              | dims | initial  | final  | percentile |
|------|------------------------------------|------|----------|--------|------------|
| dexed4 | pure-source (1 seed x 2500, s0.25) | 36   | 24.6862  | 17.48  | 68.2nd     |
| dexed5 | pure-source                        | 36   | 24.6862  | **12.86** | **12.46th** |
| dexed6 | hybrid v1: factory dfly, blend UNMANAGED | 36 | 1088.2 | 773.9 | - |
| dexed7 | hybrid v2: blend managed, dry-ish 0.25 | 42 | 1127.1 | 16.42 | - |
| dexed8 | hybrid v3: NEUTRAL start (Early/Late=0) | 42 | 24.6862 | 19.78 | - |

Verdict: **pure source wins for dry targets.** dexed8's initial exactly
equals the pure-source initial (dry anchor is acoustically transparent -
the processor slot at zero levels does not color the signal), but its
final is worse (19.78 vs 12.86): the extra blend dims dilute the search
at equal budget. Hybrid chains stay the tool for space-hungry targets.
Champion artifacts: dexed5_seed101.* + compare_dexed5.mp3 (sent).
6. **UI**: control/rack list slots with a type badge; note commands only
   offered for source slots.

## Out of scope (v1)

MIDI tracks/playlists per source, multi-note chords, sidechain routing,
type-specific curve semantics, DAW-side type negotiation.

## Migration

None required - inference preserves every existing chain byte-identically.
The first typed artifact: the riser->FX hybrid match (after dexed5 verdict).

## Lineage

Depends on: 00041 (note feed), 00042 (avg-renders), 00043 (determinism
trilogy: theta0 candidacy, key-sync pins, eval-gap). Feeds: augmentation
cloud (typed dims), 00036 macro axes (typed parameter groups), 00040
(command catalog gains type-aware entries).