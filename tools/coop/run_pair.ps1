# Two games on this PC in one co-op session through a local relay (server/coop_relay.py): game A plays -ScriptA, game B
# plays -ScriptB with no real input. Each runs on a copy of the 1.4.3 profile and logs to its own folder
# (build\v143 and build\v143b, the second made of links to the first's files). Prints both games' co-op lines.
#   powershell -ExecutionPolicy Bypass -File tools\coop\run_pair.ps1 [-Seconds 90]
#   -FakeGearA "Weapon_Sword_070,Weapon_Bow_001,Weapon_Shield_001": game A reports these items (see coop_players.c)
#   -ShotsA / -ShotsB w20-30:2 -ShotsDir <dir>: that game saves screenshots (TOTK_SHOTS syntax, boot.c) in <dir>\A or \B
#   -FakeDyeA ",,,,3,3": game A reports these armor dyes (slot order; empty keeps the real one)
#   -QuitBAfter 60: game B is closed 60 s after it starts (a player leaving)
#   -SpawnA / -SpawnB "Enemy_Bokoblin_Junior@20": that game spawns the actor beside its Link at that world time
#   -ShotsSmall: the screenshots box-filtered to 480x270 (else full size)
#   -Profile build\prof-play-1: both games play copies of that profile instead of the 1.4.3 one (it is not written)
#   -BDir build\v143c: game B runs from that folder instead of build\v143b (a stuck game may hold its totk.exe)
#   -FakeAtA 25: game A's fakes (-FakeGearA, -FakeDyeA, -FakeHandA) apply only from 25 s into its world
#   -MarkShotsA / -MarkShotsB 30-60:2: that game saves the swapchain image, the overlay's map markers included, at those
#    world seconds as <ShotsDir>\A-overlay\mark-<s>.png (TOTK_COOP_TEST_MARKSHOTS; -ShotsA/-ShotsB save the picture
#    before the overlay); -MarkSelf: both games also mark their own Link and log the map transform every 2 s
#   -Port 41950: the relay on that UDP port (41900 may be taken by a game hosting on this PC)
#   -EnvA / -EnvB "TOTK_COOP_TEST_TRAVEL=40;TOTK_COOP_TEST_NOTICESHOT=1": these settings for that game only
#   -StopWhen "A:handed over||B:made, 4 of 4": stop as soon as every pattern (a regex; A: or B: says whose log, *: either) has
#    appeared, -StopGrace seconds later (default 3); -Seconds stays the limit
#   -ADir build\v143d -Tag 2: a second pair beside another one: A runs from that folder (made of links to build\v143 like
#    -BDir), the profiles and the relay log are named after the tag, and only this pair's games are stopped (give each
#    pair its own -ADir, -BDir and -Port)
#   At the end, the mismatch checker (tools\coop\check.py) compares what the two games showed of the enemies
#    (logs\check.jsonl, written with TOTK_COOP_DEBUG=1) and prints its report
#   -Nudge 40,8,5: a test of the checker (TOTK_COOP_TEST_NUDGE, runtime/coop_check.c): from 40 world seconds game B
#    shows its first enemy copy 5 m east of where its owner has it, for 8 s; the report must list it
#   -Row 1: the two windows placed side by side on that row of a 2x2 grid (A left, B right; row 0 at the top), so two
#    pairs can be watched at once
#   -OutputRes 1280x720 -RenderScale 50 -ShadowRes 512 (the defaults: a test run's lower graphics, so two pairs fit on
#    one PC; the tester's decision, 2026-11-20): TOTK_OUTPUT_RES (1280x720 is the least runtime/resolution.c takes),
#    TOTK_RENDER_SCALE and TOTK_SHADOW_RES for both games; 'game' leaves one to the game's own. TOTK_FPS_LIMIT is not
#    touched: the checks measure against 60 fps. play_two.ps1 and play_family.ps1, the tester's own play, set none.
#   Each game's memory commit (its private bytes) is sampled every second and the free memory of the PC every 5 s;
#    each game's logs\memory.txt gets its peak and last commit and the PC's least free memory, and a "memory:" line
#    is printed
#   The guards (a run that cannot be judged is stopped at once, so its builder can run it again instead of waiting it
#    out; the tester asked for 90 % of runs to count, 2026-11-23). Each prints a "GUARD:" line and ends the run with
#    its own exit code, after the games and the relay are stopped and the logs printed (the checker is not run):
#    - 10, fps: from 10 s after the first put on, and in each game 10 s after its own latest put that takes it to new
#      ground (any but a strike's: a travel loads); before any put, from 90 s after the start; a game's "coop: perf"
#      window (10 s of frames, the line every judge reads), its longest frame left out, under the floor: 58 fps for a run judged on timing or
#      motion (stutter, lag, arming windows, a copy's clip steadiness), which a hitch of the PC fakes; a run that asks only
#      yes or no (a lift, a body made, a crash) passes -FpsFloor 45 or sets $env:COOP_FPS_FLOOR = 45, and its timing
#      numbers are then not judged (the tester's decision, 2026-11-23);
#    - 11, fall: a Link more than 5 m below where any put left it (its first recorded place after it), within 10 s (logs\check.jsonl's place,
#      once a second); -FallGuard 'B' guards B's Link alone (glide_test.ps1: A's glides down on purpose), '' none;
#    - 12, place: a Link more than 3 m from the place it was put at, 3 s after the put (puts that name their place:
#      "this Link put at", a travel's once it "is there", a travel back), with the put's line as the place's name.
#      A strike's put names none and has no place check: it puts the Link by an enemy that moves (a Link on a walking
#      Talus, a Link the fight knocks back), so 3 s on it stands where the fight took it; its fall is guarded.
#      Nor is a Link that a record showed standing within 3 m of its place and that was then knocked off it: an AS
#      command of this Link's beginning "Damage" (the record's "pc" row) after that record. The run goes on, a "place:"
#      line says so. A put that never landed at its place still stops the run.
#    - Any put ends the older puts' place and fall checks in that game: it moves the Link on purpose (the fort test's
#      strike put A on the Talus 1 s after A's travel, build/talus-on14).
#    - 17, path: a game that has not logged "joined as player" 30 s after it started, the likely cause named (its net
#      version against the relay script's, the relay gone, or another process on the port); the versions are printed
#      at the start.
#   A run whose game wrote a FATAL ends with 13 (crash-ours), and one whose game closed before the end on its own with
#    no FATAL with 14 (crash-game) [guess: that such a close is the game's own fault, not ours].
#   Each of these is logged to the run ledger (C:\Dev\totkCoop\build\run-ledger.ps1) as void with its reason, named
#    -LedgerName (else $env:COOP_RUN_BY, else 'run_pair') and -RunId (else the shots folder, else the tag and time).
#    A run that ends well is not logged here: its builder logs it judged or void after judging.
#   - 15, clash: at the start, any other totk.exe still running after 30 s (another pair, the tester's game), unless the lead's
#     build\gpu-two-pairs.flag exists: no pair is started, logged void (clash).
#   - 18, slot: at the start, no GPU slot held (build\gpu-slot.ps1), or none held by the runner's own name
#     (-LedgerName or $env:COOP_RUN_BY) when it gives one: no pair is started, logged void (slot).
#   -NoGuards: none of them (a hand play, a test of the guards' own reading)
param([int]$Seconds = 90, [string]$ScriptA = "tools\coop\walk.txt", [string]$ScriptB = "tools\coop\idle.txt", [string]$FakeGearA = "", [string]$FakeDyeA = "", [string]$FakeHandA = "",
      [string]$ShotsA = "", [string]$ShotsB = "", [string]$ShotsDir = "", [int]$QuitBAfter = 0, [string]$FakeAtA = "", [string]$SpawnA = "", [string]$SpawnB = "", [string]$Profile = "build\profile-v143", [switch]$ShotsSmall, [string]$BDir = "build\v143b",
      [string]$MarkShotsA = "", [string]$MarkShotsB = "", [switch]$MarkSelf, [string]$EnvA = "", [string]$EnvB = "", [int]$Port = 41900,
      [string]$StopWhen = "", [int]$StopGrace = 3, [string]$ADir = "build\v143", [string]$Tag = "", [int]$Row = 0, [string]$Nudge = "",
      [string]$OutputRes = '1280x720', [string]$RenderScale = '50', [string]$ShadowRes = '512',
      [string]$FallGuard = 'AB', [switch]$NoGuards, [string]$LedgerName = '', [string]$RunId = '',
      [double]$FpsFloor = $(if ($env:COOP_FPS_FLOOR) { [double]$env:COOP_FPS_FLOOR } else { 58 }))
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
# A void run in the run ledger (C:\Dev\totkCoop\build\run-ledger.ps1): who ran it (-LedgerName, else COOP_RUN_BY, else
# run_pair), the run's name (-RunId, else -ShotsDir, else the pair's tag and the time), the reason and the note.
function Write-Void([string]$reason, [string]$note) {
    $ledger = 'C:\Dev\totkCoop\build\run-ledger.ps1'
    $who = if ($LedgerName) { $LedgerName } elseif ($env:COOP_RUN_BY) { $env:COOP_RUN_BY } else { 'run_pair' }
    $run = if ($RunId) { $RunId } elseif ($ShotsDir) { $ShotsDir } else { "pair$Tag $(Get-Date -Format s)" }
    if (Test-Path $ledger) { & powershell -NoProfile -ExecutionPolicy Bypass -File $ledger -Name $who -Run $run -Result void -Reason $reason -Note $note }
    else { "no run ledger at ${ledger}: not logged" }
}
Set-Location $root
$env:TOTK_COOP_DEBUG = '1'   # (the records and measurements the reports read: off in a plain game)
# (the folder the game folders are linked from: build\v143, or $env:COOP_RUN_SRC, a second build of the same tree to
# compare against, as the off-cost check's build without a hook, tools\coop\offcost_test.ps1)
$src = Join-Path $root $(if ($env:COOP_RUN_SRC) { $env:COOP_RUN_SRC } else { 'build\v143' }); $a = Join-Path $root $ADir; $b = Join-Path $root $BDir
# (a game folder is relinked file by file from the source: with another source, build\v143 itself must not be one, or its
# own build would be replaced by links to the other)
if ($env:COOP_RUN_SRC -and (@($a, $b) -contains (Join-Path $root 'build\v143'))) { throw "COOP_RUN_SRC=$($env:COOP_RUN_SRC) with build\v143 as a game folder would relink it; give -ADir and -BDir other folders" }
# Only this pair's games (from its two folders): another pair may run beside it, and a game of another checkout may be
# someone playing.
. (Join-Path $PSScriptRoot 'pair_lib.ps1')
Close-Games @() @($a, $b)   # (gone before the folders are linked again)
# The clash guard: no pair starts while any other game runs, another pair's or the tester's own, unless the lead's
# build\gpu-two-pairs.flag allows two pairs. A slot's claim alone did not stop it: a builder ran a second pair in slot
# 1's folders while it held slot 2's lock (the lead, 2026-11-23). Exit 15, logged void (clash); the runner that claimed
# the slot releases it on its way out. -NoGuards skips it.
if (-not $NoGuards -and -not (Test-Path 'C:\Dev\totkCoop\build\gpu-two-pairs.flag')) {
    # (a pair that has just ended and released the slot is still closing its games: up to 30 s for them to go first. The
    # survey's storm-sync1 released at 13:08:2x on 2026-11-28 and its two games were still there at 13:08:30, a void)
    $w0 = Get-Date; while (@(Get-Process totk -ErrorAction SilentlyContinue).Count -and ((Get-Date) - $w0).TotalSeconds -lt 30) { Start-Sleep -Seconds 1 }
    $others = @(Get-Process totk -ErrorAction SilentlyContinue)
    if ($others.Count) {
        $note = "$($others.Count) totk.exe already running: $(($others | ForEach-Object { "$($_.Id) $($_.Path)" }) -join '; ')"
        "GUARD: clash: $note; no pair started (exit 15)"
        Write-Void clash $note
        exit 15
    }
}
# The slot guard: no pair starts unless a GPU slot is held (build\gpu-slot.ps1, the lead's tool; tools\coop\slot_claim.ps1),
# and, when the runner names itself (-LedgerName or $env:COOP_RUN_BY), held by that name. The clash guard alone let a
# builder launch a pair in the gap between another builder's runs while that builder held the slot, which voided the
# holder's next run (the lead, 2026-11-25). Exit 18, logged void (slot). -NoGuards skips it; a checkout without the
# slot tool has nothing to check.
$gs = 'C:\Dev\totkCoop\build\gpu-slot.ps1'
if (-not $NoGuards -and (Test-Path $gs)) {
    $holders = @(Get-ChildItem 'C:\Dev\totkCoop\build' -Filter 'gpu-slot-*.lock' -ErrorAction SilentlyContinue | ForEach-Object { ((Get-Content $_.FullName -Raw) -split '\s+')[0] })
    $who = if ($LedgerName) { $LedgerName } elseif ($env:COOP_RUN_BY) { $env:COOP_RUN_BY } else { '' }
    $who = $who -replace '\s', '-'   # (a lock holds the name with its spaces as dashes, as gpu-slot.ps1 writes it)
    $why = if (-not $holders.Count) { 'no GPU slot is held' } elseif ($who -and ($holders -notcontains $who)) { "the slots are held by $($holders -join ', '), not $who" } else { '' }
    if ($why) {
        $note = "$why; claim one first: build\gpu-slot.ps1 -Name <you> (tools\coop\slot_claim.ps1)"
        "GUARD: slot: $note; no pair started (exit 18)"
        Write-Void slot $note
        exit 18
    }
}
# No pair starts beside a build: build-queue.ps1 starts a build only while no test game runs, so between a batch's
# pairs a queued build runs, and this waits for it (build-lock.txt, fresh within an hour) for up to 30 minutes. A build
# beside a pair pulled it under 58 fps (the lead, 2026-11-23; the wait here, 2026-11-25).
$bl = 'C:\Dev\totkCoop\build\build-lock.txt'
$bw0 = Get-Date
while (-not $NoGuards -and (Test-Path $bl) -and ((Get-Date) - (Get-Item $bl).LastWriteTime).TotalMinutes -lt 60 -and ((Get-Date) - $bw0).TotalMinutes -lt 30) {
    if (((Get-Date) - $bw0).TotalSeconds -lt 6) { "waiting for a build to finish before the pair starts: $((Get-Content $bl -Raw -ErrorAction SilentlyContinue).Trim())" }
    Start-Sleep 5
}
# The setup guard: no pair starts from a game folder without its RomFS patches (the stand-in's PlayerPuppet pack among
# them, made by tools\coop\make_puppet_pack.py after tools\make_romfs_patches.py). A worktree's build\v143 without them ran
# a day of runs on stand-ins not made from the pack (the lead, 2026-11-23). Exit 16, logged void (path).
if (-not $NoGuards -and -not (Test-Path (Join-Path $src 'romfs-patches\Pack\Actor\PlayerPuppet.pack.zs'))) {
    $note = "$src has no romfs-patches\Pack\Actor\PlayerPuppet.pack.zs: run tools\make_romfs_patches.py and tools\coop\make_puppet_pack.py (or copy the main checkout's build\v143\romfs-patches)"
    "GUARD: path: $note; no pair started (exit 16)"
    Write-Void path $note
    exit 16
}

