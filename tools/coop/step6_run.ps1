# PLAN step 6's run for one family: two games on the camp save play tools\coop\step6_a.txt (game A, the host) and
# step6_b.txt (game B) through run_pair.ps1. Each casts an Earthwake on the camp save's start spot, unnoticed; then
# both Links are put among a group of placed Bokoblins of the family under test (TOTK_COOP_TEST_TRAVEL,
# coop_notices.c travel_test; A at its 26 s, B at its 21 s), where B pauses (A takes B's enemies), A pauses (B takes
# them), B pauses again (A takes them back), and then they fight. By default every setting of the enemy sync is its default (no TOTK_COOP_EN_*): the
# action layer runs on coop_enemy_act.c act_default's names, the Bokoblin line's since PLAN step 6.1's switch-over,
# with their replays left to the actions. -Layered runs a family not yet in act_default as step 6.1 did before it: the
# layer on for TOTK_COOP_EN_ACT_FAMILY's names, every verb, the new names keeping every replay of the mod's, and one
# enemy's action lines logged past the cap (TOTK_COOP_EN_LOG_KEY). -Moblin runs the Moblin family (PLAN step 6.2) that
# way at a place with Moblins, always layered (its names are not in act_default), and judges that place's Moblin forms:
# moblin (implies -Moblin) the Middle, seniors (implies it too) the Senior, west the Junior, plateau the Senior and
# the Dark (plateau's Links fall: PLAN step 6.2).
#   powershell -ExecutionPolicy Bypass -File tools\coop\step6_run.ps1 [-Place west] [-Seconds 135] [-BDir build\v143b] [-Layered] [-Moblin]
# The run passes when every case logged its lines, every new name of the place had a copy the checker judged, no
# request was refused, no FATAL, and the checker and the sync audit find nothing. A case whose line is missing was not
# done: the run is then not a pass, whatever the reports say. An Earthwake broken off before its burst (the Link hit
# while it charged) is NOT JUDGED, and the run ends with 2: it is not about the family. So is a pause in a game that
# ran no enemy then (nothing to offer); at least one pause must be judged. About 2.8 minutes a run.
#
# The places (-Place). Each is a group of placed enemies whose placement has no IsLevelSensorTarget: in the camp save
# the level sensor makes such placements into what they are placed as. Read from the placements (the map's Banc files,
# build\re\enemy\data\bokoblin_places2.tsv, made from the extracted RomFS) and the camp runs' logs: of the camp's
# placements, every one without the flag came as its placed name (Junior, Guard_Junior, Middle, Guard_Junior_Cliff),
# and the two with it as Enemy_Bokoblin_Dark (a placed Junior p01e285ef56523487 and a placed Middle p9a2ccaab3c85947a),
# in the step 4a runs (the camp save) and play6 (the tester's camp play, its save build\prof-play-camp-1). So a flagged
# placement is likely a Dark in this save [guess, from those two].
# The Links' puts lie between two placed enemies at most 9 m apart, 1 m above the line between their ground heights
# [guess: no ground height of these spots is read]. Each place's other enemies within 80 m are listed (every Enemy_ of
# its Banc files): they are fought too, run with their replays as before, and a checker finding on one of them is that
# name's replays, not this family's (as step 5's run read a Zonau robot's). The script lists the checker's lines that
# name the place's new names apart from the rest.
#   west     the camp 370 m west of the camp save's start, about -447 132 622 (E-5): Enemy_Bokoblin_Middle
#            p965c2117291356fd (F05, Enemy/BokoblinMiddle.action.root), and the Dark p9a2ccaab3c85947a and six Juniors
#            (both of step 5's names). The one place with a log of a new name made in this save: play6's host made the
#            Middle there and logged it at -458.1 132.3 622.7, with both Links 326 m off [read]. No Link has stood there.
#            Also there: a Moblin, Enemy_Moriblin_Junior pb52e6756db02289c (made there in play6 at -437.9 136.9 618.3),
#            and an army manager (Enemy_Army_Manager_115, 25 m above).
#   plateau  a camp at 3001 387 -1225 (I-3): two Middles (p52a750114a5a6161, p024d1f0a278c7200), two Guard_Middle
#            lookouts with a horn (pe309fa7a9a082c6b, pa8d577d9801815d8: F05, Role 1, IsSoundAlarmOnDiscoverBattleTarget,
#            so their alarm draws and puts away the horn as step 5's lookout did), a Senior (p747552cfcb226e5f, F10) and
#            a flagged Middle (p8053af51d1136e50, likely a Dark). Every placement's y is 387.0, so the floor is likely
#            flat [guess]. Banc only: no run has been there. Also there: three Moblins, Enemy_Moriblin_Senior (one 5 m
#            from A's put, one flagged), and Enemy_Army_Manager_118.
#            The camp stands on a spine 20 to 30 m wide with drops of about 89 m both sides (the map's Area volume at
#            3008 373 -1227, 23 by 91 m, just under the top; the placements and their merged ground objects; both Links
#            were knocked off its east edge in the first run, PLAN.md step 6.1). The scripts never walk a Link: the
#            fight comes because the put is 3 to 5 m from the camp. Put 25 m off, on the wider top south of the spine
#            (the second run), no enemy noticed the Links in 80 s: the camp ate and squatted throughout. So the Links
#            are put at the spine's south end, A 5.7 m south of the Senior (3003 -1260), B 8.7 m from it and 11 m from
#            the eating Moblin (3008 -1256): every enemy is north of them, so their blows push the Links south along the
#            spine onto the wider top (a ruin lookout, rocks rising east, ground for 35 m south) and not over its sides
#            [inferred from the placements; no ground height is read]. The Middles at -1225 are 41 to 44 m off and come
#            with the camp; the Guard_Middle lookouts (64 m, stationary) are judged at tower instead. A Link that
#            falls all the same makes the run NOT JUDGED (below).
#   tower    a camp at 1521 304 2585 (G-7): an Armor_Senior (p4c690b1bf1efb7b8, F10, helmet), a Senior
#            (p53e5ebaea74081a0), three Guard_Middle lookouts with a horn (p81e9dac9fb47a9de, p3afcea035540e284,
#            p7aaa5766d0d52e1a) and a flagged Senior (pb88fae493da11ea9). Placed at y 300 to 308: an uneven place, the
#            Links put on the upper level beside the Armor_Senior [guess]. Banc only. No other enemy within 80 m.
#   cliff    the cliff lookouts 300 m north of the start, about -110 145 798 (E-5): two Guard_Junior_Cliff
#            (p15dc71083fb94263, p8efd3a407a9b1510, F01, Role 2, stationary) and a Guard_Junior lookout
#            (pb62de4a57c0422ce). Made in this save as those names (gate3, gate10, gate12 logs), never within 120 m of a
#            Link [read]. Also there: Enemy_Golem_Fort_A pc8344ccd6156d492, 6 m from the Cliff lookouts (asleep,
#            SleepForward_A, when gate10 logged it).
#   moblin   a Moblin camp at -445 127 1120 (E-6), PLAN step 6.2: an Enemy_Moriblin_Middle (pe2251e4b7545f750, F16,
#            Enemy/Moriblin.action.root; sword and shield) with seven Enemy_Bokoblin_Middle in two rows 6 to 16 m south
#            of it (p7a61e28b95b3443a, pd2d79ec4b28bb852, pacfa1d855504aed5, p1b42aef2611191ee, p020d02b5b3654992, and
#            two flagged ones, pa78a2e76c9b4262d and p994ff7ad9bec5f82, likely Darks). The Moblin's placement has no
#            flag. Every placement's y is 127.2 to 127.4, so the floor is likely flat [guess: no ground height is read].
#            No other enemy within 80 m. Banc only: no run has been there. The Links are put between the Moblin and
#            the two Middles nearest it, among Bokoblins it can lift: a Moblin lifts and throws a Bokoblin by its own
#            AI's choice (Moriblin.action.lift and throw), which no script can make, so a run whose Moblin threw
#            nothing is NOT JUDGED on the throw (below). The Bokoblin_Middles are act_default's, so their findings
#            count too: the regression check of step 6.1's names beside a Moblin. The placements are a plain camp:
#            one AI group (EnemyCampNormal) of the eight, no Links, Presence or Rails [read]. In step 6.2's run
#            the Links stayed up and a Moblin lifted a Middle (its Liftable 0, 1, 2, 7: let fall, not thrown).
#   seniors  a Moblin camp at 3200 83 -3486 (I-1), PLAN step 6.2: two Enemy_Moriblin_Senior (peccf86800ead7a96,
#            unflagged; pc2bd1ba18abde857, flagged, likely a Moriblin_Dark here as the plateau's flagged Senior came,
#            F50) and an Enemy_Bokoblin_Armor_Senior (p7acb7121e1b12804, act_default's) between them, within 10 m,
#            one EnemyCampNormal group, no Links, Presence or Rails; placed at y 82.9 to 83.3 with three crates 8.5 m
#            off, nothing else within 60 m [read; flat is a guess]. For the Senior and the Dark on level ground: the
#            plateau's spine lost both Links in every run there.
# Not reachable by a placement here, so not judged by this script: Enemy_Bokoblin_Armor_Dark (no placement without
# the flag), Guard_Junior_Ambush (one placement, 900 m off, alone), Armor_Junior (two, 1400 m off), Guard_Middle_Cliff,
# _Ambush and Armor_Middle (a camp at -717 166 1008 with a Boss_Middle). PLAN step 6 has the question.
# The logs, audits, the checker's report and the pictures are kept in build\step6\<place>.
# A place of another script (tools\coop\survey.ps1, PLAN.md "Survey"): -PutA and -PutB (x,y,z each) put the Links
# there instead of at -Place; -Names (comma-separated) are the names that must have a judged copy, -Label names the
# place in the output, -Keep is the folder the records go to (default build\step6\<label>), -Counted (comma-separated
# name prefixes) the names whose checker findings count (default the Bokoblin line's, as below), -ScriptA, -ScriptB,
# -ShotsA and -ShotsB the scripts and pictures. A name the layer does not run (not act_default's, nor let in by
# -Layered) runs on its replays and tells no first action, so no layer line is asked of it. -Rejudge runs nothing:
# it judges the records already kept in -Keep (or build\step6\<place>) again, as a run would have.
param([ValidateSet('west', 'plateau', 'tower', 'cliff', 'moblin', 'seniors')][string]$Place = 'west', [int]$Seconds = 135, [string]$BDir = "build\v143b", [switch]$Layered, [switch]$Moblin,
      [string]$PutA = '', [string]$PutB = '', [string]$Names = '', [string]$Label = '', [string]$Keep = '', [string]$Counted = '', [string]$RunId = '',
      [string]$ScriptA = 'tools\coop\step6_a.txt', [string]$ScriptB = 'tools\coop\step6_b.txt',
      [string]$ShotsA = 'w5-85:1,w13-24:0.25,w36-41:0.25', [string]$ShotsB = 'w5-85:1,w7-15:0.25,w26-31:0.25,w63-68:0.25', [switch]$Rejudge, [string]$GameEnv = '', [string]$ExtraA = '', [string]$ExtraB = '',
      [string]$ADir = 'build\v143', [string]$Tag = '', [int]$Port = 41900, [int]$Row = 0,
      [string]$OutputRes = '1280x720', [string]$RenderScale = '50', [string]$ShadowRes = '512', [string]$StopWhen = '', [int]$StopGrace = 3, [switch]$NoEarthwake)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
