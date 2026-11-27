# One move tour per family, one pair at a time, the GPU slot (build\gpu-slot.ps1) held from the first to the last: runs
# survey.ps1 -Moves for each family alone (with -Spawn: the spawn tour, tools\coop\tour_precheck.py ARENAS) and logs
# the run to the run ledger: judged when the survey's verdict is PASS or FAIL, void with its reason when NOT JUDGED.
# A run its runner's guards stopped is logged by run_pair.ps1 itself; a family the pre-check refused starts no pair and
# is not logged.
#   powershell -File tools\coop\tour_batch.ps1 -Name moblin-builder -Families Chuchu_S,Toby_S -Records build\moves-sp1 [-Spawn] [-Kill]
#   (-Spawn -Setup spear: the behaviour tour's setup of that name for each family, one Records folder per setup;
#    -Setup one-hand,bow -Records build\beh-{setup}: every setup in one call)
param([Parameter(Mandatory = $true)][string]$Name, [Parameter(Mandatory = $true)][string]$Families,
      [Parameter(Mandatory = $true)][string]$Records, [switch]$Spawn, [switch]$Kill, [switch]$NoFallback, [string]$Note = '', [string]$Setup = '',
      [int]$TimeoutS = 2400,   # (how long the slot's claim waits in the queue, slot_claim.ps1 Claim-Slot)
      [string]$ExtraEnv = '')  # (settings for both games on top of each family's, survey.ps1 -ExtraEnv: TOTK_COOP_EN_HANDOVER=0 keeps one owner)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