# The profile: no pair starts without the save profile both games copy (-Profile, a folder under the checkout). A
# worktree without build\profile-v143-camp had run_pair stop at its copy below, after the relay had started: the relay
# kept the output pipe step6_run.ps1 reads, and that run waited 26 min with no game (the animal builder's
# survey-animals-r9-Animals_Deer, 2026-11-23). Exit 16, logged void (path).
if (-not (Test-Path (Join-Path $root $Profile))) {
    $note = "no save profile $Profile under $root (copy the main checkout's build\$(Split-Path -Leaf $Profile) there)"
    "GUARD: path: $note; no pair started (exit 16)"
    Write-Void path $note
    exit 16
}

# build\v143b (and -ADir when it is not build\v143): hard links to build\v143's files, junctions to its folders, a logs
# folder of its own. Made again each run, so a new build's totk.exe is linked.
foreach ($d in @($a, $b) | Where-Object { $_ -ne $src }) { Set-GameLinks $src $d }
# The exe guard: both games run the build's own totk.exe. A link step that broke left a worktree's build\v143b on an
# older exe and a move tour's game B ran it (pose-pack's moves-foot1, 2026-11-24). Exit 16, logged void (path).
$srcExe = Get-Item (Join-Path $src 'totk.exe') -ErrorAction SilentlyContinue
foreach ($d in $a, $b) {
    $de = Get-Item (Join-Path $d 'totk.exe') -ErrorAction SilentlyContinue
    if (-not $NoGuards -and $srcExe -and (-not $de -or $de.Length -ne $srcExe.Length -or $de.LastWriteTimeUtc -ne $srcExe.LastWriteTimeUtc)) {
        $note = "$d\totk.exe is not $src's build (size or time differ): its link was not made again; close any game running from it and run again"
        "GUARD: path: $note; no pair started (exit 16)"
        Write-Void path $note
        exit 16
    }
}

