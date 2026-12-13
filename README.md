# Binax Engine

<p align="center">
<b>A custom game engine and editor built with C++20 / OpenGL 4.6</b><br>
Deferred rendering · PBR · CSM/Spot/Point shadows · SSAO · Volumetric Fog · Reflection probes<br>
Skeletal animation · Multithreaded job system · ECS · GPU-driven pipeline · Built-in scene editor
</p>

<p align="center">
<a href="https://github.com/atomizr/BinaxEngine/blob/main/LICENSE"><img alt="License" src="https://img.shields.io/badge/license-MIT-blue.svg"></a>
<img alt="Language" src="https://img.shields.io/badge/language-C%2B%2B20-orange.svg">
<img alt="OpenGL" src="https://img.shields.io/badge/OpenGL-4.6-5586a4.svg">
<img alt="Status" src="https://img.shields.io/badge/status-work%20in%20progress-yellow.svg">
</p>

## 📖 About

**Binax Engine** is a game engine and scene editor being developed from scratch in C++20 using OpenGL 4.6 Core. The project serves as a hands-on learning and experimentation platform for studying the internals of modern graphics engines — from deferred rendering and PBR to GPU-driven rendering, skeletal animation, multithreaded simulation and ECS architecture.

The engine includes a full-featured editor with a scene hierarchy, component inspector, gizmos, material editor, in-editor shader editor with live reload, embedded console, object picking, multi-selection, undo/redo, reflection probes with bake persistence, an animation inspector with timeline scrubbing, and JSON serialization.

> ⚠️ The project is under active development. APIs and file formats may change without backward compatibility.

---

## ✨ Current Features

### Graphics & Rendering

- **Deferred Shading** with a G-Buffer (positions + probe index, normals, albedo + AO, material parameters, velocity).
- **PBR lighting** with support for up to **32 light sources**: directional, point, and spot lights.
- **Shadows for all light types:**
  - **Directional** — Cascaded Shadow Maps (1–4 cascades, practical split scheme, texel snapping, PCF soft shadows).
  - **Spot** — per-light shadow map layer (up to 4 spot casters, PCF soft).
  - **Point** — cubemap array shadows (up to 2 point casters, 4-tap PCF).
  - Global `lighting.bxdata` settings: resolution, cascade count, max distance, depth/normal bias, softness, fade-out. Legacy `shadows.bxdata` is auto-migrated.
- **Global ambient** (Lighting Settings): color + intensity, from pure realism (black) to fully flat visibility.
- **SSAO** (Screen-Space Ambient Occlusion):
  - Half-resolution raymarch with 4–32 hemisphere samples.
  - Depth-aware bilinear upsample in `lighting.frag` (rejects samples across depth discontinuities).
  - Two-pass separable bilateral blur (edge-preserving, H + V).
- **Volumetric Fog / God Rays** as a post-process:
  - Half-res raymarch through the CSM shadow map with height mask and Henyey-Greenstein phase factor.
  - Animated 3D value-noise FBM for drifting "smoke" inside the light shafts.
  - N-iteration separable gaussian blur, additive composite into HDR before TAA.
- **Reflection probes** (box zones):
  - Editor-visible wireframe boxes.
  - Bake into a `GL_TEXTURE_CUBE_MAP_ARRAY` (up to 4 probes, 128/256/512/1024 per set).
  - Box projection (parallax-corrected) per probe, optional skybox inclusion.
  - Binary bake persistence to `resources/reflection_bakes.bxbake`.
  - Skinned characters are baked in their current pose.
- **Materials:**
  - Shader types: `Lit` (full PBR + IBL), `Simple Lit` (no PBR maps, no IBL), `Unlit` (albedo + emissive).
  - Blend modes: `Opaque` (G-Buffer), `Alpha Test` (G-Buffer + discard), `Transparent` (sorted forward pass on top of HDR).
  - Bindless textures (`GL_ARB_bindless_texture`).
- **GPU-driven rendering:**
  - Compute-shader frustum culling at the instance-group level.
  - Indirect draws (`glMultiDrawElementsIndirectCount`).
  - Instancing with SSBOs for instances, materials, meshes, **bone palettes**, and per-group draw templates.
