# The fort Talus test (docs/coop/PLAN.md, "A Link flung off the fort Talus at a take-over"): B runs the sleeping fort
# Talus at the Golem_Fort place (tools\coop\survey_places.ps1, E-5 -110 145 798), A's Link is put on its deck, takes it
# by its touch, and A's two pauses hand it to B and back, each take-over under A's standing Link
# (tools\coop\talus_a.txt, talus_b.txt). tools\coop\talus_check.py judges the logs and the mismatch checker's report;
# pictures of A every second from 38 to 95 s.
#   powershell -ExecutionPolicy Bypass -File tools\coop\talus_test.ps1 [-Warp off] [-Keep build\talus-x]
#     [-ADir build\v143 -BDir build\v143b -Port 41900 -Row 0 -Tag '']
# -Warp off: both games with TOTK_COOP_EN_TAKE_WARP=0 (the flip: the take-over's tracked bodies by velocity).
# The deck: the sleeping Talus's root at -108.73 140.60 802.02 and its lookout on the deck at -109.94 148.17 800.88
# (build\survey\Golem_Fort, SleepForward_A); A is put 2.5 m over that lookout's place, 1 m off it [guess: the deck's
# extent not read; the pictures and the touch line show where A landed].
param([string]$Warp = 'on', [string]$Keep = 'build\talus', [string]$ADir = 'build\v143', [string]$BDir = 'build\v143b',
      [int]$Port = 41900, [int]$Row = 0, [string]$Tag = '', [int]$Seconds = 130, [string]$Claim = 'net-sim', [switch]$BothSlots, [switch]$NoClaim)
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
$both = if ($Warp -eq 'off') { 'TOTK_COOP_EN_TAKE_WARP=0' } else { 'TOTK_COOP_EN_TAKE_WARP=1' }
# (A put near the Talus at 40 s, then on its deck at 41 s by the strike test's put, wherever the Talus has walked: at a
# fixed place over its sleeping deck, A missed it in build\talus-on8, B having woken it; the deck stands about 12 m over
# the Talus's origin awake, the lookouts at 154 m against its 140 m)
$envA = "$both;TOTK_COOP_TEST_TRAVEL=40,-108.9,150.7,800.9;TOTK_COOP_TEST_STRIKE=41,41.5,1000,0.5,Enemy_Golem_Fort_A,13"
# (B on open ground 19.9 m south of the sleeping Talus's root: a Link stood still there in build\survey\Golem_Fort's
# A record, check.jsonl world 112 to 115 s, at -108.54 140.29 782.08. At the survey's spot, 3.5 m from the root, the
# waking Talus lifted B's Link 8 m and set it down 16 m off within 5 s of its put: build\talus-on13, B's check.jsonl)
$envB = "$both;TOTK_COOP_TEST_TRAVEL=21,-108.5,140.3,782.1"
$keepAbs = Join-Path $root $Keep
New-Item -ItemType Directory -Force $keepAbs | Out-Null
foreach ($d in $ADir, $BDir) { Remove-Item (Join-Path $root "$d\logs\totk.log") -ErrorAction SilentlyContinue }
$rp = @('-ExecutionPolicy', 'Bypass', '-File', (Join-Path $PSScriptRoot 'run_pair.ps1'), '-Seconds', "$Seconds", '-Profile', 'build\profile-v143-camp',
        '-ScriptA', 'tools\coop\talus_a.txt', '-ScriptB', 'tools\coop\talus_b.txt', '-EnvA', $envA, '-EnvB', $envB, '-ADir', $ADir, '-BDir', $BDir,
        '-Port', "$Port", '-Row', "$Row", '-ShotsA', 'w38-95:1', '-ShotsDir', "$Keep\shots", '-ShotsSmall')
if ($Tag) { $rp += @('-Tag', $Tag) }
$rp += @('-RunId', $Keep, '-LedgerName', $Claim)
try { powershell @rp | Out-File -Encoding utf8 (Join-Path $keepAbs 'run.txt'); $rc = $LASTEXITCODE
} finally { if ($slot) { Release-Slot -Name $Claim } }
# (a guard of run_pair.ps1 stopped the run or kept it from starting, 10 to 15: void, already logged to the run ledger;
# nothing to judge)
if ($rc -ge 10 -and $rc -le 19) { Get-Content (Join-Path $keepAbs 'run.txt') | Where-Object { $_ -match '^GUARD: ' }; "VOID: fix its cause before it runs again"; exit $rc }
Copy-Item (Join-Path $root "$ADir\logs\totk.log") (Join-Path $keepAbs 'A.log')
Copy-Item (Join-Path $root "$BDir\logs\totk.log") (Join-Path $keepAbs 'B.log')
& (Join-Path $root '.venv\Scripts\python.exe') (Join-Path $PSScriptRoot 'talus_check.py') (Join-Path $keepAbs 'A.log') (Join-Path $keepAbs 'B.log') (Join-Path $keepAbs 'run.txt') |
    Out-File -Encoding utf8 (Join-Path $keepAbs 'check.txt')
# (check.py's verdict in run_pair.ps1's output, run.txt: this test's own check judges its feature, check.py every copy
# in the same run. Before, only the guards' codes were read from run_pair.ps1 and the verdict was check.txt's alone:
# build\gleeok-on3's gleeok_check.py said PASS while check.py there failed the Gleeok copy's stutter; research enemy R77 2)
$own = $LASTEXITCODE
. (Join-Path $PSScriptRoot 'pair_verdict.ps1')
$cv = Get-CheckVerdict @(Get-Content (Join-Path $keepAbs 'run.txt'))
@($cv.Line) + @($cv.Fails | ForEach-Object { "  $_" }) | Tee-Object -FilePath (Join-Path $keepAbs 'check.txt') -Append
if ($cv.Word -eq 'FAIL') { exit 1 }
exit $own
