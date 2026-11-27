# The enemy survey (docs/coop/PLAN.md, "Survey"): one short scripted two-game fight per overworld enemy family, as the
# sync is today, judged by the reports step6_run.ps1 already runs (check.py for the enemies, sync_audit.py for the
# Links, objects and weather). Each family's run is step6_run.ps1 at the family's place (-PutA, -PutB) with
# survey_a.txt and survey_b.txt: both Links put by the group, a pause each, both swinging with the sword
# beside the family's enemies, an Earthwake each after the swings, and a second pause each after the fight (so each game pauses once while it
# runs the place's enemies, whichever game claimed them first). Each pause comes 20 s or more after the take-over
# before it (survey_a.txt says why). About 3.2 minutes a family.
#   powershell -ExecutionPolicy Bypass -File tools\coop\survey.ps1 [-Family Lizalfos] [-Plan] [-Rejudge] [-Seconds 160] [-BDir build\v143b]
# -Family runs that one family (its line in the summary is replaced); -Plan prints the list and the planned time and
# runs nothing; -Rejudge runs no game and judges each family's kept records again (step6_run.ps1 -Rejudge).
# Two pairs of games at once (the tester's decision, 2026-11-20: half the time):
#   -Parallel: the families split in two by run time (each family's last run time, its records' took.txt, else the
#    planned time; the longest first, each to the half with less), pair 1 on build\v143 and -BDir, relay port 41900, the
#    top row of windows; pair 2 on build\v143c and build\v143d, port 41910, tag p2, the second row. Pair 2 starts once
#    pair 1's two games are up and the PC has -NeedGB (32) GB free, of physical memory and of commit alike; short of it,
#    pair 2's half runs after pair 1's, and the run says so. Each half writes its own summary (summary-pair1.txt,
#    summary-pair2.txt) and its output (pair1-run.txt, pair2-run.txt) in -Records; the two are merged into -Records'
#    summary.txt in the families' order at the end.
#   -Pair 1|2 (or -Half): one half alone, as -Parallel would split them (start both at once, or use -Parallel).
#   -Families a,b: those families only (with -Parallel: split between the two pairs).
#   -Records build\survey-x: the records and the summary there instead of build\survey.
#   -Net 100,20,1: both games send over a test link, each datagram 100 ms late +-20 ms and 1 % lost, each way
#    (TOTK_COOP_TEST_NET, runtime/coop_net.c; docs/agents/running.md, "Over a slow link"); added to -ExtraEnv.
#   -ClockB 3600000,100: game B's session stamp as another PC's counter would read it, 3,600,000 ms ahead and 100
#    millionths fast (TOTK_COOP_TEST_CLOCK, runtime/coop_sess.c clock_skew); the record and the flip test stay on the PC's.
#   -ExtraEnv 'A=1;B=2': settings for both games on top of each family's (a repro: TOTK_COOP_EN_TEST_POSE=1 for the
#    drawn-pose record, a fix left out by TOTK_COOP_EN_TEST_SKIP).
#   -ScriptB tools\coop\survey_b_lift.txt: game B's input script instead of survey_b.txt (a repro: the lift one taps A
#    where survey_b.txt taps Y); -ScriptA tools\coop\survey_a_lift.txt likewise for game A.
#   -Cases lynel-charge,talus-ore (or all): the special moves forced for certain (survey_places.ps1's $specials), each
#    at its family's place with its settings, judged on its proof too; records in -Records\special-<name>, the lines in
#    summary-specials.txt.
#   -LoadCheck -Families a,b: whether two pairs at once load the PC: the families run three times into -Records' load\
#    folder, one after another at the game's own graphics (full), one after another at the test run's lower graphics
#    (low), and the two pairs at once at the lower graphics (parallel), each game with TOTK_TRACE=perf; then a table of
#    each family's fps, frames over 33 ms, GPU time, memory commit, lag, stutter and phase in each round.
# Every run's games use run_pair.ps1's lower test graphics (TOTK_OUTPUT_RES 1280x720, TOTK_RENDER_SCALE 50,
# TOTK_SHADOW_RES 512); -FullQuality leaves all three to the game. -Perf sets TOTK_TRACE=perf in both games (the GPU
# time per frame in their logs). Each summary line ends with "load: ...": each game's fps and frames over 33 ms (its
# "coop: perf" lines), GPU time (its "perf: frame ... gpu avg" lines, with -Perf), peak memory commit (run_pair.ps1's
# memory.txt), and the family's largest lag, stutter and phase p95 (check.txt).
# The settings of the enemy sync are left at their defaults: no TOTK_COOP_EN_* is set (any in this shell is removed
# first), so the Bokoblin line runs on the action layer and every other family on its replays. A family with "env"
# runs with that setting in both games, and its verdict says so: the Lynel and the Zonau_Robot constructs with the
# distance hand-over off, as their blows push a Link 10 to 40 m from the other in the first seconds of the fight and the
# hand-over then moves them to the nearer Link between the pauses, so a pause found the pausing game running none in
# four runs and more. The pauses' own hand-over is judged there as everywhere; the distance hand-over is judged at the
# other families' places, and at theirs by a second run of each such family with its setting left out, as the tester
# plays (its line "<family>-handover", its records in build\survey\<family>-handover): the tester's Lynel play on
# 0c71f55f, where the hand-over moved the Lynel 14 times and the game that took it over left it standing, was a fight
# the survey had never run (PLAN.md, the Lynel's take-over stall). -Families Lynel-handover runs one alone.
# Each family's records (both logs, audits, check.jsonl, the reports, the pictures and step6_run.ps1's output as
# run.txt) are kept in build\survey\<family>; one line per family goes to build\survey\summary.txt:
#   family | place | verdict (PASS, FAIL or NOT JUDGED, and why) | counted findings by kind | other families' findings
#   | refused calls | FATAL
# A finding counts when it names one of the family's names (the entry's prefixes), as step6_run.ps1 counts the
# Bokoblin line's; another family's finding at the place is that family's, listed in its run.txt. A run that did not
# exercise the family (a put that gave up or fell, no judged copy of the family, no pause judged, too few
# blows in the fight) is NOT JUDGED (an Earthwake broken off is listed, not asked), not FAIL: that says the place or the script missed, not the sync. So is a run where a Link fell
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
# placements, but for the night Stalnox (Giant_Bone_Night), whose host asks for 23:00 (TOTK_COOP_TEST_TIME). Since the
# coverage pass (2026-11-22) the Depths (MinusField) have places too: a put reaches them as any put does
# (survey_places.ps1 says why), and the types no put reaches are made by a test spawn (its spawn cases). Desert places (Sandworm, Zombie) are hot by day: a Link without heat gear loses hearts there, and a
# death shows in the run's "Link died" line. The Yiga place is in the Gerudo Highlands at 434 m, its temperature not
# read. The selection scripts and their output are in the shared notes of the
# sessions that built this (survey-scripts: scan.py, final.py, final.txt), not in the repository.
param([string]$Family = '', [int]$Seconds = 160, [string]$BDir = 'build\v143b', [switch]$Plan, [switch]$Rejudge,
      [Alias('Half')][int]$Pair = 0, [switch]$Parallel, $Families = '', [string]$Records = 'build\survey', [switch]$FullQuality,
      [switch]$Perf, [switch]$LoadCheck, [int]$NeedGB = 32, [string]$Cases = '', [string]$ExtraEnv = '', [string]$Net = '', [string]$ClockB = '', [string]$ScriptB = 'tools\coop\survey_b.txt', [string]$ScriptA = 'tools\coop\survey_a.txt', [string]$StrikeA = '', [string]$StrikeB = '', [string]$ExtraA = '', [string]$ExtraB = '', [string]$RunId = '', [string]$Setup = '', [switch]$Moves,
      [int]$MovePeriodMs = 5000, [string]$PutA = '', [string]$PutB = '', [string]$WakeA = '', [switch]$Spawn, [switch]$Kill)
