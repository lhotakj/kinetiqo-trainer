# Minimal native Windows build bootstrap

## Status and decision

**Status: superseded/not implemented.** This document described a future extension
of `build.ps1` (since removed in favor of the unified Docker cross-builder `./build.sh windows-x64`).
See [BUILDING.md](../docs/BUILDING.md) for the currently supported instructions.

Use a native Windows x64 build with standalone Microsoft C++ Build Tools, a
compatible Windows SDK, and Ninja. Do not require the Visual Studio IDE. Keep
other bootstrap dependencies in a managed cache wherever practical.

The distinction is important:

- **No Visual Studio IDE:** the goal of this proposal; no IDE installation,
  editor integration, or Visual Studio solution generator is necessary.
- **No Microsoft build tools:** not the goal. The existing Qt MSVC kit and Rust
  MSVC target still need a compatible compiler, linker, libraries, and SDK.
- **Everything portable inside the repository:** not promised. Microsoft Build
  Tools and the Windows SDK are installed products with servicing, licensing,
  possible elevation, and possible restart requirements.

This is the smallest low-risk change to the existing Windows toolchain, not a
claim that MSVC is the only possible way to compile the application.

## Goals

1. A developer can start from Windows without the Visual Studio IDE and use one
   bootstrap entry point to obtain missing build dependencies.
2. Reuse compatible installations before downloading or installing anything.
3. Install only the Microsoft components needed for the Windows x64 target.
4. Pin bootstrap-managed tool versions and make repeated runs idempotent.
5. Avoid permanent global PATH changes and unnecessary administrator access.
6. Preserve the existing build, tests, Qt deployment, portable ZIP, and launch
   workflows.
7. Keep network-workspace support and actionable failure diagnostics.

### Non-goals

- Replacing the Qt/MSVC ABI or migrating the bridge to the Rust GNU target.
- Building Windows packages inside the existing Linux Docker builder.
- Requiring Docker Desktop, WSL2, an IDE, Chocolatey, Scoop, winget, or uv.
- Installing all C++ workloads, optional Qt modules, or Rust development tools.
- Guaranteeing a completely offline first run or zero system-level changes.
- Automatically accepting third-party licenses without informing the user.

## Current implementation baseline

At the time of writing, `build.ps1`:

- Finds an existing Visual Studio/Build Tools installation using `vswhere.exe`
  and initializes its environment through `VsDevCmd.bat` when needed.
- Can use Ninja or a Visual Studio generator. Ninja is a build executor, not a
  replacement for the compiler, linker, or Windows SDK.
- Does not install missing Microsoft C++ Build Tools or a standalone CMake.
- Can bootstrap Rust, Qt, and Pillow, but needs an available Python interpreter
  for parts of the bootstrap/version-resolution flow.
- Uses Rust `1.100.1` and Qt `6.12.1`, with the Qt `win64_msvc2022_64` kit and
  `qtconnectivity`, `qtspeech`, and `qtmultimedia` modules in its bootstrap paths.
- Requires CMake 3.25 or newer according to the current project configuration.
- Stores bootstrapped Qt under `.cache\qt`; Rust normally uses the user's
  `.cargo` and `.rustup` locations.
- Caches MSVC environment changes in `.msvc-env-cache.json` and deployment
  identity in `.deploy-stamp`, both under the selected build directory.
- Redirects the default CMake build directory to a local application-data
  directory when the workspace is on a network drive, unless a build directory
  was explicitly supplied.
- Stages full Qt deployment under local temporary storage before mirroring it
  to the package directory, avoiding known network-share deployment failures.

The Rust version source of truth is
[rust-toolchain.toml](../rust-toolchain.toml). Implementation should reconcile
duplicated pins rather than introduce another independently maintained copy.
The versions above describe the current baseline, not a promise that those
versions remain the desired bootstrap defaults forever.

## Dependency set

| Dependency | Minimum scope | Acquisition and location |
| --- | --- | --- |
| Microsoft C++ toolchain | Compatible host-x64/target-x64 MSVC compiler, linker, headers, and libraries | Reuse installed tools or install standalone Build Tools |
| Windows SDK | One compatible SDK with headers, import libraries, resource compiler, and required build tools | Reuse or install through the Microsoft installer |
| CMake | Pinned release meeting the project minimum | Verified standalone archive in managed cache |
| Ninja | Pinned Windows x64 release | Verified standalone archive in managed cache |
| Python | Pinned compatible Python 3, with working package installation and virtual environments | Reuse supported interpreter or provision a managed interpreter |
| Python packages | aqtinstall and Pillow, plus resolved dependencies | Dedicated virtual environment with reproducible dependency metadata |
| Qt | MSVC x64 base kit plus connectivity, speech, and multimedia | aqtinstall into managed Qt cache |
| Rust | Repository-pinned toolchain, minimal profile, MSVC x64 target | rustup; reuse compatible toolchain or provision managed storage |
| Git | Command-line client if acquisition uses Git-backed package/crate sources | Reuse or provision a verified portable distribution |