Set-Location $root
# (one batch per checkout: build\tour-batch.lock holds the running batch's process id, and a batch started while that
# process is alive and still a tour_batch refuses (exit 2). Two batches of one builder shared the slot unnoticed and
# halved the run rate, the lead, 2026-11-25. A lock left by a batch that died is stale and taken over.)
$lock = Join-Path $root 'build\tour-batch.lock'
if (Test-Path $lock) {
    $held = (Get-Content $lock -Raw).Trim()
    if ($held -match '^\d+$' -and [int]$held -ne $PID) {
        $p = Get-CimInstance Win32_Process -Filter "ProcessId = $held" -ErrorAction SilentlyContinue
        if ($p -and $p.CommandLine -match 'tour_batch') { "REFUSED: another tour_batch (process $held) runs in this checkout; stop it with build\tour-stop.flag first"; exit 2 }
    }
}
Set-Content $lock "$PID"
. (Join-Path $PSScriptRoot 'slot_claim.ps1')
$ledger = 'C:\Dev\totkCoop\build\run-ledger.ps1'
$first = $true
# (-Setup takes a ',' list: one call runs every family's every setup, family by family, under one lock, so no gap is
# left between two calls for a second batch to start in, the lead, 2026-11-25. "{setup}" in -Records is replaced by
# each setup's name, and is required when more than one is given.)
$setups = @($Setup -split ',' | ForEach-Object { $_.Trim() } | Where-Object { $_ })
if ($setups.Count -gt 1 -and $Records -notmatch '\{setup\}') { Remove-Item $lock; throw "-Setup lists $($setups.Count) setups: -Records needs ""{setup}"" in it" }
if (-not $setups.Count) { $setups = @('') }
$jobs = foreach ($f in @($Families -split ',' | Where-Object { $_ })) { foreach ($su in $setups) { [pscustomobject]@{ F = $f; S = $su; R = $Records.Replace('{setup}', $su) } } }
# (the slot held from the first run to the last: released after each run, it went to another runner in the 12 s gap,
# net-builder's claim at 05:25 between the lead's build\beh-moblin two-hand and bow. A held slot no longer holds a build
# back (build-queue.ps1 waits for running games only, since 2026-11-25), so the gap below still lets a queued build run,
# and run_pair.ps1 waits for it. The lock's time is made fresh before each run (Keep-Slot), as gpu-slot.ps1 takes one
# older than 45 minutes as stale; one lost anyway is claimed again.)
$held = $false
try {
foreach ($j in @($jobs)) {
    $f = $j.F; $su = $j.S; $rec = $j.R
    $run = "$rec\$f"
    # (between tours: no game runs for a while, so a build waiting in build-queue.ps1 (which looks every 5 s, and writes
    # build-wait.txt while it waits) starts in the gap, and the next run waits for it)
    if (-not $first) {
        Start-Sleep 12
        $bw = 'C:\Dev\totkCoop\build\build-wait.txt'
        # (build-wait.txt counts only while a build-queue.ps1 runs to remove it: one left by a builder's stopped wait held
        # a builder's batch, and the GPU slot with it, idle from 16:11 to 16:21 on 2026-11-26, so the lead's claim lapsed)
        $bq = { @(Get-CimInstance Win32_Process -Filter "Name = 'powershell.exe'" -ErrorAction SilentlyContinue | Where-Object { $_.CommandLine -match 'build-queue\.ps1' }).Count }
        while (((Test-Path $bw) -and (& $bq)) -or @(Get-CimInstance Win32_Process -Filter "Name = 'python.exe'" -ErrorAction SilentlyContinue | Where-Object { $_.CommandLine -match 'build_game' }).Count) { Start-Sleep 10 }
        if ((Test-Path $bw) -and -not (& $bq)) { "build-wait.txt left with no build-queue.ps1 running: not waited on" }
        # (and no pair while the tester plays (build\tester-playing.flag, the lead's launch): gpu-slot.ps1 refuses a claim
        # then, which the claim before each run applied; held across runs, the batch waits here instead)
        $tp = 'C:\Dev\totkCoop\build\tester-playing.flag'
        if (Test-Path $tp) { "the tester plays: the batch waits before $f$(if ($su) { " ($su)" })"; while (Test-Path $tp) { Start-Sleep 10 } }
    }
    $first = $false
    # (build\tour-stop.flag in this checkout stops the batch between two runs, the slot free: the lead's word,
    # 2026-11-25, so the tester can have the slot for a play within minutes)
    if (Test-Path (Join-Path $root 'build\tour-stop.flag')) { "STOPPED by build\tour-stop.flag before $f$(if ($su) { " ($su)" })"; break }
    # (a place the tour's pre-check refuses (its stands under 12 m from its enemies, or on no recorded floor) is toured
    # on its realm's arena instead, as -Spawn does, unless -NoFallback; the refusal is printed either way. Six of the
    # re-tour's first nine families were refused and passed unnoticed in the batch's lines, the lead, 2026-11-25)
    $sp = [bool]$Spawn
    while ($true) {
        if (-not ($held -and (Keep-Slot -Name $Name))) {
            if ($held) { "the slot's lock was lost before $f$(if ($su) { " ($su)" }): claimed again" }
            $s = Claim-Slot -Name $Name -TimeoutS $TimeoutS
            $held = $true
            if ($s.SLOT -ne '1') { throw "slot $($s.SLOT) given: survey.ps1 runs slot 1's folders unless -Pair 2" }
        }
        $a = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', (Join-Path $PSScriptRoot 'survey.ps1'), '-Moves', '-Families', $f,
               '-Records', $rec, '-RunId', $run)
        if ($sp) { $a += '-Spawn' }
        if ($Kill) { $a += '-Kill' }   # (the family's enemy killed after the tour's last step: survey.ps1 -Kill)
        if ($ExtraEnv) { $a += @('-ExtraEnv', $ExtraEnv) }
        if ($su) { $a += @('-Setup', $su) }   # (the behaviour tour: tools\coop\behaviour_setups.txt, survey.ps1 -Setup; needs -Spawn)
        $env:COOP_RUN_BY = $Name
        $env:COOP_SLOT_KEEP = '1'   # (the slot kept across the batch: survey.ps1 and run_pair.ps1 do not give it back after a run)
        $ErrorActionPreference = 'Continue'
        $out = @(& powershell @a 2>&1 | ForEach-Object { "$_" })
        $ErrorActionPreference = 'Stop'
        $out | Set-Content (Join-Path $root "$rec\$f$(if ($sp -and -not $Spawn) { '.spawn' }).batch.txt")
        $v = @($out | Where-Object { $_ -match "^\s*$([regex]::Escape($f)) \| " }) | Select-Object -Last 1
        "$f$(if ($sp -and -not $Spawn) { ' (spawn, its place refused)' }) : $(if ($v) { $v.Substring(0, [Math]::Min(900, $v.Length)) } else { '(no verdict line)' })"
        if ($v -match 'REFUSED by the tour') {
            "REFUSED: $f$(if ($sp) { ' (spawn tour)' }) was not run: $(($v -split 'REFUSED by the tour''s pre-check, not run: ')[-1])"
            if (-not $sp -and -not $NoFallback) { "  $f : toured on its realm's arena instead (-Spawn)"; $sp = $true; Start-Sleep 12; continue }
        }
        break
    }    if (@($out | Where-Object { $_ -match 'GUARD: ' }).Count) { continue }   # (run_pair.ps1 logged it)
    if (-not $v -or $v -match 'REFUSED by the tour') { continue }
    $parts = $v -split ' \| '
    $verdict = if ($parts.Count -ge 3) { $parts[2] } else { $v }
    if ($verdict -match '^(PASS|FAIL)') {
        & powershell -NoProfile -ExecutionPolicy Bypass -File $ledger -Name $Name -Run $run -Result judged -Note "move tour$(if ($sp) { ' (spawn)' }): $($verdict.Substring(0, [Math]::Min(160, $verdict.Length)))$Note"
    } else {
        $why = if ($verdict -match 'FELL') { 'fall' } elseif ($verdict -match 'fight') { 'nofight' } else { 'other' }
        & powershell -NoProfile -ExecutionPolicy Bypass -File $ledger -Name $Name -Run $run -Result void -Reason $why -Note "move tour$(if ($sp) { ' (spawn)' }): $($verdict.Substring(0, [Math]::Min(160, $verdict.Length)))$Note"
    }
}
} finally { if ($held) { Release-Slot -Name $Name } }
if ((Test-Path $lock) -and (Get-Content $lock -Raw).Trim() -eq "$PID") { Remove-Item $lock }
