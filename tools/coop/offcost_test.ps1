# What the Sequential hook costs with its setting off (docs/coop/PLAN.md, the Chuchu section's item 8, "What the hook
# costs"): the survey's Bokoblin west camp (tools\coop\survey_places.ps1), -Perf, the same settings, twice back to back:
# the same tree built without the hook (build\v143-nohook, made with --runtime build\rt-nohook\runtime, whose
# coop_hooks.h alone lacks main+0xa82ffc), then with it (build\v143), TOTK_COOP_EN_SEQ unset in both. One slot claimed
# for both and released after. Both run as survey.ps1's pair 2 (build\v143c and build\v143d, linked from the build
# under test through run_pair.ps1's COOP_RUN_SRC), so build\v143 itself is never relinked.
#   powershell -ExecutionPolicy Bypass -File tools\coop\offcost_test.ps1 [-Keep build\offcost]
# Then each game's mean frame time over the "coop: perf" windows 2 to 5 (about 20 to 60 s, before the strikes) per build.
param([string]$Keep = 'build\offcost', [string]$Claim = 'net-sim')
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
Set-Location $root
if (-not (Test-Path (Join-Path $root 'build\v143-nohook\totk.exe'))) { throw 'no build\v143-nohook\totk.exe: build it first' }
. (Join-Path $PSScriptRoot 'slot_claim.ps1')
$slot = Claim-Slot -Name $Claim
trap { if ($slot) { Release-Slot -Name $Claim }; Remove-Item Env:COOP_RUN_SRC -ErrorAction SilentlyContinue; break }
$env:COOP_RUN_BY = $Claim
$res = @{}
try {
    foreach ($c in @(@{ n = 'nohook'; src = 'build\v143-nohook' }, @{ n = 'hook'; src = 'build\v143' })) {
        "== $($c.n) ($($c.src)) $(Get-Date -Format HH:mm)"
        $env:COOP_RUN_SRC = $c.src
        $out = @(& powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot 'survey.ps1') -Pair 2 -Families Bokoblin -Records "$Keep\$($c.n)" -Perf)
        $rc = $LASTEXITCODE
        $out | Where-Object { $_ -match '^  Bokoblin \||^GUARD|VOID' }
        if ($rc -ge 10 -and $rc -le 19) { "the check stops at $($c.n) (guard exit $rc)"; break }
        foreach ($g in 'A', 'B') {
            $lg = Join-Path $root "$Keep\$($c.n)\Bokoblin\$g\totk.log"
            $ms = @(if (Test-Path $lg) { Select-String -Path $lg -Pattern 'coop: perf: \d+ frames in 10 s: mean ([0-9.]+) ms' | ForEach-Object { [double]$_.Matches[0].Groups[1].Value } })
            $w = @($ms | Select-Object -Skip 1 -First 4)
            $res["$($c.n)$g"] = if ($w.Count) { ($w | Measure-Object -Average).Average } else { $null }
            "  $g windows 2 to 5: $(($w | ForEach-Object { '{0:N2}' -f $_ }) -join ' ') ms, mean $(if ($null -ne $res["$($c.n)$g"]) { '{0:N3}' -f $res["$($c.n)$g"] } else { '-' }) ms"
        }
    }
} finally { Remove-Item Env:COOP_RUN_SRC -ErrorAction SilentlyContinue; if ($slot) { Release-Slot -Name $Claim } }
foreach ($g in 'A', 'B') {
    if ($null -ne $res["hook$g"] -and $null -ne $res["nohook$g"]) {
        $d = $res["hook$g"] - $res["nohook$g"]
        "game ${g}: the hook's build $('{0:N3}' -f $d) ms a frame against the build without it$(if ($d -ge 0.3) { ': costs real time (0.3 ms asked at most)' })"
    }
}
