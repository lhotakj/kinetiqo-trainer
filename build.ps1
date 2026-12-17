# Builds the Windows x64 GUI natively with MSVC, Qt and Rust.
$ErrorActionPreference = "Stop"

function Write-Info {
    param([string]$Message)
    Write-Host "[INFO] " -ForegroundColor Blue -NoNewline
    Write-Host $Message
}

function Write-Warn {
    param([string]$Message)
    Write-Host "[WARN] " -ForegroundColor Yellow -NoNewline
    Write-Host $Message
}

function Write-Err {
    param([string]$Message)
    [Console]::Error.WriteLine("[ERROR] $Message")
}

function Write-Opt {
    param([string]$Option, [string]$Value, [string]$Description)
    $label = if ($Value) { "$Option $Value" } else { $Option }
    Write-Host ("  " + $label.PadRight(25)) -ForegroundColor Cyan -NoNewline
    Write-Host $Description
}

function Show-Usage {
    $h = [string][char]0x2550
    $v = [string][char]0x2551
    $inner = 78
    $title = "KINETIQO TRAINER UNIFIED BUILD"
    $left = [int][Math]::Floor(($inner - $title.Length) / 2)
    $right = $inner - $title.Length - $left
    Write-Host ([string][char]0x2554 + ($h * $inner) + [string][char]0x2557) -ForegroundColor Cyan
    Write-Host ($v + (" " * $left)) -ForegroundColor Cyan -NoNewline
    Write-Host $title -ForegroundColor White -NoNewline
    Write-Host ((" " * $right) + $v) -ForegroundColor Cyan
    Write-Host ([string][char]0x255A + ($h * $inner) + [string][char]0x255D) -ForegroundColor Cyan

    Write-Host ""
    Write-Host "USAGE:" -ForegroundColor Yellow
    Write-Host "  " -NoNewline
    Write-Host ".\build.ps1" -NoNewline
    Write-Host " [TARGET]" -ForegroundColor Green -NoNewline
    Write-Host " [OPTIONS]" -ForegroundColor Cyan

    Write-Host ""
    Write-Host "TARGETS: " -ForegroundColor Magenta -NoNewline
    Write-Host "(defaults to windows-x64 if omitted)" -ForegroundColor DarkGray
    Write-Opt "windows-x64" "" "Compile, test, and package the Windows x64 GUI -> package/kinetiqo-trainer/"
    Write-Opt "windows" "" "Alias for windows-x64"

    Write-Host ""
    Write-Host "BUILD OPTIONS:" -ForegroundColor Magenta
    Write-Opt "-c, --config" "NAME" "CMake build type: Release (default), Debug, RelWithDebInfo, MinSizeRel"
    Write-Opt "-b, --build-dir" "PATH" "CMake build directory (default: build)"
    Write-Opt "--package-dir" "PATH" "Runtime deployment directory (default: package/kinetiqo-trainer)"
    Write-Opt "--qt-root" "PATH" "Qt 6 MSVC kit (e.g. C:\Qt\6.12.1\msvc2022_64; default: `$QT_ROOT_DIR)"
    Write-Opt "-g, --generator" "NAME" "CMake generator: auto (default), ninja, or vs"
    Write-Opt "--jobs" "N" "Parallel compile jobs (default: CPU count)"
    Write-Opt "-v, --version" "VER" "Explicit version override (Cmdiqo-compatible)"
    Write-Opt "--clean" "" "Remove build and package directories before building"
    Write-Opt "--skip-tests" "" "Skip cargo test, CTest, and antplus-bridge --self-test"
    Write-Opt "--skip-deploy" "" "Skip windeployqt runtime deployment"
    Write-Opt "--force-deploy" "" "Force full windeployqt runtime redeployment"
    Write-Opt "--zip" "" "Create kinetiqo-trainer-windows-x64-<version>.zip"
    Write-Opt "--run" "" "Launch kinetiqo-trainer.exe after building"
    Write-Opt "--bootstrap" "" "Install missing Rust, Qt 6.12.1 (into .cache\qt), and Pillow"
    Write-Opt "-h, --help" "" "Show this help"

    Write-Host ""
    Write-Host "EXAMPLES:" -ForegroundColor Magenta
    Write-Host "  # Build, test, and deploy with auto-detected tools:" -ForegroundColor DarkGray
    Write-Host "  .\build.ps1" -ForegroundColor White
    Write-Host ""
    Write-Host "  # First-time setup: install missing tools, then build and launch:" -ForegroundColor DarkGray
    Write-Host "  .\build.ps1 --bootstrap --run" -ForegroundColor White
    Write-Host ""
    Write-Host "  # Clean release build packaged as a ZIP with an explicit Qt kit:" -ForegroundColor DarkGray
    Write-Host "  .\build.ps1 --qt-root C:\Qt\6.12.1\msvc2022_64 --clean --zip" -ForegroundColor White
    Write-Host ""
    Write-Host "  # Linux and Android deliverables use ./build.sh (Docker)." -ForegroundColor DarkGray
}

# ---------------------------------------------------------------------------
# Defaults and GNU-style argument parsing
# ---------------------------------------------------------------------------
$Config = "Release"
$BuildDir = "build"
$BuildDirSet = $false
$PackageDir = "package/kinetiqo-trainer"
$QtRoot = $env:QT_ROOT_DIR
$Generator = "Auto"
$Jobs = [Math]::Max(1, [Environment]::ProcessorCount)
$Version = ""
$Clean = $false
$SkipTests = $false
$SkipDeploy = $false
$ForceDeploy = $false
$Zip = $false
$Run = $false
$Bootstrap = $false

$cliArgs = @($args)
$i = 0
function Get-OptionValue {
    param([string]$Name, [bool]$HasInline, [string]$Inline)
    if ($HasInline) {
        $value = $Inline
    } elseif (($script:i + 1) -ge $script:cliArgs.Count -or [string]$script:cliArgs[$script:i + 1] -match '^-') {
        Write-Err "Missing value for $Name"
        exit 2
    } else {
        $script:i++
        $value = [string]$script:cliArgs[$script:i]
    }
    if ([string]::IsNullOrWhiteSpace($value)) {
        Write-Err "Missing value for $Name"
        exit 2
    }
    return $value
}

