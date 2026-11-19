# The enemy survey (docs/coop/PLAN.md, "Survey"): one short scripted two-game fight per overworld enemy family, as the
# sync is today, judged by the reports step6_run.ps1 already runs (check.py for the enemies, sync_audit.py for the
# Links, objects and weather). Each family's run is step6_run.ps1 at the family's place (-PutA, -PutB) with
# survey_a.txt and survey_b.txt: one Earthwake each on the camp save's start spot, both Links put by the group, a
# pause each, B walking in, both swinging, and a second pause each after the fight (so each game pauses once while it
# runs the place's enemies, whichever game claimed them first). Each pause comes 20 s or more after the take-over
# before it (survey_a.txt says why). About 3.2 minutes a family.
#   powershell -ExecutionPolicy Bypass -File tools\coop\survey.ps1 [-Family Lizalfos] [-Plan] [-Rejudge] [-Seconds 160] [-BDir build\v143b]
# -Family runs that one family (its line in the summary is replaced); -Plan prints the list and the planned time and
# runs nothing; -Rejudge runs no game and judges each family's kept records again (step6_run.ps1 -Rejudge).
# The settings of the enemy sync are left at their defaults: no TOTK_COOP_EN_* is set (any in this shell is removed
# first), so the Bokoblin line runs on the action layer and every other family on its replays. A family with "env"
# runs with that setting in both games, and its verdict says so: the Lynel and the Zonau_Robot constructs with the
# distance hand-over off, as their blows push a Link 10 to 40 m from the other in the first seconds of the fight and the
# hand-over then moves them to the nearer Link between the pauses, so a pause found the pausing game running none in
# four runs and more. The pauses' own hand-over is judged there as everywhere; the distance hand-over is judged at the
# other families' places. The Aerocuda (Toby) with the rule that leaves a copy's lost life unsent when this player
# struck nothing in the 2 s before, off by default: without it the life its copy loses to the barrel it carries is sent
# to its owner as this player's hit, and it died before either pause in four runs.
# Each family's records (both logs, audits, check.jsonl, the reports, the pictures and step6_run.ps1's output as
# run.txt) are kept in build\survey\<family>; one line per family goes to build\survey\summary.txt:
#   family | place | verdict (PASS, FAIL or NOT JUDGED, and why) | counted findings by kind | other families' findings
#   | refused calls | FATAL
# A finding counts when it names one of the family's names (the entry's prefixes), as step6_run.ps1 counts the
# Bokoblin line's; another family's finding at the place is that family's, listed in its run.txt. A run that did not
# exercise the family (a put that gave up or fell, no judged copy of the family, no pause judged, an Earthwake broken
# off) is NOT JUDGED, not FAIL: that says the place or the script missed, not the sync. So is a run where a Link fell
# off the place (step6_run.ps1's FELL line): its counted findings are listed in the verdict, not judged, as step6_run.ps1
# lists them (a fall from that game's 85 s on, after the swings, step6_run.ps1 judges on the record before it). A family with "stands" (it stays on its spot as the game runs it: a Like Like) is judged
# without a copy that moved: check.py's NOT JUDGED for that alone ("no enemy copy moved enough") gives "PASS standing"
# when the record shows the fight (an owner's armed frames that its copy armed too, 95 % or more, or blows on a Link
# that were all shots) and each of the family's copies stood within 0.5 m of its owner (error p95). Lag and stutter
# are then not measured, and the verdict says so.
#
# The places: placements read from the map's Banc files (Banc/MainField, the surface tiles, the sky islands and, for
# Zombie_Boss, one cave) of the
# extracted 1.4.3 RomFS. Only placements without IsLevelSensorTarget (step6_run.ps1 says why), and none with a
# Presence. A Presence was first taken as present with IsNegation true ("until a quest is done"); the first run (on
# bf7ae5cb) showed the opposite for SageOfGerudo_IsCompleted_Exp: at the first Gibdo place the three Gibdos with
# IsNegation true never appeared, nor the Moth Gibdos at theirs, while two Bokoblin_Senior and three Lizalfos with
# IsNegation false on the same flag did. The camp save is read from that as past the Gerudo sage's quest [read from
# the run, not from the save]. Each A put is 4 m from the named placement (6 to 15 m for the big
# ones, 2.5 m for the Like Like), on its -z side unless an object stands there; B's is 4 m farther and 4 m aside. Each
# put's height is 1 m above the median height of the objects placed within 8 m of the spot, or above the enemy's own
# placement where none are or where that is higher (the Gibdo and Like Like places, set after the first run)
# [guess: no ground height is read; a put that sinks or falls shows in the run's "FELL" line and its pictures]. The
# camp save's hour is morning (its audit's tod about 25400 s, 7:03), so the night-only forms are left to their AllDay
# placements. Desert places (Sandworm, Zombie) are hot by day: a Link without heat gear loses hearts there, and a
# death shows in the run's "Link died" line. The Yiga place is in the Gerudo Highlands at 434 m, its temperature not
# read. The selection scripts and their output are in the shared notes of the
# sessions that built this (survey-scripts: scan.py, final.py, final.txt), not in the repository.
param([string]$Family = '', [int]$Seconds = 160, [string]$BDir = 'build\v143b', [switch]$Plan, [switch]$Rejudge)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
Set-Location $root

