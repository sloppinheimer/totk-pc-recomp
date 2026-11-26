# Re-renders a behaviour tour record's matrix with today's behaviour_matrix.py, no run: rewrites <record>\matrix.txt and
# appends to <records>\<family>.batch.txt a line that gives the new coverage and the verdict's matrix part, beside the
# run's own line (kept as it was). survey.ps1 takes the batch line's coverage from the same matrix line (survey.ps1,
# the behaviour tour's matrix), so a run made after a matrix fix needs none of this; a record made before it does.
# The verdict's other findings (check.py's) are the run's own and are not judged again here.
#   powershell -File tools\coop\rerender_matrix.ps1 -Records build\beh-e1b-{setup} -Families Bokoblin -Setup one-hand,two-hand
param([Parameter(Mandatory = $true)][string]$Records, [Parameter(Mandatory = $true)][string]$Families,
      [Parameter(Mandatory = $true)][string]$Setup)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
Set-Location $root
$py = Join-Path $root '.venv\Scripts\python.exe'
$sha = (git rev-parse --short HEAD).Trim()
foreach ($f in @($Families -split ',' | Where-Object { $_ })) {
    foreach ($su in @($Setup -split ',' | ForEach-Object { $_.Trim() } | Where-Object { $_ })) {
        $rec = $Records.Replace('{setup}', $su)
        $run = Join-Path $rec $f
        if (-not (Test-Path (Join-Path $run 'A\totk.log'))) { "$f ($su): no record in $run"; continue }
        $mx = @(& $py (Join-Path $PSScriptRoot 'behaviour_matrix.py') (Join-Path $root $run) (Join-Path $PSScriptRoot 'behaviour_setups.txt') $f $su 2>&1 | ForEach-Object { "$_" })
        $mx | Set-Content (Join-Path $run 'matrix.txt')
        $ml = @($mx | Where-Object { $_ -match '^BEHAVIOURS: ' }) | Select-Object -Last 1
        $cov = if ($ml) { $ml -replace '^BEHAVIOURS: ', '' } else { 'no matrix line (behaviour_matrix.py failed)' }
        # (the matrix's part of the verdict, as survey.ps1 counts it: a performed behaviour not shown on its copy fails)
        $part = if ($ml -match 'not on the copy ([1-9]\d*)') { "FAIL: $($Matches[1]) behaviours the enemy performed not shown on its copy" } else { 'no behaviour the enemy performed is missing on its copy' }
        $line = "  $f | re-rendered $(Get-Date -Format 'yyyy-MM-dd') with $sha, no run | matrix part of the verdict: $part | AI-action coverage: $cov"
        $bt = Join-Path $root "$rec\$f.batch.txt"
        if (Test-Path $bt) { Add-Content $bt $line }
        $line
    }
}
