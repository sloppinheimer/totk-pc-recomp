# A hand play of one enemy family at its survey place (docs/coop/PLAN.md, "Survey"): both games open for the tester's
# own play through tools\coop\play_two.ps1 (windowed, side by side, real gamepad input, no input script), on the camp
# save, and each Link is put at the family's survey spot some seconds after its world loads, as the survey puts them.
#   powershell -ExecutionPolicy Bypass -File tools\coop\play_family.ps1 -Family Lynel [-PutAt 20] [-SurveySettings] [-TwoPads] [-Plan]
# -Family: a family of tools\coop\survey_places.ps1 (the survey's own table, read here, not copied).
# -PutAt N: the world second, in each game, at which its Link is put (TOTK_COOP_TEST_TRAVEL, the clock the survey's puts
#   use; coop_notices.c travel_test, run from this Link's tick). Load the save in both windows at once [not read:
#   whether that clock runs before the save is loaded; if it does, a later load puts the Link as soon as it is in the
#   world]. A larger N gives more time.
# -SurveySettings: also the family's own test setting from the table ("env"; the Lynel and the Zonau_Robot constructs:
#   TOTK_COOP_EN_HANDOVER=0, which the survey needs for its scripted pauses). Off by default: a hand play is judged at
#   what players get, and for the Lynel the distance hand-over moving it between the two Links as its blows push them
#   apart is the follow-up to watch (PLAN.md, "the distance hand-over churns").
# -TwoPads: one gamepad each, as play_two.ps1 -TwoPads; otherwise one gamepad moves both games (F9 or Minus with the
#   right stick click: only the game in focus, and back).
# -Extra "NAME=value;NAME=value": settings for both games on top of the defaults, for a hand play of options still off
#   by default (e.g. the pose stream, docs/coop/PLAN.md).
# -Plan: prints what it would start and where the records go, and starts nothing.
# -Load <script> [-Seconds N]: both games play that input script beside the gamepad (tools\coop\idle.txt: the camp
#   save's load, then nothing) and the session ends after N seconds: a scripted check of the hand play's start.
# The next family without a restart: tools\coop\play_next.ps1 -Family <name> moves both Links to that family's place
# while the games run (each game logs the move, so the session's records split by family there).
# Otherwise the defaults: no TOTK_COOP_EN_* reaches the games (any in this shell is removed), and TOTK_COOP_ELEM=1, the
# element sync, as the survey's runs have it (tools\coop\step6_run.ps1). play_two.ps1 sets TOTK_COOP_DEBUG=1 for the
# records. The play copies of the camp profile (build\prof-play-camp-1 and -2) get the camp save's saves again at each
# start (play_two.ps1 -FrozenSaves), so every play starts from the save the survey uses; the saves those copies held at
# the first such start are kept in build\prof-play-camp-N-saves-kept.
# The records: when the tester closes a window, play_two.ps1 judges the play (tools\coop\sync_audit.py into
# build\audit_report.txt, tools\coop\check.py into build\check_report.txt) and keeps both games' logs, audit.jsonl,
# check.jsonl and mark pictures in build\sessions\<start time>\1 and \2. Home or numpad 0 in either window marks a
# moment for the reports.
# -Follow: one gamepad, game 2 keeps with game 1 (play_two.ps1 -Follow, docs/coop/follow-mode.md). Both Links are then
#   put at the family's A place, since game 2's Link follows game 1's and a B place 4 m off would only be put right by
#   the follow's own put. Not with -TwoPads.
param([Parameter(Mandatory = $true)][string]$Family, [int]$PutAt = 20, [switch]$SurveySettings, [switch]$TwoPads, [switch]$Plan, [string]$Extra = '', [switch]$Follow, [string]$Load = '', [int]$Seconds = 0)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
Set-Location $root
. (Join-Path $PSScriptRoot 'survey_places.ps1')
$x = $families | Where-Object { $_.f -eq $Family } | Select-Object -First 1
if (-not $x) { throw "no family '$Family' in tools\coop\survey_places.ps1 (the families: $(($families | ForEach-Object { $_.f }) -join ', '))" }

