# The sky drops' test (docs/coop/sky-drops.md):
#   powershell -ExecutionPolicy Bypass -File tools\coop\sky_test.ps1 [-Records build\sky-drop1] [-Sync 0] [-Seconds 110]
# One pair at the tester's sky-drop place (build/sessions/20261128-025952: both Links at about -598 128 476, west of the
# Bokoblin camp: flat open ground, where the game's own drops came; around the save's start place every one of the
# manager's place tests refused, build/sky-drop7). Both games force their JunkBoxMgr's timers from world second 26, 14 s
# after the travel (TOTK_COOP_TEST_SKYDROP; see coop_enemy_fx.c for what the hook forces); game A's Link walks a square
# (sky_walk.txt);
# -Sync 0 is the control (TOTK_COOP_SKY_SYNC=0: each game drops its own, as before). The pair's slot is claimed and
# released here; both games' check.jsonl, totk.log and audit.jsonl are kept in -Records\A and \B.
param([string]$Records = 'build\sky-drop1', [string]$Sync = '1', [int]$Seconds = 110, [string]$Name = 'sky-test', [string]$ScriptA = 'tools\coop\sky_walk.txt')
$env:TOTK_AUDIO = 'none'
Set-Location (Split-Path -Parent (Split-Path -Parent $PSScriptRoot))
$slot = & powershell -NoProfile -ExecutionPolicy Bypass -File C:\Dev\totkCoop\build\gpu-slot.ps1 -Name $Name -TimeoutS 1800
"slot: $slot"
if ($LASTEXITCODE -ne 0) { 'no slot'; exit 3 }
try {
    $common = "TOTK_COOP_TEST_SKYDROP=26;TOTK_COOP_SKY_SYNC=$Sync"
    $envA = "TOTK_COOP_TEST_TRAVEL=12,-598.0,128.6,476.0;$common"
    $envB = "TOTK_COOP_TEST_TRAVEL=12,-595.5,128.6,478.0;$common"
    & .\tools\coop\run_pair.ps1 -Seconds $Seconds -ScriptA $ScriptA -ScriptB tools\coop\idle.txt -EnvA $envA -EnvB $envB -FpsFloor 45 -LedgerName $Name
    "pair exit: $LASTEXITCODE"
    New-Item -ItemType Directory -Force $Records | Out-Null
    foreach ($g in @(@('A', 'build\v143\logs'), @('B', 'build\v143b\logs'))) {
        New-Item -ItemType Directory -Force (Join-Path $Records $g[0]) | Out-Null
        foreach ($f in 'check.jsonl', 'totk.log', 'audit.jsonl') { if (Test-Path (Join-Path $g[1] $f)) { Copy-Item (Join-Path $g[1] $f) (Join-Path $Records $g[0]) } }
    }
} finally {
    & powershell -NoProfile -ExecutionPolicy Bypass -File C:\Dev\totkCoop\build\gpu-slot.ps1 -Name $Name -Release | Out-Null
}
