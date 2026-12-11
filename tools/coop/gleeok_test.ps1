# The King Gleeok test (docs/coop/history/PLAN.md, "A fight's owner held steady"): both Links at the Drake_Mix place (Depths F-1,
# tools\coop\survey_places.ps1) strike the King Gleeok for five minutes, each game pausing twice (tools\coop\gleeok_a.txt,
# gleeok_b.txt). tools\coop\gleeok_check.py judges the changes of owner, the offers' attack state and the blows.
#   powershell -ExecutionPolicy Bypass -File tools\coop\gleeok_test.ps1 [-Keep build\gleeok-x]
#     [-ADir build\v143 -BDir build\v143b -Port 41900 -Row 0 -Tag '']
param([string]$Keep = 'build\gleeok', [string]$ADir = 'build\v143', [string]$BDir = 'build\v143b',
      [int]$Port = 41900, [int]$Row = 0, [string]$Tag = '', [int]$Seconds = 400, [string]$Claim = 'net-sim', [switch]$BothSlots, [switch]$NoClaim)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
Set-Location $root
# (a GPU slot first, always: tools\coop\slot_claim.ps1; -NoClaim only with a slot this session already holds, its
# -ADir -BDir -Port -Row -Tag given)
. (Join-Path $PSScriptRoot 'slot_claim.ps1')
$slot = $null
if (-not $NoClaim) {
    $slot = Claim-Slot -Name $Claim -Both:$BothSlots
    $ADir = $slot.ADIR; $BDir = $slot.BDIR; $Port = [int]$slot.PORT; $Row = [int]$slot.ROW; $Tag = $slot.TAG
}
trap { if ($slot) { Release-Slot -Name $Claim }; break }   # (any error after the claim frees the slot)
# (the aim: TOTK_COOP_TEST_AIM turns each Link's camera onto the Gleeok while the script draws the bow, so the arrows
# fly at it; a sword strike never reached it, 50 m up: build\gleeok-on, gleeok-on2)
$envA = "TOTK_COOP_TEST_TRAVEL=26,348.5,-514.4,-3122.1;TOTK_COOP_TEST_AIM=64,366,Enemy_Drake_Mix,90,0"
$envB = "TOTK_COOP_TEST_TRAVEL=21,348.5,-514.4,-3119.6;TOTK_COOP_TEST_AIM=60,362,Enemy_Drake_Mix,90,0"
$keepAbs = Join-Path $root $Keep
New-Item -ItemType Directory -Force $keepAbs | Out-Null
foreach ($d in $ADir, $BDir) { Remove-Item (Join-Path $root "$d\logs\totk.log") -ErrorAction SilentlyContinue }
$rp = @('-ExecutionPolicy', 'Bypass', '-File', (Join-Path $PSScriptRoot 'run_pair.ps1'), '-Seconds', "$Seconds", '-Profile', 'build\profile-v143-camp',
        '-ScriptA', 'tools\coop\gleeok_a.txt', '-ScriptB', 'tools\coop\gleeok_b.txt', '-EnvA', $envA, '-EnvB', $envB, '-ADir', $ADir, '-BDir', $BDir,
        '-Port', "$Port", '-Row', "$Row", '-ShotsA', 'w60-370:5', '-ShotsB', 'w60-370:5', '-ShotsDir', "$Keep\shots", '-ShotsSmall')
if ($Tag) { $rp += @('-Tag', $Tag) }
$rp += @('-RunId', $Keep, '-LedgerName', $Claim)
try { powershell @rp | Out-File -Encoding utf8 (Join-Path $keepAbs 'run.txt'); $rc = $LASTEXITCODE
} finally { if ($slot) { Release-Slot -Name $Claim } }
# (a guard of run_pair.ps1 stopped the run or kept it from starting, 10 to 15: void, already logged to the run ledger;
# nothing to judge)
if ($rc -ge 10 -and $rc -le 19) { Get-Content (Join-Path $keepAbs 'run.txt') | Where-Object { $_ -match '^GUARD: ' }; "VOID: fix its cause before it runs again"; exit $rc }
Copy-Item (Join-Path $root "$ADir\logs\totk.log") (Join-Path $keepAbs 'A.log')
Copy-Item (Join-Path $root "$BDir\logs\totk.log") (Join-Path $keepAbs 'B.log')
& (Join-Path $root '.venv\Scripts\python.exe') (Join-Path $PSScriptRoot 'gleeok_check.py') (Join-Path $keepAbs 'A.log') (Join-Path $keepAbs 'B.log') |
    Out-File -Encoding utf8 (Join-Path $keepAbs 'check.txt')
# (check.py's verdict in run_pair.ps1's output, run.txt: this test's own check judges its feature, check.py every copy
# in the same run. Before, only the guards' codes were read from run_pair.ps1 and the verdict was check.txt's alone:
# build\gleeok-on3's gleeok_check.py said PASS while check.py there failed the Gleeok copy's stutter; research enemy R77 2)
$own = $LASTEXITCODE
. (Join-Path $PSScriptRoot 'pair_verdict.ps1')
$cv = Get-CheckVerdict @(Get-Content (Join-Path $keepAbs 'run.txt'))
$v = @($cv.Line) + @($cv.Fails | ForEach-Object { "  $_" }); $v; $v | Out-File -Encoding utf8 -Append (Join-Path $keepAbs 'check.txt')   # (Tee-Object -Append writes UTF-16 in Windows PowerShell)
if ($cv.Word -eq 'FAIL') { exit 1 }
exit $own