Set-Location $root
$py = Join-Path $root '.venv\Scripts\python.exe'
# (-ADir, -BDir, -Tag, -Port, -Row: a pair of its own beside another, tools\coop\survey.ps1 -Parallel; run_pair.ps1 says how.
# -OutputRes, -RenderScale, -ShadowRes: the test run's graphics, run_pair.ps1's, 'game' for the game's own)
# ($aDir is the same variable as the parameter $ADir, PowerShell's names having no case: the folder as given is kept apart)
$aRel = $ADir; $aDir = Join-Path $root $aRel; $bPath = Join-Path $root $BDir
if ($PutA -and -not ($PutB -and $Label -and $Names)) { throw "-PutA needs -PutB, -Label and -Names" }
$where_ = if ($PutA) { $Label } else { $Place }
$keepRel = if ($Keep) { $Keep } else { "build\step6\$where_" }
if ($Rejudge) {
    # (the kept records staged as two games' folders, as check.py and the rest read them)
    $stage = Join-Path $root "$keepRel\_judge"
    foreach ($g in 'A', 'B') {
        $to = Join-Path $stage "$g\logs"
        New-Item -ItemType Directory -Force $to | Out-Null
        foreach ($f in 'totk.log', 'audit.jsonl', 'check.jsonl', 'memory.txt') { Copy-Item (Join-Path $root "$keepRel\$g\$f") $to -ErrorAction SilentlyContinue }
    }
    $aDir = Join-Path $stage 'A'; $bPath = Join-Path $stage 'B'
}
$logs = @{ A = (Join-Path $aDir 'logs\totk.log'); B = (Join-Path $bPath 'logs\totk.log') }

