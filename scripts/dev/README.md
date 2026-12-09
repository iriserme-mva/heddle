# scripts/dev — Heddle test-harness tooling

Version-controlled home for the debug/test scaffolding (moved out of
scratch 2026-12-09 at the user's request — "don't kill the scaffolding").
Dev dependencies: `pip install -e ".[dev]"` from the repo root (py7zr,
minidump — see pyproject.toml). The C++ build is unaffected.

| Script | Purpose | Run |
|---|---|---|
| `make_test_peruser_wxs.py` | Builds the per-user TEST variant of `installer/heddle.msi.wxs` (4 substitutions: InstallScope, LocalAppData root, test UpgradeCode …E92, product name "Heddle (preserve-test)") — lets the non-admin box run the real MSI's silent cycle. | `python scripts/dev/make_test_peruser_wxs.py` → `installer/obj/heddle_test_peruser.wxs`; then candle+light with `-sice:ICE38 -sice:ICE64` (suppression is TEST-build only). |
| `test_preserve.py` | 30-check acceptance cycle on a per-user variant MSI: seeded install → uninstall survival → reinstall → first-install-on-empty-registry; remembered custom paths + `remember.log reg=ok`. | `python scripts/dev/test_preserve.py '<variant.msi BACKSLASH path>'` (msiexec drops the drive letter on forward-slash paths — error 1314). |
| `ab_upgrade_test.py` | A/B upgrade proof: installs the OLD-logic variant (no `AllowSameVersionUpgrades`) then the NEW variant; asserts the old product is auto-removed (single registration, ProductCode replaced, files present). | `python scripts/dev/ab_upgrade_test.py` (builds both variants from the current + HEAD~1 wxs; needs `dist/ship-0.1.16` staging). |
| `osc_spam.py` | High-rate bare-OSC spammer — heap-churn driver for drag-crash repros (the freed drag-payload block gets recycled under traffic; that churn is what made the old crash intermittent). | `python scripts/dev/osc_spam.py <port> <seconds>` |

Field-crash dump analysis tooling lives with the dumps (`scratch/dumps-*/`);
the reusable procedure (worktree rebuild of the crashed commit + live-cdb
naming + raw stack scan) is documented in the `heddle-project-ops` skill →
`references/field-crash-symbolication.md`.
