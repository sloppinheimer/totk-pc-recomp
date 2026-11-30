# Co-op on one PC: starts the relay and two games side by side, both moved by one gamepad (or one each with -TwoPads,
# below). Both play copies of the 1.4.3 save (build\prof-play-1 and -2), so nothing is saved back
# to the real profile. The copies are kept from one start to the next, with what was saved in them; -Fresh makes them
# again from the real profile. (Made fresh each start, a session's saves were lost at the next one, a play session,
# 2026-11-06.) Close either window (or this console) to end the session.
#   powershell -ExecutionPolicy Bypass -File tools\coop\play_two.ps1 [-Fresh] [-FrozenSaves] [-TwoPads] [-ShareWorld] [-Follow]   (or double-click "Play co-op (two pads).vbs")
# The other player is shown as a PlayerPuppet, TotK Online's stand-in (its pack made by tools/coop/make_puppet_pack.py).
# Horses stay off. -ShareWorld adds shared world progress (TOTK_COOP_SHARE_WORLD=1), not yet for play: on two saves
# each game's own load was taken as changes and sent to the other (2026-11-07).
# -FrozenSaves: each start both games get the saves of the real profile again (its save, save-backup and save-tx
# folders), so what a session saves is gone at the next start and every test begins from the same three saves. The rest
# of a play copy (mods, play time) is kept. The saves a copy held at the first such start are moved to
# build\prof-play-N-saves-kept, once, and never touched again.
# -Bench fans: both games load the third save by themselves (tools\coop\idle_3rd.txt, played beside the gamepad, which
# works from the first frame), each Link is put on flat ground and three fans are made in front of them
# (TOTK_COOP_BENCH, runtime\coop_ent_bench.c). -Bench fans,drive: game 1 then moves a fan by itself (no gamepad
# needed). -Seconds N: the session is ended after N seconds. With -Bench, the contraption report
# (tools\coop\ent_report.py) is printed at the end and kept in build\ent_report.txt.
param([string]$Name1 = "Player 1", [string]$Name2 = "Player 2", [string]$Size = "1904x1071", [switch]$Fresh, [switch]$TwoPads,
      [switch]$ShareWorld, [switch]$FrozenSaves, [string]$Bench = "", [int]$Seconds = 0, [string]$Script1 = "", [string]$Script2 = "",
      [string]$Shots = "", [string]$Expect = "", [string]$Spawn = "", [string]$Profile = "build\profile-v143",
      [string]$Env1 = "", [string]$Env2 = "", [switch]$Follow)
# -Follow (with one gamepad): game 2 keeps with game 1. Its camera is turned to game 1's camera's yaw each frame, so one
# push of the stick walks both Links the same way, and its Link is put on game 1's whenever it drifts 0.25 m off
# (TOTK_COOP_FOLLOW, the leader's name, in both games; runtime\coop_follow.c, docs/coop/follow-mode.md). Each game hides
# the other's stand-in while it stands on its own Link. F9 (the pad to the game in focus only) pauses it.
# -Profile build\profile-v143-camp: the play copies are made from that profile instead of the 1.4.3 one, and kept apart
# from the usual ones (build\prof-play-camp-1 and -2 for that profile), so the usual copies and their saves are left as
# they are. -Fresh and -FrozenSaves then act on those copies and that profile.
# -Env1 / -Env2 "NAME=value;NAME=value": settings for game 1 / game 2 only (tools\coop\play_family.ps1 puts each Link at a
# survey place by them); each name either one sets is cleared for the other.
# -Spawn Enemy_Chuchu_Middle[@40]: game 1 makes that actor beside its Link at that world second (TOTK_COOP_TEST_SPAWN;
# 40 when no time is given), for trying one enemy by hand; game 2 gets its copy through the sync.
# -Expect hand1,hand2,bonds=2: what the scripted run is meant to do (a player takes an entity with Ultrahand; the bonds
# at the end); the report fails when it did not happen.
# -Script1 / -Script2 <file>: the input script of game 1 / game 2, played beside the gamepad (a script that loads the
# save and then plays, as tools\coop\hand_a.txt); with -Bench in place of the plain load. Without -Bench, a game given no
# script is loaded by hand (tools\coop\play_family.ps1 -Load gives both games a load, for a scripted check). -Shots w20-60:2: both games save a 480x270 picture at those
# world seconds (TOTK_SHOTS, boot.c) in build\shots\1 and build\shots\2, emptied at each start.
# Home or numpad 0, in any window: a mark. Both games write it in their logs with a picture each (logs\mark-<n>.png);
# after the session tools\coop\ent_marks.py shows what both games wrote around each (kept in build\sessions).
# One gamepad (the first) moves both games; Minus with the right stick click, or F9, switches to only the game in
# focus and back (input.c, pad_focus_gate). -TwoPads: game 1 reads the first gamepad, game 2 the second, as before.
$ErrorActionPreference = 'Stop'
if ($Follow -and $TwoPads) { throw '-Follow is for one gamepad moving both games; with -TwoPads each player moves their own Link' }
# Programs started with no console window at all (CREATE_NO_WINDOW): hiding one after the fact does not work when
# Windows Terminal hosts the consoles. Their environment is this script's (set below for each game).
function Start-NoConsole([string]$exe, [string]$arguments, [string]$dir) {
    $si = New-Object System.Diagnostics.ProcessStartInfo $exe, $arguments
    $si.UseShellExecute = $false; $si.CreateNoWindow = $true; $si.WorkingDirectory = $dir
    [System.Diagnostics.Process]::Start($si)
}
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
Set-Location $root
$env:TOTK_COOP_DEBUG = '1'   # (the records and measurements the reports read: off in a plain game)
$env:TOTK_LOG_CAP_MB = '4096'   # (a hand play of 2026-11-29 filled the log's 64 MiB in 40 minutes: its later marks had no log lines)
Get-Process totk -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Sleep 2