# Per place: each Link's put (x,y,z; identity rotation), the names new to the layer it must judge, and one enemy whose
# every action line both games log (TOTK_COOP_EN_LOG_KEY, past the told lines' cap).
$places = @{
    west    = @{ a = '-445.8,133.3,609.8'; b = '-450.6,133.5,610.6'; names = @('Enemy_Bokoblin_Middle'); key = '965c2117291356fd'; mnames = @('Enemy_Moriblin_Junior'); mkey = 'b52e6756db02289c' }   # (between Juniors p9eecb3d05239809b and p7416c0bb5e3936ba; between p718f2666fb71908e and p9eecb3d05239809b)
    plateau = @{ a = '3004.0,388.0,-1266.0'; b = '3009.0,388.0,-1267.0'; names = @('Enemy_Bokoblin_Middle', 'Enemy_Bokoblin_Senior'); key = '747552cfcb226e5f'; mnames = @('Enemy_Moriblin_Senior', 'Enemy_Moriblin_Dark'); mkey = 'c7138936ce335310' }   # (the spine's south end, just south of the Senior and the eating Moblin; see the place's note above)
    tower   = @{ a = '1521.6,308.9,2587.3'; b = '1520.0,308.8,2581.2'; names = @('Enemy_Bokoblin_Armor_Senior', 'Enemy_Bokoblin_Senior', 'Enemy_Bokoblin_Guard_Middle'); key = '4c690b1bf1efb7b8' }   # (between the Armor_Senior and p3afcea035540e284; between that and p7aaa5766d0d52e1a)
    cliff   = @{ a = '-110.7,144.8,798.2'; b = '-111.7,145.3,800.4'; names = @('Enemy_Bokoblin_Guard_Junior_Cliff'); key = '15dc71083fb94263' }   # (between the two Cliff lookouts)
    seniors = @{ a = '3203.2,84.1,-3485.3'; b = '3198.3,84.1,-3484.6'; names = @('Enemy_Bokoblin_Armor_Senior'); key = '7acb7121e1b12804'; mnames = @('Enemy_Moriblin_Senior'); mopt = @('Enemy_Moriblin_Dark'); mkey = 'eccf86800ead7a96'; moblin = 1 }   # (between the Armor_Senior and peccf86800ead7a96; between it and pc2bd1ba18abde857)
    moblin  = @{ a = '-442.5,128.3,1125.3'; b = '-448.1,128.3,1125.1'; names = @('Enemy_Bokoblin_Middle'); key = '965c2117291356fd'; mnames = @('Enemy_Moriblin_Middle'); mkey = 'e2251e4b7545f750'; moblin = 1 }   # (between the Moblin and pd2d79ec4b28bb852; between it and p7a61e28b95b3443a)
}
$pl = if ($PutA) { @{ a = $PutA; b = $PutB; names = @($Names -split ',' | Where-Object { $_ }); key = '' } } else { $places[$Place] }
# The Bokoblin line (with -Layered, TOTK_COOP_EN_ACT_FAMILY; else the names whose checker findings count): act_default's
# names and the line's other forms (F05 whole; F01's Cliff, Ambush and Armor forms; F10's Senior and Armor forms). Prefixes: Guard_Junior
# also takes its Cliff, Ambush, Golem_Fort and TreeHouseTop forms, Armor_ the four Armor names, Guard_Middle its
# forms. Never a Boss_ (F11, F56) or a Bone_ (F20, F35): those come after (PLAN step 6). Both games the same.
$family = 'Enemy_Bokoblin_Junior,Enemy_Bokoblin_Guard_Junior,Enemy_Bokoblin_Dark,Enemy_Bokoblin_Middle,Enemy_Bokoblin_Guard_Middle,Enemy_Bokoblin_Armor_,Enemy_Bokoblin_Senior'
# (act_default's names: step 5's three and step 6.1's five. Their replays are left out; with -Layered any other name
# the family lets in keeps its own)
$defaults = 'Enemy_Bokoblin_(Junior|Guard_Junior|Dark|Middle|Guard_Middle|Guard_Junior_Cliff|Senior|Armor_Senior)'
# The Moblin family (PLAN step 6.2): Enemy_Moriblin_Junior (and its LongSight and Lookout_Cliff forms), _Middle,
# _Senior, _Dark; never a Bone_ (Moriblin_Bone, F30, F49: the Stal family). Not in act_default, so always -Layered.
# TOTK_COOP_EN_ACT_FAMILY replaces act_default's list (coop_enemy_act.c family_listed), so the Bokoblin line's prefixes
# stay in it: its names keep their actions and their replays stay out, and their findings count with the Moblins'.
# (249 characters and 11 prefixes: the runtime reads 255 and 16)
if ($pl.moblin) { $Moblin = $true }
if ($Moblin) {
    if (-not $pl.mnames) { throw "no Moblin at '$where_' (-Moblin takes moblin, seniors, west or plateau)" }
    $Layered = $true
    $family = "Enemy_Moriblin_Junior,Enemy_Moriblin_Middle,Enemy_Moriblin_Senior,Enemy_Moriblin_Dark,$family"
    $pl.names = $pl.mnames; $pl.key = $pl.mkey
}
$counted = if ($Counted) { $Counted } else { $family }
$logKey = if ($pl.key) { ";TOTK_COOP_EN_LOG_KEY=$($pl.key)" } else { '' }
$both = if ($Layered) { "TOTK_COOP_ELEM=1;TOTK_COOP_EN_ACT_FAMILY=$family;TOTK_COOP_EN_ACT_VERBS=all$logKey" } else { 'TOTK_COOP_ELEM=1' }
if ($GameEnv) { $both += ";$GameEnv" }   # (-GameEnv: settings for both games, as tools\coop\survey.ps1 gives a family that needs one)
$envA = "$both;TOTK_COOP_TEST_TRAVEL=26,$($pl.a)"   # (step6_a.txt's 26 s, after its Earthwake at 20 s)
$envB = "$both;TOTK_COOP_TEST_TRAVEL=21,$($pl.b)"   # (step6_b.txt's 21 s: B's clock runs 3 to 6 s behind A's)
# (-ExtraA, -ExtraB: settings for one game only, as tools\coop\survey.ps1's strike setting, timed to each game's swings)
if ($ExtraA) { $envA += ";$ExtraA" }
if ($ExtraB) { $envB += ";$ExtraB" }
# Pictures, 480x270, one a world second from 5 s to 85 s in each game (runtime/boot.c series_shot), and four a second
# about the Earthwakes and each pause: whether the puts landed, and what each game shows of the fight
$shots = "$keepRel\shots"
if (-not $Rejudge) {
    foreach ($d in $aDir, $bPath) { Remove-Item (Join-Path $d 'logs\totk.log'), (Join-Path $d 'logs\audit.jsonl'), (Join-Path $d 'logs\memory.txt') -ErrorAction SilentlyContinue }
    Remove-Item -Recurse -Force (Join-Path $root $shots) -ErrorAction SilentlyContinue
    $rp = @('-ExecutionPolicy', 'Bypass', '-File', (Join-Path $PSScriptRoot 'run_pair.ps1'), '-Seconds', "$Seconds", '-Profile', 'build\profile-v143-camp',
            '-ScriptA', $ScriptA, '-ScriptB', $ScriptB, '-EnvA', $envA, '-EnvB', $envB, '-BDir', $BDir, '-ADir', $aRel, '-Port', "$Port", '-Row', "$Row",
            '-OutputRes', $OutputRes, '-RenderScale', $RenderScale, '-ShadowRes', $ShadowRes, '-ShotsA', $ShotsA, '-ShotsB', $ShotsB, '-ShotsDir', $shots, '-ShotsSmall')
    if ($Tag) { $rp += @('-Tag', $Tag) }
    if ($StopWhen) { $rp += @('-StopWhen', $StopWhen, '-StopGrace', "$StopGrace") }   # (run_pair.ps1's early stop: survey.ps1 -Moves ends at the tour's end)
    if ($RunId) { $rp += @('-RunId', $RunId) } elseif ($Label) { $rp += @('-RunId', $Label) }   # (-RunId: the ledger's name for the run, else the label)
    $rpOut = @(powershell @rp)
    # (a guard of run_pair.ps1 stopped the run: fps, fall, place, or a crash, 10 to 14, already logged void to the run
    # ledger. Nothing to judge: its line and its code, for survey.ps1 to put the case in again)
    # The games' logs are kept even so, in -Keep's A and B: what a void run reached is read from them.
    if ($LASTEXITCODE -ge 10 -and $LASTEXITCODE -le 19) {
        $g = $LASTEXITCODE
        foreach ($d in @(@{d = $aDir; k = 'A'}, @{d = $bPath; k = 'B'})) {
            $to = Join-Path (Join-Path $root $keepRel) $d.k
            New-Item -ItemType Directory -Force $to | Out-Null
            Copy-Item (Join-Path $d.d 'logs\totk.log'), (Join-Path $d.d 'logs\audit.jsonl'), (Join-Path $d.d 'logs\check.jsonl'), (Join-Path $d.d 'logs\memory.txt') $to -ErrorAction SilentlyContinue
        }
        $rpOut | Where-Object { $_ -match '^GUARD: ' }; "VOID: run_pair.ps1's guard stopped the run (the games' logs kept in $keepRel)"; exit $g
    }
}

