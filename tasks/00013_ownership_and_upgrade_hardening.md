# 00013 — 0.1.16e: drag-payload ownership hardening + MSI same-version upgrade fix

**Status:** Done — shipped (email verified), awaiting user Ableton test
**Target version:** 0.1.16e (product 0.1.16)
**Description:** Two follow-ups from the user's review of the 0.1.16d drag
fix, plus one field-reported packaging bug:
1. **Ownership tooling (review point):** drag payloads are now constructed
   inside `juce::ReferenceCountedObjectPtr<DynamicObject>` — JUCE's own
   smart pointer (increments on adoption, decrements on destruction,
   exception-safe) — then `var(obj.get())` takes exactly one JUCE
   reference. `std::shared_ptr` is the wrong tool for JUCE objects: its
   control block deletes the object bypassing JUCE's refcount (that was
   the 0.1.16d root cause); raw `new` would leak on exceptions. Also noted:
   `var` has no `setProperty` (get/has only), and
   `~ReferenceCountedObject` `jassert(refCount==0)` — release builds dangle
   silently instead of asserting.
2. **Both drag sources verified:** surface rows (RECEIVED →
   `dragVarReceived`) and controls rows (DISCOVERED → `dragVarDiscovered`)
   share exactly those two builders; all consumers read the var via
   `getProperty`. User confirmed SURFACE drags live; DISCOVERED requires a
   live chain host → covered by the planned Ableton test.
3. **Installer upgrade fix (field report):** installing a newer build did
   not remove the old one. Root cause: every bugfix build shares
   `Version="0.1.16.0"` and `<MajorUpgrade>` lacked
   `AllowSameVersionUpgrades="yes"` → generated Upgrade rows exclude the
   same version → no detection → side-by-side installs + ghost
   registrations (old uninstaller later deletes files owned by the new
   product). Flag added with an explanatory wxs comment.
**References:**
- Commits: `06f5206` (plugin.cpp RCOPtr + wxs MajorUpgrade flag),
  `44bdd9e` (scripts/dev versioning + pyproject.toml), follow-up ab_upgrade
  sync in the docs commit.
- Tests: core 79/79; bat_verify 7/7; e-loader smoke (`bld=0.1.16e`, learn
  0→10); ship `heddle-0.1.16-20261209-06f5206-setup-x64.msi` sha256
  `813f16fb2521…` ROUNDTRIP_OK; dark round-trip shows the flag embedded;
  preserve 30/30 on the fixed-wxs per-user variant; A/B upgrade test PASS
  (`scripts/dev/ab_upgrade_test.py`: old-logic variant → new variant →
  old auto-removed, single registration, ProductCode replaced, files
  present).
- Scaffolding now versioned in-repo: `scripts/dev/` + `pyproject.toml`
  dev deps (user: "don't kill the scaffolding", "make it part of dev
  config in pyproject").
- Email: `scratch/send_0116e_ship.py` — probe + IMAP-verified delivery,
  supersedes d; includes the Ableton test plan (DISCOVERED drag + bld
  banner check) and the DAW-lock caveat for upgrades.
**Next steps:** user installs 0.1.16e (upgrade now auto-removes previous
0.1.16.x products; close Ableton first if it holds the .vst3 open) and
runs the Ableton drag test covering both RECEIVED and DISCOVERED sources.
