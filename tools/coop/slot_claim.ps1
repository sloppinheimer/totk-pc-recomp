# A GPU test slot for one pair of games, claimed through the lead's build\gpu-slot.ps1 (in the main checkout) before any
# game starts and released after (tools\coop\glide_test.ps1, talus_test.ps1, gleeok_test.ps1 dot-source this). A pair
# started without a claim ran beside two claimed pairs: five games on one PC, the fifth on another pair's port and row
# (the lead, 2026-11-23). Claim-Slot returns the slot's port, row, ADir, BDir and tag, or throws; Release-Slot frees it.
function Claim-Slot([string]$Name, [switch]$Both, [int]$TimeoutS = 2400) {
    $gs = 'C:\Dev\totkCoop\build\gpu-slot.ps1'
    if (-not (Test-Path $gs)) { throw "no ${gs}: no slot to claim" }
    $a = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', $gs, '-Name', $Name, '-TimeoutS', "$TimeoutS")
    if ($Both) { $a += '-Both' }
    $out = @(& powershell @a)
    if ($LASTEXITCODE -ne 0) { throw "gpu-slot.ps1 gave no slot: $($out -join '; ')" }
    $s = @{}
    foreach ($l in $out) { if ("$l" -match '^(\w+)=(.*)$') { $s[$Matches[1]] = $Matches[2].Trim() } }
    if (-not $s.SLOT -or -not $s.PORT -or -not $s.ADIR -or -not $s.BDIR) { throw "gpu-slot.ps1 said: $($out -join '; ')" }
    $s.TAG = if ($s.SLOT -eq '2') { 'p2' } else { '' }
    return $s
}
function Release-Slot([string]$Name) {
    & powershell -NoProfile -ExecutionPolicy Bypass -File 'C:\Dev\totkCoop\build\gpu-slot.ps1' -Name $Name -Release | Out-Null
}