for ($i = 0; $i -lt $cliArgs.Count; $i++) {
    $arg = [string]$cliArgs[$i]
    $hasInline = $false
    $inline = ""
    if ($arg -match '^(--[^=]+)=(.*)$') {
        $arg = $Matches[1]
        $inline = $Matches[2]
        $hasInline = $true
    }
    if ($hasInline -and $arg.ToLowerInvariant() -notin @('--config', '--build-dir', '--package-dir', '--qt-root', '--generator', '--jobs', '--version')) {
        Write-Err "Option does not accept a value: $arg"
        exit 2
    }
    switch ($arg.ToLowerInvariant()) {
        { $_ -in @("windows-x64", "windows", "win64", "x64") } { break }
        { $_ -in @("-c", "--config", "-config") } {
            $raw = Get-OptionValue $arg $hasInline $inline
            $valid = @("Release", "Debug", "RelWithDebInfo", "MinSizeRel") | Where-Object { $_ -ieq $raw } | Select-Object -First 1
            if (-not $valid) { Write-Err "Unsupported --config '$raw' (use Release, Debug, RelWithDebInfo, or MinSizeRel)."; exit 2 }
            $Config = $valid
            break
        }
        { $_ -in @("-b", "--build-dir", "-builddir") } { $BuildDir = Get-OptionValue $arg $hasInline $inline; $BuildDirSet = $true; break }
        { $_ -in @("--package-dir", "-packagedir") } { $PackageDir = Get-OptionValue $arg $hasInline $inline; break }
        { $_ -in @("--qt-root", "-qtroot") } { $QtRoot = Get-OptionValue $arg $hasInline $inline; break }
        { $_ -in @("-g", "--generator", "-generator") } {
            $raw = Get-OptionValue $arg $hasInline $inline
            switch ($raw.ToLowerInvariant()) {
                "auto" { $Generator = "Auto" }
                "ninja" { $Generator = "Ninja" }
                { $_ -in @("vs", "visualstudio", "visual-studio") } { $Generator = "VisualStudio" }
                default { Write-Err "Unsupported --generator '$raw' (use auto, ninja, or vs)."; exit 2 }
            }
            break
        }
        { $_ -in @("--jobs", "-jobs") } {
            $raw = Get-OptionValue $arg $hasInline $inline
            $parsedJobs = 0
            if ($raw -notmatch '^[1-9][0-9]*$' -or -not [int]::TryParse($raw, [ref]$parsedJobs)) { Write-Err "--jobs must be a positive integer; got '$raw'."; exit 2 }
            $Jobs = $parsedJobs
            break
        }
        { $_ -in @("-v", "--version", "-version") } { $Version = Get-OptionValue $arg $hasInline $inline; break }
        { $_ -in @("--clean", "-clean") } { $Clean = $true; break }
        { $_ -in @("--skip-tests", "-skiptests") } { $SkipTests = $true; break }
        { $_ -in @("--skip-deploy", "-skipdeploy") } { $SkipDeploy = $true; break }
        { $_ -in @("--force-deploy", "-forcedeploy") } { $ForceDeploy = $true; break }
        { $_ -in @("--zip", "-zip") } { $Zip = $true; break }
        { $_ -in @("--run", "-run") } { $Run = $true; break }
        { $_ -in @("--bootstrap", "-bootstrap") } { $Bootstrap = $true; break }
        { $_ -in @("-h", "--help", "-help", "-?") } { Show-Usage; exit 0 }
        default {
            Write-Err "Unknown option or target: $arg"
            Show-Usage
            exit 2
        }
    }
}

if ($Zip -and $SkipDeploy) {
    Write-Err "--zip cannot be combined with --skip-deploy."
    exit 2
}



function Invoke-Checked {
    param(
        [string]$Description,
        [scriptblock]$Command
    )
    $prevPreference = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    try {
        & $Command
    } finally {
        $ErrorActionPreference = $prevPreference
    }
    if ($LASTEXITCODE -ne 0) {
        throw "$Description failed with exit code $LASTEXITCODE."
    }
}

function Find-Python {
    foreach ($candidate in @("python", "python3", "py")) {
        $cmd = Get-Command $candidate -ErrorAction SilentlyContinue
        if (-not $cmd) { continue }
        try {
            [string[]]$pyArgs = if ($candidate -eq "py") { "-3", "--version" } else { ,"--version" }
            $out = & $cmd.Source @pyArgs 2>$null
            if ($LASTEXITCODE -eq 0 -and ($out -match "Python 3\.")) {
                return @{
                    Executable = $cmd.Source
                    PrefixArgs = if ($candidate -eq "py") { @("-3") } else { @() }
                }
            }
        } catch {
            # Ignore broken WindowsApps Store aliases.
        }
    }
    throw "Python 3 is required. Install Python 3 and ensure it is on PATH."
}