$ErrorActionPreference = 'Stop'
# (-Moves: the scripts without the Earthwake, survey_a_moves.txt says why, unless a script is given)
if ($Moves -and $ScriptA -eq 'tools\coop\survey_a.txt') { $ScriptA = 'tools\coop\survey_a_moves.txt' }
if ($Moves -and $ScriptB -eq 'tools\coop\survey_b.txt') { $ScriptB = 'tools\coop\survey_b_moves.txt' }
if ($Net) { $ExtraEnv = @(@($ExtraEnv, "TOTK_COOP_TEST_NET=$Net") | Where-Object { $_ }) -join ';' }   # (-Net: the test link in both games)
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
Set-Location $root
# (-Families is the same variable as survey_places.ps1's $families, PowerShell's names having no case: kept apart first,
# and the parameter has no type, as a [string] one would turn the table into one string)
$asked = @($Families -split ',' | ForEach-Object { $_.Trim() } | Where-Object { $_ })
$Records = $Records.TrimEnd('\')

# The places (each family's puts, names and settings) and the families left out: tools\coop\survey_places.ps1.
. (Join-Path $PSScriptRoot 'survey_places.ps1')
# (each family run with the distance hand-over off gets a second run with it on, the play settings: its env without
# that setting, after the family in the table)
$families = @(foreach ($x in $families) {
    $x
    if ("$($x.env)" -match 'TOTK_COOP_EN_HANDOVER=0') {
        $y = @{}; foreach ($k in $x.Keys) { $y[$k] = $x[$k] }
        $y.env = (@("$($x.env)" -split ';' | Where-Object { $_ -and $_ -notmatch '^TOTK_COOP_EN_HANDOVER=' }) -join ';')
        $y.f = "$($x.f)-handover"; $y.place = "$($x.place) [the play settings: the distance hand-over on]"
        $y
    }
})

$overhead = 35   # (seconds a run takes beyond -Seconds: the reports and the copying; step6_run.ps1's "about 2.8 minutes" at 135)
# (-Cases: each case as a family of its own (a parameter named -Specials would be the table's own variable), its place's fields with its own over them)
if ($Cases) {
    $want = @($Cases -split ',' | ForEach-Object { $_.Trim() } | Where-Object { $_ })
    $chosen = @($specials | Where-Object { $want -contains 'all' -or $want -contains $_.s })
    foreach ($n in $want) { if ($n -ne 'all' -and -not @($specials | Where-Object { $_.s -eq $n }).Count) { throw "no special case '$n' (the cases: $(($specials | ForEach-Object { $_.s }) -join ', '))" } }
    $families = @(foreach ($sp in $chosen) {
        $base = @($families | Where-Object { $_.f -eq $sp.of })[0]
        if (-not $base) { throw "special case '$($sp.s)': no family '$($sp.of)'" }
        $x = @{}; foreach ($k in $base.Keys) { $x[$k] = $base[$k] }
        foreach ($k in $sp.Keys) { if ($k -notin 's', 'of') { $x[$k] = $sp[$k] } }
        $x.f = "special-$($sp.s)"; $x.special = $sp.s; $x.place = "$($base.place) [special: $($sp.note)]"
        $x
    })
}
foreach ($n in $asked) { if (-not @($families | Where-Object { $_.f -eq $n }).Count) { throw "no family '$n' (the families: $(($families | ForEach-Object { $_.f }) -join ', '))" } }
$todo = @($families | Where-Object { (-not $Family -or $_.f -eq $Family) -and (-not $asked.Count -or $asked -contains $_.f) })
if (-not $todo) { throw "no family '$Family' (the families: $(($families | ForEach-Object { $_.f }) -join ', '))" }
$each = if ($Rejudge) { 20 } else { $Seconds + $overhead }
# (the two pairs' games: folders, relay port, window row, tag; run_pair.ps1 -ADir -BDir -Port -Row -Tag)
$pairDirs = @{ 1 = @{ a = 'build\v143'; b = $BDir; port = 41900; row = 0; tag = '' }; 2 = @{ a = 'build\v143c'; b = 'build\v143d'; port = 41910; row = 1; tag = 'p2' } }
$gfx = if ($FullQuality) { @('game', 'game', 'game') } else { @('1280x720', '50', '512') }
# A family's last run time (its records' took.txt, in -Records or build\survey), else the planned time
function TookOf($f) {
    foreach ($d in @($Records, 'build\survey') | Select-Object -Unique) {
        $t = Join-Path $root "$d\$f\took.txt"; $v = 0
        if ((Test-Path $t) -and [int]::TryParse("$(Get-Content $t -TotalCount 1)".Trim(), [ref]$v) -and $v -gt 0) { return $v }
    }
    return $each
}
# The two halves by run time: the longest first, each to the half with less so far; each half in the families' order
function SplitHalves($list) {
    $h1 = @(); $h2 = @(); $s1 = 0; $s2 = 0
    foreach ($x in @($list | Sort-Object { -(TookOf $_.f) })) {
        if ($s1 -le $s2) { $h1 += $x; $s1 += TookOf $x.f } else { $h2 += $x; $s2 += TookOf $x.f }
    }
    $order = @($list | ForEach-Object { $_.f })
    $h1 = @($h1 | Sort-Object { [array]::IndexOf($order, $_.f) }); $h2 = @($h2 | Sort-Object { [array]::IndexOf($order, $_.f) })
    return @{ one = $h1; two = $h2; s1 = $s1; s2 = $s2 }
}
if ($Pair -and -not $asked.Count -and -not $Family) { $sp = SplitHalves $todo; $todo = @(if ($Pair -eq 1) { $sp.one } else { $sp.two }) }
if ($Pair -and -not $pairDirs.ContainsKey($Pair)) { throw "-Pair is 1 or 2" }
$total = $todo.Count * $each
"Enemy survey: $($todo.Count) famil$(if ($todo.Count -eq 1) { 'y' } else { 'ies' }), about $([math]::Round($each / 60.0, 1)) minutes each, $([math]::Round($total / 60.0)) minutes in all$(if ($Rejudge) { ' (judging kept records, no game run)' })"
foreach ($x in $todo) { "  $($x.f): $($x.place)$(if ($x.seen) { " [$($x.seen)]" })" }
"Left out:"
foreach ($l in $leftOut) { "  $l" }
if ($Plan -and -not $Parallel) { exit 0 }

$self = $PSCommandPath
# One survey.ps1 of its own for a list of families (a half, or a round of the load check), started and not waited for
function StartChild($pairNo, $list, $outRel, [switch]$Full, [switch]$Trace) {
    $argl = "-ExecutionPolicy Bypass -File `"$self`" -Pair $pairNo -Families $(($list | ForEach-Object { $_.f }) -join ',') -Records `"$outRel`" -Seconds $Seconds -BDir `"$BDir`""
    if ($Full) { $argl += ' -FullQuality' }
    if ($Trace) { $argl += ' -Perf' }
    if ($Rejudge) { $argl += ' -Rejudge' }
    if ($Cases) { $argl += " -Cases $Cases" }   # (the special cases: the child makes the same table)
    if ($ExtraEnv) { $argl += " -ExtraEnv `"$ExtraEnv`"" }
    if ($ClockB) { $argl += " -ClockB `"$ClockB`"" }
    if ($ScriptB -ne 'tools\coop\survey_b.txt') { $argl += " -ScriptB `"$ScriptB`"" }
    if ($ScriptA -ne 'tools\coop\survey_a.txt') { $argl += " -ScriptA `"$ScriptA`"" }
    New-Item -ItemType Directory -Force (Join-Path $root $outRel) | Out-Null
    Start-Process powershell -ArgumentList $argl -WorkingDirectory $root -WindowStyle Hidden -PassThru `
        -RedirectStandardOutput (Join-Path $root "$outRel\pair$pairNo-run.txt") -RedirectStandardError (Join-Path $root "$outRel\pair$pairNo-err.txt")
}
# The two halves' summaries in one, in the families' order (the header from pair 1's, else pair 2's)
function MergeSummaries($outRel) {
    $lines = @(); $head = $null
    foreach ($n in 1, 2) {
        $f = Join-Path $root "$outRel\summary-pair$n.txt"
        if (-not (Test-Path $f)) { continue }
        foreach ($l in Get-Content $f) { if ($l -match '^#') { if (-not $head) { $head = $l -replace ': family \|', " (two pairs at once): family |" } } else { $lines += $l } }
    }
    $order = @($families | ForEach-Object { $_.f })
    $lines = @($lines | Sort-Object { [array]::IndexOf($order, ($_ -split ' \| ')[0]) })
    # (an array of lines, the header first: "header" + @(lines) would be one string, every line joined onto the header's)
    $all = @(); if ($head) { $all += $head }; $all += $lines
    $all | Set-Content (Join-Path $root "$outRel\$(if ($Cases) { 'summary-specials.txt' } else { 'summary.txt' })")
    $lines
}
# This pair's two games, when both are up (by their folders, as run_pair.ps1 stops them)
function PairGames($pairNo) {
    $d = $pairDirs[$pairNo]
    $dirs = @((Join-Path $root $d.a), (Join-Path $root $d.b))
    @(Get-Process totk -ErrorAction SilentlyContinue | Where-Object { $p = $_.Path; $p -and @($dirs | Where-Object { $p.StartsWith("$_\", [StringComparison]::OrdinalIgnoreCase) }).Count })
}
function FreeGB() {
    $os = Get-CimInstance Win32_OperatingSystem
    @{ phys = [double]$os.FreePhysicalMemory * 1KB / 1GB; commit = [double]$os.FreeVirtualMemory * 1KB / 1GB }
}
# Both halves at once: pair 2 once pair 1's games are up and there is memory for two more, else after pair 1
function RunHalves($list, $outRel, [switch]$Full, [switch]$Trace) {
    $sp = SplitHalves $list
    "two pairs: pair 1 $(($sp.one | ForEach-Object { $_.f }) -join ', ') (about $([math]::Round($sp.s1 / 60.0)) min); pair 2 $(($sp.two | ForEach-Object { $_.f }) -join ', ') (about $([math]::Round($sp.s2 / 60.0)) min)"
    foreach ($n in 1, 2) { Remove-Item (Join-Path $root "$outRel\summary-pair$n.txt") -ErrorAction SilentlyContinue }
    $kids = @()
    if ($sp.one.Count) { $kids += StartChild 1 $sp.one $outRel -Full:$Full -Trace:$Trace }
    if ($sp.two.Count) {
        $late = $false
        if ($sp.one.Count -and -not $Rejudge) {
            # (pair 1's two games up, then 60 s for their worlds to load and their commit to grow; 4 minutes at most)
            $t0 = Get-Date
            while (((Get-Date) - $t0).TotalSeconds -lt 240 -and (PairGames 1).Count -lt 2 -and -not $kids[0].HasExited) { Start-Sleep 5 }
            if (-not $kids[0].HasExited) { Start-Sleep 60 }
            $fr = FreeGB
            $commits = @(PairGames 1 | ForEach-Object { '{0:N1}' -f ($_.PrivateMemorySize64 / 1GB) }) -join ' and '
            "memory before pair 2: $('{0:N1}' -f $fr.phys) GB physical and $('{0:N1}' -f $fr.commit) GB of commit free; pair 1's games commit $(if ($commits) { "$commits GB" } else { 'nothing (not up)' }); $NeedGB GB asked"
            if ($fr.phys -lt $NeedGB -or $fr.commit -lt $NeedGB) {
                $late = $true
                "free memory short: one pair at a time, pair 2's half after pair 1's"
                $kids[0].WaitForExit()
            }
        }
        $kids += StartChild 2 $sp.two $outRel -Full:$Full -Trace:$Trace
        if ($late) { "pair 2 started after pair 1 (memory)" }
    }
    foreach ($k in $kids) { $k.WaitForExit() }
    foreach ($n in 1, 2) { $e = Join-Path $root "$outRel\pair$n-err.txt"; if ((Test-Path $e) -and (Get-Item $e).Length) { "pair $n wrote to stderr: $outRel\pair$n-err.txt" } }
    $merged = MergeSummaries $outRel
    $merged | ForEach-Object { "  $_" }
    "Summary: $outRel\summary.txt (the halves' output: $outRel\pair1-run.txt, pair2-run.txt)"
}
if ($Parallel -and -not $LoadCheck) {
    if ($Plan) { $sp = SplitHalves $todo; "two pairs: pair 1 $(($sp.one | ForEach-Object { $_.f }) -join ', ') (about $([math]::Round($sp.s1 / 60.0)) min); pair 2 $(($sp.two | ForEach-Object { $_.f }) -join ', ') (about $([math]::Round($sp.s2 / 60.0)) min)"; exit 0 }
    RunHalves $todo $Records -Full:$FullQuality -Trace:$Perf
    exit 0
}
if ($LoadCheck) {
    if ($todo.Count -lt 2) { throw "-LoadCheck runs two families or more (-Families a,b)" }
    $base = "$Records\load"
    foreach ($round in @(@{n = 'full'; full = $true}, @{n = 'low'; full = $false})) {
        "load check, round '$($round.n)': $(($todo | ForEach-Object { $_.f }) -join ', ') one after another$(if ($round.full) { ', the game''s own graphics' } else { ', the lower test graphics' })"
        $k = StartChild 1 $todo "$base\$($round.n)" -Full:$round.full -Trace
        $k.WaitForExit()
        Copy-Item (Join-Path $root "$base\$($round.n)\summary-pair1.txt") (Join-Path $root "$base\$($round.n)\summary.txt") -ErrorAction SilentlyContinue
    }
    "load check, round 'parallel': two pairs at once, the lower test graphics"
    RunHalves $todo "$base\parallel" -Trace
    "load check: each family's load line by round"
    foreach ($x in $todo) {
        "  $($x.f)"
        foreach ($r in 'full', 'low', 'parallel') {
            $f = Join-Path $root "$base\$r\summary.txt"
            $l = if (Test-Path $f) { @(Get-Content $f | Where-Object { $_ -like "$($x.f) | *" }) | Select-Object -First 1 } else { $null }
            "    ${r}: $(if ($l -and $l -match '\| (load: .*)$') { $Matches[1] } elseif ($l) { '(no load line)' } else { '(no run)' })"
        }
    }
    exit 0
}

# (the sync's defaults: no TOTK_COOP_EN_* reaches the games from this shell, but a test setting the caller set on
# purpose (TOTK_COOP_EN_TEST_*) is kept: TOTK_COOP_EN_TEST_KILL_STUCK=1 was cleared here before zstuck-drop6 and -drop7's
# games started, so their kills never waited for a holder. Settings a family or -ExtraEnv gives go on top of it)
Get-ChildItem Env: | Where-Object { $_.Name -like 'TOTK_COOP_EN_TEST_*' } | ForEach-Object { "  kept $($_.Name)=$($_.Value) from this shell (a test setting the caller set)" }
Get-ChildItem Env: | Where-Object { $_.Name -like 'TOTK_COOP_EN_*' -and $_.Name -notlike 'TOTK_COOP_EN_TEST_*' } | ForEach-Object { "  removed $($_.Name) from this shell (the survey runs at the defaults)"; Remove-Item "Env:$($_.Name)" }

$outDir = Join-Path $root $Records
New-Item -ItemType Directory -Force $outDir | Out-Null
$summary = Join-Path $outDir $(if ($Pair) { "summary-pair$Pair.txt" } elseif ($Cases) { 'summary-specials.txt' } else { 'summary.txt' })   # (a half's own: -Parallel merges them)
$pd = $pairDirs[$(if ($Pair) { $Pair } else { 1 })]
$head = "# enemy survey on $(git -C $root rev-parse --short HEAD 2>$null), started $(Get-Date -Format 'yyyy-MM-dd HH:mm'): family | place | verdict | counted findings by kind | other families' findings | refused | FATAL"
# (a full run starts the summary again; -Family replaces its own line in it)
$kept = if ($Family -and -not $Pair -and (Test-Path $summary)) { @(Get-Content $summary | Where-Object { $_ -notmatch "^$([regex]::Escape($Family)) \| " }) } else { @($head) }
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
$voided = @(); $voidRc = 0
# The GPU slot is given back once each family's games have closed, so the judging (check.py, step6_run.ps1's lists,
# sync_audit) holds none (run_pair.ps1, COOP_SLOT_RELEASE; the lead, 2026-11-26), and claimed again under the same name
# before the next family. The name is the holder of this half's slot when the survey starts ($env:COOP_RUN_BY when set
# must match it). Not under tour_batch.ps1 (COOP_SLOT_KEEP=1: it holds the slot across its runs), nor for the lead, nor
# for a -Rejudge or a survey started with no slot held.
. (Join-Path $PSScriptRoot 'slot_claim.ps1')
$slotN = if ($Pair) { [int]$Pair } else { 1 }
$slotLock = "C:\Dev\totkCoop\build\gpu-slot-$slotN.lock"
$slotBy = if (-not $Rejudge -and $env:COOP_SLOT_KEEP -ne '1' -and (Test-Path $slotLock)) { ((Get-Content $slotLock -Raw) -split '\s+')[0] } else { '' }
if ($slotBy -eq 'lead' -or ($env:COOP_RUN_BY -and $slotBy -ne ($env:COOP_RUN_BY -replace '\s', '-'))) { $slotBy = '' }
if ($slotBy) { $env:COOP_SLOT_RELEASE = '1'; "slot: slot $slotN held by $slotBy, given back after each family's games and claimed again before the next" }
foreach ($x in $todo) {
    $i++
    $rel = "$Records\$($x.f)"
    # (a place's own wake put, its "wake" field, for its move tour: -WakeA's put, A's Link a few metres from a sleeping
    # enemy and back on its stand at 34 s. Golem_Little's four Pebblits stayed in brain verb 4, Sleep, the whole move tour
    # with its Links 22 to 28 m off (the leash puts only past 30 m), so their roll and approach in LandBattle's
    # Golem_Little_RangeKeepMove never ran and no motion of theirs was judged, build/night-moves/Golem_Little; with Links
    # about 5 m off, build/survey/Golem_Little's reached LandBattle, brain verb 12)
    $wkA = if ($WakeA) { $WakeA } elseif ($Moves -and -not $Spawn -and $x.wake) { $x.wake } else { '' }
    "[$i/$($todo.Count)] $($x.f) at $($x.place) ($(Get-Date -Format 'HH:mm'))$(if ($Pair) { ", pair $Pair" })"
    $out = @(); $rc = -1; $t0 = Get-Date
    try {
        # (-PutB x,y,z: game B's Link put there instead of the place's own spot, for one run: a recorded Link stand, rule 4)
# (-PutA x,y,z: the same for game A's Link)
# (-WakeA x,y,z: game A's Link is put there first, a recorded floor a few metres from a hidden enemy, and at 34 s put back
# on its own stand (-PutA, else the place's spot; TOTK_COOP_TEST_PUT), before the tour's first step at 40 s. A hidden enemy
# (a Chuchu under the ground) is not run by the game at all, no calc and no request, until a Link comes within a few
# metres: in build/moves-b15-Chuchu_Ice, its Links 13 and 15 m off, no Chuchu entered the sync and the tour rewrote
# nothing; in net-sim's build/chu-place a Link 4.5 m off had them up and playing Appear 1.7 s after its put. Whether one
# woken so keeps running once the Link has gone back 12 m is not known yet [guess: it does, as its fight has begun])
# (-Moves: the move tour instead of the strikes, PLAN.md "The move tour". Each game asks each move of the family's
        # action roots (tools\coop_move_list.py, from the RomFS; its list kept in the record folder) of the enemies it
        # runs, one every -MovePeriodMs from 40 s, held 2 s, both Links at the place and kept alive; the run as long as
        # the tour and 20 s)
        $runSecs = $Seconds; $killSet = ''; $stopWhen = ''; $stopGrace = 3; $mvWait = ''; $mvShare = ''
        if ($Moves) {
            $actor = (@($x.names -split ',') | Where-Object { $_ } | Select-Object -First 1)
            $mvTxt = Join-Path $root "$rel\moves.txt"
            New-Item -ItemType Directory -Force (Split-Path $mvTxt) | Out-Null
            # (the extracted RomFS and the verb table: this checkout's build\, else the main checkout's, which a worktree's
            # builds read too)
            $main = Split-Path -Parent (git -C $root rev-parse --path-format=absolute --git-common-dir)
            $romfsDir = @((Join-Path $root 'build\extracted\v143\romfs'), (Join-Path $main 'build\extracted\v143\romfs')) | Where-Object { Test-Path $_ } | Select-Object -First 1
            $verbsTsv = @((Join-Path $root 'build\re\enemy\verbs\action_verbs_ids.tsv'), (Join-Path $main 'build\re\enemy\verbs\action_verbs_ids.tsv')) | Where-Object { Test-Path $_ } | Select-Object -First 1
            if (-not $romfsDir -or -not $verbsTsv) { throw "-Moves needs the extracted RomFS and build\re\enemy\verbs\action_verbs_ids.tsv" }
            # (rule 4 checked before the pair starts: tools\coop\tour_precheck.py finds the place's own enemies within the
            # tour's 40 m of the spots, by the names the games ran there, else the map's, and that the move list for them
            # isn't empty, and that each Link's put (-PutA, -PutB, else the place's spot) is on a recorded floor 12 m or more from
            # them; it gives the tour's prefix and the name the list is read for. A refused family is not run.)
            $pcFam = $x.f -replace '-handover$', ''   # (a -handover run is its family's place and enemies with the play settings: the pre-check knows the family's name only)
            $pc = if ($Rejudge -and -not $Spawn) { @() } else {   # (a spawn rejudge reads its spawn line again: the arena is the pre-check's)
                @(& (Join-Path $root '.venv\Scripts\python.exe') (Join-Path $root 'tools\coop\tour_precheck.py') $romfsDir $verbsTsv (Join-Path $PSScriptRoot 'survey_places.ps1') $pcFam $(if ($PutA) { "A=$PutA" }) $(if ($wkA) { "W=$wkA" }) $(if ($PutB) { "B=$PutB" }) $(if ($Spawn) { 'SPAWN' }) 2>&1 | ForEach-Object { "$_" }) }
            $pcLine = @($pc | Where-Object { $_ -like "$($pcFam): *" }) | Select-Object -First 1
            $pcPfx = @($pc | Where-Object { $_ -like "PREFIX $pcFam *" }) | Select-Object -First 1
            if ($Rejudge -and -not $pcPfx) { $pcPfx = "PREFIX $pcFam $($actor -replace '\*$', '') $actor" }   # (a rejudge starts no game: the puts are not checked)
            if (-not $pcPfx) { throw "PRECHECK: $(if ($pcLine) { $pcLine } else { $pc -join ' / ' })" }
            "  pre-check: $pcLine"
            # (-Spawn: the spawn tour, tools\coop\tour_precheck.py ARENAS: game A makes the family's enemy at 30 s on an open
            # floor of the family's realm, and both Links stand on the arena's recorded stands 13 to 16 m from it)
            $spawnAt = ''; $spawnA = ''; $spawnB = ''; $spawnSet = ''
            if ($Spawn) {
                $sl = @($pc | Where-Object { $_ -like "SPAWN $pcFam *" }) | Select-Object -First 1
                if (-not $sl) { throw "PRECHECK: no spawn line for $($x.f): $pcLine" }
                $sq = $sl -split ' '
                $spawnAt = $sq[3]; $spawnA = $sq[4]; $spawnB = $sq[5]
                $spawnSet = "TOTK_COOP_TEST_SPAWN=$($sq[2])@30;TOTK_COOP_TEST_SPAWN_AT=$spawnAt"
                # (its enemy dead before the last step: both games' tours wait up to 20 s for A's fresh one, coop_enemy_act.c
                # moves_step; a place tour ends then)
                $mvWait = 'TOTK_COOP_TEST_MOVES_WAIT=20'
                "  spawn tour: $($sq[2]) made by game A at 30 s at $spawnAt; the Links put at $spawnA and $spawnB"
            }
            $actor = ($pcPfx -split ' ')[3]
            $mvList = (& (Join-Path $root '.venv\Scripts\python.exe') (Join-Path $root 'tools\coop_move_list.py') $romfsDir $verbsTsv $actor $mvTxt | Select-Object -Last 1)
            # (a move that drops the enemy off its ground runs last, so the steps before it are judged on a live one: a
            # Horriblin's JumpOffCeiling, verb 17, made night-moves/Horablin_D's Horriblins let go of their ceiling over a
            # chasm at step 1, and they fell from -368 to past -522 m in both games, 1 of 29 performed. Only there, or for
            # the verbs a place's "last" field names (by verb name, "," between them): an appearing family's own
            # appear verbs lead its list, coop_move_list.py APPEAR_VERBS, and a ceiling Keese moved off its ceiling first
            # would hang through no step, the lead's review of d6dcd9f3a. An item is <verb> or <verb>@<slot>)
            $lastNames = @(("$($x.last)" -split ',') | Where-Object { $_ })
            # (this place's own prefix, read here: $mvPfx is set below and still holds the family toured before this one)
            if ("$(($pcPfx -split ' ')[2])" -like 'Enemy_Horablin*' -or "$actor" -like 'Enemy_Horablin*') { $lastNames += 'JumpOffCeiling' }
            $vName = @{}
            foreach ($ml in Get-Content $mvTxt) { if ($ml -match '^(\d+) (\S+)') { $vName[$Matches[1]] = $Matches[2] } }
            $mvItems = @($mvList -split '\|' | Where-Object { $_ })
            $mvLast = @($mvItems | Where-Object { $_ -match '^(\d+)(@\d+)?$' -and $lastNames -contains $vName[$Matches[1]] })
            if ($mvLast.Count) {
                $mvList = (@($mvItems | Where-Object { $mvLast -notcontains $_ }) + $mvLast) -join '|'
                "  moves run last (they can drop the enemy off its ground): $(($mvLast | ForEach-Object { "$_ $($vName[($_ -split '@')[0]])" }) -join ', ')"
            }
            $mvMiss = @($lastNames | Where-Object { $n_ = $_; -not @($mvItems | Where-Object { $_ -match '^(\d+)(@\d+)?$' -and $vName[$Matches[1]] -eq $n_ }).Count })
            if ($mvMiss.Count -and "$($x.last)") { "  moves to run last not in the list: $($mvMiss -join ', ')" }
            $mvN = @($mvList -split '\|' | Where-Object { $_ }).Count
            # (the tour's prefix: the family's own names, not the family's word: Enemy_Golem asked a Talus's own arm parts,
            # Enemy_Golem_Lower_Arm_L, in build/moves-four1). A place's names without a wildcard are its enemy's own name:
            # the Moblin place's names are Enemy_Moriblin_Middle, its counted list begins with Enemy_Moriblin_Junior, and
            # the tour found no enemy of that prefix in build/moves-moriblin2.
            # The pre-check now gives it: what the names of the place's own enemies found there begin with.
            $mvPfx = ($pcPfx -split ' ')[2]
            "  moves: $mvN from $actor's action roots ($mvTxt), asked of $mvPfx*"
            # (the first step at 80 s, after both games' pauses in survey_a_moves.txt and survey_b_moves.txt: inside the steps
            # a step whose copy's game stood was not judged, Golem_Fort's and Chuchu_Fire's step 4, build/night-moves)
            $mvStart = 80
            $mvSet = $(if ($mvN) { "TOTK_COOP_TEST_MOVES=$mvStart,$MovePeriodMs,2000,$mvPfx,$mvList" } else { '' })
            $mvSeqN = @($mvList -split '\|' | Where-Object { $_ -like 's*' }).Count   # (a sequence step lasts till it ends, 30 s at most)
            # (and 30 s after the last step: game B's clock runs behind A's, and on the build of 2026-11-24's batch its tour's end came
            # after the run's, build/moves-b8-*)
            # (a verb step is held past its period until it is performed, 10 s at most: coop_enemy_act.c VERB_CAP_US; and
            # the first step waits up to 20 s for its enemy)
            $runSecs = [Math]::Max(60, $mvStart + 20 + [int](($mvN - $mvSeqN) * [Math]::Max(10, $MovePeriodMs / 1000)) + 30 * $mvSeqN + 30)
            # (-Setup <name>: the behaviour tour, tools\coop\behaviour_setups.txt: the setup's spawns and equipment, nothing
            # asked of the enemy, each Link put 2, 6, 15 and 30 m from it in turn without a swing; the run as long as the
            # setup says, the matrix of its rows after it, tools\coop\behaviour_matrix.py. The lead's plan of 2026-11-25)
            $bh = $null
            if ($Setup) {
                if (-not $Spawn) { throw "-Setup needs -Spawn: the setup's enemy is made on the family's arena" }
                $bh = @(Get-Content (Join-Path $PSScriptRoot 'behaviour_setups.txt') | Where-Object { $_ -notmatch '^\s*#' -and $_ -match '\|' } |
                        ForEach-Object { , @($_ -split '\|' | ForEach-Object { $_.Trim() }) } | Where-Object { $_[0] -eq $x.f -and $_[1] -eq $Setup }) | Select-Object -First 1
                if (-not $bh -or -not $bh[2]) { throw "SETUP: no runnable setup '$Setup' for $($x.f) in tools\coop\behaviour_setups.txt" }
                $bhFirst = @($bh[4] -split ',')[0]
                # (the toured enemy is named exactly, "<name>$", when the setup's first spawn is of that prefix: the puts
                # and the watch took any name of the prefix, and "Enemy_Golem" watched a placed Enemy_Golem_Fort_A beside
                # the setup's Talus, build/beh-night-golem-arm-throw; the partners keep their prefixes)
                $bhSpawn0 = (($bh[2] -split '\+')[0] -split '~')[0]
                if ($bhSpawn0 -and $bhSpawn0.StartsWith($bhFirst)) {
                    $bhFirst = "$bhSpawn0`$"
                    $bh[4] = (@($bhFirst) + @(@($bh[4] -split ',') | Select-Object -Skip 1)) -join ','
                }
                $spawnSet = "TOTK_COOP_TEST_SPAWN=$($bh[2])@30;TOTK_COOP_TEST_SPAWN_AT=$spawnAt;TOTK_COOP_TEST_SPAWN_GAP=2"
                # (and the attack steps' pictures in both games, 12 steps a game at most: coop_enemy_act.c "A tour step's pictures")
                $mvSet = "TOTK_COOP_TEST_BEHAVE=$($bh[4] -replace ',', '|');TOTK_COOP_TEST_STEP_SHOTS=12"
                $bhEq = if ($bh[3]) { ";TOTK_COOP_TEST_BEHAVE_EQUIP=$($bh[3] -replace ';', ',')" } else { '' }   # (both games: the one that runs it 3 s on end gives it, coop_enemy_act.c en_test_behave; ',' between items, as run_pair.ps1 splits the settings on ';')
                $mvWait = ''; $stopWhen = ''; $stopGrace = 3
                $runSecs = if ($bh[5]) { [int]$bh[5] } else { 130 }
                # (a tenth field "reach:<m>/<m>/...": the reaches the Links are put at in turn, for an enemy whose body
                # is wider than 2 m: at 2 m A's Link landed on a Lynel's back and rode it, build/beh-night-lynel-zonai-stone.
                # B takes the list a half turn on, as it does the 2/6/15/30 default)
                $bhReachA = '2/6/15/30'
                if ($bh.Count -ge 10 -and $bh[9] -match '^reach:([\d.]+(/[\d.]+)+)$') { $bhReachA = $Matches[1] }
                $rl = @($bhReachA -split '/'); $rh = [int][Math]::Floor($rl.Count / 2)
                $bhReachB = (@($rl[$rh..($rl.Count - 1)]) + @($rl[0..($rh - 1)])) -join '/'
                "  setup $Setup`: spawn $($bh[2]); equipment $(if ($bh[3]) { $bh[3] } else { 'none' }); watched $($bh[4]); $runSecs s; Links put $bhReachA m from the $bhFirst in turn"
                # (an eleventh field "stand:<E>:<S_A>:<S_B>" (x,y,z each): a height cell, research enemy R76 point 1. The
                # enemy is made at E, not on the arena, and each Link stands on its S and is put back there every 3 s
                # (TOTK_COOP_TEST_STAND, coop_notices.c strike_test), h being S's height over E. The points are recorded
                # floors, tools\coop\height_stands.py; the place's other enemies are the matrix's "place disturbed")
                $bhStand = $false
                if ($bh.Count -ge 11 -and $bh[10] -match '^stand:([-\d.]+,[-\d.]+,[-\d.]+):([-\d.]+,[-\d.]+,[-\d.]+):([-\d.]+,[-\d.]+,[-\d.]+)$') {
                    $spawnAt = $Matches[1]; $spawnA = $Matches[2]; $spawnB = $Matches[3]; $bhStand = $true
                    $spawnSet = "TOTK_COOP_TEST_SPAWN=$($bh[2])@30;TOTK_COOP_TEST_SPAWN_AT=$spawnAt;TOTK_COOP_TEST_SPAWN_GAP=2"
                    "  stand: the $bhFirst made at $spawnAt; A's Link on $spawnA, B's on $spawnB (h $([Math]::Round([double]($spawnA -split ',')[1] - [double]($spawnAt -split ',')[1], 1)) m)"
                }
                # (or "far:<lo>:<hi>": the Links stand <lo> to <hi> m across from the arena's spawn, on recorded floors
                # within 3 m of its height (tools\coop\arena_spots.py --far), so the enemy first sees them that far off: a
                # Lynel draws its bow only when its first target is over 35 m away (ToArms [2] LynelFarDrawnBow), and on the
                # arena's 13 to 16 m stands it drew its weapon, build/beh-lynel-one-hand2. Its reach list keeps the puts
                # outside that too)
                elseif ($bh.Count -ge 11 -and $bh[10] -match '^far:([\d.]+):([\d.]+)$') {
                    $fl2 = @(& (Join-Path $root '.venv\Scripts\python.exe') (Join-Path $PSScriptRoot 'arena_spots.py') --far $spawnAt $Matches[1] $Matches[2] 2>&1 | ForEach-Object { "$_" })
                    if ($LASTEXITCODE -ne 0 -or ($fl2[-1] -split ' ').Count -ne 2) { throw "SETUP: far stands: $($fl2 -join ' / ')" }
                    $spawnA, $spawnB = $fl2[-1] -split ' '
                    "  far: the $bhFirst made at $spawnAt; A's Link on $spawnA, B's on $spawnB, $($Matches[1]) to $($Matches[2]) m across"
                }
            }
            # (the run ends as the tour does: run_pair.ps1 stops once both games logged their tour's end, 15 s later; the
            # time above stays the limit. The tester watched a tour's Links stand idle for minutes until it, 2026-11-25)
            $stopWhen = 'A:the tour is done||B:the tour is done'; $stopGrace = 15
            # (the two tours' shared step file: a step whose game does not run the enemy waits for it, from the other
            # game's step when it takes it, and ends with the other's tour; coop_enemy_act.c moves_share. build/moves-live2:
            # B's tour was done before A handed it the Middle, and steps 31 to 37 ran in neither game)
            if ($mvN -and -not $bh) {
                $mvShareF = Join-Path (Join-Path $root $rel) 'tour-steps.txt'
                New-Item -ItemType Directory -Force (Split-Path $mvShareF) | Out-Null; Remove-Item $mvShareF -ErrorAction SilentlyContinue
                $mvShare = "TOTK_COOP_TEST_MOVES_SHARE=$mvShareF"
            }
            # (-Kill: 2 s after each game's tour is done (TOTK_COOP_EN_TEST_KILL=tour+2, coop_enemy_hit.c), that game kills
            # the family's enemy it runs nearest its Link, and the run ends 25 s after the first kill, so the death and its
            # ragdoll are seen by check.py's poses_judged: the tester's play of 2026-11-25 saw a Construct and a Hinox not
            # ragdoll on death in the copy's game)
            if ($Kill -and $mvN -and -not $bh) {
                # (",both=": the kill waits for both games' tours, each adding its line to that file when its own is done:
                # A's tour ended first in build/moves-r6b Golem_Fort_D, its kill took the Talus, and B's last 4 steps had none)
                $killBoth = Join-Path (Join-Path $root $rel) 'tour-done.txt'
                New-Item -ItemType Directory -Force (Split-Path $killBoth) | Out-Null; Remove-Item $killBoth -ErrorAction SilentlyContinue
                $killSet = "TOTK_COOP_EN_TEST_KILL=tour+2,$mvPfx,both=$killBoth"
                $runSecs += 25
                # (TOTK_COOP_EN_TEST_KILL_STUCK=1: each game's kill waits up to 20 s for a Gibdo it runs to hold a stuck
                # item, runtime/coop_enemy_hit.c: the run's time for that wait too)
                if ($env:TOTK_COOP_EN_TEST_KILL_STUCK -eq '1') { $runSecs += 20 }
                # (or the tour ended early, its enemy gone: then no kill comes)
                $stopWhen += '||*:is made to lose all its life|steps \d+ to \d+ untested'; $stopGrace = 25
                "  kill: the nearest $mvPfx* 2 s after both games' tours are done; the run ends 25 s after the kill, $runSecs s at most"
            }
        }
        $standA = $(if ($Spawn -and $spawnA) { $spawnA } elseif ($PutA) { $PutA } else { $x.a })
        $args6 = @('-ExecutionPolicy', 'Bypass', '-File', $step6, '-PutA', $(if ($wkA) { $wkA } else { $standA }), '-PutB', $(if ($Spawn -and $spawnB) { $spawnB } elseif ($PutB) { $PutB } else { $x.b }), '-Names', $x.names, '-Label', $x.f,
                   '-Keep', $rel, '-ScriptA', $ScriptA, '-ScriptB', $ScriptB,
                   '-ShotsA', 'w5-125:1,w13-24:0.25,w31-36:0.25,w89-94:0.25', '-ShotsB', 'w5-125:1,w7-15:0.25,w49-58:0.25,w113-118:0.25',
                   '-Seconds', "$runSecs", '-BDir', $pd.b, '-ADir', $pd.a, '-Port', "$($pd.port)", '-Row', "$($pd.row)",
                   '-OutputRes', $gfx[0], '-RenderScale', $gfx[1], '-ShadowRes', $gfx[2])
        if ($pd.tag) { $args6 += @('-Tag', $pd.tag) }
        if ($stopWhen) { $args6 += @('-StopWhen', $stopWhen, '-StopGrace', "$stopGrace") }
        if ($ScriptA -like '*_moves.txt' -and $ScriptB -like '*_moves.txt') { $args6 += '-NoEarthwake' }   # (no cast, so no case of it)
        if ($x.counted) { $args6 += @('-Counted', $x.counted) }
        # (-ExtraEnv 'A=1;B=2': settings for both games on top of the family's, a repro's switches: the drawn-pose record
        # TOTK_COOP_EN_TEST_POSE=1, or a fix left out by TOTK_COOP_EN_TEST_SKIP)
        $genv = @(@($x.env, $(if ($Perf) { 'TOTK_TRACE=perf' }), $ExtraEnv) | Where-Object { $_ }) -join ';'   # (-Perf: the GPU time per frame in each log)
        if ($genv) { $args6 += @('-GameEnv', $genv) }
        # (each Link put before each of its scripted swings beside the nearest of the family's enemies, facing it:
        # TOTK_COOP_TEST_STRIKE, coop_notices.c strike_test; 0.2 s before survey_a.txt's taps from 66 s and
        # survey_b.txt's from 62 s, one every 0.8 s)
        $pfx6 = @($(if ($x.counted) { $x.counted } else { $line6 }) -split ',' | Where-Object { $_ }) -join '|'
        $reach = if ($x.reach) { $x.reach } else { '1.8' }
        $up = if ($x.up) { ",$($x.up)" } else { '' }   # (a special case's Link put on the enemy's back)
        if ($x.radius) { $up = ",$(if ($x.up) { $x.up } else { 0 }),$($x.radius)" }   # (the strike's search that far, not 25 m: a thrown Link)
        if ($x.side) { $up = ",$(if ($x.up) { $x.up } else { 0 }),$(if ($x.radius) { $x.radius } else { 25 }),1" }   # (put beside the enemy: a Frox's pressing head)
        # (a case with "nostrike" keeps its Links where -PutA and -PutB put them: the strike's put follows the line to the
        # enemy, which took both Links off the Lynel's plateau once it had walked to the edge, build\survey-force5)
        $strA = if ($x.nostrike) { '' } else { "TOTK_COOP_TEST_STRIKE=65.8,84,800,$reach,$pfx6$up" }
        $strB = if ($x.nostrike) { '' } else { "TOTK_COOP_TEST_STRIKE=61.8,80,800,$reach,$pfx6$up" }
        # (-StrikeA/-StrikeB '<from>,<to>,<period ms>': that window and period for one game's puts instead, the reach and
        # names the family's; 'off' none. -ExtraA/-ExtraB: settings for one game only. The lift pass's scripts use them:
        # survey_a_putdown.txt, survey_b_putdown.txt)
        # (the tours' puts take their enemy at any height, so each lands on a floor a Link stood still on near the place,
        # 0.3 m over it, or is not made: TOTK_COOP_TEST_STRIKE_FLOORS, coop_notices.c strike_test. Put 2.5 m over the
        # higher of the Link and the enemy, one could land in the air past a ledge toward an enemy on it, or inside a big
        # enemy's body, the lead's review of 2026-11-26. The floors within 80 m of the place's spots or the arena)
        $flSet = ''
        if ($Moves -or $bh) {
            $flPts = @(if ($Spawn -and $spawnAt) { $spawnAt, $spawnA, $spawnB } else { $(if ($PutA) { $PutA } else { $x.a }), $(if ($PutB) { $PutB } else { $x.b }) }) | Where-Object { $_ }
            if ($flPts) {
                New-Item -ItemType Directory -Force (Join-Path $root $rel) | Out-Null
                $flFile = Join-Path (Join-Path $root $rel) 'floors.txt'
                $flSay = & (Join-Path $root '.venv\Scripts\python.exe') (Join-Path $PSScriptRoot 'floors_near.py') ($flPts -join ';') 80 $flFile 2>&1
                "  strike floors: $flSay"
                if (Test-Path $flFile) { $flSet = ";TOTK_COOP_TEST_STRIKE_FLOORS=$flFile" }
            }
        }
        if ($Moves) {   # (-Moves: the tour, no swings; -Kill its kill)
            # (each Link put 6 then 15 m from the toured enemy every 4 s, B's 2 s after A's, searched 200 m at any height:
            # with the Links left at the place a wandering enemy left both behind, the Hinox past 40 m of both in moves-r6,
            # and net's reach rule judges an event only while its maker is within 60 m of the copy game's Link, the lead,
            # 2026-11-25. A flier is never put by, coop_notices.c strike_test)
            # (a Link is put back only once it stands over 30 m from the enemy, coop_notices.c TOTK_COOP_TEST_STRIKE_FAR:
            # a put every 4 s whatever the distance moved the enemy's target under its attacks, the tester, 2026-11-26)
            # (a place's "near", metres: A's Link is put that far from the enemy whenever it stands 3 m farther, for an
            # attack that reaches only a Link that near. night-moves/LikeLike's swallow, two "h" rows on a Link at its
            # EatAttack, never came with both Links 13 to 16 m off: NOT JUDGED, no blow of the family on a Link)
            $mvLeashA = if ($x.near) { "TOTK_COOP_TEST_STRIKE=38,$($runSecs - 5),2000,$($x.near),$mvPfx,0,200;TOTK_COOP_TEST_STRIKE_ANY_H=1;TOTK_COOP_TEST_STRIKE_FAR=$([double]$x.near + 3)$flSet" }
                        else { "TOTK_COOP_TEST_STRIKE=38,$($runSecs - 5),2000,6/15,$mvPfx,0,200;TOTK_COOP_TEST_STRIKE_ANY_H=1;TOTK_COOP_TEST_STRIKE_FAR=30$flSet" }
            $mvLeashB = "TOTK_COOP_TEST_STRIKE=40,$($runSecs - 5),2000,15/6,$mvPfx,0,200;TOTK_COOP_TEST_STRIKE_ANY_H=1;TOTK_COOP_TEST_STRIKE_FAR=30$flSet"
            $strA = @(@($mvSet, $killSet, $mvWait, $mvShare, $mvLeashA) | Where-Object { $_ }) -join ';'
            $strB = @(@($mvSet, $killSet, $mvWait, $mvShare, $mvLeashB) | Where-Object { $_ }) -join ';'
        }
        if ($bh) {   # (-Setup: each Link put 2, 6, 15 and 30 m from the setup's enemy, B's list a half turn on, every 3 s, no swing)
            # (each put searches 200 m and takes the enemy at any height, TOTK_COOP_TEST_STRIKE_ANY_H: at 60 m and the
            # 2.5 m height rule A's Link at the Moblin camp was put 4 times, refused twice under the Moblin on its slope,
            # then never found it again, 72 m off at the median through build/beh-p4b2-unarmed-bokoblin; net's reach
            # rule judges an event only while its maker is within 60 m of the copy game's Link, the lead, 2026-11-25)
            $bhR = 200; $bhAny = ";TOTK_COOP_TEST_STRIKE_ANY_H=1$flSet"
            $strA = "$mvSet$bhEq;TOTK_COOP_TEST_STRIKE=38,$($runSecs - 5),3000,$bhReachA,$bhFirst,0,$bhR$bhAny$(if ($bh[6]) { ";$($bh[6])" })"
            $strB = "$mvSet$bhEq;TOTK_COOP_TEST_STRIKE=38,$($runSecs - 5),3000,$bhReachB,$bhFirst,0,$bhR$bhAny$(if ($bh[7]) { ";$($bh[7])" })"
            # (a setup's tenth field "<reach m>:fwd|back:<hold s>[:<period s>]": a Link that moves, for a chase, a charge on
            # approach or MoveAttack. Each Link is put that far from the enemy once each period, and walked forward (toward
            # it: the stick is camera-relative and the put leaves the Link facing it) or back for the hold, its input
            # script the game's own with "@<ms> LSTICK" lines added (runtime/input.c). One reach on a long period, so a
            # repeat put does not undo the walk: research enemy R75 point 6, the lead's 2026-11-25)
            # (a tenth field "swap:<near m>:<far m>:<period s>": the Links trade which is nearer each period, A near while B
            # is far and then the other way, so the sync's nearer-game hand-over fires with both worlds running: every
            # hand-over in e1b and p4 was on a paused offer, the lead, 2026-11-25)
            if ($bh.Count -ge 10 -and $bh[9] -match '^swap:([\d.]+):([\d.]+):([\d.]+)$') {
                $sn = $Matches[1]; $sf = $Matches[2]; $sp = [int]([double]$Matches[3] * 1000)
                # (the puts on the PC clock both games share, TOTK_COOP_TEST_STRIKE_PC: on their own world clocks, about 6 s
                # apart, A's far put and B's near one landed 6 s apart and the swap's margin seldom held,
                # build/beh-night-bokoblin-swap-nearer; coop_notices.c strike_test)
                $strA = "$mvSet$bhEq;TOTK_COOP_TEST_STRIKE=38,$($runSecs - 5),$sp,$sn/$sf,$bhFirst,0,$bhR$bhAny;TOTK_COOP_TEST_STRIKE_PC=1$(if ($bh[6]) { ";$($bh[6])" })"
                $strB = "$mvSet$bhEq;TOTK_COOP_TEST_STRIKE=38,$($runSecs - 5),$sp,$sf/$sn,$bhFirst,0,$bhR$bhAny;TOTK_COOP_TEST_STRIKE_PC=1$(if ($bh[7]) { ";$($bh[7])" })"
                "  swap: A's Link put $sn then $sf m from the $bhFirst, B's $sf then $sn m, every $($sp / 1000) s on the shared PC clock: the nearer Link changes each time"
            }
            # (a tenth field "out:<at s>:<x>,<y>,<z>:<walk s>": game B walks out of the place, no travel or load: its puts
            # are at 30 m only, till 3 s after <at>; at <at> it is put at x y z (TOTK_COOP_TEST_PUT, a short put told as
            # none), so its next put, on the line from the enemy to it, sets its bearing; from 0.5 s after that put it walks
            # back for <walk s>, and stands. B's own pauses are left out of its script: with them it gives A what it runs, and
            # a standing game drops the offers it is sent. A runs the tour as ever, its second pause (its 90 s) after B's walk.
            # The keep range's take on a copy B still runs, the lead, 2026-11-26)
            elseif ($bh.Count -ge 10 -and $bh[9] -match '^out:([\d.]+):(-?[\d.]+),(-?[\d.]+),(-?[\d.]+):([\d.]+)$') {
                $oat = [double]$Matches[1]; $oxyz = "$($Matches[2]),$($Matches[3]),$($Matches[4])"; $ow = [double]$Matches[5]
                $oput = 38 + 3 * [Math]::Ceiling(($oat - 38) / 3)   # (B's first put after <at>: the puts are at 38 s and every 3 s)
                $strB = "$mvSet$bhEq;TOTK_COOP_TEST_STRIKE=38,$($oput + 0.5),3000,30,$bhFirst,0,$bhR$bhAny;TOTK_COOP_TEST_PUT=$oat,$oxyz$(if ($bh[7]) { ";$($bh[7])" })"
                $lines = @(Get-Content (Join-Path $root $ScriptB) | Where-Object { $_ -notmatch '^@\d+ PLUS ' })
                $lines += "@$([int](($oput + 0.5) * 1000)) LSTICK 0 -32767 $([int]($ow * 1000))"
                # (and A's second pause at its 90 s, after B's walk, as before the tour's pauses moved before its steps)
                $la = @(Get-Content (Join-Path $root $ScriptA) | ForEach-Object { $_ -replace '^@56000 PLUS', '@90000 PLUS' -replace '^@58500 PLUS', '@92500 PLUS' })
                $wfa = Join-Path (Join-Path $root $rel) 'out_A.txt'
                New-Item -ItemType Directory -Force (Join-Path $root $rel) | Out-Null
                Set-Content -Encoding ascii $wfa $la
                $ScriptA = $wfa
                $i6 = [array]::IndexOf($args6, '-ScriptA'); $args6[$i6 + 1] = $ScriptA
                New-Item -ItemType Directory -Force (Join-Path $root $rel) | Out-Null
                $wf = Join-Path (Join-Path $root $rel) 'walk_B.txt'
                Set-Content -Encoding ascii $wf $lines
                $ScriptB = $wf
                $i6 = [array]::IndexOf($args6, '-ScriptB'); $args6[$i6 + 1] = $ScriptB
                "  out: B's Link put at $oxyz at $oat s, put 30 m from the $bhFirst at $oput s on that line, then walked back $ow s from $($oput + 0.5) s; B's pauses left out"
            }
            elseif ($bh.Count -ge 10 -and $bh[9] -and $bh[9] -notmatch '^reach:') {
                $wk = $bh[9] -split ':'
                $wr = [double]$wk[0]; $wy = if ($wk[1] -eq 'back') { -32767 } else { 32767 }; $wh = [double]$wk[2]
                $wp = if ($wk.Count -ge 4) { [double]$wk[3] } else { 15 }
                $strA = "$mvSet$bhEq;TOTK_COOP_TEST_STRIKE=38,$($runSecs - 5),$([int]($wp * 1000)),$wr,$bhFirst,0,$bhR$bhAny$(if ($bh[6]) { ";$($bh[6])" })"
                $strB = "$mvSet$bhEq;TOTK_COOP_TEST_STRIKE=$(38 + $wp / 2),$($runSecs - 5),$([int]($wp * 1000)),$wr,$bhFirst,0,$bhR$bhAny$(if ($bh[7]) { ";$($bh[7])" })"
                foreach ($gw in @(@{ n = 'A'; from = 38.0 }, @{ n = 'B'; from = 38.0 + $wp / 2 })) {
                    $src = if ($gw.n -eq 'A') { $ScriptA } else { $ScriptB }
                    $lines = @(Get-Content (Join-Path $root $src))
                    for ($tw = $gw.from + 1; $tw + $wh -le $runSecs - 5; $tw += $wp) { $lines += "@$([int]($tw * 1000)) LSTICK 0 $wy $([int]($wh * 1000))" }
                    New-Item -ItemType Directory -Force (Join-Path $root $rel) | Out-Null
                    $wf = Join-Path (Join-Path $root $rel) "walk_$($gw.n).txt"
                    Set-Content -Encoding ascii $wf $lines
                    if ($gw.n -eq 'A') { $ScriptA = $wf } else { $ScriptB = $wf }
                }
                $i6 = [array]::IndexOf($args6, '-ScriptA'); $args6[$i6 + 1] = $ScriptA
                $i6 = [array]::IndexOf($args6, '-ScriptB'); $args6[$i6 + 1] = $ScriptB
                "  walk: each Link put $wr m from the $bhFirst every $wp s and walked $($wk[1]) $wh s after each put"
            }
            # (a twelfth field "astand:<at s>:<hold s>": game A opens its inventory at <at> and closes it <hold> later, a
            # stand of its own over a moment the setup times, on top of its script's pauses: parts' Talus fixes, an arm
            # thrown while A's world stands, the lead, 2026-11-26)
            if ($bh.Count -ge 12 -and $bh[11] -match '^astand:([\d.]+):([\d.]+)$') {
                $ast = [double]$Matches[1]; $ahd = [double]$Matches[2]
                $asrc = if ([IO.Path]::IsPathRooted($ScriptA)) { $ScriptA } else { Join-Path $root $ScriptA }
                $lines = @(Get-Content $asrc) + @("@$([int]($ast * 1000)) PLUS 150", "@$([int](($ast + $ahd) * 1000)) PLUS 150")
                New-Item -ItemType Directory -Force (Join-Path $root $rel) | Out-Null
                $af = Join-Path (Join-Path $root $rel) 'stand_A.txt'
                Set-Content -Encoding ascii $af $lines
                $ScriptA = $af
                $i6 = [array]::IndexOf($args6, '-ScriptA'); $args6[$i6 + 1] = $ScriptA
                "  astand: A's inventory open from $ast s for $ahd s"
            }
            if ($bhStand) { $strA += ";TOTK_COOP_TEST_STAND=$spawnA;TOTK_COOP_TEST_STAND_AFTER=2"; $strB += ";TOTK_COOP_TEST_STAND=$spawnB;TOTK_COOP_TEST_STAND_AFTER=2" }   # (two level puts first: a hidden Lizalfos notices a Link only near it, coop_notices.c strike_test)
        }
        if ($StrikeA -eq 'off') { $strA = '' } elseif ($StrikeA) { $strA = "TOTK_COOP_TEST_STRIKE=$StrikeA,$reach,$pfx6$up" }
        if ($StrikeB -eq 'off') { $strB = '' } elseif ($StrikeB) { $strB = "TOTK_COOP_TEST_STRIKE=$StrikeB,$reach,$pfx6$up" }
        $exA = @(@($strA, $x.extra, $x.extraA, $ExtraA, $(if ($Moves -and $Spawn) { $spawnSet }), $(if ($wkA) { "TOTK_COOP_TEST_PUT=34,$standA" })) | Where-Object { $_ }) -join ';'
        $exB = @(@($strB, $x.extra, $x.extraB, $ExtraB, $(if ($ClockB) { "TOTK_COOP_TEST_CLOCK=$ClockB" })) | Where-Object { $_ }) -join ';'   # (-ClockB: game B's stamp skewed)
        # (only when not empty: an empty argument is dropped on its way through powershell -File, and -ExtraB was then taken
        # as -ExtraA's value, so a family run with both strikes off failed to start, build/survey-cling4)
        if ($RunId) { $args6 += @('-RunId', "$RunId $($x.f)") }   # (-RunId: the ledger names the case by it and the family)
        if ($exA) { $args6 += @('-ExtraA', $exA) }
        if ($exB) { $args6 += @('-ExtraB', $exB) }
        if ($Rejudge) { $args6 += '-Rejudge' }
        # (the slot claimed again for this family when the one before gave it back, run_pair.ps1 COOP_SLOT_RELEASE)
        if ($slotBy -and -not $Rejudge -and -not ((Test-Path $slotLock) -and ((Get-Content $slotLock -Raw) -match "^$([regex]::Escape($slotBy)) "))) {
            "  slot: claiming slot $slotN again as $slotBy for $($x.f)"
            $s_ = Claim-Slot -Name $slotBy
            if ($s_.SLOT -ne "$slotN") { Release-Slot -Name $slotBy; throw "slot $($s_.SLOT) given, not ${slotN}: this half runs slot $slotN's folders" }
        }
        # (anything the run writes to stderr is kept as a line of its output: under 'Stop' Windows PowerShell 5.1
        # would end the capture at the first such line)
        $ErrorActionPreference = 'Continue'
        $out = @(& powershell @args6 2>&1 | ForEach-Object { "$_" })
        $rc = $LASTEXITCODE
        $ErrorActionPreference = 'Stop'
    } catch { $out += "survey: the run stopped: $($_.Exception.Message)" }
    New-Item -ItemType Directory -Force (Join-Path $root $rel) | Out-Null
    # (a run a guard of run_pair.ps1 stopped stays void when it is judged again: its GUARD line is kept in the record's
    # guard.txt, and -Rejudge, which runs no pair, takes it from there, or from the record's run.txt before it writes
    # that anew. night-moves/Treant, voided by its fall guard, read FAIL 14 on a rejudge of the cut record, the lead,
    # 2026-11-26)
    $guardTxt = Join-Path $root "$rel\guard.txt"
    if ($Rejudge) {
        $kept = @()
        if (Test-Path $guardTxt) { $kept = @(Get-Content $guardTxt | Where-Object { $_ -match '^GUARD: ' }) }
        if (-not $kept.Count -and (Test-Path (Join-Path $root "$rel\run.txt"))) { $kept = @(Get-Content (Join-Path $root "$rel\run.txt") | Where-Object { $_ -match '^GUARD: ' }) }
        if ($kept.Count) {
            $kept | Set-Content $guardTxt
            $gc = [regex]::Match($kept[-1], '\(exit (\d+)\)')
            $rc = if ($gc.Success) { [int]$gc.Groups[1].Value } else { 10 }
            $out = @($kept) + @("survey: -Rejudge: the run was stopped by a guard (guard.txt): void, as it was") + $out
        }
    } else {
        # (only a GUARD line makes a guard.txt: an exit 10 to 19 with none would leave an empty one that -Rejudge reads)
        $gl = @(if ($rc -ge 10 -and $rc -le 19) { $out | Where-Object { $_ -match '^GUARD: ' } })
        if ($gl.Count) { $gl | Set-Content $guardTxt }
        else { Remove-Item $guardTxt -ErrorAction SilentlyContinue }   # (a run no guard stopped: an older run's guard.txt goes)
    }
    $out | Set-Content (Join-Path $root "$rel\run.txt")
    $refused = @($out | Where-Object { $_ -like 'survey: the run stopped: PRECHECK: *' }) | Select-Object -First 1
    if ($refused) {   # (no pair was started: nothing for the ledger)
        $line = "$($x.f) | $($x.place) | REFUSED by the tour's pre-check, not run: $($refused -replace '^survey: the run stopped: PRECHECK: ', '')"
        Add-Content $summary $line
        "  $line"
        continue
    }
    if (-not $Rejudge) { "$([int]((Get-Date) - $t0).TotalSeconds)" | Set-Content (Join-Path $root "$rel\took.txt") }   # (its run time, for the next split)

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
        # (an Earthwake broken off before its burst: the survey's comes after the swings, beside the enemies, where a blow
        # can break it; listed, not asked. A burst whose grave the other game did not shoot stays a FAIL above)
        elseif ($l -match "^  NOT JUDGED (player \d's Earthwake.*)") { $notes += 'an Earthwake broken off' }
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
    # (-Moves: a tour that ended early, its enemy gone (coop_enemy_act.c moves_step): the steps left untested listed;
    # one with no living enemy to ask after its wait is a FAIL of the tour itself)
    # (and what the tour did, from each step's outcome line in both games (coop_enemy_act.c moves_step_said), a step
    # taken at its best in either: performed, a sequence ended at once, asked and not performed, not asked. M steps;
    # K asked; S performed of the M' startable, M less the E sequences that ended at once, which are listed and keep the
    # run from passing. VOID when S is under 80 % of M', or M' under half of M: a tour that did not do its moves judges
    # nothing of them (the lead's rule of 2026-11-25))
    $tourLine = ''; $tourVoid = ''; $tourOpen = ''; $tourHeld = ''
    if ($Moves -and $bh) {   # (-Setup: the matrix of the setup's rows, every row shown; its last line the batch line's part)
        $mx = @(& (Join-Path $root '.venv\Scripts\python.exe') (Join-Path $PSScriptRoot 'behaviour_matrix.py') (Join-Path $root $rel) (Join-Path $PSScriptRoot 'behaviour_setups.txt') $x.f $Setup 2>&1 | ForEach-Object { "$_" })
        $mx | Where-Object { $_ -notmatch '^BEHAVIOURS: ' } | ForEach-Object { "  $_" }
        $mx | Set-Content (Join-Path $root "$rel\matrix.txt")
        $ml = @($mx | Where-Object { $_ -match '^BEHAVIOURS: ' }) | Select-Object -Last 1
        $tourLine = if ($ml) { $ml -replace '^BEHAVIOURS: ', '' } else { 'no matrix line (behaviour_matrix.py failed)' }
        if (-not $ml) { $tourVoid = $tourLine } elseif ($ml -match '; VOID: (.*)$') { $tourVoid = "the setup failed: $($Matches[1])" }
        if ($ml -match 'not on the copy ([1-9]\d*)') { $fail += "$($Matches[1]) behaviours the enemy performed not shown on its copy (matrix.txt)" }
        if ($ml -match 'missing \(not picked\) (\d+), setup unproven (\d+)' -and ([int]$Matches[1] + [int]$Matches[2])) { $tourOpen = "$($Matches[1]) behaviours not picked, $($Matches[2]) setups unproven" }
    } elseif ($Moves) {
        $best = @{}; $what = @{}; $mN = 0
        $rank = @{ 'not run here' = 0; 'not asked' = 1; 'asked, not performed' = 2; 'ended at once' = 3; 'preempted at once' = 3; 'performed' = 4; 'not startable' = -1 }
        foreach ($g in 'A', 'B') {
            $lg = Join-Path $root "$rel\$g\totk.log"
            foreach ($m in @(Select-String -Path $lg -Pattern 'test: moves: (.*) at step (\d+) of (\d+): steps \d+ to \d+ untested' -ErrorAction SilentlyContinue)) {
                $w = $m.Matches[0].Groups
                if ($w[1].Value -like 'FAIL of the tour*') { $fail += "the tour in $g had no living enemy to ask from step $($w[2].Value) of $($w[3].Value)" }
                else { $notes += "in $g $($w[1].Value) at step $($w[2].Value) of $($w[3].Value)" }
            }
            foreach ($m in @(Select-String -Path $lg -Pattern 'test: moves: (\d+) moves from ' -ErrorAction SilentlyContinue)) { $mN = [Math]::Max($mN, [int]$m.Matches[0].Groups[1].Value) }
            foreach ($m in @(Select-String -Path $lg -Pattern 'test: moves: step (\d+) of (?:\d+|open) \(([^)]*)\) ends: (performed|ended at once|preempted at once|not startable|asked, not performed|not asked|not run here)' -ErrorAction SilentlyContinue)) {
                $w = $m.Matches[0].Groups; $s = [int]$w[1].Value; $r = $rank[$w[3].Value]
                $what[$s] = $w[2].Value
                # (not startable here beats not run there: the game that ran the enemy is the one that knows)
                if (-not $best.ContainsKey($s) -or ($r -gt $best[$s] -and -not ($best[$s] -eq -1 -and $r -eq 0)) -or ($r -eq -1 -and $best[$s] -eq 0)) { $best[$s] = $r }
            }
        }
        # (what the toured enemy held: each game's snapshots' "eq" of the actors named by the tour's prefix. The spawn
        # gives a test-made enemy nothing (research G8 3.1): Moriblin r4's eight slots were empty all run, the reader's read
        # of 2026-11-25, so a tour's verbs and sequences ran unarmed whatever their weapon class)
        $held = @{}
        if ($mvPfx) {
            foreach ($g in 'A', 'B') {
                $cj = Join-Path $root "$rel\$g\check.jsonl"
                if (-not (Test-Path $cj)) { continue }
                foreach ($ln in [IO.File]::ReadLines($cj)) {
                    if (-not $ln.StartsWith('{"k":"s"')) { continue }
                    foreach ($mm in [regex]::Matches($ln, '"n":"' + [regex]::Escape($mvPfx) + '[^"]*"[^{}]*?"eq":\[((?:\["[^"]*",-?\d+\],?)*)\]')) {
                        foreach ($q in [regex]::Matches($mm.Groups[1].Value, '\["([^"]+)",')) { $held[$q.Groups[1].Value] = 1 }
                    }
                }
            }
            $tourHeld = if ($held.Count) { "held: $(@($held.Keys | Sort-Object) -join ', ')" } else { 'held: nothing (all its equipment slots empty in both games'' snapshots)' }
        }
        if (-not $mN -or -not $best.Count) { $tourVoid = 'no step outcome lines in either log (an exe before them, or the tour never began)' }
        else {
            $asked = @($best.Keys | Where-Object { $best[$_] -ge 2 }).Count
            $tPerf = @($best.Keys | Where-Object { $best[$_] -eq 4 }).Count
            $once = @($best.Keys | Where-Object { $best[$_] -eq 3 } | Sort-Object)
            # (a sequence of another form's container, a mount's or a seat's, cannot be asked of the enemy on foot: out of
            # M', listed; moves-r6 Bokoblin_Archer's last six steps, HorseRide and RideSeat, read "not asked")
            # (the runtime says so only when a game owning the enemy asks the step; a step neither game ran is told by its
            # container's size: a verb's steps asked of a container of N records name the enemy's own, and that verb's
            # steps from a container of another size are another form's. moves-live2 Bokoblin: the Middle went to B after
            # B's tour had ended, so HorseRide's 4 and RideSeat's 2 read "not run here" in both and counted as startable)
            $seqOf = @{}; $ownN = @{}
            foreach ($g in 'A', 'B') {
                foreach ($m in @(Select-String -Path (Join-Path $root "$rel\$g\totk.log") -Pattern "test: moves: step (\d+) of \d+: action sequence \d+ of (\d+) in brain verb (\d+)'s container" -ErrorAction SilentlyContinue)) {
                    $w = $m.Matches[0].Groups; $seqOf[[int]$w[1].Value] = @($w[3].Value, $w[2].Value)
                }
            }
            foreach ($s in $seqOf.Keys) { if ($best.ContainsKey($s) -and $best[$s] -ge 2) { $ownN["$($seqOf[$s][0])|$($seqOf[$s][1])"] = 1; $ownN[$seqOf[$s][0]] = 1 } }
            foreach ($s in @($seqOf.Keys)) {
                $vb, $cn = $seqOf[$s]
                if ($best.ContainsKey($s) -and $best[$s] -ge 0 -and $best[$s] -le 1 -and $ownN.ContainsKey($vb) -and -not $ownN.ContainsKey("$vb|$cn")) { $best[$s] = -1 }
            }
            $noStart = @($best.Keys | Where-Object { $best[$_] -eq -1 } | Sort-Object)
            $startable = $mN - $once.Count - $noStart.Count
            $notPerf = @(1..$mN | Where-Object { -not $best.ContainsKey($_) -or ($best[$_] -lt 3 -and $best[$_] -ge 0) })
            # (what a player sees, check.py's step judge: a move counts when its owner started an animation, armed an
            # attack or made an effect in it, and is shown when the copy played them; the AI's 0.5 s hold alone is not)
            $visLine = @($checkTxt | Where-Object { $_ -match '^Survey counts: tour visible: (\d+) moves visible on the owner, (\d+) shown' }) | Select-Object -Last 1
            $vis = if ($visLine -and $visLine -match '^Survey counts: tour visible: (\d+) moves visible on the owner, (\d+) shown') { @([int]$Matches[1], [int]$Matches[2]) } else { $null }
            # (steps whose enemy stood beyond 40 m of every Link in both games, check.py "out of reach": no player saw them, so
            # the visible share is of the startable steps less those, and they are listed: build/night-moves/Giant)
            $reachOut = if ($visLine -and $visLine -match 'out of reach: (\d+) steps \(([\d,]+)\)') { @([int]$Matches[1], $Matches[2]) } else { @(0, '') }
            $visOf = $startable - $reachOut[0]
            $tourLine = "$(if ($tourHeld) { "$tourHeld; " })moves $mN; asked $asked; performed $tPerf of startable $startable; $(if ($vis) { "VISIBLE $($vis[0]) of startable $startable$(if ($reachOut[0]) { " less $($reachOut[0]) out of reach (steps $($reachOut[1]): its enemy beyond 40 m of every Link)" }), shown on the copy $($vis[1])" } else { 'visible ? (no step judge line)' }); ended at once $($once.Count)$(if ($once) { " ($(($once | ForEach-Object { "step $_ $($what[$_])" }) -join ', '))" })$(if ($noStart) { "; not startable (another form's): steps $($noStart -join ',')" })$(if ($notPerf) { "; not performed: steps $($notPerf -join ',')" })"
            if ($startable -lt $mN / 2) { $tourVoid = "startable $startable of $mN steps, under half" }
            elseif ($startable -le 0 -or $tPerf / $startable -lt 0.8) { $tourVoid = "performed $tPerf of startable $startable, under 80 %" }
            elseif (-not $vis) { $tourVoid = 'no step judge line from check.py: the moves a player could see are not counted' }
            # (but a tour that lost its enemy for more than a quarter of its steps did not test them: void, named)
            elseif ($reachOut[0] -gt $startable / 4) { $tourVoid = "out of reach $($reachOut[0]) of startable $startable (steps $($reachOut[1])): its enemy beyond 40 m of every Link, no leash put on a recorded floor near it" }
            elseif ($visOf -le 0 -or $vis[0] / $visOf -lt 0.8) {
                # (a Link fell: the checker judged the record only up to 3 s before the fall, step6_run.ps1, and the steps
                # after it read "no copy", not held with nothing to see: build/night-moves/Horablin, 11 of 29, 27 judged whole)
                $fellCut = @($out | Where-Object { $_ -match 'a Link fell .*: the checker judges the record up to' }) | Select-Object -First 1
                $tourVoid = if ($fellCut) { "visible $($vis[0]) of $visOf, under 80 %, judged only before a fall ($($fellCut.Trim()))" }
                            else { "visible $($vis[0]) of $visOf (startable $startable$(if ($reachOut[0]) { " less $($reachOut[0]) out of reach" })), under 80 % (the rest held by the AI with nothing to see)" }
            }
            if ($once) { $tourOpen = "$($once.Count) sequences ended or preempted at once, untested" }
        }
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
        $njLines = @($checkTxt | Where-Object { $_ -cmatch '^NOT JUDGED' })   # (case-sensitive: check.py's "Not judged in this pass" before a PASS is no verdict)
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
    # (what the fight exercised, from check.py's "Survey counts" lines, by the family's names: at least 2 blows of each
    # game's own Link landed on them in that game, at least 1 blow of theirs on a Link, and, for a family whose enemies
    # die within the swings ("dies"), one death seen in both games. Short of it, NOT JUDGED, never PASS: the ninth
    # survey's swings landed no blow in any family, so no run had judged a player's hit on the other game's enemy)
    function CountOf($line, $part) {
        $n = 0
        if ($line -and $line -match $part) {
            foreach ($kv in ($Matches[1] -split ', ')) { if ($kv -match '^(\S+)=(\d+)$') { $k = $Matches[1]; $v = [int]$Matches[2]; if (@($prefixes | Where-Object { $_ -and $k.StartsWith($_) }).Count) { $n += $v } } }
        }
        $n
    }
    $landedLine = @($checkTxt | Where-Object { $_ -match "^Survey counts: Link blows landed" }) | Select-Object -First 1
    $hitA = CountOf $landedLine 'A: (.*?); B: '
    $hitB = CountOf $landedLine '; B: (.*)$'
    $onLink = CountOf (@($checkTxt | Where-Object { $_ -match '^Survey counts: enemy blows on a Link' }) | Select-Object -First 1) 'on a Link: (.*)$'
    $deaths = CountOf (@($checkTxt | Where-Object { $_ -match '^Survey counts: deaths seen' }) | Select-Object -First 1) 'both games: (.*)$'
    $fightNote = "fight: A's Link landed $hitA, B's $hitB, the family on a Link $onLink, deaths in both games $deaths"
    # (a wake put's place, its "wake" field: an enemy must leave its Sleep clip on its owner, check.py wakes_judged, or the
    # wake did not work and the tour judged sleeping enemies: setup unproven, not judged, never a pass)
    if ($wkA) {
        $wkLine = @($checkTxt | Where-Object { $_ -match '^Survey counts: wakes: (\d+) ' }) | Select-Object -Last 1
        if (-not $wkLine -or $wkLine -match '^Survey counts: wakes: 0 ') { $nj += "the wake: no enemy woke on its owner, out of a Sleep clip or its hiding (setup unproven: the wake put at $wkA woke nothing)" }
        else { $fightNote += "; wakes: $($wkLine -replace '^Survey counts: wakes: ', '')" }
    }
    # (a move or behaviour tour swings no sword: survey_a_moves.txt and survey_b_moves.txt leave the Y swings out, so it
    # is judged on its steps and the Links' own blows are not asked. Golem's move tour, with its only finding another family's,
    # read NOT JUDGED for "A's Link landed 0 blows on the family (2 asked)", build/night-moves/Golem, 2026-11-26)
    # (only the two "Link landed" asks go: the family's blow on a Link stays asked of a move tour of a family that fights
    # on foot (no "nofight"), a death in both games of a -Kill tour of a family that dies ("dies"), and a record with no counts is not judged, the lead's
    # review of d9e8e4a71. A behaviour setup asks its own question, and its fight is a note)
    if ($Moves -and -not $bh) {
        if (-not $landedLine) { $nj += 'the fight: no counts from the checker' }
        else {
            $short = @()
            if ($onLink -lt 1 -and -not $x.nofight) { $short += 'no blow of the family on a Link' }
            if ($Kill -and $x.dies -and $deaths -lt 1) { $short += 'no death of the family seen in both games' }   # (a family that dies, as the fight's branch asks)
            if ($short) { $nj += "the fight: $($short -join ', ')" }
        }
    }
    elseif ($bh) { if (-not $landedLine) { $nj += 'the fight: no counts from the checker' } }
    elseif ($landedLine) {
        $short = @()
        if ($hitA -lt 2) { $short += "A's Link landed $hitA blows on the family (2 asked)" }
        if ($hitB -lt 2) { $short += "B's Link landed $hitB blows on the family (2 asked)" }
        if ($onLink -lt 1) { $short += 'no blow of the family on a Link' }
        if ($x.dies -and $deaths -lt 1) { $short += 'no death of the family seen in both games' }
        if ($short) { $nj += "the fight: $($short -join ', ')$(if ($x.nofight) { " ($($x.nofight))" })" }
    } else { $nj += 'the fight: no counts from the checker' }
    $last = ($out | Where-Object { $_ -match '^(PASS|FAIL|NOT JUDGED)' } | Select-Object -Last 1)
    $why = @($out | Where-Object { $_ -match 'Cannot|error|exception|stopped' } | Select-Object -First 1) + @($out | Where-Object { $_.Trim() } | Select-Object -Last 1)
    # (a guard of run_pair.ps1 stopped the run, exit 10 to 14: void, logged so by run_pair.ps1; its builder runs it again)
    $gl = @($out | Where-Object { $_ -match '^GUARD: ' } | Select-Object -Last 1)
    $verdict = if ($rc -ge 10 -and $rc -le 19) { "VOID (run it again: $(if ($gl) { $gl[0] -replace '^GUARD: ', '' } else { "guard exit $rc" }))" }
               elseif (-not $last) { "NOT JUDGED (the run did not finish: $($why[0].Trim()))" }
               elseif ($fail) { "FAIL ($(($fail | Select-Object -Unique) -join '; '))" }
               elseif ($nj) { "NOT JUDGED ($(($nj | Select-Object -Unique) -join '; '))" }
               elseif ($standing) { "PASS standing (lag and stutter not measured: $standing)" }
               elseif ($rc -eq 0) { 'PASS' }
               elseif ($last -match '^PASS on the rest; NOT JUDGED: (.*)' -and -not @($Matches[1] -split '; ' | Where-Object { $_ -notmatch "^player \d's Earthwake" }).Count) { 'PASS' }
               elseif ($last -match '^PASS on the rest; NOT JUDGED: (.*)') { "NOT JUDGED ($($Matches[1]))" }
               elseif ($last -match '^FAIL' -and $dropped) { "PASS (step6_run.ps1's FAIL was $(($dropped | Select-Object -Unique) -join ', '))" }
               else { "NOT JUDGED ($last; nothing of the family's named)" }
    if ($tourVoid -and $verdict -notmatch '^VOID') { $verdict = "VOID (AI-action coverage: $tourVoid)" }
    elseif ($tourOpen -and $verdict -match '^PASS') { $verdict = "PASS on the rest; OPEN: $tourOpen" }
    if ($x.env) { $notes += "run with $($x.env)" }
    if ($notes) { $verdict += " [$(($notes | Select-Object -Unique) -join '; ')]" }
    # (the load: each game's fps and frames over 33 ms, GPU time and peak commit; the family's largest lag, stutter, phase)
    $load = @()
    foreach ($g in 'A', 'B') {
        $lg = Join-Path $root "$rel\$g\totk.log"
        $ms = @(); $over = 0; $gpu = @()
        if (Test-Path $lg) {
            foreach ($m in Select-String -Path $lg -Pattern 'coop: perf: \d+ frames in 10 s: mean ([0-9.]+) ms, longest \d+ ms, (\d+) over 33 ms') { $ms += [double]$m.Matches[0].Groups[1].Value; $over += [int]$m.Matches[0].Groups[2].Value }
            foreach ($m in Select-String -Path $lg -Pattern 'perf: frame \d+: gpu avg ([0-9.]+) ms') { $gpu += [double]$m.Matches[0].Groups[1].Value }
        }
        $fps = if ($ms.Count) { '{0:N1}' -f (1000.0 / (($ms | Measure-Object -Average).Average)) } else { '?' }
        $gt = if ($gpu.Count) { '{0:N2} ms' -f ($gpu | Measure-Object -Average).Average } else { '?' }
        $mf = Join-Path $root "$rel\$g\memory.txt"
        $cm = if ((Test-Path $mf) -and ("$(Get-Content $mf -TotalCount 1)" -match 'peak commit ([0-9.]+) GB')) { "$($Matches[1]) GB" } else { '?' }
        $cj = Join-Path $root "$rel\$g\check.jsonl"   # (frame-time p95 and p99 from its frame lines, tools\coop\frame_times.py)
        $ft = if (Test-Path $cj) { "$(& (Join-Path $root '.venv\Scripts\python.exe') (Join-Path $root 'tools\coop\frame_times.py') $cj 2>$null)" -replace ' over \d+ frames', '' } else { '?' }
        $load += "$g fps $fps ($over over 33 ms), frame $ft, gpu $gt, commit $cm"
    }
    $lagMax = $null; $stMax = $null; $phMax = $null; $ours = $false
    foreach ($l in $checkTxt) {
        if ($l -match '^  (Enemy_\S+) [pr][0-9a-f]+ \(run by [AB]\): lag (\d+) ms\b.*?stutter ([0-9.]+)x') {   # (check.txt's "lag 70 ms (least error at 73), ...", a spawned enemy's id r...)
            $n = $Matches[1]; $ours = @($prefixes | Where-Object { $_ -and $n.StartsWith($_) }).Count -gt 0
            if ($ours) { if ($null -eq $lagMax -or [int]$Matches[2] -gt $lagMax) { $lagMax = [int]$Matches[2] }; if ($null -eq $stMax -or [double]$Matches[3] -gt $stMax) { $stMax = [double]$Matches[3] } }
        } elseif ($ours -and $l -match 'phase p95 ([0-9.]+) s') { if ($null -eq $phMax -or [double]$Matches[1] -gt $phMax) { $phMax = [double]$Matches[1] }; $ours = $false }
        elseif ($l -match '^  \S') { $ours = $false }
    }
    $load += "lag max $(if ($null -ne $lagMax) { "$lagMax ms" } else { '?' }), stutter max $(if ($null -ne $stMax) { "$($stMax)x" } else { '?' }), phase p95 max $(if ($null -ne $phMax) { "$phMax s" } else { '?' })"
    # (each game's net send and receive rate, mean and p95, from check.py's "Survey counts: net" line (the audit's "net",
    # runtime/coop_net.c coop_net_rate_audit); a record from before it has none)
    $netLine = @($checkTxt | Where-Object { $_ -match '^Survey counts: net: ' }) | Select-Object -First 1
    $load += if ($netLine) { "net: $(($netLine -replace '^Survey counts: net: ', '') -replace ' \(most sent: [^()]*(\([^()]*\)[^()]*)*\)', '')" } else { 'net: ?' }
    # (a special case: its proof, from both logs: the forced calls, the move's commands by the owner in one game and by the
    # copy in the other, and its log lines; short of the proof the case is NOT JUDGED, never PASS)
    if ($x.special) {
        $pr = @{}; $forced = 0; $answered = 0; $logHit = $false
        foreach ($g in 'A', 'B') {
            $lg = Join-Path $root "$rel\$g\totk.log"
            $pr[$g] = @{ o = @(); c = @() }
            if (-not (Test-Path $lg)) { continue }
            # (a forced verb is the enemy's own request rewritten to it, coop_enemy_act.c en_test_verb_req: counted by its line)
            foreach ($m in Select-String -Path $lg -Pattern 'coop: test: verb: .* rewritten to verb') { $forced++; $answered++ }
            if ($x.logproof -and (Select-String -Path $lg -Pattern $x.logproof -Quiet)) { $logHit = $true }
            foreach ($m in Select-String -Path $lg -Pattern 'coop: en: pos: \S+ \S+ ([oc]) (?:\S+ ){7}(\S+) ') {
                $cmd = $m.Matches[0].Groups[2].Value
                if ($x.proof -and $cmd -match $x.proof) { $pr[$g][$m.Matches[0].Groups[1].Value] += $cmd }
            }
        }
        $byOwner = @('A', 'B' | Where-Object { $pr[$_].o.Count }); $byCopy = @('A', 'B' | Where-Object { $pr[$_].c.Count })
        $both = @($byOwner | Where-Object { $o = $_; @($byCopy | Where-Object { $_ -ne $o }).Count }).Count -gt 0
        $shown = @(foreach ($g in 'A', 'B') { foreach ($r in 'o', 'c') { if ($pr[$g][$r].Count) { "$g $(if ($r -eq 'o') { 'owner' } else { 'copy' }) $(($pr[$g][$r] | Select-Object -Unique) -join '/') x$($pr[$g][$r].Count)" } } }) -join ', '
        $ok = (-not $x.proof -or $both) -and (-not $x.logproof -or $logHit)
        $specNote = "special $($x.special): forced $forced times; the move /$($x.proof)/ $(if ($shown) { $shown } else { 'not played' })$(if ($x.logproof) { "; its log proof $(if ($logHit) { 'found' } else { 'not found' })" }): $(if ($ok) { 'proved' } else { 'NOT PROVED' })"
        if (-not $ok) { $verdict = if ($verdict -match '^PASS') { "NOT JUDGED (the special move not proved)" } else { $verdict } }
        $notes += $specNote
        if ($verdict -notmatch '\[') { $verdict += " [$specNote]" } else { $verdict = $verdict -replace '\]$', "; $specNote]" }
    }
    $line = "$($x.f) | $($x.place) | $verdict |$(if ($tourLine) { " AI-action coverage: $tourLine |" }) findings: $(if ($kinds) { $kinds -join ', ' } else { 'none' }) | other families' findings: $(if ($null -ne $other) { $other } else { '?' }) | refused: $([int]$req) requests, $([int]$calls) engine calls | FATAL: $fatal | $fightNote | load: $($load -join '; ')$(if ($FullQuality) { ' (the game''s own graphics)' })"
    Add-Content $summary $line
    "  $line"
    if ($rc -ge 10 -and $rc -le 19) { $voidRc = $rc; $voided += $x.f }
}
"Summary: $($summary.Substring($root.Length + 1))"
# (a family a guard stopped: the survey ends with that guard's code, the last one, so its builder runs those again)
if ($voided) { "VOID, to run again: $($voided -join ',')"; exit $voidRc }
