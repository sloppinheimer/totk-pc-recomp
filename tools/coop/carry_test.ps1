# A carry pair's Korok brought to its friend by one player, the other waiting at the friend, their own passenger unloaded
# (docs/coop/puzzles-and-shrines.md "Koroks, only if there", the carried friend):
#   powershell -ExecutionPolicy Bypass -File tools\coop\carry_test.ps1 [-Records build\carry1]
# The question: both Links stand at the friend, 441 m from the passenger's home, so that neither game has one. Game A's friend is
# told that its passenger is there (TOTK_COOP_TEST_CARRY) and player 1's talk clears the pair there. Does player 2's talk with their own
# friend then clear it in game B (coop_korok.c carry_phase)? A talk is what clears one [read: the flows]; the carrying is not tested.
#   The pair of Banc E-5: passenger -779.0 123.3 500.0, friend -880.6 125.2 929.7 [read: the Banc files]. The first save of
# build\profile-v143, as korok_test.ps1's: a Link put there faces +z. The ground there is taken to be the friend's height, not seen.
#   The seconds are of the world clock (TOTK_COOP_TEST_* and the scripts' "@" lines alike): it adds each frame's step, so it goes on in
# a cutscene and a talk and stands only while nothing is drawn, as in a load [read: frame_rate.c world_clock]. This save can play the
# cutscene Dm_SY_0035 after its first travel (root-both: 27 s of it, pressed through; none in korok2 and korok3), so all that counts
# comes after 60:
#   20 both 15 m from the friend, where nobody is to be talked to; both press A from 22 to 52;
#   62 both 2 m in front of it, side by side; 64 game A's friend reads IsInClearDist (45 s); A talks from 69 to 105;
#   115 to 165 B talks.
# Judged by carry_check.py: each game's keeper of that pair, and the talk with the friend by name.
param([string]$Python = '.venv\Scripts\python.exe', [string]$Records = 'build\carry1', [int]$Seconds = 200, [string]$Name = 'carry-test', [string]$Profile = 'build\profile-v143')
$env:TOTK_AUDIO = 'none'
Set-Location (Split-Path -Parent (Split-Path -Parent $PSScriptRoot))
$slot = & powershell -NoProfile -ExecutionPolicy Bypass -File C:\Dev\totkCoop\build\gpu-slot.ps1 -Name $Name -TimeoutS 7200
"slot: $slot"
if ($LASTEXITCODE -ne 0) { 'no slot'; exit 3 }
$t0 = Get-Date
try {
    $envA = 'TOTK_COOP_DEBUG=1;TOTK_COOP_TEST_TRAVEL=20,-881.3,125.6,914.7;TOTK_COOP_TEST_PUT=62,-881.3,125.8,927.7;TOTK_COOP_TEST_CARRY=64'
    $envB = 'TOTK_COOP_DEBUG=1;TOTK_COOP_TEST_TRAVEL=20,-879.9,125.6,914.7;TOTK_COOP_TEST_PUT=62,-879.9,125.8,927.7;TOTK_COOP_TEST_CARRY=99999'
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
