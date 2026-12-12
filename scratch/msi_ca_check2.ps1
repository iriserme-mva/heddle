$msi = $args[0]
$installer = New-Object -ComObject WindowsInstaller.Installer
$db = $installer.OpenDatabase($msi, 0)

function RunQuery($sql) {
    Write-Host "--- SQL: $sql"
    try {
        $view = $db.OpenView($sql)
        $view.Execute()
        $nc = $view.ColumnCount
        Write-Host "  (columns: $nc)"
        $guard = 0
        while ($guard -lt 400) {
            $guard++
            try { $row = $view.Fetch(1) } catch { $row = -1 }
            if ($row -ne 0) { break }
            $vals = @()
            for ($i = 1; $i -le $nc; $i++) { $vals += [string]$view.GetString($i) }
            Write-Host ($vals -join " | ")
        }
        $view.Close()
    } catch {
        Write-Host ("  ERR: " + $_.Exception.Message)
    }
}

RunQuery "SELECT * FROM Property WHERE Property='ProductVersion'"
RunQuery "SELECT Action, Condition, Type FROM CustomActions"
RunQuery "SELECT Sequence, Action, Condition FROM _ActionSequence"
