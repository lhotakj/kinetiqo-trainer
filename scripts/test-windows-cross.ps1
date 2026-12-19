# Executes exported Windows x64 cross-build tests and validates the portable runtime package
# on Windows without requiring MSVC, Qt SDK, or Rust to be installed.
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [string]$CrossOutputRoot,

    [Parameter(Mandatory = $true)]
    [string]$Version,

    [switch]$SkipSelfTest
)

$ErrorActionPreference = "Stop"

$versionDir = Join-Path $CrossOutputRoot $Version
$runtimeDir = Join-Path $versionDir "runtime"
$testsDir = Join-Path $versionDir "tests"
$reportsDir = Join-Path $versionDir "reports"
$zipPath = Join-Path $CrossOutputRoot "kinetiqo-trainer-windows-x64-cross-$Version.zip"
$checksumFile = Join-Path $reportsDir "checksums.sha256"
$testsManifest = Join-Path $testsDir "windows-tests-manifest.json"

foreach ($required in @($runtimeDir, $testsDir, $reportsDir, $zipPath, $checksumFile, $testsManifest)) {
    if (-not (Test-Path -LiteralPath $required)) {
        throw "Missing expected cross-build artifact: $required"
    }
}

# Verify ZIP SHA-256 against checksums.sha256.
$expectedLine = (Get-Content -LiteralPath $checksumFile -Raw).Trim()
$expectedHash = ($expectedLine -split '\s+')[0].ToLowerInvariant()
$actualHash = (Get-FileHash -LiteralPath $zipPath -Algorithm SHA256).Hash.ToLowerInvariant()
if ($expectedHash -ne $actualHash) {
    throw "ZIP SHA-256 mismatch: expected $expectedHash, got $actualHash"
}
Write-Host "[OK] Verified ZIP SHA-256: $actualHash"

# Extract ZIP into isolated temp directory to validate portable execution without developer PATH.
$extractDir = Join-Path $env:TEMP ("kinetiqo-cross-validate-" + [guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Force -Path $extractDir | Out-Null

$savedEnv = @{
    PATH = $env:PATH
    QT_PLUGIN_PATH = $env:QT_PLUGIN_PATH
    QT_QPA_PLATFORM_PLUGIN_PATH = $env:QT_QPA_PLATFORM_PLUGIN_PATH
    QML2_IMPORT_PATH = $env:QML2_IMPORT_PATH
}

try {
    Expand-Archive -LiteralPath $zipPath -DestinationPath $extractDir -Force

    # Sanitize Qt/SDK variables and restrict PATH/QT_PLUGIN_PATH to minimal Windows baseline + extracted runtime
    # (plus test-only plugins such as qtexttospeech_mock.dll in $testsDir\plugins).
    $sysRoot = $env:SystemRoot
    $env:PATH = "$extractDir;$sysRoot\System32;$sysRoot"
    $testsPluginsDir = Join-Path $testsDir "plugins"
    $env:QT_PLUGIN_PATH = if (Test-Path -LiteralPath $testsPluginsDir) { "$extractDir;$testsPluginsDir" } else { $extractDir }
    Remove-Item Env:QT_QPA_PLATFORM_PLUGIN_PATH -ErrorAction SilentlyContinue
    Remove-Item Env:QML2_IMPORT_PATH -ErrorAction SilentlyContinue

    if (-not $SkipSelfTest) {
        $bridgeBin = Join-Path $extractDir "antplus-bridge.bin"
        Write-Host "[INFO] Running antplus-bridge.bin --self-test..."
        & $bridgeBin --self-test
        if ($LASTEXITCODE -ne 0) {
            throw "antplus-bridge.bin --self-test failed with exit code $LASTEXITCODE"
        }
    }

    $manifest = Get-Content -LiteralPath $testsManifest -Raw | ConvertFrom-Json
    foreach ($test in $manifest.cpp_tests) {
        $exePath = Join-Path $testsDir $test.executable
        if (-not (Test-Path -LiteralPath $exePath)) {
            throw "Missing exported C++ test executable: $exePath"
        }
        Write-Host "[INFO] Running C++ test: $($test.name)..."
        $prevTestEnv = @{}
        if ($test.env) {
            foreach ($prop in $test.env.PSObject.Properties) {
                $prevTestEnv[$prop.Name] = [Environment]::GetEnvironmentVariable($prop.Name, "Process")
                [Environment]::SetEnvironmentVariable($prop.Name, [string]$prop.Value, "Process")
            }
        }
        try {
            & $exePath
            if ($LASTEXITCODE -ne 0) {
                throw "C++ test '$($test.name)' failed with exit code $LASTEXITCODE"
            }
        } finally {
            foreach ($kv in $prevTestEnv.GetEnumerator()) {
                [Environment]::SetEnvironmentVariable($kv.Key, $kv.Value, "Process")
            }
        }
    }

    foreach ($rtest in $manifest.rust_tests) {
        $exePath = Join-Path $testsDir $rtest.executable
        if (-not (Test-Path -LiteralPath $exePath)) {
            throw "Missing exported Rust test executable: $exePath"
        }
        Write-Host "[INFO] Running Rust test: $($rtest.name)..."
        & $exePath
        if ($LASTEXITCODE -ne 0) {
            throw "Rust test '$($rtest.name)' failed with exit code $LASTEXITCODE"
        }
    }

    Write-Host "[OK] All Windows cross-build validation checks passed."
} finally {
    $env:PATH = $savedEnv.PATH
    if ($null -ne $savedEnv.QT_PLUGIN_PATH) { $env:QT_PLUGIN_PATH = $savedEnv.QT_PLUGIN_PATH }
    if ($null -ne $savedEnv.QT_QPA_PLATFORM_PLUGIN_PATH) { $env:QT_QPA_PLATFORM_PLUGIN_PATH = $savedEnv.QT_QPA_PLATFORM_PLUGIN_PATH }
    if ($null -ne $savedEnv.QML2_IMPORT_PATH) { $env:QML2_IMPORT_PATH = $savedEnv.QML2_IMPORT_PATH }
    if (Test-Path -LiteralPath $extractDir) {
        Remove-Item -LiteralPath $extractDir -Recurse -Force -ErrorAction SilentlyContinue
    }
}
