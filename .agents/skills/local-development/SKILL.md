---
name: local-development
description: >-
  Local development workflow for compiling and running Kinetiqo Trainer on Windows.
  Builds in WSL, then extracts and runs the executable on Windows host.
---

# Local Development Workflow

Build + run Kinetiqo Trainer from Windows host at `c:\Users\lhota\WORKING\kinetiqo-trainer`

## Prerequisites

- WSL (Windows Subsystem for Linux) with Ubuntu installed
- Project cloned at: `c:\Users\lhota\WORKING\kinetiqo-trainer`
- Accessible in WSL at: `/mnt/c/Users/lhota/WORKING/kinetiqo-trainer`
- All build tools are already installed in the docker image as part of the build script.
- Windows PowerShell for extraction and execution

---

## Trigger Keywords

Write any of these to automatically follow the full workflow:
- **"build + run windows"**
- **"build and run windows"**
- **"compile and run windows"**
- **"c&r windows"**

---

## Automated Workflow

When you request "build + run windows", the system executes:

### Step 1: Activate WSL and Build

```bash
wsl -d Ubuntu bash -c "cd /mnt/c/Users/lhota/WORKING/kinetiqo-trainer && rm -rf dist && ./build.sh windows-x64"
```

**What happens:**
- WSL activates Ubuntu environment
- Navigates to project directory (accessible as `/mnt/c/Users/...` in WSL)
- Removes old build artifacts: `rm -rf dist`
- Runs the core build command: `./build.sh windows-x64`
- Uses Docker to compile for Windows x64
- Outputs ZIP at: `dist/windows-x64/kinetiqo-trainer-windows-x64-VERSION.zip`

**Build timing:**
- First build: 15-30 minutes (Docker image pull + full compile)
- Subsequent builds: 5-10 minutes (cached Docker + incremental compile)

### Step 2: Extract and Run (PowerShell)

Do not run any tests during the local development workflow. Once the build completes:

```powershell
# Navigate to project
cd c:\Users\lhota\WORKING\kinetiqo-trainer

# Extract the latest ZIP into a new folder under dist\windows-x64
$zipFile = Get-ChildItem dist\windows-x64\kinetiqo*.zip | Sort-Object LastWriteTime -Descending | Select-Object -First 1
$extractDir = Join-Path "c:\Users\lhota\WORKING\kinetiqo-trainer\dist\windows-x64" ("run-" + (Get-Date -Format "yyyyMMdd-HHmmss"))
Expand-Archive -Path $zipFile.FullName -DestinationPath $extractDir -Force

# Find and run the executable once persistently (use -Wait in a single daemon task so it stays alive)
$exe = Get-ChildItem -Path $extractDir -Recurse -Filter kinetiqo-trainer.exe | Select-Object -First 1
Start-Process -FilePath $exe.FullName -WorkingDirectory $exe.DirectoryName -Wait
```

---

## Manual Step-by-Step (If Needed)

### On Windows (PowerShell)

1. **Commit your changes:**
   ```powershell
   cd c:\Users\lhota\WORKING\kinetiqo-trainer
   git add .
   git commit -m "Your message"
   ```

2. **Activate WSL and build:**
   ```powershell
   wsl -d Ubuntu bash -c "cd /mnt/c/Users/lhota/WORKING/kinetiqo-trainer && rm -rf dist && ./build.sh windows-x64"
   ```
   ⏱️ Wait for completion (~5-30 minutes)

3. **Back in PowerShell, extract the ZIP into a new folder under `dist\windows-x64` (skip running tests):**
   ```powershell
   cd c:\Users\lhota\WORKING\kinetiqo-trainer

   # Find latest ZIP
   $zip = Get-ChildItem dist\windows-x64\kinetiqo*.zip | Sort-Object LastWriteTime -Descending | Select-Object -First 1
   $extractDir = Join-Path "c:\Users\lhota\WORKING\kinetiqo-trainer\dist\windows-x64" ("run-" + (Get-Date -Format "yyyyMMdd-HHmmss"))

   # Extract
   Expand-Archive -Path $zip.FullName -DestinationPath $extractDir -Force
   ```

4. **Run the executable (with `-WorkingDirectory` and verify it is running):**
   ```powershell
   # Find exe
   $exe = Get-ChildItem -Path $extractDir -Recurse -Filter kinetiqo-trainer.exe | Select-Object -First 1

   # Execute
   Start-Process -FilePath $exe.FullName -WorkingDirectory $exe.DirectoryName
   Start-Sleep -Seconds 2
   Get-Process -Name kinetiqo-trainer -ErrorAction SilentlyContinue | Format-Table Id, ProcessName, Path
   ```

---

## Core Build Command

**The heart of the workflow:**

```bash
./build.sh windows-x64
```

**What it does:**
- Invokes Docker builder with cross-compilation toolchain
- Runs CMake to configure Windows x64 build
- Compiles all C++ sources and Qt resources
- Packages complete runtime (Qt DLLs, plugins, dependencies)
- Outputs portable ZIP: `dist/windows-x64/kinetiqo-trainer-windows-x64-[VERSION].zip`

Note: Do not run any test executables during local development build-and-run.

---

## Troubleshooting

### Build fails in WSL

```bash
# Check Docker is running
docker ps

# Verify project path is accessible
cd /mnt/c/Users/lhota/WORKING/kinetiqo-trainer && ls -la

# Check build log for errors
tail -100 build.log | grep -i error

# Restart Docker and retry
docker restart $(docker ps -q)
./build.sh windows-x64
```