Git must not be overlooked: the current aqtinstall pin is a Git URL and the
bridge has a Git dependency. If the aqtinstall source is replaced with an
immutable downloadable artifact, verify its digest and retain provenance.
Cargo's ability to fetch some repositories internally does not make every Git
CLI use in the bootstrap disappear.

### Microsoft component selection

- Select a supported Build Tools release whose MSVC toolset is compatible with
  the chosen Qt binaries and Rust MSVC target. Prefer the toolset corresponding
  to the current Qt MSVC 2022 kit unless a newer combination is validated.
- Specify the supported individual compiler/toolset component and one Windows
  SDK component explicitly. Verify their actual component IDs against the
  selected installer channel during implementation.
- Do not blindly request a full workload with all recommended/optional items.
- Exclude the IDE, ATL/MFC, C++/CLI, profiling, sanitizers, ARM toolchains, test
  adapters, and IDE CMake integration unless a proven requirement emerges.
- Do not install Microsoft's bundled CMake/Ninja just to obtain those executables;
  use the smaller standalone distributions.
- Report download/cache/install disk estimates from the selected package set.
  Avoid promising a fixed footprint: SDK and installer servicing sizes vary.

Reusing an existing full IDE installation remains supported, but installing one
must never be necessary for this bootstrap.

## Storage and environment

Suggested logical cache layout:

- `downloads`: verified archives and installer payload metadata.
- `tools\cmake`, `tools\ninja`, `tools\python`, `tools\git`: managed tools.
- `python-env`: bootstrap Python virtual environment.
- `qt`: versioned Qt installations, retaining compatibility with `.cache\qt`.
- `rustup`, `cargo`: optional isolated Rust toolchains and Cargo caches.
- `state`: installation receipts, dependency manifest identity, and logs.

For a local workspace, the default can be a repository `.cache` directory.
For UNC/mapped-network workspaces, prefer a repository-keyed directory under
`LOCALAPPDATA` for managed executables, Python environments, Rust artifacts, and
build intermediates. Reuse an existing valid Qt cache where safe rather than
redownloading it solely to change layout.

The bridge's current `antplus-bridge\target` location also needs attention:
redirecting only CMake does not move Cargo outputs off the network. A future
`CARGO_TARGET_DIR` must be propagated consistently to build, test, executable
discovery, and any CMake bridge-copy rules.

Use process-scoped PATH entries. Set `CARGO_HOME` and `RUSTUP_HOME` only when
managed Rust storage is selected; do not silently hide a working user toolchain.
Never change the user's default Rust toolchain just to build this repository.
Restore temporary environment changes on exit, including when invoked from an
existing PowerShell session.

`--clean` should continue to clean build/package outputs, not tool installations
or download caches. Any future cache-removal operation must be explicit, bounded
to owned paths, and distinct from uninstalling Microsoft products.

## Proposed entry point and bootstrap sequence

Keep `build.ps1 --bootstrap` as the public entry point. Its expanded behavior
below is proposed; it is not available merely because this document exists.
Normal builds without `--bootstrap` must not install system components.

1. **Parse and validate arguments.** Preserve existing options and reject unsafe
   path combinations before deletion or installation. Help must work offline.
2. **Perform a PowerShell-only preflight.** Detect Windows/architecture, writable
   locations, disk space, network/proxy configuration, and available tools.
   This stage cannot depend on Python, CMake, or MSVC already being installed.
3. **Resolve pinned metadata.** Load a versioned bootstrap manifest defining
   tool versions, expected digests, Microsoft channel/component selection, and
   the Qt kit/modules. Derive Rust requirements from the repository toolchain.
4. **Choose cache/build locations.** Apply local/network-workspace policy before
   constructing environment caches or invoking any build tool.
5. **Present the plan.** Identify reused tools, downloads, system installations,
   license implications, and any elevation requirement. An unattended mode must
   have explicit consent semantics; do not invent silent acceptance defaults.
6. **Provision the tooling foundation.** Obtain managed Python and Git if needed,
   then the Python virtual environment, CMake, and Ninja. Validate each executable
   before registering it as usable. Do not assume the stock embeddable Python ZIP
   supports pip/venv without additional work; choose a validated distribution.
7. **Provision Microsoft components if missing.** Use the official signed
   installer with explicit minimal components, logging, wait, quiet/passive, and
   no-restart settings. Elevate only this installation step, not the whole build.
