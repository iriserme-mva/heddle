# Installer "remember‑paths" fix

**Status:** Done — SUPERSEDED. The 2026-11-24 condition fix (`NOT Installed` → `1`) was
necessary but NOT sufficient: the silent-cycle test on 2026-12-08 found two more stacked
bugs — (1) the CA used FileKey + Before-only sequencing, so it ran before InstallFiles
and its script was not on disk yet (Error 1101, swallowed) → fixed with a Binary-stream
CA sequenced After=InstallFiles; (2) the VBS helper `Set key = sh.RegRead(...)` always
raised (Set-on-string; per-procedure error handling) so RegWrite NEVER executed in any
build → fixed with direct RegWrite + reg=ok/errN trace. Condition now `NOT REMOVE`.
Verified 26/26 silent cycles (install→uninstall→reinstall→first-install); commit
`6da6fcd`; ships in the 0.1.15 single MSI (tasks/00006). Field proof line to look for:
`remember.log` entry ending `reg=ok` + install dialog pre-filling the custom path.  
**Target version:** 0.1.14  

**Description:** Update `installer/HeddleRememberPaths.vbs` to write the install directory to the user‑hive `HKCU\Software\Heddle\Remembered\InstallDir|Vst3Dir`. Recompile the MSI (`installer/heddle.msi.wxs`) so the custom action runs before `InstallFinalize`.  
**References:** STATUS.md entry 2026‑11‑22, lines 40–52.  
**Next steps:** Build MSI, test installer pre‑fill, then commit the `.wxs` changes.
