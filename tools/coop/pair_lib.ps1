# The co-op launchers' shared steps (dot-sourced by run_pair.ps1, run_session.ps1, run_test.ps1 and play_two.ps1).

# A second game folder: hard links to $src's files, junctions to its folders, a logs folder of its own ('logs' and
# 'obj' are not linked). Made again each run, so a new build's totk.exe is linked.
function Set-GameLinks([string]$src, [string]$dst) {
    if (-not (Test-Path $dst)) { New-Item -ItemType Directory $dst | Out-Null }
    foreach ($f in Get-ChildItem $src -Force) {
        $t = Join-Path $dst $f.Name
        if ($f.Name -in 'logs', 'obj') { continue }
        if (Test-Path $t) { if ($f.PSIsContainer) { continue }; Remove-Item -Force $t }
        if ($f.PSIsContainer) { New-Item -ItemType Junction $t -Target $f.FullName | Out-Null }
        else { New-Item -ItemType HardLink $t -Target $f.FullName | Out-Null }
    }
}

# The games started from these folders, stopped: never another game on this PC (the tester's own, another session's).
function Stop-GamesIn([string[]]$dirs) {
    Get-Process totk -ErrorAction SilentlyContinue | Where-Object {
        $p = $_.Path
        $p -and @($dirs | Where-Object { $p.StartsWith("$_\", [StringComparison]::OrdinalIgnoreCase) }).Count
    } | Stop-Process -Force
}