### ZIP not found after build completes

```bash
# Verify build completed successfully
ls -lh ./dist/windows-x64/kinetiqo*.zip

# If not found, check for CMake/compiler errors
tail -200 build.log | grep -i "error\|failed"

# Ensure sufficient disk space
df -h /mnt/c/Users/lhota/WORKING/kinetiqo-trainer
```

### Extraction fails on Windows

```powershell
# Verify ZIP exists
Get-ChildItem c:\Users\lhota\WORKING\kinetiqo-trainer\dist\windows-x64\kinetiqo*.zip

# Try extracting with verbose output
$zip = Get-ChildItem c:\Users\lhota\WORKING\kinetiqo-trainer\dist\windows-x64\kinetiqo*.zip | Select-Object -First 1
Expand-Archive -Path $zip.FullName -DestinationPath c:\Users\lhota\WORKING\kinetiqo-trainer -Verbose -Force
```

### Executable crashes on Windows

```powershell
# Run with error output visible
cd c:\Users\lhota\WORKING\kinetiqo-trainer
$exe = Get-ChildItem -Recurse -Filter kinetiqo-trainer.exe | Select-Object -First 1
& $exe.FullName 2>&1 | Out-String

# Common issues:
# - Missing Qt DLLs (verify folder has all files extracted)
# - Windows version incompatible (requires Windows 10+)
# - Corrupted download (re-extract from ZIP)
```

---

## Project Structure

```
c:\Users\lhota\WORKING\kinetiqo-trainer\     ← Windows working directory
├── src/                                      ← Source code
├── build.sh                                  ← Build script
├── CMakeLists.txt                           ← CMake configuration
├── resources.qrc                            ← Qt resource file
├── design/                                   ← Design assets
│   └── white/                               ← Icons
├── dist/                                     ← Build output (created by build.sh)
│   └── windows-x64/
│       ├── kinetiqo-trainer-windows-x64-VERSION.zip  ← Portable package
│       └── VERSION/
│           ├── runtime/                     ← Qt DLLs, plugins, fonts
│           ├── tests/                       ← Unit tests
│           └── reports/                     ← Build metadata
└── .git/                                     ← Git repository
```

---

## Build Output Details

**What ./build.sh windows-x64 creates in dist/windows-x64/:**

```
kinetiqo-trainer-windows-x64-1.2.devel+HASH.zip     ← Use this!
├── kinetiqo-trainer/
│   ├── kinetiqo-trainer.exe                        ← Main executable
│   ├── Qt6*.dll                                    ← Qt runtime (6.x)
│   ├── platforms/qwindows.dll                      ← Windows platform plugin
│   ├── styles/                                     ← UI style plugins
│   ├── texttospeech/                               ← TTS plugins
│   ├── multimedia/                                 ← Multimedia plugins
│   └── antplus-bridge.bin                          ← ANT+ helper
```

**Package size:**
- ZIP: 150-250 MB (compressed, includes all dependencies)
- Extracted: 400-600 MB (ready to run)

---

## Performance Tips

### Faster Rebuilds

1. **Docker caching**: First build pulls image (~5-15 min), subsequent builds reuse it (~5-10 min)
2. **Incremental compilation**: CMake caches compiled objects between runs
3. **Parallel compilation**: Build uses all available CPU cores automatically

### WSL Terminal Setup

Keep two terminals open for efficiency:

```
Terminal 1 (PowerShell on Windows):
  c:\Users\lhota\WORKING\kinetiqo-trainer>  ← Edit code, extract, run exe

Terminal 2 (WSL Ubuntu):
  $ cd /mnt/c/Users/lhota/WORKING/kinetiqo-trainer  ← Monitor build, run build.sh
```

### Alias for Quick Builds (in WSL ~/.bashrc)

```bash
alias buildwin='cd /mnt/c/Users/lhota/WORKING/kinetiqo-trainer && rm -rf dist && ./build.sh windows-x64'
alias checkbuild='cd /mnt/c/Users/lhota/WORKING/kinetiqo-trainer && ls -lh dist/windows-x64/kinetiqo*.zip'
```

---

## Success Indicators

✅ **Build completed when you see:**
```
#80 exporting to oci image format
#80 DONE 1.2s

Successfully built kinetiqo-trainer-windows-x64-1.2.devel+HASH.zip
```

✅ **Windows extraction successful:**
```
c:\Users\lhota\WORKING\kinetiqo-trainer\kinetiqo-trainer\kinetiqo-trainer.exe exists
All Qt DLLs present in same directory
```

✅ **Application launch successful:**
```
Fullscreen window opens immediately
Black background with cyan accent visible
Home screen loads in <2 seconds
CPU usage drops to idle after startup
```

---

## Testing After Build

After running the executable, verify:

- ✅ Application opens fullscreen
- ✅ Ambient morphing background visible
- ✅ Home screen shows Workouts & Activities cards
- ✅ All header buttons responsive (User, Integrations, Device Setup, Appearance, Setup, Quit)
- ✅ Appearance button opens new Appearance screen
- ✅ Color pickers and opacity sliders work
- ✅ Settings persist across app restarts

---

## Environment Variables

No special environment setup required. The build script handles:
- Cross-compilation toolchain selection
- Qt discovery and configuration
- CMake cache management
- Docker image pulling and building
- Test execution and packaging