foreach ($d in $a, $b) { Remove-Item -Force (Join-Path $d 'logs\check.jsonl') -ErrorAction SilentlyContinue }   # (an older run's must not stand in)
. (Join-Path $PSScriptRoot 'quiet.ps1')   # no consoles, no mouse capture, the windows stay behind
$relayLog = "build\relay$Tag.log"
$relay = Start-Quiet (Join-Path $root '.venv\Scripts\pythonw.exe') "server\coop_relay.py --port $Port --log $relayLog" $root
# (any error that ends this script from here on stops the relay and the games it started, and exits 19: the relay
# inherits this script's output pipe, and a relay left running kept step6_run.ps1 reading it with no game for 26 min,
# the animal builder's survey-animals-r9-Animals_Deer)
$games = @()
trap {
    foreach ($q in @($games) + @($relay)) { if ($q -and -not $q.HasExited) { try { $q.Kill() } catch {} } }
    "GUARD: error: run_pair stopped by an error before its end: $($_.Exception.Message) (exit 19)"
    exit 19
}
# (the net versions where they can be read: the relay script's, and the runtime source's the build came from; each
# game's own when it logs it, "coop net: relay ..., net version N", in builds since 2026-11-23. A game and a relay of
# two versions ignore each other's packets: survey-builder's runs never joined, an exe at 40 and a relay at 41)
$relayVer = (Select-String -Path (Join-Path $root 'server\coop_relay.py') -Pattern "^MAGIC, VERSION = b'TKCO', (\d+)" | Select-Object -First 1)
$relayVer = if ($relayVer) { $relayVer.Matches[0].Groups[1].Value } else { '?' }
$srcVer = (Select-String -Path (Join-Path $root 'runtime\coop_net.h') -Pattern '#define COOP_NET_VERSION (\d+)' | Select-Object -First 1)
$srcVer = if ($srcVer) { $srcVer.Matches[0].Groups[1].Value } else { '?' }
"net versions: the relay script $relayVer, this tree's runtime source $srcVer (the exe's own is in its log once it starts)"
# (the test run's graphics, for both games: 'game' is the game's own; nothing else of the picture changes)
foreach ($gs in @(@('TOTK_OUTPUT_RES', $OutputRes), @('TOTK_RENDER_SCALE', $RenderScale), @('TOTK_SHADOW_RES', $ShadowRes))) {
    if ($gs[1] -and $gs[1] -ne 'game') { Set-Item "Env:$($gs[0])" $gs[1] } else { Remove-Item "Env:$($gs[0])" -ErrorAction SilentlyContinue }
}
$games = @(); $launched = @()
foreach ($g in @(@{dir = $a; prof = "build\prof-coop-a$Tag"; script = $ScriptA; name = 'A'; input = 'none'},
                 @{dir = $b; prof = "build\prof-coop-b$Tag"; script = $ScriptB; name = 'B'; input = 'none'})) {
    $p = Join-Path $root $g.prof
    if (Test-Path $p) { Remove-Item -Recurse -Force $p }
    Copy-Item -Recurse (Join-Path $root $Profile) $p
    $env:TOTK_PROFILE_DIR = $p
    $env:TOTK_INPUT_SCRIPT = (Resolve-Path $g.script).Path
    $env:TOTK_ASSUME_FOCUS = '1'; $env:TOTK_FULLSCREEN = '0'; $env:TOTK_WINDOW_SIZE = '960x540'
    $env:TOTK_COOP_RELAY = "127.0.0.1:$Port"; $env:TOTK_COOP_NAME = $g.name
    if ($g.input) { $env:TOTK_INPUT = $g.input } else { Remove-Item Env:TOTK_INPUT -ErrorAction SilentlyContinue }
    if ($g.name -eq 'A' -and $FakeGearA) { $env:TOTK_COOP_FAKEGEAR = $FakeGearA } else { Remove-Item Env:TOTK_COOP_FAKEGEAR -ErrorAction SilentlyContinue }
    if ($g.name -eq 'A' -and $FakeDyeA) { $env:TOTK_COOP_FAKEDYE = $FakeDyeA } else { Remove-Item Env:TOTK_COOP_FAKEDYE -ErrorAction SilentlyContinue }
    if ($g.name -eq 'A' -and $FakeAtA) { $env:TOTK_COOP_FAKE_AT = $FakeAtA } else { Remove-Item Env:TOTK_COOP_FAKE_AT -ErrorAction SilentlyContinue }
    if ($g.name -eq 'A' -and $FakeHandA) { $env:TOTK_COOP_FAKEHAND = $FakeHandA } else { Remove-Item Env:TOTK_COOP_FAKEHAND -ErrorAction SilentlyContinue }
    $spawn = if ($g.name -eq 'A') { $SpawnA } else { $SpawnB }
    if ($spawn) { $env:TOTK_COOP_TEST_SPAWN = $spawn } elseif ($SpawnA -or $SpawnB) { Remove-Item Env:TOTK_COOP_TEST_SPAWN -ErrorAction SilentlyContinue }
    $shots = if ($g.name -eq 'A') { $ShotsA } else { $ShotsB }
    if ($shots) { $sd = Join-Path (Join-Path $root $ShotsDir) $g.name; New-Item -ItemType Directory -Force $sd | Out-Null; $env:TOTK_SHOTS = $shots; $env:TOTK_SHOTS_DIR = $sd; if ($ShotsSmall) { Remove-Item Env:TOTK_SHOTS_FULL -ErrorAction SilentlyContinue } else { $env:TOTK_SHOTS_FULL = '1' } }
    else { Remove-Item Env:TOTK_SHOTS, Env:TOTK_SHOTS_DIR, Env:TOTK_SHOTS_FULL -ErrorAction SilentlyContinue }
    $mark = if ($g.name -eq 'A') { $MarkShotsA } else { $MarkShotsB }
    if ($mark) { $md = Join-Path (Join-Path $root $ShotsDir) "$($g.name)-overlay"; New-Item -ItemType Directory -Force $md | Out-Null; $env:TOTK_COOP_TEST_MARKSHOTS = $mark; $env:TOTK_MENU_TEST_DIR = $md }
    else { Remove-Item Env:TOTK_COOP_TEST_MARKSHOTS, Env:TOTK_MENU_TEST_DIR -ErrorAction SilentlyContinue }
    if ($MarkSelf) { $env:TOTK_COOP_TEST_MARKSELF = '1' } else { Remove-Item Env:TOTK_COOP_TEST_MARKSELF -ErrorAction SilentlyContinue }
    foreach ($kv in (($EnvA + ';' + $EnvB) -split ';' | Where-Object { $_ -match '=' })) { Remove-Item "Env:$(($kv -split '=', 2)[0])" -ErrorAction SilentlyContinue }
    $mine = if ($g.name -eq 'A') { $EnvA } else { $EnvB }
    if ($g.name -eq 'B' -and $Nudge) { $env:TOTK_COOP_TEST_NUDGE = $Nudge } else { Remove-Item Env:TOTK_COOP_TEST_NUDGE -ErrorAction SilentlyContinue }
    # (a path a setting names, a folder or a file (TOTK_MODS_DIR, TOTK_ROMFS_PATCHES, ..._DIR, ..._PATH, ..._FILE), given
    # relative is made absolute from the checkout: each game reads it from its own folder, build\v143 or build\v143b,
    # and a relative build\mods-rider was found there by neither, 2026-11-22)
    foreach ($kv in ($mine -split ';' | Where-Object { $_ -match '=' })) {
        $k, $v = $kv -split '=', 2
        if ($k -match '(_DIR|_PATCHES|_PATH|_FILE)$' -and $v -and -not [System.IO.Path]::IsPathRooted($v) -and $v -match '[\\/]') { $v = Join-Path $root $v }
        Set-Item "Env:$k" $v
    }
    $games += Start-Quiet (Join-Path $g.dir 'totk.exe') '' $g.dir
    $launched += @(Get-Date)
    Start-Sleep 3
}
Add-Type -Namespace W -Name Pos -MemberDefinition @'
[DllImport("user32.dll")] public static extern bool SetWindowPos(System.IntPtr h, System.IntPtr after, int x, int y, int cx, int cy, uint flags);
[DllImport("user32.dll")] public static extern bool GetWindowRect(System.IntPtr h, int[] r);
'@ -ErrorAction SilentlyContinue
$placed = @($false, $false)
$peak = @(0, 0); $lastCommit = @(0, 0); $freeLeast = [double]::MaxValue; $memTick = 0
$deadline = (Get-Date).AddSeconds($Seconds)
$bStart = Get-Date
$stops = @($StopWhen -split '\|\|' | Where-Object { $_ -match '^[AB*]:' })   # (*: either game's log, below; dropped here before, so survey.ps1 -Kill's wait for the kill was never kept)
$logs = @{ A = (Join-Path $a 'logs\totk.log'); B = (Join-Path $b 'logs\totk.log') }
# (the guards' reading: each game's log and record read from where the last read stopped, a part line kept for the next)
$gd = @{}
foreach ($k in 'A', 'B') {
    $gd[$k] = @{ log = $logs[$k]; rec = (Join-Path $(if ($k -eq 'A') { $a } else { $b }) 'logs\check.jsonl'); logPos = 0L; recPos = 0L; logRest = ''; recRest = '';
                 puts = @(); here = $null; travel = $null; knocks = @(); fatal = $false; joined = $false; ver = $null; win = 0; fmin = $null; nput = 0; nrec = 0; warm = $null }
}
$firstPut = $null; $guard = $null; $stopped = $false
function Read-New($s, $w) {   # the new whole lines of a game's log ($w 'log') or record ('rec'), from where the last read stopped
    # (the place kept in the game's own table, $s.logPos or $s.recPos: a [ref] to a table's entry refers to a copy, and
    # the whole file was read again every second)
    $path = $s[$w]
    if (-not (Test-Path $path)) { return @() }
    try {
        $fs = [IO.File]::Open($path, 'Open', 'Read', 'ReadWrite, Delete')
        try {
            if ($fs.Length -lt $s["${w}Pos"]) { $s["${w}Pos"] = 0L; $s["${w}Rest"] = '' }   # (made again: from its start)
            [void]$fs.Seek($s["${w}Pos"], 'Begin')
            $sr = New-Object IO.StreamReader($fs)
            $txt = $s["${w}Rest"] + $sr.ReadToEnd()
            $s["${w}Pos"] = $fs.Length
        } finally { $fs.Dispose() }
    } catch { return @() }
    $ls = $txt -split "`n"
    $s["${w}Rest"] = $ls[-1]
    if ($ls.Count -le 1) { return @() }
    return $ls[0..($ls.Count - 2)]
}
function Step-Guards {   # one second's reading; the first guard that trips, as @{code; reason; note}, else $null
    $now = Get-Date
    foreach ($k in 'A', 'B') {
        $s = $gd[$k]
        foreach ($l in (Read-New $s 'log')) {
            if ($l -match 'FATAL: ') { $s.fatal = $true }
            if ($l -match 'coop net: joined as player') { $s.joined = $true }
            $v = [regex]::Match($l, 'coop net: relay .*net version (\d+)')
            if ($v.Success -and -not $s.ver) { $s.ver = $v.Groups[1].Value; "net version: game $k $($s.ver)" | Out-Host }
            $m = [regex]::Match($l, 'coop: (?:(test: [a-z ]+)|travel file: request \d+: [^:]*): this Link (?:put(?: back)?(?: by the copy)? at|is there)')
            if ($l -match 'this Link put' -or $m.Success) {
                $c = [regex]::Match($l, 'this Link put(?: back)? at (-?[\d.]+) (-?[\d.]+) (-?[\d.]+)')
                $what = ($l -replace '^.*?coop: ', '').Trim()
                if ($what.Length -gt 90) { $what = $what.Substring(0, 90) }
                $to = if ($c.Success) { @([double]$c.Groups[1].Value, [double]$c.Groups[2].Value, [double]$c.Groups[3].Value) } else { $null }
                # (a travel's put is held and put again while its ground loads, coop_notices.c travel_hold: its place,
                # its fall and the frame rate's warm-up are counted from "is there", not from the first put)
                # (any put moves the Link on purpose: the older puts' place and fall checks end there, a travel's at its
                # first put already, as it may land far lower. In the fort test build/talus-on14 the strike test put A on
                # the Talus 1 s after its travel, and the travel's place check stopped the run)
                foreach ($o in $s.puts) { $o.placed = $true; $o.done = $true }
                # (each game's frame rate judged from 10 s after its own latest put that takes it to new ground, not a
                # strike's: a travel loads)
                if ($l -notmatch 'test: strike: ') { $s.warm = $now.AddSeconds(10) }
                if ($l -match 'test: (travel|put): this Link put at') { $s.travel = @{ to = $to; what = $what }; continue }
                if ($l -match 'this Link is there' -and $s.travel) { $to = $s.travel.to; $what = $s.travel.what }
                if (-not $script:firstPut) { $script:firstPut = $now }
                $s.nput++
                $s.puts = @($s.puts | Where-Object { ($now - $_.t).TotalSeconds -lt 12 }) + @(@{ t = $now; to = $to; what = $what; top = $null; placed = $false; done = $false; rec = $s.nrec })
            }
            $p = [regex]::Match($l, 'coop: perf: (\d+) frames in 10 s: mean ([\d.]+) ms, longest (\d+) ms')
            if ($p.Success) {
                # (the window's frame rate without its longest frame: one hitch is not a slow PC. In cov-split
                # (2026-11-23) a single 335 ms frame took a 60 fps window to 57.8 and voided the run. The hitch
                # itself stays in the perf line and its "a frame of N ms" line for the judge)
                $n = [int]$p.Groups[1].Value; $mean = [double]$p.Groups[2].Value; $long = [double]$p.Groups[3].Value
                $fps = if ($n -gt 1) { 1000.0 * ($n - 1) / ($mean * $n - $long) } else { 1000.0 / $mean }
                $from = if ($script:firstPut) { $script:firstPut.AddSeconds(10) } else { $bStart.AddSeconds(90) }
                $judged = $now.AddSeconds(-10) -ge $from -and (-not $s.warm -or $now.AddSeconds(-10) -ge $s.warm)
                if ($judged) { $s.win++; if ($null -eq $s.fmin -or $fps -lt $s.fmin) { $s.fmin = $fps } }
                if ($judged -and $fps -lt $FpsFloor) {
                    return @{ code = 10; reason = 'fps'; note = "game $k at $('{0:N1}' -f $fps) fps over 10 s without its longest frame ($([int]$long) ms; $([int]($now - $bStart).TotalSeconds) s into the run)" }
                }
            }
        }
        foreach ($l in (Read-New $s 'rec')) {
            $r = [regex]::Match($l, '"k":"s".*?"links":\[\[(-?[\d.]+),(-?[\d.]+),(-?[\d.]+)\]')
            if ($r.Success) {
                $s.here = @([double]$r.Groups[1].Value, [double]$r.Groups[2].Value, [double]$r.Groups[3].Value); $s.nrec++
                $mm = [regex]::Match($l, '"me":(\d+)'); if ($mm.Success) { $s.me = $mm.Groups[1].Value }
                $mt = [regex]::Match($l, '"k":"s","v":\d+,"t":(-?[\d.]+)'); $s.hereT = if ($mt.Success) { [double]$mt.Groups[1].Value } else { $null }
            }
            # (a blow on this game's own Link, the record's "h" row: a fall after it is the blow's knock-down, not the put's
            # landing. night-moves/Treant: B's Link stood 4 s on the recorded floor its put chose, then a run-time
            # Evermean's BasicAttack knocked it into a ragdoll down the slope and the fall was named the put's. Kept by
            # the record's own time, "t", so the fall below can tell when it came)
            $h = [regex]::Match($l, '"k":"e","t":(-?[\d.]+),"w":"h","a":"L(\d+)","by":"([^"]*)"')
            if ($h.Success -and $s.me -and $h.Groups[2].Value -eq $s.me) { $s.hits = @(@($s.hits | Select-Object -Last 19) + @{ t = [double]$h.Groups[1].Value; by = $h.Groups[3].Value }) }
            # (this Link's own damage reaction, its AS command "DamageL", "DamageS" and the like in the record's "pc" row,
            # by the record's time: the place check below lets a Link the fight knocked off its place go on. A blast has
            # no "h" row on the Link, the reaction comes either way. The enemy tour of 2026-12-18: at the Bokoblin camp a
            # Junior's blow ("h" row) as A's world ran again after its travel's load, at the Moblin camp three bomb
            # barrels set off 6.5 to 14 m from A's Link 2.4 s after its first record at the place, no "h" row; each time
            # "DamageL", and A's Link carried 4.3 to 4.8 m off its put's place, where it had stood since the put, and the
            # place guard voided both families)
            $dm = [regex]::Match($l, '"k":"pc","t":(-?[\d.]+),"a":"L(\d+)","cmd":"(Damage[^"]*)"')
            if ($dm.Success -and $s.me -and $dm.Groups[2].Value -eq $s.me) { $s.knocks = @(@($s.knocks | Select-Object -Last 19) + @{ t = [double]$dm.Groups[1].Value; cmd = $dm.Groups[3].Value }) }
        }
        # (17, path: a game not joined 30 s after its start; the likely cause named: two net versions, or the port)
        $since = ($now - $launched[$(if ($k -eq 'A') { 0 } else { 1 })]).TotalSeconds
        if (-not $s.joined -and $since -ge 30) {
            $why = @()
            $gv = if ($s.ver) { $s.ver } else { $null }
            if ($gv -and $gv -ne $relayVer) { $why += "the game's net version $gv against the relay script's $relayVer" }
            elseif (-not $gv -and $srcVer -ne $relayVer) { $why += "this tree's runtime net version $srcVer against the relay script's $relayVer" }
            elseif (-not $gv) { $why += "the exe's net version not logged (a build before 2026-11-23): it may be older than the relay script's $relayVer; rebuild" }
            if ($relay.HasExited) { $why += "the relay script has exited (its log: $relayLog)" }
            $holders = @(Get-NetUDPEndpoint -LocalPort $Port -ErrorAction SilentlyContinue | Where-Object { $_.OwningProcess -ne $relay.Id } | ForEach-Object { $_.OwningProcess } | Select-Object -Unique)
            if ($holders) { $why += "UDP port $Port held by process $($holders -join ', ')" }
            return @{ code = 17; reason = 'path'; note = "game $k has not joined the relay $([int]$since) s after its start: $(if ($why) { $why -join '; ' } else { 'no cause read' })" }
        }
        if (-not $s.here) { continue }
        foreach ($u in $s.puts) {
            $age = ($now - $u.t).TotalSeconds
            if ($age -le 10 -and -not $u.done -and $FallGuard -match $k) {
                # (from where it landed: the first place recorded after the put, not the highest since. In the fort test
                # build/talus-on13 the waking Talus lifted B's Link 8 m and set it down where it was put, and a fall
                # from the highest stopped a good run)
                # (and only from a line recorded at the put's place: the record's line read in the same second as the
                # put's log line can be one written before the put, at the start spot. Puts into the Depths, 600 m
                # below it, read as falls of 587 and 678 m within 1 s in build/moves-b11-Zonau_Robot_D and
                # build/moves-b13-Gerudo_Underground, their Links standing where they were put)
                $atPut = -not $u.to -or [math]::Sqrt([math]::Pow($s.here[0] - $u.to[0], 2) + [math]::Pow($s.here[2] - $u.to[2], 2)) -lt 50
                # (a strike put lands the Link 2.5 m over the higher of its and the enemy's heights, the ground there
                # unknown (coop_notices.c strike_test), so its first record can be in the air: from where it settles,
                # two records in turn within 0.3 m of height, or the record at 3 s if it never does. A 30 m put on a
                # camp's slope, ground 2.6 m lower, read as falls of 5.1 and 5.2 m in build/beh-e1-one-hand and
                # beh-e1-two-hand; a Link falling through the floor never settles and is still judged from 3 s)
                if ($null -eq $u.top -and $s.nrec -gt $u.rec -and $atPut) {
                    if ($u.what -notmatch '^test: strike: ') { $u.top = $s.here[1] }
                    elseif ($s.nrec -ne $u.prevn) {
                        if ($null -ne $u.prev -and ([math]::Abs($u.prev - $s.here[1]) -lt 0.3 -or $age -ge 3)) { $u.top = $s.here[1] }
                        else { $u.prev = $s.here[1]; $u.prevn = $s.nrec }
                    }
                    if ($null -ne $u.top) { $u.topT = $s.hereT }   # (the record's time it had landed)
                }
                # (the fall began at the first record a metre under where it landed, by the record's time)
                if ($null -ne $u.top -and $null -eq $u.fallT -and $u.top - $s.here[1] -gt 1) { $u.fallT = $s.hereT }
                if ($null -ne $u.top -and $u.top - $s.here[1] -gt 5) {
                    # ("knocked down" only for a blow whose own time, the record's, came after the Link had landed and
                    # before its fall began; else the plain fall, the lead's re-review of 02963318e)
                    $kb = if ($null -ne $u.topT -and $null -ne $u.fallT) { @($s.hits | Where-Object { $_ -and $_.t -gt $u.topT -and $_.t -le $u.fallT }) | Select-Object -Last 1 } else { $null }
                    $kd = if ($kb) { "; knocked down: a blow of $($kb.by) on it at record time $('{0:N1}' -f $kb.t), $('{0:N1}' -f ($kb.t - $u.topT)) s after it had landed and before its fall began" } else { '' }
                    return @{ code = 11; reason = 'fall'; note = "game $k's Link fell $('{0:N1}' -f ($u.top - $s.here[1])) m below where its put left it, within $([int]$age) s ($($u.what))$kd" }
                }
            }
            $d = if ($u.to) { [math]::Sqrt([math]::Pow($s.here[0] - $u.to[0], 2) + [math]::Pow($s.here[1] - $u.to[1], 2) + [math]::Pow($s.here[2] - $u.to[2], 2)) } else { $null }
            # (the record's time of the first record after the put read that has the Link within 3 m of its place: a
            # damage reaction after it is a knock off a place it reached)
            if ($u.to -and -not $u.placed -and $null -eq $u.atT -and $s.nrec -gt $u.rec -and $d -le 3 -and $null -ne $s.hereT) { $u.atT = $s.hereT }
            if ($u.to -and -not $u.placed -and $age -ge 3) {
                $u.placed = $true
                # (a miss stops the run only when the next second's reading still has it: a later put's log line can be
                # read a second after the record line that shows its place, and until then the older put still stands.
                # survey.ps1 -WakeA's put back to the stand at 34 s read as the wake travel's miss, 9 to 21 m off, in
                # build/moves-b17-Chuchu, Chuchu_Ice and Chuchu_Fire; that later put ends this check, $u.done)
                if ($d -gt 3 -and -not $u.miss) { $u.miss = $true; $u.placed = $false; continue }
                $kn = if ($null -ne $u.atT) { @($s.knocks | Where-Object { $_ -and $_.t -ge $u.atT }) | Select-Object -First 1 } else { $null }
                if ($d -gt 3 -and $kn) {
                    "place: game $k's Link $('{0:N1}' -f $d) m from its put's place 3 s after it, knocked off it ($($kn.cmd) at record time $('{0:N1}' -f $kn.t), $('{0:N1}' -f ($kn.t - $u.atT)) s after a record had it there): the run goes on ($($u.what))" | Out-Host
                    continue
                }
                if ($d -gt 3) {
                    return @{ code = 12; reason = 'place'; note = "game $k's Link $('{0:N1}' -f $d) m from its put's place 3 s after it, at $(($s.here | ForEach-Object { '{0:N1}' -f $_ }) -join ' ') ($($u.what))" }
                }
            }
        }
    }
    return $null
}
while ((Get-Date) -lt $deadline -and ($games | Where-Object { -not $_.HasExited })) {
    Start-Sleep 1
    if (-not $NoGuards) {
        $guard = Step-Guards
        if ($guard) { "GUARD: $($guard.reason): $($guard.note); the run is stopped (exit $($guard.code))"; break }
    }
    for ($i = 0; $i -lt 2; $i++) {   # (each game's commit, its private bytes, every second)
        try { $games[$i].Refresh(); if (-not $games[$i].HasExited) { $lastCommit[$i] = $games[$i].PrivateMemorySize64; if ($lastCommit[$i] -gt $peak[$i]) { $peak[$i] = $lastCommit[$i] } } } catch { }
    }
    if (($memTick++ % 5) -eq 0) {   # (the PC's free memory: the least of physical and of commit left, every 5 s)
        try { $os = Get-CimInstance Win32_OperatingSystem; $f = [math]::Min([double]$os.FreePhysicalMemory, [double]$os.FreeVirtualMemory) * 1KB; if ($f -lt $freeLeast) { $freeLeast = $f } } catch { }
    }
    for ($i = 0; $i -lt 2; $i++) {   # (each window once it exists: A left, B right, on this pair's row; not activated)
        if ($placed[$i]) { continue }
        $games[$i].Refresh()
        $h = $games[$i].MainWindowHandle
        if ($h -eq [IntPtr]::Zero) { continue }
        # (by the window's own size, so the grid closes up whatever the display scaling: A at the row's left, B against A)
        $r = New-Object int[] 4; [void][W.Pos]::GetWindowRect($h, $r); $w = $r[2] - $r[0]; $hh = $r[3] - $r[1]
        [void][W.Pos]::SetWindowPos($h, [IntPtr]::Zero, $i * $w, $Row * $hh, 0, 0, 0x15); $placed[$i] = $true
    }
    if ($stops.Count -and ((Get-Date) - $bStart).TotalSeconds -ge 15) {
        $all = $true
        foreach ($st in $stops) {
            $who = $st.Substring(0, 1); $rx = $st.Substring(2)
            $in = @($(if ($who -eq '*') { 'A', 'B' } else { $who }) | Where-Object { (Test-Path $logs[$_]) -and (Select-String -Path $logs[$_] -Pattern $rx -Quiet) })   # (*: either game's log)
            if (-not $in.Count) { $all = $false; break }
        }
        if ($all) { "stop: every pattern seen after $([int]((Get-Date) - $bStart).TotalSeconds) s"; Start-Sleep $StopGrace; break }
    }
    if ($QuitBAfter -and -not $games[1].HasExited -and ((Get-Date) - $bStart).TotalSeconds -ge $QuitBAfter) {
        "game B closed"; Stop-Process -Id $games[1].Id -Force; $stopped = $true
    }
}
# (a game that closed on its own before the end: not stopped by the deadline, a stop pattern, -QuitBAfter or a guard)
$earlyExit = @($games | Where-Object { $_.HasExited }).Count -gt 0 -and (Get-Date) -lt $deadline -and -not $guard -and -not ($stopped -and @($games | Where-Object { $_.HasExited }).Count -eq 1)
Close-Games $games @($a, $b)
Stop-Process -Id $relay.Id -Force -ErrorAction SilentlyContinue
# The slot given back once both games have closed, before the judging below (check.py) and the caller's (step6_run.ps1,
# sync_audit), which use no GPU: animal2's Bokoblin_D games closed at 13:23:45 and its judge still held slot 1 at 13:31,
# while the lead's chunk 7 waited (the lead, 2026-11-26). Only when the caller asks, $env:COOP_SLOT_RELEASE=1
# (survey.ps1 does, and claims again before its next family), never under $env:COOP_SLOT_KEEP=1 (tour_batch.ps1 holds
# the slot from its first run to its last) or for the lead's own name. This pair's slot is the one of its port (slot 2's
# 41910, else slot 1), and its lock is taken off only while it names this runner (-LedgerName or $env:COOP_RUN_BY,
# when given), under gpu-slot.ps1's own mutex.
if ($env:COOP_SLOT_RELEASE -eq '1' -and $env:COOP_SLOT_KEEP -ne '1') {
    $sn = if ($Port -eq 41910) { 2 } else { 1 }
    $lk = "C:\Dev\totkCoop\build\gpu-slot-$sn.lock"
    $me = if ($LedgerName) { $LedgerName } elseif ($env:COOP_RUN_BY) { $env:COOP_RUN_BY } else { '' }
    $smx = New-Object System.Threading.Mutex($false, 'Global\totkCoopGpuSlots')
    [void]$smx.WaitOne()
    try {
        $holder = if (Test-Path $lk) { ((Get-Content $lk -Raw) -split '\s+')[0] } else { '' }
        if ($holder -and $holder -ne 'lead' -and (-not $me -or $holder -eq ($me -replace '\s', '-'))) {
            Remove-Item $lk -ErrorAction SilentlyContinue
            "slot: slot $sn given back by $holder once both games had closed (the judging runs with no slot)"
        }
    } finally { $smx.ReleaseMutex() }
}
$gb = { param($v) '{0:N1}' -f ($v / 1GB) }
$freeText = if ($freeLeast -lt [double]::MaxValue) { "$(& $gb $freeLeast) GB" } else { '?' }
foreach ($k in 0, 1) {
    $d = @($a, $b)[$k]
    "peak commit $(& $gb $peak[$k]) GB, last $(& $gb $lastCommit[$k]) GB (private bytes, sampled each second); the PC's least free memory $freeText (the lower of physical and commit left)" |
        Set-Content (Join-Path $d 'logs\memory.txt')
}
"memory: A peak commit $(& $gb $peak[0]) GB, B $(& $gb $peak[1]) GB; the PC's least free memory $freeText$(if ($Tag) { " (pair $Tag)" })"

