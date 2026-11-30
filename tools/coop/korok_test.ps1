# A Korok with one player there and one away ("Only if there"; docs/coop/puzzles-and-shrines.md "Koroks, only if there"):
#   powershell -ExecutionPolicy Bypass -File tools\coop\korok_test.ps1 [-Records build\korok2]
# The question: both Links stand at one Korok's rock and game A's Link lifts it: does the Korok come out in both games, each by
# its own event? Then B stays there, A lifts another's rock 1,300 m off and B is put beside that one: is it still to be found in
# B, its rock in place, for 50 s?
#   On the first save of build\profile-v143 (an early one, 4 hearts, at -3595 318 -1804: no seed in its pouch and no gift for them; every save of profile-v143-camp has
# Obj_ProofKorok, the gift for all of them, so nothing could come out in build/korok1) [read: the saves' pouches].
#   The first Korok is 5584497f14f4ccd0 (-1130.9 144.7 -18.5), the second 12266920cd6dd9d4 (-664.3 133.6 1222.4), each under a rock
# to lift (HiddenKorok_LiftUpRock) [read: the Banc files]. A Link put there faces +z, so A is put 1.3 m south of the rock and B
# 3 m beside it; the ground there is taken to be the rock's height, not seen. A presses A 1 s apart from world second 34 (lift,
# then the event's words); B from 40 to 130 (its event's words), never at the second, where it would lift the rock itself.
#   This save plays the cutscene Dm_SY_0035 after its first travel and waits for A (build/root-both-void): B presses from 22 to 33,
# 3 m from the rock, A from 34, when B stands there. Not lifted by 75 (150), the run's hook asks for the Korok's own event in A (TOTK_COOP_TEST_KOROK; "is still hidden" in A's
# log): the sync is then tested all the same, the lift is not. "none hidden" there: solved by the lift, as it should be.
# VOID, not a FAIL, when A has not both "found here" (a put missed, a Korok asleep: the audit's "koroks" has each one's state).
# Judged by korok_check.py --idle: 1 find with the other player there, 1 with them away.
param([string]$Records = 'build\korok2', [int]$Seconds = 300, [string]$Name = 'korok-test', [string]$Profile = 'build\profile-v143', [string]$Python = '.venv\Scripts\python.exe')
$env:TOTK_AUDIO = 'none'
Set-Location (Split-Path -Parent (Split-Path -Parent $PSScriptRoot))
$slot = & powershell -NoProfile -ExecutionPolicy Bypass -File C:\Dev\totkCoop\build\gpu-slot.ps1 -Name $Name -TimeoutS 7200
"slot: $slot"
if ($LASTEXITCODE -ne 0) { 'no slot'; exit 3 }
$t0 = Get-Date
try {
    $envA = 'TOTK_COOP_DEBUG=1;TOTK_COOP_TEST_TRAVEL=20,-1130.9,145.2,-19.8;TOTK_COOP_TEST_PUT=95,-664.3,134.1,1221.1;TOTK_COOP_TEST_KOROK=75,150'
    $envB = 'TOTK_COOP_DEBUG=1;TOTK_COOP_TEST_TRAVEL=20,-1127.9,145.2,-18.5;TOTK_COOP_TEST_PUT=190,-661.3,130.2,1222.4'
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
foreach ($g in 'A', 'B') { "=== $g"; Select-String -Path (Join-Path $Records "$g\totk.log") -Pattern 'coop: korok|coop: test: (korok|travel|put)|coop: story: this Link|FATAL' | Select-Object -ExpandProperty Line }
if ($rc -ge 10 -and $rc -le 19) { "VOID (run_pair.ps1 exit $rc)"; exit $rc }
if (@(Select-String -Path (Join-Path $Records 'A\totk.log') -Pattern 'coop: korok: .* found here \(').Count -lt 2) { 'VOID: game A did not find both Koroks'; exit 11 }
& $Python tools\coop\korok_check.py (Join-Path $Records 'A') (Join-Path $Records 'B') --idle
exit $LASTEXITCODE