function Lines($g, $pat) { if (Test-Path $logs[$g]) { @(Select-String -Path $logs[$g] -Pattern $pat) } else { @() } }
$ok = $true
"step 6 run at '$where_' (new names: $($pl.names -join ', '))"
# The cases, as step4a_run.ps1 judges its own: A: or B: says whose log, a regex
$cases = @(
    @{n = 'both Links put at the place'; want = @('A:test: travel: this Link put at', 'A:test: travel: this Link is there', 'B:test: travel: this Link put at', 'B:test: travel: this Link is there')},
    @{n = "player 1's Earthwake, and its stand-in's in B"; burst = 'A'; want = @("A:earthwake: this Link's burst", "B:earthwake: slot \d+: its stand-in's grave shot")},
    @{n = "player 2's Earthwake, and its stand-in's in A"; burst = 'B'; want = @("B:earthwake: this Link's burst", "A:earthwake: slot \d+: its stand-in's grave shot")},
    @{n = "B's pause: B offers its enemies as its world stands, A takes them"; pause = 'B'; want = @("B:offered \(this game's world stands\)", 'A:taken over by this game \(its owner offered it and this game runs it\)')},
    @{n = "A's pause: A offers its enemies as its world stands, B takes them"; pause = 'A'; want = @("A:offered \(this game's world stands\)", 'B:taken over by this game \(its owner offered it and this game runs it\)')}
)
# (-NoEarthwake: scripts that cast none, the move tour's survey_a_moves.txt and survey_b_moves.txt; their two cases
# were each listed "broken off" in every row otherwise)
if ($NoEarthwake) { $cases = @($cases | Where-Object { -not $_.burst }) }
# (a pause: the first "this Link is paused" after that game's scripted PLUS, and how many enemies the game ran then,
# from its last table line before it ("N entries (M this game's"). One that ran none had nothing to offer: not judged)
# (nth: B pauses twice, at its 27 s and again at its 64 s after taking A's enemies at A's pause, so one of the two has
# the place's enemies whoever claimed them first: PLAN step 6.2's moblin and west runs, where A had claimed all and
# B's two "this game's" entries were the start spot's lookouts, their actors gone. Each pause is two PLUS lines.
# tools\coop\survey_a.txt and survey_b.txt pause twice in each game, so either of a game's two pauses judges its case)
# (the enemies a game ran when it paused: the most of its table line before the pause and the enemies it offered as
# its world stood, between the pause and its closing PLUS. In the survey's first run, at the Moblin camp, A took six
# enemies by distance in the second before its pause, after its last table line, which still said none; it offered
# all six as its world stood)
function PauseOf($g, $nth = 0) {
    if (-not (Test-Path $logs[$g])) { return $null }
    $plusAll = @(Select-String -Path $logs[$g] -Pattern 'input: script frame \d+ at [\d.]+ ms: PLUS')
    $plus = $plusAll | Select-Object -Skip (2 * $nth) -First 1
    if (-not $plus) { return $null }
    $p = Select-String -Path $logs[$g] -Pattern 'coop: this Link is paused' | Where-Object { $_.LineNumber -gt $plus.LineNumber } | Select-Object -First 1
    if (-not $p) { return @{line = 0; ran = -1} }
    $t = Select-String -Path $logs[$g] -Pattern 'en: table: \d+ entries \((\d+) this game''s' | Where-Object { $_.LineNumber -lt $p.LineNumber } | Select-Object -Last 1
    $close = $plusAll | Where-Object { $_.LineNumber -gt $p.LineNumber } | Select-Object -First 1
    $offers = @(Select-String -Path $logs[$g] -Pattern "en: own: \S+ ([0-9a-f]+)/\d+ epoch \d+ offered \(this game's world stands\)" | Where-Object { $_.LineNumber -gt $p.LineNumber -and (-not $close -or $_.LineNumber -lt $close.LineNumber) })
    $offered = $offers.Count
    $ran = if ($t) { [int]$t.Matches[0].Groups[1].Value } else { -1 }
    # (the offers decide: at a stand the sync offers every enemy it runs (STAND_OFFER_MS), while a table line's "this
    # game's" also counts entries whose actor is gone. The survey's second Sandworm run: A's lines said "2 this game's"
    # after the start spot's two lookouts had been offered as gone, until they rested, and A paused between, offering
    # nothing. The table line stays in the output's reason only)
    $ran = $offered
    # (whether every enemy offered then rested in this game afterwards, nobody claiming it: the other game's world did not
    # hold it. The survey's second Assassin run: A's pause offered a Toby that B's world no longer held, and it rested)
    $rested = $offered -gt 0
    foreach ($o in $offers) {
        $k = $o.Matches[0].Groups[1].Value
        if (-not @(Select-String -Path $logs[$g] -Pattern "en: own: \S+ $k/\d+ epoch \d+ let go: it rests \(nobody claimed it" | Where-Object { $_.LineNumber -gt $o.LineNumber }).Count) { $rested = $false }
    }
    return @{line = $p.LineNumber; ran = $(if ($offered -gt $ran) { $offered } else { $ran }); rested = $rested}
}
$pausesJudged = 0
$unjudged = @()
foreach ($c in $cases) {
    # (an Earthwake with no burst at all was broken off while it charged: not judged. A burst with no grave shot in the
    # other game is the sync's, and MISSING)
    if ($c.burst -and -not (Lines $c.burst "earthwake: this Link's burst").Count) { $unjudged += $c.n; "  NOT JUDGED $($c.n): no burst in $($c.burst) (the cast was broken off)"; continue }
    if ($c.pause) {
        $pzs = @(0, 1 | ForEach-Object { PauseOf $c.pause $_ } | Where-Object { $_ -and $_.line })
        if (-not $pzs) { $ok = $false; "  MISSING $($c.n): no 'this Link is paused' after $($c.pause)'s scripted PLUS"; continue }
        if (-not @($pzs | Where-Object { $_.ran -ne 0 })) { $unjudged += $c.n; "  NOT JUDGED $($c.n): $($c.pause) ran no enemy when it paused (nothing offered as its world stood)"; continue }
        $pausesJudged++
    }
    $missing = @($c.want | Where-Object { -not (Lines ($_.Substring(0, 1)) ($_.Substring(2))).Count })
    # (no take-over in the other game, and all that this game offered at its pauses rested here: the other game's world
    # held none of it, as far enemies; the pause did not reach the place's enemies)
    if ($c.pause -and $missing -and -not @($missing | Where-Object { $_.Substring(0, 1) -eq $c.pause }) -and -not @($pzs | Where-Object { $_.ran -ne 0 -and -not $_.rested })) {
        $unjudged += $c.n; "  NOT JUDGED $($c.n): all $($c.pause) offered at its pauses rested, the other game's world holding none of it (far enemies)"; continue
    }
    if ($missing) { $ok = $false; "  MISSING $($c.n)"; $missing | ForEach-Object { "      no line $_" } } else { "  ok   $($c.n)" }
}
if (-not $pausesJudged) { $ok = $false; "  MISSING a pause judged: neither game ran an enemy when it paused" }
foreach ($g in 'A', 'B') {
    $gone = Lines $g 'test: travel: this Link is still at .* given up' | Select-Object -First 1
    if ($gone) { $ok = $false; "  MISSING the put in ${g}: $($gone.Line.Trim())" }
}
# (which enemies each game's layer told, and whether it says their replays are kept: a new name's must be, step 5's
# names' not. Boss_ and Bone_ names must not be told at all: they are not in the setting)
$told = @(Select-String -Path $logs.A, $logs.B -Pattern 'act: the first action of a (\S+) is told to its copies \(([^;]*); ([^)]*)\)' -ErrorAction SilentlyContinue)
foreach ($g in 'A', 'B') {
    $mine = @($told | Where-Object { $_.Path -eq $logs[$g] })
    "  $g's layer told actions of: $(if ($mine) { ($mine | ForEach-Object { $_.Matches[0].Groups[1].Value } | Sort-Object -Unique) -join ', ' } else { 'none' })"
}
foreach ($t in $told) {
    $nm = $t.Matches[0].Groups[1].Value; $kept = $t.Matches[0].Groups[3].Value -eq 'its replays kept'
    if ($nm -match 'Boss_|Bone_') { $ok = $false; "  WRONG the layer told a $nm (not one of the layer's names): $($t.Line.Trim())" }
    elseif (($nm -match "^$defaults$") -eq $kept) { $ok = $false; "  WRONG the replays of $nm read '$($t.Matches[0].Groups[3].Value)': $($t.Line.Trim())" }
}
foreach ($nm in $pl.names) {
    $onLayer = ($nm -match "^$defaults$") -or ($Layered -and @($family -split ',' | Where-Object { $nm.StartsWith($_) }).Count)
    if (-not $onLayer) { "  ($nm runs on its replays: no layer line asked of it)"; continue }
    if (-not ($told | Where-Object { $_.Matches[0].Groups[1].Value -eq $nm })) { $ok = $false; "  MISSING the layer for ${nm}: no game told its first action" }
}
# (what a copy's action could not take or do, PLAN step 6: each line names where a copy's action may have stalled.
# A refused request is a FAIL: the copy did not run what its owner asked. The rest are listed to be read)
$refused = @(Select-String -Path $logs.A, $logs.B -Pattern 'act: a request from \S+ refused by check' -ErrorAction SilentlyContinue)
if ($refused) { $ok = $false; "  FAIL requests the copies' game refused: $($refused.Count)"; $refused | Select-Object -First 10 | ForEach-Object { "    $($_.Line.Trim())" } }
$listed = @(
    @{n = 'forms not carried (the owner told a stop instead)'; p = "act: .* is in form '[^']*', which is not carried"},
    @{n = "copies' calls the game answered 2 (the copy has no object for that slot)"; p = "act: the copy \S+'s slot \d+ is asked for .*the call answered 2,"},
    @{n = "copies' calls the game answered 3 (the slot took a request this frame already; known from step 3 for a copy in its calc's reduced body, R33; counted only)"; p = "act: the copy \S+'s slot \d+ is asked for .*the call answered 3,"; quiet = 1},
    @{n = "copies' controllers given their owner's move state"; p = "act: the copy \S+'s controller is in move state"},
    @{n = 'node classes a copy ticked that were turned away'; p = 'act: a copy in verb \d+ ticks a node of class .*: turned away'},
    @{n = "engine calls refused under a copy's action"; p = 'act: the copy \S+ in verb \d+: .* refused, from'},
    @{n = "held things a copy let go of as its owner's had (slot 7 is a helmet)"; p = "equip: the copy \S+ lets go of its"},
    @{n = "copies given a held thing their owner's had"; p = 'equip: the copy \S+ is given'}
)
foreach ($x in $listed) {
    $m = @(Select-String -Path $logs.A, $logs.B -Pattern $x.p -ErrorAction SilentlyContinue)
    "  $($x.n): $($m.Count)"
    $m | Select-Object -First $(if ($x.quiet) { 0 } else { 6 }) | ForEach-Object { "    $(if ($_.Path -eq $logs.A) { 'A' } else { 'B' }): $($_.Line.Trim())" }
}
# (the gates of step 5 and its switch-over in step 6.1: for act_default's names a left-out replay that had something to
# make is a FAIL, as in step4a_run.ps1; with -Layered a name outside them keeps its replays, so none of these is its)
# (an engine call refused under a copy's action is the copy's own act of the shared world, which its owner's game
# makes and the sync carries (PLAN.md step 2): judged by whether it was carried. A Shooter's prepare, shoot or sleep:
# the shot replay (coop_enemy_shot.c) makes each the owner's game states, so every owner's shot stated in one game
# must be made on its copy in the other. The lifter's throw: a copy's lifter holds nothing (a copy never lifts,
# coop_enemy_copy.c en_copy_hook), and what its owner threw is an enemy or an object whose own sync moves it.
# OneShotEquipmentUserRequestChangeState's draw or put-away: the draw replay makes the owner's from its stated word
# (coop_enemy_copy.c en_copy_precalc; the checker's "draws" judges it). Any other refused call is not carried by
# anything here and FAILs. PLAN.md step 6.2's moblin and seniors runs)
$refusedCalls = @(Select-String -Path $logs.A, $logs.B -Pattern 'act: the copy \S+ in verb \d+: (.*) main\+0x[0-9a-f]+ refused, from' -ErrorAction SilentlyContinue)
$carried = "the Shooter's prepare|a Shooter's shoot|a Shooter's sleep|the lifter's throw|OneShotEquipmentUserRequestChangeState's draw or put-away"
# (a drop or throw record (main+0x1b738e4, main+0x1b73be4): the owner's game tells each let-go or throw of an enemy it
# runs at once (coop_enemy_loot.c en_loot_hook, coop_enemy_copy.c en_equip_event), and the copy lets go of or throws
# its own held thing as its owner's did. So a copy's refused record is carried when the same copy, in its own game,
# let go of or threw a held thing as its owner's within $dropWindowS of the refusal; one it did not FAILs. The log lines
# carry no time, so each is stamped by the session clock of the enemy sync's last "pos:" line before it (one about
# every 20 ms while enemies run). In net-builder's build\net-stop the archer copy's let-go came 0.36 s after its refused
# drop record. This judges the hand alone: the loose weapon the owner's game let fall reaches the other game by the
# object mirror, which sync_audit.py's loot-missing judges)
$dropKinds = "the drop record|the throw record"
$dropWindowS = 1.0
$posStamps = @{}   # (per log: the line numbers and session-clock ns of its "pos:" lines, in order)
function StampAt($path, [int]$line) {
    if (-not $posStamps.ContainsKey($path)) {
        $ls = New-Object System.Collections.Generic.List[int]; $ns = New-Object System.Collections.Generic.List[double]
        foreach ($m in @(Select-String -Path $path -Pattern 'coop: en: pos: (\d+) ' -ErrorAction SilentlyContinue)) { $ls.Add($m.LineNumber); $ns.Add([double]$m.Matches[0].Groups[1].Value) }
        $posStamps[$path] = @{ l = $ls.ToArray(); ns = $ns.ToArray() }
    }
    $s = $posStamps[$path]; $i = [Array]::BinarySearch($s.l, $line)
    if ($i -lt 0) { $i = (-bnot $i) - 1 }
    if ($i -lt 0) { return $null }
    return $s.ns[$i]
}
$dropCarried = @($refusedCalls | Where-Object { $_.Matches[0].Groups[1].Value -match "^($dropKinds)$" } | Where-Object {
        $copy = if ($_.Line -match 'act: the copy (\S+) in verb') { $Matches[1] } else { '' }
        $t0 = StampAt $_.Path $_.LineNumber
        $path = $_.Path
        $copy -and $null -ne $t0 -and @(Select-String -Path $path -Pattern "equip: the copy $copy (lets go of|throws) its \S+ \(slot \d+\)" -ErrorAction SilentlyContinue | Where-Object {
                $t1 = StampAt $path $_.LineNumber
                $null -ne $t1 -and [math]::Abs($t1 - $t0) -le $dropWindowS * 1e9
            }).Count
    })
