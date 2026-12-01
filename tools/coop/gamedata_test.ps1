# A lightroot with both players there, and a save that gets only what its own player did or was there for.
#   powershell -ExecutionPolicy Bypass -File tools\coop\gamedata_test.ps1        (all five runs, about 15 minutes; exit 0 when every case passes)
#   ... -Case still|still3|far|done|both   one of them; far, done and both start only with their controls on record, made by this same exe
# The questions, written before any run:
#   still   both games on the early save travel beside CheckPoint086 (the Depths, -4389.6 -598.2 -3713.8) and press through the
#           travel's cutscene, 10 m off; nobody lights anything: which entries change by themselves? (the control of far and both)
#   still3  the same, game B on the 100% save (the control of done)
#   far     game A lights the root with B's Link 60 m off: does B get nothing ("not there" or "not loaded here"), its root dark?
#   done    two different saves: A (early) lights the root with B (100%, every root lit) 10 m off: does B get nothing ("lit or no
#           press here"), and does no entry of either save go to the other's?
#   both    A lights it with B 10 m off: does B's own event play, and is the root lit in both, with nothing else shared than what
#           A's own event wrote in far?
# Both games play copies of build\profile-v143: its first save in the Continue list has no root lit, the third is the 100% save.
# Which save each game held is read from the records (gamedata-first.bin of both: how many entries differ) and is in the verdict:
# done gives none under 1000. The judge: tools\coop\gamedata_check.py.
# VOID, not a FAIL: A lit nothing (the travel or the press missed); B heard nothing, or was busy in an event the whole time; a case's
# log has not the answer its question names.
# A record is never written over: a case whose folder is there ($Root-<case>) is refused before anything starts. A new -Root for a new
# set; one case again: a new -Root, with -Controls <the root the controls are under> (they count only if made by this same exe).
# far's stand: no record has a Link's stand 32 to 140 m from this root. (-4408.8, -564.8, -3780.2) is 1.3 m over three Poes the map
# places within 2 m of each other at -566.1 to -566.5, 75 m from the root: a Link that falls there makes the run VOID.
param([ValidateSet('all', 'still', 'still3', 'far', 'done', 'both')][string]$Case = 'all', [string]$Root = 'build\root', [int]$Seconds = 110, [string]$Controls = '',
      [string]$Name = 'gamedata-test', [string]$Profile = 'build\profile-v143', [string]$Python = '.venv\Scripts\python.exe')
$env:TOTK_AUDIO = 'none'
Set-Location (Split-Path -Parent (Split-Path -Parent $PSScriptRoot))
$needs = @{ still = @(); still3 = @(); far = @('still'); done = @('still3', 'far'); both = @('still', 'far') }
$exe = Get-Item 'build\v143\totk.exe'
$stamp = "$($exe.Length) $($exe.LastWriteTimeUtc.ToString('o'))"
if (-not $Controls) { $Controls = $Root }
function Rec([string]$c, [string]$g) { "$Root-$c\$g" }
function Ctl([string]$c, [string]$g) { if (Test-Path "$Root-$c") { "$Root-$c\$g" } else { "$Controls-$c\$g" } }
function Stamped([string]$c) { $f = Join-Path (Ctl $c '') 'exe.txt'; (Test-Path $f) -and ((Get-Content $f -TotalCount 1) -eq $stamp) }

