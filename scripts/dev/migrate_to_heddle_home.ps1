# migrate_to_heddle_home.ps1 -- one-shot COPY of the existing Heddle files
# into the %USERPROFILE%\Heddle layout (task 00029, user decision
# 2026-12-12: COPY only -- you back up / delete the old locations
# yourself; nothing here ever moves, renames, or deletes).
#
# Safe to re-run: a destination file that already exists is SKIPPED,
# never overwritten. Run it BEFORE installing Heddle 0.1.32+ (those
# builds read ONLY the new locations). Older builds (<= 0.1.31) read
# ONLY the old locations, so running this early is harmless.

param([string]$LegacyTestDir = "C:\HeddleTest")

$ErrorActionPreference = "Stop"
$New = Join-Path $env:USERPROFILE "Heddle"

$SrcCtl    = Join-Path $env:USERPROFILE "HeddleControl"    # settings.json + slot-*.json
$SrcBridge = Join-Path $env:USERPROFILE "HeddleBridge"     # settings.json (rack)
$SrcDocs   = Join-Path $env:USERPROFILE "Documents\Heddle" # chain-*.json (+ .values.json)
$SrcLogs   = Join-Path $LegacyTestDir "logs"
$SrcDumps  = Join-Path $LegacyTestDir "dumps"

$script:copied  = @()
$script:skipped = @()
$script:missing = @()

function Copy-One($srcFile, $dstFile) {
    if (-not (Test-Path -LiteralPath $srcFile)) { $script:missing += $srcFile; return }
    if (Test-Path -LiteralPath $dstFile)        { $script:skipped += "$srcFile  ->  $dstFile (exists)"; return }
    $dir = Split-Path $dstFile -Parent
    if (-not (Test-Path -LiteralPath $dir)) { New-Item -ItemType Directory -Path $dir -Force | Out-Null }
    Copy-Item -LiteralPath $srcFile -Destination $dstFile
    $script:copied += "$srcFile  ->  $dstFile"
}

Write-Host "== Heddle home migration (COPY only) =="
foreach ($d in @($SrcCtl, $SrcBridge, $SrcDocs, $SrcLogs, $SrcDumps)) {
    if (-not (Test-Path -LiteralPath $d)) { Write-Host "  (source dir absent: $d)" }
}

# rack settings -> configs\settings_rack.json
Copy-One (Join-Path $SrcBridge "settings.json") (Join-Path $New "configs\settings_rack.json")
# control settings + slots -> configs\
Copy-One (Join-Path $SrcCtl "settings.json") (Join-Path $New "configs\settings_control.json")
Get-ChildItem -LiteralPath $SrcCtl -Filter "slot-*.json" -File -ErrorAction SilentlyContinue | ForEach-Object {
    Copy-One $_.FullName (Join-Path $New ("configs\" + $_.Name))
}
# chain configs + 0.1.31 values sidecars -> configs\host\
Get-ChildItem -LiteralPath $SrcDocs -Filter "*.json" -File -ErrorAction SilentlyContinue | ForEach-Object {
    Copy-One $_.FullName (Join-Path $New ("configs\host\" + $_.Name))
}
# legacy test logs + dumps -> logs\ / dumps\ (names kept as-is)
Get-ChildItem -LiteralPath $SrcLogs  -File -ErrorAction SilentlyContinue | ForEach-Object {
    Copy-One $_.FullName (Join-Path $New ("logs\"  + $_.Name))
}
Get-ChildItem -LiteralPath $SrcDumps -File -ErrorAction SilentlyContinue | ForEach-Object {
    Copy-One $_.FullName (Join-Path $New ("dumps\" + $_.Name))
}
Get-ChildItem -LiteralPath $LegacyTestDir -Filter "*.dmp" -File -ErrorAction SilentlyContinue | ForEach-Object {
    Copy-One $_.FullName (Join-Path $New ("dumps\" + $_.Name))
}

Write-Host ""
Write-Host "=== copied ($($script:copied.Count)) ==="
$script:copied  | ForEach-Object { "  $_" }
Write-Host "=== skipped, destination already exists ($($script:skipped.Count)) ==="
$script:skipped | ForEach-Object { "  $_" }
Write-Host "=== sources not found ($($script:missing.Count)) ==="
$script:missing | ForEach-Object { "  $_" }
Write-Host ""
Write-Host "New home: $New"
Write-Host "After you have verified 0.1.32+ reads everything from the new home:"
Write-Host "  1. delete or rename the old dirs yourself:"
Write-Host "       $SrcCtl"
Write-Host "       $SrcBridge"
Write-Host "       $SrcDocs"
Write-Host "       $LegacyTestDir"
Write-Host "  2. remove HEDDLE_LOGDIR / HEDDLE_LOGNAME from your user environment"
Write-Host "     (0.1.32 no longer reads them -- HEDDLE_HOME is the only override)."