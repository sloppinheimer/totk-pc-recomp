# The enemy survey (docs/coop/PLAN.md, "Survey"): one short scripted two-game fight per overworld enemy family, as the
# sync is today, judged by the reports step6_run.ps1 already runs (check.py for the enemies, sync_audit.py for the
# Links, objects and weather). Each family's run is step6_run.ps1 at the family's place (-PutA, -PutB) with
# survey_a.txt and survey_b.txt: both Links put by the group, a pause each, B walking in, both swinging with the sword
# beside the family's enemies, an Earthwake each after the swings, and a second pause each after the fight (so each game pauses once while it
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
# other families' places.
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
# placements. Desert places (Sandworm, Zombie) are hot by day: a Link without heat gear loses hearts there, and a
# death shows in the run's "Link died" line. The Yiga place is in the Gerudo Highlands at 434 m, its temperature not
# read. The selection scripts and their output are in the shared notes of the
# sessions that built this (survey-scripts: scan.py, final.py, final.txt), not in the repository.
param([string]$Family = '', [int]$Seconds = 160, [string]$BDir = 'build\v143b', [switch]$Plan, [switch]$Rejudge)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
Set-Location $root

# The places (each family's puts, names and settings) and the families left out: tools\coop\survey_places.ps1.
. (Join-Path $PSScriptRoot 'survey_places.ps1')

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
        # (each Link put before each of its scripted swings beside the nearest of the family's enemies, facing it:
        # TOTK_COOP_TEST_STRIKE, coop_notices.c strike_test; 0.2 s before survey_a.txt's taps from 66 s and
        # survey_b.txt's from 62 s, one every 0.8 s)
        $pfx6 = @($(if ($x.counted) { $x.counted } else { $line6 }) -split ',' | Where-Object { $_ }) -join '|'
        $reach = if ($x.reach) { $x.reach } else { '1.8' }
        $args6 += @('-ExtraA', "TOTK_COOP_TEST_STRIKE=65.8,84,800,$reach,$pfx6", '-ExtraB', "TOTK_COOP_TEST_STRIKE=61.8,80,800,$reach,$pfx6")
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
    if ($landedLine) {
        $short = @()
        if ($hitA -lt 2) { $short += "A's Link landed $hitA blows on the family (2 asked)" }
        if ($hitB -lt 2) { $short += "B's Link landed $hitB blows on the family (2 asked)" }
        if ($onLink -lt 1) { $short += 'no blow of the family on a Link' }
        if ($x.dies -and $deaths -lt 1) { $short += 'no death of the family seen in both games' }
        if ($short) { $nj += "the fight: $($short -join ', ')$(if ($x.nofight) { " ($($x.nofight))" })" }
    } else { $nj += 'the fight: no counts from the checker' }
    $last = ($out | Where-Object { $_ -match '^(PASS|FAIL|NOT JUDGED)' } | Select-Object -Last 1)
    $why = @($out | Where-Object { $_ -match 'Cannot|error|exception|stopped' } | Select-Object -First 1) + @($out | Where-Object { $_.Trim() } | Select-Object -Last 1)
    $verdict = if (-not $last) { "NOT JUDGED (the run did not finish: $($why[0].Trim()))" }
               elseif ($fail) { "FAIL ($(($fail | Select-Object -Unique) -join '; '))" }
               elseif ($nj) { "NOT JUDGED ($(($nj | Select-Object -Unique) -join '; '))" }
               elseif ($standing) { "PASS standing (lag and stutter not measured: $standing)" }
               elseif ($rc -eq 0) { 'PASS' }
               elseif ($last -match '^PASS on the rest; NOT JUDGED: (.*)' -and -not @($Matches[1] -split '; ' | Where-Object { $_ -notmatch "^player \d's Earthwake" }).Count) { 'PASS' }
               elseif ($last -match '^PASS on the rest; NOT JUDGED: (.*)') { "NOT JUDGED ($($Matches[1]))" }
               elseif ($last -match '^FAIL' -and $dropped) { "PASS (step6_run.ps1's FAIL was $(($dropped | Select-Object -Unique) -join ', '))" }
               else { "NOT JUDGED ($last; nothing of the family's named)" }
    if ($x.env) { $notes += "run with $($x.env)" }
    if ($notes) { $verdict += " [$(($notes | Select-Object -Unique) -join '; ')]" }
    $line = "$($x.f) | $($x.place) | $verdict | findings: $(if ($kinds) { $kinds -join ', ' } else { 'none' }) | other families' findings: $(if ($null -ne $other) { $other } else { '?' }) | refused: $([int]$req) requests, $([int]$calls) engine calls | FATAL: $fatal | $fightNote"
    Add-Content $summary $line
    "  $line"
}
"Summary: build\survey\summary.txt"
