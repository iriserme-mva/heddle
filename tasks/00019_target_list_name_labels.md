# 00019 — Chain names readable in the Control target list (0.1.21)

Spec (user, 2026-12-09, verbatim): "Chain names are shown in controll targets?"
(Answer: yes via the ID column -- but clipped; this task makes them readable.)

## Change (commit 053a1bc)
- control_plugin.cpp: ID column 56->66 px (ON toggle 76->86; IP/PORT/x
  untouched); `setTargetLabel(row)` helper = name-or-"t<N>" text + full-name
  tooltip; used by the state-restore build loop, registry discovery, and the
  removeTargetRow relabel shift.
- Version 0.1.21 (root CMake, both plugins, kBuildTag/kBuildRevision, MSI).

## Verification
- Build RC=0; core 80/80 (3116 assertions); loader zero-row smoke:
  bld=0.1.21 + "table restored: 0 target row(s)" + createEditor returned;
  dark 0 errors; preserve 30/30.
- Field (user): named rows legible + tooltips in the Ableton test plan.

## Ship
MSI 27,115,520 B; 7z 20,258,350 B sha `bb059afde23f…`; email verified
(send_0121_ship.py).
