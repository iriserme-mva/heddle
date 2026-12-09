# 00015 — Rename round 2: HeddleRack→HeddleControl, HeddleLink→HeddleRack (0.1.17)

**Status:** IN PROGRESS (2026-12-09). User: "Let's rename proxy(rack) -> control and bridge -> rack" — names must match the roles he actually mental-models (control plane vs chain rack + bridge).
**Supersedes naming from:** 0.1.16 rename (task 00010: Proxy→Rack, Bridge→Link).

## Mapping
| old (0.1.16) | new (0.1.17) | role |
|---|---|---|
| HeddleRack (ex-Proxy) | **HeddleControl** | control plane: surfaces→learn/discover→route table; passthrough DSP; restartable at will, NEVER talks to host |
| HeddleLink (ex-Bridge) | **HeddleRack** | chain rack + bridge: slot list→host config, ring audio, Start/Stop host, AUTO-CLOSE checkbox |
| heddle-host.exe | (unchanged) | runs the chain; spawned hidden by HeddleRack |

Identity: bundles HeddleControl.vst3 / HeddleRack.vst3; BUNDLE_IDs com.heddle.control / com.heddle.rack; PLUGIN_CODEs HdCt / HdRk (fresh codes ⇒ fresh VST3 FUIDs — no stale DAW identity). Versions: product 0.1.17.0, banners `bld=0.1.17`.

## THE ambiguity hazard (handled)
"HeddleRack.vst3" is overloaded: ≤0.1.16 = CONTROL, ≥0.1.17 = BRIDGE. Loader discovery (loader.cpp) resolves by **PE file version** inside the bundle (`Contents/x86_64-win/<name>.vst3`, Win32 GetFileVersionInfo): `findControlIn` accepts the ambiguous name only <0.1.17; `findBridgeIn` only ≥0.1.17. Unambiguous legacy names kept: control {HeddleProxy.vst3}, bridge {HeddleLink.vst3, HeddleBridge.vst3}.

## Kept legacy deliberately (continuity)
Field-log/settings dirs `~\HeddleProxy\`, `~\HeddleBridge\` (kAppName), ring prefix `heddle.bridge.*`, heddle-proxy.exe tool, CMake target/dir names (host/proxy_plugin, host/heddle_bridge), tasks/done + STATUS history sections.

## Also in this round (spec fix, committed first as 9b28e6a)
User: "only rack will send exit message, control can be restarted as much as you want with no msg" → control-side vst-down hooks REMOVED entirely (sendHostBye + registry handoff gone); bridge byes gated on `prepared_` (DAW scans / loader probes never prepare → no false asks).

## Rename mechanics (procedure from 2026-10-16)
Sequential replaces, collision-free by order: `HeddleRack→HeddleControl` FIRST, then `HeddleLink→HeddleRack` (script: scratch/rename_0117.py; 30 files, history/scratch/build skipped; logs/build.log noted-not-rewritten; installer/obj regenerated). Backslash lesson: patch/execute_code transports escape `\` — one usage-string got a raw CR mid-literal; fixed via byte surgery + hex verification. Rule: never put Windows paths in patch strings; verify byte-level edits with hex dumps, not repr.

## Verification
- [x] full build green (after forced reconfigure + stale-rc deletion — see gotcha); artefacts HeddleControl.vst3 + HeddleRack.vst3, both PEs verified 0.1.17
- [x] ctest 100% (heddle_core_tests)
- [x] loader smoke, new bundles: "types ok: HeddleControl (HeddleControl)" + "types ok: HeddleRack (extra)"
- [x] control SILENT on graceful quit (loader w/ Control+Rack -> host logged ZERO control lines; spec fix 9b28e6a verified live)
- [x] bridge bye -> host ask (bld=0.1.17 banner; burst debounced: one ask + "repeat" lines)
- [x] version gate both directions: old (<0.1.17) ambiguous bundle -> CONTROL role + bridge reject; new (>=0.1.17) -> control + bridge-extra accepted
- [x] ship: MSI 27,099,136 B, 7z ROUNDTRIP_OK sha f53ec7166b42…; dark CA 0 errors; preserve 30/30 (new wxs)
- [ ] A/B upgrade f->0.1.17: file-swap checks ALL PASS on run 1 (same-path HeddleRack.vst3 control->bridge PE-verified, HeddleLink removed, HeddleControl added, loader+host present); run 1's 3 FAILs were the test script's HKCU-only registry scan (registrations land in HKLM) — script fixed, rerun pending
- [ ] email + STATUS + push