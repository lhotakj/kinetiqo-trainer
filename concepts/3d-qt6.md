# Kinetiqo Trainer — Cross-Platform Qt 6.12 QRhi (OpenGL ES 3.0 / Vulkan / D3D11) 3D Upgrade Concept

## Overall phase status (live tracker)

> **Authority & alignment note:** Updated after every change, build, test, and commit so work can resume cleanly if interrupted. Where older draft items below differ from [`concepts/3d.md`](3d.md) (for example Docker tag `kinetiqo/trainer-builder-multiplatform:1.0-gpu` keeping `version_builder.txt` at `1.0`, and no intra-window QRhi backend switching), the stricter policy in [`concepts/3d.md`](3d.md) governs. Percentages reflect verified code, build, test, and physical-device evidence — code presence alone never counts as 100%.

| Phase | Completeness | Chapters / unfinished, tricky, or missing parts |
|---:|---:|---|
| **0 — GPU builder foundation** | **100%** | [`3d.md`](3d.md) Ch. 9 (Phase 0), 13.2.1, 14.1–14.3; below §1 (#1–3, #9–10). **Phase 0A DONE** (`37f609b`): `kinetiqo/trainer-builder-multiplatform:1.0-gpu@sha256:af2ab1a7...1aac04` pushed & pulled; legacy `:1.0` untouched (`sha256:3ecd9e67...efb0c1`). **Phase 0B DONE:** Windows x64 `1.4.devel+6B2E3DAC` built (`72/72`, zero `ShaderTools` leak), `16/18` native Windows tests PASS (`test-terrain-3d.exe` & `test-gpx-route.exe` `EXIT=0`), and real D3D11 init verified (`[TERRAIN-GPU] Initialized backend=D3D11 device=AMD Radeon RX 580 2048SP vendor=0x1002`). |
| **1 — Repository audit & GPU spike** | **90%** | [`3d.md`](3d.md) Ch. 9 (Phase 1), 14.4; below §1–2. All 4 targets built cleanly via `1.0-gpu`. **Windows x64 (`1.4.devel+6B2E42DA`, `db4616c`) CONFIRMED LIVE & FAST** on D3D11 (`AMD Radeon RX 580 2048SP`, `vendor=0x1002`). **Pending:** physical runtime checks on Linux x64 GPU, Linux ARM64, Android ARM64, and TCL 65P7K Android TV ARMv7. |
| **2 — Renderer skeleton & fallback** | **95%** | [`3d.md`](3d.md) Ch. 1.1, 9 (Phase 2); below §1 (#4, #8). Live D3D11 rendering + live CPU fallback both proven on Windows! Facade, sibling overlay, `QSurfaceFormat`, crash guard, mutex-safe worker verified. **Remaining:** explicit resize/minimize/restore/surface-loss stress test + `/renderer` live toggle. |
| **3 — Terrain GPU buffers & shaders** | **92%** | [`3d.md`](3d.md) Ch. 9 (Phase 3); below §1 (#6). `BASE "shaders/terrain"` fixed; `TerrainMeshGpuConverter` PASS on Windows & Linux; `.qsb` shaders compiled across all 4 targets and **rendering live on Windows D3D11**. **Remaining:** close inspection of chunk seams across long routes + physical Android ES 3.00 check. |
| **4 — Road, materials & texture pipeline** | **96%** | [`3d.md`](3d.md) Ch. 9 (Phase 4); below §1 (#5). **10 curated `1024×1024` CC0 1.0 `ambientCG` textures** (`5.08 MB` total quantized PNGs, zero JPEG DLL risk) + dedicated `building_roof_slate.png` (`RoofingTiles002`) compiled, **PASS** in native Windows `test-terrain-3d.exe` (`EXIT=0`), and running live in **`1.4.devel+6B2E461C` (`PID=29520`)**. Adaptive upload cap (`512 px` TV / `1024 px` Phone & Balanced / `2048 px` High). |
| **5 — Vegetation & mapped scenery** | **55%** | [`3d.md`](3d.md) Ch. 9 (Phase 5). **Phase 5B core IMPLEMENTED:** pond/lake pebble shoreline bank rings (`1.8 m`), natural undulating stream/brook banks (`±18%` width wobble + `0.85 m` riparian banks), deterministic pond reed clusters (`natural=water` shorelines, road/building safe), farmland margin grain tufts (explicit `farmland`/`cropland` only), richer water depth/ripple/Fresnel shading, and subtle distance-faded `Field` furrow + crop hue variation (`matKind=6.0`, zero Moiré). Remaining: alpha-cutout reed/grass billboard texture cards & GPU instancing for huge forests. |
| **6 — Lighting & atmosphere** | **98%** | [`3d.md`](3d.md) Ch. 9 (Phase 6). Phase 6A (analytic Mie sky, solar disc, aerial perspective, water Fresnel/ripples/glint, foliage backlight, rock strata, roof/road sheen) + Phase 6B (10 adaptive CC0 `512×512` normal maps) + **Phase 6D verified** (reverted spiky `edgeAlpha` centroid-fan & `discard`, `GpuVertex` lean `32 B`, strict `Terrain→Field→Vegetation→Shoulder/Ditch→Road→Markings` order & `depthPull`, smooth `Terrain` normals projected onto `Field` & `Vegetation` via `16 m` cell averaging, disjoint `shoulder→ditch→embankment`, suppressed hero-intersection street skirts, `3.95 m` field/veg road corridor margin, mossy/meadow `vnoise` variation). |
| **7 — Topology-aware LOD & streaming** | **0%** | [`3d.md`](3d.md) Ch. 3.3, 9 (Phase 7). Not started (height-grid topology metadata, shared-edge stitching, camera-ahead local chunk streaming). |
| **8 — Performance & diagnostics** | **78%** | [`3d.md`](3d.md) Ch. 9 (Phase 8), 13.6. Diagnostics HUD overlay + `/renderer` console command + **fullscreen TV-remote-friendly `"3D Setup"` page (`open3DSetup()`)** in `Setup` (Renderer Mode, Quality Preset, MSAA, Normal Maps, Textures, Atmosphere, HUD, Crash Guard reset). Rebuilding Windows x64 now. **Missing:** GPU timer queries, p50/p95/p99 profiling on real ARM64/TCL TV. |
| **9 — Reliability & platform hardening** | **0%** | [`3d.md`](3d.md) Ch. 7, 8.3, 9 (Phase 9); below §1 (#7, #10). Android manifest optional GLES3/Vulkan features and Linux AppImage `xcbglintegrations`/host-driver checks are in place; device-loss, minimize/restore, Android pause/resume, offline, cache-eviction, and trainer-ride regressions are not yet executed. |
| **10 — Visual/product acceptance** | **0%** | [`3d.md`](3d.md) Ch. 9 (Phase 10), 10. Not started (reference gallery comparison, long-ride sign-off, platform/device matrix). |

### Resume checkpoint

- **Last updated:** 2026-12-25
- **Branch:** `3d` (all commits stay local — **do NOT `git push`**)
- **Last commit:** `ea95207` (`Phase 6D & 3D Setup: smooth hillside normals, copse-above-field layering, disjoint road cross-section`)
- **All 4 targets synced at `ea95207`:** Windows x64 `1.4.devel+6B2E536E` (`PID=18748`), Linux x64 `1.4.devel+6B2E5450` (`19/19 ctest`), Android TV `armv7` `1.4.devel+6B2E5528` (`107.5 MB`, `v3` signed), Android Phone `arm64` `1.4.devel+6B2E55C8` (`119.6 MB`, `v3` signed).
- **Uncommitted changes:** None (only `concepts/3d.md` left untouched as reference).
- **Active background job:** Syncing Android TV `armv7` & Android Phone `arm64` APKs at Phase 5B commit.
- **Disk status:** Windows `C:\` (`32.25 GB` free); WSL `/` (`~849 GB` free).
- **Next steps on resume:**
  1. Verify Windows x64 + Linux x64 builds & tests for Phase 6C + `"3D Setup"` + Phase 6D.
  2. Commit locally (no `git push`) and rebuild Android TV `armv7` + Android Phone `arm64` APKs.
  3. Continue into **Phase 5B** (lakes/ponds/streams/reeds/field grain ears), **Phase 7** (LOD/streaming), **Phase 8** (GPU timer queries & p50/p95/p99), **Phase 9** (reliability & lifecycle hardening), and **Phase 10** (acceptance gallery).
  4. Physical-device validation (`TCL 65P7K`, Android phone, Linux ARM64) remains **NOT RUN**.

### Change & evidence log

- **2026-12-25 (`37f609b`):** Phase 0A complete — added GL/EGL, GLES3, Vulkan, Android NDK GLES3, Windows D3D11/D3D12, `qsb`, and `QRhiWidget` probes; fixed `qsb`/`qt_add_shaders` by removing invalid `--spirv`/`SPIRV`; built & pushed multi-arch `1.0-gpu`; confirmed legacy `:1.0` digest unchanged.
- **2026-12-25 (`1.4.devel+6B2E578B`):** **Linux x64 Phase 5B core verified (`19/19` `ctest` + `14/14` Rust + offscreen smoke PASS)** (`terrain-3d` 1.86s, `tv-navigation` 16.39s, `speechservice` 7.36s).
- **2026-12-25 (`1.4.devel+6B2E56B3`):** **Phase 5B core Windows x64 built (`77/77`), `test-terrain-3d.exe` `EXIT=0`, `test-gpx-route.exe` `EXIT=0`, launched live (`PID=29012`, `Responding=True`)** — lake/pond pebble shoreline rings (`1.8 m`), undulating stream/brook mossy banks (`±18%` width + `0.85 m`), deterministic pond reed clusters & farmland margin grain-ear tufts, non-periodic dual-layer water ripples/shallow tint/sun glint, and distance-faded `Field` crop furrows (`matKind=6.0`).
- **2026-12-25 (`1.4.devel+6B2E55C8`):** **Android Phone `arm64-v8a` signed APK rebuilt** (`ea95207`: `119.6 MB`, `v3` signed, zero `ShaderTools`/`qsb` leak) — **all 4 targets synced at `ea95207`!** Physical phone: **NOT RUN**.
- **2026-12-25 (`1.4.devel+6B2E5528`):** **Android TV `armeabi-v7a` signed APK rebuilt** (`ea95207`: Phase 6D + `"3D Setup"` + smooth copse/field fix, `144/144`, `107.5 MB`, `v3` signed, zero `ShaderTools`/`qsb` leak). Physical TCL 65P7K: **NOT RUN**.
- **2026-12-25 (`ea95207`):** **Committed Phase 6D & `"3D Setup"` locally (no `git push`)** — smooth `Terrain` normals + `Field`/`Vegetation` `16 m` cell normal inheritance, strict `Terrain→Field→Vegetation→Shoulder/Ditch→Road→Markings` order & `depthPull`, disjoint `shoulder→ditch→embankment`, suppressed hero-intersection street skirts, `3.95 m` field/veg road corridor margin, reverted spiky `edgeAlpha` centroid-fan & `discard` (`GpuVertex` `32 B`), fullscreen TV-remote-friendly `"3D Setup"` page.
- **2026-12-25 (`1.4.devel+6B2E5450`):** **Linux x64 Phase 6D + `"3D Setup"` + smooth copse/field fix verified (`19/19` `ctest` + `14/14` Rust + offscreen smoke PASS)** (`terrain-3d` 1.69s, `tv-navigation` 16.41s, `speechservice` 7.37s).
- **2026-12-25 (`1.4.devel+6B2E536E`):** **Windows x64 built (`80/80`), `test-terrain-3d.exe` `EXIT=0` (incl. `depthPull`/`renderOrder` copse-on-top, smooth `Terrain` normals + `Field` sliver inheritance, solid unsplit `Vegetation` patch), `test-gpx-route.exe` `EXIT=0`, launched live (`PID=18748`, `Responding=True`).**
- **2026-12-25 (user review fix — `50.034397° N` copse spikes & left grass lines):** Binary inspection of `0588a9c5...blob` with real `MeshMaterial` IDs (`4=Vegetation`, `8=Field`) proved BOTH causes: (1) `280` `Field (8)` triangles overlapped right on top of the `10`-triangle `Vegetation (4)` brown copse, and `renderOrder` tie-break (`4 < 8`) drew green grass ON TOP of the brown copse while centroid-fan `edgeAlpha` + `discard` erased the copse into spiky cutouts; (2) `490` long diagonal ear-clipped `Field (8)` slivers in a `30×30 m` box had flat per-triangle normals + `0.005 m` gap above `Terrain`, creating parallel diagonal stripes on the left grass field. **Fixed:** reverted spiky `edgeAlpha` centroid-fan & `discard` (`GpuVertex` back to lean `32 B`), fixed strict draw/depth hierarchy (`Terrain 0 → Field 1/0.000014 → Vegetation/RoadDirt 2/0.000024 → Shoulder/Ditch 3/0.000040 → Road 4/0.000062 → Markings 5/0.000095`), lifted `Vegetation` above `Field` (`0.09` vs `0.04 m`) in `osmscenebuilder.cpp`, projected smooth area-weighted `Terrain` hillside normals onto `Field` & `Vegetation` via `16 m` spatial cell averaging, and applied smooth world-space non-periodic `vnoise` color variation (mossy forest floor vs sunlit/cool meadow).
- **2026-12-25 (Phase 6D — screenshot inspection of `1.4.devel+6B2E4FDA`):** Inspected cached `terrain-scene-v2` blob (`0588a9c5...`, route 6 `Okolo Vernerovske prehrady`) around `50.037417° N`, `50.037819° N`, and `50.034488° N`. Confirmed `6B2E4FDA` fixed the `RoadShoulder` sawtooth zigzags, and uncovered 4 remaining defects: (1) `RoadShoulder` poked `+0.002 m` above hero `Road` (`mat=6 hits=158`); (2) `embankment` (`Terrain`) started at `lOut` overlapping `RoadDitch` while `Field`/`Vegetation` margin stopped at `3.15 m`; (3) flat per-triangle `Terrain` normals made curved embankments (`nz=0.85..0.92`) show alternating light/dark strip facets; (4) OSM side streets dropped `-2.0 m` vertical `Terrain` skirts inside hero road intersections. **Fixed:** clamped `shoulderInnerZ`/`shoulderTopZ` below `roadDeckZ`, made `shoulder → ditch → embankment` strictly disjoint, expanded `triOverlapsRoadCorridor` clearance to `3.95 m`, suppressed side-street skirts inside `HeroCorridorRadiusSq`, added area-weighted smooth vertex normals for `Terrain` (keeping `SteepRock` crisp), separated `depthPullForBatch` (`0.000095 > 0.000060 > 0.000035 > 0.000015 > 0`), and softened `Terrain`/`Field` normal strengths (`0.22`/`0.24`) + `macroUv` blend (`0.20`). Added unit tests in `tests/test_terrain3d.cpp`.
- **2026-12-25 (`1.4.devel+6B2E50B2`):** **Linux x64 Phase 6C + `"3D Setup"` + spike/symmetry fix verified (`19/19` `ctest` + `14/14` Rust + offscreen smoke PASS)** (`terrain-3d` 1.60s, `tv-navigation` 16.39s, `speechservice` 7.36s).
- **2026-12-25 (`1.4.devel+6B2E4FDA`):** **Windows x64 Phase 6C spike-free `vnoise` + `"3D Setup"` built (`78/78`), `test-terrain-3d.exe` `EXIT=0`, `test-gpx-route.exe` `EXIT=0`, and verified live on D3D11 (`AMD Radeon RX 580 2048SP`).**
- **2026-12-25 (user review fix — `1.4.devel+6B2E4E34`):** Screenshot exposed two Phase 6C bugs: (1) alternating sawtooth/spike zigzags along both `RoadShoulder` strips caused by centroid-splitting narrow quad-strip triangles, and (2) symmetric periodic diagonal stripes/waves from `sin*cos` noise with an overly wide fade band. **Fixed:** excluded `RoadShoulder`/`RoadDitch` from open-edge centroid splitting (`renderOrder=0`, continuous & spike-free), replaced periodic `sin*cos` with true non-periodic 2D hash value noise (`hash21` + `vnoise`), tightened fade band (`0.34→0.74`), and toned down meadow macro breakup. Updated `tests/test_terrain3d.cpp`. Rebuilding Windows x64 after `task-1529` finishes.
- **2026-12-25 (user plan additions — Phase 5B):** Logged realistic lake/pond shorelines & bank textures, stream/brook riparian textures, randomized reed clusters near ponds, and lightweight wheat/grain crop ears for fields in `concepts/3d-qt6.md` (*Phase 5B Backlog*).
- **2026-12-25 (`1.4.devel+6B2E4E34`):** **Phase 6C + `"3D Setup"` Windows x64 built (`79/79`), native tests PASS (`test-terrain-3d.exe` `EXIT=0` incl. feathered-fan test, `test-gpx-route.exe` `EXIT=0`), and live app launched (`PID=27388`, `RUNNING=True`)**!
- **2026-12-25 (`1.4.devel+6B2E4D15`):** **Android Phone `arm64-v8a` signed APK rebuilt** (`30afb9e`: `119.6 MB`, `v3` signed, zero `ShaderTools` leak) — all 4 shipping targets synced at `30afb9e`! Physical phone: **NOT RUN**.
- **2026-12-25 (Phase 6C + 3D Setup):** Implemented organic curved material blending (`GpuVertex` 36 B w/ `edgeAlpha`, open-edge + 3-tri fan for single-ring patches, alpha-blended `m_groundBlendPipeline`, 2-oct/1-oct/0-oct world-UV noise feathering, macro meadow breakup) + fullscreen `"3D Setup"` page launched from `Setup`.
- **2026-12-25 (user visual review — `1.4.devel+6B2E4A11` at `50.034488° N, 14.327899° E`):** Live D3D11 sky, horizon haze, asphalt lane lines, CC0 grass, and distant conifer treeline look crisp & fast! **Logged Phase 6C backlog item (high priority):** replace sharp straight/polygon seams between terrain, grass, gravel shoulder, dirt/forest-floor patches, and fields with smooth, organically curved, noise-perturbed blended transitions (see *Phase 6C Backlog* below).
- **2026-12-25 (`1.4.devel+6B2E4C47`):** **Android TV `armeabi-v7a` signed APK rebuilt** (`30afb9e`: Phase 6B, `144/144`, `v3` signed, normal maps bypassed at runtime on TV). Physical TCL 65P7K: **NOT RUN**.
- **2026-12-25 (`1.4.devel+6B2E4B00`):** **Linux x64 build + `19/19` `ctest` + `14/14` Rust + offscreen smoke PASS** with Phase 6B adaptive CC0 normal mapping (`terrain-3d` 2.54s, `tv-navigation` 16.39s, `speechservice` 7.36s).
- **2026-12-25 (`1.4.devel+6B2E4A11`):** **Phase 6B Windows x64 built (`96/96`), native tests PASS (`test-terrain-3d.exe` `EXIT=0`, `test-gpx-route.exe` `EXIT=0`), and live app launched (`PID=31168`, `RUNNING=True`)** with 10 adaptive CC0 `512×512` normal maps + 10 CC0 `1024×1024` albedos + Mie sky/solar disc + water Fresnel/glint + `/renderer`.
- **2026-12-25 (`1.4.devel+6B2E491C`):** **Android Phone `arm64-v8a` signed APK rebuilt** (`0a3a082`: `118.0 MB`, `v3` signed, zero `ShaderTools` leak) — all 4 shipping targets synced at `0a3a082`! Physical phone: **NOT RUN**.
- **2026-12-25 (Phase 6B):** Added 10 quantized `512×512` CC0 OpenGL `+Y` normal maps (`1.70 MB`), screen-space derivative TBN (`GpuVertex` stays 32 B, `FrameUboData` 160 B ≤ 256 B alignment), distance fade `24→204 m`, adaptive runtime gating (`on/512` desktop, `on/256` phone, `off` Android TV / Low), and unit tests in `tests/test_terrain3d.cpp`.
- **2026-12-25 (`1.4.devel+6B2E4852`):** **Android TV `armeabi-v7a` signed APK rebuilt** (`0a3a082`: Phase 6 shaders + Phase 8 `/renderer` + 10 CC0 `1024×1024` textures, `144/144`, `v3` signed). Physical TCL 65P7K: **NOT RUN**.
- **2026-12-25 (`1.4.devel+6B2E4714`):** **Linux x64 build + `19/19` `ctest` + `14/14` Rust + offscreen smoke PASS** with Phase 6 shaders + Phase 8 `/renderer` + 10 CC0 `1024×1024` PNG textures (`terrain-3d` 1.56s, `tv-navigation` 16.41s, `speechservice` 7.37s).
- **2026-12-25 (`1.4.devel+6B2E461C`):** **Windows x64 built (`92/92`), native tests PASS (`test-terrain-3d.exe` `EXIT=0`, `test-gpx-route.exe` `EXIT=0`), and live app launched (`PID=29520`, `RUNNING=True`)** with Phase 6 shaders + Phase 8 `/renderer` + 10 CC0 `1024×1024` PNG textures (`building_roof_slate.png` included). `C:\` free space: `32.25 GB`.
- **2026-12-25 (plugin catch & CC0 install):** Checked `dist/windows-x64/.../runtime/` and caught that **`imageformats/qjpeg.dll` is NOT shipped on Windows!** Switched all 10 curated `1024×1024` CC0 `ambientCG` textures from JPG to **256-color quantized `FASTOCTREE`+`FLOYDSTEINBERG` PNGs** (`5.08 MB` total — 100% built-in Qt PNG decoder on all 4 platforms, zero plugin risk!). Wired `building_roof_slate.png` (`RoofingTiles002`) in `resources.qrc`, `terrainmeshgpuconverter.cpp`, and `qrhiterrainviewwidget.cpp`. Updated `scripts/fetch_cc0_textures.py` + `THIRD_PARTY_NOTICES.md`.
- **2026-12-25 (`1.4.devel+6B2E452A`):** **Phase 6 shaders + Phase 8 `/renderer` compiled & packaged cleanly on Windows x64 (`72/72`).**
- **2026-12-25 (CC0 assets):** Downloaded, visually inspected, and optimized 10 seamless `1024×1024` CC0 1.0 PBR albedo textures from ambientCG into `textures/*.jpg` (`2.72 MB` total; reproducible via `scripts/fetch_cc0_textures.py`, documented in `THIRD_PARTY_NOTICES.md`):
  - `asphalt_road.jpg` (`Asphalt012`, 236 KB), `gravel_road.jpg` (`Gravel023` warm-darkened `0.70/0.67/0.62`, 191 KB), `dirt_trail.jpg` (`Ground037`, 459 KB), `grass_meadow.jpg` (`Grass001`, 262 KB), `field_crop.jpg` (`Grass008` sunlit tint, 282 KB), `forest_floor.jpg` (`Ground068`, 337 KB), `rock_cliff.jpg` (`Rock030`, 336 KB), `building_roof.jpg` (`RoofingTiles012A`, 73 KB), `building_roof_slate.jpg` (`RoofingTiles002` scalloped dark slate, 218 KB), `tree_bark.jpg` (`Bark001` warm-darkened `0.72/0.60/0.48`, 253 KB).
  - Kept `building_facade.png` (windows/shutters), `water_surface.png`, `foliage_conifer.png`, and `foliage_broadleaf.png`.
  - **Adaptive GPU texture scaling (already active in `defaultPlatformRenderConfig()` + `toRgba8Texture()`):** `2048 px` cap on Desktop High, `1024 px` on Phone/Balanced Desktop, `512 px` on Android TV ARMv7 / Low preset (automatically downscales bundled 1K CC0 textures at upload time for low-end GPUs).
  - **Pending wire-up (after `task-1363` finishes):** update `resources.qrc` + `BuildingRoofSlate` mapping, remove old replaced PNGs, rebuild & test.
- **2026-12-25 (`db4616c` / `1.4.devel+6B2E42DA`):** **Live Windows D3D11 GPU rendering confirmed by user ("super fast")!**
  - Log: `2026-12-25 11:23:28.283 [INFO] [TERRAIN-GPU] Initialized backend=D3D11 device=AMD Radeon RX 580 2048SP vendor=0x1002 type=unknown` (zero shader/pipeline errors, zero fallback).
  - Verified generated `terrain_shaders.qrc` embeds `:/shaders/{sky_dome,terrain_basic}.{vert,frag}.qsb`.
- **2026-12-25 (research):** Added verified CC0/MIT PBR texture, 3D model, HDRI, and GLSL/QRhi shader catalog below (flagging proprietary/NC/ND traps like Poliigon, Textures.com, Shadertoy default, and LearnOpenGL code).
- **2026-12-25 (bugfix):** Live Windows log proved **both** D3D11 init AND CPU fallback worked:
  - `[TERRAIN-GPU] Initialized backend=D3D11 device=AMD Radeon RX 580 2048SP vendor=0x1002 type=unknown` (all 13 textures/SRBs/UBOs created in 61 ms!).
  - `[TERRAIN-GPU] Fallback to CPU requested: Embedded .qsb terrain shaders are missing or invalid.`
  - Root cause found in `build/.qt/rcc/terrain_shaders.qrc`: `qt_add_shaders` without `BASE "shaders/terrain"` emitted `:/shaders/shaders/terrain/*.qsb` instead of `:/shaders/*.qsb`. Fixed `CMakeLists.txt` + added per-resource diagnostic warnings in `loadShader()`.
- **2026-12-25 (`1.4.devel+6B2E41D1`):** **Android Phone `arm64-v8a` signed APK built & verified** via `1.0-gpu` (`dist/phone/kinetiqo-trainer-android-phone-arm64-1.4.devel+6B2E41D1.apk`, `113.8 MB`, `144/144`, `v3` signed, zero `ShaderTools`/`qsb` leak). Runtime test on physical phone: **NOT RUN**.
- **2026-12-25 (`1.4.devel+6B2E4059`):** **Android TV `armeabi-v7a` signed APK built & verified** via `1.0-gpu` (`dist/tv/kinetiqo-trainer-android-tv-armv7-1.4.devel+6B2E4059.apk`, `101.7 MB`, `144/144`, `v3` signed, zero `ShaderTools`/`qsb` leak, `KINETIQO_ANDROID_TV=1`, `EGL 1.5`, `GLESv2/v3`). Runtime test on physical TCL 65P7K: **NOT RUN**.
- **2026-12-25 (`1.4.devel+6B2E3EE1`):** **Linux x64 build + `19/19` `ctest` + `14/14` Rust + offscreen smoke PASS** via `1.0-gpu` (`WrapVulkanHeaders` found, `terrain-3d` 1.38s, `tv-navigation` 16.42s, `speechservice` 7.37s).
- **2026-12-25 (`5b31c35`):** Committed Phase 1–4 locally (no `git push`).
- **2026-12-25 (`1.4.devel+6B2E3DAC`):** **Phase 0B Windows x64 build + tests + D3D11 adapter verified!**
  - Built & packaged cleanly (`72/72`, zero `Qt6ShaderTools.dll` in `runtime/`).
  - Native Windows tests (`QT_PLUGIN_PATH=runtime`): **16/18 PASS**, including `test-terrain-3d.exe` (`EXIT=0`, all `TerrainMeshGpuConverter` tests green) and `test-gpx-route.exe` (`EXIT=0`). Two expected packaging-mismatch failures: `test-speechservice.exe` (requests excluded `mock` TTS plugin) and `test-tv-navigation.exe` (requests `qoffscreen.dll`, not bundled in `runtime/`).
  - Runtime smoke on Windows (`QT_LOGGING_RULES="qt.rhi.general=true"`): `PID=15160 RUNNING=True`, D3D11 `FLIP_*` swapchain, `Adapter 0: 'AMD Radeon RX 580 2048SP' (vendor 0x1002 device 0x6FDF)`.
- **2026-12-25 (uncommitted):** Phase 0B attempt 2 (`task-1225`) fixed `QRhiResourceUpdateBatch` and compiled `terrain3dviewwidget.cpp` cleanly; remaining 2 issues fixed (`#include <QSize>` in `terrainrenderbackend.h`; `std::map`/`std::vector` for move-only `std::unique_ptr` QRhi resources in `qrhiterrainviewwidget.{h,cpp}`).
- **2026-12-25 (uncommitted):** Phase 0B attempt 1 (`task-1197`) reached `225/293` (shaders + `src/main.cpp` compiled cleanly); fixed missing forward declaration `class QRhiResourceUpdateBatch;` in `src/terrain/qrhiterrainviewwidget.h`.
- **2026-12-25 (uncommitted):** Added optional `glEsVersion` (`0x00030000`) and `vulkan.version` Android manifest features, Linux AppImage `xcbglintegrations`/no-bundled-drivers check in `build.sh`, and `TerrainMeshGpuConverter` unit tests in `tests/test_terrain3d.cpp`.

---

> **Historical header note:** Original draft text below is preserved for reference. See the live tracker above and [`concepts/3d.md`](3d.md) for current phase status and authoritative policy.
> **Verified Against Repo:** `CMakeLists.txt`, `docker/Dockerfile`, `docker/apt-packages.txt`, `docker/verify-builder.sh`, `docker/windows-builder.lock.json`, `docker/buildx-bake.hcl`, `docker/windows-toolchain-probe/`, `cmake/toolchains/windows-x64-clang-cl.cmake`, `scripts/build-windows-cross.sh`, `scripts/package-windows-cross.py`, `build.sh`, `packaging/android/{phone,tv}/AndroidManifest.xml`, `resources.qrc`, `src/main.cpp`, `src/mainwindow.cpp`, `src/terrain/terrainmesh.h`, `src/terrain/terrainmeshchunker.h`, `src/terrain/terrain3dviewwidget.{h,cpp}`, `src/terrain/softwarerenderer.{h,cpp}`.
> **Scope:** Replace **only** CPU rasterization (`SoftwareTerrainRenderer`) and framebuffer presentation inside `Terrain3DViewWidget` with a **Qt 6.12 `QRhiWidget` GPU backend**, keeping **100%** of elevation acquisition, Copernicus/Terrarium mosaics, OSM parsers/scene builders, content-addressed cache, manifests, camera controller, and workout/ride engines unchanged.

---

## 1. Critical Review of the Previous Draft & Actual Repository Gaps

Before designing the implementation, the previous draft of `concepts/3d-qt6.md` was audited directly against the repository. It missed **10 concrete blockers** that would have caused build failures, broken packaging, black screens, or Play Store regressions:

| # | Blocker Found | Where Verified | Required Fix |
|---|---|---|---|
| **1** | **`qtshadertools` is NOT installed in Docker** on any platform (Linux x64, Linux ARM64, Windows x64, or any of the 4 Android ABI kits). | [Dockerfile](file:///C:/Users/lhota/WORKING/kinetiqo-trainer/docker/Dockerfile#L75-L86) | Add `qtshadertools` to all three `aqt install-qt` invocations, verify `qsb` (host) + `Qt6ShaderToolsConfig.cmake` (target). |
| **2** | **`<rhi/qrhi.h>` requires `Qt6::GuiPrivate`**, not just `Qt6::Gui` / `Qt6::Widgets`. The old draft omitted it completely. | Qt 6.12 CMake contract | Add `GuiPrivate` to `find_package(Qt6 ...)` and link `Qt6::GuiPrivate` on the app target (NOT on headless `test-terrain-3d`). |
| **3** | **`libvulkan-dev` is missing on Linux**, causing `-- Could NOT find WrapVulkanHeaders` on every build. | [apt-packages.txt](file:///C:/Users/lhota/WORKING/kinetiqo-trainer/docker/apt-packages.txt) | Add `libvulkan-dev` (and `libvulkan1` if needed for runtime loader check, never bundled into AppImage!). |
| **4** | **Do NOT hardcode `OpenGL` on Windows!** Windows inbox `opengl32.dll` is OpenGL 1.1 GDI software; laptops/VMs/RDP often lack robust GL 3.3+ ICDs. | Windows platform architecture | Use `QRhiWidget` with **platform-optimal default**: **D3D11** on Windows (`D3D11 → OpenGL → Vulkan → CPU`), **OpenGL** on Linux x64, **OpenGL ES 3.0** on Linux ARM64 / Android Phone / Android TV. |
| **5** | **`QImage::Format_ARGB32` vs `QRhiTexture::RGBA8` color swap:** existing atlas loads `Format_ARGB32` (BGRA bytes on little-endian). Uploading raw bytes turns red roofs blue. | [softwarerenderer.cpp](file:///C:/Users/lhota/WORKING/kinetiqo-trainer/src/terrain/softwarerenderer.cpp#L97-L103) | Always `img.convertToFormat(QImage::Format_RGBA8888)` before `uploadTexture()`. |
| **6** | **Existing `TerrainMesh` has no vertex normals, no UVs, and inconsistent triangle winding.** Software renderer forces `normal.z() >= 0` and has no backface culling. | [terrainmesh.h](file:///C:/Users/lhota/WORKING/kinetiqo-trainer/src/terrain/terrainmesh.h#L70-L85) | Phase 1 must expand `(chunk, material)` batches into interleaved `{pos, normal, uv}` on a background worker and set `CullMode::None` on pipelines. |
| **7** | **`AndroidManifest.xml` (phone & TV) omits OpenGL ES 3 / Vulkan `<uses-feature>` tags.** | [phone/AndroidManifest.xml](file:///C:/Users/lhota/WORKING/kinetiqo-trainer/packaging/android/phone/AndroidManifest.xml), [tv/AndroidManifest.xml](file:///C:/Users/lhota/WORKING/kinetiqo-trainer/packaging/android/tv/AndroidManifest.xml) | Add `glEsVersion="0x00030000"` and `vulkan.version` with `android:required="false"` (prevents hiding the app on older TV boxes while runtime fallback handles them). |
| **8** | **Overlay mixing trap:** calling `QPainter` directly inside `QRhiWidget::paintEvent()` is unsupported and flickers/breaks across backends. | Qt `QRhiWidget` contract | Move GPS / attribution / diagnostics HUD into a transparent `Qt::WA_TransparentForMouseEvents` sibling overlay stacked above `QrhiTerrainViewWidget`. |
| **9** | **No builder-version alignment:** [version_builder.txt](file:///C:/Users/lhota/WORKING/kinetiqo-trainer/version_builder.txt) is `1.0` while `docker/Dockerfile` label says `1.1` and `windows-builder.lock.json` says `1.0`. | [Dockerfile](file:///C:/Users/lhota/WORKING/kinetiqo-trainer/docker/Dockerfile#L277), [windows-builder.lock.json](file:///C:/Users/lhota/WORKING/kinetiqo-trainer/docker/windows-builder.lock.json#L6-L7) | Reconcile all three + `docker/buildx-bake.hcl` to **`1.2`** (or `2.0`) when publishing the updated builder image. |
| **10** | **No GPU probe in `verify-builder.sh`**, and no explicit **no-GL-driver-bundling** assertion for Linux AppImage packaging (`build.sh`). | [verify-builder.sh](file:///C:/Users/lhota/WORKING/kinetiqo-trainer/docker/verify-builder.sh), [build.sh](file:///C:/Users/lhota/WORKING/kinetiqo-trainer/build.sh#L1039-L1046) | Extend `qt_probe.cpp` + `verify-builder.sh` to compile a `.qsb` shader and instantiate `QRhiWidget`; verify AppImage ships `xcbglintegrations` and excludes `libGL*`/`libEGL*`/`libvulkan*`/`libdrm*`. |

---

## 2. Core Architecture Decision: `QRhiWidget` vs Raw `QOpenGLWidget`

The immediate goal is eliminating severe CPU frame drops and pixelation across **all five shipping targets**.

| Criterion | Raw `QOpenGLWidget` (GLSL 330/ES 3.0) | **Qt 6.12 `QRhiWidget` (Chosen)** |
|---|---|---|
| **Windows x64 reliability** | Poor on laptops/VMs/RDP without full GL 3.3 ICD (drops to GL 1.1 software; Qt 6 removed ANGLE). | Excellent: **Direct3D 11 default** (works on every Windows 10/11 GPU & VM), plus Vulkan / OpenGL selectable & fallback. |
| **Linux x64 (X11 + Wayland)** | Works, GLX/EGL edge cases on Wayland. | Excellent: OpenGL 3.3+ default, Vulkan selectable; integrates cleanly with X11 & Wayland backing store. |
| **Linux ARM64 (RPi 4/5, Mali)** | Risk of GL 3.3 vs GLES 3.0 shader forks. | Single `.qsb` bundle automatically serves **GLSL ES 3.00** (or V3DV Vulkan). |
| **Android Phone (`arm64-v8a`, etc.)** | Manual EGL context-loss handling. | Native **OpenGL ES 3.0** default (Vulkan optional on API 29+); clean `releaseResources()` lifecycle hook. |
| **Android TV (`armeabi-v7a` / `arm64`)** | Easy to hit Mali FP16/context quirks. | Clean **OpenGL ES 3.0** default with explicit `highp`, zero `baseInstance` usage, offscreen texture composition. |
| **Overlaying QWidgets (`DebugConsole`, GPS HUD, `ConfirmOverlay`)** | `QOpenGLWidget` / raw `QWindow` z-order hacks on Android & Wayland. | `QRhiWidget` renders to an offscreen texture composited by Qt's backing store — **normal Qt widgets stack on top reliably!** |
| **Shader maintenance** | Maintain separate GLSL 330 + GLSL ES 3.00 (+ HLSL later). | Write **one** GLSL 440/450 shader pair → `qt_add_shaders` emits `SPIR-V + HLSL 50 + MSL 12 + GLSL 300 es + GLSL 330`. |
| **Future macOS / Metal** | Dead end (Apple deprecated OpenGL at 4.1). | Works out of the box via MSL 12. |
| **Headless CI (`offscreen`)** | Crashes or requires `llvmpipe`/Xvfb. | Detects `offscreen` or `rhi == nullptr`, transparently falls back to existing `SoftwareTerrainRenderer`. |
| **Only downside** | Public `Qt6::OpenGLWidgets`. | Requires `Qt6::GuiPrivate` for `<rhi/qrhi.h>` (minor CMake line; stable across Qt 6.x LTS; guarded in `verify-builder.sh`). |

### Platform Backend Selection & Fallback Matrix
| Platform | 1st Priority (`graphicsBackend=auto`) | Fallback Chain | Default AA | Default Shadow Tier | Max Texture Cap | Frame Pacing |
|---|---|---|---|---|---|---|
| **Windows x64** | `QRhiWidget::Api::Direct3D11` *(D3D12 opt-in)* | `D3D11 → Vulkan → OpenGL → Software CPU` | MSAA 4× (or FXAA if unsupported) | 2-cascade 2048 px | 2048 px | On demand / vsync (≤ 60 Hz) |
| **Linux x64** | `QRhiWidget::Api::Vulkan` *(only if hardware GPU probe passes)* | `Vulkan → OpenGL 3.3+ → Software CPU` | MSAA 4× (or FXAA) | 2-cascade 2048 px | 2048 px | On demand / vsync (≤ 60 Hz) |
| **Linux ARM64** | `QRhiWidget::Api::OpenGL` (GLES 3.0 / GL 3.1) | `OpenGL → Software CPU` | FXAA (or Off) | Off / 1-cascade 1024 px | 1024 px | On demand / ≤ 30–60 Hz |
| **Android Phone** | `QRhiWidget::Api::Vulkan` *(API 29+, non-TV, hardware GPU, non-crash-flagged)* | `Vulkan → OpenGL ES 3.0+ → Software CPU` | FXAA | 1-cascade 1024 px / Off | 1024 px | On demand / ≤ 60 Hz |
| **Android TV (`KINETIQO_ANDROID_TV=1` or runtime `UI_MODE_TYPE_TELEVISION`)** | `QRhiWidget::Api::OpenGL` (GLES 3.0) | `OpenGL → Software CPU` *(Vulkan opt-in only)* | Off (or FXAA) | Off | 512 px | On demand / **capped 30 Hz** |
| **Headless / CI / Wine** | `SoftwareTerrainRenderer` | — | Contrast-edge AA | Baked vertex shading | 1024 px | Synchronous / offscreen |

### 2.1 Validation of External AI Advice (`Qt Quick 3D` vs `QRhiWidget`)
A third-party recommendation suggested using `Qt 6 QRhi + QtShaderTools` with `Qt Quick 3D` / `QQuickRhiItem` and `QQuickWindow::setGraphicsApi(...)`. Validated against **this repository**:

| Recommendation | Verdict | Reason (Verified Against Repo) |
|---|---|---|
| Use Qt 6 native `QRhi` + `QtShaderTools` (no bgfx, avoid Qt 3D) | **ACCEPT** | Matches our architecture; single `.qsb` shader serves Vulkan, D3D11/12, GL/GLES 3.0, and Metal. |
| Use `Qt Quick 3D` / `QQuickRhiItem` / `QQuickWindow::setGraphicsApi()` | **REJECT** | Kinetiqo Trainer is a **pure `Qt6::Widgets` C++ app** (`QMainWindow`, `QStackedWidget`, `FullscreenAmbientPage`, `QDialog`, zero QML). Pulling in `Qt6::Quick`/`Qml`/`Quick3D` adds 40–80 MB bloat across all 4 Android ABIs and forces a UI rewrite. **`QRhiWidget`** gives direct `QRhiCommandBuffer` control inside `Qt6::Widgets` with zero QML. |
| Call `QSurfaceFormat::setDefaultFormat(QQuick3D::idealSurfaceFormat())` | **ADAPT** | Don't pull in `QQuick3D` just for a helper. Construct `QSurfaceFormat` manually in `main.cpp` (depth 24, stencil 8; `OpenGLES 3.0` on Android/ARM, `Core 3.3` on desktop Linux — see Section 5.5). |
| Probe `QVulkanInstance::create()` before picking Vulkan | **ACCEPT (with 3 guards!)** | `QVulkanInstance::create()` alone succeeds on **software Vulkan (`lavapipe`/`llvmpipe`)**! Always: (1) check `rhi()->driverInfo().deviceType != QRhiDriverInfo::CpuDevice`, (2) skip Vulkan probing on Android TV (`KINETIQO_ANDROID_TV=1` OR runtime `UiModeManager == UI_MODE_TYPE_TELEVISION`), and (3) wrap init in a persisted crash-guard flag so a driver segfault disables that API next launch. |
| Prioritise D3D11 on Windows, Vulkan on Linux x64 & modern Android Phones, GLES 3.0 on Android TV | **ACCEPT** | Incorporated into the Backend Matrix above (D3D12 opt-in on Windows to avoid older-driver PSO stutters; Vulkan opt-out via crash guard on quirky phone drivers). |
| Set `QSG_INFO=1` for diagnostics | **ADAPT** | `QSG_INFO=1` only logs for Qt Quick Scene Graph (`QQuickWindow`). For **`QRhiWidget`**, enable `QLoggingCategory("qt.rhi.*")` (`QT_LOGGING_RULES="qt.rhi.general=true"`) **and** log `rhi()->backendName()` + `rhi()->driverInfo()` automatically inside `initialize()` so user `.log` downloads always include exact GPU/API details. |

### 2.2 Startup GPU Probe, `setApi()` Timing & Crash-Guard Blueprint
> [!IMPORTANT]
> **`QRhiWidget::setApi()` timing rule (Qt 6.12):** `setApi()` **only** works when called in the constructor **before** the widget is inserted into a layout or shown. Runtime fallback between APIs (e.g., `Vulkan → OpenGL → Software CPU`) works cleanly by **destroying the failed `QrhiTerrainViewWidget` child and constructing the next one** inside `Terrain3DViewWidget`'s `QStackedLayout` — zero app restart required!

```cpp
// src/terrain/gpuprobe.h — Pure QtGui probe (safe to compile on all 5 platforms)
bool isAndroidTelevisionRuntime(); // #ifdef Q_OS_ANDROID: checks KINETIQO_ANDROID_TV OR UiModeManager UI_MODE_TYPE_TELEVISION
bool probeHardwareVulkan();        // creates QVulkanInstance, checks supportedApiVersion >= 1.1; rejects TV/offscreen

// Fallback chain builder in Terrain3DViewWidget:
QVector<GraphicsBackendChoice> buildBackendChain(GraphicsBackendChoice requested) {
    if (requested == GraphicsBackendChoice::SoftwareCpu ||
        QGuiApplication::platformName() == QLatin1String("offscreen"))
        return {GraphicsBackendChoice::SoftwareCpu};
    if (requested != GraphicsBackendChoice::Auto)
        return {requested, GraphicsBackendChoice::SoftwareCpu};
#if defined(Q_OS_WIN)
    return {GraphicsBackendChoice::Direct3D11, GraphicsBackendChoice::Vulkan,
            GraphicsBackendChoice::OpenGL, GraphicsBackendChoice::SoftwareCpu};
#elif defined(Q_OS_ANDROID)
    QVector<GraphicsBackendChoice> chain;
    if (!isAndroidTelevisionRuntime() && probeHardwareVulkan())
        chain << GraphicsBackendChoice::Vulkan;
    chain << GraphicsBackendChoice::OpenGL << GraphicsBackendChoice::SoftwareCpu;
    return chain;
#elif defined(Q_OS_LINUX) && (defined(__aarch64__) || defined(__arm__))
    return {GraphicsBackendChoice::OpenGL, GraphicsBackendChoice::SoftwareCpu};
#elif defined(Q_OS_LINUX)
    QVector<GraphicsBackendChoice> chain;
    if (probeHardwareVulkan()) chain << GraphicsBackendChoice::Vulkan;
    chain << GraphicsBackendChoice::OpenGL << GraphicsBackendChoice::SoftwareCpu;
    return chain;
#else
    return {GraphicsBackendChoice::OpenGL, GraphicsBackendChoice::SoftwareCpu};
#endif
}
```
- **Crash-guard persistence (`QSettings`):**
  1. Right before calling `QRhiWidget::initialize()` for API `X`, write `terrain3d/initPendingApi = X` and `sync()`.
  2. Immediately after the **first successful rendered frame**, clear `terrain3d/initPendingApi`.
  3. On next launch, if `initPendingApi` is still set (meaning a buggy GPU driver hard-crashed inside `X`), record `X` in `terrain3d/blockedApis` (clearable via **3D Setup → Reset 3D Defaults**) and automatically advance to the next fallback API!
- **Software-GPU rejection inside `initialize()`:**
  - Read `const QRhiDriverInfo info = rhi()->driverInfo();`
  - Log: `qInfo() << "[TERRAIN-GPU]" << rhi()->backendName() << "device=" << QString::fromUtf8(info.deviceName) << "vendor=" << Qt::hex << info.vendorId << "type=" << info.deviceType;`
  - If `api() == Api::Vulkan && info.deviceType == QRhiDriverInfo::CpuDevice` (e.g. `lavapipe`/`llvmpipe`), emit `fallbackRequested("Software Vulkan detected")` so we fall back to hardware OpenGL / D3D11 instead of silently running slower on CPU!

> [!IMPORTANT]
> **Critical GLES 3.0 Shader Rule (Applies to ALL Shaders in All Phases):**
> Every `.vert`/`.frag` shader MUST stay inside the **OpenGL ES 3.00 lowest common denominator**:
> - Uniform buffers: `layout(std140, binding = 0)` using **only `vec4` / `mat4` fields** (no `vec3` array packing traps).
> - Max 16 vertex attributes; max 16 combined image samplers per stage.
> - **No** geometry shaders, **no** tessellation shaders, **no** compute shaders / SSBOs / `imageLoad` in baseline shaders.
> - **No** `gl_DrawID`, **no** non-zero `firstInstance` in instanced draws (broken on GLES 3.00).
> - **Always** compute camera-relative positions (`worldPos - cameraPos`) on the CPU before uploading/multiplying so Mali FP16/FP32 never jitters or Z-fights.
> - **Always** keep `highp` precision in fragment depth/UV/lighting math where needed.
> - **Always** compile with `GLSL "300 es,330,440"` + `HLSL 50` + `MSL 12` + `SPIRV 100`.

---

## 3. Existing Codebase Contract (Exact Files to Keep Untouched vs Wrap)

### Unchanged Pipeline (DO NOT Rewrite)
- Elevation & DEM: `elevationraster.*`, `copernicusglo30cogadapter.*`, `copernicusglo30provider.*`, `copernicuscogobjecttransfer.*`, `geographicelevationmosaicbuilder.*`, `terrariumprovider.*`, `terraintiledownloadmanager.*`, `elevationmosaicbuilder.*`
- OSM & Geometry: `osmfeaturedownloader.*`, `osmfeatureparser.*`, `roadgeometrybuilder.*`, `osmscenebuilder.*`, `terrainscenebuilder.*`, `terrainrouteprocessor.*`
- Storage, Chunking & Camera: `terrainmanifest.*`, `terraincoverageplanner.*`, `terrainassetcache.*`, `terrainmesh.*`, `terrainmeshchunker.*`, `terrainmeshchunkserializer.*`, `terrainmeshserializer.*`, `terrainpreparationqueue.*`, `terrainpreparationservice.*`, `terraincameracontroller.*`
- CPU Fallback: `softwarerenderer.{h,cpp}`, `terrainrenderworker.{h,cpp}` (kept intact for headless CI, broken drivers, and user-selectable CPU mode!)

### Exact Public API of `Terrain3DViewWidget` (Must Remain 100% Compatible)
Currently called at only two sites in `src/mainwindow.cpp` (lines `2422`, `4042`, `10243`). Keep every public method and signal in [terrain3dviewwidget.h](file:///C:/Users/lhota/WORKING/kinetiqo-trainer/src/terrain/terrain3dviewwidget.h):
```cpp
void setTerrainMesh(std::shared_ptr<const TerrainMesh> mesh);
void setTerrainChunks(std::shared_ptr<const QVector<TerrainMeshChunk>> chunks);
void setRouteOrigin(double latitude, double longitude);
void setRenderOptions(const SoftwareRenderOptions &options);
void setCameraPose(const TerrainCameraPose &pose);
void clearCameraPose();
void setDiagnosticsEnabled(bool enabled);
bool diagnosticsEnabled() const;
void setQualityPreset(const QString &preset);
QString qualityPreset() const;
void setLodEnabled(bool enabled);
bool lodEnabled() const;
void setAtmosphereEnabled(bool enabled);
bool atmosphereEnabled() const;
void setTexturesEnabled(bool enabled);
bool texturesEnabled() const;
void setTexturePackPath(const QString &path);
QString texturePackPath() const;
void setAttributionText(const QString &text);
QString attributionText() const;
bool hasTerrain() const;

signals:
void renderFailed(const QString &reason);
void renderPerformanceChanged(double averageRenderTimeMs, double resolutionScale);
void chunkVisibilityChanged(int visibleChunks, int totalChunks,
                            qint64 visibleTriangles, qint64 totalTriangles);
```

### Exact `MeshMaterial` Enum (`0..23`) & Texture Mapping (`resources.qrc`)
From [terrainmesh.h](file:///C:/Users/lhota/WORKING/kinetiqo-trainer/src/terrain/terrainmesh.h#L12-L37) and [resources.qrc](file:///C:/Users/lhota/WORKING/kinetiqo-trainer/resources.qrc#L100-L112):

| ID | `MeshMaterial` | Bundled Texture (`:/textures/...`) | UV Rule (matches `softwarerenderer.cpp`) | Tint `(R,G,B)` | Depth Pull (`NDC`) |
|---:|---|---|---|---|---|
| 0 | `Terrain` | `grass_meadow.png` *(or `rock_cliff.png` when `normal.z < 0.45`)* | `p.xy / 28.0` *(steep: `10.0`)* | `(1.0, 1.0, 1.0)` | `0.0` |
| 1 | `Road` | `asphalt_road.png` | `p.xy / 6.0` | `(1.0, 1.0, 1.0)` | `0.00045` |
| 2 | `Building` | `building_facade.png` | wall tangent `/ 10.0`, `-p.z / 6.2` | `(1.0, 1.0, 1.0)` | `0.0` |
| 3 | `Water` | `water_surface.png` | `p.xy / 16.0` | `(1.0, 1.0, 1.0)` | `0.0` |
| 4 | `Vegetation` | `forest_floor.png` | `p.xy / 18.0` | `(1.0, 1.0, 1.0)` | `0.0` |
| 5 | `Landmark` | *(solid fallback color)* | `p.xy / 28.0` | `(0.80, 0.62, 0.32)` | `0.0` |
| 6 | `RoadShoulder` | `gravel_road.png` | `p.xy / 5.0` | `(1.0, 1.0, 1.0)` | `0.00020` |
| 7 | `RoadMarking` | *(untextured solid white)* | `0` | `(0.91, 0.90, 0.85)` | `0.00080` |
| 8 | `Field` | `field_crop.png` | `p.xy / 22.0` | `(1.0, 1.0, 1.0)` | `0.0` |
| 9 | `BuildingRoof` | `building_roof.png` | `p.xy / 7.0` | `(1.0, 1.0, 1.0)` | `0.0` |
| 10 | `RoadGravel` | `gravel_road.png` | `p.xy / 5.0` | `(1.0, 1.0, 1.0)` | `0.00045` |
| 11 | `RoadDirt` | `dirt_trail.png` | `p.xy / 6.0` | `(1.0, 1.0, 1.0)` | `0.00045` |
| 12 | `RoadEdgeLine` | *(untextured solid white)* | `0` | `(0.93, 0.94, 0.95)` | `0.00080` |
| 13 | `RoadDitch` | `dirt_trail.png` | `p.xy / 6.0` | `(1.0, 1.0, 1.0)` | `0.0` |
| 14 | `TreeTrunk` | `tree_bark.png` | wall tangent `/ 2.0`, `-p.z / 3.5` | `(1.0, 1.0, 1.0)` | `0.0` |
| 15 | `TreeConifer` | `foliage_conifer.png` | `p.xy / 4.5` | `(1.0, 1.0, 1.0)` | `0.0` |
| 16 | `TreeBroadleaf` | `foliage_broadleaf.png` | `p.xy / 4.2` | `(1.0, 1.0, 1.0)` | `0.0` |
| 17 | `Bush` | `foliage_broadleaf.png` | `p.xy / 4.2` | `(1.0, 1.0, 1.0)` | `0.0` |
| 18 | `Rock` | `rock_cliff.png` | `p.xy / 10.0` | `(1.16, 1.12, 1.04)` | `0.0` |
| 19 | `BuildingCream` | `building_facade.png` | wall tangent `/ 10.0`, `-p.z / 6.2` | `(1.06, 1.04, 0.98)` | `0.0` |
| 20 | `BuildingPeach` | `building_facade.png` | wall tangent `/ 10.0`, `-p.z / 6.2` | `(1.12, 0.88, 0.76)` | `0.0` |
| 21 | `BuildingSage` | `building_facade.png` | wall tangent `/ 10.0`, `-p.z / 6.2` | `(0.86, 1.00, 0.90)` | `0.0` |
| 22 | `BuildingOchre` | `building_facade.png` | wall tangent `/ 10.0`, `-p.z / 6.2` | `(1.10, 0.98, 0.70)` | `0.0` |
| 23 | `BuildingRoofSlate` | `building_roof.png` | `p.xy / 7.0` | `(0.42, 0.56, 0.76)` | `0.0` |

> **Why batch by material (14–24 draw calls per visible chunk) in Phase 1 instead of one giant texture atlas?**
> 1. Zero texture-bleed seams when mipmapping or filtering at shallow grazing angles (`road`, `roof`, `windows`)!
> 2. Free `REPEAT` wrapping without manual `fract()` math in the fragment shader!
> 3. Zero `sampler2DArray` format mismatches when a user supplies differently sized PNGs in a custom texture pack!
> 4. ~20–60 visible chunks × ~5–12 active materials = ~150–400 small draw calls (or merged into a single chunk-group buffer per material → **≤ 24 draw calls total per frame!** — trivial for both desktop GPUs and Mali Android TV!).

---

## 4. Phase 0 — Docker Builder Image Changes (Required Before App Code!)

> [!CAUTION]
> **Rollout order:** Update, build, verify, and publish `kinetiqo/trainer-builder-multiplatform-gpu:1.2` **before** merging `CMakeLists.txt` changes that require `Qt6::ShaderTools` and `Qt6::GuiPrivate`. Otherwise CI builds on the old `1.0` image will fail at configure time.

### 4.1 `docker/apt-packages.txt`
Append Vulkan development headers so `WrapVulkanHeaders` resolves cleanly on Linux x64 and Linux ARM64:
```diff
 libgl1-mesa-dev
 libegl1-mesa-dev
+libvulkan-dev
 libxkbcommon-dev
```
*(Do **not** bundle `libvulkan.so.1`, `libGL.so.1`, `libEGL.so.1`, `libGLX.so.0`, or `libdrm.so.2` inside Linux AppImages — they must always come from the user's host GPU driver!)*

### 4.2 `docker/Dockerfile`
Add **`qtshadertools`** to **every** `aqt install-qt` call in Stage 2 (`qt-fetcher`) so:
- `/opt/Qt/current/bin/qsb` exists on Linux x64 and Linux ARM64 hosts (used by `qt_add_shaders()` during native AND cross-builds!),
- `Qt6ShaderToolsConfig.cmake` exists in `/opt/Qt/current`, all 4 Android ABI kits, and `/opt/qt-target` (`win64_msvc2022_64`).

Also bump the image label version to match `version_builder.txt`.

```diff
 # Stage 2: Qt 6.12.1 fetcher
-    && /opt/aqt-venv/bin/aqt install-qt "${qt_host}" desktop "${QT_VERSION}" "${qt_arch}" -m qtconnectivity qtspeech qtmultimedia --outputdir /opt/Qt \
+    && /opt/aqt-venv/bin/aqt install-qt "${qt_host}" desktop "${QT_VERSION}" "${qt_arch}" -m qtconnectivity qtspeech qtmultimedia qtshadertools --outputdir /opt/Qt \
     && qt_install_dir="$(find "/opt/Qt/${QT_VERSION}" -mindepth 1 -maxdepth 1 -type d -print -quit)" \
     && test -n "${qt_install_dir}" \
     && ln -s "${qt_install_dir}" /opt/Qt/current \
     && if [[ "${TARGETARCH}" == "amd64" ]]; then \
          for android_arch in android_arm64_v8a android_armv7 android_x86_64 android_x86; do \
-           /opt/aqt-venv/bin/aqt install-qt all_os android "${QT_VERSION}" "${android_arch}" -m qtconnectivity qtspeech qtmultimedia --outputdir /opt/Qt; \
+           /opt/aqt-venv/bin/aqt install-qt all_os android "${QT_VERSION}" "${android_arch}" -m qtconnectivity qtspeech qtmultimedia qtshadertools --outputdir /opt/Qt; \
          done \
          && find "/opt/Qt/${QT_VERSION}" -maxdepth 2 -type d -name 'bin' -path '*/android_*/bin' -exec chmod 0755 {} + \
          && find "/opt/Qt/${QT_VERSION}" -path '*/android_*/bin/*' -type f -exec chmod 0755 {} + \
-         && /opt/aqt-venv/bin/aqt install-qt windows desktop "${QT_VERSION}" win64_msvc2022_64 -m qtconnectivity qtspeech qtmultimedia --outputdir /tmp/qt-win-dl \
+         && /opt/aqt-venv/bin/aqt install-qt windows desktop "${QT_VERSION}" win64_msvc2022_64 -m qtconnectivity qtspeech qtmultimedia qtshadertools --outputdir /tmp/qt-win-dl \
```
```diff
 # Stage 9: Final label
-LABEL org.opencontainers.image.title="Kinetiqo Trainer Multiplatform Builder v1.1" \
-      org.opencontainers.image.description="Ubuntu 24.04 Qt 6.12.1, Rust, AppImage, and (amd64) Android + Windows x64 cross-builder" \
-      org.opencontainers.image.version="1.1" \
+LABEL org.opencontainers.image.title="Kinetiqo Trainer Multiplatform Builder v1.2" \
+      org.opencontainers.image.description="Ubuntu 24.04 Qt 6.12.1 (incl. ShaderTools/QRhi), Rust, AppImage, and (amd64) Android + Windows x64 cross-builder" \
+      org.opencontainers.image.version="1.2" \
       org.kinetiqo.qt.version="${QT_VERSION}"
```

### 4.3 `version_builder.txt`, `docker/buildx-bake.hcl`, `docker/windows-builder.lock.json`, `build.sh`, and CI Workflows
- **`version_builder.txt`:** `1.0` → `1.2`
- **`docker/buildx-bake.hcl`:**
  - `tags`: change `trainer-builder-multiplatform` → `trainer-builder-multiplatform-gpu`
  - `variable "TAG" { default = "1.2" }` and bump cache scope `multiplatform-builder-v1` → `multiplatform-builder-v2`
- **`docker/windows-builder.lock.json`:**
  - `image.repository`: `"kinetiqo/trainer-builder-multiplatform-gpu"`
  - `image.revision`: `"1.2"`
  - `image.tag`: `"1.2"`
  - `toolchain.qt.modules`: add `"qtshadertools"`
- **`build.sh` & `.github/workflows/{build-and-publish,build-app,build-android}.yml`:**
  - Update `BUILDER_REPO` / `DOCKER_REPO` / `builder_image` references from `kinetiqo/trainer-builder-multiplatform` → `kinetiqo/trainer-builder-multiplatform-gpu`.

### 4.4 `docker/windows-toolchain-probe/CMakeLists.txt` & `qt_probe.cpp`
Verify **both** `Qt6::GuiPrivate` (`<rhi/qrhi.h>`), `QRhiWidget`, **and** host `qsb` shader baking (`qt_add_shaders`) during image build!

```cmake
# docker/windows-toolchain-probe/CMakeLists.txt (append to M2 section)
find_package(Qt6 6.12 REQUIRED COMPONENTS
    Widgets GuiPrivate ShaderTools Sql Xml Bluetooth Network TextToSpeech Multimedia)
qt_standard_project_setup()

add_executable(qt-probe WIN32
    qt_probe.cpp
    raw_probe.rc
)
qt_add_shaders(qt-probe "probe_shaders"
    PREFIX "/shaders"
    GLSL "300 es,330,440"
    HLSL 50
    MSL 12
    SPIRV 100
    FILES
        probe.vert
        probe.frag
)
target_link_libraries(qt-probe PRIVATE
    Qt6::Widgets
    Qt6::GuiPrivate
    Qt6::Sql
    Qt6::Xml
    Qt6::Bluetooth
    Qt6::Network
    Qt6::TextToSpeech
    Qt6::Multimedia
    bcrypt
    winmm
)
```
`docker/windows-toolchain-probe/probe.vert`:
```glsl
#version 440
layout(location = 0) in vec2 aPos;
void main() { gl_Position = vec4(aPos, 0.0, 1.0); }
```
`docker/windows-toolchain-probe/probe.frag`:
```glsl
#version 440
layout(location = 0) out vec4 fragColor;
void main() { fragColor = vec4(0.0, 1.0, 0.0, 1.0); }
```
`docker/windows-toolchain-probe/qt_probe.cpp`:
```cpp
#include <QApplication>
#include <QBluetoothDeviceDiscoveryAgent>
#include <QFile>
#include <QRhiWidget>
#include <QTextToSpeech>
#include <rhi/qrhi.h>

class ProbeRhiWidget : public QRhiWidget {
    Q_OBJECT
public:
    explicit ProbeRhiWidget(QWidget *parent = nullptr) : QRhiWidget(parent) {}
protected:
    void initialize(QRhiCommandBuffer *) override {}
    void render(QRhiCommandBuffer *) override {}
};

int main(int argc, char *argv[]) {
    QApplication app(argc, argv);
    ProbeRhiWidget w;
    QBluetoothDeviceDiscoveryAgent bt;
    QTextToSpeech tts;
    const bool hasVert = QFile::exists(QStringLiteral(":/shaders/probe.vert.qsb"));
    const bool hasFrag = QFile::exists(QStringLiteral(":/shaders/probe.frag.qsb"));
    Q_UNUSED(w); Q_UNUSED(bt); Q_UNUSED(tts);
    return (hasVert && hasFrag) ? 0 : 1;
}

#include "qt_probe.moc"
```

### 4.5 `docker/verify-builder.sh`
Add these assertions to catch broken `qsb` / `GuiPrivate` / `Vulkan` headers immediately:
```bash
# Host Qt (Linux x64 / Linux ARM64)
test -x "${QT_ROOT_DIR}/bin/qsb" || { echo "::error::Missing host qsb tool"; exit 1; }
"${QT_ROOT_DIR}/bin/qsb" --version
test -f "${QT_ROOT_DIR}/lib/cmake/Qt6ShaderTools/Qt6ShaderToolsConfig.cmake"
test -f "${QT_ROOT_DIR}/lib/cmake/Qt6GuiPrivate/Qt6GuiPrivateConfig.cmake"
test -f /usr/include/vulkan/vulkan.h || { echo "::error::Missing libvulkan-dev headers"; exit 1; }

# Inside x86_64 Android loop:
test -f "${kit_dir}/lib/cmake/Qt6ShaderTools/Qt6ShaderToolsConfig.cmake" || {
  echo "::error::Missing Qt6ShaderTools in ${kit_dir}"; exit 1;
}
test -f "${kit_dir}/lib/cmake/Qt6GuiPrivate/Qt6GuiPrivateConfig.cmake" || {
  echo "::error::Missing Qt6GuiPrivate in ${kit_dir}"; exit 1;
}

# Inside x86_64 Windows cross block:
test -f "${QT_TARGET_ROOT}/lib/cmake/Qt6ShaderTools/Qt6ShaderToolsConfig.cmake"
test -f "${QT_TARGET_ROOT}/lib/cmake/Qt6GuiPrivate/Qt6GuiPrivateConfig.cmake"
```
> **Note on `aqtinstall` host-tool cross-compile:** On Windows cross-builds, `cmake/toolchains/windows-x64-clang-cl.cmake` already sets `QT_HOST_PATH=/opt/Qt/current` and `QT_FORCE_FIND_TOOLS=TRUE`. If `qt_add_shaders()` complains it cannot find `Qt6::qsb`, verify `QT_HOST_PATH/lib/cmake/Qt6ShaderToolsTools/Qt6ShaderToolsToolsConfig.cmake` exists in the host kit and add `find_package(Qt6 REQUIRED COMPONENTS ShaderToolsTools)` only when `CMAKE_CROSSCOMPILING` is true — otherwise `qt6_add_shaders` picks it up automatically via `QT_HOST_PATH`.

### 4.6 Builder Image Verification & Publish Command
```bash
# Build & test locally (multi-arch or amd64 first):
docker buildx bake -f docker/buildx-bake.hcl --set builder.platform=linux/amd64 --load
docker run --rm kinetiqo/trainer-builder-multiplatform-gpu:1.2 /usr/local/bin/verify-builder

# Inspect qsb cross-target support:
docker run --rm kinetiqo/trainer-builder-multiplatform-gpu:1.2 \
  /opt/Qt/current/bin/qsb --glsl "300 es,330,440" --hlsl 50 --msl 12 --spirv 100 -o /tmp/t.qsb \
  /opt/windows-cross/probe/probe.vert
```

> **Windows x64 HLSL note (no `fxc.exe` on Linux):** When `qsb` runs on Linux, it embeds **HLSL SM 5.0 source text** (not precompiled DXBC bytecode) inside `.qsb`. At runtime on Windows 10/11, Qt's D3D11 backend compiles it once per pipeline using the OS-inbox `d3dcompiler_47.dll` (and Windows caches shader blobs per driver!). This requires **zero** Wine/FXC tooling in Docker and adds ~20–80 ms one-time warmup on first frame.

---

## 5. Cross-Platform Build, Manifest & Packaging Changes

### 5.1 `CMakeLists.txt`
1. **Add `GuiPrivate` and `ShaderTools` (app target only — keep `test-terrain-3d` GPU-free!):**
```cmake
find_package(Qt6 6.12 REQUIRED COMPONENTS
    Widgets GuiPrivate ShaderTools Sql Xml Bluetooth Network TextToSpeech)
```
2. **Add new GPU backend source files to `kinetiqo-trainer`:**
```cmake
    src/terrain/terrainrenderbackend.h
    src/terrain/qrhiterrainviewwidget.h src/terrain/qrhiterrainviewwidget.cpp
    src/terrain/terrainoverlaywidget.h src/terrain/terrainoverlaywidget.cpp
    src/terrain/terrainmeshgpuconverter.h src/terrain/terrainmeshgpuconverter.cpp
```
*(Notice `terrainmeshgpuconverter.{h,cpp}` is pure `Qt6::Core + Qt6::Gui` with NO `QRhi` dependency — so it can be unit-tested inside headless `test-terrain-3d`!)*
3. **Link `Qt6::GuiPrivate` (NOT `Qt6::ShaderTools` — `.qsb` files are build-time only, zero extra DLL/SO bloat!):**
```cmake
target_link_libraries(kinetiqo-trainer PRIVATE
    Qt6::Widgets Qt6::GuiPrivate Qt6::Sql Qt6::Xml Qt6::Bluetooth Qt6::Network Qt6::TextToSpeech TIFF::tiff)
```
4. **Compile cross-platform `.qsb` shaders cleanly:**
```cmake
qt_add_shaders(kinetiqo-trainer "terrain_shaders"
    PREFIX "/shaders"
    GLSL "300 es,330,440"
    HLSL 50
    MSL 12
    SPIRV 100
    FILES
        shaders/terrain_basic.vert
        shaders/terrain_basic.frag
        shaders/sky_dome.vert
        shaders/sky_dome.frag
)
```
5. **Tag Android TV builds so runtime defaults automatically pick `Low (TV)`:**
```cmake
if(ANDROID AND KINETIQO_ANDROID_FLAVOR STREQUAL "tv")
    target_compile_definitions(kinetiqo-trainer PRIVATE KINETIQO_ANDROID_TV=1)
endif()
```
6. **Keep `test-terrain-3d` completely headless:**
   - Do **NOT** link `Qt6::Widgets`, `Qt6::GuiPrivate`, or `Qt6::ShaderTools` to `test-terrain-3d`.
   - Add `src/terrain/terrainmeshgpuconverter.{h,cpp}` to `test-terrain-3d` to verify interleaved vertex packing, camera-relative offsets, winding/normal sign, UV math, and RGBA8 conversion in CI without a GPU!

### 5.2 Android Manifests (`phone` and `tv`)
Add to **both** [packaging/android/phone/AndroidManifest.xml](file:///C:/Users/lhota/WORKING/kinetiqo-trainer/packaging/android/phone/AndroidManifest.xml) and [packaging/android/tv/AndroidManifest.xml](file:///C:/Users/lhota/WORKING/kinetiqo-trainer/packaging/android/tv/AndroidManifest.xml):
```xml
    <uses-feature android:glEsVersion="0x00030000" android:required="false" />
    <uses-feature android:name="android.hardware.vulkan.version" android:required="false" />
```
> **Why `required="false"`?** Google Play hides apps with `required="true"` from older Android TV sticks/boxes whose GLES feature bit is quirky, and our runtime automatically falls back to `SoftwareTerrainRenderer` if ES 3.0 initialization fails! Also keep `android:hardwareAccelerated="true"` (already set on both manifests).

### 5.3 Linux AppImage Packaging (`build.sh`)
After `linuxdeploy --plugin qt` runs in [build.sh](file:///C:/Users/lhota/WORKING/kinetiqo-trainer/build.sh#L1039-L1046), add an explicit check guaranteeing:
1. `xcbglintegrations` IS bundled (required for X11 GLX/EGL OpenGL context creation):
```bash
test -d "$STAGE/usr/plugins/xcbglintegrations" || {
  echo "[ERROR] AppImage missing Qt xcbglintegrations plugin dir" >&2; exit 1;
}
```
2. Host GPU drivers are **NOT** bundled (prevents Mesa/NVIDIA ABI crashes on user machines):
```bash
for bad in 'libGL.so*' 'libEGL.so*' 'libGLX.so*' 'libvulkan.so*' 'libdrm.so*' 'libcuda*.so*' 'libnvidia*.so*'; do
  if find "$STAGE/usr/lib" -maxdepth 2 -name "$bad" | grep -q .; then
    echo "[ERROR] AppImage must not bundle host GPU driver lib: $bad" >&2; exit 1;
  fi
done
```
*(If `linuxdeploy` accidentally pulls any of those in, pass `--exclude-library` for them.)*

### 5.4 Windows x64 Cross-Packaging (`scripts/package-windows-cross.py`)
- `opengl32.dll`, `d3d11.dll`, `d3d12.dll`, `dxgi.dll`, and `dcomp.dll` are already in `WINDOWS_SYSTEM_DLLS`.
- Qt loads `vulkan-1.dll` and `d3dcompiler_47.dll` dynamically (`LoadLibrary`), so PE closure stays clean. Add `"d3dcompiler_47.dll"` and `"vulkan-1.dll"` to `WINDOWS_SYSTEM_DLLS` only if a future Qt update imports them statically.
- No extra Qt plugin directories are required for `QRhi` D3D11/OpenGL/Vulkan on Windows.
- Wine CI tests: keep `test-terrain-3d` CPU-only (`SoftwareTerrainRenderer`). Do **not** require Wine D3D11/Vulkan execution.

### 5.5 `src/main.cpp` `QSurfaceFormat` Policy
Before `QApplication app(argc, argv);`, set a safe **default surface format only when OpenGL/GLES is used** (do **not** force desktop Core 3.3 on Android/ARM!):
```cpp
#include <QSurfaceFormat>

QSurfaceFormat fmt;
fmt.setDepthBufferSize(24);
fmt.setStencilBufferSize(8);
#if defined(Q_OS_ANDROID) || (defined(Q_OS_LINUX) && (defined(__aarch64__) || defined(__arm__)))
fmt.setRenderableType(QSurfaceFormat::OpenGLES);
fmt.setVersion(3, 0);
#elif defined(Q_OS_LINUX)
fmt.setVersion(3, 3);
fmt.setProfile(QSurfaceFormat::CoreProfile);
#endif
QSurfaceFormat::setDefaultFormat(fmt);
```
*(On Windows x64, D3D11 ignores `QSurfaceFormat` GL version/profile cleanly, and `QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts)` is harmless if enabled before `QApplication`.)*

---

## 6. Authoritative Phase 1 Implementation Blueprint (Code Ready to Implement)

**Goal of Phase 1:** Get a **rock-solid, 60 FPS GPU-rendered view of existing `TerrainMeshChunk` scenes** on all 5 targets **with zero changes to OSM builders or route caches**, matching (and sharply exceeding!) `SoftwareTerrainRenderer` quality (native resolution, mipmaps, anisotropic filtering, smooth horizon, crisp white road markings, zero field-over-road glitches).

### 6.1 Shaders (GLSL 440 → `.qsb`, Strict ES 3.00 Compatible)

#### `shaders/sky_dome.vert`
```glsl
#version 440
layout(location = 0) out vec2 vUv;
void main() {
    // Fullscreen triangle — no vertex buffer required!
    vec2 pos = vec2((gl_VertexIndex == 1) ? 3.0 : -1.0,
                    (gl_VertexIndex == 2) ? 3.0 : -1.0);
    vUv = 0.5 * pos + 0.5;
    gl_Position = vec4(pos, 0.9999, 1.0);
}
```

#### `shaders/sky_dome.frag`
```glsl
#version 440
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform SkyUbo {
    vec4 zenithColor;    // rgb = linear/srgb color, a = yFlipFlag (1.0 if yUpInFramebuffer==false)
    vec4 horizonColor;   // rgb = color
};

void main() {
    float t = (zenithColor.a > 0.5) ? vUv.y : (1.0 - vUv.y);
    float blend = clamp(t * 1.4, 0.0, 1.0);
    fragColor = vec4(mix(zenithColor.rgb, horizonColor.rgb, blend), 1.0);
}
```

#### `shaders/terrain_basic.vert`
```glsl
#version 440
layout(location = 0) in vec3 inRelPos;   // CPU-computed (chunkVertex - cameraPos) for precision!
layout(location = 1) in vec3 inNormal;   // flat or smooth Z-up unit normal
layout(location = 2) in vec2 inUv;

layout(std140, binding = 0) uniform FrameUbo {
    mat4 mvp;              // rhi->clipSpaceCorrMatrix() * proj * camRelativeView
    vec4 lightDirAndBias;  // xyz = normalized sun dir, w = depthPull NDC bias (0..0.001)
    vec4 tintAndTexFlag;   // rgb = material tint/solid color, w = 1.0 textured / 0.0 solid
    vec4 fogColorAndStart; // rgb = fog color, w = fogStartMeters
    vec4 fogParams;        // x = invFogSpan (0 disables fog), y = isFoliage, z = isBuildingWall, w = isRock
};

layout(location = 0) out vec3 vNormal;
layout(location = 1) out vec2 vUv;
layout(location = 2) out float vCamDist;

void main() {
    vec4 clip = mvp * vec4(inRelPos, 1.0);
    // Deterministic cross-API depth bias (replaces inconsistent glPolygonOffset units).
    // Works identically on D3D11, Vulkan, Metal, OpenGL 3.3, and OpenGL ES 3.0!
    clip.z -= lightDirAndBias.w * clip.w;
    gl_Position = clip;
    vNormal = inNormal;
    vUv = inUv;
    vCamDist = length(inRelPos);
}
```

#### `shaders/terrain_basic.frag`
```glsl
#version 440
layout(location = 0) in vec3 vNormal;
layout(location = 1) in vec2 vUv;
layout(location = 2) in float vCamDist;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform FrameUbo {
    mat4 mvp;
    vec4 lightDirAndBias;
    vec4 tintAndTexFlag;
    vec4 fogColorAndStart;
    vec4 fogParams;
};

layout(binding = 1) uniform sampler2D uAlbedo;

void main() {
    vec3 n = normalize(vNormal);
    if (n.z < 0.0) n = -n;
    vec3 lightDir = normalize(lightDirAndBias.xyz);
    float illum = max(0.0, dot(n, lightDir));
    float skyFactor = clamp(n.z, 0.0, 1.0);
    float slopeAo = 0.86 + 0.14 * skyFactor;

    float isFoliage = fogParams.y;
    float isBuildingWall = fogParams.z;
    float isRock = fogParams.w;

    float sunWeight = mix(0.74, 0.68, isFoliage);
    float baseAmb = mix(0.28, 0.38, isFoliage);
    baseAmb = mix(baseAmb, 0.42, isRock);
    baseAmb = mix(baseAmb, 0.50, isBuildingWall);
    float hemiAmb = baseAmb + 0.22 * skyFactor;

    vec3 ambColor = mix(vec3(0.88, 0.94, 1.06), vec3(0.98, 0.98, 1.00), isBuildingWall);
    vec3 sunColor = vec3(1.06, 1.02, 0.96);
    vec3 shade = (hemiAmb * ambColor + illum * sunWeight * sunColor) * slopeAo;

    vec3 albedo = (tintAndTexFlag.w > 0.5)
        ? texture(uAlbedo, vUv).rgb * tintAndTexFlag.rgb
        : tintAndTexFlag.rgb;
    vec3 lit = clamp(albedo * shade, 0.0, 1.0);

    float invFogSpan = fogParams.x;
    if (invFogSpan > 0.0) {
        float fogF = clamp((vCamDist - fogColorAndStart.w) * invFogSpan, 0.0, 1.0);
        lit = mix(lit, fogColorAndStart.rgb, fogF);
    }
    fragColor = vec4(lit, 1.0);
}
```
> **Precision & Android TV note:** Keep `inRelPos` strictly camera-relative! In Phase 1, each chunk's `model` matrix translates `chunk.worldOrigin - cameraPos` on the CPU using `double` arithmetic, then computes `mvp = rhi->clipSpaceCorrMatrix() * proj * camAtZeroView * chunkOffsetMatrix`. Even a route 50 km across produces millimeter-accurate vertex positions on Mali-G31!

### 6.2 `src/terrain/terrainmeshgpuconverter.{h,cpp}` (Pure QtGui — Headless Testable!)
Converts any `TerrainMeshChunk` (on a background thread!) into compact interleaved per-material draw batches matching `softwarerenderer.cpp`'s exact UVs and normal orientation:

```cpp
// src/terrain/terrainmeshgpuconverter.h
#pragma once
#include "terrainmeshchunker.h"
#include <QByteArray>
#include <QVector>
#include <cstdint>

namespace Terrain3D {

// 32 bytes/vertex — tightly packed, aligned for all QRhi backends & GLES 3.0.
struct GpuVertex {
    float px, py, pz;   // chunk-local position (relative to worldOrigin)
    float nx, ny, nz;   // unit normal, flipped so nz >= 0
    float u, v;         // world-scale UV matching softwarerenderer.cpp
};
static_assert(sizeof(GpuVertex) == 32);

struct GpuMaterialBatch {
    quint8 material = 0;      // MeshMaterial (0..23), or 255 = Terrain steep rock (normal.z < 0.45)
    quint32 firstVertex = 0;
    quint32 vertexCount = 0;
};

struct GpuChunkPayload {
    qint64 column = 0;
    qint64 row = 0;
    QVector3D worldOrigin;
    QVector3D localMin;
    QVector3D localMax;
    QByteArray interleavedVertices; // contiguous array of GpuVertex
    QVector<GpuMaterialBatch> batches;
};

class TerrainMeshGpuConverter final {
public:
    static GpuChunkPayload convert(const TerrainMeshChunk &chunk);
    static QImage toRgba8Texture(const QImage &src, int maxTextureSize);
};

} // namespace Terrain3D
```
Key rules inside `convert()`:
- Bucket triangles by `batchKey` (`mat == Terrain && normal.z() < 0.45F ? 255 : mat`).
- Skip degenerate triangles (`normal.lengthSquared() < 1e-10F`).
- Flip `if (normal.z() < 0.0F) normal = -normal;`.
- Compute `(u, v)` using the exact table in Section 3 (note: wall-tangent projection for `Building*` and `TreeTrunk` uses `worldPos = localPos + worldOrigin` so texture alignment stays seamless across chunk boundaries!).
- `toRgba8Texture()` calls `convertToFormat(QImage::Format_RGBA8888)` and downscales smoothly with `Qt::SmoothTransformation` if `max(w, h) > maxTextureSize` (512 px on TV, 1024 px on phone, 2048 px on desktop).

### 6.3 `src/terrain/terrainrenderbackend.h`
```cpp
#pragma once
#include <QString>
#include <QtGlobal>

namespace Terrain3D {

enum class GraphicsBackendChoice : quint8 {
    Auto = 0,
    Direct3D11 = 1,
    Direct3D12 = 2,
    Vulkan = 3,
    OpenGL = 4,     // Desktop GL on Linux/Win, OpenGL ES 3.0 on Android/ARM
    Metal = 5,
    SoftwareCpu = 6
};

struct TerrainRenderConfig {
    GraphicsBackendChoice backend = GraphicsBackendChoice::Auto;
    int maxTextureSize = 2048;     // 512 TV, 1024 phone/ARM, 2048 PC
    int anisotropy = 8;            // 1, 2, 4, 8, 16
    int msaaSamples = 4;           // 1, 2, 4, 8 (clamped to rhi->supportedSampleCounts())
    bool fxaaEnabled = false;
    bool enableTextures = true;
    bool enableAtmosphere = true;
    bool enableFog = true;
    bool enableWind = true;
    int shadowQuality = 2;         // 0 Off, 1 Low, 2 Med, 3 High
    int targetMaxFps = 60;         // 30 on Android TV
    qint64 vramBudgetBytes = 512LL * 1024LL * 1024LL; // 96 MB TV, 256 MB phone
    QString texturePackPath;
};

} // namespace Terrain3D
```

### 6.4 `src/terrain/qrhiterrainviewwidget.{h,cpp}` — Lifecycle & Safety Checklist
Subclass `QRhiWidget` (from `<QRhiWidget>`, `<rhi/qrhi.h>`):
1. **API selection in constructor** (`setApi(...)`):
   - `KINETIQO_ANDROID_TV` or `Q_OS_ANDROID` → `QRhiWidget::Api::OpenGL` (GLES 3.0; optional Vulkan opt-in only on API 29+ when explicitly chosen!).
   - `Q_OS_WIN` → `QRhiWidget::Api::Direct3D11` (fallback `OpenGL` → `Vulkan` → `fallbackRequested`).
   - `Q_OS_LINUX` → `QRhiWidget::Api::OpenGL` (fallback `Vulkan` → `fallbackRequested`).
   - Respect `TerrainRenderConfig::backend` override from `QSettings("terrain3d/graphicsBackend")`.
   - Set `setSampleCount(clampedSamples)` after checking `rhi()->supportedSampleCounts()`.
   - Set `setColorBufferFormat(QRhiWidget::TextureFormat::RGBA8)` (safe on all GLES 3.0/Mali/D3D11/Vulkan).
2. **`initialize(QRhiCommandBuffer *cb)`**:
   - Guard `if (!rhi()) { emit fallbackRequested(QStringLiteral("QRhi unavailable")); return; }`.
   - Load `:/shaders/sky_dome.{vert,frag}.qsb` and `:/shaders/terrain_basic.{vert,frag}.qsb` via `QShader::fromSerialized()`. If invalid → emit `fallbackRequested(...)`.
   - Build `QRhiSampler` with **`Linear` min/mag + `Linear` mipmap mode** (`Repeat` wrap; clamp anisotropy to `rhi()->isFeatureSupported(QRhi::AnisotropicTextureFiltering)` — `QSG`/QRhi exposes `anisotropy` in `QRhiSampler::setMaxAnisotropy`!).
   - Upload all 13 bundled textures (`:/textures/*.png`) via `TerrainMeshGpuConverter::toRgba8Texture()` + `QRhiTexture::MipMapped | UsedWithGenerateMips` + `u->generateMips(tex)` inside `resourceUpdates`! *(Verify `UsedWithGenerateMips` works on ES 3.0; fallback to non-mipped if texture isn't supported.)*
   - Create `skyPipeline` (depth test `Off`, depth write `false`, `CullNone`) and `terrainPipeline` (depth test `true`, depth write `true`, `LessOrEqual`, `CullNone`, vertex layout `GpuVertex` 32B stride: `loc0 Float3 @0`, `loc1 Float3 @12`, `loc2 Float2 @24`, SRB binding 0 UBO + binding 1 sampler).
   - **Check `renderTarget()` changes:** Whenever `renderTarget()->renderPassDescriptor()` or `sampleCount()` changes (resize, Android resume, AA change), recreate pipelines cleanly!
   - **Critical error handling:** Any `pipeline->create()` failure emits `fallbackRequested(reason)` once — never `qFatal` or crash during a ride!
3. **`releaseResources()` (CRITICAL for Android & dialog close!):**
   - Reset/delete all `QRhiBuffer`, `QRhiTexture`, `QRhiSampler`, `QRhiShaderResourceBindings`, `QRhiGraphicsPipeline` unique_ptrs cleanly!
   - Keep CPU-side `m_pendingPayloads` / `m_cpuChunks` intact so next `initialize()` seamlessly re-uploads everything after an Android app-switch or screen rotation!
4. **`render(QRhiCommandBuffer *cb)`**:
   - Drain pending `GpuChunkPayload` uploads from worker thread into LRU GPU chunk cache (enforce `vramBudgetBytes`: **96 MB** TV / **256 MB** phone / **512 MB** PC).
   - Frustum-cull chunks against camera view-projection (reuse `TerrainMeshChunker::selectVisible` AABB math — fast CPU check, < 0.05 ms!).
   - Compute camera-relative `mvp` per visible chunk:
     ```cpp
     const QMatrix4x4 corr = rhi()->clipSpaceCorrMatrix();
     QMatrix4x4 proj;
     proj.perspective(static_cast<float>(fovDeg),
                      static_cast<float>(outSize.width()) / qMax(1.0F, static_cast<float>(outSize.height())),
                      0.2F, 4500.0F);
     QMatrix4x4 view;
     view.lookAt(QVector3D(0.0F, 0.0F, 0.0F), forward, up);
     // Per chunk:
     QMatrix4x4 model;
     model.translate(chunk.worldOrigin - cameraPos); // camera-relative RTE!
     const QMatrix4x4 mvp = corr * proj * view * model;
     ```
   - **Single dynamic UBO pool** (or per-draw offset with `rhi()->ubufAlignment()` — **NEVER** call `updateDynamicBuffer` twice on the same offset inside one render pass without dynamic offsets; QRhi batches uploads before the pass!).
     > **HUGE `QRhi` bug trap:** Calling `updateDynamicBuffer(ubo, 0, size, data)` repeatedly between draw calls inside `beginPass`..`endPass` overwrites offset `0` before the GPU executes! You **must** allocate one dynamic UBO of `alignedSize * maxDraws` and bind each draw with **`QRhiCommandBuffer::DynamicOffset(0, drawIdx * alignedSize)`**!
   - Record pass:
     1. Clear color + depth (`1.0F`).
     2. Draw `skyPipeline` (3 verts, fullscreen triangle).
     3. Draw opaque terrain/field/vegetation/building/water/rock/tree batches (`depthPull = 0.0`).
     4. Draw road shoulder batches (`depthPull = 0.00020`).
     5. Draw road asphalt/gravel/dirt batches (`depthPull = 0.00045`).
     6. Draw road marking/edge-line batches (`depthPull = 0.00080`).
   - Emit `frameRendered(elapsedMs)` for diagnostics HUD (`avgRenderMs`, `visibleChunks`, `drawCalls`, `gpuMemoryMB`, `backendName`).
5. **Non-busy-spin pacing:**
   - Trigger `update()` **only** when camera pose, chunk cache, resize, or settings change (or on a throttled `QTimer` at `30 Hz` TV / `60 Hz` PC when water/wind animations are active).
   - **Stop** the animation timer when `isVisible()` is false (`hideEvent`) or app is backgrounded!
6. **Transparent sibling overlay (`TerrainOverlayWidget`):**
   - Draws GPS coordinates (bottom-right), data attribution (bottom-left), and optional diagnostics panel (top-left) using normal `QPainter`.
   - Has `setAttribute(Qt::WA_TransparentForMouseEvents)` and `setAttribute(Qt::WA_TranslucentBackground)`.
   - Never blocks clicks/slider drags or TV D-pad focus!

### 6.5 `Terrain3DViewWidget` Thin Facade (Zero Churn in `mainwindow.cpp`)
- Internal `QStackedLayout` (`StackAll` or active backend + overlay):
  - Checks `QGuiApplication::platformName() == "offscreen"` OR `graphicsBackend == SoftwareCpu` → mounts existing CPU renderer path.
  - Otherwise tries `QrhiTerrainViewWidget` + `TerrainOverlayWidget`.
  - Connects `QrhiTerrainViewWidget::fallbackRequested` → logs exact `QRhi` failure reason, hides GPU widget, seamlessly switches to `SoftwareTerrainRenderer` for the remainder of the session (**never interrupts a ride or loses state!**).
- Keeps existing CPU-side `sampleGroundOrRoadZ()` and `cameraHitsBuilding()` so camera ground clamping & building-hit lift work identically on both backends!

---

## 7. Full Visual Roadmap (Phases 2–10 — Building on Phase 1)

Once Phase 1 delivers **60 FPS native-resolution GPU rendering**, each visual upgrade layers cleanly on top without rewriting the backend:

### 7.1 Roads, Streets, Curves & Transitions (`pbr_road.{vert,frag}`, Phase 3)
- Switch road UVs to arc-length `(s, t)` (`s` = cumulative meters, `t` = `-1..+1` lateral) + packed `vec4 roadMeta` (`surfaceBlend`, `edgeWear`, `markingMode`, `junctionFade`).
- Height-masked longitudinal transition zones (`8–15 m`) for `Asphalt ↔ Gravel ↔ Dirt`.
- Dual-layer crisp decal atlas for dashed/solid lines, EU crosswalks, stop lines, yield triangles, cycleway icons, and urban manhole covers — razor sharp at shallow cycling grazing angles thanks to **8×–16× anisotropic filtering**!
- Urban stone granite curbs (`14 cm` chamfer), cobblestone/paving sidewalks (`1.0–1.8 m`) with dropped curbs at crossings, Bezier-filleted junctions (`R = 3.5–10 m`), and splitter-island roundabouts (`>= 48` segments).

### 7.2 Buildings, Windows & Roofs (`pbr_building.{vert,frag}`, Phase 4)
- Strictly horizontal eaves and floor-aligned UVs (`3.0–3.2 m` story height, zero cut-off windows).
- Per-building deterministic plaster/brick palette respecting OSM `building:colour`.
- **Fake-interior parallax windows** with sky Fresnel reflection + stone sills/mullions + plinth + eave cornices.
- Clay terracotta, concrete red, dark slate, and standing-seam metal roof variants respecting `roof:shape` / `roof:colour`.

### 7.3 Instanced Forests, Trees, Grass, Flowers & Rocks (`foliage_instanced.{vert,frag}`, Phase 5)
- Replace bulky baked tree triangles with **40-byte `FoliageInstance` records** (~400 KB for 10,000 trees vs ~40 MB merged meshes!).
- Optional dependency-free **`third_party/cgltf.h` (MIT)** loader for `.glb`/`.gltf` LOD 0/1/2 archetypes (spruce, pine, oak, beech, birch, bush, meadow grass, forest fern, wildflowers, rocks) + crossed billboard impostors at distance.
- **GLES 3.0 rule:** Always draw with **`firstInstance = 0`** (separate per-archetype instance buffer or buffer offset).
- Alpha-cutout leaf cards (`alpha < 0.45` discard), two-sided normal flip + backlit sun translucency, height-weighted wind sway, dithered LOD cross-fade.
- Keep route-proximity forest priority + water exclusion + Copernicus DSM inferred canopy stands.

### 7.4 Animated Water & Terrain Realism (Phases 2 & 6)
- **Terrain (`pbr_terrain.{vert,frag}`):** slope/height splatting (grass ↔ rock ↔ forest floor ↔ farmland), dual-scale rotated macro noise to eliminate tiling, aerial perspective fog.
- **Sky (`sky_dome` upgrade):** Rayleigh/Mie scattering, sun disc/halo, drifting fBM clouds, time-of-day moods (`Morning`, `Midday`, `Golden Hour`, `Overcast` — explicitly visual mood only).
- **Water (`water.{vert,frag}`):** dual-scrolling normal maps along flow vector, Fresnel sky reflection, shallow-to-deep tint, shoreline foam, wet darkened banks.

### 7.5 Cascaded Shadow Maps, AA & Tone Mapping (Phase 7)
- **Low/TV:** Shadows Off; optional FXAA.
- **Balanced:** 2-cascade `2048×2048` PCF (`0–180 m`), alpha-tested foliage shadows for dappled road light.
- **High/Ultra:** 3–4 cascades `2048–4096 px`, rotated soft PCF (`0–450 m`), MSAA `4×/8×`.
- Linear HDR → **ACES Filmic tone mapping** → sRGB output (never blows out white plaster!).

### 7.6 Asset & Texture Sourcing Matrix + Licensing Audit (Phase 8)
> [!IMPORTANT]
> **Strict Licensing Rule:** Bundle **only CC0 (Public Domain)** or **MIT originally generated** assets inside the repo/installers. Commercial or personal-use-only packs (Poliigon, mixed Free3D, restricted Meshy tiers) are supported strictly via the **local custom asset pack importer (`pack.json`)**.

| Source | Assets | License | Strategy |
|---|---|---|---|
| **Poliigon** (`#4844`, `#4857`, roofs, windows) | Concrete/clay roofs, windows, plaster | Commercial / Personal | User-local `pack.json` override only |
| **Free3D** (`#56906`, `#67970`, `#48016`, `#3498`, `#5099`, `#2452`, `#8504`) | Trees, birch, meadow/forest grass, flowers | Verify per item (often Personal Use Only) | User-local `.glb` override only |
| **Meshy.ai** (grass, wet grey rock, dark weathered rock) | Ground & rock PBR | Check tier (Free = CC-BY 4.0) | Optional user-local override + attribution |
| **[ambientCG](https://ambientcg.com)** | Asphalt, Road Lines, Paving Stones, Gravel, Grass, Forest Ground, Bark, Rock | **CC0 (Public Domain)** | **Recommended default bundle** (record in `THIRD_PARTY_NOTICES.md`) |
| **[Poly Haven Textures](https://polyhaven.com/textures)** | Roof Tiles, Plaster, Brick, Stone, Leaf Litter, Rock | **CC0 (Public Domain)** | **Recommended default bundle** |
| **[Poly Haven Nature & Outdoor Models](https://polyhaven.com/models/nature)** | Photorealistic **Pine Tree**, woody multi-stem **Bushes/Shrubs**, **Grass Medium 01/02**, **Grass Bermuda**, weed clusters, **Moss 01**, plus **Street Lamps** (*Street & Outdoor* category) | **CC0 (Public Domain)** | **Recommended default hero LOD 0** (decimate for mobile/TV!) |
| **[Quaternius](https://quaternius.com/)** (*Ultimate Nature Pack*, *Stylized Nature MegaKit*) | Complete GLTF/GLB packs: **pines, oaks, birch, bushes, flowers, grass tufts, boulders, rocks** | **CC0 (Public Domain)** | **Recommended default forest/meadow kit** (super clean topology, tiny footprint!) |
| **[KayKit](https://kaylousberg.itch.io/)** (*Forest Nature Pack*, *City Builder Bits*) | Modular **glTF** **pines, rocks, fences, outdoor environment & urban props** | **CC0 (Public Domain)** | **Great Android TV / Low-tier instancing pack** |
| **[Kenney](https://kenney.nl/assets?q=3d)** (*Nature Kit*, *City Kit*; GLB browsers on itch.io & [getcarve.app](https://www.getcarve.app)) | 300+ modular **trees, pines, rocks, fences, benches, road signs, street lamps** (convert `.fbx`/`.obj` → `.glb` via Blender or grab CC0 GLB mirrors) | **CC0 (Public Domain)** | **Great roadside props (fences, signs, bollards, benches)** |
| **[FABREMO Low Poly Nature & Park Props](https://fabremo.com)** | Ready-made 15-model **GLB** kit: **pine trees, rocks, wooden fence, park bench, emissive street lamp** | **CC0 (Public Domain)** | **Fastest drop-in starter pack for Phase 5 testing** |
| **[Poly Pizza](https://poly.pizza) / [OpenGameArt](https://opengameart.org) / Sketchfab** | Individual **trees, bushes, ferns, wildflowers, hedges, fences, farm props** (**must filter explicitly by CC0**) | **CC0 filter only** | Curated supplements (verify every item license before commit!) |
| **Original scripts** (`scripts/generate_terrain_textures.py`, wave normals, EU road decals) | Fallback PNGs, water normals, crosswalk/arrow SVG→PNG | **MIT** | Always bundled offline baseline |

Unified directory contract (`<pack-root>/pack.json`): supports `.png` universally (plus optional `.ktx2`/Basis with ETC2/ASTC/BC7 fallback — **always keep `.png` fallback for Android TV boxes lacking a given compressed format!**) and stores `attribution` displayed in the HUD.

### 7.7 Fullscreen `"3D Setup"` Screen (Phase 9)
Built on `FullscreenAmbientPage` following `.agents/rules/ui-page-design.md`, persisting under `QSettings("terrain3d/*")`:
- **Preset & Engine:** `qualityPreset` (`Low (TV)`, `Balanced`, `High`, `Ultra`, `Custom`), `graphicsBackend` (`Auto`, `D3D11`, `D3D12`, `Vulkan`, `OpenGL/GLES3`, `Metal`, `CPU`), `resolutionScale` / `adaptiveResolution`
- **Image Quality:** `antiAliasing` (`Off`, `FXAA`, `MSAA 2×/4×/8×`), `anisotropy` (`1×/4×/8×/16×`), `maxTextureSize` (`512/1024/2048/4096`), `texturesEnabled`, `texturePackPath`
- **Lighting & Shadows:** `shadowQuality`, `softShadows`, `lightingMood`, `atmosphereEnabled`, `cloudsEnabled`, `fogEnabled`
- **World & Vegetation:** `roadDetail`, `buildingDetail`, `waterQuality`, `terrainUpsample`, `treeDensityPercent`, `grassDensityPercent`, `windEnabled`, `viewDistanceMeters`
- **Overlays & Tools:** `showGpsOverlay`, `showDiagnostics`, `showAttribution`, Route 3D Cache usage/clear, **5-Second Benchmark** (measures avg FPS, 1% low, VRAM, recommends preset), Reset Defaults.
- **D-pad friendly** single-column mode on Android TV; two-column with live preview on desktop.

---

## 8. Device Quality Tiers & Resource Budgets

| Metric | Low (Android TV ARMv7) | Balanced (Phone / Laptop) | High (Desktop GPU) | Ultra (Dedicated GPU) |
|---|---|---|---|---|
| **Default API** | OpenGL ES 3.0 | D3D11 (Win) / GL / GLES 3 | D3D11 / Vulkan / GL | D3D12 / Vulkan |
| **Target FPS / Res** | 30 FPS @ 720p | 60 FPS @ 1080p | 60 FPS @ 1080p–1440p | 60+ FPS @ 1440p–4K |
| **Anti-Aliasing** | Off / FXAA | FXAA | MSAA 4× | MSAA 4×–8× |
| **Anisotropy** | 2× | 4×–8× | 8×–16× | 16× |
| **Shadows** | Off | 2-cascade 2048 px | 3-cascade 2048 px | 4-cascade 4096 px |
| **Max Texture Size** | 512 px | 1024 px | 2048 px | 4096 px |
| **Tree Instances** | ≤ 600 | ≤ 2,500 | ≤ 6,000 | ≤ 12,000+ |
| **Grass / Flowers** | Off | `0–40 m` | `0–75 m` | `0–120 m` |
| **VRAM Budget** | ≤ 96 MB | ≤ 256 MB | ≤ 512 MB | ≤ 1.5 GB |
| **Draw Calls / Frame** | ≤ 60 | ≤ 150 | ≤ 300 | ≤ 500 |

---

## 9. Phased Execution Plan & Acceptance Gates (AI Build Checklist)

An AI implementing this concept end-to-end MUST proceed in exact order and pass each gate before advancing:

| Phase | Action | Hard Verification Gate |
|---:|---|---|
| **0** | Apply Section 4 Docker changes (`apt-packages.txt`, `Dockerfile`, `verify-builder.sh`, `windows-toolchain-probe/`, `version_builder.txt=1.2`, `buildx-bake.hcl`, `windows-builder.lock.json`). Build & publish `kinetiqo/trainer-builder-multiplatform-gpu:1.2` (`linux/amd64` + `linux/arm64`). | `verify-builder` passes on both `amd64` & `arm64`; `qsb` cross-compiles `probe.{vert,frag}` to `300 es,330,440,hlsl50,msl12,spirv100`; `qt-probe.exe` links `Qt6::GuiPrivate` + embeds `.qsb`. |
| **1** | Implement Section 5 (`CMakeLists.txt`, `AndroidManifest.xml`, `build.sh` AppImage check, `main.cpp` `QSurfaceFormat`) + Section 6 (`shaders/*`, `terrainmeshgpuconverter.*`, `terrainrenderbackend.h`, `qrhiterrainviewwidget.*`, `terrainoverlaywidget.*`, `Terrain3DViewWidget` facade). | `test-terrain-3d` passes headless (incl. new `terrainmeshgpuconverter` tests); Windows x64, Linux x64, Linux ARM64, Android Phone APK, Android TV APK all build cleanly; real preview & ride run at **60 FPS** on desktop (≥ 30 FPS TV) with crisp native resolution, correct colors (no BGRA swap!), road above field, GPS HUD legible, and clean fallback under `QT_QPA_PLATFORM=offscreen`. |
| **2** | Upgrade terrain shader (macro noise anti-tiling, slope splatting) + procedural sky dome + fog. | No tiling bands on distant hills; smooth horizon blending. |
| **3** | Arc-length `(s, t)` road UVs, asphalt variants, decal marking atlas, height-masked gravel/dirt transitions, curbs/sidewalks, Bezier junctions, roundabouts. | Visually matched against `mapy.com` references; zero blocking walls; razor-sharp road lines at grazing angles. |
| **4** | Floor-aligned building UVs, pastel plaster/brick variants, fake-interior parallax windows, clay/concrete/slate roofs, cornices & plinths. | No half-cut windows on angled/sloped walls. |
| **5** | `TerrainInstanceBuffer`, `third_party/cgltf.h`, 3-LOD instanced trees/bushes/grass/flowers/rocks (`firstInstance = 0`), wind sway. | Dense forests & parks; zero trees in water/road; fits VRAM budget per tier. |
| **6** | Dual-scrolling animated water normals, Fresnel reflection, shoreline foam, wet bank darkening. | Grounded rivers/ponds with zero air gaps. |
| **7** | Cascaded Shadow Maps (alpha-tested foliage shadows), PCF, FXAA / MSAA, ACES Filmic tone mapping. | Dappled tree shadows on asphalt; clean edges; toggles live cleanly. |
| **8** | `pack.json` schema, bundled CC0 starter pack (512–1024 px), `scripts/prepare_asset_pack.py`, custom local user pack loader, `THIRD_PARTY_NOTICES.md`. | Zero non-CC0 files in repo; missing slot falls back cleanly. |
| **9** | Fullscreen **`3D Setup`** screen (`FullscreenAmbientPage`) + 5-second benchmark + cache manager + Android TV D-pad focus. | All settings persist & live-apply without disrupting active workout. |
| **10** | Full 5-platform acceptance & 60-min ride soak test (FPS, 1% low, VRAM, thermal, background/resume on Android, modal `openRoutePreview` vs `ActivitySessionWidget`, X11 vs Wayland). | Meets Section 8 budgets on all 5 platforms; zero crashes on driver loss/fallback. |

---

## 10. Critical Risks & Mitigations

| Risk | Concrete Mitigation |
|---|---|
| **Android background/resume/rotation destroys EGL surface** | `releaseResources()` clears all GPU objects while keeping CPU payloads; next `initialize()` re-uploads transparently without losing workout/route. |
| **Modal `openRoutePreview` dialog vs `ActivitySessionWidget` context churn** | Test both widgets opening/closing repeatedly; each owns its own `QRhiWidget` + resources cleanly (never share raw `QRhiBuffer` pointers across dialogs!). |
| **Mali-450/G31 FP16 jitter & Z-fighting** | Camera-relative RTE `inRelPos` computed on CPU + explicit vertex-shader `depthPull` instead of driver-dependent `glPolygonOffset`. |
| **BGRA vs RGBA uploaded texture color swap** | Single enforced helper `TerrainMeshGpuConverter::toRgba8Texture()` + unit test asserting red pixel `(255,0,0)` stays byte `[255,0,0,255]`. |
| **Dynamic UBO overwrite race inside `beginPass..endPass`** | Always allocate `alignedSize * maxDraws` and pass `QRhiCommandBuffer::DynamicOffset(0, drawIdx * alignedSize)`. |
| **Linux AppImage crashes on user's AMD/NVIDIA GPU** | Build-time check rejects bundled `libGL*`/`libEGL*`/`libvulkan*`/`libdrm*` while requiring `xcbglintegrations/`. |
| **Android TV thermal throttle / OOM on 1–2 GB RAM** | `KINETIQO_ANDROID_TV=1` auto-selects `Low (TV)`: GLES 3.0, 512 px cap, 96 MB VRAM LRU cap, 30 Hz demand cap, shadows & grass off. |
| **Broken GPU driver / headless CI / older Windows VM** | Detect `offscreen` / `rhi == nullptr` / pipeline error → log details and seamlessly switch to `SoftwareTerrainRenderer` without dropping the ride. |
| **Qt 6 minor update breaks `Qt6::GuiPrivate` header** | Pin `QT_VERSION=6.12.1` in Docker & catch breakage immediately inside `docker/windows-toolchain-probe/qt_probe.cpp` during image build. |
| **Installer size bloat from HD textures** | Ship compact `512–1024 px` CC0 starter pack (`~15–30 MB`); offer optional 2K/4K HD pack download separately. |
| **Accidental commercial asset redistribution** | `scripts/prepare_asset_pack.py` validates `pack.json` license tags; CI rejects unrecorded files under `textures/` or `models/`. |

---

## 11. Autonomous AI Build, Test & Rebuild Loop (End-to-End Execution Protocol)

When authorized to implement this specification, the AI agent should execute **autonomously from Phase 0 through Phase 10** (editing → building → testing → diagnosing → fixing → rebuilding until green), stopping **only** for irreversible external actions (registry push credentials, license decisions, or real-device manual sign-off).

### Exact Build & Verification Commands per Phase
```bash
# Phase 0: Docker builder image (linux/amd64 first, then linux/arm64)
docker buildx bake -f docker/buildx-bake.hcl --set builder.platform=linux/amd64 --load
docker run --rm kinetiqo/trainer-builder-multiplatform-gpu:1.2 /usr/local/bin/verify-builder

# Windows x64 cross-build (WSL Ubuntu):
wsl -d Ubuntu bash -c "cd /mnt/c/Users/lhota/WORKING/kinetiqo-trainer && ./build.sh windows-x64 --no-pull"

# Linux x64 build + AppImage safety verification (WSL Ubuntu / Linux runner):
wsl -d Ubuntu bash -c "cd /mnt/c/Users/lhota/WORKING/kinetiqo-trainer && ./build.sh linux-x64 --no-pull"

# Android Phone & TV APK builds (WSL Ubuntu / Linux runner):
wsl -d Ubuntu bash -c "cd /mnt/c/Users/lhota/WORKING/kinetiqo-trainer && ./build.sh android-phone --no-pull"
wsl -d Ubuntu bash -c "cd /mnt/c/Users/lhota/WORKING/kinetiqo-trainer && ./build.sh android-tv --no-pull"
```
```powershell
# Native Windows headless unit + GPU converter + CPU renderer tests:
$ver = "<LATEST_BUILT_VERSION>"
$rt  = "C:\Users\lhota\WORKING\kinetiqo-trainer\dist\windows-x64\$ver\runtime"
$exe = "C:\Users\lhota\WORKING\kinetiqo-trainer\dist\windows-x64\$ver\tests\test-terrain-3d.exe"
$env:PATH = "$rt;$env:PATH"; $env:QT_PLUGIN_PATH = $rt; $env:QT_QPA_PLATFORM = "offscreen"
& $exe; if ($LASTEXITCODE -ne 0) { throw "test-terrain-3d failed ($LASTEXITCODE)" }

# Enable QRhi driver logging when testing the real GPU executable on Windows:
$env:QT_LOGGING_RULES = "qt.rhi.general=true"
Start-Process -FilePath "$rt\kinetiqo-trainer.exe" -WorkingDirectory $rt
```

### Mandatory Autonomous Loop Rules
1. **Never delete `SoftwareTerrainRenderer`:** headless CI (`QT_QPA_PLATFORM=offscreen`) and crash-guard recovery depend on it.
2. **Every compile or test failure → fix root cause → rebuild → re-run `test-terrain-3d.exe` until `EXIT=0`.** Never skip a failing test or weaken an assertion without proving why the contract changed.
3. **Never touch `main` or push Docker images / git commits** without explicit user confirmation unless running in a CI workflow.
4. **Update `THIRD_PARTY_NOTICES.md` immediately** whenever any CC0 model/texture or `third_party/cgltf.h` is added.
5. **Phase-by-phase smoke check:**
   - Verify `[TERRAIN-GPU]` log line prints active backend (`D3D11` / `Vulkan` / `OpenGL` / `OpenGL ES`), non-`CpuDevice` GPU name, and zero shader/pipeline errors.
   - Verify colors match reference (no BGRA red/blue swap), road stays on top of field/side-streets, camera stays clamped above ground/road, GPS HUD renders cleanly on top of `QRhiWidget`, and `openRoutePreview` + `/ride 25` runs smoothly without stalls or leaks.
   - Verify crash-guard recovery (`terrain3d/initPendingApi` set → simulated skip to next fallback API).
6. **Always report clickable artifact paths** (`kinetiqo-trainer.exe`, `.zip`, `.AppImage`, `.apk`), exact test exit codes, active GPU backend/FPS measured, and remaining real-device checks (Android Phone, TCL/budget Android TV, Raspberry Pi/ARM64).

---

## Verified Free, Redistribution-Safe 3D Assets, PBR Textures & Shader References (OSM + DEM Catalog)

> Research verified 2026-12-25. All primary texture, model, and HDRI recommendations prioritize **CC0 1.0 (Public Domain)** or **MIT** licenses so assets can be bundled, downscaled, packed, and redistributed inside desktop and Android/Android TV builds without attribution overhead or commercial restrictions. Proprietary, CC-BY, CC BY-NC, and CC-ND traps are flagged explicitly.

### License & Redistribution Trap Summary

| Source | License | Redistribution Safety | Key Traps & Caveats |
| :--- | :--- | :--- | :--- |
| **[ambientCG](https://ambientcg.com/)** | **CC0 1.0** | Safe (commercial, modify, bundle, no attribution) | Download JPG/PNG ZIPs (1K–8K/16K). Note: `RoofingTiles008` does **not** exist (use `002`, `003`, `005`, `006`, `010`, `012`). |
| **[Poly Haven](https://polyhaven.com/textures)** | **CC0 1.0** | Safe | No login required. Best scans, HDRIs, and nature/prop models. |
| **[cgbookcase](https://cgbookcase.com)** | **CC0 1.0** | Safe | Up to 4K full PBR sets (BaseColor, OpenGL/DX Normal, Roughness, Height, AO, Metalness). |
| **[ShareTextures](https://www.sharetextures.com/)** | **CC0 1.0** | Safe | Good architectural/road coverage; verify OpenGL (+Y) vs DirectX (-Y) normal convention. |
| **[3DTextures.me](https://3dtextures.me/)** | **CC0 1.0** | Safe | Free individual downloads; bulk link is supporter-gated. |
| **[Quaternius](https://quaternius.com)** | **CC0 1.0** | Safe | Stylized low-poly glTF/FBX/OBJ. Great for Android TV / distant LODs. |
| **[Kenney](https://kenney.nl/assets)** | **CC0 1.0** | Safe | Stylized low-poly glTF/OBJ/FBX/DAE. Consistent grid scale for fallback props. |
| **[3Dassets.one](https://3dassets.one/)** | Aggregator | Check linked source | Meta-search indexing CC0 PBR libraries. |
| **[OpenGameArt](https://opengameart.org)** | Mixed (**CC0 / CC-BY / CC-BY-SA / GPL**) | Verify per asset | Avoid GPL/CC-BY-SA unless share-alike obligations are acceptable. |
| **[Poly.pizza](https://poly.pizza)** | Mixed (**CC0** ~30% / **CC-BY** ~70%) | Verify per asset | Filter strictly by `CC0`; CC-BY requires visible attribution. Trademarks are not cleared. |
| **[Sketchfab](https://sketchfab.com)** | Mixed (**CC0 / CC-BY / CC-NC / CC-ND**) | High friction | Avoid `NC` (non-commercial) and `ND` (resizing/decimation violates ND). No bulk API bundling. |
| **[Textures.com](https://www.textures.com/)** | Proprietary | **Trap** | Prohibits redistributing raw standalone textures; login/credit caps; $150k/yr Indie cap. |
| **[Poliigon](https://www.poliigon.com/)** | Proprietary Royalty-Free | **Trap** | Bulk library is paid/login-gated; prohibits redistributing raw standalone textures/scraping. |
| **[Inigo Quilez](https://iquilezles.org)** | **MIT** | Safe (keep notice) | Gold-standard fog, terrain slope blending, water, and triplanar math. |
| **[Shadertoy](https://www.shadertoy.com/)** | **Default CC BY-NC-SA 3.0** | **Trap (NC)** | Do **not** copy random Shadertoy code unless explicitly MIT/CC0 in header. |
| **[LearnOpenGL](https://learnopengl.com)** | **CC BY-NC 4.0** (code) | **Trap (NC code)** | Reference math/concepts only — write clean-room Qt QRhi shaders. |

### 1. Roads & Paths (`highway=*`, `surface=*`)

| Sub-category | Verified Direct CC0 URLs | Catalog URLs | Implementation Notes |
| :--- | :--- | :--- | :--- |
| **Worn / cracked asphalt** | [Asphalt012](https://ambientcg.com/a/Asphalt012) · [Asphalt025](https://ambientcg.com/a/Asphalt025) | [ambientCG Asphalt](https://ambientcg.com/?category=Asphalt) · [Poly Haven Asphalt](https://polyhaven.com/textures/asphalt) | Drive wetness procedurally in shader (darken albedo `0.55–0.7×`, roughness `0.06–0.20`). |
| **Asphalt w/ markings** | [Road007](https://ambientcg.com/a/Road007) | [ambientCG Road](https://ambientcg.com/?category=Road) | **Best:** plain asphalt + procedural shader lane/edge/crosswalk markings via ribbon UVs. |
| **Cobblestones / setts** | [cobblestone_floor_06](https://polyhaven.com/a/cobblestone_floor_06) · [PavingStones036](https://ambientcg.com/a/PavingStones036) · [PavingStones065](https://ambientcg.com/a/PavingStones065) · [PavingStones070](https://ambientcg.com/a/PavingStones070) | [Poly Haven Cobblestone](https://polyhaven.com/textures/stone/cobblestone_and_paving) · [ambientCG PavingStones](https://ambientcg.com/?category=PavingStones) | Czech historic village squares (`surface=cobblestone`/`sett`); fade normal strength with distance to prevent TV shimmer. |
| **Pavers / sidewalks** | [PavingStones081](https://ambientcg.com/a/PavingStones081) · [PavingStones115](https://ambientcg.com/a/PavingStones115) · [PavingStones150](https://ambientcg.com/a/PavingStones150) · [Concrete012](https://ambientcg.com/a/Concrete012) | [ambientCG PavingStones](https://ambientcg.com/?category=PavingStones) · [Poly Haven Textures](https://polyhaven.com/textures) | Tint interlocking pavers slightly via vertex color for suburban variety. |
| **Curbs** | [Concrete034](https://ambientcg.com/a/Concrete034) · [Concrete012](https://ambientcg.com/a/Concrete012) | [ambientCG Concrete](https://ambientcg.com/list?category=Concrete) | Extrude beveled curb strip along road edges; fake bottom crevice AO via vertex darkening. |
| **Gravel** | [Gravel023](https://ambientcg.com/a/Gravel023) | [Poly Haven Ground](https://polyhaven.com/textures/ground) | Maps to `surface=gravel`, `fine_gravel`, `compacted`. |
| **Dirt / forest trails** | [Ground037](https://ambientcg.com/a/Ground037) · [Ground048](https://ambientcg.com/a/Ground048) · [Ground068](https://ambientcg.com/a/Ground068) | [Poly Haven Ground](https://polyhaven.com/textures/ground) | Softly blend trail edges into terrain via vertex alpha. |
| **Mud / sand** | [Ground054](https://ambientcg.com/a/Ground054) | [ambientCG](https://ambientcg.com/) | Reuse dry soil albedo with shader darkening + low roughness for wet mud tracks. |

### 2. Bridges, Retaining Walls & Railings (`bridge=yes`, `barrier=*`)

| Sub-category | Verified Direct CC0 URLs | Catalog URLs | Notes |
| :--- | :--- | :--- | :--- |
| **Bridge decks / piers** | [Concrete012](https://ambientcg.com/a/Concrete012) · [Concrete034](https://ambientcg.com/a/Concrete034) | [ambientCG Concrete](https://ambientcg.com/list?category=Concrete) | Add vertical weathering/drip darkening near undersides & waterlines. |
| **Stone / masonry retaining walls** | [Rock030](https://ambientcg.com/a/Rock030) · [Rock035](https://ambientcg.com/a/Rock035) · [Bricks066](https://ambientcg.com/a/Bricks066) | [Poly Haven Textures](https://polyhaven.com/textures) · [ShareTextures](https://www.sharetextures.com/) | Triplanar projection avoids vertical stretching on curved walls. |
| **Gabion walls** | *(Combine gravel/rock + wire overlay)* | [3Dassets.one](https://3dassets.one/) *(search `gabion`)* | Rock PBR base + world-space procedural hex wire mesh. |
| **Metal railings / guardrails** | [CorrugatedSteel005](https://ambientcg.com/a/CorrugatedSteel005) | [Kenney](https://kenney.nl/assets) *(`City Kit (Roads)`)* | Extrude W-beam guardrails procedurally along road splines with galvanized metal tint. |

### 3. Buildings — European / Czech Architecture (`building=*`)

> **Optimization Tip:** Use one neutral light stucco PBR texture tinted per building (`#EAE0C8` cream, `#D9B77A` ochre, `#E2B49A` peach, `#B9C5B0` sage, `#CBCBC4` grey, `#ECEBE6` white) to keep VRAM tiny on Android TV.

| Sub-category | Verified Direct CC0 URLs | Catalog URLs | Notes |
| :--- | :--- | :--- | :--- |
| **Stucco / plaster** | [Plaster001](https://ambientcg.com/a/Plaster001) | [cgbookcase](https://cgbookcase.com) · [ShareTextures](https://www.sharetextures.com/) | Neutral base tinted in linear space per building. |
| **Brick** | [Bricks066](https://ambientcg.com/a/Bricks066) | [Poly Haven Textures](https://polyhaven.com/textures) | Farm outbuildings, barns, railway stations, garden walls. |
| **Panelák / concrete slab** | [Concrete012](https://ambientcg.com/a/Concrete012) · [Concrete034](https://ambientcg.com/a/Concrete034) | [ambientCG Concrete](https://ambientcg.com/list?category=Concrete) | Concrete panels + procedural joint seams + pastel insulated-renovation tints. |
| **Timber / wood cladding** | *(Catalog)* | [ambientCG WoodSiding](https://ambientcg.com/list?q=WoodSiding) | Cottages (*chalupy*), hay barns, mountain huts. |
| **Windows / doors atlas** | *(Author custom `1024`/`2048` atlas)* | [ambientCG](https://ambientcg.com/) *(category `Facade`)* | Low roughness (`0.05–0.10`) on glass panes sells realism better than flat rectangles. |
| **Red clay roof tiles** | [RoofingTiles006](https://ambientcg.com/a/RoofingTiles006) · [RoofingTiles012](https://ambientcg.com/a/RoofingTiles012) · [RoofingTiles002](https://ambientcg.com/a/RoofingTiles002) · [RoofingTiles003](https://ambientcg.com/a/RoofingTiles003) | [ambientCG](https://ambientcg.com/) *(avoid absent `008`)* | Classic Czech terracotta (*bobrovka* / *bramack*). |
| **Concrete roof tiles** | [RoofingTiles010](https://ambientcg.com/a/RoofingTiles010) | [ambientCG](https://ambientcg.com/) | Tint dark charcoal/brown for modern suburban roofs. |
| **Dark slate roofs** | [RoofingTiles005](https://ambientcg.com/a/RoofingTiles005) | [Poly Haven Textures](https://polyhaven.com/textures) | Churches, municipal buildings, mountain homes. |
| **Metal / flat bitumen roofs** | [CorrugatedSteel005](https://ambientcg.com/a/CorrugatedSteel005) · [Asphalt012](https://ambientcg.com/a/Asphalt012) | [Poly Haven Asphalt](https://polyhaven.com/textures/asphalt) | Barns/sheds/paneláky (`roof:shape=flat`). |
| **Optional village kits** | *(Catalog)* | [Quaternius](https://quaternius.com) *(`Medieval Village`, `Farm Buildings`)* · [Kenney](https://kenney.nl/assets) *(`City Kit Suburban/Industrial`)* | Distant silhouettes/outbuildings. |

### 4. Terrain & Landcover (`landuse=*`, `natural=*`)

| Sub-category | Verified Direct CC0 URLs | Catalog URLs | Notes |
| :--- | :--- | :--- | :--- |
| **Meadow / park grass** | [Grass001](https://ambientcg.com/a/Grass001) · [Grass008](https://ambientcg.com/a/Grass008) · [Grass004](https://ambientcg.com/a/Grass004) | [Poly Haven Ground](https://polyhaven.com/textures/ground) · [ShareTextures](https://www.sharetextures.com/) | Blend rotated macro sample to eliminate km-scale repeating patterns. |
| **Forest floor** | [Ground037](https://ambientcg.com/a/Ground037) · [Ground068](https://ambientcg.com/a/Ground068) | [ambientCG](https://ambientcg.com/) *(search `Forest`, `LeafSet`)* | Darken slightly under dense forest canopy for cheap ambient occlusion. |
| **Farmland** | [Ground048](https://ambientcg.com/a/Ground048) · [Ground054](https://ambientcg.com/a/Ground054) | [Poly Haven Ground](https://polyhaven.com/textures/ground) | Rotate procedural furrow stripes per OSM field polygon ID (`wheat`/`canola`/`plowed`). |
| **Rock / cliff / scree** | [Rock030](https://ambientcg.com/a/Rock030) · [Rock035](https://ambientcg.com/a/Rock035) | [cgbookcase](https://cgbookcase.com) | Triplanar blending where `abs(N.z) < 0.7`. |
| **Wetlands / reeds** | *(Catalog)* | [ambientCG](https://ambientcg.com/) *(search `Moss`, `Mud`)* | Blend dark wet soil + reed cards along pond margins. |

### 5. Water (`waterway=*`, `natural=water`)

| Sub-category | Verified Direct URLs | License & Notes |
| :--- | :--- | :--- |
| **Animated water normal map** | [Three.js `waternormals.jpg`](https://github.com/mrdoob/three.js) *(`examples/textures/water/waternormals.jpg`)* | **MIT**. Dual-scroll two rotated UV layers oriented along river centerline tangent. |
| **Foam / bank pebbles / bed** | [Gravel023](https://ambientcg.com/a/Gravel023) · [Ground054](https://ambientcg.com/a/Ground054) | **CC0**. Beer-Lambert absorption tint (`exp(-depth * vec3(0.45, 0.12, 0.08))`) for Czech ponds/rivers (*rybníky*). |

### 6. Vegetation (Desktop LOD0 + Android TV Cross-Cards)

| Sub-category | Verified Sources | License & Scalability Notes |
| :--- | :--- | :--- |
| **Alpha-cutout branch/leaf cards** | [ambientCG Foliage](https://ambientcg.com/list?category=Foliage) *(verified IDs: `LeafSet022`, `LeafSet024`, `LeafSet030`)* | **CC0**. Pack spruce/oak/beech/birch/grass into **one shared atlas** (`2048` desktop / `1024` phone / `512` TV) with pre-dilated RGB + alpha-coverage-preserving mipmaps. |
| **Tree bark** | [Bark001](https://ambientcg.com/a/Bark001) · [ambientCG Bark](https://ambientcg.com/list?q=bark) | **CC0**. Reuse 1–2 bark textures (tint pale for birch). |
| **High-detail bake/LOD0 models** | [Poly Haven Models](https://polyhaven.com/models) *(`Fir Tree`, `Tree Small`, `Grass Medium 01/02`, boulders)* | **CC0**. Desktop LOD0 or Blender bake source for crisp branch cards/billboards. |
| **Low-poly 3D trees & bushes** | [Quaternius](https://quaternius.com) *(`Ultimate Stylized Nature Pack`, `Stylized Nature MegaKit`)* · [Kenney](https://kenney.nl/assets) *(`Nature Kit`)* | **CC0**. Android TV / distant impostor bases (`8–24` cards/tree, billboards `>250 m`). |

### 7. Street Furniture & OSM Landmarks

| Sub-category | Sources | Notes |
| :--- | :--- | :--- |
| **Benches, lamps, poles, bollards** | [Poly Haven Models](https://polyhaven.com/models) · [Quaternius](https://quaternius.com) · [Kenney](https://kenney.nl/assets) *(all CC0)* | Prefer simple procedural European extrusions for authentic proportions and minimal draw calls. |
| **Fences** | [Poly Haven Models](https://polyhaven.com/models) *(`Modular Chainlink Fence`)* · [Kenney](https://kenney.nl/assets) | Render `barrier=fence`/`hedge` as continuous ribbons. |
| **Traffic & cycling signs** | Generate procedurally in SVG/Canvas → single `1024×1024` atlas | 100% original/clean; Czech yellow cycling fingerposts & EU road signs. |
| **Hay bales, wind turbines, silos, chapels** | [OpenGameArt](https://opengameart.org) · [Poly.pizza](https://poly.pizza) *(strictly `CC0`)* | Prefer <200 tri procedural meshes + vertex-shader wind-turbine rotation. |

### 8. Skies, HDRIs & Qt 6.12 QRhi Shader References

| Technique | Verified Reference / Repo | License | QRhi / GLES 3.0 Notes |
| :--- | :--- | :--- | :--- |
| **CC0 HDRIs** | [polyhaven.com/hdris](https://polyhaven.com/hdris) *(`Kloofendal`, `Syferfontein`)* | **CC0 1.0** | Pre-bake `32–64px` irradiance + `128–256px` prefiltered env cubemap. |
| **Analytic Sky (time-of-day)** | [diharaw/sky-models](https://github.com/diharaw/sky-models) · [podgorskiy/ProceduralSky_bgfx](https://github.com/podgorskiy/ProceduralSky_bgfx) · [Three.js `Sky.js`](https://github.com/mrdoob/three.js) | **MIT** | Single fragment pass, zero texture download. |
| **Water ripples & Fresnel** | [tuxalin/water-shader](https://github.com/tuxalin/water-shader) · [Three.js `Water.js`](https://github.com/mrdoob/three.js) · [Inigo Quilez](https://iquilezles.org) | **MIT** | Dual-scrolled normals + Schlick Fresnel + sky reflection. |
| **Triplanar cliffs** | [JonasFolletete/glsl-triplanar-mapping](https://github.com/JonasFolletete/glsl-triplanar-mapping) · [Inigo Quilez](https://iquilezles.org) | **MIT** | Gate behind slope check; 2-tap on Android TV. |
| **Aerial perspective / Mie haze** | [Inigo Quilez](https://iquilezles.org) · [diharaw/sky-models](https://github.com/diharaw/sky-models) | **MIT** | ~10 ALU ops; hides LOD pop-in naturally. |
| **Foliage wind sway** | [linko/terra](https://github.com/linko/terra) *(`grass.vert.glsl`)* | **MIT** | Vertex-shader-only gust wave. |
| **Cascaded Shadow Maps** | [diharaw/cascaded-shadow-maps](https://github.com/diharaw/cascaded-shadow-maps) | **MIT** | Desktop: 2–3 cascades; TV: 1 local `512–1024px` map + contact AO. |

### Resolution Tiers & GPU Compression Rules (`ORM` + `KTX2`/Basis)

| Category | Desktop | Android Phone | Android TV ARMv7 |
| :--- | :---: | :---: | :---: |
| **Hero road / terrain PBR** | `2048×2048` | `1024×1024` | `512×512` |
| **Building wall / roof PBR** | `1024×1024` | `512–1024` | `512×512` |
| **Facade & foliage atlases** | `2048×2048` | `1024×1024` | `512×512` |
| **Water normal / sign atlas** | `512` / `1024` | `512` / `512` | `256` / `512` |

### Block compression (future KTX2 phase)

- **Channel pack linear `ORM`:** `R = AO`, `G = Roughness` (linear), `B = Metallic` (or terrain blend mask).
- **Color spaces:** Albedo = **sRGB** (pre-dilate RGB into transparent alpha-cutout margin); Normal/ORM/Height = **Linear**. Standardize normals to **OpenGL (+Y up)**.
- **Block compression (future KTX2 phase):** `ETC1S` for albedo, `UASTC` for normals/ORM → transcode to `BC7` (desktop), `ETC2` (universal GLES 3.0), `ASTC 4×4` (modern mobile/TV). Avoid leaving dozens of uncompressed 2K `RGBA8888` textures (~21.3 MB VRAM each with mips) on Android TV.

---

## Phase 6C Backlog — Organic Curved Material Blending & Soft Edge Transitions

> Captured from user screenshot of **`1.4.devel+6B2E4A11`** (`Okolo Vernerovske prehrady`, `50.034488° N, 14.327899° E · 351 m`).
> **Problem observed:**
> - Sharp polygon edge where the brown forest-floor / dirt patch right of the road meets the green meadow grass.
> - Razor-straight boundary between the gravel shoulder strips and surrounding grass.
> - Visible straight polygon lines where field / landuse zones transition across open hills.
>
> **Fast GPU implementation plan (GLES 3.0 / Mali-safe, zero heavy splat-pass explosion):**
> 1. **Per-vertex edge weight (`edgeAlpha` in `[0, 1]`):** emit `edgeAlpha = 1.0` on interior vertices and `0.0` along outer boundary edges of `RoadShoulder`, `RoadDitch`, `Field`, `Vegetation` (forest floor), and `RoadDirt` overlay strips/polygons during mesh conversion (zero extra runtime CPU work; pack `edgeAlpha` into a spare attribute or 4-byte `RGBA8` / `vec4` tail on desktop/next vertex layout bump — or bake UV edge distance cleanly without increasing draw calls).
> 2. **Noisy organic curved transition in fragment shader:** perturb `edgeAlpha` with cheap world-space 2-octave value/sine noise (`edge = smoothstep(0.18, 0.82, vEdgeAlpha + (noise2(worldXY * 0.22) - 0.5) * 0.55)`) so every dirt patch, gravel shoulder, and field border becomes a natural wavy curved feather instead of a straight geometric line.
> 3. **Alpha-blended transition pass (`depthWrite = false`, `SrcAlpha / OneMinusSrcAlpha`):** draw blended ground overlays right after opaque `Terrain` (`renderOrder = 1`) and before opaque `Road` (`renderOrder = 2`) & markings (`renderOrder = 3`), keeping roads razor-crisp on top with zero z-fighting.
> 4. **Macro grass/meadow organic breakup:** blend subtle sunlit meadow ↔ olive-green ↔ dry-earth variation across large flat `Terrain` surfaces using fast procedural world-space noise (eliminates uniform "carpet" look and softens hills).
> 5. **Outer gravel shoulder curve jitter:** vary gravel shoulder width subtly along the road spline (`±0.15–0.35 m` smooth low-frequency noise) so asphalt-to-gravel-to-grass reads organically worn.
> 6. **Adaptive GPU tier:**
>    - **Desktop (`Balanced`/`High`):** 2-octave curved noise feathering + dual-texture crossfade (grass ↔ dirt/gravel/forest floor).
>    - **Android Phone:** 1-octave noise feathering + alpha blend.
>    - **Android TV ARMv7 / Low:** pure vertex-alpha feathering (zero extra noise ALU or extra texture reads).

---

## Phase 5B Backlog — Water Shorelines, Streams/Brooks, Pond Reeds & Field Crop Ears

> Added from user request (2026-12-25). Keep all geometry/placement deterministic from OSM data and scalable for Android TV ARMv7.

### 1. Realistic Lake & Pond Edges / Water Banks (`natural=water`, `water=lake|pond|reservoir`)
- **Soft feathered bank ring:** Generate a `1.5–4.0 m` shoreline transition strip around every closed water polygon, fading organically via Phase 6C `edgeAlpha` + world-UV noise from **wet dark soil/pebbles** → **damp moss/grass** → surrounding terrain.
- **Shoreline foam / shallow tint:** Pass shoreline distance (or vertex `edgeAlpha`) to the water shader to tint shallow edges warm olive-brown (Czech *rybník* look) with a subtle animated foam line where water meets the bank.
- **Recommended CC0 textures (ambientCG / Poly Haven):**
  - Bank pebbles/shingle: `Gravel023` (already bundled — reuse darkened wet tint!) or `Pebbles` / `Ground054` (wet sand/earth).
  - Underwater bed darkening: Beer-Lambert tint `exp(-shallowDepth * vec3(0.45, 0.14, 0.08))`.

### 2. Streams & Brooks (`waterway=stream|brook|drain|ditch|river`)
- **Natural irregular banks:** Vary stream width slightly (`±15–25%` smooth low-frequency noise) along the OSM centerline and add curved mossy pebble/mud bank ribbons on both sides using Phase 6C organic feathering.
- **Flow-aligned ripples:** Store tangent-aligned V coordinate along the waterway centerline so water shimmer scrolls naturally downstream (`v - uTime * speed`) rather than sideways.
- **Recommended CC0 textures:** `Rock030` / `Ground037` (already bundled — mossy banks!) + `Three.js waternormals.jpg` (MIT) for crisp dual-scroll flow ripples.

### 3. Randomized Reed Clusters Near Ponds & Lakes (`natural=wetland`, shoreline of `natural=water`)
- **Deterministic placement:** Scatter clustered clumps (`3–9` tufts per cluster, `30–60%` coverage around pond/lake margins, skipped where crossing roads/bridges/buildings) seated at bank height `z_water - 0.15 m`.
- **Fast realistic rendering (zero heavy 3D meshes):**
  - Author/pack a crisp CC0 **alpha-cutout reed/cattail card** (tall slender blades + occasional dark-brown cattail head, pre-dilated RGB so mipmaps stay clean).
  - Render each tuft as **2–3 crossed alpha-cutout quads** (`discard` at `alpha < 0.45`, gentle vertex-shader wind sway synced with foliage gust wave).
  - **Optional Desktop LOD0:** higher-detail curved reed blade clumps within `45 m`; hide beyond `180 m` (Desktop) / `90 m` (Phone) / `65 m` (Android TV).

### 4. Lightweight Field Ears / Grain Crops (`landuse=farmland`, `crop=*`)
- **Simple, fast & convincing golden-wheat/barley/crop look:**
  - Vary each OSM field polygon deterministically by `osmId` (golden wheat, bright green winter crop, olive stubble, or dark plowed soil `Ground048`).
  - Add subtle **procedural furrow/row stripes** aligned to the field's longest edge in `terrain_basic.frag` (`0` extra draw calls, ~4 ALU ops).
  - Within **`35–80 m` of the road** (Desktop/Phone), scatter lightweight **crossed alpha-cutout grain-ear tuft cards** (tall slender stalks + golden wheat heads) arranged in loose organic clumps along field margins facing the rider — **zero shadow pass**, soft distance scale-down to `0` at cull radius so fields dissolve smoothly with zero pop-in.
  - **Adaptive density tiers:**
    - **Desktop High/Balanced:** dense margin tufts (`~0.8–1.2/m²` within `65 m`), furrow shading everywhere.
    - **Android Phone:** sparse margin tufts (`~0.3/m²` within `35 m`), furrow shading everywhere.
    - **Android TV ARMv7 / Low:** furrow + macro wind-ripple color waves in fragment shader only (`0` extra grass/ear geometry).
