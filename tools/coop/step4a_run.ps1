# PLAN step 4a's Done run: two games on the camp save play tools\coop\step4a_a.txt (game A, the host) and step4a_b.txt
# (game B) through run_pair.ps1, which do each of step 4a's cases once: an Earthwake from each player, a knock-down
# and then a pause in the game that runs the enemies, an electric arrow in the rain (the shock dome), and the host far
# away and back. Each case passes on the lines its games must log; the run passes when every case did, no game hit a
# FATAL, and the sync audit and the mismatch checker find nothing. A case whose line is missing was not done (the
# scripts' unverified steps, in their headers): the run is then not a pass, whatever the reports say.
#   powershell -ExecutionPolicy Bypass -File tools\coop\step4a_run.ps1 [-Broken] [-AllFamilies] [-Seconds 190] [-BDir build\v143b]
#   The action layer at its default (PLAN step 5): on for the camp's three Bokoblin names only. The run checks that the
#   layer told actions of those and of no other enemy.
#   -AllFamilies: the layer on for every enemy with every verb (TOTK_COOP_EN_ACT=1, TOTK_COOP_EN_ACT_VERBS=all), as the
#    step 4 and 4a runs had it.
#   -Broken: items 3 and 4 switched off in both games (TOTK_COOP_EARTHWAKE=0: the stand-in shows no Earthwake;
#    TOTK_COOP_TEST_DOME_SENT=1: the shock dome sent and copied as before item 3), item 5's other half. It passes when
#    the sync audit reports both: attack-effect-missing for a PlayerAttackGrave, long-lived-effect for the dome.
# Last (PLAN step 5 item 9), both Links are put before the camp lookout p50c9d02e88bf9988 (TOTK_COOP_TEST_PUT), A at its
# 155 s and B at its 152 s, 20 and 22 m in front of it, so that it discovers them and sounds its horn: Discover, Drawn,
# UseTool, Sheathed, every action line of it logged in both games (TOTK_COOP_EN_LOG_KEY).
# About 3.7 minutes a run: 170 world seconds, the games' start (about 33 s to the world) and B's 3 s after A. The logs,
# audits and the checker's report are kept in build\step4a\fixed or build\step4a\broken.
param([switch]$Broken, [switch]$AllFamilies, [int]$Seconds = 215, [string]$BDir = "build\v143b")
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
Set-Location $root
$py = Join-Path $root '.venv\Scripts\python.exe'
# ($bPath, not $bDir: PowerShell names ignore case, and $bDir would overwrite the -BDir handed to run_pair.ps1)
$aDir = Join-Path $root 'build\v143'; $bPath = Join-Path $root $BDir
$logs = @{ A = (Join-Path $aDir 'logs\totk.log'); B = (Join-Path $bPath 'logs\totk.log') }
$mode = if ($Broken) { 'broken' } else { 'fixed' }

# The element sync as in the first play. The action layer at its default since PLAN step 5 (on for three Bokoblin
# names); -AllFamilies as the camp plays of step 4 were started (on for every enemy, every verb).
$both = 'TOTK_COOP_ELEM=1'
if ($AllFamilies) { $both += ';TOTK_COOP_EN_ACT=1;TOTK_COOP_EN_ACT_VERBS=all' }
if ($Broken) { $both += ';TOTK_COOP_EARTHWAKE=0;TOTK_COOP_TEST_DOME_SENT=1' }
# (the lookout's every action line, past the told line's cap of 80; and the two puts before it. The spots are where the
# second camp play's guest ran past it, 20.5 and 22 m in front of it, 1 and 33 degrees off its facing, on the ground as
# that record has it (y 128.9 and 129.2, put 0.7 m above); that lookout drew its horn then with the guest some 40 m
# off and 67 degrees aside: build\play6. Its place and facing, -89.0 134.1 502.4 facing +x, have not moved in any
# camp record. A's put comes 10 s after its travel back (145 s), when the camp is loaded again; the camp is calm by
# then in the run on 16a6b0b6, its enemies eating and looking up)
$lookout = '50c9d02e88bf9988'
$both += ";TOTK_COOP_EN_LOG_KEY=$lookout"
$envA = "$both;TOTK_COOP_TEST_TRAVEL=125;TOTK_COOP_TEST_TRAVEL_BACK=145;TOTK_COOP_TEST_PUT=155,-69.0,129.6,497.7"   # (step4a_a.txt's 125 s, 145 s and 155 s)
$envB = "$both;TOTK_COOP_TEST_PUT=152,-73.1,129.9,486.7"   # (step4a_b.txt's 152 s)
foreach ($d in $aDir, $bPath) { Remove-Item (Join-Path $d 'logs\totk.log'), (Join-Path $d 'logs\audit.jsonl') -ErrorAction SilentlyContinue }
# Pictures, 480x270, in build\step4a\<mode>\shots\A and \B, named w<world ms>.png (runtime/boot.c series_shot): one a
# world second from 5 s to 160 s in each game, and five or four a second about each case the other game's camera must
# frame (step4a_a.txt, step4a_b.txt): A watching B's Earthwake, B watching A's, A's camp Earthwake and its knock-down,
# and B's material strip and its arrows.
$shots = "build\step4a\$mode\shots"
Remove-Item -Recurse -Force (Join-Path $root $shots) -ErrorAction SilentlyContinue
powershell -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot 'run_pair.ps1') -Seconds $Seconds -Profile 'build\profile-v143-camp' `
    -ScriptA 'tools\coop\step4a_a.txt' -ScriptB 'tools\coop\step4a_b.txt' -EnvA $envA -EnvB $envB -BDir $BDir `
    -ShotsA 'w5-160:1,w13.5-19.5:0.2,w37-43:0.25' -ShotsB 'w5-160:1,w16-24:0.2,w104-114:0.25' -ShotsDir $shots -ShotsSmall | Out-Null