"  refused drop or throw records of a copy that its own game carried by its owner's let-go (EQUIP) within $dropWindowS s: $($dropCarried.Count)"
$uncarried = @($refusedCalls | Where-Object { $_.Matches[0].Groups[1].Value -notmatch "^($carried)$" -and $dropCarried -notcontains $_ })
if ($uncarried) { $ok = $false; "  FAIL engine calls refused under a copy's action that nothing carries: $($uncarried.Count)"; $uncarried | Select-Object -First 6 | ForEach-Object { "    $($_.Line.Trim())" } }
# (each owner's stated shot judged on its copy, shot by shot, by tools/coop/shot_replay.py: only while its enemy stood
# within check.py's 60 m of the copy's game's Link, and made only where the copy's call answered 1; the lead's
# decision after survey's beh-e1b-one-hand, whose copies 117 to 178 m off made none of their owners' shots)
# Its exit code decides: 0 judged and made, 1 FAIL, 2 NOT JUDGED (nothing within reach, a record of a build whose
# shot lines cannot be paired, or more of its shoots left not judged than its NJ_SHARE and NJ_KEY allow); anything
# else, or no line of output, is a crash of the judge and FAILs.
if ($refusedCalls.Count -gt $uncarried.Count) {
    $sr = @(& $py (Join-Path $PSScriptRoot 'shot_replay.py') $logs.A $logs.B)   # (its traceback, if any, on the console: 2>&1 would stop this script under 'Stop')
    $src = $LASTEXITCODE
    $sr
    if ($src -eq 1) { $ok = $false }
    elseif ($src -eq 2) { $unjudged += 'the shot replay (no shot within reach, shot lines that cannot be paired, or too many shoots not judged)' }
    elseif ($src -ne 0 -or -not ($sr -match 'shot replay')) { $ok = $false; "  FAIL the shot replay's judge did not run (exit $src, $($sr.Count) lines of output)" }
}
$dropped = @(Select-String -Path $logs.A, $logs.B -Pattern 'coop: en: (arm|fx|equip): step 5: ' -ErrorAction SilentlyContinue)
"  replays the layer's names leave out that had something to make: $($dropped.Count)"
if ($dropped) { $ok = $false; $dropped | Select-Object -First 10 | ForEach-Object { "    $($_.Line.Trim())" } }
# (each game's frame rate, a line a minute: the checker's lag, stutter and phase are measured per record and were
# not judged in step 3's second gate run at 32 to 34 fps. PLAN step 6.1's third west run fell to 46 then 25 fps in both
# games, against 52 to 54 in the step 4a runs. Shown, not judged: the lead reads it with the checker's report)
foreach ($g in 'A', 'B') {
    Lines $g 'frametime: 60 s: .* mean ([\d.]+) fps' | ForEach-Object { "  $g frame rate: $($_.Line.Substring($_.Line.IndexOf('frametime:')).Trim())" }
}
# (PLAN step 6.2, the Moblins' lift and throw: every Liftable's state change in the game that runs it, the copies' own,
# and the copies left thrown in their game whose thrown attack was ended (coop_enemy_copy.c lift_let_go). A throw is
# the Moblin's AI's choice: a run where no enemy's Liftable reached the thrown state (6) is NOT JUDGED on it. Its
# pass: the checker's blows by a thrown body in a game that does not run it, which name the thrower and so count
# below, are 0)
if ($Moblin) {
    $own = @(Select-String -Path $logs.A, $logs.B -Pattern 'coop: en: lift: \S+ [0-9a-f]+ \(run here\): its Liftable state (-?\d+) -> (-?\d+)' -ErrorAction SilentlyContinue)
    $lifts = @($own | Where-Object { $_.Matches[0].Groups[2].Value -match '^[234]$' }).Count
    $throws = @($own | Where-Object { $_.Matches[0].Groups[2].Value -eq '6' }).Count
    "  lifts (a Liftable bound) and throws (thrown) in the game that runs the body: $lifts, $throws"
    $own | Select-Object -First 8 | ForEach-Object { "    $(if ($_.Path -eq $logs.A) { 'A' } else { 'B' }): $($_.Line.Trim())" }
    foreach ($x in @(
        @{n = "copies' own Liftable states"; p = 'coop: en: lift: the copy \S+ \S+: its Liftable state'},
        @{n = "copies thrown in their game while their owner's was not: thrown attack ended"; p = 'coop: en: lift: the copy .* its thrown attack ended'},
        @{n = "copies' lifters asked to let fall (a lift that outlived a hand-over)"; p = 'coop: en: lift: the copy .* asked to let it fall'},
        @{n = "lifts refused (a body or a lifter that is a copy here)"; p = 'coop: en: lift: the lift of .* refused'})) {
        $m = @(Select-String -Path $logs.A, $logs.B -Pattern $x.p -ErrorAction SilentlyContinue)
        "  $($x.n): $($m.Count)"
        $m | Select-Object -First 6 | ForEach-Object { "    $(if ($_.Path -eq $logs.A) { 'A' } else { 'B' }): $($_.Line.Trim())" }
    }
    if (-not $throws) { $unjudged += 'a lift and throw (no enemy was thrown)'; "  NOT JUDGED a lift and throw: no Liftable reached the thrown state in either game" }
    # (the thrown copy's attack is ended only for a copy its game left thrown, at a hand-over in a throw's flight: a run
    # with throws and no such line did not try the fix)
    elseif (-not @(Select-String -Path $logs.A, $logs.B -Pattern 'coop: en: lift: the copy .* its thrown attack ended' -ErrorAction SilentlyContinue).Count) {
        $unjudged += "the end of a thrown copy's attack (no copy was left thrown by a hand-over)"; "  NOT JUDGED the end of a thrown copy's attack: no copy was left in the thrown state while its owner's was not"
    }
    $left = @(Select-String -Path $logs.A, $logs.B -Pattern 'coop: en: lift: the copy .* its thrown attack left as it is' -ErrorAction SilentlyContinue)
    "  copies thrown in their game whose owner's Liftable was thrown too or not stated (left): $($left.Count)"
    $left | Select-Object -First 6 | ForEach-Object { "    $(if ($_.Path -eq $logs.A) { 'A' } else { 'B' }): $($_.Line.Trim())" }
}
$fatal = @(Select-String -Path $logs.A, $logs.B -Pattern 'FATAL' -ErrorAction SilentlyContinue | ForEach-Object { $_.Line })
if ($fatal) { $ok = $false; $fatal | ForEach-Object { "  FATAL: $_" } }