# What to try at each family's place, by its special moves: the attack clips its owners played in the survey's records
# (build\survey\<family>, the "anim" of check.jsonl) and the names of its action graphs (AI.Global's actionseq roots).
$try = @{
    Lynel    = "its one-hand sword combo (AttackOneHandSwordClose A to C), the charge (RushAttack), the horn attack and the big front attack (FrontLargeAttack) were seen; its graphs also hold a ranged (bow) battle, two-hand and thrust battles and a back-step. Let its blows push the two Links apart, and watch which game runs it (the distance hand-over)"
    Giant    = "the Hinox sleeps: wake it; its hand swipes (AttackHand L and R) and horn attack (AttackHorn) were seen, and a stunned wait (WaitChance); shoot or strike its eye, and let it grab or throw (not seen in the survey)"
    Lizalfos = "the tongue lash (AttackTongue), tail swipe (AttackTail), jump attack, horn charge (HornAttackSharp), arrow shots and the Ice one's AttackIce were seen; its graphs also hold step attacks and a thrown weapon (LizalfosStepAttackThrowWeapon)"
    LikeLike = "let it swallow a Link (EatAttack), and dodge so it misses (EatAttackFail, then its recovery); strike it in between. It stays on its spot"
    Golem    = "the Talus wakes from its rock form (SleepForward, GetUp) and slams left and right (NoWeaponAttack L and R), all that the survey saw; climb onto it (Golem_LandBattle_Climbed) and strike its ore, and break an arm (each arm is an enemy part of its own)"
}

Get-ChildItem Env: | Where-Object { $_.Name -like 'TOTK_COOP_EN_*' } | ForEach-Object { "  removed $($_.Name) from this shell (the play runs at the defaults)"; Remove-Item "Env:$($_.Name)" }
$settings = 'TOTK_COOP_ELEM=1'
if ($SurveySettings -and $x.env) { $settings += ";$($x.env)" }
if ($Extra) { $settings += ";$Extra" }   # (-Extra "NAME=value;NAME=value": options under trial, for both games)
$env1 = "$settings;TOTK_COOP_TEST_TRAVEL=$PutAt,$($x.a)"
if ($Follow -and $TwoPads) { throw '-Follow is for one gamepad: leave out -TwoPads' }
$env2 = "$settings;TOTK_COOP_TEST_TRAVEL=$PutAt,$(if ($Follow) { $x.a } else { $x.b })"

"Hand play of $($x.f): $($x.place)"
"  game 1 (left) is put at $($x.a), game 2 (right) at $(if ($Follow) { "the same place (follow mode: game 2 keeps with game 1)" } else { $x.b }), at world second $PutAt in each game: load the camp save in both windows at once"
"  settings: $settings$(if ($x.env -and -not $SurveySettings) { " (the survey's own $($x.env) left off; -SurveySettings adds it)" })"
"  what to try: $(if ($try[$x.f]) { $try[$x.f] } else { 'no notes for this family; fight it as the survey does' })"
"  records: build\sessions\<start time>\1 and \2 (logs, audit.jsonl, check.jsonl, marks), build\audit_report.txt, build\check_report.txt"
if ($Plan) { exit 0 }

$args2 = @('-ExecutionPolicy', 'Bypass', '-File', (Join-Path $PSScriptRoot 'play_two.ps1'), '-Profile', 'build\profile-v143-camp', '-FrozenSaves',
           '-Env1', $env1, '-Env2', $env2)
if ($TwoPads) { $args2 += '-TwoPads' }
if ($Follow) { $args2 += '-Follow' }
if ($Load) { $args2 += @('-Script1', $Load, '-Script2', $Load) }
if ($Seconds -gt 0) { $args2 += @('-Seconds', "$Seconds") }
& powershell @args2
