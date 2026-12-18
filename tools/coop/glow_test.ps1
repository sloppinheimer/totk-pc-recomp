# The held object's green glow (docs/coop/facts/player.md 8; runtime/coop_glow_test.c, TOTK_COOP_TEST_GLOW): one pair
# of games in the bench's fan scene (TOTK_COOP_BENCH=fans,aim1=0@22.7, runtime/coop_ent_bench.c). Game A loads the
# third save and takes fan 0 with Ultrahand (tools/coop/hand_a.txt: the grab at 24 s, carried 26 to 33.5 s, held still
# until B lets it go at 38 s); game B only loads (idle_3rd.txt). Both games log the fans' flag words on every change.
#   game A: from 32 to 36 s the part's UltraHand_Grab effect is ended every frame (does the glow go with it?)
#   game B: on the copy that A's Link holds, the bits a held object has in its own game, set every tick:
#           27-29 s SPR +0x20 bits 16 and 17 (a), 29-31 s SPR +0x150 0x6 (b), 31-33 s comps+0xb0 request 3 (r),
#           33-36 s all three
# Both games save a full-size picture every half second from 20 to 40 s: <Records>\A and \B. Judged by looking at them.
# Takes a GPU slot through build\gpu-slot.ps1 and gives it back.
#   powershell -ExecutionPolicy Bypass -File tools\coop\glow_test.ps1 [-Records build\glow-test] [-Name glow-test]
param([string]$Records = 'build\glow-test', [string]$Name = 'glow-test', [string]$GlowA = 'dump,end@32-36',
      [string]$GlowB = 'dump,a@27-29,b@29-31,r@31-33,abr@33-36', [int]$Seconds = 110)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
Set-Location $root
. (Join-Path $PSScriptRoot 'slot_claim.ps1'); . (Join-Path $PSScriptRoot 'pair_lib.ps1')
try { $gslot = Claim-Slot -Name $Name -TimeoutS 7200 } catch { "no slot: $_"; exit 1 }
$sp = Slot-PairArgs $gslot
$env:COOP_FPS_FLOOR = '45'   # (a yes or no run: no timing is judged)
$bench = 'TOTK_COOP_BENCH=fans,aim1=0@22.7;TOTK_MENU_CURSOR=0'
try {
    & (Join-Path $PSScriptRoot 'run_pair.ps1') -Seconds $Seconds -ScriptA 'tools\coop\hand_a.txt' -ScriptB 'tools\coop\idle_3rd.txt' `
        -EnvA "$bench;TOTK_COOP_TEST_GLOW=$GlowA" -EnvB "$bench;TOTK_COOP_TEST_GLOW=$GlowB" `
        -ShotsA 'w20-40:0.5' -ShotsB 'w20-40:0.5' -ShotsDir $Records -LedgerName $Name -RunId $Records @sp *>&1 |
        Set-Content -Encoding utf8 (Join-Path $root "$Records-run.txt")
} finally {
    $t1 = Get-Date
    while ((Get-GamesIn @((Join-Path $root $gslot.ADIR), (Join-Path $root $gslot.BDIR))).Count -and ((Get-Date) - $t1).TotalSeconds -lt 60) { Start-Sleep 2 }
    Release-Slot -Name $Name
}
foreach ($g in @(@{n = 'A'; d = $gslot.ADIR}, @{n = 'B'; d = $gslot.BDIR})) {
    $log = Join-Path $root "$($g.d)\logs\totk.log"
    $to = Join-Path $root "$Records\$($g.n)"
    New-Item -ItemType Directory -Force $to | Out-Null
    if (Test-Path $log) { Copy-Item -Force $log (Join-Path $to 'totk.log') }
    "== game $($g.n)"
    if (Test-Path $log) {
        Select-String -Path $log -Pattern 'coop: glow test: .*(SPR|ended|not alive|bits|windows)|this Link.s Ultrahand holds|world clock starts|FATAL' |
            Select-Object -First 80 | ForEach-Object { $_.Line }
    } else { "no log at $log" }
}