- **Selection outline** — screen-space dilate around selected objects, shares G-Buffer depth for correct occlusion, **skin-aware** (follows the animated pose).
- **Wireframe overlay** — editor-only mesh edges over the shaded image, **skin-aware**, adjustable color/opacity.
- **Skybox** — cubemap with rotation and adjustable brightness.
- **Post-processing:** ACES / Reinhard / Filmic / AgX / Linear tonemapping, TAA (Halton jitter + YCoCg neighborhood clip), FXAA, Bloom, Motion Blur with depth rejection, Vignette, Film Grain, Chromatic Aberration, Lens Distortion, Fog (linear / exp / exp²), Color grading (exposure / contrast / saturation / temperature / tint / LGG).

### 🦴 Skeletal Animation

- **Assimp-based import** of skeletons and clips from `.fbx`, `.gltf`, `.glb`, `.dae`, and any other supported format.
- **Handle-based animation assets:**
  - `SkeletonLibrary` → `.bxskel` (JSON): full node hierarchy, per-bone offset matrices, global inverse transform, cached bind palette.
  - `AnimationLibrary` → `.bxanim` (JSON): per-node TRS channels, seconds-based keys, duration, source ticks-per-second.
- **Correct assimp skinning math:** `boneMatrix = GlobalInverse * animatedNodeWorld * OffsetMatrix`. Animation channels target *nodes*; nodes without channels keep their bind transform. Constant extrapolation (clamp) at clip boundaries.
- **GPU skinning** through a single bone-palette SSBO (binding 3) shared by all passes: geometry, forward transparent, directional/spot/point shadows, reflection probe bakes, outline and wireframe.
- **Per-mesh bone remap** — vertex bone indices are u8 and mesh-local, so a skeleton can be arbitrarily large while each mesh references up to 256 bones.
- **Up to 4 influences per vertex**, normalized and encoded as `u8` weights (`aiProcess_LimitBoneWeights`), with largest-remainder rounding so weights always sum to 255.
- **Animation-only files supported** — import a Mixamo *"Without Skin"* FBX directly onto an existing character. `AI_SCENE_FLAGS_INCOMPLETE` scenes are accepted when animations are present.
- **`AnimatorComponent`** — skeleton reference, clip list, current clip, speed, looping, play/pause, scrubbable timeline.
- **Hierarchy-driven binding** — a skinned mesh finds its animator through the `ParentComponent` chain, so links survive undo/redo, duplication and scene reload without storing entity IDs.
- **Bind-pose fallback** — meshes without an animator (or with a missing skeleton) render in bind pose instead of disappearing.
- **Rig mismatch diagnostics** — the importer logs how many animation channels match the target skeleton's node names.

### 🧵 Multithreading

- **`Core/JobSystem`** — a lightweight worker pool with `ParallelFor`:
  - Dynamic chunk claiming via atomics (automatic load balancing across skeletons of different complexity).
  - Generation-based completion barrier that guarantees job lifetime (no use-after-free of stack-allocated jobs).
  - The main thread participates in the work instead of blocking.
  - Adaptive grain size (~4 chunks per participant).
- **Parallel pose evaluation** — `AnimationSystem` phase 1 runs across workers over raw component pointers. Workers never touch the EnTT registry structure or OpenGL; staging and SSBO upload stay on the main thread.
- **Dirty-skip optimization** — paused or unchanged poses are not re-evaluated, so a paused crowd costs almost nothing.
- **Runtime tuning** — `Anim Workers` slider in the Stats panel (0 = single-threaded), applied on slider release. Defaults to `logical cores − 1`.
- Deterministic results: parallel and single-threaded paths produce identical poses.

### Architecture

