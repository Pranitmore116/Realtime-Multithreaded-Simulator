<#
.SYNOPSIS
OpalLock-Bench Windows PowerShell Reproducibility Pipeline.

.DESCRIPTION
Configures, builds, and tests C++20 OpalLock-Bench targets (when CMake + MSVC/Clang/MinGW
are available), runs either smoke or full benchmark sweeps non-destructively into results/,
validates schemas, runs Python analysis unit tests, generates statistical summaries and
research findings, and renders PNG plots when raw CSV data and matplotlib are present.
#>
[CmdletBinding()]
param(
    [ValidateSet("smoke", "full")]
    [string]$Mode = "smoke",
    [string]$BuildType = "Release",
    [string]$BuildDir = "",
    [switch]$AnalysisOnly
)

$ErrorActionPreference = "Stop"
$OpalLockRoot = Split-Path -Parent $MyInvocation.MyCommand.Path
if ([string]::IsNullOrWhiteSpace($BuildDir)) {
    $BuildDir = Join-Path $OpalLockRoot "build"
}
$ResultsDir = Join-Path $OpalLockRoot "results"
$FiguresDir = Join-Path $ResultsDir "figures"

$PythonCandidates = @(
    @(Get-Command -All python -ErrorAction SilentlyContinue | ForEach-Object { $_.Source }) +
    @(Get-Command -All python3 -ErrorAction SilentlyContinue | ForEach-Object { $_.Source })
) | Where-Object { $_ -and (Test-Path $_) } | Select-Object -Unique

if (-not $PythonCandidates) {
    throw "Python 3 (>= 3.10) is required but was not found on PATH."
}

$PythonExe = $PythonCandidates[0]
foreach ($CandidatePy in $PythonCandidates) {
    & $CandidatePy -B -c "import matplotlib" 2>$null
    if ($LASTEXITCODE -eq 0) {
        $PythonExe = $CandidatePy
        break
    }
}

if (-not $AnalysisOnly) {
    if (-not (Get-Command cmake -ErrorAction SilentlyContinue)) {
        throw "cmake (>= 3.20) is required to build C++20 targets, but was not found on PATH. Re-run with -AnalysisOnly for Python validation/analysis only."
    }
    if (-not (Get-Command ctest -ErrorAction SilentlyContinue)) {
        throw "ctest is required to run C++ tests, but was not found on PATH."
    }

    Write-Host "==> [1/7] Configuring CMake ($BuildType)..."
    & cmake -S $OpalLockRoot -B $BuildDir "-DCMAKE_BUILD_TYPE=$BuildType"
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    Write-Host "==> [2/7] Building C++20 targets..."
    & cmake --build $BuildDir --config $BuildType --parallel
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    Write-Host "==> [3/7] Running CTest suite..."
    & ctest --test-dir $BuildDir -C $BuildType --output-on-failure
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    $Candidates = @(
        (Join-Path $BuildDir "$BuildType\opallock_bench.exe"),
        (Join-Path $BuildDir "opallock_bench.exe"),
        (Join-Path $BuildDir "opallock_bench")
    )
    $BenchBin = $Candidates | Where-Object { Test-Path $_ } | Select-Object -First 1
    if (-not $BenchBin) {
        throw "Built benchmark binary opallock_bench was not found under $BuildDir."
    }

    Write-Host "==> [4/7] Validating YAML config and sequential std::map equivalence..."
    & $BenchBin --config (Join-Path $OpalLockRoot "config\experiments.yaml") --validate-only
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    & $BenchBin --validate-correctness --seed 42
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    if ($Mode -eq "smoke") {
        Write-Host "==> [5/7] Running labeled SMOKE experiments..."
        & $BenchBin --smoke --workload A --threads 1,2 --distribution zipfian --seed 42 --output-dir $ResultsDir
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
        & $BenchBin --smoke --workload phase-shift --threads 2 --duration 6 --adaptive true --seed 42 --output-dir $ResultsDir
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    } else {
        Write-Host "==> [5/7] Running FULL benchmark suite from config\experiments.yaml..."
        & $BenchBin --config (Join-Path $OpalLockRoot "config\experiments.yaml") --run-suite --output-dir $ResultsDir
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }
} else {
    Write-Host "==> -AnalysisOnly set: skipping CMake build and C++ benchmark execution."
}

Write-Host "==> [6/7] Running Python analysis tests, CSV validation, and summary generation..."
& $PythonExe -B -m unittest (Join-Path $OpalLockRoot "tests\test_analysis.py") -v
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

& $PythonExe -B (Join-Path $OpalLockRoot "analysis\validate_results.py") --results-dir $ResultsDir
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

& $PythonExe -B (Join-Path $OpalLockRoot "analysis\analyze_results.py") --results-dir $ResultsDir
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "==> [7/7] Checking/generating research figures..."
& $PythonExe -B (Join-Path $OpalLockRoot "analysis\generate_plots.py") --results-dir $ResultsDir --figures-dir $FiguresDir --check
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

& $PythonExe -B (Join-Path $OpalLockRoot "analysis\generate_plots.py") --results-dir $ResultsDir --figures-dir $FiguresDir
if ($LASTEXITCODE -ne 0) {
    Write-Error "Figure generation failed. Install plotting dependencies via: $PythonExe -m pip install -r $(Join-Path $OpalLockRoot 'analysis\requirements.txt')"
    exit $LASTEXITCODE
}

Write-Host "==> OpalLock-Bench reproduction pipeline complete (Mode=$Mode)."
