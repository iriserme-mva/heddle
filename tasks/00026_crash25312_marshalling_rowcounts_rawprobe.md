# 00026 — Field crash symbolication + crash fix + row counts + raw probe + TGT width (0.1.29)

## User report (2026-12-11, post-0.1.28 field test)
1. "window-close persistence: content of non-empty rows preserved, number
   of rows reset to 10, if i make more - upon opening it crashes; sidenote
   - in table the name column is too narrow to display name"
2. "removal/Ableton-close host shutdown - seems fine" (0.1.28 lifecycle
   VERIFIED IN FIELD; his host log ends `lifecycle: parent pid 25312 is
   gone (DAW closed/crashed) -- self-closing` + `stopped` — Ableton CRASHED
   (pid 25312 = the dump's process) and the watch caught it gracefully).
3. "TouchOSC wiggle: still no recognized when i touch controls. crash log
   attached" + 4 files: debug.log (rack), 000_debug.log (control),
   host-39752.log, crash-25312-1797000558312.dmp.

## TouchOSC verdict — FINAL (probe worked)
Every CPU-STATS line all session: `oscRecv=0 (NO OSC ever received on the
listen socket)` — with the engine confirmed listening `0.0.0.0:9100`
(`settings slot 0: loaded ... listen 0.0.0.0:9100` + `engine start OK`).
Zero packets reached the socket while he wiggled. The receive pipeline is
proven good (loader fake surface recorded `learn-rebuild` on Dec 9). =>
packets die TouchOSC-side or in a firewall. 0.1.29 adds the wire-level
`raw=` counter (every recvfrom, decoded or not — poll() silently drops
undecodable datagrams, so received() alone could not rule that out): next
session distinguishes "no datagrams" from "datagrams we cannot decode".

## Crash symbolication (crash-25312.dmp)
cdb + the ship-matched PDBs (GUID matched; note IMAGE_VERSION says 0.1.22
— the juceaide version resource was STALE, see below):
`HeddleControl!juce::TextEditor::getText+0x33`, read of `0xf0000000e`
(wild `this`), INVALID_POINTER_READ bucket. Mechanism:
`setStateInformation` (host thread) -> `applyStateToEditor` ->
`resyncFromState` mutated/deleted widget vectors + JUCE components on a
FOREIGN thread while the message thread's 4 Hz tick iterated the same
vectors (readInputs/snapshot/paint) -> freed widget pointers read later.
His sequence fit exactly: reopen 15:48:59 ("table restored: 10 route(s)")
-> + ADD ROUTE x2 (activeRows=12) -> drops rows 10/11 -> crash 15:49:19.

## Fixes (0.1.29)
- **Marshalling**: `applyStateToEditor()` sets `resyncRequested_` (atomic)
  ONLY; the editor's 4 Hz tick (message thread) consumes it and runs
  `resyncFromState()`. All widget work on one thread, period.
- **cfg_ mutex** (`cfgMtx_`): guards every cfg_ mutation
  (setStateInformation, loadSettingsFile, readInputs) and every foreign
  read (getStateInformation dump, storeSettingsFile dump, commitConfig
  snapshot — engine now starts on a COPY, never on the live cfg_).
  readInputs holds the lock only for the cfg section (scoped block; the
  file write happens after release — an earlier explicit-destructor draft
  would have double-unlocked; caught in review before build).
- **Row counts persist** (his "reset to 10"): ProxyConfig gains
  `routeRows`/`targetRows` (optional ints; 0 = not recorded -> legacy
  derivation). Empty rows cannot live in cfg_.routes (validate() requires
  src '/' + non-empty slot/param), so the COUNTS ride alongside. Editor
  ctor + resync use them (`wantR`/`wantT`); resync also clears recorded-
  but-empty target rows; readInputs records both counts on every commit.
  Old configs parse unchanged; new keys are ignored by old binaries.
- **`"/"` display fix**: an empty row serializes as srcAddr "/" (parse
  requires the leading slash) — resync now renders "/" as empty (this was
  the mystery of his settings.json `"src": "/"`).
- **TGT column 50 -> 90px** (names fit; columns shifted, span still < 860).
- **buildRouteRow** combo items use tgtItemText (names on new rows too).
- **Raw datagram counter**: OscUdp::rawCount (every recvfrom with n>0,
  pre-decode) -> OscUdp::rawReceived() -> ProxyEngine::rawReceived() ->
  probe stats line now `oscRecv=N last=/addr ageMs=X raw=M` (raw=M with
  oscRecv=0 => packets arrive but don't decode).
- **Stale version resource**: build-tree .vst3 PE FileVersion said 0.1.22
  at source-0.1.28 (juceaide cached `*_resources.rc`; the dump's
  IMAGE_VERSION confirmed it in the field). Deleted both cached rcs;
  rebuild regenerates at 0.1.29. (Loader's PE-version gate could have
  misjudged future upgrades while this was stale.)

## Verification
Build green; core tests pass; loader live: row-count round-trip, raw
counter with fake surface, version resource = 0.1.29. Gates + ship per
standing flow.