# Each family: place (where, in words), the two puts (x,y,z), the names that must have a judged copy (a name ending
# in * stands for every name it begins), and the prefixes whose findings count. "seen" says what a run has shown there.
$families = @(
    @{f = 'Bokoblin'; place = 'west camp -447 132 622 (E-5): Middle p965c2117291356fd, a Dark, six Juniors; a Moblin'; a = '-445.8,133.3,609.8'; b = '-450.6,133.5,610.6'; names = 'Enemy_Bokoblin_Middle'; counted = ''; seen = 'step6_run.ps1 west, passed in PLAN step 6.1'}
    @{f = 'Bokoblin_Boss'; place = 'F-7 567 200 2396: Boss_Middle p918d1c899f92b6ec with four Middles and an Armor_Middle'; a = '565.6,201.3,2401.6'; b = '569.6,201.3,2405.6'; names = 'Enemy_Bokoblin_Boss_*'; counted = 'Enemy_Bokoblin_Boss_'}
    @{f = 'Bokoblin_Bone'; place = 'F-2 740 285 -2395 (the Lost Woods): three Bone_Junior_AllDay (p611e5d4135541238) and a Moriblin_Bone'; a = '738.9,285.9,-2399.0'; b = '742.9,286.1,-2403.0'; names = 'Enemy_Bokoblin_Bone_*'; counted = 'Enemy_Bokoblin_Bone_'}
    @{f = 'Moriblin'; place = 'moblin camp -445 127 1120 (E-6): Moriblin_Middle pe2251e4b7545f750 and seven Bokoblin_Middles'; a = '-442.5,128.3,1125.3'; b = '-448.1,128.3,1125.1'; names = 'Enemy_Moriblin_Middle'; counted = 'Enemy_Moriblin_Junior,Enemy_Moriblin_Middle,Enemy_Moriblin_Senior,Enemy_Moriblin_Dark'; seen = 'step6_run.ps1 moblin, layered (PLAN step 6.2); here at the defaults, on its replays'}
    @{f = 'Moriblin_Bone'; place = 'F-2 208 282 -2273 (the Lost Woods): two Moriblin_Bone_Junior_AllDay (pf80db3508f00d769), three Bokoblin_Bone'; a = '206.9,282.4,-2277.2'; b = '210.9,282.2,-2281.2'; names = 'Enemy_Moriblin_Bone_*'; counted = 'Enemy_Moriblin_Bone_'}
    @{f = 'Lizalfos'; place = 'I-6 3803 433 1675: Middle p6bcefb771e62ef3c, a Guard_Middle and an Ice'; a = '3801.9,434.7,1671.0'; b = '3805.9,433.3,1667.0'; names = 'Enemy_Lizalfos_*'; counted = 'Enemy_Lizalfos_'}
    @{f = 'Horablin'; place = 'H-6 2232 144 1524: two Horablin_Junior (p5b0fd99a96917dff), hanging under a rock shelf; both Links put on the floor below them, 2.7 m apart, where B stood in the second run while they fought (each armed 24 frames; three blow contacts, one a thrown thing): put on the shelf at their own height, both Links stood above them and no fight came in the sixth run'; a = '2234.5,132.2,1516.3'; b = '2235.1,132.2,1513.7'; names = 'Enemy_Horablin_*'; counted = 'Enemy_Horablin_'}
    @{f = 'Lynel'; place = 'D-4 -1554 215 -139: Lynel_Junior pbba5089292f5b303, alone, facing +z; both Links put 8 m in front of it, B 2.5 m beside A (put 12 m behind it, it walked off unseeing in the second run; with B 4 m behind A, the distance hand-over gave it back to A after each pause that gave it to B, in the sixth run)'; a = '-1555.1,215.6,-130.5'; b = '-1552.6,215.6,-130.5'; names = 'Enemy_Lynel_*'; counted = 'Enemy_Lynel_'; env = 'TOTK_COOP_EN_HANDOVER=0'}
    @{f = 'Giant'; place = 'E-3 -742 187 -1263: Giant_Junior (Hinox) p9e17d1551063fd24, alone'; a = '-743.8,188.1,-1272.8'; b = '-739.8,188.1,-1276.8'; names = 'Enemy_Giant_*'; counted = 'Enemy_Giant_Junior,Enemy_Giant_Middle,Enemy_Giant_Senior'}
    @{f = 'Golem'; place = 'J-2 4063 256 -2973: Golem_Junior (Talus) p4eacdd6cc5cfa8b0, alone'; a = '4061.2,256.8,-2982.9'; b = '4065.2,256.5,-2986.9'; names = 'Enemy_Golem_Junior'; counted = 'Enemy_Golem_Junior,Enemy_Golem_Middle,Enemy_Golem_Senior,Enemy_Golem_Fire,Enemy_Golem_Ice'}
    @{f = 'Golem_Fort'; place = 'cliff lookouts -110 145 798 (E-5): Golem_Fort_A pc8344ccd6156d492 6 m from two Guard_Junior_Cliff'; a = '-110.7,144.8,798.2'; b = '-111.7,145.3,800.4'; names = 'Enemy_Golem_Fort_A'; counted = 'Enemy_Golem_Fort_A'; seen = 'step6_run.ps1 cliff: the Golem woke and was judged (PLAN step 6.1)'}
    @{f = 'Golem_Little'; place = 'B-3 -3643 292 -1121: four Golem_Little (Pebblit, p498e1ab6c1f9d2d0); both Links put on the Pebblits'' +z side, 16 to 20 m from the -z drop (put at its edge, B was struck off it at its 26 s in the fifth run and fell 112 m; 4 m beyond, 98 m in the second); A where a Pebblit and A stood in the fifth run, B by the placed objects at -3643 295 -1105 [guess: the ground +z of -1102 is not read]'; a = '-3641.5,295.1,-1108.0'; b = '-3645.0,296.1,-1104.5'; names = 'Enemy_Golem_Little*'; counted = 'Enemy_Golem_Little'}
    @{f = 'Sandworm'; place = 'A-7 -4797 133 2800 (desert): Sandworm (Molduga) p0a00113ed5e79610, on a rail; B put 2.5 m beside A (put 4 m off, the Links stood 30 to 90 m apart in the fifth run once its jumps had thrown them, and the Molduga went to the nearer Link four times, so neither game ran it at its pause) [guess: a jump that throws the two Links apart still parts them]'; a = '-4798.6,134.2,2786.4'; b = '-4796.1,134.2,2786.4'; names = 'Enemy_Sandworm'; counted = 'Enemy_Sandworm'}
    @{f = 'LikeLike'; place = 'I-7 3222 161 2640: two LikeLike_Plane 26 m apart (p64b650dfeed53553), alone; A put 2.5 m in front of it'; a = '3221.2,162.1,2637.6'; b = '3224.2,162.1,2633.6'; names = 'Enemy_LikeLike_*'; counted = 'Enemy_LikeLike_'; stands = 'a Like Like stays where it is placed'}
    @{f = 'Zombie'; place = 'B-7 -3544 108 2655 (desert), by a Gibdo nest: three Zombie_Junior (Gibdo, p99e735c93f785a2a) with no Presence'; a = '-3545.8,109.5,2650.9'; b = '-3541.8,109.5,2646.9'; names = 'Enemy_Zombie_Junior*'; counted = 'Enemy_Zombie_Junior'}
    @{f = 'Zombie_Boss'; place = 'cave under the desert, Cave_GerudoDesert_0044 -2495 70 3724: two Zombie_Boss_Junior (Moth Gibdo, p5f87d0dae1841936) with no Presence; a CaveMaster_Senior, Chuchus, Keese and Pebblits in the cave'; a = '-2496.1,64.3,3719.5'; b = '-2492.1,64.3,3715.5'; names = 'Enemy_Zombie_Boss_*'; counted = 'Enemy_Zombie_Boss_'}
    @{f = 'Chuchu'; place = 'Great Sky Island 694 1593 1448: two Chuchu_Ice_Junior (p18bd6337a937eaf5), seen in the Zonau_Golem run; a Zonau_Golem_Junior and a CaveMaster within 60 m'; a = '692.3,1593.6,1443.6'; b = '689.3,1593.6,1439.6'; names = 'Enemy_Chuchu_*'; counted = 'Enemy_Chuchu_'}
    @{f = 'Keese'; place = 'F-2 728 290 -2315 (the Lost Woods): three Keese_AllDay (p474785cbbbc9c023), seen in the Bokoblin_Bone run; a Fire Like Like, a Fire Chuchu, an Octorok within 60 m'; a = '726.2,286.6,-2319.1'; b = '730.2,286.8,-2323.1'; names = 'Enemy_Keese*'; counted = 'Enemy_Keese'}
    @{f = 'Wizzrobe'; place = 'D-4 -1558 128 -529: Wizzrobe_Electric p3efd5bbba8516f79, alone'; a = '-1559.4,126.8,-535.0'; b = '-1555.4,126.8,-539.0'; names = 'Enemy_Wizzrobe_*'; counted = 'Enemy_Wizzrobe_'}
    @{f = 'Treant'; place = 'H-7 2368 335 2664: Treant_D_Dummy pd8f591beb2b2e689 and two Treant_Broadleaf_Dummy (Evermeans); a Bokoblin_Senior; both Links put on the +x side, where an Evermean walked in the first run (put on the -x side, A was struck 30 m west in the fifth run, slid off the slope by the cliff wall at 2358 2648 and fell 58 m)'; a = '2379.5,335.4,2657.5'; b = '2382.5,335.5,2653.5'; names = 'Enemy_Treant_*'; counted = 'Enemy_Treant_'}
    @{f = 'Toby'; place = 'H-6 2738 224 1193: Toby_Junior (Aerocuda) pcd315cc9ade95df8, alone'; a = '2736.7,225.0,1197.9'; b = '2740.7,225.0,1201.9'; names = 'Enemy_Toby_*'; counted = 'Enemy_Toby_'; env = 'TOTK_COOP_EN_TEST_SKIP=k'}
    @{f = 'Zonau_Robot'; place = 'G-7 1984 299 2502: two Zonau_Robot_Middle (constructs, p90760799d59e1297); both Links put 10 to 12 m +x of them, by the placed objects at 1994 to 2003 301 2494 to 2499 (on their -x side blows of the constructs pushed both Links off the -x edge near 1974 in the fifth run, 156 m down; B at 1986 2493 was struck off the -z edge in the third) [guess: the +x edge of the island is not read; the objects stop at 2003]; B 3 m +z of A, so its walk at its 60 s (4 m -x, 1.6 m -z) ends where A stood in the seventh run (from 1996.5 2494 it walked into a hole at 1991 2492 and fell 17 m)'; a = '1993.5,301.6,2497.0'; b = '1995.0,301.8,2500.0'; names = 'Enemy_Zonau_Robot_*'; counted = 'Enemy_Zonau_Robot_'; env = 'TOTK_COOP_EN_HANDOVER=0'}
    @{f = 'Zonau_Golem'; place = 'Great Sky Island 816 1670 1456: two Zonau_Golem_Junior (captain constructs, p84e5b7e44c215358)'; a = '814.7,1671.0,1448.5'; b = '818.7,1671.0,1444.5'; names = 'Enemy_Zonau_Golem_*'; counted = 'Enemy_Zonau_Golem_'}
)
# Left out of this pass, and why (PLAN.md "Survey" has the same list).
$leftOut = @(
    'Lizalfos_Bone: no placement on the surface or the sky islands'
    'Giant_Bone: its six surface placements are not AllDay forms, so likely night-only [inferred from the names]; the AllDay ones are in caves and the Depths'
    'Mogurudo (Frox): placed in the Depths only (MinusField); the Molduga is Sandworm, above'
    'Keese_Swarm: all 37 surface placements fly a rail (Rails in each); where the swarm goes along it is not read'
    'Kohga, Assassin_Senior: bosses, placed in the Depths only'
    "Assassin (Yiga): no placement on the surface, the sky islands or in the caves stood as an enemy in the runs. 130 on the surface and 6 in a cave wait on a DisguiseAssassin flag; the nine at E-6 are the Tribune disguise event's and never appeared (first run); the gatekeepers outside the B-6 hideout never appeared either (second run); the others stand with an Npc_Assassin and the cave's or hideout's event"
    'Bee (Enemy_Bee_Swarm): no placement on the surface or the sky islands'
    "CaveMaster (Bubbulfrog): at Cave_GerudoDesert_0044 the CaveMaster_Senior p6d4f284dfe6f6350 was made in neither game in the fifth run, its Links put 4 m from it, nor in that run's Zombie_Boss fight 17 m from it on the cave floor (no record line, no owner line); on the surface place I-4 A fell 582 m into the Depths (second run) [guess: the camp save has it defeated, as a Bubbulfrog does not come back; its flag not read]"
    "Drake (Gleeok): at D-6 the Gleeok stood in Wait on its spot in all three runs and shot from there; its flight never started, and what starts it is not read, so the copy was never judged beyond Wait"
    "Zonau_BlockMaster (Flux Construct): it flew, shot its blocks and was judged moving (lag 70 ms in the third run), but no run judged its fight: the checker records an attack armed only at the SensorHit arm call (main+0x1bf20cc), while its attacks are its blocks, swept as rigid bodies (research enemy R19, F18) [guess: they never make that call; only its flying form's shots were seen], and no block struck a Link in three runs. A follow-up for the record, not the place"
    "Octarock (Octorok): the two Forest Octoroks at H-5 stayed hidden (HideWait) for the whole run in four runs with the Links 5 to 9 m and 12 to 18 m off, in front of them (in the sixth run 18 and 28 degrees off their facing, read from their placement); an Octorok that noticed a Link 38 to 53 m off went back into hiding without a shot (sixth run, the Zonau_Robot place). Its waking is a perception search and a territory check made by native code that the graph files do not hold, and its arming is among the 22 not found, so no place could be made certain"
    'Dragon_*: the four dragons, placed in DeepHole, not fought'
    'Bosses (DungeonBoss*, MiddleBoss*, Ganondorf, PhantomGanon) and enemy parts (arms, heads, weak points, bullets): out of the first pass'
)