# What each case must log: A: / B: says whose log, a regex. With -Broken the Earthwake code logs nothing (it is off),
# and its case is the audit's to show (below).
$cases = @(
    @{n = "player 1's Earthwake on its stand-in"; fixed = @("A:earthwake: this Link's burst", "B:earthwake: slot \d+: its stand-in's grave shot")},
    @{n = "player 2's Earthwake on its stand-in"; fixed = @("B:earthwake: this Link's burst", "A:earthwake: slot \d+: its stand-in's grave shot")},
    @{n = "the Earthwake's glow set on each stand-in (the pictures say whether it shows)"; fixed = @("A:earthwake: slot \d+: XLink action 'DotonCharge' set on its stand-in .*effect user [0-9a-f]+ set", "B:earthwake: slot \d+: XLink action 'DotonCharge' set on its stand-in .*effect user [0-9a-f]+ set")},
    @{n = 'a pause while an enemy is knocked down: A offers its enemies as its world stands, B takes them'; want = @('A:this Link is paused', "A:offered \(this game's world stands\)", 'A:became a copy with .*ragdoll state 3$', 'A:was in its own ragdoll \(state 3\) when it became one: its recovery started and ended.*ragdoll state now 0', 'B:taken over by this game \(its owner offered it and this game runs it\)')},
    @{n = "a Farosh-horn arrow in the rain"; want = @('B:my arrow \d+ is fused with Item_Enemy_213')},
    @{n = 'the host far away and back'; want = @('A:test: travel: this Link put at', 'A:test: travel back: this Link put back at', "B:weather back to this game's forecast")}
)
$ok = $true
"step 4a run ($mode)"
foreach ($c in $cases) {
    $want = @($c.want) + $(if (-not $Broken) { @($c.fixed) } else { @() }) | Where-Object { $_ }
    if (-not $want) { "  -    $($c.n): judged by the audit below"; continue }
    $missing = @($want | Where-Object { -not ((Test-Path $logs[$_.Substring(0, 1)]) -and (Select-String -Path $logs[$_.Substring(0, 1)] -Pattern $_.Substring(2) -Quiet)) })
    if ($missing) { $ok = $false; "  MISSING $($c.n)"; $missing | ForEach-Object { "      no line $_" } } else { "  ok   $($c.n)" }
}
# (the shock dome: not certain in this script, step4a_b.txt. With none formed in B the dome case is not judged, and the
# run says so and ends with 2, not PASS. The dome case is the tester's replay's, PLAN 4a. -Broken judges the audit's
# long-lived-effect only for a dome within the 20 m TOTK_COOP_TEST_DOME_SENT sends: the fourth -Broken run's formed 68 m off)
$domes = @(if (Test-Path $logs.B) { Select-String -Path $logs.B -Pattern "effect: this game's ElectricWaterBall [0-9a-f]+ woke|I made ElectricWaterBall" })
$domed = $domes.Count -gt 0
$domeNear = @($domes | Where-Object { $_.Line -notmatch 'not sent: over 20 m' }).Count -gt 0
if ($domed) { "  ok   the shock dome formed in B$(if (-not $domeNear) { ' (over 20 m from B''s Link)' })" } else { "  NOT JUDGED the shock dome: none formed in B (its arrows' fields shocked no wet enemy B ran)" }
# (the travel must have held: the test puts the Link again while the game undoes it, coop_notices.c travel_keep)
$undone = Select-String -Path $logs.A -Pattern 'test: travel( back)?: this Link is still at .* given up' -ErrorAction SilentlyContinue | Select-Object -First 1
if ($undone) { $ok = $false; "  MISSING the host far away: $($undone.Line.Trim())" }
# (PLAN step 5 item 9: both Links put before the lookout, the put held, and then, in the game that runs the lookout,
# its alarm: Discover (51), Drawn (57), UseTool (60), Sheathed (58), in that order after that game's put. The told lines
# of the lookout are all logged (TOTK_COOP_EN_LOG_KEY). The draw and the put-away being made in the other game too is
# the checker's, below)
$alarm = $null
foreach ($g in 'A', 'B') {
    $put = Select-String -Path $logs[$g] -Pattern 'test: put: this Link put at' -ErrorAction SilentlyContinue | Select-Object -First 1
    $gone = Select-String -Path $logs[$g] -Pattern 'test: put: this Link is still at .* given up' -ErrorAction SilentlyContinue | Select-Object -First 1
    if (-not $put) { $ok = $false; "  MISSING the put before the lookout in ${g}: no 'test: put: this Link put at' line" }
    elseif ($gone) { $ok = $false; "  MISSING the put before the lookout in ${g}: $($gone.Line.Trim())" }
    if (-not $put -or $alarm) { continue }
    $verbs = @(Select-String -Path $logs[$g] -Pattern "$lookout \(run here\) asks slot 0 verb (\d+)[ ,]" | Where-Object { $_.LineNumber -gt $put.LineNumber } | ForEach-Object { [int]$_.Matches[0].Groups[1].Value })
    $want = @(51, 57, 60, 58); $k = 0
    foreach ($v in $verbs) { if ($k -lt 4 -and $v -eq $want[$k]) { $k++ } }
    if ($k -eq 4) { $alarm = $g }
    elseif ($verbs) { "  ($g ran the lookout after its put: verbs $($verbs -join ' '))" }
}
if ($alarm) { "  ok   the lookout's alarm after the puts, run by ${alarm}: Discover, Drawn, UseTool, Sheathed" }
else { $ok = $false; "  MISSING the lookout's alarm after the puts: no game logged Discover, Drawn, UseTool, Sheathed of $lookout in that order after its put" }
# (the pause's offer and its ragdoll hand-over come before the travel, which loads the far place, and after A's second
# Earthwake, the one cast in the camp: what knocked the enemy down. PLAN 4a item 8)
$stand = Select-String -Path $logs.A -Pattern "offered \(this game's world stands\)" -ErrorAction SilentlyContinue | Select-Object -First 1
$fell = Select-String -Path $logs.A -Pattern 'became a copy with .*ragdoll state 3$' -ErrorAction SilentlyContinue | Select-Object -First 1
$away = Select-String -Path $logs.A -Pattern 'test: travel: this Link put at' -ErrorAction SilentlyContinue | Select-Object -First 1
foreach ($x in @(@{l = $stand; n = "the pause's offer"}, @{l = $fell; n = 'the knocked-down enemy handed over'})) {
    if ($x.l -and $away -and $x.l.LineNumber -gt $away.LineNumber) { $ok = $false; "  MISSING $($x.n) during the pause: its first line comes after the travel (A line $($x.l.LineNumber))" }
}
$bursts = @(Select-String -Path $logs.A -Pattern "earthwake: this Link's burst" -ErrorAction SilentlyContinue)
if (-not $Broken -and $fell -and ($bursts.Count -lt 2 -or $fell.LineNumber -lt $bursts[1].LineNumber)) { $ok = $false; "  MISSING the knock-down by the camp's Earthwake: A has $($bursts.Count) burst(s), the hand-over at A line $($fell.LineNumber)" }
# (which material each of B's arrows took: the camp save's first in the list is not known, step4a_b.txt)
if (Test-Path $logs.B) {
    $fused = @(Select-String -Path $logs.B -Pattern 'my arrow \d+ is fused with (\S+)' | ForEach-Object { $_.Matches[0].Groups[1].Value })
    "  B's arrows fused with: $(if ($fused) { $fused -join ', ' } else { 'none logged' })"
}
# (PLAN step 5 item 1: which enemies the action layer told. At its default, the names of coop_enemy_act.c act_default
# (step 5's three and, since PLAN step 6.1's switch-over, five more of the line), each game telling the first action of
# at least one of them, and no other name)
$s5names = 'Enemy_Bokoblin_(Junior|Guard_Junior|Dark|Middle|Guard_Middle|Guard_Junior_Cliff|Senior|Armor_Senior)'
$told = @(Select-String -Path $logs.A, $logs.B -Pattern 'act: the first action of a (\S+) is told to its copies' -ErrorAction SilentlyContinue)
foreach ($g in 'A', 'B') {
    $mine = @($told | Where-Object { $_.Path -eq $logs[$g] } | ForEach-Object { $_.Matches[0].Groups[1].Value })
    "  $g's layer told actions of: $(if ($mine) { ($mine | Sort-Object -Unique) -join ', ' } else { 'none' })"
    if (-not ($mine | Where-Object { $_ -match "^$s5names$" })) { $ok = $false; "  MISSING the action layer in ${g}: no action of a camp Bokoblin told" }
}
$other = @($told | Where-Object { $_.Matches[0].Groups[1].Value -notmatch "^$s5names$" })
if ($other -and -not $AllFamilies) { $ok = $false; $other | ForEach-Object { "  WRONG the layer told an enemy outside its default: $($_.Line.Trim())" } }
# (PLAN step 5 items 2, 3, 6 and 7: a replay left out for the three names that had something to make. None is expected:
# their graphs have no node that replay carries. Each such line is a moment the copy may differ from its owner)
$dropped = @(Select-String -Path $logs.A, $logs.B -Pattern 'coop: en: (arm|fx|equip): step 5: ' -ErrorAction SilentlyContinue)
"  replays step 5 leaves out that had something to make: $($dropped.Count)"
if ($dropped) { $ok = $false; $dropped | Select-Object -First 10 | ForEach-Object { "    $($_.Line.Trim())" } }
# (PLAN step 5 item 0: a copy given its owner's attack layer or hit-receive bit. None in any camp run so far; each is a
# moment the copy's own differed, to be read. Counted, not judged)
$held = @(Select-String -Path $logs.A, $logs.B -Pattern "coop: en: arm: the copy \S+'s (attack layer|hit-receive sensors)" -ErrorAction SilentlyContinue)
"  copies given their owner's attack layer or hit-receive bit: $($held.Count)"
$held | Select-Object -First 5 | ForEach-Object { "    $($_.Line.Trim())" }
$fatal = @(Select-String -Path $logs.A, $logs.B -Pattern 'FATAL' -ErrorAction SilentlyContinue | ForEach-Object { $_.Line })
if ($fatal) { $ok = $false; $fatal | ForEach-Object { "  FATAL: $_" } }

