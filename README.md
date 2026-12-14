# Binax Engine

<p align="center">
<b>A custom game engine and editor built with C++20 / OpenGL 4.6</b><br>
Deferred rendering · PBR · CSM/Spot/Point shadows · SSAO · Volumetric Fog · Reflection probes · ECS · GPU-driven pipeline · Skeletal animation · Jolt physics · Ragdoll · Built-in scene editor
</p>

<p align="center">
<a href="https://github.com/atomizr/BinaxEngine/blob/main/LICENSE"><img alt="License" src="https://img.shields.io/badge/license-MIT-blue.svg"></a>
<img alt="Language" src="https://img.shields.io/badge/language-C%2B%2B20-orange.svg">
<img alt="OpenGL" src="https://img.shields.io/badge/OpenGL-4.6-5586a4.svg">
<img alt="Physics" src="https://img.shields.io/badge/physics-Jolt%205.5-9cf.svg">
<img alt="Status" src="https://img.shields.io/badge/status-work%20in%20progress-yellow.svg">
</p>

## 📖 About

**Binax Engine** is a game engine and scene editor written from scratch in C++20 on OpenGL 4.6 Core. It began as a hands-on platform for studying the internals of modern graphics engines — deferred rendering, PBR, GPU-driven draws, ECS — and is now growing a gameplay layer on top: skeletal animation, rigid-body physics and ragdolls.

The editor ships with a scene hierarchy, a reflection-driven inspector, gizmos, a material editor, an in-editor shader editor with live reload, an embedded console, object picking, multi-selection, undo/redo, reflection-probe baking with persistence, and JSON serialization.

> ⚠️ Under active development. APIs and file formats may change without backward compatibility.

---

## ✨ Current Features

### Graphics & Rendering

- **Deferred shading** with a 5-target G-Buffer (position + probe index, normal + unlit flag, albedo + AO, material params, velocity).
- **PBR lighting** — up to 32 lights: directional, point, spot. Cook-Torrance GGX + Smith + Schlick.
- **Shadows for every light type**
  - Directional — Cascaded Shadow Maps (1–4 cascades, practical split scheme, texel snapping, PCF).
  - Spot — up to 4 casters in a `GL_TEXTURE_2D_ARRAY`, PCF soft.
  - Point — up to 2 casters in a `GL_TEXTURE_CUBE_MAP_ARRAY`, 4-tap PCF around a tangent frame.
  - Global `lighting.bxdata`: resolution, cascade count, max distance, depth/normal bias, softness, fade-out.
- **SSAO** — half-res raymarch (4–32 hemisphere samples), depth-aware bilinear upsample, two-pass separable bilateral blur.
- **Volumetric fog / god rays** — half-res raymarch through the CSM with height mask and Henyey-Greenstein phase; animated 3D value-noise FBM for drifting smoke; separable blur + additive composite before TAA.
- **Reflection probes** — box zones, parallax-corrected box projection, bake into a cubemap array (up to 4 probes, 128–1024 px), optional skybox in the bake, binary persistence to `.bxbake`.
- **Materials** — shader types `Lit` / `Simple Lit` / `Unlit`; blend modes `Opaque` / `Alpha Test` / `Transparent` (sorted forward pass); bindless textures (`GL_ARB_bindless_texture`).
- **GPU-driven pipeline** — compute-shader frustum culling per instance-group, `glMultiDrawElementsIndirectCount`, SSBOs for instances / materials / meshes / bone palettes / draw templates.
- **Post-processing** — ACES / Reinhard / Filmic / AgX / Linear tonemapping, TAA (Halton jitter + YCoCg neighbourhood clip), FXAA, bloom (13-tap downsample + tent upsample), motion blur with depth rejection, vignette, film grain, chromatic aberration, lens distortion, distance fog, full colour grading (lift/gamma/gain).
- **Selection outline** — screen-space dilate sharing G-Buffer depth for correct occlusion.
- **Wireframe overlay** — editor-only debug view with adjustable colour and opacity.
- **Skybox** — cubemap with rotation and brightness.