# (a Link knocked off the place after the fight, from its world's 85 s: the blows and both games' swings have been
# recorded, and the record up to 3 s before the fall is judged, the checker on a copy of it cut there; the pause cases
# are read from the logs as before. The eighth survey: at Golem_Little and Treant B was struck some ten times and
# pushed off the -z edge at its 101 and 97 s, after A's second pause, and both runs were NOT JUDGED. A fall before
# that leaves the run NOT JUDGED, as the copies were then judged far below the Links for most of the fight)
$cutLine = & $py -c @'
import json, sys
late, cut, who, early = float(sys.argv[3]), None, [], False
for g, d in (('A', sys.argv[1]), ('B', sys.argv[2])):
    try: f = open(d + '/logs/check.jsonl')
    except OSError: continue
    snaps = []
    for l in f:
        try: s = json.loads(l)
        except ValueError: continue
        if s.get('k') == 's' and s.get('links'): snaps.append(s)
    first = next((s for s in snaps if s.get('world', 0) >= 30), None)
    if not first or snaps[-1]['links'][0][1] >= first['links'][0][1] - 15: continue
    s = next(s for s in snaps if s.get('world', 0) >= first['world'] and s['links'][0][1] < first['links'][0][1] - 15)
    if s['world'] < late: early = True
    cut = s['t'] if cut is None else min(cut, s['t'])
    who.append('%s at its %.0f s' % (g, s['world']))