# The second game runs from build\v143play: links to build\v143's files, a logs folder of its own. (Not build\v143b,
# which the test scripts use too: a game left there that cannot be stopped holds its files, and the links could not
# be made again; 2026-11-07.)
$a = Join-Path $root 'build\v143'; $b = Join-Path $root 'build\v143play'
if (-not (Test-Path $b)) { New-Item -ItemType Directory $b | Out-Null }
foreach ($f in Get-ChildItem $a -Force) {
    $t = Join-Path $b $f.Name
    if ($f.Name -in 'logs', 'obj') { continue }
    if (Test-Path $t) { if ($f.PSIsContainer) { continue }; Remove-Item -Force $t }
    if ($f.PSIsContainer) { New-Item -ItemType Junction $t -Target $f.FullName | Out-Null }
    else { New-Item -ItemType HardLink $t -Target $f.FullName | Out-Null }
}

# (a game that never reaches the world writes no audit: an older run's must not stand in for it)
foreach ($d in $a, $b) {
    Remove-Item -Force (Join-Path $d 'logs\audit.jsonl'), (Join-Path $d 'logs\check.jsonl'), (Join-Path $d 'logs\motion.jsonl'), (Join-Path $d 'logs\mark-*.png') -ErrorAction SilentlyContinue
}
# The session record (runtime\coop_ent_log.c) is on with TOTK_COOP_DEBUG=1, which this script sets; the drive's line for every frame it writes a copy is
# asked for here, for every session: about 0.4 KB a frame for each copy that moves, none for one at rest.
if (-not $env:TOTK_COOP_FOLLOW_TRACE) { $env:TOTK_COOP_FOLLOW_TRACE = '1' }
$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$relay = Start-NoConsole (Join-Path $root '.venv\Scripts\python.exe') 'server\coop_relay.py' $root
$games = @()
# The profile the play copies are made from, and the tag in the copies' names ('' for the 1.4.3 one, '-camp' for
# build\profile-v143-camp).
$profDir = if ([System.IO.Path]::IsPathRooted($Profile)) { $Profile } else { Join-Path $root $Profile }
if (-not (Test-Path (Join-Path $profDir 'save'))) { throw "no save in the profile $profDir" }
$leaf = Split-Path -Leaf $profDir
$tag = if ($leaf -eq 'profile-v143') { '' } else { '-' + ($leaf -replace '^profile-v143-?', '') }
foreach ($g in @(@{dir = $a; n = 1; name = $Name1; pad = '0'}, @{dir = $b; n = 2; name = $Name2; pad = $(if ($TwoPads) { '1' } else { '0' })})) {
    $p = Join-Path $root "build\prof-play$tag-$($g.n)"
    if ($Fresh -and (Test-Path $p)) { Remove-Item -Recurse -Force $p }
    if (-not (Test-Path $p)) { Copy-Item -Recurse $profDir $p }
    elseif ($FrozenSaves) {
        $kept = Join-Path $root "build\prof-play$tag-$($g.n)-saves-kept"
        $first = -not (Test-Path $kept)
        if ($first) { New-Item -ItemType Directory $kept | Out-Null }
        foreach ($d in 'save', 'save-backup', 'save-tx') {
            $have = Join-Path $p $d; $orig = Join-Path $profDir $d
            if (Test-Path $have) { if ($first) { Move-Item $have (Join-Path $kept $d) } else { Remove-Item -Recurse -Force $have } }
            if (Test-Path $orig) { Copy-Item -Recurse $orig $have }
        }
    }
    $env:TOTK_PROFILE_DIR = $p
    $env:TOTK_PAD_INDEX = $g.pad
    $env:TOTK_ASSUME_FOCUS = '1'        # both games keep running and reading their pad without the focus
    $env:TOTK_FULLSCREEN = '0'; $env:TOTK_WINDOW_SIZE = $Size
    $env:TOTK_COOP_RELAY = '127.0.0.1'; $env:TOTK_COOP_NAME = $g.name
    $env:TOTK_MOUSE_SENS = '0'          # no mouse camera, no cursor capture: the mouse moves between the windows
    $env:TOTK_COOP_HIDE_CONSOLE = '1'
    Remove-Item Env:TOTK_INPUT_SCRIPT, Env:TOTK_INPUT, Env:TOTK_COOP_BENCH -ErrorAction SilentlyContinue
    $s = if ($g.n -eq 1) { $Script1 } else { $Script2 }
    if ($Bench -or $s) {
        $env:TOTK_INPUT_SCRIPT = Join-Path $root $(if ($s) { $s } else { 'tools\coop\idle_3rd.txt' })
        if ($Bench) { $env:TOTK_COOP_BENCH = $Bench }
        # The mouse pointer chooses in the menus, and a menu's pointer starts in the middle of the picture: on the third
        # row of the save list. The script's two DOWNs then ended on the fifth row, an empty one, in whichever game
        # had the pointer. Off for a scripted load.
        $env:TOTK_MENU_CURSOR = '0'
    } else { Remove-Item Env:TOTK_MENU_CURSOR -ErrorAction SilentlyContinue }
    Remove-Item Env:TOTK_SHOTS, Env:TOTK_SHOTS_DIR -ErrorAction SilentlyContinue
    if ($Shots) {
        $sd = Join-Path $root "build\shots\$($g.n)"
        if (Test-Path $sd) { Remove-Item -Recurse -Force $sd }
        New-Item -ItemType Directory -Force $sd | Out-Null
        $env:TOTK_SHOTS = $Shots; $env:TOTK_SHOTS_DIR = $sd
    }
    if ($Follow) { $env:TOTK_COOP_FOLLOW = $Name1 } else { Remove-Item Env:TOTK_COOP_FOLLOW -ErrorAction SilentlyContinue }
    if ($ShareWorld) { $env:TOTK_COOP_SHARE_WORLD = '1' } else { Remove-Item Env:TOTK_COOP_SHARE_WORLD -ErrorAction SilentlyContinue }
    # game 1 makes what tools\coop\spawn.ps1 asks for while it runs (TOTK_COOP_SPAWN_FILE; the file starts empty)
    $spawnFile = Join-Path $root 'build\spawn_cmd.txt'
    if ($g.n -eq 1) { Remove-Item $spawnFile -ErrorAction SilentlyContinue; $env:TOTK_COOP_SPAWN_FILE = $spawnFile } else { Remove-Item Env:TOTK_COOP_SPAWN_FILE -ErrorAction SilentlyContinue }
    # each game puts its Link where tools\coop\play_next.ps1 asks while it runs (TOTK_COOP_TRAVEL_FILE, one file a game; it starts empty)
    $travelFile = Join-Path $root "build\travel_cmd_$($g.n).txt"
    Remove-Item $travelFile -ErrorAction SilentlyContinue; $env:TOTK_COOP_TRAVEL_FILE = $travelFile
    if ($Spawn -and $g.n -eq 1) { $env:TOTK_COOP_TEST_SPAWN = $(if ($Spawn -match '@') { $Spawn } else { "$Spawn@40" }) } else { Remove-Item Env:TOTK_COOP_TEST_SPAWN -ErrorAction SilentlyContinue }
    foreach ($kv in @("$Env1;$Env2" -split ';' | Where-Object { $_ -match '=' })) { Remove-Item "Env:$(($kv -split '=', 2)[0])" -ErrorAction SilentlyContinue }
    foreach ($kv in @($(if ($g.n -eq 1) { $Env1 } else { $Env2 }) -split ';' | Where-Object { $_ -match '=' })) { $nv = $kv -split '=', 2; Set-Item "Env:$($nv[0])" $nv[1] }
    $games += Start-NoConsole (Join-Path $g.dir 'totk.exe') '' $g.dir
    Start-Sleep 3
}
# Side by side on the primary monitor: game 1 on the left half, game 2 on the right (each window keeps its size).
Add-Type -AssemblyName System.Windows.Forms
Add-Type -Namespace W -Name U -MemberDefinition '[DllImport("user32.dll")] public static extern bool SetWindowPos(System.IntPtr h, System.IntPtr after, int x, int y, int cx, int cy, uint flags); [DllImport("user32.dll")] public static extern System.IntPtr SetThreadDpiAwarenessContext(System.IntPtr c);'
[void][W.U]::SetThreadDpiAwarenessContext([IntPtr]-4)   # physical pixels, as the games' windows (per-monitor aware)
$wa = [System.Windows.Forms.Screen]::PrimaryScreen.WorkingArea
for ($i = 0; $i -lt $games.Count; $i++) {
    $g = $games[$i]
    for ($t = 0; $t -lt 100 -and $g.MainWindowHandle -eq [IntPtr]::Zero -and -not $g.HasExited; $t++) { Start-Sleep -Milliseconds 200; $g.Refresh() }
    if ($g.MainWindowHandle -ne [IntPtr]::Zero) {   # SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE
        [void][W.U]::SetWindowPos($g.MainWindowHandle, [IntPtr]::Zero, $wa.X + $i * [int]($wa.Width / 2), $wa.Y, 0, 0, 0x15)
    }
}
if ($TwoPads) { "Session running: game 1 = first gamepad, game 2 = second gamepad. Load your save in both windows." }
elseif ($Follow) { "Session running: one gamepad moves both games, and game 2 keeps with game 1 (its camera and its Link). F9: only the game in focus, and back." }
else { "Session running: one gamepad moves both games. Minus + right stick click (or F9): only the game in focus, and back." }
$until = if ($Seconds -gt 0) { (Get-Date).AddSeconds($Seconds) } else { [DateTime]::MaxValue }
while (-not ($games | Where-Object { $_.HasExited }) -and (Get-Date) -lt $until) { Start-Sleep 1 }
$games | Where-Object { -not $_.HasExited } | Stop-Process -Force
Stop-Process -Id $relay.Id -Force -ErrorAction SilentlyContinue
"Session ended."
# The sync audit of the session: what the two games showed differently (tools/coop/sync_audit.py), kept in
# build/audit_report.txt and shown here.
$report = Join-Path $root 'build/audit_report.txt'
& (Join-Path $root '.venv/Scripts/python.exe') (Join-Path $PSScriptRoot 'sync_audit.py') (Join-Path $a 'logs/audit.jsonl') (Join-Path $b 'logs/audit.jsonl') |
    Tee-Object -FilePath $report
