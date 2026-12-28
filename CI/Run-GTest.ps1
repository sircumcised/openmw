# Runs a GoogleTest program and repeats its failures as GitHub annotations, which can be read without a login.
# GitHub shows about 10 annotations per step: the first one is a summary, then one per failed assertion.
param([Parameter(Mandatory)][string] $Program)

function Write-Annotation([string] $Text) {
    "::error::" + $Text.Replace("%", "%25").Replace("`r", "%0D").Replace("`n", "%0A")
}

$maxDetails = 9
$maxLines = 20

$lastRun = "no test started"
$failedTests = [System.Collections.Generic.List[string]]::new()
$details = [System.Collections.Generic.List[string]]::new()
$current = $null

& $Program 2>&1 | ForEach-Object {
    $line = "$_"
    $line

    if ($line -match '^\[ RUN      \]') { $lastRun = $line }
    if ($line -match '^\[  FAILED  \] (\S+?\.\S+?)(,|\s|$)' -and -not $failedTests.Contains($Matches[1])) {
        $failedTests.Add($Matches[1])
    }

    # "file(line): error: ..." with MSVC, "file:line: Failure" elsewhere. The values follow on the next lines.
    if ($line -match ': error: |: Failure$') {
        if ($current) { $details.Add($current -join "`n") }
        $current = @($lastRun, $line)
    }
    elseif ($current) {
        if ($line -match '^\[') {
            $details.Add($current -join "`n")
            $current = $null
        }
        elseif ($line -and $current.Count -lt $maxLines) { $current += $line }
    }
}
$code = $LASTEXITCODE
if ($current) { $details.Add($current -join "`n") }

if ($code -ne 0) {
    Write-Annotation ("$Program exited with code $code. Last test started: $lastRun`n" +
        "Failed tests ($($failedTests.Count)): $($failedTests -join ', ')")
    $details | Select-Object -First $maxDetails | ForEach-Object { Write-Annotation $_ }
}

exit $code
