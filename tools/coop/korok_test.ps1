# A Korok with one player there and one away ("Only if there"; docs/coop/puzzles-and-shrines.md "Koroks, only if there"):
#   powershell -ExecutionPolicy Bypass -File tools\coop\korok_test.ps1 [-Records build\korok1]
# The question: with both Links at one Korok (found at world second 50 by game A's Link: its rock is put aside), is it found in
# both games, B's by its own event; and with B's Link 2,000 m off while A finds another (at 110), then put beside it (at 150),
# is that one still to be found in B, its rock in place, for a minute?
#   The first is the Korok 33443a6a909d730 (-217.7 157.9 383.1), both Links on the recorded floor 29 m from it; the second
#   99d3f119204f7e1c (567.3 218.1 2384.2), on the recorded floor 18 m from it [read: the Banc files and the floors of old runs].
# VOID, not a FAIL, when A found neither ("found here" twice in its log): the profile's save has them found, or a put missed.
# Both games press A through their events (korok_press.txt, korok_press_b.txt: B also once beside the second, so that an event
# that should not come is seen to its end). Judged by korok_check.py --idle: 1 find with the other player there, 1 with them away;
# and B's log must show the first one's event ("discovery event plays here"). No save of the tester's is played: run_pair's copies.
param([string]$Records = 'build\korok1', [int]$Seconds = 300, [string]$Name = 'korok-test', [string]$Profile = 'build\profile-v143-camp', [string]$Python = '.venv\Scripts\python.exe')
$env:TOTK_AUDIO = 'none'
Set-Location (Split-Path -Parent (Split-Path -Parent $PSScriptRoot))
$slot = & powershell -NoProfile -ExecutionPolicy Bypass -File C:\Dev\totkCoop\build\gpu-slot.ps1 -Name $Name -TimeoutS 7200
"slot: $slot"
if ($LASTEXITCODE -ne 0) { 'no slot'; exit 3 }
$t0 = Get-Date
try {
    $envA = 'TOTK_COOP_DEBUG=1;TOTK_COOP_TEST_TRAVEL=20,-217.8,131.4,372.8;TOTK_COOP_TEST_PUT=85,567.6,201.1,2385.1;TOTK_COOP_TEST_KOROK=50,110'
    $envB = 'TOTK_COOP_DEBUG=1;TOTK_COOP_TEST_TRAVEL=20,-216.3,131.4,372.8;TOTK_COOP_TEST_PUT=150,567.6,201.1,2386.6'
    & .\tools\coop\run_pair.ps1 -Seconds $Seconds -ScriptA tools\coop\korok_press.txt -ScriptB tools\coop\korok_press_b.txt -EnvA $envA -EnvB $envB -Profile $Profile -FpsFloor 45 -LedgerName $Name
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
foreach ($g in 'A', 'B') { "=== $g"; Select-String -Path (Join-Path $Records "$g\totk.log") -Pattern 'coop: korok|coop: test: (korok|travel|put)|FATAL' | Select-Object -ExpandProperty Line }
if ($rc -ge 10 -and $rc -le 19) { "VOID (run_pair.ps1 exit $rc)"; exit $rc }
if (@(Select-String -Path (Join-Path $Records 'A\totk.log') -Pattern 'coop: korok: .* found here \(').Count -lt 2) { 'VOID: game A did not find both Koroks'; exit 11 }
& $Python tools\coop\korok_check.py (Join-Path $Records 'A') (Join-Path $Records 'B') --idle
$jc = $LASTEXITCODE
if ($jc -eq 0 -and -not (Select-String -Quiet -Path (Join-Path $Records 'B\totk.log') -Pattern "discovery event plays here")) { "FAIL: the first Korok's event did not play in game B"; exit 1 }
exit $jc
