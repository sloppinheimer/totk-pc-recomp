# The storm's test (docs/coop/world-spawners.md "Storm lightning strikes twice"):
#   powershell -ExecutionPolicy Bypass -File tools\coop\storm_test.ps1 [-Records build\storm-sync1] [-Sync 0] [-Seconds 120]
# One pair at the Bokoblin camp's travel spot (-443.0 132.5 609.2, B 2.5 m off), on a copy of the camp save
# build\profile-v143-camp, as the sky drops' test (tools/coop/sky_test.ps1: other saves and spots play the cutscene
# Dm_SY_0035 after a test travel, which stands the world). Game A, player 1 and so the storm's roller, asks for weather 7
# at world second 20 (TOTK_COOP_TEST_WEATHER, coop_players.c weather_test: the host's own request with a fade), the
# weather the tester's play of 2026-11-22 had when its storm struck (build/sessions/20261122-204837: "weather here is
# now 7", the first strike about 7 s later); game B is pinned to the host's weather as in play. Both Links stand.
# -Sync 0 is the control (TOTK_COOP_STORM_SYNC=0: each game's storm rolls its own, as before). check.py's "lightning
# strikes" judges each strike made in both games once, and a FAIL when both games' storms rolled near each other.
# The pair's slot is claimed and released here; both games' check.jsonl, totk.log and audit.jsonl are kept in
# -Records\A and \B.
param([string]$Records = 'build\storm-sync1', [string]$Sync = '1', [int]$Seconds = 120, [string]$Name = 'storm-test', [string]$Profile = 'build\profile-v143-camp')
$env:TOTK_AUDIO = 'none'
Set-Location (Split-Path -Parent (Split-Path -Parent $PSScriptRoot))
$slot = & powershell -NoProfile -ExecutionPolicy Bypass -File C:\Dev\totkCoop\build\gpu-slot.ps1 -Name $Name -TimeoutS 7200
"slot: $slot"
if ($LASTEXITCODE -ne 0) { 'no slot'; exit 3 }
try {
    $common = "TOTK_COOP_TEST_WEATHER=20,7;TOTK_COOP_STORM_SYNC=$Sync"
    $envA = "TOTK_COOP_TEST_TRAVEL=12,-443.0,132.5,609.2;$common"
    $envB = "TOTK_COOP_TEST_TRAVEL=12,-440.5,132.5,609.2;$common"
    & .\tools\coop\run_pair.ps1 -Seconds $Seconds -ScriptA tools\coop\idle.txt -ScriptB tools\coop\idle.txt -EnvA $envA -EnvB $envB -Profile $Profile -FpsFloor 45 -LedgerName $Name
    "pair exit: $LASTEXITCODE"
    New-Item -ItemType Directory -Force $Records | Out-Null
    foreach ($g in @(@('A', 'build\v143\logs'), @('B', 'build\v143b\logs'))) {
        New-Item -ItemType Directory -Force (Join-Path $Records $g[0]) | Out-Null
        foreach ($f in 'check.jsonl', 'totk.log', 'audit.jsonl') { if (Test-Path (Join-Path $g[1] $f)) { Copy-Item (Join-Path $g[1] $f) (Join-Path $Records $g[0]) } }
    }
} finally {
    & powershell -NoProfile -ExecutionPolicy Bypass -File C:\Dev\totkCoop\build\gpu-slot.ps1 -Name $Name -Release | Out-Null
}
