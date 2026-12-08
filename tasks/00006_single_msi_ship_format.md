# Single-MSI ship format: all binaries in one installer, dated+versioned+commit-named

**Status:** Built + verified (2026-12-08) — single-MSI wxs (FeatureLoader:
exe + %~dp0 bat + README + fallback vst3 bundles under INSTALLDIR\loader),
`scripts/make_ship_pkg.py` pipeline (version+date+commit naming, plain 7z,
extensionless entry, round-trip verify), version unification to 0.1.15.
Tests: 30/30 silent cycles (incl. loader files install/remove + path
preservation), 6/6 osc_loader_probe. Shipping per the new rule; acceptance
awaits the user's delete-all → custom-path → reinstall protocol.
**Target version:** 0.1.15
**Description:** Ship ONE MSI containing every binary (main host/proxy/bridge + loader +
debug/test tools), with the tools as selectable install components ("extras" configured
in the .wxs + driven by current-install state). Pipeline rule going forward:
**commit first → build MSI → ship**. MSI artifact name carries version + date + commit:
`heddle-<ver>-<YYYYMMDD>-<commit7>-setup-x64`, renamed to extensionless entry in a
plain 7z, emailed the usual way (Gmail probe-verified). Loader MSI ceases to be a
separate shipment — no more side-MSIs (unmanageable version archaeology).
Path-preservation logic (HKCU\Software\Heddle\Remembered, commit `6da6fcd`) is part of
this MSI. **Acceptance (user's protocol):** delete ALL old versions → install choosing
a custom path → uninstall → reinstall → new version must land at the previously
selected custom path (not default) = success.
**References:** STATUS.md 2026-12-08 remember-paths entry; tasks/00003 (superseded);
user instruction 2026-12-08 (audio).
**Next steps:** extend heddle.msi.wxs with Feature/Component split (core vs tools vs
loader); update build_package.ps1 (staging + naming + commit hash injection); silent
cycle test; then ship per format.
