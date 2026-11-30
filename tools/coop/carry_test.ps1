# A carry pair's Korok brought to its friend by one player, the other waiting at the friend, their own passenger unloaded
# (docs/coop/puzzles-and-shrines.md "Koroks, only if there", the carried friend):
#   powershell -ExecutionPolicy Bypass -File tools\coop\carry_test.ps1 [-Records build\carry1]
# The question: player 2 stands at the friend, 441 m from the passenger's home, so that it has none of its own; player 1 brings
# theirs. Does the pair's event play in player 2's game too (the mirror's copy of the passenger touches player 2's own friend)?
#   The pair of Banc E-5: passenger -779.0 123.3 500.0, friend -880.6 125.2 929.7 [read: the Banc files]. A is put by the passenger
# at 20, the passenger and A's Link at the friend at 40 (TOTK_COOP_TEST_CARRY, TOTK_COOP_TEST_PUT); B at the friend from 20 on. Both
# press A through the event's words, A from 42, B from 55 (a press at the friend starts a talk, which is none of the pair's). The first
# save of build\profile-v143, as korok_test.ps1's. B has TOTK_COOP_TEST_CARRY too, with a second that never comes: what stands there of
# the pair is in its log each second. Judged by carry_check.py: the event game A plays at its clear, by name, in game B before 55.
param([string]$Python = '.venv\Scripts\python.exe', [string]$Records = 'build\carry1', [int]$Seconds = 120, [string]$Name = 'carry-test', [string]$Profile = 'build\profile-v143')
$env:TOTK_AUDIO = 'none'
Set-Location (Split-Path -Parent (Split-Path -Parent $PSScriptRoot))
$slot = & powershell -NoProfile -ExecutionPolicy Bypass -File C:\Dev\totkCoop\build\gpu-slot.ps1 -Name $Name -TimeoutS 7200
"slot: $slot"
if ($LASTEXITCODE -ne 0) { 'no slot'; exit 3 }
$t0 = Get-Date
try {
    $envA = 'TOTK_COOP_DEBUG=1;TOTK_COOP_TEST_TRAVEL=20,-779.0,123.8,498.0;TOTK_COOP_TEST_PUT=40,-880.6,125.6,926.7;TOTK_COOP_TEST_CARRY=40,-880.6,125.6,929.2'
    $envB = 'TOTK_COOP_DEBUG=1;TOTK_COOP_TEST_TRAVEL=20,-883.6,125.6,929.7;TOTK_COOP_TEST_CARRY=99999,0,0,0'
    & .\tools\coop\run_pair.ps1 -Seconds $Seconds -ScriptA tools\coop\carry_press.txt -ScriptB tools\coop\carry_press_b.txt -EnvA $envA -EnvB $envB -Profile $Profile -FpsFloor 45 -LedgerName $Name
    $rc = $LASTEXITCODE
    "pair exit: $rc"
    foreach ($g in @(@('A', 'build\v143\logs'), @('B', 'build\v143b\logs'))) {
        New-Item -ItemType Directory -Force (Join-Path $Records $g[0]) | Out-Null
        foreach ($f in 'check.jsonl', 'totk.log', 'audit.jsonl') {
            $src = Join-Path $g[1] $f
            if ((Test-Path $src) -and (Get-Item $src).LastWriteTime -ge $t0) { Copy-Item $src (Join-Path $Records $g[0]) -Force } else { "$($g[0]) $($f): not written by this run, not kept" }
        }
    }
} finally {
    & powershell -NoProfile -ExecutionPolicy Bypass -File C:\Dev\totkCoop\build\gpu-slot.ps1 -Name $Name -Release | Out-Null
}
foreach ($g in 'A', 'B') { "=== $g"; Select-String -Path (Join-Path $Records "$g\totk.log") -Pattern 'coop: korok: carry|coop: test: (carry|travel|put)|coop: story: this Link|KorokCarry|coop: sess: a save|FATAL' | Select-Object -ExpandProperty Line }
if ($rc -ge 10 -and $rc -le 19) { "VOID (run_pair.ps1 exit $rc)"; exit $rc }
& $Python tools\coop\carry_check.py (Join-Path $Records 'A') (Join-Path $Records 'B')
exit $LASTEXITCODE
