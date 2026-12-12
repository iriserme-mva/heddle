# msi_ca_check.ps1 — verify HeddleRememberPaths condition + sequence placement
# in a built MSI. Usage: powershell -NoProfile -File msi_ca_check.ps1 <path-to-msi>
$msi = $args[0]
if (-not $msi) { Write-Error "usage: msi_ca_check.ps1 <msi-path>"; exit 2 }
if (-not (Test-Path $msi)) { Write-Error "not found: $msi"; exit 2 }
$installer = New-Object -ComObject WindowsInstaller.Installer
$db = $installer.OpenDatabase($msi, 0)  # msiOpenDatabaseModeReadOnly

function Dump($sql, $title) {
    Write-Host "=== $title ==="
    $view = $db.OpenView($sql)
    $view.Execute()
    $fields = $view.ColumnCount
    while ($true) {
        $row = $view.Fetch()  # forward
        if ($row -ne 1) { break }
        $vals = @()
        for ($i = 1; $i -le $fields; $i++) { $vals += $view.GetString($i) }
        Write-Host ($vals -join " | ")
    }
    $view.Close()
}

Dump "SELECT Action, Condition FROM CustomActions WHERE Action='HeddleRememberPaths' OR Action='HeddleLoadPaths'" "CustomActions (remember/load paths)"
Dump "SELECT Sequence, Action, Condition FROM _ActionSequence WHERE Table='InstallExecuteSequence'" "InstallExecuteSequence (full)"
$db.Dispose()
