# A held item's burn shown on its stand-in (coop_elem.c links_phase0, history/PLAN.md "Survey 11's stand-in gear"): two games on
# the camp save stand at its start spot (tools\coop\idle.txt), each Link with its wooden Weapon_Shield_004. At 30 s of
# its world game A asks its own Link's shield to burn (TOTK_COOP_ELEM_TEST_HELD=30,2,ignite, the game's own ignite
# request on the shield's chemical component). It passes when:
#   - A's shield burns: "this Link's shield Weapon_Shield_... (held) element N: normal -> burning";
#   - B's stand-in of player 1 burns its shield too, within 1 s of A's: "player 1's stand-in's shield ... -> burning";
#   - the shield leaves A's gear ("my gear slot 8 is now -") and the stand-in's in B ("owner's gear slot 8 is -", or its
#     own "-> burnt out");
#   - B's stand-in is not given the shield again ("made again"; "not made again, it burned" is the hold-off and is fine),
#     and neither game logs a FATAL.
# The test request's line says the item's elements and their flags: a shield that does not burn shows there whether it
# has a burnable element among the first two (the ones stated) and whether the request was taken.
#   powershell -ExecutionPolicy Bypass -File tools\coop\held_burn_run.ps1 [-Seconds 75] [-Kind 2] [-At 30]
# Not run yet (written 2026-11-20 with the change it tests). In a play: stand by a campfire or a burning Bokoblin's
# fire with a wooden shield on your back until it burns; the other player watches your stand-in's shield burn and go.
param([int]$Seconds = 75, [int]$Kind = 2, [int]$At = 30)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
Set-Location $root
$slot = @(0, 7, 8)[$Kind]
$what = @('weapon', 'bow', 'shield')[$Kind]
$stop = "A:my gear slot $slot is now -||B:owner's gear slot $slot is -"
. (Join-Path $PSScriptRoot 'slot_claim.ps1')
try { $gslot = Claim-Slot -Name 'held-burn' -TimeoutS 7200 } catch { "no slot: $_"; exit 3 }
$sp = Slot-PairArgs $gslot   # (its folders, port and row: run_pair.ps1's own defaults are slot 1's)
try {
    & (Join-Path $PSScriptRoot 'run_pair.ps1') -Seconds $Seconds -Profile 'build\profile-v143-camp' `
        -ScriptA 'tools\coop\idle.txt' -ScriptB 'tools\coop\idle.txt' -EnvA "TOTK_COOP_ELEM_TEST_HELD=$At,$Kind,ignite" `
        -StopWhen $stop @sp | ForEach-Object { "$_" } | Set-Content 'build\held_burn_run.txt'
    $rc = $LASTEXITCODE
} finally { Release-Slot -Name 'held-burn' }
$logs = @{ A = (Join-Path $gslot.ADIR 'logs\totk.log'); B = (Join-Path $gslot.BDIR 'logs\totk.log') }
function Lines($g, $p) { @(Select-String -Path $logs[$g] -Pattern $p -ErrorAction SilentlyContinue) }
function Ms($line) { if ($line -and $line.Line -match 'at (\d+) ms') { [int64]$Matches[1] } else { $null } }
$ok = $true
"held burn run: game A's Link's $what asked to burn at $At s"
$asked = Lines 'A' "elem: test: this game's Link's held \S+ \(kind $Kind\) asked to ignite"
"  A asked: $($asked.Count)"; if (-not $asked) { $ok = $false; "  FAIL the test request was not made (no $what held, or the world did not reach $At s)" }
$aBurn = Lines 'A' "elem: this Link's $what \S+ \(held\) element \d+: \S+ -> burning" | Select-Object -First 1
$bBurn = Lines 'B' "elem: player \d+'s stand-in's $what \S+ \(held\) element \d+: \S+ -> burning" | Select-Object -First 1
"  A's $what burns: $(if ($aBurn) { $aBurn.Line.Trim() } else { 'no' })"
"  B's stand-in's $what burns: $(if ($bBurn) { $bBurn.Line.Trim() } else { 'no' })"
if (-not $aBurn) { $ok = $false; "  FAIL A's $what did not burn" }
if (-not $bBurn) { $ok = $false; "  FAIL B's stand-in's $what did not burn" }
if ($aBurn -and $bBurn) {
    $d = (Ms $bBurn) - (Ms $aBurn)
    "  B's burn $d ms after A's (both games on this PC's clock)"
    if ([math]::Abs($d) -gt 1000) { $ok = $false; "  FAIL the two burns are more than 1 s apart" }
}
$aGone = Lines 'A' "coop: my gear slot $slot is now -" | Select-Object -First 1
$bGone = @(Lines 'B' "owner's gear slot $slot is -") + @(Lines 'B' "elem: player \d+'s stand-in's $what \S+ \(held\) element \d+: \S+ -> burnt out")
"  A's $what gone: $(if ($aGone) { 'yes' } else { 'no' }); B's stand-in's gone: $(if ($bGone) { 'yes' } else { 'no' })"
if (-not $aGone) { $ok = $false; "  FAIL A's $what did not leave its gear in $Seconds s" }
if (-not $bGone) { $ok = $false; "  FAIL B's stand-in kept its $what" }
$held = Lines 'B' "stand-in: slot \d+: gear slot $slot holds nothing, its owner \S+: not made again, it burned"
"  B held off giving it again while it burned: $($held.Count)"
$again = Lines 'B' "stand-in: slot \d+: gear slot $slot holds nothing, its owner \S+: made again"
if ($again) { $ok = $false; "  FAIL B gave its stand-in the $what again ($($again.Count)): its owner's gear had not said it went" }
$fatal = @(Lines 'A' 'FATAL') + @(Lines 'B' 'FATAL')
if ($fatal) { $ok = $false; "  FAIL FATAL: $($fatal[0].Line.Trim())" }
# (check.py's verdict, from run_pair.ps1's output: every copy in the run, beside this test's own lines; before, the
# output went to Out-Null and a run check.py failed passed here; research enemy R77 2)
. (Join-Path $PSScriptRoot 'pair_verdict.ps1')
$cv = Get-CheckVerdict @(Get-Content 'build\held_burn_run.txt')
"  $($cv.Line)"; $cv.Fails | ForEach-Object { "    $_" }
if ($rc -ge 10 -and $rc -le 19) { "VOID (run_pair.ps1 exit $rc)"; exit $rc }
if ($cv.Word -eq 'FAIL') { $ok = $false }
if ($ok) { 'PASS'; exit 0 } else { 'FAIL'; exit 1 }
