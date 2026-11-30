# Two saves, each with Zonai devices of its own standing there, meet (PLAN.md F7; runtime\coop_ent_saved.c).
#   powershell -ExecutionPolicy Bypass -File tools\coop\saved_test.ps1 [-Case two|one|again] [-Records build\saved-two]
# The question, written before any run: game A has two fans, game B a fan at the place of A's first and a wheel of its own; the
# players meet there. Is it one set then, three devices in each game (the fan at one place once, A's other fan and B's wheel in both),
# and is none of either game's gone 40 s later?
#   two   game A on the early save, where it starts; game B on the 100% save, travelled there (its own save, its own story)
#   one   both on the early save: the devices alone differ
#   again both on the early save: they meet with nothing put out; game B leaves the session at 34 s of its world, each makes a thing of
#         its own at 44 s, 28 m from either Link (the object mirror takes a new thing within 20 m), and B joins again at 58 s. Are both
#         things in both games then? (The check of the look at a second meeting: without it neither is told.)
# The devices do not come out of a save: each game makes its own 14 s into its world, with no identity and told to nobody, and looks
# at 20 s what stood there, as when the players meet (TOTK_COOP_TEST_SAVED): no save holds a device put out (coop_ent_saved.c), so it is
# the case of players who each put things out alone and then meet.
# The place is the early save's start, -3595 318 -1804 (korok_test.ps1): the ground about it is not seen; a device that slides or
# falls off goes the same way in both games. VOID, not a FAIL: a game made fewer than it was asked, or B did not travel.
# Judged by saved_check.py (what each game's world has, never what the sync says of itself).
param([ValidateSet('two', 'one', 'again')][string]$Case = 'two', [string]$Records = "build\saved-$Case", [int]$Seconds = $(if ($Case -eq 'again') { 150 } else { 100 }),
      [string]$Name = 'saved-test', [string]$Profile = 'build\profile-v143', [string]$Python = '.venv\Scripts\python.exe')
$env:TOTK_AUDIO = 'none'
Set-Location (Split-Path -Parent (Split-Path -Parent $PSScriptRoot))
$slot = & powershell -NoProfile -ExecutionPolicy Bypass -File C:\Dev\totkCoop\build\gpu-slot.ps1 -Name $Name -TimeoutS 7200
"slot: $slot"
if ($LASTEXITCODE -ne 0) { 'no slot'; exit 3 }
$t0 = Get-Date
try {
    $fan = 'SpObj_WindGenerator_A_01'; $wheel = 'SpObj_FastWheel_A_01'
    $envA = "TOTK_COOP_TEST_SAVED=$fan,-3592,320,-1804/$fan,-3592,320,-1798"
    $envB = "TOTK_COOP_TEST_SAVED=$fan,-3592,320,-1804/$wheel,-3598,320,-1804"
    if ($Case -eq 'again') {
        $envA = "TOTK_COOP_TEST_SAVED=@44:$fan,-3567,322,-1804"
        $envB = "TOTK_COOP_TEST_SAVED=@44:$wheel,-3567,322,-1798;TOTK_COOP_TEST_LEAVE=34;TOTK_COOP_TEST_JOIN=58:127.0.0.1:41900"
    }
    if ($Case -eq 'two') { $envB += ';TOTK_COOP_TEST_TRAVEL=7,-3594,319,-1802' }
    $scriptB = if ($Case -eq 'two') { 'tools\coop\root_press_3rd.txt' } else { 'tools\coop\idle.txt' }
    & .\tools\coop\run_pair.ps1 -Seconds $Seconds -ScriptA tools\coop\idle.txt -ScriptB $scriptB -EnvA $envA -EnvB $envB -Profile $Profile -FpsFloor 45 -LedgerName $Name
    $rc = $LASTEXITCODE
    "pair exit: $rc"
    foreach ($g in @(@('A', 'build\v143\logs'), @('B', 'build\v143b\logs'))) {
        New-Item -ItemType Directory -Force (Join-Path $Records $g[0]) | Out-Null
        foreach ($f in 'check.jsonl', 'totk.log', 'audit.jsonl') {
            $src = Join-Path $g[1] $f
            Remove-Item (Join-Path (Join-Path $Records $g[0]) $f) -ErrorAction SilentlyContinue
            if ((Test-Path $src) -and (Get-Item $src).LastWriteTime -ge $t0) { Copy-Item $src (Join-Path $Records $g[0]) -Force } else { "$($g[0]) $($f): not written by this run" }
        }
    }
} finally {
    & powershell -NoProfile -ExecutionPolicy Bypass -File C:\Dev\totkCoop\build\gpu-slot.ps1 -Name $Name -Release | Out-Null
}
foreach ($g in 'A', 'B') { "=== $g"; Select-String -Path (Join-Path $Records "$g\totk.log") -Pattern 'coop: ent: saved|test: travel|coop: story: this Link|FATAL' | Select-Object -ExpandProperty Line }
if ($rc -ge 10 -and $rc -le 19) { "VOID (run_pair.ps1 exit $rc)"; exit $rc }
if ($Case -eq 'again' -and -not (Select-String -Quiet -Path (Join-Path $Records 'B\totk.log') -Pattern 'coop: test: join')) { 'VOID: game B did not join again'; exit 11 }
if ($Case -eq 'two' -and -not (Select-String -Quiet -Path (Join-Path $Records 'B\totk.log') -Pattern 'test: travel: this Link is there')) { 'VOID: game B did not travel'; exit 11 }
& $Python tools\coop\saved_check.py (Join-Path $Records 'A') (Join-Path $Records 'B') --want $(if ($Case -eq 'again') { 2 } else { 3 })
$k = $LASTEXITCODE
"saved_test ($Case): $(@{ 0 = 'PASS'; 1 = 'FAIL'; 2 = 'VOID' }[$k])"
exit $k