### Skeletal Animation

- **Skinned import via Assimp** — up to 4 influences per vertex, weights packed as normalized `u8`, per-mesh bone remap, bind-palette generation.
- **GPU skinning** in `geometry.vert`, `forward.vert`, `shadow_depth*.vert`, `outline.vert`, `wireframe.vert` — bone palettes streamed through a shared SSBO.
- **Assets** — `SkeletonAsset` (`.bxskel`) and `AnimationClip` (`.bxanim`) as JSON, with node hierarchy, default TRS, bone offsets and global inverse.
- **Multithreaded posing** — animator evaluation runs on the engine `JobSystem` (`ParallelFor` with adaptive grain size); worker count is adjustable live from the Stats panel.
- **Animator inspector** — clip picker, play/pause/restart, loop toggle, timeline scrubbing, skeleton bone count, "Import Animation…" onto an existing rig (with channel-match diagnostics for mismatched rigs).
- **Evaluation cache** — palettes are only re-evaluated when time / clip / skeleton actually change.

### Physics — Jolt Physics 5.5.0

- **`RigidbodyComponent`** — Static / Kinematic / Dynamic, mass, linear & angular damping, gravity toggle, per-axis position and rotation locks (mapped to Jolt `EAllowedDOFs`).
- **Colliders** — `BoxColliderComponent`, `SphereColliderComponent`, `CapsuleColliderComponent`, each with local offset, trigger flag, friction and restitution. Offset is baked into a `RotatedTranslatedShape`; entity scale is baked into the shape.
- **Collider-only entities act as static bodies** — a Rigidbody is optional.
- **Fixed 60 Hz timestep** with an accumulator and up to 4 substeps per frame; frame delta clamped to 100 ms.
- **Multithreaded** — `JobSystemThreadPool` with `max(1, hardware_concurrency() - 1)` worker threads; the calling thread also executes jobs, so a 2C/4T CPU saturates all four logical cores. Deterministic regardless of thread count.
- **Signature-based body sync** — a hash of Transform scale + rigidbody + collider fields drives automatic body recreation when you edit a shape in the Inspector; external transform edits are detected and pushed into the simulation.
- **Kinematic bodies** are driven with `MoveKinematic` each substep, so they push dynamic bodies correctly.
- **Play / Stop (F5)** — snapshots transforms on Play, restores them on Stop, and invalidates motion-blur history so there is no ghosting.
- **Editor integration** — collider wireframe gizmos (triggers drawn dimmed), Play/Stop button, live velocity + awake/sleeping readout in the Inspector, body count and step time in Stats.
- Built for a **pure SSE2 target** (no AVX/FMA), so it runs on older CPUs.

### Ragdoll

- **`RagdollComponent`** on any entity with an Animator — automatic bone selection by anatomical name priority (hips → spine → legs → neck/head → arms → feet/hands), with an exclusion list for fingers, toes, twist/IK/helper bones, plus an optional substring **Bone Filter** and a **Max Bodies** cap.
- **Capsule bodies built in world space** from the live animated pose — fully root-scale aware (works with centimetre-exported models squeezed by a `0.017` transform scale).
- **Anatomical joints**
  - Knees and elbows → `HingeConstraint`. The hinge axis is derived from the actual bend direction in the build pose (`cross(parentDir, childDir)`), with a character-forward fallback for perfectly straight limbs. Limits are computed from the current bend angle, giving ~140° of flexion and almost no hyperextension.
  - Spine, neck, head, shoulders, hips, hands, feet → `SwingTwistConstraint` with per-joint cone and twist limits.
  - Per-joint friction torque to damp high-frequency flopping.