$overhead = 35   # (seconds a run takes beyond -Seconds: the reports and the copying; step6_run.ps1's "about 2.8 minutes" at 135)
$todo = @($families | Where-Object { -not $Family -or $_.f -eq $Family })
if (-not $todo) { throw "no family '$Family' (the families: $(($families | ForEach-Object { $_.f }) -join ', '))" }
$each = if ($Rejudge) { 20 } else { $Seconds + $overhead }
$total = $todo.Count * $each
"Enemy survey: $($todo.Count) famil$(if ($todo.Count -eq 1) { 'y' } else { 'ies' }), about $([math]::Round($each / 60.0, 1)) minutes each, $([math]::Round($total / 60.0)) minutes in all$(if ($Rejudge) { ' (judging kept records, no game run)' })"
foreach ($x in $todo) { "  $($x.f): $($x.place)$(if ($x.seen) { " [$($x.seen)]" })" }
"Left out:"
foreach ($l in $leftOut) { "  $l" }
if ($Plan) { exit 0 }

# (the sync's defaults: no TOTK_COOP_EN_* reaches the games from this shell)
Get-ChildItem Env: | Where-Object { $_.Name -like 'TOTK_COOP_EN_*' } | ForEach-Object { "  removed $($_.Name) from this shell (the survey runs at the defaults)"; Remove-Item "Env:$($_.Name)" }

