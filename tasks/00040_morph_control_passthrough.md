# 00040 — /morph/ passthrough from the control surface (ONLY-CONTROL mode)

Status: **GO — implement with sensible defaults** (Miha, voice 2026-12-16:
"I have no idea what you're talking about, so implement with sensible
default"). SCOPE EXPANDED by the same message — the discovery gap is the
real item: host-level commands (/morph/*, /chain/match/*) are NOT in the
control plugin's discovery list, so they cannot be dragged onto buttons.
Requirements from his voice:
1. Discovery exposes host commands as BUTTON/command entries (no param, or
   on-off param), PARALLEL to VST params (not exclusive - "in parallel to
   controlling" confirmed as the design).
2. Buttons needed: morph capture (per state), /chain/match/run (one-shot
   capture->fit->apply), /chain/match/apply, match/capture, morph/set
   trigger, etc. - draggable/routable in the control UI + TouchOSC.
3. /chain/match/run one-shot + status visible in the controller (no extra
   visualizer needed - "I don't need something more visual").
4. Morph states evolve A/B/C -> COLLECTIONS (add-to-collection / select
   from collection / interpolate) - feeds 00036 manifold surface.
Mode semantics (verified in code 2026-12-16): click cycles
off -> only-control -> raw; "full" = legacy alias of "raw" (full
passthrough to host, replies to packet source); only-control = control's
own traffic only; off = inert.

## The question that spawned it

Miha (email #178, 2026-12-16 15:22, thread "Re: Heddle 0.1.44"): wants
to drive the 0.1.44 morph engine from his TouchOSC surface and asked
whether /morph/ is exposed by discovery on control.

## Verified facts (code-read 2026-12-16, tree at 0.1.44 / c18faaf)

1. **DISCOVER lists plugin params only.** The control's DISCOVER issues
   `/chain/query` + bare `/chain/<slot>` (QueryAll) per target and lists
   slots/params (`proxy_engine.hpp` discover(); `control_plugin.cpp`
   header L16-17). `/morph/*` is a HOST extension namespace
   (`host_main.cpp` L1873, deliberately outside core `classify()`), not
   a param — it can never appear in a discover list. Answer to the
   question: NO, by design.
2. **ONLY-CONTROL mode cannot carry /morph/*.** pump() rewrites every
   route hit into `/chain/<slot>/<param>` with exactly one mapped float
   (`proxy.cpp` L385-388); the `/chain/` prefix is hardcoded. A route
   typed as `/morph/set` would arrive at the host as `/chain/...` and
   fail slot resolution.
3. **FULL (raw) mode carries it, but breaks routed controls.** Raw mode
   forwards every address as-is to every enabled target (`proxy.cpp`
   L407-415) and ignores routes — his /xy1-style surface addresses would
   hit "unknown address" on the host. Not a drop-in.
4. **Replies never echo to the surface** (by design, `proxy_engine.hpp`
   L23-27); `/reply/morph` only lands in the control's reply log
   (0.1.34 visibility). So even in raw mode, /morph/status is a log line,
   not a surface readback.
5. **Zero-code path works today:** TouchOSC can send `/morph/*` straight
   to the host's UDP port. The decoder auto-detects bare OSC 1.0
   (`osc.cpp` L113-135 — TouchOSC's native framing), the host handles
   /morph/ from ANY sender and replies to the packet source
   (`lastSrc_`, `host_main.cpp` L2315+), so /morph/status returns
   directly to TouchOSC.

## Proposal (if Miha wants morph inside the existing control topology)

A passthrough prefix rule in ONLY-CONTROL mode:

- Config: a small list of verbatim prefixes (start with `/morph/` only;
  keep it closed, not a general "forward anything" escape hatch).
- pump(): if `m.addr` starts with a passthrough prefix, forward the
  message AS-IS to the route's target (which target? the first enabled
  target, or a per-prefix target field — decide with Miha; his topology
  is currently one host, so "first enabled target" is probably enough).
- Replies: unchanged (drained into the control reply log). Surface
  readback of /morph/status would need the engine to echo replies to the
  surface — bigger change, explicitly NOT in scope unless asked.
- Editor UI: one line in the mode/learn panel area; persisted in plugin
  state like the rest of the config.
- Wire framing: host<->control internal traffic is length-prefixed; the
  host decoder accepts both framings, so as-is forwarding is safe.

## Out of scope / rejected alternatives

- Switching him to FULL mode wholesale (breaks existing routes).
- Echoing target replies back to the surface (loop risk; separate design).

## Decision needed from Miha

- Does he want the passthrough feature, or is direct TouchOSC->host for
  the 5 morph commands enough?
- If yes: one target or per-prefix target?

RESOLVED 2026-12-16 (voice): GO, sensible defaults, scope expanded to the
discovery gap (see STATUS 2026-12-16 design alignment). The two questions
above are answered by the implemented design: commands are discovered from
the host catalog and routed per-route (each route picks its target — the
"first enabled target" question dissolved).

## Execution record

### 2026-12-17 — build-order (a)+(b): host side + control side

- **Host** (`4fefc29`, pushed): `/chain/commands` catalog — 10 commands
  (/morph/{capture,load,set,stop,status}, /chain/match/{capture,ref,run,
  apply,status}, one TAB-separated line each: addr/args/desc);
  `/chain/match/run <secs>` one-shot = capture window then auto
  fit&apply on write completion (`matchRunPending_` handoff chained in
  matchCaptureWriteOut); meta close-before-handoff fix (an open ofstream's
  buffer is not on disk — the E2E caught "meta parse failed: empty").
  E2E `scratch/match_run_e2e.py` PASS (catalog 10 lines + run applied 4
  bells to Nova).
- **Core + control** (`070f8f7` + docs — LOCAL, push pending an attended
  turn): command routes. `ProxyRoute::cmd`/`cmdArg`: a command route
  forwards the address VERBATIM (no /chain/ rewrite, no curve/remap);
  cmdArg = fixed string arg, empty = surface args passthrough. validate/
  parse/dump support it (keys omitted when empty — legacy byte-identical
  round-trip). discover() sends /chain/commands, collects
  ProxyDiscovered::commands. Control UI: DISCOVERED list gains amber
  COMMAND lines parallel to params (drag type "command"); drop -> SLOT
  column = command address ('/'-prefix convention — slot tokens never
  start with '/'), PARAM = fixed arg (cleared on drop); all read-back +
  display paths via applySlotParam(); heddle-proxy --query prints the
  catalog. Tests 176/176 (4528 assertions); MSVC control plugin builds
  clean; E2E `scratch/ctl_cmd_route_e2e.py` PASS (both forward modes
  through the real proxy binary).
- Design note: NO new route-table column — the SLOT column doubles as the
  command-address field (unambiguous via the '/' convention); the column
  geometry is hardcoded in 4+ places and a shift is a known crash class.
- Field-path caveat: the drag/drop gesture + TouchOSC button triggers are
  DAW/field paths — local proof is engine-level E2E + compile only.
- Remaining 00040 scope (build order c+): morph collections (add-to-
  collection / select / interpolate N states -> manifold surface params),
  then batch config export + folder render, skills MSI component, 00036
  manifold.

### 2026-12-17 (watchdog run #2) — batch_render committed; morph collections DESIGN

Context: the 13:20 watchdog run landed 00040(a) core+control, then died at
14:00 right after its CI-race rebase (070f8f7->4a8cbd6, b7c448e->288055c)
and writing scripts/batch_render.py — push never happened (cron approval
policy blocks `git push` unattended; verified, not assumed). This run:
tree re-verified (176/176 cases, 4528 assertions on the rebased tree),
batch_render.py smoke-tested (renderer resolution via repo-tree fallback,
fail isolation across 2 files, exit code 1 on failure, --dry path; the
success path needs an installed plugin — orchestration is its job, render
correctness is heddle-render's) and committed `5790ac4`.

**Morph collections design (code-grounded in the 0.1.44 morph engine):**

- Storage: named collections of ORDERED state snapshots — same value shape
  as A/B/C (`{sid: {"<id>:<title>": double}}`). Sidecar v2: new
  `"collections": {"<name>": {"states": [{name, at, values}, ...]}}` key;
  v1 files load as empty (missing key tolerated). No mutex: every /morph
  handler runs on the OSC thread (same as `morph_`); the audio thread never
  reads collections in slice 1.
- Commands — under the existing `/morph/` namespace, so the 00040(a)
  command routes carry them verbatim and the catalog exposes them
  (discovery -> draggable buttons) with NO control-side change:
  - `/morph/collections/add <name>[/<state>]` — snapshot live values into
    collection `<name>` (created if absent); `<state>` optional (auto
    s1..sN). Caps: 64 states/collection, 32 collections (sensible defaults).
  - `/morph/collections/list` — per line: name, count, selected idx.
  - `/morph/collections/select <name>[/<idx>]` — JUMP: apply the state's
    values through the morphLoad contract (backend_.setParam +
    noteParamDisplay + model sync) and mark it selected.
  - `/morph/collections/interp <name> <0..1>` — piecewise-linear over the
    ordered states (segment = p*(N-1), lerp the adjacent pair; N=1 -> that
    state; N=3 reproduces /morph/set's morphLerp3 EXACTLY — verified
    algebraically). Per-param domain rules by class: LogFreq log-space,
    DbGain raw-space, Linear normalized, Categorical nearest state. Applies
    the result + reports up to 24 eval'd values — this is the
    "manifold surface params" output 00036 X4 drives.
  - `/morph/collections/delete <name>`
  - `/morph/status` gains `coll=<n>` (collection count).
- Arg parsing: pieces = address-remainder tokens after the subcommand
  (split on '/') + strs + floats-as-string; subcommand = first token.
  Works for bare OSC (TouchOSC), address-encoded args, and the control
  route's fixed cmdArg / surface passthrough alike.
- Legacy UNTOUCHED: A/B/C + /morph/{capture,load,set,stop,status} + the
  audio push path stay byte-identical (M2 host<->core parity E2E keeps
  passing). Collections are purely additive.
- Slice split: **slice 1 (this run)** = storage + sidecar v2 + the five
  commands + catalog lines + status `coll=` + E2E — all host-side, NO
  audio-thread change. **Slice 2 (follow-up, attended)** = live engine
  morph across a collection (N-anchor MorphTarget generalization + push
  integration + trim re-arm); morphLerp3 == segment-lerp at N=3 makes it
  mechanical, but the push path is shipped-audio code — deliberate, not
  rushed unattended.
- E2E: `scratch/morph_collections_e2e.py` — null-audio heddle-host +
  smoke-plugin chain from the build tree (plugin path in the chain json —
  no install needed); add x3 with parameter moves between captures, list,
  select (values land), interp 0/0.5/1 (reported values = expected lerp),
  delete. Catalog count assertions in match_run_e2e.py updated for the
  new lines.

**Slice 1 IMPLEMENTED + E2E green (2026-12-17, attended):** host_main.cpp
+~330 lines — MorphCollState/MorphCollection + morphColls_ (caps 64
states / 32 collections), sidecar v2 "collections" key (v1 files load as
empty), morphLerp2 (two-anchor domain lerp; N=3 reproduces morphLerp3
segment-for-segment incl. p=0.5 boundary = second anchor),
morphApplySnapshot (morphLoad contract: setParam + noteParamDisplay +
model sync), onMorphCollections (add/list/select/interp/delete; token
stream = address-remainder pieces + OSC strs + floats-as-string), routing
branch in onMorphRequest, /morph/status `coll=<n>`, 5 catalog lines.
MSVC build green first pass. scratch/morph_collections_e2e.py
COLL_E2E_PASS (add x3 with moves between, list, status coll=1→0, select
lands — verified via capture-B sidecar, interp 0.25/0.5/1.0 exact lerp
parity, delete); FLOAT_TEST_PASS regression (legacy A/B/C + engine paths
untouched). match_run_e2e catalog floor raised to 15 + collections pin.
Slice 2 (live engine morph across a collection, N-anchor push path)
remains deferred — attended only, as designed.
