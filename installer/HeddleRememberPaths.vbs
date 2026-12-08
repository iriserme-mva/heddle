' Heddle MSI remember-paths custom action (deferred, user context).
'
' WHY: the installer remembers the last InstallDir + VST3Dir across reinstalls
' by reading HKCU\Software\Heddle\Remembered (RegistrySearch -> PREV_* ->
' SetDirectory). The 0.1.14 pre-release remembered the paths as rows owned by
' the cmpMenu component under HKCU\Software\Heddle, so the uninstall REMOVED
' them and every reinstall fell back to the Program Files defaults. This key
' is owned by no MSI component, so uninstall never deletes it.
'
' Sequenced as IMMEDIATE just before InstallFinalize in the
' InstallExecuteSequence (WiX ICE77: VBScript custom actions must be immediate
' and sit between InstallInitialize and InstallFinalize). Immediate => it runs
' in the installer UI process, i.e. the installing user's context, so HKCU is
' the installing user's hive. By that point the SetDirectory pre-fill and any
' dialog edits have committed to INSTALLDIR / VST3DIR, so the values written
' are final. Writes the final INSTALLDIR / VST3DIR target paths and appends
' one line to the remember.log field-forensics trace (in the user's home
' Heddle folder), so a remember failure is visible in the field instead of
' silent.
Option Explicit

' 2026-12-08 BUG FOUND BY SILENT-CYCLE TEST (the second "install path not
' preserved" layer): the old helper did `Set key = sh.RegRead(...)` -- RegRead
' returns a STRING and Set-on-string raises "Object required"; VBScript error
' handling is PER-PROCEDURE, so the caller's On Error Resume Next could not
' save the Sub -- it aborted at that line BEFORE its RegWrite, in every build.
' The Remembered registry key was therefore NEVER written by this CA; only the
' remember.log trace worked (hence the loader's remember.log fallback).
' Fixed: RegWrite directly (it creates OR overwrites -- the read-check dance
' was pointless), per-write error capture, and the reg=ok/errN status is
' appended to the trace line so a field run proves the write happened.

Function HeddleRememberPaths()
  On Error Resume Next
  Dim sId, sVst, sh, fso, sReg, home, lf, ts
  sId  = Session.Property("INSTALLDIR")
  sVst = Session.Property("VST3DIR")
  ' Normalize separators: the MSI engine's CostFinalize rejects forward-slash
  ' or mixed-separator directory targets (Error 1606), and a hand-edited or
  ' foreign-format remembered value would brick the next install. Always
  ' store canonical backslash form.
  sId  = Replace(sId, "/", "\")
  sVst = Replace(sVst, "/", "\")

  Set sh = CreateObject("WScript.Shell")

  sReg = ""
  If Len(sId) > 0 Then
    sh.RegWrite "HKCU\Software\Heddle\Remembered\InstallDir", sId, "REG_SZ"
    If Err.Number <> 0 Then sReg = sReg & " InstallDir=ERR" & Err.Number
    Err.Clear
  End If
  If Len(sVst) > 0 Then
    sh.RegWrite "HKCU\Software\Heddle\Remembered\Vst3Dir", sVst, "REG_SZ"
    If Err.Number <> 0 Then sReg = sReg & " Vst3Dir=ERR" & Err.Number
    Err.Clear
  End If
  If Len(sReg) = 0 Then sReg = " reg=ok"

  ' Field-forensics trace (best effort -- never fails the install).
  home = sh.ExpandEnvironmentStrings("%USERPROFILE%")
  lf = home & "\Heddle\remember.log"
  Set fso = CreateObject("Scripting.FileSystemObject")
  If Not fso.FolderExists(home & "\Heddle") Then fso.CreateFolder home & "\Heddle"
  ts = FormatDateTime(Now, 5)
  fso.OpenTextFile(lf, 8, True).WriteLine ts & "  remember InstallDir=" & sId & " Vst3Dir=" & sVst & sReg
  If Err.Number <> 0 Then Err.Clear

  HeddleRememberPaths = 0
End Function