function Run-Case([string]$c) {   # 0 pass (a control: kept), 1 FAIL, 2 no verdict, 10 and up void
    foreach ($n in $needs[$c]) { if (-not (Stamped $n)) { "$($c): REFUSED: its control '$n' is not on record for this exe ($(Join-Path (Ctl $n '') 'exe.txt'))"; return 2 } }
    $slot = & powershell -NoProfile -ExecutionPolicy Bypass -File C:\Dev\totkCoop\build\gpu-slot.ps1 -Name $Name -TimeoutS 7200
    "slot: $slot"
    if ($LASTEXITCODE -ne 0) { 'no slot'; return 3 }
    $t0 = Get-Date
    try {
        $near = '-4396.0,-596.5,-3706.0'
        $atA = if ($c -like 'still*') { $near } else { '-4390.7,-596.5,-3711.9' }
        $atB = if ($c -eq 'far') { '-4408.8,-564.8,-3780.2' } else { $near }
        $scriptB = if ($c -in 'done', 'still3') { 'tools\coop\root_press_3rd.txt' } else { 'tools\coop\root_press.txt' }
        & .\tools\coop\run_pair.ps1 -Seconds $Seconds -ScriptA tools\coop\root_press.txt -ScriptB $scriptB -EnvA "TOTK_COOP_TEST_GAMEDATA=1;TOTK_COOP_TEST_TRAVEL=15,$atA" `
            -EnvB "TOTK_COOP_TEST_GAMEDATA=1;TOTK_COOP_TEST_TRAVEL=15,$atB" -Profile $Profile -FpsFloor 45 -LedgerName $Name | Out-Host
        $rc = $LASTEXITCODE
        "pair exit: $rc"
        foreach ($g in @(@('A', 'build\v143\logs'), @('B', 'build\v143b\logs'))) {
            New-Item -ItemType Directory -Force (Rec $c $g[0]) | Out-Null
            foreach ($f in 'check.jsonl', 'totk.log', 'audit.jsonl', 'gamedata-first.bin', 'gamedata-last.bin') {
                $src = Join-Path $g[1] $f
                if ((Test-Path $src) -and (Get-Item $src).LastWriteTime -ge $t0) { Copy-Item $src (Rec $c $g[0]) -Force } else { "$($g[0]) $($f): not written by this run" }
            }
        }
    } finally {
        & powershell -NoProfile -ExecutionPolicy Bypass -File C:\Dev\totkCoop\build\gpu-slot.ps1 -Name $Name -Release | Out-Null
    }
    $logA = Join-Path (Rec $c 'A') 'totk.log'; $logB = Join-Path (Rec $c 'B') 'totk.log'
    foreach ($l in $logA, $logB) { "=== $l"; Select-String -Path $l -Pattern 'coop: root:|coop: gamedata|coop: story: this Link|test: travel|FATAL' -ErrorAction SilentlyContinue | Select-Object -ExpandProperty Line }
    if ($rc -ge 10 -and $rc -le 19) { "$($c): VOID (run_pair.ps1 exit $rc)"; return $rc }
    foreach ($g in 'A', 'B') { foreach ($f in 'gamedata-first.bin', 'gamedata-last.bin') { if (-not (Test-Path (Join-Path (Rec $c $g) $f))) { "$($c): VOID: $g has no $f"; return 11 } } }
    $ev = { param($l) (Select-String -Path $l -Pattern "coop: story: this Link's event: a cutscene").Count }
    if ($c -like 'still*') {
        if (Select-String -Quiet -Path $logA, $logB -Pattern 'coop: root: this player lights') { "$($c): VOID: a root was lit in the control"; return 11 }
        if (-not (Select-String -Quiet -Path $logA -Pattern 'test: travel: this Link is there') -or -not (Select-String -Quiet -Path $logB -Pattern 'test: travel: this Link is there')) { "$($c): VOID: a Link did not travel"; return 11 }
        & $Python tools\coop\gamedata_check.py (Rec $c 'A') (Rec $c 'B') --still (Rec $c 'A') (Rec $c 'B') $(if ($c -eq 'still3') { '--differ', '1000' }) | Out-Host
        if ($LASTEXITCODE -eq 2) { "$($c): no control of it"; return 2 }
        Set-Content "$Root-$c\exe.txt" $stamp
        "$($c): kept as a control (cutscenes: A $(& $ev $logA), B $(& $ev $logB))"
        return 0
    }
    if (-not (Select-String -Quiet -Path $logA -Pattern 'coop: root: this player lights')) { "$($c): VOID: game A lit nothing"; return 11 }
    $asked = Select-String -Quiet -Path $logB -Pattern 'its own event is asked here'
    $line = Select-String -Path $logB -Pattern 'coop: root: told \d+, heard (\d+); asked here (\d+) \(its event began (\d+)\), this player not there (\d+), lit or no press here (\d+), not loaded here (\d+), busy over 15 s (\d+)' | Select-Object -Last 1
    if (-not $line) { "$($c): VOID: game B heard of no root"; return 11 }
    $v = $line.Matches[0].Groups
    $answer = switch ($c) {
        'both' { [int]$v[2].Value -ge 1 -and [int]$v[3].Value -ge 1 }
        'far' { [int]$v[4].Value + [int]$v[6].Value -ge 1 }
        'done' { [int]$v[5].Value -ge 1 }
    }
    if ($asked -and $c -ne 'both') { "$($c): FAIL: B's own event was asked"; return 1 }
    if (-not $answer) { "$($c): $(if ([int]$v[7].Value) { 'VOID: B was in an event the whole 15 s' } else { 'FAIL: not the answer its question names' }): $($line.Line)"; return $(if ([int]$v[7].Value) { 11 } else { 1 }) }
    $a = @('tools\coop\gamedata_check.py', (Rec $c 'A'), (Rec $c 'B'), '--lit', "CheckPoint086=$(if ($c -eq 'both') { 'AB' } else { 'A' })")
    $ctl = if ($c -eq 'done') { 'still3' } else { 'still' }
    $a += @('--still', (Ctl $ctl 'A'), (Ctl $ctl 'B'))
    if ($c -in 'both', 'done') { $a += @('--own', (Ctl 'far' 'A')) }
    if ($c -eq 'done') { $a += @('--differ', '1000') }
    & $Python @a | Out-Host
    $k = $LASTEXITCODE
    if ($k -eq 0) { Set-Content "$Root-$c\exe.txt" $stamp }
    "$($c): $(@{ 0 = 'PASS'; 1 = 'FAIL'; 2 = 'NO VERDICT' }[$k])"
    return $k
}
$todo = if ($Case -eq 'all') { 'still', 'still3', 'far', 'done', 'both' } else { @($Case) }
$sum = @(); $worst = 0
$there = @($todo | Where-Object { Test-Path "$Root-$_" })
if ($there) { "gamedata_test: REFUSED: $(($there | ForEach-Object { "$Root-$_" }) -join ', ') is there, and a record is not written over: give a new -Root"; exit 2 }
foreach ($c in $todo) {
    $out = @(Run-Case $c)
    $code = [int]$out[-1]
    $out[0..($out.Count - 2)] | Out-Host
    $sum += "$($c): $code"
    if ($code) { $worst = if ($worst -eq 1 -or $code -eq 1) { 1 } else { $code } }
}
"=== gamedata_test: $($sum -join ', ') (0 pass or kept, 1 FAIL, 2 no verdict, 10 and up void)"
exit $worst