8. **Initialize the compiler environment.** Discover the selected standalone
   installation, run its supported developer-environment initializer, and verify
   x64 compiler/linker/SDK resolution. Reuse a suitable existing developer shell.
9. **Provision Qt and Rust.** Reuse compatible installations or install the pinned
   kit/toolchain. Install only required Qt modules and the Rust minimal profile.
10. **Run pre-build probes.** Compile/link a tiny x64 C++ program, compile a Windows
    resource, check Rust target/linking availability, and validate Qt package and
    deployment tool discovery. Cache success against the toolchain identity.
11. **Execute the existing pipeline.** Resolve the application version, generate
    the icon if needed, build/test the bridge and GUI, run deployment validation,
    and optionally archive or launch according to the supplied options.

The ordering must fix the current dependency loop: a fresh machine cannot be
asked to run Python version resolution before bootstrap has made Python usable.

### Generator compatibility

Use standalone Ninja by default for fresh bootstrap-managed build directories.
Continue honoring existing explicit generator options where supported. Never
silently reuse a Visual Studio CMake cache as a Ninja build directory: preserve
its generator or explain how to choose a new directory/clean it safely.

The Microsoft environment importer should not require the IDE. Its fallback for
an already configured toolchain must validate both compiler/linker and SDK tools,
not merely the presence of `cl.exe`.

## Security, licensing, and reproducibility

- Fetch over HTTPS from official or explicitly approved upstream sources.
- Verify fixed artifacts against reviewed SHA-256 digests before extraction or
  execution. Check Authenticode signatures and expected publishers for Microsoft
  installers; signature verification complements, rather than replaces, pinning.
- A mutable Microsoft channel URL is not a reproducible pin. Record installer,
  channel, component, and actual installed toolset/SDK versions; use supported
  fixed-version/layout mechanisms where available and document servicing limits.
- Validate archive extraction paths and never execute partial downloads.
- Use temporary files plus atomic completion markers. Receipts alone do not
  prove an installation is healthy; verify actual files and executable versions.
- Pin Python dependencies and their distribution hashes where practical. The
  current Git-pinned aqtinstall installation is not itself a complete lock of all
  transitive Python dependencies.
- Preserve Cargo's locked dependency workflow and record Qt package provenance.
- Describe Microsoft, Qt, Python, Rust, and packaged third-party license terms.
  Qt acquisition must remain consistent with the project's distribution model.
- Do not bypass certificate validation or log credentials, proxy passwords,
  access tokens, or the complete process environment.
- Support ordinary proxy settings and explain restricted-network failures.

## Recovery and incremental behavior

| Situation | Expected behavior |
| --- | --- |
| Compatible tools already installed | Reuse them; no redundant installation or elevation |
| Bootstrap not requested | Report missing tools and the bootstrap command; do not install |
| User cannot elevate | Stop before Microsoft installation; explain administrator provisioning |
| Installer requests restart | Recognize documented success/restart codes, report restart requirement, and avoid continuing with an unusable toolchain |
| Download interrupted or digest fails | Do not execute it; discard/quarantine partial data and allow a safe retry |
| One dependency fails | Retain verified completed work and resume idempotently next time |
| Cache is stale or corrupted | Revalidate only affected entries and rebuild them |
| Concurrent bootstrap runs | Lock shared mutations and avoid half-written receipts/installations |
| Toolchain/SDK is updated externally | Invalidate compiler environment and probe caches |
| Existing CMake generator differs | Preserve it or require explicit migration/new directory |
| Offline with complete cache | Reuse cached dependencies where upstream tools permit |
| Offline with missing payloads | List missing artifacts; fail without claiming offline support |
| Deployment or tests fail | Preserve diagnostics and return a nonzero result |

Cache identity should include architecture, selected installation path, compiler
and SDK versions, initializer identity, and bootstrap schema version. Checking
only `VsDevCmd.bat` modification time is insufficient for robust SDK/toolset
updates. Avoid caching unrelated environment variables or secrets.

Handle each native command's exit code independently. In particular, do not let
a later successful command hide an earlier failed install, and preserve the
existing special handling for successful nonzero Robocopy exit codes.

## Build, test, and deployment preservation

- Preserve Release/Debug and existing packaging switches.
- Ensure Qt DLL/plugin paths are available for tests before deployment.
- Preserve bridge unit tests, CTest, and the bridge self-test; clearly report
  skipped stages. For acceptance validation, force a fresh bridge build so
  incremental shortcuts cannot hide unexecuted tests.
- Ensure bridge output discovery follows any managed Cargo target directory.
- Verify actual configuration-specific Qt DLL names: Debug libraries/plugins
  can have a `d` suffix. Do not copy Release-only deployment assumptions into
  the new bootstrap's validation.
