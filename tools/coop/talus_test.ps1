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
      [int]$Port = 41900, [int]$Row = 0, [string]$Tag = '', [int]$Seconds = 130)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
Set-Location $root
$both = if ($Warp -eq 'off') { 'TOTK_COOP_EN_TAKE_WARP=0' } else { 'TOTK_COOP_EN_TAKE_WARP=1' }
$envA = "$both;TOTK_COOP_TEST_TRAVEL=40,-108.9,150.7,800.9"
$envB = "$both;TOTK_COOP_TEST_TRAVEL=21,-111.7,145.3,800.4"
$keepAbs = Join-Path $root $Keep
New-Item -ItemType Directory -Force $keepAbs | Out-Null
foreach ($d in $ADir, $BDir) { Remove-Item (Join-Path $root "$d\logs\totk.log") -ErrorAction SilentlyContinue }
$rp = @('-ExecutionPolicy', 'Bypass', '-File', (Join-Path $PSScriptRoot 'run_pair.ps1'), '-Seconds', "$Seconds", '-Profile', 'build\profile-v143-camp',
        '-ScriptA', 'tools\coop\talus_a.txt', '-ScriptB', 'tools\coop\talus_b.txt', '-EnvA', $envA, '-EnvB', $envB, '-ADir', $ADir, '-BDir', $BDir,
        '-Port', "$Port", '-Row', "$Row", '-ShotsA', 'w38-95:1', '-ShotsDir', "$Keep\shots", '-ShotsSmall')
if ($Tag) { $rp += @('-Tag', $Tag) }
powershell @rp | Out-File -Encoding utf8 (Join-Path $keepAbs 'run.txt')
Copy-Item (Join-Path $root "$ADir\logs\totk.log") (Join-Path $keepAbs 'A.log')
Copy-Item (Join-Path $root "$BDir\logs\totk.log") (Join-Path $keepAbs 'B.log')
& (Join-Path $root '.venv\Scripts\python.exe') (Join-Path $PSScriptRoot 'talus_check.py') (Join-Path $keepAbs 'A.log') (Join-Path $keepAbs 'B.log') (Join-Path $keepAbs 'run.txt') |
    Out-File -Encoding utf8 (Join-Path $keepAbs 'check.txt')
