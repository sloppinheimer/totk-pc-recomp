# Moves both Links of a running hand play to another family's survey place, without restarting the games (the
# tester's "next family"): game 1's Link to the family's A place and game 2's to its B place, from
# tools\coop\survey_places.ps1 (the survey's own table, read here, not copied).
#   powershell -ExecutionPolicy Bypass -File tools\coop\play_next.ps1 -Family Giant
# tools\coop\play_two.ps1 (and so tools\coop\play_family.ps1) gives each game a travel file to watch
# (TOTK_COOP_TRAVEL_FILE, build\travel_cmd_1.txt and _2.txt, empty at each start). Each game reads its own four times a
# second and puts its Link there once its world runs: not in a load or a menu, half a second after one, and after an
# earlier put has held (coop_notices.c travel_file). Each game then writes
# "coop: travel file: request <n>: <family>: this Link put at x y z" in its log, the line the session's records split
# by family at. The settings a family's play may want (-SurveySettings, -Extra) are the games' from their start and
# are not changed here.
#   -Family: a family of tools\coop\survey_places.ps1.
#   -List: prints the families and their places, and moves nothing.
# -Follow: with play_family.ps1 -Follow (game 2 keeps with game 1): only game 1's Link is put, at the family's A place,
#   and game 2's follows it there by the follow's own long put (runtime/coop_follow.c). A put of game 2 as well raced
#   that put: game 2 still had game 1's Link at the last stop, so the follow put it back there, a load, and the travel
#   file's hold put it forward again (each move cost game 2 an extra load, and at the Gloom stop of the stop tour of
#   2026-11-27 about 20 s and two loads, build/sessions/20261127-151139). With following paused (F9), game 2 stays.
param([string]$Family = '', [switch]$List, [switch]$Follow)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $PSScriptRoot 'survey_places.ps1')
if ($List -or -not $Family) {
    # (a spot no Link has been recorded standing on, survey_places.ps1's nostand: named, so a put there is watched)
    $families | ForEach-Object { "{0,-22} {1}{2}" -f $_.f, $_.place, $(if ($_.nostand) { "  [no recorded stand: game $(if ($_.nostand -eq 'a') { 1 } else { 2 })'s spot]" }) }
    if (-not $List) { throw 'no -Family given (the families are above)' }
    exit 0
}
$x = $families | Where-Object { $_.f -eq $Family } | Select-Object -First 1
if (-not $x) { throw "no family '$Family' in tools\coop\survey_places.ps1 (the families: $(($families | ForEach-Object { $_.f }) -join ', '))" }
# (one request number for both files, above the larger of the two last ones, so neither game takes it as old)
$files = @((Join-Path $root 'build\travel_cmd_1.txt'), (Join-Path $root 'build\travel_cmd_2.txt'))
$n = 0
foreach ($f in $files) {
    if (Test-Path $f) { $t = Get-Content $f -Raw; if ($t -match '^(\d+)') { $n = [Math]::Max($n, [int]$Matches[1]) } }
}
$n++
$places = @($x.a, $(if ($Follow) { $x.a } else { $x.b }))
for ($k = 0; $k -lt $(if ($Follow) { 1 } else { 2 }); $k++) {
    # (a file the game reads whole: written to a side file and moved over it, so a read never sees half a line)
    $tmp = "$($files[$k]).tmp"
    [System.IO.File]::WriteAllText($tmp, "$n $($x.f) $($places[$k])`n", (New-Object System.Text.ASCIIEncoding))
    Move-Item -Force $tmp $files[$k]
}
"asked for $($x.f) (request $n): game 1 to $($x.a), game 2 $(if ($Follow) { "follows it" } else { "to $($places[1])" }); $($x.place)"
if ($x.nostand) { "  game $(if ($x.nostand -eq 'a') { 1 } else { 2 })'s spot has no recorded Link stand: watch that it lands on the ground" }