- **ECS** based on [EnTT](https://github.com/skypjack/entt) — components: `Transform`, `WorldTransform`, `PrevTransform`, `MeshComponent`, `MaterialComponent`, `CameraComponent`, `LightComponent`, `SkyboxComponent`, `PostProcessComponent`, `ReflectionProbeComponent`, `AnimatorComponent`, `SkinnedBoneOffset` (transient), `EntityFlags`, `ParentComponent`, `NameComponent`, `SystemEntityTag`.
- **Systems:** `TransformSystem` (cached world matrices, cycle protection), `AnimationSystem` (parallel pose evaluation → palette staging → GPU upload), `RenderSystem` (frame data build, light collection, GPU picking).
- **Entity flags** (`Enabled` / `Static`) — Unity-style toggle in the Inspector header; disabled entities are grayed out in the Hierarchy and skipped by the renderer.
- **Transform hierarchy** with cached world matrices and depth-limited cycle protection.
- **Reflection system** for automatic inspector widget generation and serialization, with per-field `VisibleWhen` predicates, `ReadOnly` and `Transient` markers.
- **JSON serialization with versioning:**

  | Format | Type | Contents |
  |---|---|---|
  | `.bxlvl` (v4) | JSON | Scene: entities, components, parent links, asset references by name |
  | `.bxmat` | JSON | Material: shader type, blend mode, PBR factors, texture paths |
  | `.bxskel` | JSON | Skeleton: node tree, bone offsets, global inverse |
  | `.bxanim` | JSON | Animation clip: TRS channels, duration, ticks-per-second |
  | `.bxdata` | JSON | Post-processing and lighting settings |

- **Binary caches:**

  | Format | Contents |
  |---|---|
  | `.bxmesh` (v2) | Vertices + indices, optional skin block (skeleton name + per-mesh bone remap). **v1 files still load.** |
  | `.bxbake` | Pre-baked reflection cubemaps — reload without re-baking |

- **Snapshot-based Undo/Redo** — serializes the whole scene to JSON on every edit; 30-state history, automatic pruning on new branch.

### Editor

- **Modern dark theme** — rounded corners, white accent, OKLAB-based color interpolation.
- **Animated UI** powered by [ImAnim](https://github.com/SoufianeKHIAT/im_anim).
- **Hierarchy** with drag-and-drop parenting, search, multi-select, per-object enable/disable, context menu (Duplicate / Delete / Unparent / **Import Animation…**), and:
  - File menu: Save / Load.
  - Settings menu: Lighting Settings.
  - `+ New` menu: Create Empty · Light (Directional / Spot / Point) · Reflection Box · Import Mesh… · Primitives (Cube).
- **Inspector** powered by reflection — automatic widgets for all registered components, with custom sections for:
  - `Material` — shader type, blend mode, texture slots, Make Unique, usage counter.
  - `Reflection Probe` — resolution, Bake Now / Bake + Save / Load From File.
  - `Animator` — clip dropdown, Play/Pause, Restart, Loop, timeline scrubber, speed, Import Animation button.
- **Viewport** with gizmos ([ImGuizmo](https://github.com/CedricGuillemet/ImGuizmo)): translate, rotate, scale with grid snapping, World/Local toggle.
- **Debug gizmos:** light gizmos (point range circles, spot cones, directional arrow) and reflection probe boxes.
- **Object picking** — click any mesh in the viewport to select it (reads G-Buffer position, no CPU raycasts).
- **Multi-selection** — `Shift + Click` in viewport or hierarchy.
- **Undo / Redo** — `Ctrl + Z` / `Ctrl + Y` / `Ctrl + Shift + Z`.
- **Material editor** — edit PBR parameters and assign textures.
- **In-editor shader editor** (`F4`) — tabbed GLSL editor with syntax highlighting; save triggers `DeferredRenderer::ReloadShaders()` for instant feedback. Includes all shadow, SSAO, volumetric-fog, probe, skinning, outline and wireframe shaders.
- **Embedded console** (`~`) — filter by level, full-text search, auto-scroll. Custom `spdlog` sink (8192-entry ring buffer).
- **Toast notifications** ([imgui-notify](https://github.com/patrickcjk/imgui-notify) + Font Awesome 5).
- **Stats overlay** — FPS graph, frame budget bar, draw calls, vertices, triangles, visible/culled instances, TAA/PostFX state, mesh/material/instance counts, VSync toggle, GPU culling toggle, **Anim Workers slider**.
- **Import dialog** — bounds preview, mesh/material/bone/clip counts, Auto-fit / Original / Custom scale, floor recenter (disabled for skinned meshes), UV V/U flip and normal flip fix-ups, auto-focus on the imported model.

---

## 🎬 Animation Workflow

1. **Import a skinned model** — `+ New → Import Mesh…` → pick an `.fbx` with bones. The dialog shows bone and clip counts; `Place on floor` is disabled (recentering would break the bind pose). Import creates a **root entity with `AnimatorComponent`** and parented mesh children.
2. **Play** — select the root, open the `Animator` section in the Inspector: pick a clip, hit Play, scrub the timeline, adjust Speed and Loop.
3. **Add animations from separate files** — select the character root → right-click in Hierarchy → **Import Animation…** → pick an animation-only FBX (e.g. Mixamo *"Without Skin"*). The clip is saved as `.bxanim` and appended to the animator. `Import Mesh…` also accepts animation-only files when an Animator is selected.
4. **Check the console** — the importer logs `N/M channels match skeleton`. Zero matches means the rigs use different node names (see Known Limitations).
5. **Save** (`Ctrl+S`) — skeleton, clips and animator state are persisted; skinned meshes are cached as `.bxmesh` v2 with their bone remap.
6. **Scale the crowd** — duplicate with `Ctrl+D`, then tune `Anim Workers` in the Stats panel to trade CPU cores for framerate.

---

## 🛠️ Tech Stack

| Category | Technology |
|---|---|
| Language | C++20 |
| Graphics | OpenGL 4.6 Core |
| Windowing / Input | [GLFW](https://www.glfw.org/) |
| OpenGL Loader | [GLAD](https://github.com/Dav1dde/glad) |
| Math | [glm](https://github.com/g-truc/glm) |
| ECS | [EnTT](https://github.com/skypjack/entt) |
| Editor UI | [Dear ImGui](https://github.com/ocornut/imgui) + [ImGuizmo](https://github.com/CedricGuillemet/ImGuizmo) |
| UI Animation | [ImAnim](https://github.com/SoufianeKHIAT/im_anim) |
| Toast Notifications | [imgui-notify](https://github.com/patrickcjk/imgui-notify) |
| Icons | Font Awesome 5 (embedded `fa_solid_900`) |
| Code Editor | Custom `TextEditor` (based on [BalazsJako/ImGuiColorTextEdit](https://github.com/BalazsJako/ImGuiColorTextEdit)) |
| Logging | [spdlog](https://github.com/gabime/spdlog) |
| Image Loading | [stb_image](https://github.com/nothings/stb) |
| Model & Animation Import | [Assimp](https://github.com/assimp/assimp) (static, `assimp-vc143-mt`) |
| JSON | [nlohmann/json](https://github.com/nlohmann/json) |
| Threading | `std::thread` / `std::atomic` (custom `JobSystem`, no external deps) |
| Build System | CMake |

---

## 🆕 Recently Added

### Skeletal Animation

- **`SkeletonAsset` / `SkeletonLibrary`** (`.bxskel`) — flattened node hierarchy (parent-before-child order), per-bone `OffsetMatrix`, `GlobalInverse`, decomposed default TRS per node, cached bind palette. Handle-based, name-indexed, JSON persistence with `LoadAll` / `SaveAll`.
- **`AnimationClip` / `AnimationLibrary`** (`.bxanim`) — per-node position/rotation/scale channels, keys converted from ticks to seconds at import, binary-search sampling with `lerp` / `slerp`, constant clamp outside the key range.
- **`BonePaletteBuffer`** — one SSBO (binding 3) holding every instance's palette slice per frame, with capacity doubling and an identity fallback for empty frames.
- **`AnimatorComponent`** — `SkeletonName`, `ClipNames`, `CurrentClip`, `Speed`, `Looping`, `Playing` are serialized; `Time`, asset handles, computed `Palette` and dirty-tracking fields are runtime-only (never reflected, never serialized).
- **`SkinnedBoneOffset`** — transient per-frame marker written by `AnimationSystem`, not registered in the component registry (invisible in the Inspector, never serialized).
- **`AnimationSystem`** — three phases: parallel animator update → main-thread per-mesh palette staging with bone remap → single GPU upload.
- **`MeshImporter`** — extracts the node tree, deduplicates bones across submeshes, encodes normalized u8 weights, builds per-mesh remap tables, and imports every `aiAnimation` in the file (including animation-only scenes).
- **`MeshCache` v2** — optional skin block after the vertex/index payload; v1 caches remain readable.
- **`MeshLibrary::MeshSkinData`** — side table keyed by mesh handle: `HasSkin`, `SkeletonName`, resolved handle, `BoneRemap`.
- **`RenderSystem`** — writes `BoneOffset` and `InstanceFlags::Skinned` for both opaque and transparent instances.
- **Skin-aware outline and wireframe** — `outline.vert` and `wireframe.vert` now read the instance and bone SSBOs, so selection outlines and mesh edges follow the animated pose instead of the bind pose.
- **Editor integration** — Animator inspector with transport controls and timeline, `Import Animation…` in the hierarchy context menu and inspector, animation-only import through `Import Mesh…`, animator state copied on duplication, `Place on floor` blocked for skinned meshes.
- **Import structure** — skinned models create a root Animator entity with the model transform and identity-transform children, so AutoFit scaling and root rotation work without touching vertex data.

### Multithreaded Animation Evaluation

- **`Core/JobSystem`** — worker pool + `ParallelFor(count, grainSize, fn)` with atomic chunk claiming and a generation-based barrier. The main thread works alongside the workers. `Init` / `Shutdown` / `SetWorkerCount` with runtime restart between frames.
- **Parallel phase 1** — animators are collected into a pointer array on the main thread; workers only touch their own components, read-only asset libraries and a `thread_local` scratch buffer. No EnTT structural changes and no GL calls outside the main thread.
- **Dirty-skip** — `LastEvalTime` / `LastEvalClip` / `LastEvalSkeleton` comparison skips re-evaluation for paused or static poses.
- **Stats panel slider** — `Anim Workers` (0 … logical cores), applied on `IsItemDeactivatedAfterEdit` so dragging doesn't thrash thread creation.
- **Measured impact** — 150 animated skeletons dropped below 60 FPS single-threaded; with workers enabled the pose evaluation cost scales down near-linearly with cores.

### Shadows — CSM / Spot / Point

- `LightingSettings` (`lighting.bxdata`, v2): enabled toggle, cascade count (1–4), global resolution (512–4096), max distance, split lambda, depth bias, normal bias, softness, fade-out distance, **global ambient color + intensity**. Settings → Lighting Settings; auto-saves on change. Legacy `shadows.bxdata` is migrated on first load.
- **Directional CSM** — practical split scheme with texel snapping, PCF soft shadows via `sampler2DArray`, slope-scaled depth bias + normal offset bias.
- **Spot shadows** — up to 4 casters, per-light layer in a `GL_TEXTURE_2D_ARRAY`, PCF soft.
- **Point shadows** — up to 2 casters, per-light cubemap in a `GL_TEXTURE_CUBE_MAP_ARRAY`, 4-tap PCF.
- `LightComponent`: `ShadowMode` (None/Hard/Soft), `ShadowResolutionMode`, `ShadowResolution`, `ShadowStrength`, `BiasMultiplier`.
- Shadow depth shaders are hot-reloadable and **skin-aware**.

### SSAO

- Half-resolution pass with 4–32 hemisphere samples, two-pass separable bilateral blur (H → V).
- Depth-aware bilinear upsample in `lighting.frag` — no halo around silhouettes.
- Multiplies ambient only (not direct lighting, not emissive).
- Configurable: `Enabled`, `Radius`, `Intensity`, `Bias`, `Power`, `Samples`.

### Volumetric Fog / God Rays

- Half-res raymarch through the CSM shadow map with height mask and Henyey-Greenstein phase.
- Animated 2-octave 3D value-noise FBM per step — drifting smoke inside the shafts.
- N-iteration separable gaussian blur, additive composite into HDR before TAA.
- Auto-picks the first shadowed Directional as the sun; uses non-jittered projection so fog doesn't flicker under TAA.

### Materials — Blend Modes and Shader Types

- `MaterialShaderType`: `Lit`, `Simple Lit`, `Unlit`.
- `MaterialBlendMode`: `Opaque`, `Alpha Test` (cutoff slider), `Transparent` (sorted back-to-front forward pass, depth-tested against opaque, no depth write).
- Alpha multiplier and cutoff packed into free `MaterialGPU` slots — layout preserved at 128 bytes.
- All persisted to `.bxmat`.

### Reflection Probes

- `ReflectionProbeComponent`: `BoxExtents`, `Realtime`, `BoxProjection`, `ReflectSkybox`, `Resolution`, `ProbeIndex` (transient), `NeedsBake` (transient).
- `ReflectionProbeLibrary`: cube array (up to 4 probes), `RecreateArray` preserves baked layers via `glCopyImageSubData` / `glBlitFramebuffer`.
- Bake renders 6 faces via `forward.frag` (PBR + IBL, backface culling on), optional skybox background.
- Sampled with `textureLod(probeCubeArray, reflDir, roughness * 4)` and parallax-corrected box projection.
- Persistence (`.bxbake`): magic `BXPB`, `RGBA/HALF_FLOAT` payload; auto-load on scene start when count/resolution match, auto-save on shutdown.

### Model Import — Assimp

- Formats: `.obj`, `.fbx`, `.gltf`, `.glb`, `.dae`, `.3ds`, `.stl`, `.ply`, `.blend`, `.x`.
- Post-processing: triangulation, smooth normals, tangent space, vertex welding, sort-by-primitive-type, **limit bone weights**.
- Per-mesh materials with albedo, metallic, roughness, AO, emissive and texture paths auto-resolved relative to the model file.
- Skeletons, bone weights and animation clips extracted in the same pass.
- Imported meshes cached as `.bxmesh` v2 in `resources/imported/`, referenced via `MeshComponent::SourcePath`.

### Hierarchy, Gizmos, Entity Flags

- File menu (Save/Load), Settings menu (Lighting Settings), `+ New` popup, Undo/Redo buttons.
- Light gizmos (point/spot/directional) and probe boxes, toggleable from the viewport toolbar.
- `EntityFlags`: `Enabled` (Inspector header) and `Static` (reserved for baked lighting/culling).
- `PropertyInfo::SetVisibleWhen(predicate)` for context-dependent inspector fields.

---

## 🐛 Recent Fixes

### Animation & Import

- **Animation-only FBX rejected** — assimp sets `AI_SCENE_FLAGS_INCOMPLETE` for scenes without meshes, and the importer treated that as a hard failure (with an *empty* assimp error string). Incomplete scenes are now accepted when animations are present.
- **Assets registered under an empty name** — `Add(asset.Name, std::move(asset))` moved the string before the const-reference parameter was read, so skeletons/clips loaded from disk landed under `""` and animators couldn't resolve them after a restart. The name is now captured before the move.
- **Recenter broke the bind pose** — shifting vertices at import made bones snap them back during animation. `Place on floor` is now disabled for skinned meshes; scaling goes through the root transform only.
- **Outline and wireframe drew the bind pose** over animated characters — both shaders now sample the instance and bone SSBOs.
- **Wireframe read stale instances** — `ForwardTransparentPass` overwrites the instance SSBO with transparent-only data, so the overlay (drawn afterwards) indexed the wrong instances. Opaque instances are re-uploaded before the overlay when transparent objects exist.
- **EnTT `size_hint()` on a single-component view** — constrained out for `basic_storage_view`; replaced with `registry.storage<T>().size()`.

### Graphics pipeline

- TAA reprojection Y-flip mismatch with Motion Blur.
- GPU frustum culling rewritten to work per instance-group (one draw per surviving group) instead of per instance.
- GPU culling `atomicAdd` before bounds check.
- `DrawState` SSBO extended to 4 uints for `visibleInstanceCount`.
- Post-process `Enabled` toggle didn't disable tonemapping.
- FXAA mutated the LDR FBO filter — now set once in `EnsurePostTargets`.
- Outline rewritten from vertex inflation to screen-space dilate (stable pixel thickness), with `glPolygonOffset(-1, -1)` against coplanar geometry and compositing in both the sky and lit branches.
- Spot light inner/outer cutoff defaults were swapped (inverted cone).
- `geometry.frag` unlit branch wrote `vec3` to `g_Position` — now `vec4(worldPos, probeIdx)` for all shader types.
- `RenderOutlinePass` leaked `glClearColor` and used unresolved viewport size.

### Shadows

- `CollectLights` hardcoded fallback sun removed — ambient-only when no lights exist.
- Shadow map/cubemap FBO and texture leaks on recreate.

### Editor

- Font loading latent double-free (`AddFontFromMemoryTTF` owns the buffer).
- imgui-notify on MSVC `/Zc:strictStrings`.
- Toasts rendered below docked panels — `BringWindowToDisplayFront`.
- `PropertyWidgets::Draw` ignored `VisibleWhen`, duplicating hidden fields in the Inspector.
- `LightingPass` set reflection-probe uniforms after `Unbind` (silent no-ops).
- `DeferredRenderer.h` class body spilled past the closing brace.
- `main.cpp` ordering issues: probe rebuild before `registry`, bake loop before `skyboxParams`, duplicate `viewport`, probe save after `Clear()`.
- `DuplicateSingle` lost `MeshComponent::SourcePath`.

### Serialization

- `MeshCache` namespace mismatch (`Binax::Serialization` → `Binax`).
- `MaterialSerializer` didn't persist shader type / blend mode.
- `DeserializeFromString` had no rollback — now snapshots to JSON before destroying entities and restores on failure, with a thread-local recursion guard.

### Misc

- `frustum_cull.comp` OOB read on `MeshId` — added `u_MeshCount` and a per-workgroup early-out.
- Spot shadow `LightSpaceMatrix` shared across cascades — now indexed per spot slot.
- `ShadowMode` / `ShadowStrength` / `BiasMultiplier` not uploaded to shaders.

---

## ⚠️ Known Limitations

Animation is functional and fast, but deliberately scoped. Current constraints:

- **256 bones per mesh** (u8 vertex indices) and **4 influences per vertex**. Meshes exceeding the bone limit drop the extra weights with a console warning. Skeletons themselves have no size limit.
- **One clip per animator** — no cross-fade, blending or state machine yet.
- **No retargeting** — animations from a separate file require matching node names. A character round-tripped through Blender may rename bones; the importer logs the match ratio so mismatches are obvious.
- **Skinned normals** use the `mat3(skin)` approximation, correct under uniform scale only.
- **Motion blur / TAA on skinned meshes** use the current palette with `PrevModel` — very fast limb motion can ghost slightly (a previous-frame palette is planned).
- **Skinned instances bypass GPU frustum culling** — animated bounds aren't computed yet, so they're conservatively treated as always visible.
- **Mesh cache v2 is forward-only** — older engine builds can't read `.bxmesh` files written with a skin block. Scene format (v4) is unchanged and backward compatible.

---

## 🚧 Roadmap / In Development

### 🎬 Animation (upcoming)

- **Cross-fade and blending** — two-clip blend, then blend trees and an animation state machine.
- **Root motion** — extract and apply root translation/rotation from clips.
- **IK** — foot placement on uneven ground, look-at constraints.
- **Retargeting** — map clips between rigs with different node names/proportions.
- **Update-rate LOD** — evaluate distant skeletons at 10–15 Hz with interpolation.
- **Previous-frame palette** — correct motion blur and TAA on fast-moving limbs.
- **Animated bounds** — per-instance skinned AABBs so GPU frustum culling can reject off-screen characters.
- **Crowd scaling** — parallel palette staging + persistent-mapped SSBO for 1000+ characters.

### 🎮 Gameplay / runtime

- **Play / Pause / Stop mode** — clone the registry into a runtime world, play, restore on Stop.
- **Input actions** — abstract "Jump" / "Fire" from raw `GLFW_KEY_*`.
- **Physics** — Jolt Physics: `RigidBody`, `Collider`, `CharacterController`, ECS ↔ physics sync.
- **Audio** — miniaudio: `AudioSource` (2D/3D) and `AudioListener`.
- **Scripting** — Lua (sol2): `ScriptComponent` with `OnCreate` / `OnUpdate` / `OnDestroy`, hot-reload.

### 🌍 IBL and image-based lighting

- Prefiltered environment maps (diffuse irradiance + specular prefilter).
- BRDF LUT for PBR lighting.
- Integration with the scene skybox.

### 🌫️ Additional rendering

- Particle system — GPU-driven emitters, sprites and mesh particles.
- SSR — screen-space reflections.
- Procedural sky — Preetham / Hosek-Wilkie with time-of-day.
- Contact shadows, decals.
- Volumetric fog: radial blur from the sun for more cinematic god rays.

### Rendering pipeline

- Per-instance GPU culling via stream compaction — fully GPU-driven MDI.
- Clustered forward lighting (or Light BVH) for `> 32` lights.
- Potential Vulkan backend.

### Editor

- Marquee selection, hover-preview, group transform gizmo.
- Camera bookmarks (`Ctrl+1..9` / `Alt+1..9`).
- Prefab system — save a subtree (including animator + clips) as a reusable asset.
- Content browser with thumbnails for materials, textures, shaders, meshes, skeletons and clips.
- Animation curve editor and clip preview thumbnails.
- Per-instance probe resolution, probe blending near boundaries, OBB probes.
- Undo/Redo deltas instead of full-scene snapshots for very large scenes.
- Material graphs — node-based authoring.

### Other

- Cross-platform builds (Windows / Linux).

---

## 🚀 Building

### Requirements

- **Compiler:** MSVC 2022+ (toolset 14.44.35207 or newer), Clang 15+, or GCC 12+ with C++20 support.
- **GPU:** OpenGL 4.6 with:
  - `GL_ARB_bindless_texture`
  - `GL_ARB_shader_draw_parameters`
  - `GL_ARB_shader_storage_buffer_object` (core)
  - `GL_ARB_compute_shader` (core)
- **CMake:** 3.20+

### Instructions

```bash
git clone https://github.com/atomizr/BinaxEngine.git
cd BinaxEngine
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
./build/bin/BinaxEngine
```

> On Linux, link with `-pthread` (or CMake `Threads::Threads`) — the `JobSystem` uses `std::thread`. MSVC requires no extra flags.

---

## 📂 Project Structure

```
BinaxEngine/
├── src/
│   ├── Core/            # Window, Input, Timer, JobSystem (worker pool + ParallelFor)
│   ├── ECS/
│   │   ├── Components/  # Transform, WorldTransform, PrevTransform, Mesh, Material,
│   │   │                # Light, Camera, ReflectionProbe, Animator, SkinnedBoneOffset,
│   │   │                # EntityFlags, Skybox, PostProcess, Parent, Name, SystemEntityTag
│   │   └── Systems/     # RenderSystem, TransformSystem, AnimationSystem
│   ├── Editor/          # EditorUI, Viewport, EditorCamera, gizmos, TextEditor,
│   │                    # ShaderEditor, Console, PropertyWidgets
│   ├── Reflect/         # Component reflection + registry
│   ├── Renderer/        # DeferredRenderer, GBuffer, Framebuffer, Shader,
│   │                    # MeshLibrary, MeshImporter, MaterialLibrary, AssetRegistry,
│   │                    # Skeleton, AnimationClip, BonePaletteBuffer, InstanceBuffer,
│   │                    # ShadowMap, ShadowCubemap, ReflectionProbeLibrary,
│   │                    # LightingSettings, Texture, Cubemap, ImAnim
│   ├── Serialization/   # Scene / Material / PostProcess / MeshCache / Property serializers
│   ├── Utils/           # Log, LogSink, Paths, FileIO, Frustum, AssetPaths
│   └── main.cpp
├── resources/
│   ├── fonts/           # Editor font + Font Awesome
│   ├── icons/           # UI icons
│   ├── imported/        # .bxmesh v2 binary caches
│   ├── materials/       # .bxmat material assets
│   ├── skeletons/       # .bxskel skeleton assets
│   ├── animations/      # .bxanim animation clips
│   ├── reflection_bakes.bxbake
│   ├── lighting.bxdata          # ambient + CSM/spot/point shadow settings
│   └── postprocessing.bxdata    # post-process + SSAO + volumetric fog
├── shaders/             # GLSL (editable via the built-in Shader Editor)
├── assets/              # User assets (models, textures, animations)
└── CMakeLists.txt
```

---

## 🎮 Editor Controls

| Action | Key |
|---|---|
| Move camera | RMB + WASD / QE |
| Speed up camera | Shift |
| Translate object (gizmo) | W |
| Rotate object | E |
| Scale object | R |
| Toggle World/Local | X |
| Focus on selection | F |
| Duplicate | Ctrl + D |
| Delete | Delete |
| Save scene | Ctrl + S |
| Load scene | Ctrl + O |
| Search in hierarchy | Ctrl + F |
| Undo | Ctrl + Z |
| Redo | Ctrl + Y / Ctrl + Shift + Z |
| Multi-select (toggle) | Shift + LMB (viewport or hierarchy) |
| Toggle Base / Wireframe | Z |
| Toggle Light gizmos | `Lights` checkbox in the viewport toolbar |
| Open Shader Editor | F4 |
| Open Console | ` (grave) |
| Exit | Esc |

Animation playback is controlled from the **Animator** section of the Inspector (Play/Pause, Restart, Loop, clip dropdown, timeline scrubber). Additional animations are imported via right-click on the character root → **Import Animation…**.

---

## 📸 Screenshots

To be added as the project evolves. Stay tuned!

---

## 🤝 Contributing

The project is at an early stage, but suggestions and pull requests are welcome. If you find a bug or want to discuss a feature, feel free to open an [issue](https://github.com/atomizr/BinaxEngine/issues).

---

## 📄 License

This project is licensed under the MIT License. See the [LICENSE](https://github.com/atomizr/BinaxEngine/blob/main/LICENSE) file for details.

---

## 🙏 Acknowledgements

Huge thanks to the authors of the libraries and projects the engine is built upon:

- **EnTT** — for the elegant ECS architecture.
- **Dear ImGui** and **ImGuizmo** — for the powerful and flexible editor tooling.
- **ImAnim** — for the animation primitives that make the editor feel alive.
- **imgui-notify** — for lightweight, unobtrusive toast notifications.
- **Font Awesome** — for the icon set embedded in the editor.
- **ImGuiColorTextEdit** — for the `TextEditor` foundation used by the shader editor.
- **spdlog** — for the logging foundation and the custom sink pipeline.
- **Assimp** — for the robust, multi-format model and animation importer.
- **Mixamo** — for the test characters and animation clips used during development.
- **OpenGL community** — for shader techniques and GPU-driven rendering articles.
- **LearnOpenGL** and **The Book of Shaders** — for educational materials.

<p align="center">
<i>Made with ❤️ for graphics and game dev.</i>
</p>