"(kept in $report)"
# The mismatch checker's report on the enemies (tools/coop/check.py), kept in build/check_report.txt and shown here.
$creport = Join-Path $root 'build/check_report.txt'
$clines = & (Join-Path $root '.venv/Scripts/python.exe') (Join-Path $PSScriptRoot 'check.py') $a $b
$clines | Set-Content -Encoding utf8 $creport   # (Tee-Object writes UTF-16 in Windows PowerShell)
$clines
# The session kept: both games' log, audit, checker record, motion file and mark pictures in build\sessions\<start time>\1 and \2, so
# the next start does not write over them, and what was written around each of the tester's marks (Home or numpad 0;
# tools\coop\ent_marks.py) in marks.txt beside them. Nothing here deletes an older session.
$keep = Join-Path $root "build\sessions\$stamp"
foreach ($g in @(@{dir = $a; n = 1}, @{dir = $b; n = 2})) {
    $to = Join-Path $keep "$($g.n)"
    New-Item -ItemType Directory -Force $to | Out-Null
    foreach ($f in 'totk.log', 'audit.jsonl', 'check.jsonl', 'motion.jsonl', 'follow.jsonl', 'mark-*.png') {
        Copy-Item -Force (Join-Path $g.dir "logs\$f") $to -ErrorAction SilentlyContinue
    }
}
Copy-Item -Force $report, $creport $keep -ErrorAction SilentlyContinue
$marks = & (Join-Path $root '.venv/Scripts/python.exe') (Join-Path $PSScriptRoot 'ent_marks.py') (Join-Path $keep '1') (Join-Path $keep '2')
$marks | Set-Content -Encoding utf8 (Join-Path $keep 'marks.txt')
"(session kept in $keep; marks: $(@($marks | Where-Object { $_ -match '^== MARK' }).Count))"
# What one game made that the other did not, by enemy family (tools\coop\session_report.py, docs/coop/census.md): in
# census.txt beside the session, and shown here.
$census = & (Join-Path $root '.venv/Scripts/python.exe') (Join-Path $PSScriptRoot 'session_report.py') $keep
$census | Set-Content -Encoding utf8 (Join-Path $keep 'census.txt')
$census
if ($Bench) {
    $ent = Join-Path $root 'build/ent_report.txt'
    $lines = & (Join-Path $root '.venv/Scripts/python.exe') (Join-Path $PSScriptRoot 'ent_report.py') $a $b --bench $(if ($Expect) { "--expect=$Expect" })
    $lines | Set-Content -Encoding utf8 $ent   # (Tee-Object writes UTF-16 in Windows PowerShell)
    $lines
    "(kept in $ent)"
}