function Find-VisualStudio {
    $vswhereCandidates = @(
        (Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"),
        (Join-Path $env:ProgramFiles "Microsoft Visual Studio\Installer\vswhere.exe")
    )
    $vswhere = $vswhereCandidates | Where-Object { $_ -and (Test-Path -LiteralPath $_) } | Select-Object -First 1
    if (-not $vswhere) {
        return $null
    }

    $prevPreference = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    try {
        $raw = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -format json 2>$null
    } finally {
        $ErrorActionPreference = $prevPreference
    }
    if ($LASTEXITCODE -ne 0 -or [string]::IsNullOrWhiteSpace($raw)) {
        return $null
    }
    $installs = $raw | ConvertFrom-Json
    if (-not $installs -or $installs.Count -eq 0) {
        return $null
    }
    return $installs[0]
}

function Import-VisualStudioEnvironment {
    param(
        [string]$EnvCacheFile,
        [switch]$ForceRefresh
    )

    if (-not $ForceRefresh -and -not [string]::IsNullOrWhiteSpace($EnvCacheFile) -and (Test-Path -LiteralPath $EnvCacheFile)) {
        try {
            $cached = Get-Content -LiteralPath $EnvCacheFile -Raw | ConvertFrom-Json
            if ($cached -and $cached.VsDevCmdPath -and (Test-Path -LiteralPath $cached.VsDevCmdPath)) {
                $actualTicks = (Get-Item -LiteralPath $cached.VsDevCmdPath).LastWriteTimeUtc.Ticks
                if ($actualTicks -eq [int64]$cached.VsDevCmdTicks) {
                    foreach ($prop in $cached.EnvVars.PSObject.Properties) {
                        [Environment]::SetEnvironmentVariable($prop.Name, [string]$prop.Value, "Process")
                    }
                    if ($cached.ExtraPathEntries) {
                        $extraJoined = ($cached.ExtraPathEntries | Where-Object { Test-Path -LiteralPath $_ }) -join ";"
                        if (-not [string]::IsNullOrWhiteSpace($extraJoined)) {
                            $env:PATH = "$extraJoined;$env:PATH"
                        }
                    }
                    if ((Get-Command cl.exe -ErrorAction SilentlyContinue) -and (Get-Command rc.exe -ErrorAction SilentlyContinue)) {
                        return [pscustomobject]@{
                            installationPath = $cached.InstallationPath
                            installationVersion = $cached.InstallationVersion
                            displayName = $cached.DisplayName
                        }
                    }
                }
            }
        } catch {
            # Fall back to full VsDevCmd initialization if cache is unreadable.
        }
    }

    $VsInfo = Find-VisualStudio
    if (-not $VsInfo) {
        if (-not (Get-Command cl.exe -ErrorAction SilentlyContinue)) {
            throw "Visual Studio C++ x64 build tools (MSVC) were not found. Install Visual Studio 2022/2026 Build Tools with the C++ desktop workload."
        }
        return $null
    }

    $vsInstallPath = $VsInfo.installationPath
    $vsDevCmd = Join-Path $vsInstallPath "Common7\Tools\VsDevCmd.bat"
    $hasCl = $null -ne (Get-Command cl.exe -ErrorAction SilentlyContinue)
    $hasRc = $null -ne (Get-Command rc.exe -ErrorAction SilentlyContinue)
    $capturedEnvVars = @{}
    $capturedExtraPaths = New-Object System.Collections.Generic.List[string]

    if (-not ($hasCl -and $hasRc)) {
        if (-not (Test-Path -LiteralPath $vsDevCmd)) {
            throw "VsDevCmd.bat was not found under '$vsInstallPath'."
        }
        Write-Info "Loading MSVC x64 developer environment from $($VsInfo.displayName)"
        $beforeVars = @{}
        foreach ($entry in [Environment]::GetEnvironmentVariables("Process").GetEnumerator()) {
            $beforeVars[[string]$entry.Key] = [string]$entry.Value
        }
        $beforePathSet = [System.Collections.Generic.HashSet[string]]::new([System.StringComparer]::OrdinalIgnoreCase)
        foreach ($p in ($env:PATH -split ';')) {
            if (-not [string]::IsNullOrWhiteSpace($p)) { [void]$beforePathSet.Add($p.TrimEnd('\')) }
        }

        $envOutput = & cmd.exe /d /c "call `"$vsDevCmd`" -arch=amd64 -host_arch=amd64 -no_logo <nul && set"
        if ($LASTEXITCODE -ne 0) {
            throw "Failed to initialize MSVC environment via VsDevCmd.bat."
        }
        foreach ($line in $envOutput) {
            $eqIndex = $line.IndexOf("=")
            if ($eqIndex -le 0) { continue }
            $name = $line.Substring(0, $eqIndex)
            $value = $line.Substring($eqIndex + 1)
            [Environment]::SetEnvironmentVariable($name, $value, "Process")
            if ($name -ieq "PATH") {
                foreach ($p in ($value -split ';')) {
                    if (-not [string]::IsNullOrWhiteSpace($p) -and -not $beforePathSet.Contains($p.TrimEnd('\'))) {
                        if (-not $capturedExtraPaths.Contains($p)) {
                            $capturedExtraPaths.Add($p)
                        }
                    }
                }
            } elseif (-not $beforeVars.ContainsKey($name) -or $beforeVars[$name] -ne $value) {
                $capturedEnvVars[$name] = $value
            }
        }
    }

    # Ensure VS-bundled CMake and Ninja are visible if not already in PATH.
    $extraBins = @(
        (Join-Path $vsInstallPath "Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin"),
        (Join-Path $vsInstallPath "Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja")
    )
    foreach ($dir in $extraBins) {
        if ((Test-Path -LiteralPath $dir) -and ($env:PATH -notlike "*$dir*")) {
            $env:PATH = "$dir;$env:PATH"
            if (-not $capturedExtraPaths.Contains($dir)) {
                $capturedExtraPaths.Add($dir)
            }
        }
    }

    if (-not [string]::IsNullOrWhiteSpace($EnvCacheFile) -and (Test-Path -LiteralPath $vsDevCmd)) {
        try {
            $cacheDir = Split-Path -Parent $EnvCacheFile
            if (-not (Test-Path -LiteralPath $cacheDir)) {
                New-Item -ItemType Directory -Force -Path $cacheDir | Out-Null
            }
            $payload = [ordered]@{
                InstallationPath = $vsInstallPath
                InstallationVersion = [string]$VsInfo.installationVersion
                DisplayName = [string]$VsInfo.displayName
                VsDevCmdPath = $vsDevCmd
                VsDevCmdTicks = (Get-Item -LiteralPath $vsDevCmd).LastWriteTimeUtc.Ticks
                ExtraPathEntries = @($capturedExtraPaths)
                EnvVars = $capturedEnvVars
            }
            Set-Content -LiteralPath $EnvCacheFile -Value ($payload | ConvertTo-Json -Depth 4) -NoNewline
        } catch {
            # Non-fatal if cache write fails.
        }
    }
    return $VsInfo
}

function Test-QtRoot {
    param([string]$Candidate)
    if ([string]::IsNullOrWhiteSpace($Candidate)) { return $null }

    $resolved = $Candidate.Trim().Trim('"')
    # Normalize if user passed <qtRoot>\lib\cmake\Qt6 (common for Qt6_DIR).
    if ($resolved -match '[\\/]lib[\\/]cmake[\\/]Qt6[\\/]?$') {
        $resolved = Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $resolved))
    }

    if (-not (Test-Path -LiteralPath $resolved -PathType Container)) { return $null }
    $qt6Config = Join-Path $resolved "lib\cmake\Qt6\Qt6Config.cmake"
    $btConfig = Join-Path $resolved "lib\cmake\Qt6Bluetooth\Qt6BluetoothConfig.cmake"
    $speechConfig = Join-Path $resolved "lib\cmake\Qt6TextToSpeech\Qt6TextToSpeechConfig.cmake"
    $multimediaConfig = Join-Path $resolved "lib\cmake\Qt6Multimedia\Qt6MultimediaConfig.cmake"
    $windeploy = Join-Path $resolved "bin\windeployqt.exe"
    if ((Test-Path -LiteralPath $qt6Config) -and (Test-Path -LiteralPath $btConfig) -and (Test-Path -LiteralPath $speechConfig) -and (Test-Path -LiteralPath $multimediaConfig) -and (Test-Path -LiteralPath $windeploy)) {
        return (Resolve-Path -LiteralPath $resolved).Path
    }
    return $null
}

function Find-QtRoot {
    param(
        [string]$ExplicitRoot,
        [string]$RepoRoot
    )

    $candidates = New-Object System.Collections.Generic.List[string]
    foreach ($item in @($ExplicitRoot, $env:QT_ROOT_DIR, $env:Qt6_DIR)) {
        if (-not [string]::IsNullOrWhiteSpace($item)) { $candidates.Add($item) }
    }
    if (-not [string]::IsNullOrWhiteSpace($env:CMAKE_PREFIX_PATH)) {
        foreach ($entry in ($env:CMAKE_PREFIX_PATH -split ';')) {
            if (-not [string]::IsNullOrWhiteSpace($entry)) { $candidates.Add($entry) }
        }
    }

    $searchBases = @(
        (Join-Path $RepoRoot ".cache\qt"),
        "C:\Qt",
        "D:\Qt",
        (Join-Path $env:USERPROFILE "Qt")
    )
    foreach ($base in $searchBases) {
        if (-not (Test-Path -LiteralPath $base -PathType Container)) { continue }
        $versions = Get-ChildItem -LiteralPath $base -Directory -ErrorAction SilentlyContinue |
            Where-Object { $_.Name -match '^6\.\d+' } |
            Sort-Object {
                $parts = $_.Name -split '\.'
                [version]::new(
                    [int]$parts[0],
                    [int]$parts[1],
                    $(if ($parts.Count -ge 3 -and $parts[2] -match '^\d+$') { [int]$parts[2] } else { 0 })
                )
            } -Descending
        foreach ($verDir in $versions) {
            $kits = Get-ChildItem -LiteralPath $verDir.FullName -Directory -ErrorAction SilentlyContinue |
                Where-Object { $_.Name -match 'msvc.*_64|win64_msvc' } |
                Sort-Object Name -Descending
            foreach ($kit in $kits) {
                $candidates.Add($kit.FullName)
            }
        }
    }

    foreach ($candidate in $candidates) {
        $valid = Test-QtRoot $candidate
        if ($valid) { return $valid }
    }
    return $null
}

function Ensure-RustToolchain {
    param([switch]$AllowBootstrap)

    $cargoBin = Join-Path $env:USERPROFILE ".cargo\bin"
    if ((Test-Path -LiteralPath (Join-Path $cargoBin "cargo.exe")) -and ($env:PATH -notlike "*$cargoBin*")) {
        $env:PATH = "$cargoBin;$env:PATH"
    }

    if (Get-Command cargo.exe -ErrorAction SilentlyContinue) {
        return
    }

    if (-not $AllowBootstrap) {
        throw "Rust toolchain (cargo) was not found. Install Rust MSVC (https://rustup.rs) or rerun with .\build.ps1 --bootstrap."
    }

    Write-Info "Bootstrapping Rust MSVC toolchain..."
    $rustupExe = Join-Path $cargoBin "rustup.exe"
    if (-not (Test-Path -LiteralPath $rustupExe)) {
        $rustupInit = Join-Path $env:TEMP "rustup-init.exe"
        Invoke-WebRequest -Uri "https://win.rustup.rs/x86_64" -OutFile $rustupInit -UseBasicParsing
        Invoke-Checked "Install Rustup" {
            & $rustupInit -y --default-host x86_64-pc-windows-msvc --default-toolchain 1.100.1 --profile minimal
        }
    } else {
        Invoke-Checked "Install 1.100.1-x86_64-pc-windows-msvc toolchain" {
            & $rustupExe toolchain install 1.100.1-x86_64-pc-windows-msvc --profile minimal
            & $rustupExe default 1.100.1-x86_64-pc-windows-msvc
        }
    }

    if (Test-Path -LiteralPath (Join-Path $cargoBin "cargo.exe")) {
        $env:PATH = "$cargoBin;$env:PATH"
    }
    if (-not (Get-Command cargo.exe -ErrorAction SilentlyContinue)) {
        throw "Rust installation completed, but cargo.exe was not found in '$cargoBin'. Open a new shell and retry."
    }
}

function Ensure-QtRoot {
    param(
        [string]$ExplicitRoot,
        [string]$RepoRoot,
        $PythonInfo,
        [switch]$AllowBootstrap
    )

    $qt = Find-QtRoot -ExplicitRoot $ExplicitRoot -RepoRoot $RepoRoot
    if ($qt) {
        return $qt
    }

    if (-not $AllowBootstrap) {
        throw "Qt 6 with qtconnectivity, qtspeech and qtmultimedia for MSVC x64 was not found. Set QT_ROOT_DIR, pass --qt-root <path>, or rerun with .\build.ps1 --bootstrap."
    }

    $qtCacheRoot = Join-Path $RepoRoot ".cache\qt"
    New-Item -ItemType Directory -Force -Path $qtCacheRoot | Out-Null
    Write-Info "Installing Qt 6.12.1 (win64_msvc2022_64 + qtconnectivity + qtspeech + qtmultimedia) into $qtCacheRoot..."

    $uv = Get-Command uv.exe -ErrorAction SilentlyContinue
    if ($uv) {
        Invoke-Checked "Install Qt 6.12.1 via aqtinstall (uv)" {
            & $uv.Source tool run --from git+https://github.com/miurahr/aqtinstall.git@4c759852b1108cc801d8e24979136b895b5155d4 aqt install-qt windows desktop 6.12.1 win64_msvc2022_64 -m qtconnectivity qtspeech qtmultimedia -O $qtCacheRoot
        }
    } else {
        Invoke-Checked "Install aqtinstall via pip" {
            & $PythonInfo.Executable @($PythonInfo.PrefixArgs) -m pip install --disable-pip-version-check git+https://github.com/miurahr/aqtinstall.git@4c759852b1108cc801d8e24979136b895b5155d4
        }
        Invoke-Checked "Install Qt 6.12.1 via aqtinstall" {
            & $PythonInfo.Executable @($PythonInfo.PrefixArgs) -m aqt install-qt windows desktop 6.12.1 win64_msvc2022_64 -m qtconnectivity qtspeech qtmultimedia -O $qtCacheRoot
        }
    }

    $qt = Find-QtRoot -ExplicitRoot "" -RepoRoot $RepoRoot
    if (-not $qt) {
        throw "Qt installation finished, but no valid Qt 6 MSVC kit with Qt6Bluetooth was found under '$qtCacheRoot'."
    }
    return $qt
}

function Ensure-WindowsIcon {
    param(
        [string]$RepoRoot,
        $PythonInfo,
        [switch]$AllowBootstrap
    )

    $pngPath = Join-Path $RepoRoot "packaging\kinetiqo-trainer.png"
    $icoPath = Join-Path $RepoRoot "packaging\kinetiqo-trainer.ico"
    if (-not (Test-Path -LiteralPath $pngPath)) {
        throw "Source icon not found: $pngPath"
    }

    if ((Test-Path -LiteralPath $icoPath) -and ((Get-Item -LiteralPath $icoPath).LastWriteTimeUtc -ge (Get-Item -LiteralPath $pngPath).LastWriteTimeUtc)) {
        return
    }

    Write-Info "Generating Windows application icon: packaging/kinetiqo-trainer.ico"
    $iconScript = "import sys; from PIL import Image; Image.open(sys.argv[1]).convert('RGBA').save(sys.argv[2], format='ICO', sizes=[(16, 16), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)])"

    $hasPillow = $false
    $prevPreference = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    try {
        & $PythonInfo.Executable @($PythonInfo.PrefixArgs) -c "import PIL" 2>$null
        $hasPillow = ($LASTEXITCODE -eq 0)
    } catch {
        $hasPillow = $false
    } finally {
        $ErrorActionPreference = $prevPreference
    }

    if ($hasPillow) {
        Invoke-Checked "Generate Windows icon with Pillow" {
            & $PythonInfo.Executable @($PythonInfo.PrefixArgs) -c $iconScript $pngPath $icoPath
        }
        return
    }

    $uv = Get-Command uv.exe -ErrorAction SilentlyContinue
    if ($uv) {
        Invoke-Checked "Generate Windows icon with uv/Pillow" {
            & $uv.Source run --no-project --with pillow python -c $iconScript $pngPath $icoPath
        }
        return
    }

    if ($AllowBootstrap) {
        Invoke-Checked "Install Pillow" {
            & $PythonInfo.Executable @($PythonInfo.PrefixArgs) -m pip install --disable-pip-version-check pillow
        }
        Invoke-Checked "Generate Windows icon with Pillow" {
            & $PythonInfo.Executable @($PythonInfo.PrefixArgs) -c $iconScript $pngPath $icoPath
        }
        return
    }

    throw "Pillow is required to generate packaging/kinetiqo-trainer.ico. Run 'python -m pip install pillow', install 'uv', or rerun with .\build.ps1 --bootstrap."
}

function Resolve-CmakeGenerator {
    param(
        [string]$BuildPath,
        [string]$RequestedGenerator,
        $VsInfo
    )

    $cacheFile = Join-Path $BuildPath "CMakeCache.txt"
    if (Test-Path -LiteralPath $cacheFile) {
        $match = Select-String -LiteralPath $cacheFile -Pattern '^CMAKE_GENERATOR:INTERNAL=(.+)$' | Select-Object -First 1
        if ($match) {
            $cached = $match.Matches[0].Groups[1].Value.Trim()
            if ($cached -eq "Ninja") {
                return @{ Name = "Ninja"; IsMultiConfig = $false; ArchArgs = @() }
            }
            if ($cached -like "Visual Studio *") {
                return @{ Name = $cached; IsMultiConfig = $true; ArchArgs = @("-A", "x64") }
            }
        }
    }

    $hasNinja = $null -ne (Get-Command ninja.exe -ErrorAction SilentlyContinue)
    if ($RequestedGenerator -eq "Ninja" -or ($RequestedGenerator -eq "Auto" -and $hasNinja)) {
        if (-not $hasNinja) {
            throw "Ninja generator requested, but ninja.exe was not found on PATH."
        }
        return @{ Name = "Ninja"; IsMultiConfig = $false; ArchArgs = @() }
    }

    if (-not $VsInfo) {
        throw "Could not determine Visual Studio generator via vswhere.exe. Install Visual Studio Build Tools or use --generator ninja."
    }

    $major = [int](($VsInfo.installationVersion -split '\.')[0])
    $vsGen = switch ($major) {
        18 { "Visual Studio 18 2026" }
        17 { "Visual Studio 17 2022" }
        16 { "Visual Studio 16 2019" }
        default { throw "Unsupported Visual Studio major version '$major' for CMake VS generator. Use --generator ninja." }
    }
    return @{ Name = $vsGen; IsMultiConfig = $true; ArchArgs = @("-A", "x64") }
}

function Get-CmakeCacheValue {
    param(
        [string]$CacheFile,
        [string]$Key
    )
    if (-not (Test-Path -LiteralPath $CacheFile)) { return $null }
    $escaped = [regex]::Escape($Key)
    $match = Select-String -LiteralPath $CacheFile -Pattern "^${escaped}:[^=]*=(.*)$" | Select-Object -First 1
    if ($match) {
        return $match.Matches[0].Groups[1].Value.Trim()
    }
    return $null
}

function Copy-FileIfChanged {
    param(
        [string]$Source,
        [string]$Destination
    )
    if (Test-Path -LiteralPath $Destination) {
        $srcItem = Get-Item -LiteralPath $Source
        $dstItem = Get-Item -LiteralPath $Destination
        if ($srcItem.Length -eq $dstItem.Length -and $srcItem.LastWriteTimeUtc -eq $dstItem.LastWriteTimeUtc) {
            return
        }
    }
    Copy-Item -LiteralPath $Source -Destination $Destination -Force
}

function Test-DeployedSpeechPlugins {
    param([string]$TargetDir, [string]$BuildConfig)

    $pluginDir = Join-Path $TargetDir "texttospeech"
    $plugins = @(Get-ChildItem -LiteralPath $pluginDir -Filter "*.dll" -ErrorAction SilentlyContinue)
    if (@($plugins | Where-Object { $_.Name -match 'mock' }).Count -gt 0) {
        return $false
    }
    return @($plugins | Where-Object {
        $_.Name -match 'sapi|winrt' -and
        (($BuildConfig -eq "Debug" -and $_.BaseName.EndsWith("d")) -or
         ($BuildConfig -ne "Debug" -and -not $_.BaseName.EndsWith("d")))
    }).Count -gt 0
}

function Deploy-WindowsRuntime {
    param(
        [string]$QtRootPath,
        [string]$ExePath,
        [string]$BridgeExePath,
        [string]$TargetDir,
        [string]$BuildConfig,
        [string]$StampFile,
        [switch]$ForceFullDeploy
    )

    $qtRuntimeFiles = @(
        "Qt6Core.dll",
        "Qt6Gui.dll",
        "Qt6Widgets.dll",
        "Qt6Sql.dll",
        "Qt6Bluetooth.dll",
        "Qt6TextToSpeech.dll",
        "Qt6Multimedia.dll",
        "platforms/qwindows.dll",
        "sqldrivers/qsqlite.dll"
    )
    $expectedStamp = "$QtRootPath|$BuildConfig"
    $canFastDeploy = (-not $ForceFullDeploy) -and (Test-Path -LiteralPath $StampFile) -and (Test-Path -LiteralPath $TargetDir)
    if ($canFastDeploy) {
        $actualStamp = (Get-Content -LiteralPath $StampFile -Raw -ErrorAction SilentlyContinue).Trim()
        if ($actualStamp -ne $expectedStamp) {
            $canFastDeploy = $false
        } else {
            foreach ($relativePath in $qtRuntimeFiles) {
                if (-not (Test-Path -LiteralPath (Join-Path $TargetDir $relativePath))) {
                    $canFastDeploy = $false
                    break
                }
            }
            if (-not (Test-DeployedSpeechPlugins -TargetDir $TargetDir -BuildConfig $BuildConfig)) {
                $canFastDeploy = $false
            }
        }
    }

    if ($canFastDeploy) {
        Write-Info "Updating binaries in $TargetDir (Qt runtime cached)"
        Copy-FileIfChanged -Source $ExePath -Destination (Join-Path $TargetDir "kinetiqo-trainer.exe")
        Copy-FileIfChanged -Source $BridgeExePath -Destination (Join-Path $TargetDir "antplus-bridge.bin")
        return
    }

    $windeployqt = Join-Path $QtRootPath "bin\windeployqt.exe"
    $deployMode = if ($BuildConfig -eq "Debug") { "--debug" } else { "--release" }

    # Stage windeployqt on local %TEMP% first: Qt's windeployqt can fail with
    # spurious file-removal errors when creating plugin subdirectories directly
    # on SMB/network shares (such as mapped drive H:).
    $stageDir = Join-Path $env:TEMP ("kinetiqo-deploy-" + [guid]::NewGuid().ToString("N"))
    New-Item -ItemType Directory -Force -Path $stageDir | Out-Null
    try {
        Write-Info "Deploying Qt runtime into $TargetDir"
        Invoke-Checked "windeployqt" {
            & $windeployqt $deployMode --compiler-runtime --no-translations --no-opengl-sw --no-system-d3d-compiler --dir $stageDir $ExePath
        }

        $speechPluginSource = Join-Path $QtRootPath "plugins\texttospeech"
        $speechPluginTarget = Join-Path $stageDir "texttospeech"
        $speechPlugins = @(Get-ChildItem -LiteralPath $speechPluginSource -Filter "*.dll" |
            Where-Object { $_.Name -match 'sapi|winrt' -and $_.Name -notmatch 'mock' -and
                (($BuildConfig -eq "Debug" -and $_.BaseName.EndsWith("d")) -or
                 ($BuildConfig -ne "Debug" -and -not $_.BaseName.EndsWith("d"))) })
        if ($speechPlugins.Count -eq 0) { throw "Qt speech plugins were not found in $speechPluginSource" }
        New-Item -ItemType Directory -Force -Path $speechPluginTarget | Out-Null
        foreach ($plugin in $speechPlugins) { Copy-Item -LiteralPath $plugin.FullName -Destination $speechPluginTarget -Force }
        Get-ChildItem -LiteralPath $speechPluginTarget -Filter "*mock*.dll" -ErrorAction SilentlyContinue | Remove-Item -Force

        $unusedPlugins = @(
            "generic/qtuiotouchplugin.dll",
            "Qt6Svg.dll",
            "iconengines/qsvgicon.dll",
            "imageformats/qgif.dll",
            "imageformats/qico.dll",
            "imageformats/qjpeg.dll",
            "imageformats/qsvg.dll",
            "sqldrivers/qsqlmimer.dll",
            "sqldrivers/qsqlodbc.dll",
            "sqldrivers/qsqlpsql.dll"
        )
        foreach ($relativePath in $unusedPlugins) {
            $candidate = Join-Path $stageDir $relativePath
            if (Test-Path -LiteralPath $candidate) {
                Remove-Item -LiteralPath $candidate -Force
            }
        }
        Get-ChildItem -LiteralPath $stageDir -Directory -Recurse |
            Sort-Object FullName -Descending |
            Where-Object { @(Get-ChildItem -LiteralPath $_.FullName -Force).Count -eq 0 } |
            Remove-Item -Force

        Copy-Item -LiteralPath $ExePath -Destination (Join-Path $stageDir "kinetiqo-trainer.exe") -Force
        Copy-Item -LiteralPath $BridgeExePath -Destination (Join-Path $stageDir "antplus-bridge.bin") -Force

        New-Item -ItemType Directory -Force -Path $TargetDir | Out-Null
        $prevPreference = $ErrorActionPreference
        $ErrorActionPreference = "Continue"
        try {
            & robocopy.exe $stageDir $TargetDir /MIR /R:3 /W:1 /NFL /NDL /NJH /NJS /NP | Out-Null
            $robocopyExit = $LASTEXITCODE
        } finally {
            $ErrorActionPreference = $prevPreference
        }
        # Robocopy exit codes 0-7 indicate success (copied/extra/mismatched files).
        if ($robocopyExit -ge 8) {
            throw "Failed to mirror deployed runtime to '$TargetDir' (robocopy exit code $robocopyExit)."
        }
    } finally {
        if (Test-Path -LiteralPath $stageDir) {
            Remove-Item -LiteralPath $stageDir -Recurse -Force -ErrorAction SilentlyContinue
        }
    }

    $requiredFiles = @(
        "Qt6Core.dll",
        "Qt6Gui.dll",
        "Qt6Widgets.dll",
        "Qt6Sql.dll",
        "Qt6Bluetooth.dll",
        "Qt6TextToSpeech.dll",
        "Qt6Multimedia.dll",
        "platforms/qwindows.dll",
        "sqldrivers/qsqlite.dll",
        "kinetiqo-trainer.exe",
        "antplus-bridge.bin"
    )
    foreach ($relativePath in $requiredFiles) {
        if (-not (Test-Path -LiteralPath (Join-Path $TargetDir $relativePath))) {
            throw "Deployed package is missing required runtime file: $relativePath"
        }
        if (-not (Test-DeployedSpeechPlugins -TargetDir $TargetDir -BuildConfig $BuildConfig)) {
            throw "Deployed package is missing a matching production SAPI/WinRT speech plugin or contains a mock plugin."
        }
    }
    if (-not [string]::IsNullOrWhiteSpace($StampFile)) {
        Set-Content -LiteralPath $StampFile -Value $expectedStamp -NoNewline
    }
}

$rootDir = $PSScriptRoot
Push-Location $rootDir
try {
    Write-Host ""
    Write-Host (([string][char]0x2501 * 3) + " [TARGET: windows-x64] " + ([string][char]0x2501 * 54)) -ForegroundColor Cyan
    $pythonInfo = $null
    $getPython = {
        if ($null -eq $script:cachedPython) {
            $script:cachedPython = Find-Python
        }
        return $script:cachedPython
    }
    $script:cachedPython = $null

    $repoBuildPath = if ([System.IO.Path]::IsPathRooted($BuildDir)) { $BuildDir } else { Join-Path $rootDir $BuildDir }
    $buildPath = $repoBuildPath
    if (-not $BuildDirSet) {
        $isNetworkRoot = $rootDir.StartsWith("\\")
        if (-not $isNetworkRoot) {
            $pathRoot = [System.IO.Path]::GetPathRoot($rootDir)
            if (-not [string]::IsNullOrWhiteSpace($pathRoot)) {
                try {
                    $isNetworkRoot = ([System.IO.DriveInfo]::new($pathRoot).DriveType -eq [System.IO.DriveType]::Network)
                } catch {
                    $isNetworkRoot = $false
                }
            }
        }
        if ($isNetworkRoot) {
            $sha = [System.Security.Cryptography.SHA256]::Create()
            try {
                $hashBytes = $sha.ComputeHash([System.Text.Encoding]::UTF8.GetBytes($rootDir.ToLowerInvariant()))
                $repoHash = ([BitConverter]::ToString($hashBytes, 0, 4)).Replace("-", "").ToLowerInvariant()
            } finally {
                $sha.Dispose()
            }
            $localBase = if (-not [string]::IsNullOrWhiteSpace($env:LOCALAPPDATA)) { $env:LOCALAPPDATA } else { [System.IO.Path]::GetTempPath() }
            $buildPath = Join-Path $localBase "kinetiqo-trainer\build-$repoHash"
            Write-Info "Network workspace detected; using local build directory: $buildPath"
        }
    }
    $packagePath = if ([System.IO.Path]::IsPathRooted($PackageDir)) { $PackageDir } else { Join-Path $rootDir $PackageDir }

    if ($Clean) {
        foreach ($dirToClean in @($buildPath, $repoBuildPath) | Select-Object -Unique) {
            if (Test-Path -LiteralPath $dirToClean) {
                Write-Info "Cleaning $dirToClean"
                Remove-Item -LiteralPath $dirToClean -Recurse -Force
            }
        }
        if (Test-Path -LiteralPath $packagePath) {
            Write-Info "Cleaning $packagePath"
            Remove-Item -LiteralPath $packagePath -Recurse -Force
        }
    }

    $cacheFile = Join-Path $buildPath "CMakeCache.txt"
    $resolvedVersion = $null
    if ([string]::IsNullOrWhiteSpace($Version) -and -not $Clean -and -not $Zip) {
        $cachedVersion = Get-CmakeCacheValue -CacheFile $cacheFile -Key "KINETIQO_TRAINER_VERSION"
        $baseVerRaw = (Get-Content -LiteralPath (Join-Path $rootDir "version_app.txt") -TotalCount 1).Trim()
        if (-not [string]::IsNullOrWhiteSpace($cachedVersion) -and ($baseVerRaw -match '^(\d+\.\d+)')) {
            $expectedPrefix = "$($Matches[1])."
            if ($cachedVersion.StartsWith($expectedPrefix)) {
                $resolvedVersion = $cachedVersion
            }
        }
    }
    if ([string]::IsNullOrWhiteSpace($resolvedVersion)) {
        $python = & $getPython
        $versionArgs = @("development/update_version.py", "--print-version")
        if (-not [string]::IsNullOrWhiteSpace($Version)) {
            $versionArgs += @("--version", $Version)
        }
        $resolvedVersion = (& $python.Executable @($python.PrefixArgs) @versionArgs).Trim()
        if ($LASTEXITCODE -ne 0 -or [string]::IsNullOrWhiteSpace($resolvedVersion)) {
            throw "Failed to resolve application version via development/update_version.py."
        }
    }
    Write-Info "Build version: $resolvedVersion"

    $envCacheFile = Join-Path $buildPath ".msvc-env-cache.json"
    $vsInfo = Import-VisualStudioEnvironment -EnvCacheFile $envCacheFile -ForceRefresh:$Clean

    if (-not (Get-Command cmake.exe -ErrorAction SilentlyContinue)) {
        throw "CMake was not found. Install CMake or Visual Studio's CMake component."
    }

    $resolvedQtRoot = $null
    if ([string]::IsNullOrWhiteSpace($QtRoot)) {
        $cachedQt = Get-CmakeCacheValue -CacheFile $cacheFile -Key "CMAKE_PREFIX_PATH"
        $resolvedQtRoot = Test-QtRoot $cachedQt
    }
    if (-not $resolvedQtRoot) {
        $pythonForQt = if ($Bootstrap) { & $getPython } else { $null }
        $resolvedQtRoot = Ensure-QtRoot -ExplicitRoot $QtRoot -RepoRoot $rootDir -PythonInfo $pythonForQt -AllowBootstrap:$Bootstrap
    }
    Write-Info "Using Qt 6 kit: $resolvedQtRoot"

    $pngPath = Join-Path $rootDir "packaging\kinetiqo-trainer.png"
    $icoPath = Join-Path $rootDir "packaging\kinetiqo-trainer.ico"
    if (-not (Test-Path -LiteralPath $icoPath) -or ((Get-Item -LiteralPath $icoPath).LastWriteTimeUtc -lt (Get-Item -LiteralPath $pngPath).LastWriteTimeUtc)) {
        $pythonForIcon = & $getPython
        Ensure-WindowsIcon -RepoRoot $rootDir -PythonInfo $pythonForIcon -AllowBootstrap:$Bootstrap
    }

    $bridgeReleaseExe = Join-Path $rootDir "antplus-bridge\target\release\antplus-bridge.exe"
    $bridgeNeedsBuild = $Clean -or -not (Test-Path -LiteralPath $bridgeReleaseExe)
    if (-not $bridgeNeedsBuild) {
        $bridgeExeTime = (Get-Item -LiteralPath $bridgeReleaseExe).LastWriteTimeUtc
        $bridgeInputs = @(
            (Join-Path $rootDir "antplus-bridge\Cargo.toml"),
            (Join-Path $rootDir "antplus-bridge\Cargo.lock")
        ) + @(Get-ChildItem -LiteralPath (Join-Path $rootDir "antplus-bridge\src") -Filter "*.rs" -Recurse -File | ForEach-Object { $_.FullName })
        foreach ($inputFile in $bridgeInputs) {
            if ((Test-Path -LiteralPath $inputFile) -and ((Get-Item -LiteralPath $inputFile).LastWriteTimeUtc -gt $bridgeExeTime)) {
                $bridgeNeedsBuild = $true
                break
            }
        }
    }

    if ($bridgeNeedsBuild) {
        Ensure-RustToolchain -AllowBootstrap:$Bootstrap
        if (-not $SkipTests) {
            Write-Info "Testing ANT+ bridge"
            Invoke-Checked "cargo test" {
                cargo test --locked --manifest-path antplus-bridge/Cargo.toml
            }
        }

        Write-Info "Building ANT+ bridge (release)"
        Invoke-Checked "cargo build" {
            cargo build --locked --release --manifest-path antplus-bridge/Cargo.toml
        }
    } else {
        Write-Info "ANT+ bridge is up to date (skipping cargo build)"
    }

    $cmakeGen = Resolve-CmakeGenerator -BuildPath $buildPath -RequestedGenerator $Generator -VsInfo $vsInfo
    $needsConfigure = $Clean -or -not (Test-Path -LiteralPath $cacheFile)
    if (-not $needsConfigure) {
        $cachedPrefix = Get-CmakeCacheValue -CacheFile $cacheFile -Key "CMAKE_PREFIX_PATH"
        $cachedVer = Get-CmakeCacheValue -CacheFile $cacheFile -Key "KINETIQO_TRAINER_VERSION"
        $cachedType = Get-CmakeCacheValue -CacheFile $cacheFile -Key "CMAKE_BUILD_TYPE"
        $genFile = if ($cmakeGen.IsMultiConfig) { Join-Path $buildPath "KinetiqoTrainer.sln" } else { Join-Path $buildPath "build.ninja" }
        if (-not (Test-Path -LiteralPath $genFile) -or
            $cachedPrefix -ne $resolvedQtRoot -or
            $cachedVer -ne $resolvedVersion -or
            (-not $cmakeGen.IsMultiConfig -and $cachedType -ne $Config)) {
            $needsConfigure = $true
        }
    }

    if ($needsConfigure) {
        Write-Info "Configuring Kinetiqo Trainer ($Config, generator: $($cmakeGen.Name))"

        $configureArgs = @(
            "-S", $rootDir,
            "-B", $buildPath,
            "-G", $cmakeGen.Name
        ) + $cmakeGen.ArchArgs + @(
            "-DCMAKE_PREFIX_PATH=$resolvedQtRoot",
            "-DKINETIQO_TRAINER_VERSION=$resolvedVersion"
        )
        if (-not $cmakeGen.IsMultiConfig) {
            $configureArgs += "-DCMAKE_BUILD_TYPE=$Config"
        }
        Invoke-Checked "CMake configure" {
            cmake @configureArgs
        }
    } else {
        Write-Info "CMake cache is current (skipping reconfigure)"
    }

    Write-Info "Compiling Kinetiqo Trainer ($Config, jobs: $Jobs)"
    $buildArgs = @("--build", $buildPath, "--parallel", "$Jobs")
    if ($cmakeGen.IsMultiConfig) {
        $buildArgs += @("--config", $Config)
    }
    Invoke-Checked "CMake build" {
        cmake @buildArgs
    }

    if (-not $SkipTests) {
        # The C++ test executables run before windeployqt. Add this Qt kit's
        # DLL directory so Windows can load Qt6Core/Gui/Sql/etc. when CTest
        # starts each test process (otherwise Windows reports 0xc0000135).
        $qtBin = Join-Path $resolvedQtRoot "bin"
        if ($env:PATH -notlike "*$qtBin*") {
            $env:PATH = "$qtBin;$env:PATH"
        }
        $env:QT_PLUGIN_PATH = Join-Path $resolvedQtRoot "plugins"

        Write-Info "Running C++ test suite (CTest)"
        Invoke-Checked "CTest" {
            ctest --test-dir $buildPath -C $Config --output-on-failure
        }
    }

    $exeCandidates = if ($cmakeGen.IsMultiConfig) {
        @((Join-Path $buildPath "$Config\kinetiqo-trainer.exe"), (Join-Path $buildPath "kinetiqo-trainer.exe"))
    } else {
        @((Join-Path $buildPath "kinetiqo-trainer.exe"), (Join-Path $buildPath "$Config\kinetiqo-trainer.exe"))
    }
    $exePath = $exeCandidates | Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
    if (-not $exePath) {
        throw "Compiled executable not found in '$buildPath'."
    }

    $bridgeExe = Join-Path $buildPath "antplus-bridge.exe"
    if (-not (Test-Path -LiteralPath $bridgeExe)) {
        $bridgeExe = $bridgeReleaseExe
    }
    if (-not $SkipTests -and $bridgeNeedsBuild) {
        Write-Info "Running ANT+ bridge self-test"
        Invoke-Checked "ANT+ bridge self-test" {
            & $bridgeExe --self-test
        }
    }

    $launchExe = $exePath
    if (-not $SkipDeploy) {
        $deployStamp = Join-Path $buildPath ".deploy-stamp"
        Deploy-WindowsRuntime `
            -QtRootPath $resolvedQtRoot `
            -ExePath $exePath `
            -BridgeExePath $bridgeExe `
            -TargetDir $packagePath `
            -BuildConfig $Config `
            -StampFile $deployStamp `
            -ForceFullDeploy:($ForceDeploy -or $Clean -or $Zip)
        $launchExe = Join-Path $packagePath "kinetiqo-trainer.exe"
    }

    if ($Zip) {
        $zipPath = Join-Path $rootDir "kinetiqo-trainer-windows-x64-$resolvedVersion.zip"
        Write-Info "Creating portable archive: $zipPath"
        Compress-Archive -Path (Join-Path $packagePath "*") -DestinationPath $zipPath -Force
    }

    Write-Host "[SUCCESS] " -ForegroundColor Green -NoNewline
    Write-Host "Build succeeded: $launchExe"
    # Robocopy uses exit codes 0-7 for successful copies. Clear its non-zero
    # success code so GitHub Actions does not mark this completed build as failed.
    $global:LASTEXITCODE = 0

    if ($Run) {
        if ($SkipDeploy) {
            $qtBin = Join-Path $resolvedQtRoot "bin"
            if ($env:PATH -notlike "*$qtBin*") {
                $env:PATH = "$qtBin;$env:PATH"
            }
        }
        Write-Info "Starting Kinetiqo Trainer..."
        Start-Process -FilePath $launchExe -WorkingDirectory (Split-Path -Parent $launchExe)
    }
}
finally {
    Pop-Location
}
