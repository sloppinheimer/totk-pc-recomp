# A player's blows with a weapon an enemy's slot still names (the tester's play of 2026-11-22, build/sessions/20261122-174921:
# player 1 took up a Weapon_Sword_070 an enemy's slot named, and coop_contact.c took every sword blow of its on a copy
# out as that enemy's, so the Armor_Dark Bokoblin it fought stood at 494 life). The Bokoblin family's survey run twice,
# each copy's slots naming this game's Link's slot-0 weapon too (TOTK_COOP_EN_TEST_HELD, coop_enemy_copy.c
# held_rebuild): arm 1 through the holder table's Link test, arm 2 put in the table past it, so coop_contact.c's own
# test is the only one left. Judged from both games' logs, each arm:
#   - no contact of this game's Link on a copy taken out as another enemy's ("by another enemy (Player with ...)");
#   - its blows on copies sent whole, at least 1 (a Bokoblin survey run sends about 2: build/hard1), each added in the owner's game ("player N's blow K took M life"),
#     at least one of them taking life;
#   - arm 1: the holder table's Link test met the weapon ("which a Link holds: not the enemy's");
#   - an enemy's own weapon still named as that enemy's ("striking object Weapon_... held by Enemy_...") when an enemy's
#     weapon struck a Link, and never as a Link's.
# Takes a GPU slot through build\gpu-slot.ps1 and gives it back.
#
#   powershell -ExecutionPolicy Bypass -File tools\coop\held_test.ps1 [-Records build\held-test] [-Name held-test] [-Extra "K=V;..."]
param([string]$Records = 'build\held-test', [string]$Name = 'held-test', [string]$Extra = '', [switch]$Judge)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
Set-Location $root
$base = 'TOTK_COOP_EN_TEST_POSE=1;TOTK_COOP_EN_POSE_ALL=1;TOTK_COOP_EN_POSE_PREPUSH=1;TOTK_COOP_EN_POSE_MODELROOT=1;TOTK_COOP_EN_POSE_EASE=1;TOTK_COOP_EN_TAKE_RESUME=1;TOTK_COOP_EN_HO_EASE=1;TOTK_COOP_EN_TAKE_PLACE=1'
if ($Extra) { $base = "$base;$Extra" }
$tool = Join-Path $root 'build\gpu-slot.ps1'

if (-not $Judge) {
    $claim = & powershell -NoProfile -ExecutionPolicy Bypass -File $tool -Name $Name -TimeoutS 7200
    $slot = 0
    foreach ($l in $claim) { if ($l -match '^SLOT=(\d)') { $slot = [int]$Matches[1] } }
    if (-not $slot) { "no slot: $($claim -join '; ')"; exit 1 }
    try {
        foreach ($arm in 1, 2) {
            & (Join-Path $PSScriptRoot 'survey.ps1') -Pair $slot -Families Bokoblin -Records (Join-Path $Records "arm$arm") -ExtraEnv "$base;TOTK_COOP_EN_TEST_HELD=$arm" *>&1 | Out-Null
        }
    } finally {
        $t1 = Get-Date
        while ((Get-CimInstance Win32_Process -Filter "Name='totk.exe'" | Where-Object { $_.ExecutablePath -like "$root*" }) -and ((Get-Date) - $t1).TotalSeconds -lt 60) { Start-Sleep 2 }
        & powershell -NoProfile -ExecutionPolicy Bypass -File $tool -Name $Name -Release | Out-Null
    }
}

function Lines([string]$file, [string]$pattern) { if (Test-Path $file) { @(Select-String -Path $file -Pattern $pattern) } else { @() } }
$all = $true
foreach ($arm in 1, 2) {
    $d = Join-Path $Records "arm$arm\Bokoblin"
    $la = Join-Path $d 'A\totk.log'; $lb = Join-Path $d 'B\totk.log'
    if (-not (Test-Path $la) -or -not (Test-Path $lb)) { "arm ${arm}: NOT JUDGED (no logs in $d)"; $all = $false; continue }
    $why = @()
    $out = @(Lines $la 'by another enemy \(Player with') + @(Lines $lb 'by another enemy \(Player with')
    if ($out.Count) { $why += "$($out.Count) contacts of a Link taken out as another enemy's" }
    # (each game's blows sent whole, and the other game's lines for those blow numbers)
    $sent = 0; $added = 0; $took = 0
    foreach ($pair in @(@($la, $lb), @($lb, $la))) {
        $s = Lines $pair[0] "this player's blow on the copy of .* \(blow (\d+)\).*sent whole"
        $sent += $s.Count
        $o = Lines $pair[1] "player \d+'s blow (\d+) took (\d+) life"
        $have = @{}
        foreach ($m in $o) { $have[$m.Matches[0].Groups[1].Value] = [int]$m.Matches[0].Groups[2].Value }
        foreach ($m in $s) {
            $k = $m.Matches[0].Groups[1].Value
            if ($have.ContainsKey($k)) { $added++; if ($have[$k] -gt 0) { $took++ } }
        }
    }
    if ($sent -lt 1) { $why += "no blow sent whole" }
    if ($added -lt $sent) { $why += "$($sent - $added) of $sent blows sent whole not added in the owner's game" }
    if ($took -lt 1) { $why += 'no blow sent whole took life' }
    if ($arm -eq 1) {
        $met = @(Lines $la 'which a Link holds: not the enemy') + @(Lines $lb 'which a Link holds: not the enemy')
        if (-not $met.Count) { $why += "the holder table's Link test never met the weapon" }
    }
    $held = @(Lines $la 'striking object Weapon_\S+ at .* held by (\S+);') + @(Lines $lb 'striking object Weapon_\S+ at .* held by (\S+);')
    $byEnemy = @($held | Where-Object { $_.Matches[0].Groups[1].Value -like 'Enemy_*' }).Count
    $byLink = @($held | Where-Object { $_.Matches[0].Groups[1].Value -eq 'Player' }).Count
    if ($byLink) { $why += "$byLink enemy weapons named as a Link's" }
    if ($held.Count -and -not $byEnemy) { $why += 'no enemy weapon named as its enemy''s' }
    $word = if ($why.Count) { 'FAIL' } else { 'PASS' }
    if ($why.Count) { $all = $false }
    "arm ${arm}: $word | blows sent whole $sent, added $added, taking life $took; enemy weapons on a Link named as their enemy's $byEnemy of $($held.Count)" + $(if ($why.Count) { ' | ' + ($why -join '; ') } else { '' })
}
if (-not $all) { exit 1 }
