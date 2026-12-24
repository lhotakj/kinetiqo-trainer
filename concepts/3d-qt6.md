# Kinetiqo Trainer — Qt 6 RHI / OpenGL ES 3.0 / Vulkan 3D Upgrade Concept

> **Status:** Concept / Design Specification (**no implementation started yet**).
> **Scope:** Replace **only** `SoftwareTerrainRenderer` (and its framebuffer presentation inside `Terrain3DViewWidget`) with a modern **Qt 6.12 QRhi GPU backend** (Vulkan, Direct3D 11/12, Metal, OpenGL / OpenGL ES 3.0), while keeping **all** existing elevation acquisition, Copernicus/Terrarium mosaics, OSM parsing/scene builders, content-addressed cache, manifests, camera controller, and training-engine invariants intact.
> **Note on path:** Placed in `concepts/3d-qt6.md` alongside the existing [3d.md](file:///C:/Users/lhota/WORKING/kinetiqo-trainer/concepts/3d.md) specification.

---

## 1. Goals & Non-Goals

### Goals
- Deliver a dramatic leap toward realistic cycling-route visuals (comparable to real street-view references like `mapy.com`) at **60 FPS at 1080p/4K on desktop** and **30+ FPS on phones / Android TV**.
- Replace CPU triangle rasterization with **Qt 6.12 QRhi** (`QRhiWidget` inside `Qt6::Widgets`) supporting:
  - **Windows x64:** Direct3D 11 / Direct3D 12 / Vulkan / OpenGL fallback
  - **Linux x64:** Vulkan / OpenGL 4.x
  - **Linux ARM64:** Vulkan / OpenGL ES 3.0
  - **Android phone:** Vulkan / OpenGL ES 3.0
  - **Android TV (including ARMv7):** OpenGL ES 3.0 with aggressive quality tiering
- Preserve **100% of the existing geographic data pipeline** (`CopernicusGlo30`, `Terrarium`, `ElevationMosaicBuilder`, `OsmFeatureParser`, `RoadGeometryBuilder`, `OsmSceneBuilder`, `TerrainPreparationService`, `TerrainAssetCache`, `TerrainMeshChunker`, `TerrainCameraController`).
- Keep `SoftwareTerrainRenderer` as a **deterministic CPU fallback** for headless CI tests, golden-image verification, and broken-driver recovery.
- Upgrade road/street geometry and shading to the highest visual priority: smooth curves, clean gravel transitions, detailed intersections/crossings, curbs, sidewalks, roundabouts, and crisp markings viewed at shallow cycling grazing angles (anisotropic filtering!).
- Move from baked-per-tree merged triangles to **GPU hardware instancing** of rich multi-LOD 3D tree, bush, grass, flower, and rock archetypes so forests feel genuinely dense and alive.
- Introduce a dedicated fullscreen **"3D Setup"** page following `.agents/rules/ui-page-design.md` with full control over quality, anti-aliasing, shadows, lighting, vegetation, asset packs, and diagnostics.
- Maintain strict **legal/licensing hygiene**: bundle only CC0 / MIT / originally generated assets, while supporting user-provided local asset packs (e.g., licensed Poliigon, Free3D, or Meshy downloads) via an importer.

### Non-Goals
- Do **not** integrate Unreal Engine, Unity, or Godot (keeps bundle size lean, avoids window-embedding fragility, and preserves Linux ARM64 & Android TV ARMv7 support).
- Do **not** alter GPX route authority, ride engine, workout control, telemetry, audio coaching, or 2D fallback behavior.
- Do **not** redistribute commercial/personal-license third-party textures or 3D models inside the public repository or packaged installers.

---

## 2. Target Architecture — Clean Backend Swap

```mermaid
flowchart TD
    subgraph Existing["Existing Pipeline (Unchanged)"]
        DEM["Copernicus GLO-30 / Terrarium DEM"]
        OSM["Overpass OSM Parser"]
        PROC["TerrainRouteProcessor & RoadGeometryBuilder"]
        SCENE["OsmSceneBuilder & TerrainMeshChunker"]
        CACHE["TerrainAssetCache & Manifests"]
        CAM["TerrainCameraController"]
        DEM --> PROC
        OSM --> SCENE
        PROC --> SCENE
        SCENE --> CACHE
    end

    subgraph NewLayer["New Renderer Abstraction & Asset Layer"]
        IFACE["ITerrainRenderBackend"]
        PACK["TerrainAssetPack & MaterialLibrary (pack.json, glTF/PNG/KTX2)"]
        INST["TerrainInstanceField (Trees, Bushes, Grass, Flowers, Rocks)"]
        SCENE --> INST
        CACHE --> IFACE
        PACK --> IFACE
        INST --> IFACE
        CAM --> IFACE
    end

    subgraph Backends["Render Backends"]
        RHI["QrhiTerrainRenderer (QRhiWidget + qsb Shaders)"]
        CPU["SoftwareTerrainRenderer (Headless / Fallback)"]
        IFACE --> RHI
        IFACE --> CPU
    end

    subgraph GPU["Qt 6.12 QRhi Targets"]
        VK["Vulkan (Win / Linux / Android)"]
        D3D["Direct3D 11 / 12 (Windows)"]
        GL["OpenGL / GLES 3.0 (Linux / ARM / Android TV)"]
        MTL["Metal (future macOS)"]
        RHI --> VK
        RHI --> D3D
        RHI --> GL
        RHI --> MTL
    end
```

### Key Classes to Introduce (Minimal Footprint)
| Component | Location | Responsibility |
|---|---|---|
| `ITerrainRenderBackend` / `TerrainRenderConfig` | `src/terrain/terrainrenderbackend.h` | Shared settings struct (AA, shadows, anisotropy, LOD, fog, time-of-day, densities, pack path) + frame stats interface. |
| `QrhiTerrainViewWidget` | `src/terrain/qrhiterrainviewwidget.{h,cpp}` | Subclasses `QRhiWidget` (built into `Qt6::Widgets` in Qt 6.12!). Owns GPU resource cache, command buffer recording, shadow passes, sky dome, terrain/road/building/water/instanced-foliage draws, post-process pass, and GPS/diagnostics Qt overlay via `QPainter` composite or `QWidget` sibling overlay. |
| `TerrainMaterialLibrary` | `src/terrain/terrainmateriallibrary.{h,cpp}` | Loads bundled CC0 PBR sets + optional `pack.json` user override directory, builds texture arrays/atlases with mipmaps, caches KTX2/PNG GPU uploads, handles missing-map fallbacks cleanly. |
| `TerrainInstanceBuffer` | `src/terrain/terraininstancebuffer.{h,cpp}` | Compact per-chunk instancing data (`position`, `yaw`, `scale`, `archetypeId`, `tintRgb`, `windPhase`) replacing bulky per-tree merged triangles. Keeps `TerrainMesh` format backward-compatible. |
| `TerrainGltfLoader` | `src/terrain/terraingltfloader.{h,cpp}` | Lightweight dependency-free (or header-only `cgltf` / `tinyobjloader`, MIT) loader converting `.glb`/`.gltf`/`.obj` tree, bush, grass, flower, and rock archetypes into static GPU vertex/index buffers + material refs. |
| `Terrain3DHostWidget` | `src/terrain/terrain3dviewwidget.{h,cpp}` | Thin facade preserving the existing public API (`setTerrainChunks`, `setCameraPose`, `setRouteOrigin`, etc.) used by `mainwindow.cpp`. Selects `QrhiTerrainViewWidget` by default and transparently falls back to `SoftwareTerrainRenderer` if QRhi initialization fails or CPU fallback is forced in **3D Setup**. |
| `Terrain3DSetupPage` | `src/terrain/terrain3dsetuppage.{h,cpp}` | Fullscreen `"3D Setup"` UI screen built on `FullscreenAmbientPage` following `.agents/rules/ui-page-design.md`. |

### Keeping Existing `SoftwareTerrainRenderer`
- **Never delete** `SoftwareTerrainRenderer`: keep it for:
  1. Offscreen CI tests (`QT_QPA_PLATFORM=offscreen` where no Vulkan/GLES GPU exists).
  2. Automatic safe fallback when a user's GPU driver crashes or reports unsupported capabilities.
  3. User-selectable `"Software CPU"` option in **3D Setup**.

---

## 3. Shader Pipeline (`qsb` / Qt Shader Tools)

Qt 6.12 compiles GLSL 440/450 shaders **once at build time** via `Qt6::ShaderTools` (`qt_add_shaders` in CMake) into cross-platform `.qsb` archives embedded in `resources.qrc`. Each `.qsb` automatically bundles SPIR-V (Vulkan), HLSL (D3D11/12), MSL (Metal), and GLSL ES 3.00 / 3.20 (OpenGL ES / Android TV).

```mermaid
flowchart LR
    GLSL["shaders/*.vert, *.frag (GLSL 450)"] --> QSB["qt_add_shaders (Qt6::ShaderTools)"]
    QSB --> OUT["*.qsb (SPIR-V + HLSL + MSL + GLSL ES 3.00)"]
    OUT --> RCC["Embedded in resources.qrc"]
    RCC --> RHI["QRhiGraphicsPipeline at Runtime"]
```

### Planned Shader Programs
| Shader Pair | Purpose | Key Features |
|---|---|---|
| `sky_dome.{vert,frag}` | Procedural atmosphere | Rayleigh/Mie gradient, sun disc & halo, drifting fBM cloud layer, time-of-day presets. |
| `shadow_depth.{vert,frag}` | Cascaded Shadow Map pass | Depth-only pass for terrain, roads, buildings, and instanced trees (`alphaTest` variant for foliage cards). |
| `pbr_terrain.{vert,frag}` | Height-field terrain & land cover | **Triplanar/slope blending** (grass ↔ rocky cliff ↔ forest floor ↔ farmland), macro noise break-up to eliminate visible tiling, CSM PCF shadows, aerial perspective fog, hemisphere IBL. |
| `pbr_road.{vert,frag}` | Hero road, streets, transitions & markings | Dedicated `(s, t)` arc-length UVs, **wet/dry roughness & tire-track darkening**, dual-layer **alpha-blended marking decal atlas**, longitudinal surface blend (`asphalt ↔ gravel ↔ dirt`), curb AO darkening, **high anisotropic filtering** (crucial at grazing cycling angles!). |
| `pbr_building.{vert,frag}` | Houses, plinths & roofs | True wall-tangent floor-aligned UVs, **per-instance/per-building pastel tint**, **fake-interior parallax window shader** (subtle room depth + sky Fresnel reflection!), mortar/brick normal mapping, eave/ambient-occlusion darkening, slate/clay/concrete roof variants. |
| `foliage_instanced.{vert,frag}` | Trees, bushes, grass, flowers | Hardware instancing (`perInstanceData`), **alpha-tested leaf cards** (`alpha < 0.45` discard), **two-sided normal flip + sunlit backlit translucency**, gentle **vertex wind sway** weighted by height above root, per-instance green/autumn tint shift, dithered LOD cross-fade. |
| `water.{vert,frag}` | Rivers, streams, ponds & lakes | Dual-scrolling animated normal maps, **Fresnel sky reflection**, depth-approx tint (shallow olive-brown → deep river blue), soft shoreline foam edge, sun specular sparkle, wet dark bank blend. |
| `post_tonemap.{vert,frag}` | Fullscreen resolve & AA | Optional **FXAA**, ACES Filmic tone mapping, subtle vignette/exposure, sRGB conversion (skipped/fused on Low/TV tier when MSAA or direct output is faster). |

---

## 4. Deep Visual Design: Roads, Streets, Curves & Transitions (Highest Priority)

Because the rider spends 90% of a workout staring down the road ahead, **road realism delivers the highest perceived quality per millisecond**.

### 4.1 Parametrization & Material Channels
Switch road geometry from world-planar `(x, y)` UVs to continuous **arc-length `(s, t)` coordinates**:
- `s` = cumulative distance in meters along the road centreline (tiled every `4–8 m` depending on asphalt/gravel/cobblestone pattern).
- `t` = normalized lateral coordinate across the carriageway (`-1.0` left curb → `0.0` center → `+1.0` right curb).
- Add a compact packed **vertex attribute** (`color` or `vec4 roadMeta`):
  - `x`: surface class blend factor (`0` asphalt, `0.5` gravel, `1.0` dirt)
  - `y`: edge/curb wear & gutter dirt mask (`0` center → `1` edge)
  - `z`: lane-marking mode flag (none / dashed / solid / double / crosswalk / cycle lane)
  - `w`: intersection / roundabout distance fade factor

### 4.2 Asphalt Variants (With & Without Markings)
- **Clean highway asphalt:** dark aggregate with subtle tire-track gloss bands (`roughness ~0.62` in tracks, `~0.82` on crown).
- **Weathered town asphalt (like Horská / Jiráskova in Aš):** lighter warm-grey aggregate, faint longitudinal tar-sealed cracks, micro-patches, manhole cover decals placed deterministically every `~35–55 m` in urban streets.
- **Asphalt without markings:** used automatically when OSM tags indicate `lane_markings=no`, `oneway=yes` narrow residential streets, or service alleys.
- **Asphalt with markings (layered decal atlas — zero blurry baking!):**
  - Dashed/solid centerlines (EU white, optional yellow regional preset)
  - Solid edge lines with subtle chipped-paint alpha noise
  - Crosswalk zebra bars at OSM `highway=crossing` nodes
  - Stop lines & yield triangles before major intersections
  - Cycle lane stripes & painted bike symbols when `cycleway=*` is present
  - Directional arrows near roundabouts and multi-lane approaches

### 4.3 Smooth Surface Transitions (Asphalt → Gravel → Dirt)
- **Longitudinal transition zone (`8–15 m`):** whenever consecutive road segments change `RoadSurfaceType` (e.g., `Paved → Gravel` or `Gravel → DirtTrail`), blend textures smoothly using **height-masked blending** (stones/gravel poke through the fading asphalt edge before fully taking over!) instead of a hard straight cutoff line.
- **Lateral verge transition:** asphalt edge → weathered crumbling asphalt apron → packed gravel shoulder → grass tuft cards (instanced along shoulder edge!) → terrain meadow. No sharp geometric stripe!
- **Optional subtle puddles / damp sheen:** low roughness patches along low-lying gutters/ditches for realistic grazing-angle specular contrast.

### 4.4 Sidewalks, Curbs & Retaining Walls
- When a route passes through an urban area (detected via `highway=residential|living_street|secondary|primary` with adjacent buildings or OSM `sidewalk=*`):
  - **Stone granite curb:** chamfered `14 cm` vertical curb strip (`0.18 m` wide, granite PBR normal map, dark AO crease in gutter).
  - **Sidewalk strip (`1.0–1.8 m`):** cobblestone/paving-stone/concrete-slab variants (matching the `mapy.com` Horská cobblestone apron!).
  - **Dropped curbs** smoothly flattened at intersections, crossings, and driveways.
  - **Low Czech stone retaining walls + wooden/metal fence strips** (optional procedural roadside dressing when a house sits perched on a grassy bank beside a street, as seen on Jiráskova!).

### 4.5 Detailed Curves, Crossings, Intersections & Roundabouts
- **Curves:**
  - Keep **centripetal Catmull-Rom** (`alpha = 0.5`) with **curvature-adaptive spacing** (`1.5 m` on sharp hairpins `R < 25 m`, `4–6 m` on straights) so curves look buttery smooth up close with zero faceted chords.
  - Ensure **strictly horizontal left-to-right cross-sections** with smooth grassy embankment batters on the lower terrain side (never dark gravel walls!).
  - Add **optional gentle outer-curve banking/camber** (`0–3°`) only when flagged safe and **roadside delineator posts / white-black reflector bollards** or **steel guardrails** on steep outer bends.
- **Intersections & T-junctions:**
  - Replace simple circular apron discs with **filleted junction polygons**: compute incoming street tangent vectors, offset curb edges with **quadratic Bezier corner fillets (`R = 3.5–10 m`)**, triangulate cleanly on a **gentle least-squares fitted plane** matched to approaching road endpoints (zero horizontal blocking walls on hillsides!).
  - Align intersecting street textures cleanly into the apron with fading lane markings before the crossing box.
  - Place **stop lines, zebra crosswalks, dropped curbs, and subtle street signposts / lamp posts** at urban junctions.
- **Roundabouts:**
  - High-resolution ring (`>= 48` segments around full loop, curved entry/exit **flare fillets** blending tangentially into every approach leg!).
  - Entry **splitter islands** with painted white chevron markings, stone curbs, and yield triangles.
  - Raised **granite-curbed central island** with lush landscaped grass mound, ornamental shrubs, wildflowers, and occasional centerpiece tree or sculptural landmark (matching OSM `junction=roundabout`).

---

## 5. Deep Visual Design: Buildings, Windows & Roofs

### 5.1 Architectural Variety (Czech / European + International Adaptation)
Keep all existing `OsmSceneBuilder` footprints (`cuzk:ruian` multi-corner row-houses, courtyards with holes, 4-corner homes) and enrich them with:
- **True floor-aligned UVs:** `u` along true horizontal wall tangent, `v` measured from `baseZ` (`0.0`) upward in exact `3.0–3.2 m` story increments — **zero half-cut windows at the eave or plinth**!
- **Per-building deterministic facade palette** (respecting OSM `building:colour` when tagged, else deterministic hash):
  - Warm cream plaster, ochre yellow, terracotta-peach, pale sage, muted rose, sandstone grey, exposed red brick, modern white/light-grey stucco.
- **Layered facade detail:**
  - Light **stone/granite plinth** (`0.4–1.2 m` visible above ground, descending deep below grade on slopes).
  - Ground-floor **shopfront/door/garage trim** band on urban commercial/residential streets.
  - Crisp white/cream **recessed window frames, mullions, stone sills, and subtle drop shadows** — upgraded in `pbr_building.frag` with **sky Fresnel reflection + fake-interior depth parallax** (rooms look dim & three-dimensional instead of flat painted stickers!).
  - Horizontal **stringcourse cornice bands** between floors and projecting **eave cornices** along strictly horizontal rooflines.
- **Roof variety** (respecting OSM `roof:shape` / `roof:colour` / `roof:material` when tagged):
  - **Clay terracotta tiles** (classic red/orange curved tiles, normal + roughness maps)
  - **Concrete red tiles** (cleaner modern ridge profile)
  - **Dark charcoal slate shingles** (high-contrast subtle specular sheen)
  - **Standing-seam zinc/metal** (optional industrial/alpine roofs)
  - Strictly horizontal eaves on every building; pitched gabled/hipped roofs with overhanging eaves & chimneys on clean 4-corner houses; horizontal projecting cornice + parapet rim on complex multi-corner row-houses.

---

## 6. Deep Visual Design: Forests, Trees, Grass, Flowers & Rocks

### 6.1 GPU Hardware Instancing (Huge Visual & Performance Jump)
Instead of writing 150,000+ duplicated tree triangles into a single giant `TerrainMesh`, store **lightweight instance records** (~40 bytes/instance):
```cpp
struct FoliageInstance {
    float x, y, z;          // exact grounded terrain surface point
    float yawRadians;       // deterministic random rotation
    float scale;            // height/width variation (0.75..1.35)
    quint16 archetypeId;    // spruce, pine, oak, beech, birch, bush, grass, fern, flower, rock
    quint16 packedTint;     // subtle RGB/autumn color variation + wind phase
};
```
- **Memory savings:** 10,000 trees cost **~400 KB** in a GPU instance buffer instead of **~40 MB** of merged triangles!
- **Draw calls:** 1 instanced draw call per archetype per LOD level!
- **Total density:** easily supports **3,000–12,000+ trees** and **30,000–100,000+ roadside grass/flower tufts** on desktop!

### 6.2 Tree & Foliage Archetypes (3-Tier LOD)
| Archetype | LOD 0 (`0–90 m`) | LOD 1 (`90–260 m`) | LOD 2 (`260–1200 m`) |
|---|---|---|---|
| **Spruce / Pine (Conifer)** | Detailed trunk + layered alpha-cutout branch cards (`150–450` tris) | Simplified bough cards (`40–90` tris) | Crossed alpha-tested billboard impostor (`4` tris) |
| **Oak / Beech (Broadleaf)** | Flared trunk + primary limbs + dense alpha-cutout leaf cards (`200–500` tris) | Clustered leaf shell (`60–100` tris) | Crossed billboard impostor (`4` tris) |
| **Birch** | Distinctive white-black peeling bark trunk + delicate airy drooping foliage cards | Simplified birch cards | Crossed billboard impostor (`4` tris) |
| **Shrub / Bush / Hedge** | Multi-card dense leafy clump (`30–90` tris) | Low card clump (`12` tris) | Culled or faded |
| **Meadow Grass / Forest Grass / Ferns** | Crossed/curved alpha-cutout tufts (`6–18` tris), dense near road shoulders & parks | Culled smoothly via dithered distance fade (`55–120 m`) | Off |
| **Wildflower Patches** | Tiny scattered clusters mixed into meadow grass | Culled beyond `45 m` | Off |
| **Rocks / Boulders** | Smooth-shaded faceted mesh with wet/weathered PBR normal & moss top blend | Reduced mesh | Culled beyond `200 m` |

### 6.3 Forest & Park Realism (OSM + Copernicus DSM)
- Keep **route-proximity priority sorting** so roadside parks and woods (such as `sady Míru` / forest `1058435277` along Jiráskova in Aš) are always populated first.
- Expand canopy layering:
  - **Outer forest edge:** tapering mix of saplings, shrubs, tall meadow grass, and wildflowers blending seamlessly from grass bank to deep woodland (matches Image 2 & Image 4 of Jiráskova!).
  - **Forest interior:** rich leaf-litter/pine-needle floor (`forest_floor` PBR), denser overlapping crowns, moss/fern undergrowth (`forest-grass`), scattered weathered rocks, occasional leaning trees.
  - **Copernicus DSM canopy detection:** keep `dsmInferredTrees` tracked separately in diagnostics so inferred tree stands outside mapped OSM polygons fill in gaps honestly without claiming surveyed truth.
- **Subtle wind animation:** vertex-shader sine sway scaled by `heightAboveRoot` and per-instance phase (toggleable in **3D Setup**).

---

## 7. Deep Visual Design: Water, Rivers, Lakes & Terrain

### 7.1 Rivers, Streams & Ponds
- Replace static blue PNG triangles with an animated `water` shader:
  - Two scrolling normal-map layers moving along flow direction (for rivers/streams) or gently undulating (for ponds/lakes).
  - **Fresnel sky reflection** (reflective at shallow grazing cycling angles, translucent looking down into shallow water).
  - **Shoreline bank darkening** (wet-rock/mud roughness reduction `0.25–0.35` along the bottom `0.4 m` of bank skirts).
  - **Soft white edge foam** where bank skirt meets water surface.
  - Crisp sun specular glints along ripples.

### 7.2 Terrain Detail & Macro Variation
- Keep the **2× smooth Catmull-Rom DEM upsampling** (~15 m smooth grid from 30 m Copernicus GLO-30) and extend with **optional 3×/4× GPU hardware tessellation or near-camera smooth vertex displacement** on High/Ultra tiers.
- **Anti-tiling shader trick:** blend two UV scales (`1×` at `16 m` and `0.23×` rotated `37°`) using low-frequency world noise so distant hillsides never show obvious repeating checkerboard grass!
- **Slope & height splatting:** gentle slopes → lush meadow grass; flat arable OSM zones → crop furrows; forest polygons → shaded mossy needle/leaf litter; true cliffs (`normal.z < 0.45`) → stratified weathered rock; high elevations (optional) → alpine scree.

---

## 8. Lighting, Shadows, Atmosphere & Anti-Aliasing

- **Directional Sun + Cascaded Shadow Maps (CSM):**
  - Low/TV: Shadows **Off** (or single baked-angle vertex shading / blob AO under trees & buildings).
  - Balanced: **2 cascades**, `2048×2048`, `3×3` PCF soft filtering (`0–180 m`).
  - High / Ultra: **3–4 cascades**, `2048–4096`, soft rotated PCF (`0–450 m`).
  - Foliage casts shadows via alpha-tested depth pass so trees cast realistic dappled shadows across the asphalt road!
- **Sky, IBL & Fog:**
  - Procedural **Rayleigh/Mie sky dome** with sun halo & drifting translucent clouds.
  - Hemisphere sky-to-ground ambient bounce + subtle warm sunlight key matching the rider's selected time-of-day mood (`Morning`, `Clear Day`, `Golden Hour`, `Overcast` — explicitly visual mood only, never implies live weather).
  - Exponential height-aware aerial perspective fog blending distant ridges cleanly into the horizon.
- **Tone Mapping & Anti-Aliasing:**
  - Linear HDR lighting → **ACES Filmic tone mapping** → sRGB output (prevents blown-out white plaster & flat grey asphalt!).
  - Anti-aliasing options: **Off**, **FXAA** (ideal for GLES 3.0 / Android TV), **MSAA 2× / 4× / 8×** (crisp telephone lines, window mullions, curbs, and foliage edges on desktop!).
  - **Anisotropic texture filtering (`1× / 4× / 8× / 16×`)**: single biggest sharpness upgrade for road markings, asphalt grain, and cobblestones stretching into the horizon!

---

## 9. Asset & Texture Sourcing Matrix (Including Licensing Audit)

> [!IMPORTANT]
> **Licensing rule (from `concepts/3d.md` & `THIRD_PARTY_NOTICES.md`):**
> **Do not** scrape, commit, or redistribute copyrighted, paid, or personal-use-only textures/models inside the public repository or app installers. Commercial/personal packs (Poliigon, mixed Free3D, restricted Meshy tiers) are supported cleanly via the **Custom Local Asset Pack Importer** in **3D Setup**, where users supply assets they downloaded under their own license. All **bundled default assets** must be **CC0 (Public Domain)** or **originally created under MIT**.

### 9.1 Audit of User-Suggested Reference Links
| Asset / URL | Category | License / Redistribution Status | Integration Strategy |
|---|---|---|---|
| [Poliigon Concrete Roof Tiles Red #4844](https://www.poliigon.com/texture/concrete-roof-tiles-texture-red/4844) | Roof tiles | **Commercial / Personal License** — redistribution of raw assets prohibited | User-local import via `pack.json` slot `building.roof.concrete_red` |
| [Poliigon Clay Roof Tiles Red #4857](https://www.poliigon.com/texture/clay-roof-tiles-texture-red/4857) | Roof tiles | **Commercial / Personal License** — redistribution prohibited | User-local import via `pack.json` slot `building.roof.clay_red` |
| [Poliigon Roof Search](https://www.poliigon.com/search/roof?src=search) | Roof variants | **Commercial / Personal License** | User-local import slots (`roof.slate`, `roof.metal`, etc.) |
| [Poliigon Window Search](https://www.poliigon.com/search/window?src=search) | Windows & facades | **Commercial / Personal License** | User-local import slots (`building.window.*`, `building.facade.*`) |
| [Free3D Tree Set 2 #56906](https://free3d.com/3d-model/high-quality-realistic-tree-set-2-56906.html) | Realistic trees | **Verify per item** (many Free3D assets are *Personal Use Only*) | Convert to `.glb` + import via user pack slot `foliage.tree.*` |
| [Free3D Tree #67970](https://free3d.com/3d-model/tree-67970.html) | Tree | **Verify per item** | User pack slot `foliage.oak.lod0` |
| [Free3D Birch Tree #48016](https://free3d.com/3d-model/birch-tree-48016.html) | Birch tree | **Verify per item** | User pack slot `foliage.birch.lod0` |
| [Free3D Tree #3498](https://free3d.com/3d-model/tree-3498.html) | Tree | **Verify per item** | User pack slot `foliage.broadleaf.lod0` |
| [Free3D Grass #5099](https://free3d.com/3d-model/grass-5099.html) | Meadow grass | **Verify per item** | User pack slot `foliage.grass.meadow` |
| [Free3D Forest Grass #2452](https://free3d.com/3d-model/forest-grass-2452.html) | Forest grass | **Verify per item** | User pack slot `foliage.grass.forest` |
| [Free3D Grass & Flowers Ground #8504](https://free3d.com/3d-model/grass-flowers-ground-8504.html) | Grass + flowers | **Verify per item** | User pack slot `foliage.grass.flowers` |
| [Meshy.ai Grass Textures](https://www.meshy.ai/textures/grass) | Grass PBR | **Check Meshy tier** (Free = typically CC-BY 4.0 w/ attribution; Paid = private rights) | Optional import slot `terrain.grass` (add attribution if CC-BY) |
| [Meshy.ai Wet Grey Rock](https://www.meshy.ai/textures/stone/wet-grey-rock) | Wet stone / riverbank | **Check Meshy tier** | Optional import slot `terrain.rock.wet` |
| [Meshy.ai Dark Weathered Rock](https://www.meshy.ai/textures/stone/dark-weathered-rock) | Cliff / weathered rock | **Check Meshy tier** | Optional import slot `terrain.rock.weathered` |

### 9.2 Recommended **CC0 / Public-Domain** Default Bundle Sources (Safe to Download & Ship!)
These platforms require **no account**, release **100% CC0 (Public Domain)** PBR sets & models, and can legally be converted to 1K/2K mipmapped PNG/KTX2/glTF and bundled directly (or shipped as an optional downloadable HD pack from GitHub Releases) with recorded provenance in `THIRD_PARTY_NOTICES.md`:

| Scene Element | Primary CC0 Source | Search / Example Assets | Maps / Format Needed |
|---|---|---|---|
| **Asphalt (clean & cracked)** | [ambientCG](https://ambientcg.com) | *Asphalt* category (e.g., *Asphalt 007*, weathered dark & light variants) | Albedo, Normal (GL), Roughness, AO |
| **Road markings (overlay decals)** | [ambientCG](https://ambientcg.com) | *Road Lines* category (e.g., *Road Lines 011*, *026*, *030*) + original crisp SVG→PNG EU crosswalk/arrow atlas | Alpha-masked Albedo, Roughness |
| **Sidewalks, curbs & cobblestones** | [ambientCG](https://ambientcg.com) | *Paving Stones* (e.g., *009*, *012*, *018*) & *Concrete* for curbstones/slabs | Albedo, Normal, Roughness, AO |
| **Gravel & dirt trails** | [ambientCG](https://ambientcg.com) | *Gravel* & *Ground / Soil* categories | Albedo, Normal, Roughness, AO |
| **Roofs (clay red, terracotta, slate, concrete)** | [Poly Haven](https://polyhaven.com/textures) / [ambientCG](https://ambientcg.com) | *Roof Tiles* (terracotta), *Clay Roof Tiles*, *Roof Slates*, *Corrugated Steel* | Albedo, Normal, Roughness, AO |
| **Building facades (plaster, stucco, brick)** | [Poly Haven](https://polyhaven.com/textures) / [ambientCG](https://ambientcg.com) | *Plaster*, *Painted Plaster*, *Brick*, *Stone Wall* (plinths!) | Albedo, Normal, Roughness, AO |
| **Windows & doors** | Original procedural vector→PBR atlas + [OpenGameArt](https://opengameart.org) (CC0) | Multi-pane European casement, attic dormer, ground-floor shopfront, garage door, shutters | Albedo, Roughness (low on glass), Normal, Interior Mask |
| **Grass, meadow & agricultural fields** | [ambientCG](https://ambientcg.com) / [Poly Haven](https://polyhaven.com/textures) | *Grass*, *Moss*, *Farmland / Ploughed Soil* | Albedo, Normal, Roughness, AO |
| **Forest floor & tree bark** | [ambientCG](https://ambientcg.com) / [Poly Haven](https://polyhaven.com/textures) | *Forest Ground*, *Leaf Litter*, *Bark* (spruce, oak, birch!) | Albedo, Normal, Roughness, AO |
| **Rocks (wet riverbank & weathered cliff)** | [Poly Haven](https://polyhaven.com/textures) / [ambientCG](https://ambientcg.com) | *Rock Face*, *Mixed Rock Tiles*, *Riverbed Pebbles*, *Wet Cliff* | Albedo, Normal, Roughness, AO |
| **Rivers & water normal maps** | Original seamless procedural multi-octave wave normal generator (MIT) | Tileable dual-layer wave normal maps + foam mask | Normal (2×), Foam Alpha |
| **3D Trees, Birch, Grass & Flowers** | [Poly Haven Models](https://polyhaven.com/models) (CC0) / [Poly Pizza](https://poly.pizza) (CC0) / [OpenGameArt](https://opengameart.org) (CC0 filter) | Field grass, forest fern/grass, dandelion/flower clusters, pine/fir saplings, birch & oak archetypes | Optimized `.glb` (LOD 0/1/2) + alpha-tested foliage atlas |
| **Fallback / Offline Safety** | Existing `scripts/generate_terrain_textures.py` (MIT) | 13 bundled lightweight PNGs | Always available if HD pack not installed |

### 9.3 Unified Asset Pack Format (`pack.json`)
Both the **bundled CC0 default pack** and any **user-downloaded custom pack** (Poliigon / Free3D / Meshy converted locally) share one simple directory contract:
```text
<pack-root>/
├── pack.json                  # Schema version, name, author, license, attribution, slot bindings
├── textures/
│   ├── road_asphalt_clean_{albedo,normal,rough}.ktx2  (or .png)
│   ├── road_asphalt_urban_{albedo,normal,rough}.ktx2
│   ├── road_markings_eu_atlas.png
│   ├── sidewalk_cobble_{albedo,normal,rough}.ktx2
│   ├── building_plaster_01_{albedo,normal,rough}.ktx2
│   ├── building_roof_clay_red_{albedo,normal,rough}.ktx2
│   ├── building_roof_slate_{albedo,normal,rough}.ktx2
│   ├── water_normal_{a,b}.png
│   └── ...
└── models/
    ├── tree_spruce_lod{0,1}.glb
    ├── tree_oak_lod{0,1}.glb
    ├── tree_birch_lod{0,1}.glb
    ├── bush_shrub_lod0.glb
    ├── grass_meadow.glb
    ├── grass_forest.glb
    ├── flowers_patch.glb
    └── rock_weathered.glb
```
- **Automatic texture conversion script (`scripts/prepare_asset_pack.py`):** optional offline tool that resizes downloaded 4K/8K textures down to device-safe 512/1K/2K mipmapped PNG or KTX2/Basis (ETC2/ASTC/BC7), flips DirectX → OpenGL normal Y channel when needed, and generates `pack.json` with validation checksums.
- **License metadata field:** `pack.json` stores `attribution` which feeds straight into the 3D view's attribution overlay and **3D Setup** screen.

---

## 10. New Fullscreen Screen: **"3D Setup"**

Built on `FullscreenAmbientPage` following every guideline in `.agents/rules/ui-page-design.md`:
- Consistent top-right **Back** button and bottom-right icon actions (Reset Defaults, Help, Benchmark).
- Clean two-column layout on desktop (scrollable settings cards left + live **3D preview widget** & performance telemetry right); single-column focusable list on Android TV with crisp D-pad navigation.
- All values persist immediately in `QSettings` under `terrain3d/*`.

### Settings Specification
| Group | Setting | Control | Persisted Key (`terrain3d/...`) | Options / Range | Default |
|---|---|---|---|---|---|
| **Preset & Engine** | Quality Preset | Segmented selector | `qualityPreset` | `Low (TV)`, `Balanced`, `High`, `Ultra`, `Custom` | `balanced` |
| | Graphics Backend | Dropdown | `graphicsBackend` | `Auto (QRhi)`, `Vulkan`, `Direct3D 11`, `Direct3D 12`, `OpenGL / GLES 3`, `Metal`, `CPU Fallback` | `auto` |
| | Resolution Scale | Slider + Auto toggle | `resolutionScale` / `adaptiveResolution` | `Auto`, `50%`–`125%` | `Auto` |
| **Image Quality** | Anti-Aliasing | Dropdown | `antiAliasing` | `Off`, `FXAA`, `MSAA 2×`, `MSAA 4×`, `MSAA 8×` | `fxaa` (TV), `msaa4x` (PC) |
| | Anisotropic Filtering | Dropdown | `anisotropy` | `1×`, `4×`, `8×`, `16×` | `8×` |
| | Texture Resolution Cap | Dropdown | `maxTextureSize` | `512 px`, `1024 px`, `2048 px`, `4096 px` | `1024 px` (mobile), `2048 px` (PC) |
| | Texture Pack | Toggle + Picker + Validate | `texturesEnabled` / `texturePackPath` | Bundled CC0 / Custom folder | Bundled |
| **Lighting & Shadows** | Shadow Quality | Dropdown | `shadowQuality` | `Off`, `Low (1024, 1c)`, `Medium (2048, 2c)`, `High (4096, 3c)` | `medium` |
| | Soft Shadow Filtering (PCF) | Toggle | `softShadows` | On / Off | `true` |
| | Time-of-Day Mood | Segmented selector | `lightingMood` | `Morning`, `Midday`, `Golden Hour`, `Overcast` | `midday` |
| | Atmosphere / Clouds / Fog | Toggles | `atmosphereEnabled` / `cloudsEnabled` / `fogEnabled` | On / Off | `true` |
| **World Detail** | Road Detail | Dropdown | `roadDetail` | `Standard`, `Detailed (curbs & decals)`, `Ultra (+guardrails & signs)` | `detailed` |
| | Building Detail | Dropdown | `buildingDetail` | `Standard`, `Detailed (cornices & parallax windows)` | `detailed` |
| | Water Quality | Dropdown | `waterQuality` | `Basic`, `Animated Normals`, `Full (+Fresnel reflection)` | `normals` |
| | Terrain Smoothness | Dropdown | `terrainUpsample` | `Native (1×)`, `Smooth (2×)`, `Fine (3×, desktop)` | `2×` |
| **Vegetation & Forests** | Tree Density | Slider | `treeDensityPercent` | `0%`–`150%` | `100%` |
| | Grass & Flowers Density | Slider | `grassDensityPercent` | `0%`–`150%` | `100%` (PC), `0%` (TV) |
| | Foliage Wind Sway | Toggle | `windEnabled` | On / Off | `true` |
| | Impostor / Draw Distance | Slider | `viewDistanceMeters` | `400 m`–`3000 m` | `1800 m` |
| **Camera & Overlays** | Show GPS Coordinates | Toggle | `showGpsOverlay` | On / Off | `true` |
| | Show Diagnostics HUD | Toggle | `showDiagnostics` | On / Off | `false` |
| | Show Data Attribution | Toggle | `showAttribution` | On / Off | `true` |
| **Storage & Tools** | Route 3D Cache Info | Read-only label + Clear btn | — | Displays GB used, clear assets safely | — |
| | 5-Second Benchmark | Action button | — | Measures avg FPS, min 1% frame time, VRAM estimate, suggests preset | — |
| | Reset 3D Defaults | Bottom bar icon | — | Restores defaults for active device class | — |

### Navigation Entry Points
- Add a **"3D Setup"** button inside the main **Setup** page (and optional quick gear shortcut icon in the **Route Preview** dialog corner).
- Never block or interrupt an active workout; live-applied graphics changes recompile pipelines safely on the render thread and gracefully fall back to previous values on error.

---

## 11. Device Quality Tiers & Resource Budgets

| Metric | Low (Android TV ARMv7) | Balanced (Phone / Laptop) | High (Desktop GPU) | Ultra (Dedicated PC GPU) |
|---|---|---|---|---|
| **Backend** | OpenGL ES 3.0 | Vulkan / D3D11 / GLES 3 | Vulkan / D3D11 / D3D12 | Vulkan / D3D12 |
| **Target FPS / Res** | 30 FPS @ 720p | 60 FPS @ 1080p | 60 FPS @ 1080p–1440p | 60+ FPS @ 1440p–4K |
| **Anti-Aliasing** | Off / FXAA | FXAA | MSAA 4× | MSAA 4×–8× |
| **Anisotropy** | 2× | 4×–8× | 8×–16× | 16× |
| **Shadows** | Off | 2-cascade 2048px | 3-cascade 2048px | 4-cascade 4096px |
| **Max Texture Size** | 512 px (ETC2/ASTC) | 1024 px | 2048 px | 4096 px |
| **Tree Instances** | ~600 (impostors > 120 m) | ~2,500 | ~6,000 | ~12,000+ |
| **Grass / Flowers** | Off | Near `0–40 m` | Dense `0–75 m` | Very dense `0–120 m` |
| **VRAM Budget** | ≤ 96 MB | ≤ 256 MB | ≤ 512 MB | ≤ 1.5 GB |
| **Draw Calls / Frame** | ≤ 60 | ≤ 150 | ≤ 300 | ≤ 500 |

---

## 12. CMake & Cross-Platform Build Integration

### Required CMake Changes (Minimal)
1. **Qt 6.12 components:** add `ShaderTools` alongside existing `Widgets Sql Xml Bluetooth Network TextToSpeech` (`find_package(Qt6 6.12 REQUIRED ...)` — `QRhi` and `QRhiWidget` are already inside `Qt6::Gui` / `Qt6::Widgets`!).
2. **Shader compilation:** use `qt_add_shaders(kinetiqo-trainer "terrain_shaders" PREFIX "/shaders" FILES ...)` in `CMakeLists.txt` to compile all `.vert`/`.frag` shaders into embedded `.qsb` bundles once per build.
3. **Optional `cgltf` (MIT, single header):** vendored under `third_party/cgltf.h` for zero-dependency `.glb`/`.gltf` archetype loading (recorded in `THIRD_PARTY_NOTICES.md`).
4. **Headless tests:** `test-terrain-3d` keeps linking only `Qt6::Core Qt6::Gui Qt6::Network Qt6::Sql TIFF::tiff` and tests geometry, asset pack validation, instancing buffers, and `SoftwareTerrainRenderer` fallback without requiring a physical GPU in CI.
5. **No new system dependencies on Linux/Windows/Android:** Qt 6.12 already ships Vulkan, D3D11/12, and OpenGL ES 3.0 QRhi backends inside its runtime!

---

## 13. Phased Implementation Roadmap

```mermaid
flowchart LR
    P1["Phase 1: QRhi Foundation + Fallback"] --> P2["Phase 2: PBR Terrain, Sky & Fog"]
    P2 --> P3["Phase 3: Road, Markings, Curbs & Junctions"]
    P3 --> P4["Phase 4: Buildings, Roofs & Parallax Windows"]
    P4 --> P5["Phase 5: Instanced Trees, Grass & Forests"]
    P5 --> P6["Phase 6: Animated Water & Rivers"]
    P6 --> P7["Phase 7: Shadows (CSM), AA & Post-Process"]
    P7 --> P8["Phase 8: Asset Pack Importer & CC0 Bundle"]
    P8 --> P9["Phase 9: 3D Setup Fullscreen UI"]
    P9 --> P10["Phase 10: Profiling & Cross-Platform Acceptance"]
```

| Phase | Deliverable | Exit Criteria |
|---:|---|---|
| **1** | `ITerrainRenderBackend`, `QrhiTerrainViewWidget` (`QRhiWidget`), basic vertex/material shader, auto-fallback to `SoftwareTerrainRenderer`, `qt_add_shaders` in CMake. | Renders existing `route-3` chunks at 60 FPS on Windows x64 & Linux x64 with identical camera & GPS HUD; CI headless tests pass unchanged. |
| **2** | Procedural Rayleigh/Mie sky dome, drifting clouds, aerial fog, macro noise anti-tiling terrain shader with slope/height splatting. | No tiling patterns on distant hills; smooth horizon; crisp daylight lighting. |
| **3** | Arc-length `(s, t)` road UVs, asphalt variants, alpha decal marking atlas, longitudinal gravel/dirt transitions, stone curbs & sidewalks, Bezier-filleted junctions, splitter-island roundabouts, anisotropic filtering. | Visually verified side-by-side against Horská / Jiráskova `mapy.com` references; zero blocking walls, smooth transitions, crisp markings at grazing angles. |
| **4** | Floor-aligned building UVs, per-building pastel plaster/brick PBR sets, fake-interior parallax windows with Fresnel glass reflection, terracotta/concrete/slate roofs, cornices & plinths. | No cut-off windows on angled/sloped walls; believable European streetscapes. |
| **5** | `TerrainInstanceBuffer`, `cgltf` `.glb` loader, GPU instanced spruce/oak/birch/bush/grass/flower/rock archetypes (LOD 0/1/2 + billboard impostors), wind sway, route-proximity forest priority + DSM canopy stands. | `sady Míru` & roadside parks look genuinely dense; zero tree-on-road collisions; low memory footprint. |
| **6** | Dual-scrolling animated river/lake normal maps, Fresnel sky reflection, edge foam, wet bank roughness darkening. | Realistic reflective rivers/ponds grounded with zero air gaps. |
| **7** | Cascaded Shadow Maps (CSM + alpha-tested foliage shadows), PCF soft filtering, FXAA / MSAA 2×–8×, ACES Filmic tone mapping. | Crisp dappled tree shadows across asphalt; clean anti-aliased edges; toggleable cleanly. |
| **8** | `pack.json` schema, bundled lightweight CC0 PBR + `.glb` starter pack, `scripts/prepare_asset_pack.py` converter, custom user pack importer supporting Poliigon/Free3D/Meshy local folders. | Zero non-CC0 assets in repo; custom pack loads & falls back safely if a slot is missing; `THIRD_PARTY_NOTICES.md` complete. |
| **9** | Fullscreen **`3D Setup`** page (`FullscreenAmbientPage`) with live preview, all persisted `terrain3d/*` controls, cache manager, 5-second benchmark, Android TV D-pad support. | Every setting persists and updates live without disrupting training state. |
| **10** | Full matrix profiling & acceptance across **Windows x64**, **Linux x64**, **Linux ARM64**, **Android phone**, and **Android TV ARMv7**; sustained 1-hour ride memory/thermal check. | Meets target FPS/VRAM budgets per tier; offline ride works end-to-end; zero crashes on driver fallback. |

---

## 14. Risks & Mitigations

| Risk | Mitigation |
|---|---|
| **Android TV / older GPU lacks Vulkan or MSAA** | Automatic QRhi backend fallback (`Vulkan → GLES 3.0 → CPU`); force FXAA or AA-Off on Low/TV tier; `qsb` compiles GLSL ES 3.00 alongside SPIR-V. |
| **Qt `QRhiWidget` overlay stacking glitches with HUD** | Render GPS HUD / diagnostics cleanly either via a dedicated lightweight transparent child widget or post-pass blit; verify on both Windows D3D11 and Linux Wayland/X11 early in Phase 1. |
| **Large CC0 textures balloon installer size** | Ship compact **512–1024 px KTX2/ETC2/ASTC** default pack (`~15–30 MB`) inside app; offer optional downloadable 2K/4K HD pack separately. |
| **Road/junction triangulation glitches on steep slopes** | Keep existing least-squares / center-anchored intersection plane math from `terrain-3d-impl-11`; add unit regression tests covering 15%–20% sloped T-junctions and hairpins before adding visual decals. |
| **Accidental bundling of commercial textures** | Keep `scripts/prepare_asset_pack.py` validating `pack.json` license tags; CI check rejects unrecorded files under `textures/` or `models/`. |
| **Stale GPU driver / shader compile failure** | Catch pipeline-creation errors gracefully, log detailed QRhi backend diagnostics, and auto-switch that session to `SoftwareTerrainRenderer` without interrupting a ride. |
