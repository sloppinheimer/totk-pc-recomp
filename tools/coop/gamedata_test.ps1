# A lightroot with both players there, and a save that gets only what its own player did or was there for.
#   powershell -ExecutionPolicy Bypass -File tools\coop\gamedata_test.ps1 -Case still|both|far|done [-Records build\root-<case>]
# The questions, written before any run:
#   still  nobody does anything: which entries of the game data change by themselves? (the control the other cases are read with)
#   both   game A lights CheckPoint086 (the Depths, -4389.6 -598.2 -3713.8) with game B's Link 8 m off: does B's own event play
#          ("coop: root: ... its own event is asked here", then "the event of ... begins here"), and is the root lit in both?
#   far    the same with B's Link 60 m off: does B get nothing ("not there, nothing here"), its root dark?
#   done   the same as "both", B on the 100% save (every root lit): does B get nothing, and does nothing of either save go to
#          the other's? (two saves that differ in nearly everything)
# Both games play copies of build\profile-v143 (its first save, in the Continue list, has no root lit; the third is the 100%
# save). The judge: tools\coop\gamedata_check.py on both games' logs\gamedata-*.bin, with the still run's as the control.
# VOID, not a FAIL, when A lit nothing (no "this player lights" line): the travel or the press missed (the place in front of
# the root is worked out from its event actor's, not seen).
param([ValidateSet('still', 'both', 'far', 'done')][string]$Case = 'still', [string]$Records = "build\root-$Case", [string]$Still = 'build\root-still', [int]$Seconds = 110,
      [string]$Name = 'gamedata-test', [string]$Profile = 'build\profile-v143', [string]$Python = '.venv\Scripts\python.exe')
$env:TOTK_AUDIO = 'none'
Set-Location (Split-Path -Parent (Split-Path -Parent $PSScriptRoot))
$slot = & powershell -NoProfile -ExecutionPolicy Bypass -File C:\Dev\totkCoop\build\gpu-slot.ps1 -Name $Name -TimeoutS 7200
"slot: $slot"
if ($LASTEXITCODE -ne 0) { 'no slot'; exit 3 }
try {
    $b = @{ still = '-4396.0,-596.5,-3706.0'; both = '-4396.0,-596.5,-3706.0'; far = '-4420.0,-590.0,-3662.0'; done = '-4396.0,-596.5,-3706.0' }[$Case]
    $envA = "TOTK_COOP_TEST_GAMEDATA=1;TOTK_COOP_TEST_TRAVEL=15,-4390.7,-596.5,-3711.9"
    $envB = "TOTK_COOP_TEST_GAMEDATA=1;TOTK_COOP_TEST_TRAVEL=15,$b"
    $scriptA = if ($Case -eq 'still') { 'tools\coop\idle.txt' } else { 'tools\coop\root_press.txt' }
    # (B presses too: the travel plays the cutscene Dm_SY_0035 on this profile; B stands too far off to press the root)
    $scriptB = if ($Case -eq 'done') { 'tools\coop\idle_3rd.txt' } else { $scriptA }
    Remove-Item 'build\v143\logs\gamedata-*.bin', 'build\v143b\logs\gamedata-*.bin' -ErrorAction SilentlyContinue
    & .\tools\coop\run_pair.ps1 -Seconds $Seconds -ScriptA $scriptA -ScriptB $scriptB -EnvA $envA -EnvB $envB -Profile $Profile -FpsFloor 45 -LedgerName $Name
    $rc = $LASTEXITCODE
    "pair exit: $rc"
    foreach ($g in @(@('A', 'build\v143\logs'), @('B', 'build\v143b\logs'))) {
        New-Item -ItemType Directory -Force (Join-Path $Records $g[0]) | Out-Null
        foreach ($f in 'check.jsonl', 'totk.log', 'audit.jsonl', 'gamedata-first.bin', 'gamedata-last.bin') { if (Test-Path (Join-Path $g[1] $f)) { Copy-Item (Join-Path $g[1] $f) (Join-Path $Records $g[0]) -Force } }
    }
} finally {
    & powershell -NoProfile -ExecutionPolicy Bypass -File C:\Dev\totkCoop\build\gpu-slot.ps1 -Name $Name -Release | Out-Null
}
foreach ($g in 'A', 'B') { "=== $g"; Select-String -Path (Join-Path $Records "$g\totk.log") -Pattern 'coop: root:|coop: gamedata|coop: story: this Link|FATAL' | Select-Object -ExpandProperty Line }
if ($rc -ge 10 -and $rc -le 19) { "VOID (run_pair.ps1 exit $rc)"; exit $rc }
if ($Case -eq 'still') { 'the control is kept; nothing is judged'; exit 0 }
if (-not (Select-String -Quiet -Path (Join-Path $Records 'A\totk.log') -Pattern 'coop: root: this player lights')) { 'VOID: game A lit nothing'; exit 11 }
$who = if ($Case -eq 'both') { 'AB' } else { 'A' }
& $Python tools\coop\gamedata_check.py (Join-Path $Records 'A') (Join-Path $Records 'B') --lit "CheckPoint086=$who" --still (Join-Path $Still 'A') (Join-Path $Still 'B')
exit $LASTEXITCODE