$outDir = Join-Path $root 'build\survey'
New-Item -ItemType Directory -Force $outDir | Out-Null
$summary = Join-Path $outDir 'summary.txt'
$head = "# enemy survey on $(git -C $root rev-parse --short HEAD 2>$null), started $(Get-Date -Format 'yyyy-MM-dd HH:mm'): family | place | verdict | counted findings by kind | other families' findings | refused | FATAL"
# (a full run starts the summary again; -Family replaces its own line in it)
$kept = if ($Family -and (Test-Path $summary)) { @(Get-Content $summary | Where-Object { $_ -notmatch "^$([regex]::Escape($Family)) \| " }) } else { @($head) }
Set-Content $summary $kept

# The kind of one counted finding line of step6_run.ps1's output ("checker findings on the layer's names (counted)")
function KindOf($l) {
    $t = $l.Trim()
    if ($t -match '^(missing|unpaired|owner|dup|pos|rot|life|dead|ragdoll|drawn|anim|equip|shown)\s+Enemy_') { return $Matches[1] }
    foreach ($k in @(@('had no attack armed|while its owner had no attack armed', 'blow-unarmed'), @('stutter over', 'stutter'), @('lag over', 'lag'),
                     @('error p95', 'error'), @('command same under', 'command'), @('phase p95', 'phase'),
                     @('attacks armed with the owner under', 'arm-missed'), @('attacks armed without the owner', 'arm-extra'),
                     @('draws and put-aways', 'draws'), @('effects and sounds|by key', 'fx'), @('by a body it threw', 'thrown-blow'),
                     @('stood over', 'stood'), @('clip standing|moved over .* with their clip', 'stuck'))) {
        if ($t -match $k[0]) { return $k[1] }
    }
    return 'other'
}