- Validate production SAPI/WinRT speech plugins and reject mock speech plugins.
- Preserve local deployment staging and required runtime-file checks.
- Test the portable package independently of compiler/Qt directories on PATH.
  A successful launch on the developer machine alone does not establish that
  the archive contains all required runtime dependencies.

## Implementation stages

1. **Foundation:** inventory dependencies, choose supported tool versions and
   component IDs, define cache/receipt formats, and add download verification.
2. **Local tools:** provision Python/Git/CMake/Ninja and the Python environment;
   move version resolution after Python provisioning.
3. **Microsoft bootstrap:** minimal standalone installation, scoped elevation,
   environment discovery, restart handling, and compile/resource probes.
4. **Integration:** reuse existing Qt/Rust logic, remove global Rust-default
   mutation, and reconcile network/Cargo paths and generator cache handling.
5. **Hardening:** retries, locking, invalidation, diagnostics, and offline-cache
   behavior. Preserve existing non-bootstrap workflows throughout.
6. **Documentation and CI:** update help and the Windows build guide only after
   behavior exists; add clean-machine coverage alongside cached-run coverage.

An optional dedicated bootstrap helper/manifest can keep `build.ps1` readable,
but it should not introduce a second competing user-facing build command.

## Acceptance criteria

Validate at least these scenarios on supported Windows versions:

1. Fresh Windows x64 environment with neither Visual Studio nor Build Tools:
   bootstrap installs the selected minimal tools, then builds/tests/packages.
2. Fresh non-admin session: only Microsoft installation requests elevation;
   refusal produces a clear, recoverable failure.
3. Standalone Build Tools already installed: reuse without installing the IDE.
4. Existing full IDE installation: reuse compatible tools without modification.
5. Python, Git, CMake, Ninja, Rust, and Qt absent from PATH: managed provisioning
   is sufficient, including acquisition of Git-backed dependencies.
6. Second identical invocation: no unnecessary downloads/installations; confirm
   both environment and deployment caches remain correct.
7. Spaces/non-ASCII paths and network workspace: local cache/build policies work,
   including Rust output paths and final package mirroring.
8. Release, Debug, explicit generator/build directory, clean, skip-test,
   skip-deploy, force-deploy, ZIP, and launch options retain intended semantics.
9. Interrupted download/install, corrupted cache, concurrent invocation, proxy
   failure, and restart-required outcome are handled safely.
10. Portable package runs on a separate clean Windows machine without Qt,
    the compiler, or Rust installed. Check Bluetooth, ANT+, multimedia, and
    speech separately; build success cannot establish hardware functionality.
11. No permanent PATH changes, unintended default Rust changes, sensitive logs,
    or deletion of caches/system tools during `--clean`.

Use unit tests/mocks for planning, download verification, installer result
classification, cache identity, and command construction. Use disposable Windows
VMs for actual installer and clean-machine tests; a hosted CI runner with
preinstalled Visual Studio cannot prove first-run provisioning works.

## Docker and alternative toolchains

Docker is available on Windows, but it does not simplify this specific goal:

- Docker Desktop commonly runs Linux containers through WSL2. The repository's
  [existing Docker builder](../docker/README.md) targets Linux/Android, not the
  current Windows Qt/MSVC output.
- Windows containers can host Microsoft Build Tools, subject to supported host
  and image combinations. They do not eliminate toolchain licensing or SDK
  requirements, and bring large images and host/image compatibility concerns.
- GUI execution and Bluetooth/USB/ANT+ validation do not become straightforward
  just because compilation runs inside a container.

Keep Windows containers as a possible future isolated CI environment, not the
default minimal local developer setup.

If the requirement later becomes **no Microsoft installation whatsoever**,
evaluate a separate Qt MinGW kit with its compatible compiler and a Rust GNU
target. Validate module availability, native dependencies, ABI/runtime alignment,
deployment, USB, Bluetooth, multimedia, and speech. Do not mix MinGW C++ objects
with the current Qt MSVC binaries. Such a migration is a different project, not
a bootstrap flag or an inherent impossibility.

## Documentation and rollout

This proposal alone does not change supported setup instructions. When the
bootstrap is implemented, update `build.ps1` help and
[docs/BUILDING.md](../docs/BUILDING.md) together with the code and tests. Explain
system-level versus cached dependencies, licensing/elevation, cleanup boundaries,
disk estimates, troubleshooting, and what remains unverified.

Run the repository documentation checker for local links and for implementation
change coverage on the eventual full commit range. Its base/head coverage check
uses committed Git revisions, not uncommitted changes; local-link validation
reads Markdown files from the working tree, including this concept document.