Start-Sleep 1
foreach ($d in $a, $b) {
    "=== $d"
    Select-String -Path (Join-Path $d 'logs\totk.log') -Pattern 'coop net|coop: (slot|player slot|remote|markers|notice|test: notice|test: travel)|FATAL' | Select-Object -ExpandProperty Line
}
"=== relay"; Get-Content (Join-Path $root $relayLog)
# (what the guards read: each game's puts, its frame-rate windows after the warm-up and the least of them)
if (-not $NoGuards) {
    "guards: " + (@('A', 'B' | ForEach-Object { "$_ $($gd[$_].nput) puts, $($gd[$_].win) fps windows judged, the least $(if ($null -ne $gd[$_].fmin) { '{0:N1}' -f $gd[$_].fmin } else { '-' })" }) -join '; ') + "$(if (-not $firstPut) { ' (no put: the warm-up ran 90 s from the start)' })"
}
# (the guards' ending: a crash ahead of a guard, as it may be the guard's cause; logged void to the run ledger)
$fatal = @('A', 'B' | Where-Object { (Test-Path $logs[$_]) -and (Select-String -Path $logs[$_] -Pattern 'FATAL: ' -SimpleMatch -Quiet) })
$end = if ($NoGuards) { $null }
       elseif ($fatal.Count) { @{ code = 13; reason = 'crash-ours'; note = "FATAL in game $($fatal -join ' and ')'s log" } }
       elseif ($earlyExit) { @{ code = 14; reason = 'crash-game'; note = "a game closed $([int]((Get-Date) - $bStart).TotalSeconds) s into the run with no FATAL" } }
       else { $guard }
if ($end) {
    if ($end -ne $guard) { "GUARD: $($end.reason): $($end.note) (exit $($end.code))" }
    Write-Void $end.reason $end.note
    exit $end.code
}
"=== check"; & (Join-Path $root '.venv\Scripts\python.exe') (Join-Path $PSScriptRoot 'check.py') $a $b $(if ($Nudge) { '--expect-nudge' })
# (check.py's verdict as this script's exit code: 0 PASS, 1 FAIL, 2 its usage. powershell -File exits 0 after a native
# call unless the script exits with its code, so a FAIL read as success to every caller; research enemy R77 2. The
# guards' 10 to 19 above stay apart from these.)
exit $LASTEXITCODE