$step6 = Join-Path $PSScriptRoot 'step6_run.ps1'
# (step6_run.ps1's counted names when -Counted is not given: the Bokoblin line, its $family)
$line6 = 'Enemy_Bokoblin_Junior,Enemy_Bokoblin_Guard_Junior,Enemy_Bokoblin_Dark,Enemy_Bokoblin_Middle,Enemy_Bokoblin_Guard_Middle,Enemy_Bokoblin_Armor_,Enemy_Bokoblin_Senior'
$i = 0
foreach ($x in $todo) {
    $i++
    $rel = "build\survey\$($x.f)"
    "[$i/$($todo.Count)] $($x.f) at $($x.place) ($(Get-Date -Format 'HH:mm'))"
    $out = @(); $rc = -1
    try {
        $args6 = @('-ExecutionPolicy', 'Bypass', '-File', $step6, '-PutA', $x.a, '-PutB', $x.b, '-Names', $x.names, '-Label', $x.f,
                   '-Keep', $rel, '-ScriptA', 'tools\coop\survey_a.txt', '-ScriptB', 'tools\coop\survey_b.txt',
                   '-ShotsA', 'w5-125:1,w13-24:0.25,w31-36:0.25,w89-94:0.25', '-ShotsB', 'w5-125:1,w7-15:0.25,w49-58:0.25,w113-118:0.25',
                   '-Seconds', "$Seconds", '-BDir', $BDir)
        if ($x.counted) { $args6 += @('-Counted', $x.counted) }
        if ($x.env) { $args6 += @('-GameEnv', $x.env) }
        if ($Rejudge) { $args6 += '-Rejudge' }
        # (anything the run writes to stderr is kept as a line of its output: under 'Stop' Windows PowerShell 5.1
        # would end the capture at the first such line)
        $ErrorActionPreference = 'Continue'
        $out = @(& powershell @args6 2>&1 | ForEach-Object { "$_" })
        $rc = $LASTEXITCODE
        $ErrorActionPreference = 'Stop'
    } catch { $out += "survey: the run stopped: $($_.Exception.Message)" }
    New-Item -ItemType Directory -Force (Join-Path $root $rel) | Out-Null
    $out | Set-Content (Join-Path $root "$rel\run.txt")

    # (the verdict, from step6_run.ps1's lines: a fault of the sync is a FAIL; a run that did not exercise the family
    # is NOT JUDGED with its reason)
    # (check.py's rc 2, NOT JUDGED: no copy moved 2 s, or nothing armed or no blow in the record; step6_run.ps1
    # counts that as "the checker failed and named nothing", but it says the fight did not exercise the family)
    $fail = @(); $nj = @(); $notes = @()
    $found = @(); $in = $false
    foreach ($l in $out) {
        if ($l -match "^  checker findings on the layer's names \(counted\): \d+") { $in = $true; continue }
        if ($in) { if ($l -match '^    ') { $found += $l; continue } else { $in = $false } }
    }
    # (step6_run.ps1 counts a checker line that names no enemy. Two of those sum lines the checker lists enemy by
    # enemy, "stood" and "stuck": such a line counts here only when a listed enemy is one of this family's)
    $prefixes = @($(if ($x.counted) { $x.counted } else { $line6 }) -split ',')
    $checkTxt = @(Get-Content (Join-Path $root "$rel\check.txt") -ErrorAction SilentlyContinue)
    $dropped = @()
    $found = @($found | Where-Object {
        $l = $_
        $tag = if ($l -match '\(no enemy named\).*stood over') { 'stood' } elseif ($l -match '\(no enemy named\).*with their clip standing') { 'stuck' } else { '' }
        if (-not $tag) { return $true }
        $mine = @($checkTxt | Where-Object { $_ -match "^  $tag +(Enemy_\S+)" } | Where-Object { $n = $Matches[1]; @($prefixes | Where-Object { $n.StartsWith($_) }).Count })
        if (-not $mine) { $script:dropped += "$tag (another family's)" }
        [bool]$mine
    })
    $kinds = @($found | ForEach-Object { KindOf $_ } | Group-Object | Sort-Object Count -Descending | ForEach-Object { "$($_.Name)=$($_.Count)" })
    if ($found) { $fail += "$($found.Count) counted findings" }
    $other = ($out | Where-Object { $_ -match '^  checker findings on other families \(follow-ups, not counted\): (\d+)' } | ForEach-Object { [int]$Matches[1] } | Select-Object -First 1)
    $req = ($out | Where-Object { $_ -match "^  FAIL requests the copies' game refused: (\d+)" } | ForEach-Object { [int]$Matches[1] } | Select-Object -First 1)
    $calls = ($out | Where-Object { $_ -match "^  engine calls refused under a copy's action: (\d+)" } | ForEach-Object { [int]$Matches[1] } | Select-Object -First 1)
    if ($req) { $fail += "$req requests refused" }
    $fatal = @($out | Where-Object { $_ -match '^  FATAL: ' }).Count
    if ($fatal) { $fail += 'FATAL' }
    foreach ($l in $out) {
        if ($l -match '^  (FAIL|WRONG) (.*)') { if ($Matches[2] -notmatch '^requests the copies') { $fail += $Matches[2].Substring(0, [math]::Min(90, $Matches[2].Length)) } }
        elseif ($l -match '^  MISSING (.*)') {
            $m = $Matches[1]
            # (no put, no judged copy, no pause made: not exercised. A pause made whose offer or take-over line is
            # missing, a burst with no grave shot in the other game, a layer line missing: the sync's, a FAIL)
            if ($m -match '^(both Links put|the put in|a judged copy of|a pause judged)' -or $m -match "no 'this Link is paused'") { $nj += $m.Substring(0, [math]::Min(70, $m.Length)) }
            else { $fail += "missing $($m.Substring(0, [math]::Min(70, $m.Length)))" }
        }
        elseif ($l -match '^  NOT JUDGED (.*)') { $nj += $Matches[1].Substring(0, [math]::Min(70, $Matches[1].Length)) }
        elseif ($l -match '^  FELL ') { $nj += $l.Trim() }
        elseif ($l -match "^  ([AB])'s Link died") { $notes += "$($Matches[1])'s Link died" }   # (listed, as step6_run.ps1 lists it: a case it cut short is MISSING there)
        elseif ($l -match '^  audit: rc ([1-9]\d*)') { $fail += "sync audit rc $($Matches[1])" }
        # (step6_run.ps1 fails a run on the Bokoblin line's replays that step 5 leaves to the copy's own action, a line
        # with no FAIL before it. At another family's place they are the Bokoblin line's: the survey's third
        # Bokoblin_Boss run, six draws and put-aways of a Guard Bokoblin's slot 5)
        elseif ($l -match "^  replays the layer's names leave out that had something to make: ([1-9]\d*)") {
            if ($x.counted) { $dropped += "$($Matches[1]) replays the layer's names left out (the Bokoblin line's)" } else { $fail += "$($Matches[1]) replays the layer's names left out" }
        }
        elseif ($l -match '^  checker: rc 2 \((.*)\)$') { $nj += "checker $($Matches[1].Trim())" }
        elseif ($l -match '^  \(the checker failed and named nothing') { if (-not @($out | Where-Object { $_ -match '^  checker: rc 2 ' }).Count) { $fail += 'the checker failed and named nothing' } }
    }
    # (a Link that fell off the place: step6_run.ps1 lists the findings and does not judge them, and neither does this)
    if (@($out | Where-Object { $_ -match '^  FELL ' }).Count -and $found) {
        $fail = @($fail | Where-Object { $_ -ne "$($found.Count) counted findings" })
        $notes += "$($found.Count) counted findings listed, not judged (a Link fell)"
    }
    # (nor a pause case missing after a fall: the sixth Golem_Little run, where B fell 108 m at its 41 s and A's offer at
    # its second pause was not taken in B, 84 m away, which step6_run.ps1 judged NOT JUDGED and this had as a FAIL)
    if (@($out | Where-Object { $_ -match '^  FELL ' }).Count) {
        $pz = @($fail | Where-Object { $_ -match '^missing .*pause' })
        if ($pz) { $fail = @($fail | Where-Object { $_ -notmatch '^missing .*pause' }); $nj += @($pz | ForEach-Object { "$_ (a Link fell)" }) }
    }
    # (a standing family: check.py's NOT JUDGED for no copy that moved alone, with the fight shown and each copy where its
    # owner was; the header says what is asked)
    $standing = ''
    if ($x.stands) {
        $njLines = @($checkTxt | Where-Object { $_ -match '^NOT JUDGED' })
        $inF = $false; $ours = $false; $seen = $false; $far = $false
        $fought = @($checkTxt | Where-Object { $_ -match '^Attacks armed: none recorded, and all \d+ blows on a Link were shots' }).Count -gt 0
        foreach ($l in $checkTxt) {   # (check.py's "Every frame" part: an entry line per copy, its arming two lines on)
            if ($l -match '^Every frame') { $inF = $true; continue }
            if ($l -match '^\S') { $inF = $false }
            if (-not $inF) { continue }
            if ($l -match '^  (Enemy_\S+) \S+ \(run by [AB]\): ') {
                $n = $Matches[1]
                $ours = @($prefixes | Where-Object { $n.StartsWith($_) }).Count -gt 0
                if ($ours) { $seen = $true; if (-not ($l -match ' p95 ([\d.]+)') -or [double]$Matches[1] -gt 0.5) { $far = $true } }
                continue
            }
            if ($l -match '^  \S') { $ours = $false }
            if ($ours -and $l -match '^      attacks armed: (\d+) owner frames armed, the copy too in (\d+) %' -and [int]$Matches[1] -gt 0 -and [int]$Matches[2] -ge 95) { $fought = $true }
        }
        if ($njLines.Count -eq 1 -and $njLines[0] -match '^NOT JUDGED: no enemy copy moved enough' -and $fought -and $seen -and -not $far) {
            $nj = @($nj | Where-Object { $_ -notmatch '^checker NOT JUDGED: no enemy copy moved enough' })
            $standing = $x.stands
        }
    }
    $last = ($out | Where-Object { $_ -match '^(PASS|FAIL|NOT JUDGED)' } | Select-Object -Last 1)
    $why = @($out | Where-Object { $_ -match 'Cannot|error|exception|stopped' } | Select-Object -First 1) + @($out | Where-Object { $_.Trim() } | Select-Object -Last 1)
    $verdict = if (-not $last) { "NOT JUDGED (the run did not finish: $($why[0].Trim()))" }
               elseif ($fail) { "FAIL ($(($fail | Select-Object -Unique) -join '; '))" }
               elseif ($nj) { "NOT JUDGED ($(($nj | Select-Object -Unique) -join '; '))" }
               elseif ($standing) { "PASS standing (lag and stutter not measured: $standing)" }
               elseif ($rc -eq 0) { 'PASS' }
               elseif ($last -match '^PASS on the rest; NOT JUDGED: (.*)') { "NOT JUDGED ($($Matches[1]))" }
               elseif ($last -match '^FAIL' -and $dropped) { "PASS (step6_run.ps1's FAIL was $(($dropped | Select-Object -Unique) -join ', '))" }
               else { "NOT JUDGED ($last; nothing of the family's named)" }
    if ($x.env) { $notes += "run with $($x.env)" }
    if ($notes) { $verdict += " [$(($notes | Select-Object -Unique) -join '; ')]" }
    $line = "$($x.f) | $($x.place) | $verdict | findings: $(if ($kinds) { $kinds -join ', ' } else { 'none' }) | other families' findings: $(if ($null -ne $other) { $other } else { '?' }) | refused: $([int]$req) requests, $([int]$calls) engine calls | FATAL: $fatal"
    Add-Content $summary $line
    "  $line"
}
"Summary: build\survey\summary.txt"