- **Volume-proportional masses** with clamped ratios (3 %–35 % of total mass) — avoids the inertia mismatch that makes naive ragdolls jitter.
- **Self-collision filtering** via a per-ragdoll `GroupFilterTable`: pairs within two steps of the bone tree and pairs that already overlap in the build pose are disabled; everything else collides, so limbs cannot pass through the torso.
- **Phase machine** — `Kinematic` (bodies follow animation) → `BlendingIn` → `Dynamic` → `GettingUp` (bodies interpolate back into the animated pose) → `Kinematic`.
- **Correct skinning** — the whole node hierarchy is rebuilt in one pass, so bones without bodies (fingers, twist bones, props) follow their physical parents instead of freezing in place.
- **Inspector controls** — Activate Ragdoll / Get Up, Rebuild, live body count, physics weight and phase.

### Architecture

- **ECS** on [EnTT](https://github.com/skypjack/entt) — `Transform`, `WorldTransform`, `PrevTransform`, `ParentComponent`, `NameComponent`, `EntityFlags`, `MeshComponent`, `MaterialComponent`, `LightComponent`, `CameraComponent`, `SkyboxComponent`, `PostProcessComponent`, `ReflectionProbeComponent`, `AnimatorComponent`, `SkinnedBoneOffset`, `RigidbodyComponent`, `Box/Sphere/CapsuleColliderComponent`, `RagdollComponent`.
- **Systems** — `TransformSystem` (cached world matrices, cycle protection), `RenderSystem` (frame data, light collection, GPU picking), `AnimationSystem` (parallel posing + palette upload), `PhysicsWorld`, `RagdollSystem`.
- **Custom reflection** (`BINAX_REFLECT`) with per-field ranges, speeds, enum tables, asset types, read-only/transient flags and `VisibleWhen` predicates — drives both the Inspector and serialization automatically.
- **JobSystem** — worker pool with `ParallelFor(count, grainSize, fn)`, live worker-count control.
- **Serialization** — scene `.bxlvl` (v4), materials `.bxmat`, post-processing and lighting `.bxdata`, skeletons `.bxskel`, animations `.bxanim`; binary caches `.bxmesh` (v2, with skin data) and `.bxbake`.
- **Undo/Redo** — full-scene JSON snapshots, 30-state history with branch pruning.

### Editor

- Modern dark theme with a white accent, OKLAB colour interpolation, animated UI via [ImAnim](https://github.com/SoufianeKHIAT/im_anim).
- Hierarchy with drag-and-drop reparenting, search, multi-select, per-object enable/disable, context menus (duplicate / delete / unparent / import animation).
- Reflection-driven Inspector with custom sections for Material, Reflection Probe, Animator, Rigidbody, Colliders and Ragdoll.
- Viewport gizmos ([ImGuizmo](https://github.com/CedricGuillemet/ImGuizmo)) — translate / rotate / scale, world/local toggle, grid snapping.
- Debug gizmos — lights (point range circles, spot cones, directional arrows), reflection probe boxes, collider wireframes.
- Object picking by reading the G-Buffer position (no CPU raycasts).
- Material editor, in-editor shader editor (**F4**) with syntax highlighting and hot reload, embedded console (**`~`**) backed by an 8192-entry ring-buffer spdlog sink.
- Import dialog — bounds preview, auto-fit / original / custom scale, floor recentering, UV and normal flip fix-ups, skinned-model detection.
- Stats overlay — FPS graph, frame budget bar, draw calls, vertices, triangles, visible/culled instances, TAA/PostFX state, physics bodies and step time, animation worker slider.
- Toast notifications ([imgui-notify](https://github.com/patrickcjk/imgui-notify) + Font Awesome 5).

---

## 🛠️ Tech Stack

| Category | Technology |
| --- | --- |
| Language | C++20 (MSVC 19.44+, `/GR-` — no RTTI) |
| Graphics | OpenGL 4.6 Core |
| Physics | [Jolt Physics 5.5.0](https://github.com/jrouwe/JoltPhysics) (shared lib, SSE2) |
| Windowing / Input | [GLFW](https://www.glfw.org/) |
| OpenGL Loader | [GLAD](https://github.com/Dav1dde/glad) |
| Math | [glm](https://github.com/g-truc/glm) |
| ECS | [EnTT](https://github.com/skypjack/entt) |
| Editor UI | [Dear ImGui](https://github.com/ocornut/imgui) + [ImGuizmo](https://github.com/CedricGuillemet/ImGuizmo) |
| UI Animation | [ImAnim](https://github.com/SoufianeKHIAT/im_anim) |
| Toasts | [imgui-notify](https://github.com/patrickcjk/imgui-notify) |
| Icons | Font Awesome 5 (embedded `fa_solid_900`) |
| Code Editor | Custom `TextEditor` (based on [ImGuiColorTextEdit](https://github.com/BalazsJako/ImGuiColorTextEdit)) |
| Logging | [spdlog](https://github.com/gabime/spdlog) + custom ring-buffer sink |
| Image Loading | [stb_image](https://github.com/nothings/stb) |
| Model / Animation Import | [Assimp](https://github.com/assimp/assimp) (static, `assimp-vc143-mt`) |
| JSON | [nlohmann/json](https://github.com/nlohmann/json) |
| Threading | Custom `JobSystem` + Jolt `JobSystemThreadPool` |
| Build System | CMake 3.20+ |

---

## 🆕 Recently Added

### Jolt Physics integration
`PhysicsWorld` singleton with a pImpl Jolt core, `PhysicsShapeFactory` (box / sphere / capsule + offset wrap), two broad-phase layers (`NON_MOVING` / `MOVING`), fixed-step accumulator, signature-driven body lifecycle, kinematic driving, Play/Stop with transform restore, and multithreaded job execution.

### Skeletal animation pipeline
Assimp skin extraction with weight normalization, `.bxskel` / `.bxanim` asset libraries, `BonePaletteBuffer` SSBO, GPU skinning across every vertex shader that draws geometry, parallel animator evaluation, and a full Animator inspector with timeline scrubbing.

### Ragdoll system
Automatic bone selection, world-space capsule fitting, hinge/swing-twist anatomical joints, volume-based mass distribution, `GroupFilterTable` self-collision, four-phase blend machine and single-pass hierarchy reconstruction that keeps non-simulated bones attached to their physical parents.

### Engine JobSystem
Worker pool with adaptive grain sizing, live worker-count control from the Stats panel, used for skeletal posing.

---

## 🐛 Recent Fixes

**Physics / Ragdoll**
- Jolt 5.5 removed `PhysicsSystem::SetCollideKinematicVsNonDynamic` — the flag moved to per-body `BodyCreationSettings::mCollideKinematicVsNonDynamic`.
- Missing `RigidbodyComponent` / `PhysicsWorld` includes in `EditorUI.cpp` caused a cascade of C2653/C2065 errors.
- `JPH::GroupID` / `JPH::SubGroupID` are not namespace-scope names in Jolt 5.5 — pass plain integers to `CollisionGroup`.
- Ragdoll "spaghetti" stretching: bones without bodies kept their original animated world matrices while the simulated bones fell to the floor. The hierarchy is now rebuilt in one parent-before-child pass.
- Ragdoll joint explosion: ball-only constraints with no limits and no self-collision filtering collapsed the body into a pile. Replaced with hinge/swing-twist limits and a group filter.
- `glm::quat_cast` on a scaled matrix in the kinematic drive path — replaced with a proper rigid decomposition.

**Animation**
- `AnimationSystem::Update` was never called from the main loop — skeletal posing and palette upload never ran.
- Extracting `UploadPalettes` out of `Update` left `skelLib` out of scope (C2065 ×4).

**Graphics pipeline**
- TAA reprojection Y-flip mismatch with motion blur.
- GPU frustum culling rewritten to work per instance-group instead of per instance.
- `atomicAdd` before the bounds check in the cull shader.
- Post-process `Enabled` toggle did not disable tonemapping.
- Outline rewritten from vertex inflation to screen-space dilate (fixes inflated silhouettes and z-fighting).
- `geometry.frag` unlit branch wrote `vec3` to `g_Position` instead of `vec4(worldPos, probeIdx)`.
- Spot light inner/outer cutoff defaults were swapped.
- NaN/Inf guards in TAA history and tonemap so a poisoned HDR value cannot persist.

**Shadows**
- Removed the hardcoded fallback sun — with no lights the scene is ambient-only.
- FBO/texture leaks on shadow-map recreation.
- Spot `LightSpaceMatrix` was shared across cascades.
- `ShadowMode` / `ShadowStrength` / `BiasMultiplier` were never uploaded to the shader.

**Editor**
- Latent double-free in font loading (`AddFontFromMemoryTTF` always owns the buffer).
- `PropertyWidgets::Draw` ignored `VisibleWhen`, duplicating the probe resolution widget.
- `LightingPass` set reflection-probe uniforms after `Unbind` (silent no-ops).
- Gizmo / reparent matrix decomposition failures now roll back instead of writing NaN transforms.
- `DuplicateSingle` lost `MeshComponent::SourcePath`, breaking cache reload for duplicated imports.

**Serialization**
- `MaterialSerializer` did not persist shader type / blend mode.
- `DeserializeFromString` had no rollback — it now snapshots and restores on failure.
- `MeshCache` moved to namespace `Binax`; single `MeshLibrary::Flush()` after scene load.

---

## ⚠️ Known Limitations

Honest list of what is wired up but not finished:

- **No contact/trigger events yet.** `IsTrigger` sets Jolt's `mIsSensor`, but there is no `ContactListener`, so gameplay cannot react to collisions.
- **Friction / Restitution** fields exist on colliders and are hashed into the body signature, but are not yet pushed into `BodyCreationSettings`.
- **No raycast / overlap / shape-cast API** exposed to gameplay.
- **Only two physics layers** (`NON_MOVING` / `MOVING`) — no user layers or collision matrix.
- **Only root entities get bodies** — child colliders are ignored, so there are no compound shapes yet.
- **No `CharacterController`** — characters are capsules with a Rigidbody, not a proper kinematic controller.
- **Skinned meshes bypass GPU frustum culling** (bind-pose AABBs would be wrong) — fine for a handful of characters, expensive for crowds.
- **Ragdoll has no hit reaction yet** — no impulse/explosion API, no powered/active mode, and Get Up returns the character to its original root position.
- **Scene format v4 hard-fails on version mismatch** — no migration path.
- **Undo snapshots the whole scene** on every edit — will not scale to large scenes.
- **`TransformSystem` rebuilds an `unordered_map` every frame** — allocation churn above ~1000 entities.
- **Editor-only runtime.** There is no standalone game executable, no gameplay scripting layer, no prefabs, no audio and no game UI yet.

---

## 🚧 Roadmap

### Phase 1 — Gameplay foundation
- **Runtime / Editor split** — `BinaxRuntime` static lib + `BinaxEditor` + `BinaxGame` targets, ImGui-free game loop.
- **Gameplay API** — `IGameModule` lifecycle hooks + a phased `SystemScheduler` (PrePhysics / FixedUpdate / PostPhysics / PreRender), native C++ systems.
- **`EntityRef` + reference serialization** — `PropertyKind::Entity` currently drops data; stable IDs and a post-load resolve pass unblock joints, targets and spawners.
- **Prefabs** (`.bxprefab`) with runtime instantiate/destroy and a deferred destruction queue.
- **Physics gameplay layer** — `ContactListener` events, raycast/overlap/shape-cast, user layers + collision matrix, `CharacterControllerComponent` on `JPH::CharacterVirtual`.
- **Input actions** (`.bxinput`) — abstract buttons and axes, keyboard/mouse/gamepad bindings.

### Phase 2 — Game feel
- **Audio** via miniaudio — `AudioSource` (2D/3D), `AudioListener`, mixer buses.
- **AnimatorController** — state machine, transitions, parameters, blend trees, cross-fade, root motion, layer masks.
- **Game camera** — virtual cameras, follow/look-at, damping, shake, camera brain.
- **Sprite / quad renderer + SDF text → game UI** — canvas, rect anchors, image, text, button.
- **Particle system** — CPU simulation with instancing, billboards, flipbooks.
- **Ragdoll v3** — impulse/explosion hit reaction, powered (PD-driven) mode, get-up in place, debug capsule gizmos.

### Phase 3 — Scale
- Asset GUID database (`.bxmeta`) + async loading.
- Packaging (`.bxpak`) + cook pipeline + standalone build.
- NavMesh (Recast/Detour) + `NavMeshAgentComponent`.
- Additive scenes / streaming.
- Save-game system with versioning.

### Phase 4 — Rendering & polish
- Prefiltered IBL (irradiance + specular) and a BRDF LUT.
- SSR, procedural sky, contact shadows, decals.
- Per-instance GPU culling via stream compaction; clustered lighting for >32 lights.
- LOD, Hi-Z occlusion culling, lightmaps, terrain.
- Radial-blur god rays; probe blending and OBB probes.
- Localization, gamepad rumble, crash reporting, profiler overlay.
- Potential Vulkan backend.

### Editor polish
Marquee selection, hover preview, group transform gizmo, camera bookmarks, content browser with thumbnails, material graphs, delta-based undo.

---

## 🚀 Building

### Requirements

- **Compiler:** MSVC 2022+ (toolset 14.44.35207 or newer), Clang 15+, or GCC 12+ with C++20.
  The project builds with **`/GR-` (RTTI disabled)** — no `dynamic_cast` or `typeid` anywhere.
- **GPU:** OpenGL 4.6 with
  `GL_ARB_bindless_texture`, `GL_ARB_shader_draw_parameters`, `GL_ARB_shader_storage_buffer_object`, `GL_ARB_compute_shader`.
- **CMake:** 3.20+
- **Third-party** (prebuilt, in `thirdparty/`): GLFW, GLAD, glm, EnTT, Dear ImGui + ImGuizmo, ImAnim, imgui-notify, spdlog, stb, nlohmann/json, Assimp (`assimp-vc143-mt.lib` + DLL), **Jolt Physics 5.5.0** (`Jolt.lib` + `Jolt.dll`).

Jolt is consumed as a shared library with `JPH_SHARED_LIBRARY`, `JPH_DEBUG_RENDERER`, `JPH_PROFILE_ENABLED`, `JPH_FLOATING_POINT_EXCEPTIONS_ENABLED`, `JPH_OBJECT_STREAM`, `JPH_OBJECT_LAYER_BITS=16`. The Release configuration targets **pure SSE2** (`/O2 /Oi /Ot /Oy /Gw /Gy /GS-`), so it runs on pre-AVX CPUs.

### Instructions

```bash
git clone https://github.com/atomizr/BinaxEngine.git
cd BinaxEngine
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
./build/bin/BinaxEngine
```

Assimp and Jolt DLLs, plus the `shaders/` directory, are copied next to the executable as post-build steps.

---

## 📂 Project Structure

```
BinaxEngine/
├── src/
│   ├── Core/            # Window, Input, Timer, JobSystem
│   ├── ECS/
│   │   ├── Components/  # Transform, WorldTransform, PrevTransform, Parent, Name,
│   │   │                # EntityFlags, Mesh, Material, Light, Camera, EditorCamera,
│   │   │                # Skybox, PostProcess, ReflectionProbe, Animator,
│   │   │                # SkinnedBoneOffset, Rigidbody, Box/Sphere/CapsuleCollider,
│   │   │                # Ragdoll, SystemEntityTag
│   │   └── Systems/     # TransformSystem, RenderSystem, AnimationSystem
│   ├── Physics/         # PhysicsWorld (Jolt), PhysicsShapeFactory, PhysicsLayers,
│   │                    # PhysicsConvert, RagdollSystem
│   ├── Editor/          # EditorUI, Viewport, EditorCamera, PropertyWidgets,
│   │                    # TextEditor, ShaderEditor, Console
│   ├── Reflect/         # Reflection, ComponentRegistry, EngineReflection
│   ├── Renderer/        # DeferredRenderer, GBuffer, Framebuffer, Shader,
│   │                    # Mesh/MeshLibrary/MeshImporter, MaterialLibrary,
│   │                    # InstanceBuffer, BonePaletteBuffer, Skeleton, AnimationClip,
│   │                    # Texture, Cubemap, AssetRegistry, ShadowMap, ShadowCubemap,
│   │                    # ReflectionProbeLibrary, LightingSettings, ImAnim
│   ├── Serialization/   # Scene, Property, Material, PostProcess, MeshCache
│   ├── Utils/           # Log, LogSink, Paths, FileIO, Frustum, AssetPaths
│   └── main.cpp
├── resources/
│   ├── fonts/           # Editor font + Font Awesome
│   ├── icons/           # UI icons
│   ├── imported/        # .bxmesh binary mesh caches
│   ├── materials/       # .bxmat files
│   ├── skeletons/       # .bxskel files
│   ├── animations/      # .bxanim clips
│   ├── reflection_bakes.bxbake
│   ├── lighting.bxdata
│   └── postprocessing.bxdata
├── shaders/             # GLSL, editable through the built-in Shader Editor
├── thirdparty/          # Prebuilt dependencies (incl. jolt/, assimp/)
├── assets/              # User content (models, textures)
└── CMakeLists.txt
```

---

## 🎮 Editor Controls

| Action | Key |
| --- | --- |
| Move camera | RMB + WASD / QE |
| Speed up camera | Shift |
| Translate object (gizmo) | W |
| Rotate object | E |
| Scale object | R |
| Toggle World / Local | X |
| Focus on selection | F |
| Duplicate | Ctrl + D |
| Delete | Delete |
| Search in hierarchy | Ctrl + F |
| Save scene | Ctrl + S |
| Load scene | Ctrl + O |
| Undo | Ctrl + Z |
| Redo | Ctrl + Y / Ctrl + Shift + Z |
| Multi-select (toggle) | Shift + LMB (viewport or hierarchy) |
| **Play / Stop physics** | **F5** |
| Toggle wireframe view | Z |
| Open Shader Editor | F4 |
| Open Console | ` (grave) |
| Exit | Esc |

Ragdoll controls live in the Inspector: **Activate Ragdoll / Get Up**, **Rebuild**, plus live body count, physics weight and phase.

---

## 📸 Screenshots

To be added as the project evolves. Stay tuned!

---

## 🤝 Contributing

The project is at an early stage, but suggestions and pull requests are welcome. If you find a bug or want to discuss a feature, feel free to open an [issue](https://github.com/atomizr/BinaxEngine/issues).

---

## 📄 License

Licensed under the MIT License. See [LICENSE](https://github.com/atomizr/BinaxEngine/blob/main/LICENSE).

---

## 🙏 Acknowledgements

- **Jorrit Rouwé** and contributors — [Jolt Physics](https://github.com/jrouwe/JoltPhysics), an outstanding multi-core rigid-body engine.
- **EnTT** — for the elegant ECS architecture.
- **Dear ImGui / ImGuizmo** — for the powerful and flexible editor tooling.
- **ImAnim** — for making the editor feel alive.
- **imgui-notify** — for lightweight toast notifications.
- **Font Awesome** — for the embedded icon set.
- **ImGuiColorTextEdit** — for the shader-editor foundation.
- **spdlog** — for the logging foundation.
- **Assimp** — for the robust multi-format model and animation importer.
- **LearnOpenGL** and **The Book of Shaders** — for educational material.

<p align="center">
<i>Made with ❤️ for graphics and game dev.</i>
</p>
