# The sky drops' test (docs/coop/sky-drops.md):
#   powershell -ExecutionPolicy Bypass -File tools\coop\sky_test.ps1 [-Records build\sky-drop1] [-Seconds 110]
# One pair at the Bokoblin camp's travel spot (-443.0 132.5 609.2, B 2.5 m off): the tester's session
# 20261128-025952 and the 71-stop tour 20261127-151139 travelled there first and played no cutscene (a travel to the
# tester's drop place, -598 128.6 476, plays Dm_SY_0035 and stands the world: avoid it); the drop is made about 150 m from
# its Link wherever it stands; around the save's start place every one of the
# manager's place tests refused, build/sky-drop7). Both games force their JunkBoxMgr's timers from world second 26, 14 s
# after the travel (TOTK_COOP_TEST_SKYDROP; see coop_enemy_fx.c for what the hook forces); game A's Link walks a square
# (sky_walk.txt). The games play copies of -Profile, by default build\profile-v143-camp, the camp save the tester's
# play and the stop tour use (play_family.ps1; robocopy the main checkout's build\profile-v143-camp into this checkout's
# build\ first). On run_pair's default 1.4.3 test profile and on prof-play-1 both games played the cutscene Dm_SY_0035
# a second after the travel's landing, which a scripted game never skips: the clock and the drop stood for the rest of
# the run (build/sky-sync1 to sky-sync3).
# The pair's slot is claimed and
# released here; both games' check.jsonl, totk.log and audit.jsonl are kept in -Records\A and \B. -Kind star tests the
# shooting stars (coop_star.c): game A's star is forced at world second 30 (TOTK_COOP_TEST_STAR; the host's clock set to
# 23:00 at world second 8), A's Link stands at the camp, and B's alone is put where it came to rest
# (TOTK_COOP_TEST_STAR_GO). Judged by star_check.py. Neither walks (idle.txt). -Wait <s>: B's only that many seconds after it
# landed. The question of `-Kind star -Wait 180 -Seconds 360`: does a landed star stand for 3 minutes with both Links over 350 m
# off, the tower on the copy, and give one Star Fragment to the one who then comes? (The game ends one whose ground it does not
# find for 90 s.) Void: A's log says only "not seen enough" (the star flew out of A's view), or the star fell within 350 m.
param([string]$Records = 'build\sky-drop1', [int]$Seconds = 110, [string]$Name = 'sky-test', [string]$ScriptA = 'tools\coop\sky_walk.txt', [string]$Profile = 'build\profile-v143-camp', [ValidateSet('sky', 'star')][string]$Kind = 'sky', [int]$Wait = 0, [string]$Python = '.venv\Scripts\python.exe')
$env:TOTK_AUDIO = 'none'
if ($Kind -eq 'star') { $ScriptA = 'tools\coop\idle.txt' }
Set-Location (Split-Path -Parent (Split-Path -Parent $PSScriptRoot))
$slot = & powershell -NoProfile -ExecutionPolicy Bypass -File C:\Dev\totkCoop\build\gpu-slot.ps1 -Name $Name -TimeoutS 1800
"slot: $slot"
if ($LASTEXITCODE -ne 0) { 'no slot'; exit 3 }
$t0 = Get-Date
try {
    $common = if ($Kind -eq 'star') { 'TOTK_COOP_DEBUG=1' } else { "TOTK_COOP_TEST_SKYDROP=26" }
    $envA = "TOTK_COOP_TEST_TRAVEL=12,-443.0,132.5,609.2;$common"
    # (the host's night, 23:00, the guest following its clock; the star forced in A only: forced in B too, B's try made a
    # star of its own once the put took B 800 m from A, build/star-sync4)
    if ($Kind -eq 'star') { $envA += ';TOTK_COOP_TEST_TIME=8,82800;TOTK_COOP_TEST_STAR=30' }
    $envB = "TOTK_COOP_TEST_TRAVEL=12,-440.5,132.5,609.2;$common"
    if ($Kind -eq 'star') {   # (B's Link is put where the star ended, as a player walks to its fragment: TOTK_COOP_TEST_STAR_GO)
        $tf = Join-Path (Get-Location) 'build\star-travel-b.txt'
        Remove-Item $tf -ErrorAction SilentlyContinue
        $go = if ($Wait -gt 1) { $Wait } else { 1 }
        $envB += ";TOTK_COOP_TEST_STAR_GO=$go;TOTK_COOP_TRAVEL_FILE=$tf"
    }
    & .\tools\coop\run_pair.ps1 -Seconds $Seconds -ScriptA $ScriptA -ScriptB tools\coop\idle.txt -EnvA $envA -EnvB $envB -Profile $Profile -FpsFloor 45 -LedgerName $Name
    "pair exit: $LASTEXITCODE"
    New-Item -ItemType Directory -Force $Records | Out-Null
    foreach ($g in @(@('A', 'build\v143\logs'), @('B', 'build\v143b\logs'))) {
        New-Item -ItemType Directory -Force (Join-Path $Records $g[0]) | Out-Null
        foreach ($f in 'check.jsonl', 'totk.log', 'audit.jsonl') {
            $src = Join-Path $g[1] $f
            # (only this run's: a pair stopped before its games started, a clash, left the last run's logs there)
            if ((Test-Path $src) -and (Get-Item $src).LastWriteTime -ge $t0) { Copy-Item $src (Join-Path $Records $g[0]) } else { "$($g[0]) $($f): not written by this run, not kept" }
        }
    }
} finally {
    & powershell -NoProfile -ExecutionPolicy Bypass -File C:\Dev\totkCoop\build\gpu-slot.ps1 -Name $Name -Release | Out-Null
}
if ($Kind -eq 'star') {
    $more = if ($Wait -gt 1) { '--untouched', '--wait', ($Wait - 10) } else { @('--untouched') }
    & $Python tools\coop\star_check.py (Join-Path $Records 'A') (Join-Path $Records 'B') @more
    exit $LASTEXITCODE
}
