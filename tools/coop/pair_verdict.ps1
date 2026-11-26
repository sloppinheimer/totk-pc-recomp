# check.py's verdict in what tools\coop\run_pair.ps1 printed: the lines after its last "=== check" line.
# Dot-source it for Get-CheckVerdict, or run it on a kept run_pair output to print that verdict and exit with its code:
#   powershell -ExecutionPolicy Bypass -File tools\coop\pair_verdict.ps1 -RunTxt build\gleeok-on3\run.txt
# Exit codes: 0 PASS, 1 FAIL, 2 NOT JUDGED, 3 no check in that output (a guard stopped the run, or check.py never ran).
# A caller that pipes run_pair.ps1 to Out-Null or reads only its own log patterns passes a run whose copies check.py
# failed. gleeok_test.ps1 said PASS on build\gleeok-on3 while check.py, in the same run.txt, failed the Gleeok copy's
# stutter and 2 held differences (research enemy R77 2).
param([string]$RunTxt = '')

function Get-CheckVerdict([string[]]$Lines) {
    $start = -1
    for ($i = 0; $i -lt $Lines.Count; $i++) { if ($Lines[$i] -eq '=== check') { $start = $i } }
    if ($start -lt 0) { return [pscustomobject]@{ Word = 'NONE'; Fails = @(); NotJudged = @(); Code = 3; Line = 'check.py: not run (no "=== check" in the output)' } }
    $rest = @($Lines[($start + 1)..($Lines.Count - 1)])
    $fails = @(); $nj = @(); $word = 'NONE'; $inFail = $false
    foreach ($l in $rest) {
        if ($l -eq 'FAIL:') { $word = 'FAIL'; $inFail = $true; continue }
        if ($inFail) { if ($l -match '^  (.+)') { $fails += $Matches[1]; continue } else { $inFail = $false } }
        if ($l -cmatch '^NOT JUDGED: (.*)') { $nj += $Matches[1]; if ($word -eq 'NONE') { $word = 'NOT JUDGED' } }
        elseif ($l -eq 'PASS' -and $word -eq 'NONE') { $word = 'PASS' }
    }
    $code = switch ($word) { 'PASS' { 0 } 'FAIL' { 1 } 'NOT JUDGED' { 2 } default { 3 } }
    $line = switch ($word) {
        'FAIL' { "check.py: FAIL ($($fails.Count)): $(($fails | Select-Object -First 3) -join '; ')$(if ($fails.Count -gt 3) { '; ...' })" }
        'NOT JUDGED' { "check.py: NOT JUDGED: $($nj -join '; ')" }
        'PASS' { 'check.py: PASS' }
        default { 'check.py: no verdict line in its output' }
    }
    [pscustomobject]@{ Word = $word; Fails = $fails; NotJudged = $nj; Code = $code; Line = $line }
}

if ($RunTxt) {
    $v = Get-CheckVerdict @(Get-Content $RunTxt)
    $v.Line
    if ($v.Word -eq 'FAIL') { $v.Fails | ForEach-Object { "  $_" } }
    exit $v.Code
}