$audit = & $py (Join-Path $PSScriptRoot 'sync_audit.py') (Join-Path $aDir 'logs\audit.jsonl') (Join-Path $bPath 'logs\audit.jsonl')
$audit_rc = $LASTEXITCODE
$check = & $py (Join-Path $PSScriptRoot 'check.py') $aDir $bPath
$check_rc = $LASTEXITCODE
if ($Broken) {
    # Item 5: a run with items 3 and 4 broken fails the audit, on both.
    $grave = [bool]($audit | Select-String -Pattern 'PlayerAttackGrave at .* is not shown about its stand-in' -Quiet)
    $dome = [bool]($audit | Select-String -Pattern 'has sent ElectricWaterBall' -Quiet)
    "  audit: attack-effect-missing for a PlayerAttackGrave: $(if ($grave) { 'reported' } else { 'NOT reported' })"
    "  audit: long-lived-effect for the dome: $(if ($dome) { 'reported' } elseif (-not $domed) { 'not judged (no dome formed)' } elseif (-not $domeNear) { 'not judged (the dome formed over 20 m off, so it was not sent)' } else { 'NOT reported' })"
    if (-not $grave -or ($domeNear -and -not $dome)) { $ok = $false }
    "  checker: rc $check_rc (not judged in this run: the dome's copy may strike enemies' copies, as in the first camp play)"
} else {
    "  audit: rc $audit_rc ($($audit | Select-Object -Last 1))"
    "  checker: rc $check_rc"
    # (the pause's limit: a copy B showed standing over 1 s within 40 m of B's Link while A stood is a FAIL of the
    # checker's; its lines are shown here, the counted ones without brackets)
    $frozen = @($check | Select-String -Pattern '^  \(?stood ' | ForEach-Object { $_.Line })
    "  copies standing while their owner's game stood: $(if ($frozen) { '' } else { 'none over 1 s' })"
    $frozen | ForEach-Object { "    $_" }
    # (after the pause's take-overs: an enemy that moves with its clip standing in the game that now runs it is a FAIL
    # of the checker's, PLAN 4a item 9. B runs into the camp before A's pause, so the enemies B takes chase it; in the
    # run on 37bb75ef three of them ran 1.4 to 5.6 s with their Run clip standing (the checker on its record). With no
    # taken enemy moving, the case is not judged, and the run ends with 2, not PASS)
    $stuck = @($check | Select-String -Pattern '^  \(?stuck ' | ForEach-Object { $_.Line })
    "  clips standing while their enemy moves: $(if ($stuck) { '' } else { 'none over 1 s' })"
    $stuck | ForEach-Object { "    $_" }
    $movedTakes = 0
    $tk = $check | Select-String -Pattern "take-overs of an enemy moving in its new owner's first 3 s: (\d+) judged" | Select-Object -First 1
    if ($tk) { $movedTakes = [int]$tk.Matches[0].Groups[1].Value }
    $rates = @(if (Test-Path $logs.B) { Select-String -Path $logs.B -Pattern 'thinks again: slot \d+ .* plays at rate .* again' })
    "  take-overs of a moving enemy judged: $movedTakes; B's slot rates put back at its take-overs: $($rates.Count)"
    if (-not $movedTakes) { "  NOT JUDGED the slide after a take-over: no enemy taken over moved in its new owner's first 3 s" }
    # (PLAN step 5 items 8 and 9: a draw and a put-away by an owner, each made in the copy's game too. The camp's
    # lookouts, Guard Juniors with a horn in slot 5, draw it when they discover a Link (Discover, Drawn, UseTool,
    # Sheathed: the told lines of play1 to play6 and the step 4a runs); the puts above set one before both Links. With
    # none judged the case is MISSING, so the run fails and says the gates of items 6 and 7 were not exercised; one not
    # made in the copy's game is the checker's FAIL)
    $dpl = $check | Select-String -Pattern "judged: (\d+) draws and (\d+) put-aways by an owner, (\d+) and (\d+) in the copy's game too" | Select-Object -First 1
    $dp = if ($dpl) { $dpl.Matches[0].Groups | Select-Object -Skip 1 | ForEach-Object { [int]$_.Value } } else { @(0, 0, 0, 0) }
    "  draws and put-aways by an owner near the other game's Link: $($dp[0]) draws ($($dp[2]) made in the copy's game), $($dp[1]) put-aways ($($dp[3]))"
    if ($dp[0] -lt 1 -or $dp[1] -lt 1) { $ok = $false; "  MISSING a draw and a put-away by an enemy near both Links (no lookout sounded its horn near the other game's Link: items 6 and 7 not exercised)" }
    if ($audit_rc -ne 0 -or $check_rc -ne 0) { $ok = $false }
}

$keep = Join-Path $root "build\step4a\$mode"
foreach ($g in @(@{d = $aDir; k = 'A'}, @{d = $bPath; k = 'B'})) {
    $to = Join-Path $keep $g.k
    New-Item -ItemType Directory -Force $to | Out-Null
    Copy-Item (Join-Path $g.d 'logs\totk.log'), (Join-Path $g.d 'logs\audit.jsonl'), (Join-Path $g.d 'logs\check.jsonl') $to -ErrorAction SilentlyContinue
}
$audit | Set-Content (Join-Path $keep 'audit.txt'); $check | Set-Content (Join-Path $keep 'check.txt')
"  kept in build\step4a\$mode (audit.txt, check.txt, A and B)"
if (-not $ok) { "FAIL"; exit 1 }
if (-not $domed) { "PASS on the rest; the shock dome NOT JUDGED (none formed)"; exit 2 }
if (-not $Broken -and -not $movedTakes) { "PASS on the rest; the slide after a take-over NOT JUDGED (no taken enemy moved)"; exit 2 }
"PASS"; exit 0
