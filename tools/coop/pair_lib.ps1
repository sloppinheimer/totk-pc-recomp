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

# A run's games closed: the ones it started, then any game still running from its folders, waited for (up to 30 s).
# (A game B outlived play_two's Stop-Process on 2026-12-10 and ran two hours, holding its caller's output open; the
# sweep by folder is what stopped it.)
function Close-Games($games, [string[]]$dirs) {
    $games | Where-Object { $_ -and -not $_.HasExited } | Stop-Process -Force -ErrorAction SilentlyContinue
    for ($t = 0; $t -lt 30; $t++) {
        Stop-GamesIn $dirs
        Start-Sleep 1
        $left = @(Get-Process totk -ErrorAction SilentlyContinue | Where-Object {
            $p = $_.Path; $p -and @($dirs | Where-Object { $p.StartsWith("$_\", [StringComparison]::OrdinalIgnoreCase) }).Count })
        if (-not $left.Count) { return }
    }
    Write-Warning "a game from $($dirs -join ', ') is still running after 30 s: $(($left | ForEach-Object { $_.Id }) -join ', ')"
}

# Each game's records of this run kept in <to>\A and <to>\B, from the logs folders of A's and B's game folders: only
# files written since $since (a pair stopped before its games started left the last run's there).
function Save-PairLogs([string[]]$dirs, [string[]]$files, [string]$to, [datetime]$since) {
    $names = 'A', 'B'
    for ($i = 0; $i -lt 2; $i++) {
        $dst = Join-Path $to $names[$i]
        New-Item -ItemType Directory -Force $dst | Out-Null
        foreach ($f in $files) {
            $src = Join-Path $dirs[$i] "logs\$f"
            if ((Test-Path $src) -and (Get-Item $src).LastWriteTime -ge $since) { Copy-Item $src $dst -Force } else { "$($names[$i]) $($f): not written by this run, not kept" }
        }
    }
}