if early: print('early')
elif cut is not None: print('%.3f %s' % (cut, ', '.join(who)))
'@ $aDir $bPath 85
$cutAt = $null
$cDirA = $aDir; $cDirB = $bPath
if ($cutLine -and "$cutLine" -ne 'early') {
    $parts = "$cutLine" -split ' ', 2
    $cutAt = [double]$parts[0]
    $cutRoot = Join-Path $root "$keepRel\_cut"
    & $py -c @'
import json, os, shutil, sys
cut = float(sys.argv[1]) - 3.0
for src, dst in ((sys.argv[2], sys.argv[4]), (sys.argv[3], sys.argv[5])):
    os.makedirs(dst + '/logs', exist_ok=True)
    for n in ('totk.log', 'audit.jsonl'):
        if os.path.exists(src + '/logs/' + n): shutil.copy(src + '/logs/' + n, dst + '/logs/' + n)
    with open(src + '/logs/check.jsonl') as f, open(dst + '/logs/check.jsonl', 'w') as o:
        for l in f:
            try: t = json.loads(l).get('t', 0)
            except ValueError: continue
            if t < cut: o.write(l)
'@ $cutAt $aDir $bPath (Join-Path $cutRoot 'A') (Join-Path $cutRoot 'B')
    $cDirA = Join-Path $cutRoot 'A'; $cDirB = Join-Path $cutRoot 'B'
    "  a Link fell after the fight ($($parts[1])): the checker judges the record up to 3 s before the fall"
}
$audit = & $py (Join-Path $PSScriptRoot 'sync_audit.py') (Join-Path $aDir 'logs\audit.jsonl') (Join-Path $bPath 'logs\audit.jsonl')
$audit_rc = $LASTEXITCODE
$check = & $py (Join-Path $PSScriptRoot 'check.py') $cDirA $cDirB
$check_rc = $LASTEXITCODE
"  audit: rc $audit_rc ($($audit | Select-Object -Last 1))"
"  checker: rc $check_rc ($($check | Select-Object -Last 1))"
if ($audit_rc -ne 0) { $ok = $false }
# (the checker's findings judged here are those naming an enemy of the Bokoblin line: $family's prefixes, act_default's
# names among them. Another family's (a Moblin, a Golem's parts) runs on its replays as before and is a
# follow-up of its own (PLAN step 6): listed, not counted. The checker's own verdict stays above. A finding naming no
# enemy, other than the two counts that the named lines below make up, is counted)
$prefixes = $counted -split ','
# (an animal named with its sync id, an insect or a horse, is another family's: Golem's only
# finding was two insects missing in B 57 and 59 m off, and with no Enemy_ in it the run read "the checker failed and
# named nothing", build/night-moves/Golem, the lead, 2026-11-26)
# (animals only, check.py an_class's: an Animal_ name, or a GameRomHorse that is not its saddle or reins. A toured enemy's
# own weapon, arrow, part or held thing missing in one game stays that run's own, counted, the lead's review of d0cf305a6)
$actorRe = '\b(Animal_[A-Za-z0-9_]+|GameRomHorse(?!Saddle|Reins)[A-Za-z0-9_]*) [pr]?[0-9a-f]{8,16}\b'
function IsOurs($name) { [bool]@($prefixes | Where-Object { $_ -and $name.StartsWith($_) }).Count }
# (fail-safe, the lead's re-review of 02963318e: an actor is an animal only when it is proved one, and a line goes under
# other families only when every actor in it is; anything not proved keeps the line counted)
# (check.py an_class, the same rules: None for anything not an animal)
function AnClass($n) {
    if ($n -match '^GameRomHorse') { if ($n -match '^GameRomHorse(Saddle|Reins)') { return $null }; return 'horse' }
    if ($n -notmatch '^Animal_') { return $null }
    if ($n -match '_Swarm$') { return 'swarm' }
    if ($n -match '^Animal_(Horse|Donkey)_') { return 'scenery' }
    if ($n -match '^Animal_Fish') { return 'fish' }
    if ($n -match '^Animal_(Insect|UnderInsect)') { return 'insect' }
    if ($n -match '^Animal_SkyCassowary') { return 'land' }
    if ($n -match '^Animal_(LittleBird|Crow|Gull|Pigeon|Hawk|Heron|WildDuck|Ptarmigan|Sky)') { return 'bird' }
    return 'land'   # (check.py's land animals and its "other": a kind that may be ridden)
}
# (an insect, a bird, a fish or a swarm carries no rider; a horse or a land animal may: it is known unridden only by
# its id joined to check.py enemy_mounts's "  rides: <rider> <id> on <mount id>")
$noRider = @('insect', 'bird', 'fish', 'swarm')
# (what an enemy rode. The record's ids, check.py ident, are p<hash16> for a placement and r<hash16> for a run-time
# spawn, the mount line's %016llx of e->id.a the same 16 digits: night-moves/Bokoblin_Bone's r00000000c558df20 is the
# mount log's GameRomHorse04 00000000c558df20. An a<addr> id is an actor's address, joined to nothing. Known only with
# the mount sync on in both games)
$rideOf = @{}
$ridesKnown = [bool]@($check | Where-Object { $_ -match '^Enemies on a mount .*the mount sync on in A: yes, in B: yes\):' }).Count
foreach ($l in $check) { if ($l -match '^  rides: (\S+) ([0-9a-f]{16}) on ([0-9a-f]{16})$') { $rideOf[$Matches[3]] = $Matches[1] } }
function OtherAnimal($name, $id) {
    # (a proved animal of another family's: one that carries no rider, or a horse or land animal whose id joins the
    # rides lines and that the toured family does not ride. Open: what an enemy holds or swallows is not in the record,
    # so an animal the toured family holds is not told apart from a free one; no night record has one, survey-coverage.md)
    $c = AnClass $name
    if (-not $c) { return $false }
    if ($noRider -contains $c) { return $true }
    if (-not $ridesKnown -or "$id" -notmatch '^[pr]([0-9a-f]{16})$') { return $false }
    $r = $rideOf[$Matches[1]]
    return -not ($r -and (IsOurs $r))
}
function Ours($line) {
    # (a thing its shooter or maker made, by check.py's own attribution, "its shooter <name> ..." or "made by <name> (its
    # parent by the relation ...)": the family's own when that one is, whatever the thing's name. Zombie_Boss's own
    # bullets, Enemy_Zombie_Bullet woken in one game only, "its shooter Enemy_Zombie_Boss_Junior (by the relation, ...)",
    # were listed as another family's, build/night-moves/Zombie_Boss, the lead, 2026-11-26)
    foreach ($mk in [regex]::Matches($line, '(?:its shooter|made by) (\S+)')) {
        if (IsOurs $mk.Groups[1].Value) { return $true }
    }
    # (a count line of check.py with its actors, " (of: <name> <id>, ...)": judged by every one of them; one cut short
    # at 12 by "...", with actors not shown, counts always)
    if ($line -match '\(of: (.*?)(, \.\.\.)?\)\s*$') {
        if ($Matches[2]) { return $true }
        foreach ($it in @($Matches[1] -split ', ')) {
            if ($it -notmatch '^(\S+) (\S+)$' -or -not (OtherAnimal $Matches[1] $Matches[2])) { return $true }
        }
        return $false
    }
    # (a census line's "maker not known; the nearest enemy then <name> <id>" is a guess, not an actor of the line: the
    # thing made decides. night-moves/Chuchu's Item_Fruit_I made in A only went under other families by the Ice Chuchu
    # nearest it)
    $line = $line -replace 'the nearest enemy then \S+ [pr]?[0-9a-f]{8,16}', 'the nearest enemy then (a guess)'
    $m = [regex]::Match($line, 'Enemy_\S+')
    if ($m.Success) { return (IsOurs $m.Value) }   # (a line naming an enemy: that enemy's family's, as before)
    # (no enemy named: every actor in it must be a proved animal of another family's. A name with its id, then every
    # other name of the actor form, Word_Word or GameRomHorse..., or a thing's own name (an arrow, a bullet, a bomb).
    # The effect keys after check.py's "never did:" are values, not actors, and are left out first; nothing else is)
    $body = $line -replace 'never did: .*$', ''
    $anim = 0
    foreach ($mk in [regex]::Matches($body, '\b([A-Za-z][A-Za-z0-9_]*) ([pra]?[0-9a-f]{8,16})\b')) {
        if (-not (OtherAnimal $mk.Groups[1].Value $mk.Groups[2].Value)) { return $true }
        $anim++
    }
    $rest = $body -replace '\b[A-Za-z][A-Za-z0-9_]* [pra]?[0-9a-f]{8,16}\b', ''
    if ($rest -match '\b\w*(Arrow|Bullet|Bomb)\w*\b') { return $true }
    # (a bare name, with no id: an animal only if an_class says so and it carries no rider; a horse or land animal
    # named bare is not known unridden, and any other name, a Zonai device, a Gloom hand, an Armor_, Fx_ or Magic_ one,
    # a part, keeps the line counted)
    # (a bare horse has no "_" in its name, GameRomHorse04: matched apart, and it keeps the line counted)
    foreach ($mk in [regex]::Matches($rest, '\b(?:[A-Z][A-Za-z0-9]*_[A-Za-z0-9_]+|GameRomHorse\w*)\b')) {
        $c = AnClass $mk.Value
        if (-not $c -or $noRider -notcontains $c) { return $true }
        $anim++
    }
    if ($anim) { return $false }
    return $null
}
$top = $true; $inFail = $false; $named = @()
foreach ($l in $check) {
    if ($l -match '^Every frame') { $top = $false }
    if ($l -match '^FAIL:') { $inFail = $true; continue }
    if ($top -and ($l -match '^  [a-z]+ +Enemy_' -or $l -match ('^  [a-z]+ +' + $actorRe)) -and $l -notmatch '^  far ') { $named += $l }   # (a difference held two seconds)
    elseif ($l -match 'had no attack armed' -and $l -match 'Enemy_') { $named += $l }        # (a copy's blow with its owner unarmed)
    elseif ($inFail -and $l -match '^  ') {
        if ($l -match 'Enemy_' -or $l -match $actorRe) { $named += $l }
        elseif ($l -notmatch 'differences held two seconds|blows of an enemy on a Link while its owner had no attack armed') { $named += "  (no enemy named) $($l.Trim())" }
    }
}
$mineF = @($named | Where-Object { (Ours $_) -ne $false })
$otherF = @($named | Where-Object { (Ours $_) -eq $false })
"  checker findings on the layer's names (counted): $($mineF.Count)"
$mineF | ForEach-Object { "    $($_.Trim())" }
"  checker findings on other families (follow-ups, not counted): $($otherF.Count)"
$otherF | ForEach-Object { "    $($_.Trim())" }
if ($check_rc -ne 0 -and $mineF.Count) { $ok = $false }
if ($check_rc -eq 2 -and -not $mineF.Count -and -not $otherF.Count) {
    # (check.py's NOT JUDGED, exit 2, with no finding named: not judged, never a fail; the lead's review of 2622ab082)
    $unjudged += 'the checker (check.py NOT JUDGED)'; "  (the checker did not judge the run and named nothing: NOT JUDGED)"
} elseif ($check_rc -ne 0 -and -not $mineF.Count -and -not $otherF.Count) { $ok = $false; "  (the checker failed and named nothing: counted)" }
# (each new name: the copies the checker judged, frame by frame against their owner, and in which direction. Step 5's
# rule for "played": a copy the checker judged. MISSING when none was: that name was not exercised)
# (only the "Every frame" section: the draws section names enemies the same way)
# (a placement's key, p..., or a run-time spawn's, r...: the Evermeans the Treant Dummies make at a Link's approach are
# spawns, judged frame by frame under r keys, and the sixth survey's Treant run was MISSING here with three of them judged)
$frames = @(); $in = $false
foreach ($l in $check) { if ($l -match '^Every frame') { $in = $true } elseif ($l -match '^\S') { $in = $false } elseif ($in) { $frames += $l } }
$judged = @($frames | Select-String -Pattern '^  (Enemy_\S+) ([pr][0-9a-f]+) \(run by ([AB])\)')
foreach ($nm in $pl.names) {
    # (a name ending in * stands for every name it begins: tools\coop\survey.ps1's "any copy of the family")
    $j = @($judged | Where-Object { $v = $_.Matches[0].Groups[1].Value; if ($nm.EndsWith('*')) { $v.StartsWith($nm.TrimEnd('*')) } else { $v -eq $nm } })
    if (-not $j) { $ok = $false; "  MISSING a judged copy of ${nm}: the checker compared none against its owner"; continue }
    $by = ($j | ForEach-Object { "$($_.Matches[0].Groups[2].Value) run by $($_.Matches[0].Groups[3].Value)" }) -join '; '
    "  ok   judged copies of ${nm}: $by"
}
# (a name the place likely has but its placement does not settle: the flagged Senior at seniors, a Dark if the level
# sensor makes it one in this save. Listed, not required)
foreach ($nm in @($pl.mopt | Where-Object { $_ })) {
    $j = @($judged | Where-Object { $_.Matches[0].Groups[1].Value -eq $nm })
    "  judged copies of $nm (not required: the place's flagged placement): $(if ($j) { ($j | ForEach-Object { "$($_.Matches[0].Groups[2].Value) run by $($_.Matches[0].Groups[3].Value)" }) -join '; ' } else { 'none' })"
}
# (the checker's lines that name a new name, apart from the rest: a finding on another name is its replays')
$newpat = ($pl.names | ForEach-Object { if ($_.EndsWith('*')) { [regex]::Escape($_.TrimEnd('*')) + '\S* ' } else { [regex]::Escape($_) + ' ' } }) -join '|'
$named = @($check | Where-Object { $_ -match $newpat })
"  the checker's lines naming the new names: $($named.Count)"
$named | ForEach-Object { "    $_" }
# (where each Link stood just after its put and at the end, from its game's record: a put that sank or fell shows here and in the pictures)
# (single quotes only: Windows PowerShell 5.1 does not escape a double quote in a native command's argument)
$where = & $py -c @'
import json, sys
for g, d in (('A', sys.argv[1]), ('B', sys.argv[2])):
    try: f = open(d + '/logs/check.jsonl')
    except OSError: print('  %s: no record' % g); continue
    first = last = None
    for l in f:
        try: s = json.loads(l)
        except ValueError: continue
        if s.get('k') == 's' and s.get('world', 0) >= 30 and s.get('links'):
            first = first or s
        if s.get('k') == 's' and s.get('links'): last = s
    for what, s in (('first after 30 s, its put done', first), ('last', last)):
        if s: print('  %s: its Link at world %.0f s: %s (%s)' % (g, s['world'], ' '.join('%.1f' % v for v in s['links'][0]), what))
    if first and last and last['links'][0][1] < first['links'][0][1] - 15:
        f.seek(0)
        for l in f:
            try: s = json.loads(l)
            except ValueError: continue
            if s.get('k') == 's' and s.get('links') and s.get('world', 0) >= first['world'] and s['links'][0][1] < first['links'][0][1] - 15:
                print('  FELL %s: its Link fell %.0f m below its place at world %.0f s' % (g, first['links'][0][1] - last['links'][0][1], s['world']))
                break
