# The held object's green glow (docs/coop/facts/player.md 8; runtime/coop_glow_test.c, TOTK_COOP_TEST_GLOW): one pair
# of games in the bench's fan scene (TOTK_COOP_BENCH=fans,aim1=0@22.7, runtime/coop_ent_bench.c). Game A loads the
# third save and takes fan 0 with Ultrahand (tools/coop/hand_a.txt: the grab at 24 s, carried 26 to 33.5 s, held still
# until B lets it go at 38 s); game B only loads (idle_3rd.txt). Both games log the fans' flag words on every change.
#   game B: on the copy that A's Link holds, the bits a held object has in its own game, set every tick, counted
#           from when B first sees it held (the hold lasts about 14 s): 1.5-4.5 s component 80 +0xa0 |= 0x20 (c),
#           4.5-7.5 s |= 0x10 (d), 7.5-10.5 s both, 10.5-13.5 s both with SPR +0x20 bits 16 and 17 (a), SPR +0x150
#           0x6 (b) and comps+0xb0 request 3 (r)
#   -GlowA 'dump,end@32-36': game A also ends the part's UltraHand_Grab effect every frame in those world seconds
#   (the run of 2026-12-18 did: the glow stayed)
# Both games save a full-size picture every half second from 20 to 45 s: <Records>\A and \B. Judged by looking at them;
# B's world clock runs some seconds behind A's, so find the hold in B's log ("another Link holds it").
# Takes a GPU slot through build\gpu-slot.ps1 and gives it back.
#   powershell -ExecutionPolicy Bypass -File tools\coop\glow_test.ps1 [-Records build\glow-test] [-Name glow-test]
param([string]$Records = 'build\glow-test', [string]$Name = 'glow-test', [string]$GlowA = 'dump',
      [string]$GlowB = 'dump,c@1.5-4.5,d@4.5-7.5,cd@7.5-10.5,abrcd@10.5-13.5', [int]$Seconds = 110)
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
        -ShotsA 'w20-45:0.5' -ShotsB 'w15-45:0.5' -ShotsDir $Records -LedgerName $Name -RunId $Records @sp *>&1 |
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
