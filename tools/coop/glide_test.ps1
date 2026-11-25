# The glide test (docs/coop/PLAN.md, "The stand-in's glide stutter"): game A's Link is put 60 m over open ground and
# glides straight down (tools\coop\glide_a.txt) while game B's Link stands below and watches its stand-in
# (glide_b.txt). tools\coop\glide_check.py judges B's stand-in from both logs; pictures of B every second of the glide.
#   powershell -ExecutionPolicy Bypass -File tools\coop\glide_test.ps1 [-FrameClock off] [-Keep build\glide-x]
#     [-ADir build\v143 -BDir build\v143b -Port 41900 -Row 0 -Tag '']
# -FrameClock off: both games with TOTK_COOP_PUPPET_FRAME_CLOCK=0 (the world clock, as before the fix); the check then
# asks for the stutter instead (glide_check.py --expect-stutter).
# The place: the Chuchu_Ice place (tools\coop\survey_places.ps1, D-7 -1330 250 2010), open ground; A is put 20 m north
# of B and 200 m up: at 60 m up (the first runs) the glide met rising ground 46 m west after 1.7 s [seen]. B's clock runs some 3 to
# 6 s behind A's, so A goes up at its 34 s, after B's put at its 21 s. The two Chuchus there may go for B; what B shows
# of A's stand-in is measured all the same.
param([string]$FrameClock = 'on', [string]$Keep = 'build\glide', [string]$ADir = 'build\v143', [string]$BDir = 'build\v143b',
      [int]$Port = 41900, [int]$Row = 0, [string]$Tag = '', [int]$Seconds = 100, [string]$Claim = 'net-sim', [switch]$BothSlots, [switch]$NoClaim,
      [string]$FallGuard = 'B')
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
$both = if ($FrameClock -eq 'off') { 'TOTK_COOP_PUPPET_FRAME_CLOCK=0' } else { 'TOTK_COOP_PUPPET_FRAME_CLOCK=1' }
$envA = "$both;TOTK_COOP_TEST_TRAVEL=34,-1330.3,451.5,2034.4"
$envB = "$both;TOTK_COOP_TEST_TRAVEL=21,-1326.3,251.5,2013.4"
$keepAbs = Join-Path $root $Keep
New-Item -ItemType Directory -Force $keepAbs | Out-Null
foreach ($d in $ADir, $BDir) { Remove-Item (Join-Path $root "$d\logs\totk.log") -ErrorAction SilentlyContinue }
$rp = @('-ExecutionPolicy', 'Bypass', '-File', (Join-Path $PSScriptRoot 'run_pair.ps1'), '-Seconds', "$Seconds", '-Profile', 'build\profile-v143-camp',
        '-ScriptA', 'tools\coop\glide_a.txt', '-ScriptB', 'tools\coop\glide_b.txt', '-EnvA', $envA, '-EnvB', $envB, '-ADir', $ADir, '-BDir', $BDir,
        '-Port', "$Port", '-Row', "$Row", '-ShotsB', 'w36-52:1', '-ShotsDir', "$Keep\shots", '-ShotsSmall', '-RunId', $Keep, '-FallGuard', $FallGuard)
if ($Tag) { $rp += @('-Tag', $Tag) }
# (-FallGuard B: run_pair.ps1's fall guard for B's Link alone, A's glides down from 200 m on purpose)
try { powershell @rp | Out-File (Join-Path $keepAbs 'run.txt'); $rc = $LASTEXITCODE
} finally { if ($slot) { Release-Slot -Name $Claim } }
# (a guard of run_pair.ps1 stopped the run, 10 to 19: void, already logged to the run ledger; nothing to judge)
if ($rc -ge 10 -and $rc -le 19) { Get-Content (Join-Path $keepAbs 'run.txt') | Where-Object { $_ -match '^GUARD: ' }; "VOID: run it again"; exit $rc }
Copy-Item (Join-Path $root "$ADir\logs\totk.log") (Join-Path $keepAbs 'A.log')
Copy-Item (Join-Path $root "$BDir\logs\totk.log") (Join-Path $keepAbs 'B.log')
$ck = @((Join-Path $keepAbs 'A.log'), (Join-Path $keepAbs 'B.log'))
if ($FrameClock -eq 'off') { $ck += '--expect-stutter' }
& (Join-Path $root '.venv\Scripts\python.exe') (Join-Path $PSScriptRoot 'glide_check.py') @ck | Tee-Object (Join-Path $keepAbs 'check.txt')
# (check.py's verdict in run_pair.ps1's output, run.txt: this test's own check judges its feature, check.py every copy
# in the same run. Before, only the guards' codes were read from run_pair.ps1 and the verdict was check.txt's alone:
# build\gleeok-on3's gleeok_check.py said PASS while check.py there failed the Gleeok copy's stutter; research enemy R77 2)
$own = $LASTEXITCODE
. (Join-Path $PSScriptRoot 'pair_verdict.ps1')
$cv = Get-CheckVerdict @(Get-Content (Join-Path $keepAbs 'run.txt'))
@($cv.Line) + @($cv.Fails | ForEach-Object { "  $_" }) | Tee-Object -FilePath (Join-Path $keepAbs 'check.txt') -Append
if ($cv.Word -eq 'FAIL') { exit 1 }
exit $own
