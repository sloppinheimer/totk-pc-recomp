# Follow mode's scripted test (docs/coop/follow-mode.md): one pair, game A walks and turns (follow_a.txt), game B does the
# same after input of its own (follow_b.txt), with TOTK_COOP_FOLLOW=A in both; then tools\coop\follow_check.py judges
# from both games' logs\follow.jsonl whether B's Link and camera kept with A's for the whole walk.
#   powershell -ExecutionPolicy Bypass -File tools\coop\follow_test.ps1 [-Tag follow-on] [-Off] [-Seconds 75]
#   -Off: the control, no follow; both games still write logs\follow.jsonl (TOTK_COOP_TEST_FOLLOW_RECORD=1), and the
#    check is expected to fail.
# Claims the GPU slot (tools\coop\slot_claim.ps1; waits up to -WaitS seconds) and releases it after; the logs and pictures go to build\<Tag>.
param([string]$Tag = 'follow-on', [switch]$Off, [int]$Seconds = 75, [string]$Name = 'follow-test', [int]$WaitS = 7200)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
Set-Location $root
. (Join-Path $PSScriptRoot 'slot_claim.ps1')
$s = Claim-Slot -Name $Name -TimeoutS $WaitS
"slot $($s.SLOT): port $($s.PORT), $($s.ADIR) and $($s.BDIR)"
$rc = -1
try {
    $env:COOP_RUN_BY = $Name
    $set = if ($Off) { 'TOTK_COOP_TEST_FOLLOW_RECORD=1' } else { 'TOTK_COOP_FOLLOW=A' }
    $a = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', (Join-Path $PSScriptRoot 'run_pair.ps1'), '-Seconds', "$Seconds",
           '-ScriptA', 'tools\coop\follow_a.txt', '-ScriptB', 'tools\coop\follow_b.txt', '-ShotsA', 'w10-34:2', '-ShotsB', 'w10-34:2',
           '-ShotsDir', "build\$Tag", '-ShotsSmall', '-Port', $s.PORT, '-ADir', $s.ADIR, '-BDir', $s.BDIR, '-Row', $s.ROW,
           '-LedgerName', $Name, '-RunId', $Tag, '-EnvA', $set, '-EnvB', $set)
    if ($s.TAG) { $a += @('-Tag', $s.TAG) }
    & powershell @a | Select-String -Pattern 'coop: follow|GUARD|joined as|coop: perf|FATAL|memory:' | Select-Object -Last 60
    $rc = $LASTEXITCODE
} finally { Release-Slot -Name $Name }
"run_pair exit $rc"
foreach ($g in @(@{n = 'A'; d = $s.ADIR}, @{n = 'B'; d = $s.BDIR})) {
    $to = Join-Path $root "build\$Tag\$($g.n)-logs"
    New-Item -ItemType Directory -Force $to | Out-Null
    foreach ($f in 'totk.log', 'follow.jsonl', 'check.jsonl') { Copy-Item -Force (Join-Path $root "$($g.d)\logs\$f") $to -ErrorAction SilentlyContinue }
}
& (Join-Path $root '.venv\Scripts\python.exe') (Join-Path $PSScriptRoot 'follow_check.py') (Join-Path $root "build\$Tag\A-logs") (Join-Path $root "build\$Tag\B-logs")
