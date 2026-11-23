# The copy's Sequential kept to its owner's (docs/coop/PLAN.md, the Chuchu section's item 8): the survey's Chuchu_Ice
# place (tools\coop\survey_places.ps1, D-7 -1330 250 2010, two Ice Juniors), the action layer on for the Chuchus
# (TOTK_COOP_EN_ACT_FAMILY=Enemy_Chuchu, as items 4 to 7 ran), the same build four times: TOTK_COOP_EN_SEQ off, then on,
# each on this PC's link (0,0,0) and on a 200 ms round trip (TOTK_COOP_TEST_NET=100,20,1). Records in
# <Keep>\<case>\Chuchu_Ice (survey.ps1's), one slot claimed for all four and released after.
#   powershell -ExecutionPolicy Bypass -File tools\coop\chu_seq_test.ps1 [-Keep build\chu-seq] [-Cases off0,on0,offnet,onnet]
# A case a guard of run_pair.ps1 stops (fps, fall, place, crash, clash) ends the series: its cause comes first.
param([string]$Keep = 'build\chu-seq', [string]$Cases = 'off0,on0,offnet,onnet', [string]$Claim = 'net-sim')
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
Set-Location $root
. (Join-Path $PSScriptRoot 'slot_claim.ps1')
$all = @{
    off0 = 'TOTK_COOP_EN_SEQ=0'; on0 = 'TOTK_COOP_EN_SEQ=1'
    offnet = 'TOTK_COOP_EN_SEQ=0;TOTK_COOP_TEST_NET=100,20,1'; onnet = 'TOTK_COOP_EN_SEQ=1;TOTK_COOP_TEST_NET=100,20,1'
}
$slot = Claim-Slot -Name $Claim
trap { if ($slot) { Release-Slot -Name $Claim }; break }
if ($slot.SLOT -ne '1') { throw "survey.ps1 runs its single pair in slot 1's folders; given slot $($slot.SLOT)" }
$env:COOP_RUN_BY = $Claim
try {
    foreach ($c in ($Cases -split ',')) {
        if (-not $all.ContainsKey($c)) { throw "no case $c" }
        "== $c ($($all[$c])) $(Get-Date -Format HH:mm)"
        $out = @(& powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot 'survey.ps1') -Families Chuchu_Ice -Records "$Keep\$c" `
                 -ExtraEnv "TOTK_COOP_EN_ACT_FAMILY=Enemy_Chuchu;$($all[$c])")
        $rc = $LASTEXITCODE
        $out | Where-Object { $_ -match '^  Chuchu_Ice \||^GUARD|VOID' }
        if ($rc -ge 10 -and $rc -le 15) { "the series stops at $c (guard exit $rc)"; break }
    }
} finally { if ($slot) { Release-Slot -Name $Claim } }
