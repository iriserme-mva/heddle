# 00018 — Button-only discovery + exact target-table state (0.1.20)

Spec (user, 2026-12-09, verbatim):
- "Don't Auto discover on editor open, just on button click - on open last used settings of whole table should be preserved in vst cfg, along with number of lanes added - can be more or less than default"

## Changes (commit 9c16949)
- control_plugin.cpp: editor-open auto-discover hook removed (button only);
  `numTargets_ = cfg_.targets.size()` exact (was max(1,...)); build loop
  fills `targetNames_` from `ProxyTarget.name` + labels the row; readInputs
  writes labels back into cfg_ (names ride the VST state); editor-open
  fieldLog "table restored: N target row(s), M route(s) from state [names]".
- core proxy.hpp/proxy.cpp: `ProxyTarget.name` (optional; dump omits when
  empty; parse accepts) + round-trip test in test_proxy.cpp.
- docs/PROXY.md: targets schema documents the optional name.
- Version 0.1.20 (root CMake, both plugins, kBuildTag/kBuildRevision, MSI).

## Verification
- Core 80/80 cases, 3116/3116 assertions (name round-trip included).
- Zero-row open smoke via loader (preconfig targets: []): no crash,
  "table restored: 0 target row(s)" logged, createEditor returned.
- dark 0 errors; preserve 30/30; PE stamps 0.1.20 (stale-rc purge applied).
- Field (user Ableton): exact row count + names after save/reopen; discovery
  button-only. The 0.1.18 restart re-attach check still stands (same cycle).

## Ship
MSI 27,115,520 B; 7z 20,259,494 B sha `51cd71d008fd…`; email probe→IMAP→Sent
verified (send_0120_ship.py).
