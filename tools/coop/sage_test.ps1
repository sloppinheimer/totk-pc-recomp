# The other player's Sages (docs/coop/sages.md "Read again"): a run with one step by hand, for a Sage comes out only by the
# pouch (TOTK_COOP_TEST_SAGE makes the vow and no avatar):
#   powershell -ExecutionPolicy Bypass -File tools\coop\sage_test.ps1 [-Records build\sage1] [-Seconds 480] [-Profile build\profile-v143-sage]
# The question: with game 1's Sage out, is it in game 2's window, beside game 1's stand-in, with no A prompt on it, for 5
# minutes without a crash?
# Both games load the third save by themselves and stand side by side. BY HAND, within the first minute, in game 1 alone (its
# window in front, the gamepad's game): the pouch, Key Items, a Sage's vow, A. Then stand with game 2's Link within 5 m of it.
# What the log must show besides (it is printed): "record not found 0", "copies found in a follower slot 0", and how many
# "offers taken back". Judged by sage_check.py; it answers 2 (not judged) when no Sage came out.
param([string]$Records = 'build\sage1', [int]$Seconds = 480, [string]$Profile = 'build\profile-v143-sage', [string]$Python = '.venv\Scripts\python.exe')
Set-Location (Split-Path -Parent (Split-Path -Parent $PSScriptRoot))
# (a profile of its own, copied once from build\profile-v143: play_two.ps1 then plays copies of it kept apart from the tester's
# play copies, so nothing the run saves, or the game's own autosave, reaches them)
if (-not (Test-Path $Profile)) { & robocopy build\profile-v143 $Profile /E /NFL /NDL /NJH /NJS | Out-Null }
if (-not (Test-Path $Profile)) { "VOID: no $Profile"; exit 11 }
$t0 = Get-Date
$set = 'TOTK_COOP_DEBUG=1;TOTK_COOP_TEST_SAGE_LOG=1'
& powershell -NoProfile -ExecutionPolicy Bypass -File tools\coop\play_two.ps1 -TwoPads -Profile $Profile -Seconds $Seconds -Script1 tools\coop\idle_3rd.txt -Script2 tools\coop\idle_3rd.txt -Env1 $set -Env2 $set
foreach ($g in @(@('A', 'build\v143\logs'), @('B', 'build\v143b\logs'))) {
    New-Item -ItemType Directory -Force (Join-Path $Records $g[0]) | Out-Null
    foreach ($f in 'check.jsonl', 'totk.log', 'audit.jsonl') {
        $src = Join-Path $g[1] $f
        if ((Test-Path $src) -and (Get-Item $src).LastWriteTime -ge $t0) { Copy-Item $src (Join-Path $Records $g[0]) -Force } else { "$($g[0]) $($f): not written by this run, not kept" }
    }
    "=== $($g[0])"
    $log = Join-Path $Records "$($g[0])\totk.log"
    if (Test-Path $log) { Select-String -Path $log -Pattern 'coop: sage:|FATAL' | Select-Object -Last 12 -ExpandProperty Line }
}
& $Python tools\coop\sage_check.py (Join-Path $Records 'A') (Join-Path $Records 'B')
exit $LASTEXITCODE
