# 00012 — Drag-crash root cause: dangling var payload (freed DynamicObject)

**Status:** Done — FIELD-VERIFIED by user 2026-12-09 ("doesnt crash on drag anymore")
**Target version:** 0.1.16d (product 0.1.16)
**Description:** The intermittent drag-drop crash (Ableton 0.1.14 era, loader
0.1.16 field dump pid 44232) was root-caused and fixed. The drag payload var
describing a picked-up list row was built by wrapping
`std::make_shared<juce::DynamicObject>` in `var(obj.get())`. JUCE's
`var(ReferenceCountedObject*)` only `incReferenceCount()`s the raw pointer;
the shared_ptr's destructor `delete`s the object when the builder returns,
bypassing JUCE's refcount — so EVERY drag payload was a dangling pointer from
birth. The first mid-drag property read (`RouteTable::isInterestedInDragSource`
→ `isDragDescription` → `var::getProperty` → `var::getDynamicObject` →
`dynamic_cast`) hit freed/reused heap: AV in `VCRUNTIME140!__RTDynamicCast+0x32`
reading `0xA10367F8`. Intermittency = heap churn: a quiet heap leaves the freed
block intact (cast works by luck), TouchOSC-class traffic recycles the block
within ~1 s (crash). Explains the whole crash history since 0.1.13, including
why the 0.1.12/0.1.14b refresh guards never helped and why the Nov 26
discovered-list drag completed cleanly.
**References:**
- Field dumps pid 44232 (3×, identical exception): `D:/Hermes/MV/scratch/dumps-44232/`
  (stack_scan2.py, app_frames.py, analyze_host.txt = `!analyze -v`, rack_names.txt
  = live-cdb naming pass, analyze_host2.txt).
- Fix commit `3124fce` (plugin.cpp dragVarDiscovered/dragVarReceived + ownership
  comment); symbolication worktrees `scratch/heddle-b-wt` (edb2403) +
  `scratch/heddle-r-wt` (22133b3).
- Instruction-level proof: `u HeddleRack+0xCA700` in the rename rebuild shows
  `call _RTDynamicCast` at 0xCA704 → return 0xCA709 = the dump's recorded frame.
- Skill: `heddle-project-ops` → Pitfalls (var ownership, ship provenance guard) +
  `references/field-crash-symbolication.md` (live-cdb naming section).
- Ship: `dist/ship-0.1.16/heddle-0.1.16-20261209-3124fce-setup-x64.msi`
  (sha256 f560d1e84604…, ROUNDTRIP_OK), dark check green, preserve test result
  in STATUS.md 0.1.16d section. Emailed via `scratch/send_0116d_ship.py`.
**Next steps:** user installs 0.1.16d (Defender exclusion first), re-runs the
drag flow under TouchOSC traffic; success = multiple held drags complete with
DRAG-OP-END + DROP log lines and no crash. If anything still dies: dump + log
now both land in C:\HeddleTest\logs (0.1.16c writer fix).
