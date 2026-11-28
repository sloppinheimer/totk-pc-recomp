# Follow mode's scripted test (docs/coop/follow-mode.md): one pair, game A walks and turns (follow_a.txt), game B does the
# same after input of its own (follow_b.txt), with TOTK_COOP_FOLLOW=A in both and the two scripts in step (TOTK_COOP_TEST_SCRIPT_SYNC=1:
# their timed lines start at one moment of the PC's counter, not at each game's own load end, which were up to 5 s apart); then tools\coop\follow_check.py judges
# from both games' logs\follow.jsonl whether B's Link and camera kept with A's for the whole walk.
#   powershell -ExecutionPolicy Bypass -File tools\coop\follow_test.ps1 [-Tag follow-on] [-Off] [-Travel] [-Seconds 55]
#   -Off: the control, no follow; both games still write logs\follow.jsonl (TOTK_COOP_TEST_FOLLOW_RECORD=1), and the
#    check is expected to fail.
#   -Travel: the long put instead of the walk. Both games stand (idle_3rd.txt), game A fast-travels 640 m at its world 8 s,
#    to the floor 5 m from Ukouh Shrine where its Link stood after the test travel's default place (16.6 m above it)
#    dropped it (build\follow-travel1, A's follow.jsonl: 278.6 1565.36 914.9; TOTK_COOP_TEST_TRAVEL), and the check
#    judges A's world 14 to 24 s: game B's Link put there by the follow and standing on the ground, not fallen through it. Its frame rate is not judged (B loads the place:
#    -FpsFloor 45).
#   -Hit: both games play tools\coop\follow_hit.txt in step (the camp save, a run to the Bokoblin camp, standing there
#    while it fights, ZL held 2 s of every 5), and follow_check.py --hit judges: no put of B's Link while either Link is
#    in a hit reaction, the gap closed after it, no camera whip. -Seconds 70 unless given.
# Claims the GPU slot (tools\coop\slot_claim.ps1; waits up to -WaitS seconds) and releases it after; the logs and
# pictures go to build\<Tag>.
param([string]$Tag = 'follow-on', [switch]$Off, [switch]$Travel, [switch]$Hit, [int]$Seconds = 55, [string]$Name = 'follow-test', [int]$WaitS = 7200)
$ErrorActionPreference = 'Stop'
if ($Hit -and -not $PSBoundParameters.ContainsKey('Seconds')) { $Seconds = 70 }
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
Set-Location $root
. (Join-Path $PSScriptRoot 'slot_claim.ps1')
$s = Claim-Slot -Name $Name -TimeoutS $WaitS
"slot $($s.SLOT): port $($s.PORT), $($s.ADIR) and $($s.BDIR)"
$rc = -1
try {
    $env:COOP_RUN_BY = $Name
    $set = if ($Off) { 'TOTK_COOP_TEST_FOLLOW_RECORD=1' } else { 'TOTK_COOP_FOLLOW=A' }
    $sa, $sb, $setA = 'tools\coop\follow_a.txt', 'tools\coop\follow_b.txt', $set
    if ($Travel) { $sa = 'tools\coop\idle_3rd.txt'; $sb = $sa; $setA = "$set;TOTK_COOP_TEST_TRAVEL=8,278.7,1565.5,914.9" }
    elseif ($Hit) { $sa = 'tools\coop\follow_hit.txt'; $sb = $sa; $set += ';TOTK_COOP_TEST_SCRIPT_SYNC=1'; $setA = $set }
    else { $set += ';TOTK_COOP_TEST_SCRIPT_SYNC=1'; $setA = $set }   # (the walk: both scripts' timed lines in step, runtime/coop_sess.c)
    $a = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', (Join-Path $PSScriptRoot 'run_pair.ps1'), '-Seconds', "$Seconds",
           '-ScriptA', $sa, '-ScriptB', $sb, '-ShotsA', 'w2-30:2', '-ShotsB', 'w2-30:2',
           '-ShotsDir', "build\$Tag", '-ShotsSmall', '-Port', $s.PORT, '-ADir', $s.ADIR, '-BDir', $s.BDIR, '-Row', $s.ROW,
           '-LedgerName', $Name, '-RunId', $Tag, '-EnvA', $setA, '-EnvB', $set)
    if ($s.TAG) { $a += @('-Tag', $s.TAG) }
    if ($Travel) { $a += @('-FpsFloor', '45') }
    if ($Hit) { $a += @('-Profile', 'build\profile-v143-camp') }   # (the camp save: follow_hit.txt loads its slot 1)
    & powershell @a | Select-String -Pattern 'coop: follow|coop: test: travel|GUARD|joined as|coop: perf|FATAL|memory:' | Select-Object -Last 60
    $rc = $LASTEXITCODE
} finally { Release-Slot -Name $Name }
"run_pair exit $rc"
foreach ($g in @(@{n = 'A'; d = $s.ADIR}, @{n = 'B'; d = $s.BDIR})) {
    $to = Join-Path $root "build\$Tag\$($g.n)-logs"
    New-Item -ItemType Directory -Force $to | Out-Null
    foreach ($f in 'totk.log', 'follow.jsonl', 'check.jsonl') { Copy-Item -Force (Join-Path $root "$($g.d)\logs\$f") $to -ErrorAction SilentlyContinue }
}
if ($Hit) {   # (judged as a play: did game B's Link and camera stay with game A's through the fight)
    & (Join-Path $root '.venv\Scripts\python.exe') (Join-Path $PSScriptRoot 'follow_together.py') (Join-Path $root "build\$Tag")
    exit $LASTEXITCODE
}
$window = @(if ($Travel) { '--from=14', '--to=24' } elseif ($Hit) { '--hit' })
& (Join-Path $root '.venv\Scripts\python.exe') (Join-Path $PSScriptRoot 'follow_check.py') (Join-Path $root "build\$Tag\A-logs") (Join-Path $root "build\$Tag\B-logs") @window