'@ $aDir $bPath
# (after the fight, judged up to it above: listed as such, not as a FELL; no line may begin "FELL" in any case, as -match ignores it)
if ($null -ne $cutAt) { $where = @($where | ForEach-Object { $_ -creplace '^  FELL ', '  after the fight, fallen: ' }) }
$where
# (a Link knocked off the place: the copies are then judged far below both Links, not in the fight; PLAN.md step 6.1's
# plateau run, where both Links fell 89 m and the rest of the run judged the clips of enemies 30 m off horizontally)
$fell = @($where | Where-Object { $_ -match '^  FELL ' })
# (a Link that died: a respawn moves it far, which coop_notices.c logs. A case MISSING after it is that, not a sync fault)
foreach ($g in 'A', 'B') { Lines $g 'notices: this Link moved \d+ m after its death' | Select-Object -First 1 | ForEach-Object { "  ${g}'s Link died: $($_.Line.Trim())" } }

$keep = Join-Path $root $keepRel
foreach ($g in @(@{d = $aDir; k = 'A'}, @{d = $bPath; k = 'B'})) {
    if ($Rejudge) { break }   # (the records came from there)
    $to = Join-Path $keep $g.k
    New-Item -ItemType Directory -Force $to | Out-Null
    Copy-Item (Join-Path $g.d 'logs\totk.log'), (Join-Path $g.d 'logs\audit.jsonl'), (Join-Path $g.d 'logs\check.jsonl'), (Join-Path $g.d 'logs\memory.txt') $to -ErrorAction SilentlyContinue
}
New-Item -ItemType Directory -Force $keep | Out-Null
$audit | Set-Content (Join-Path $keep 'audit.txt'); $check | Set-Content (Join-Path $keep 'check.txt')
"  kept in $keepRel (audit.txt, check.txt, A, B, shots)"
if ($fell) { "NOT JUDGED: a Link fell off the place (the findings above are listed, not judged)"; exit 2 }
if (-not $ok) { "FAIL"; exit 1 }
if ($unjudged) { "PASS on the rest; NOT JUDGED: $($unjudged -join '; ')"; exit 2 }
"PASS"; exit 0
