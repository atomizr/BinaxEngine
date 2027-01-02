# Binax Engine

<p align="center">
<b>A custom game engine and editor built with C++20 / OpenGL 4.6</b><br>
Deferred rendering · PBR · CSM/Spot/Point shadows · SSAO · Volumetric Fog · Reflection probes · ECS · GPU-driven pipeline · GPU particles · Mesh LODs · Skeletal animation · Jolt physics · Prefabs · Input Actions · Ragdoll · Lua scripting · Built-in scene editor
</p>

<p align="center">
 <a href="https://github.com/atomizr/BinaxEngine/blob/main/LICENSE"><img alt="License" src="https://img.shields.io/badge/license-MIT-blue.svg"></a>
 <img alt="Language" src="https://img.shields.io/badge/language-C%2B%2B20-orange.svg">
 <img alt="OpenGL" src="https://img.shields.io/badge/OpenGL-4.6-5586a4.svg">
 <img alt="Physics" src="https://img.shields.io/badge/physics-Jolt%205.5-9cf.svg">
 <img alt="Scripting" src="https://img.shields.io/badge/scripting-Lua%205.4-yellowgreen.svg">
 <img alt="Status" src="https://img.shields.io/badge/status-work%20in%20progress-yellow.svg">
</p>

## 📖 About

Binax Engine is a game engine and scene editor written from scratch in C++20 on OpenGL 4.6 Core. It began as a hands-on platform for studying the internals of modern graphics engines — deferred rendering, PBR, GPU-driven draws, ECS — and has grown into a full gameplay framework with skeletal animation, rigid-body physics, ragdolls, spatial audio and Lua scripting.

The editor ships with a scene hierarchy, reflection-driven inspector, gizmos, material editor, in-editor shader editor with live reload, embedded console, object picking, multi-selection, undo/redo, reflection-probe baking with persistence, and JSON serialization.

> ⚠️ **Under active development.** APIs and file formats may change without backward compatibility.

## ✨ Current Features

### Graphics & Rendering
- **Deferred shading** with a 5-target G-Buffer (position + probe index, normal + unlit flag, albedo + AO, material params, velocity).
- **PBR lighting** — up to 32 lights: directional, point, spot. Cook-Torrance GGX + Smith + Schlick.
- **Shadows for every light type**
  - Directional — Cascaded Shadow Maps (1–4 cascades, practical split scheme, texel snapping, PCF).
  - Spot — up to 4 casters in a `GL_TEXTURE_2D_ARRAY`, PCF soft.
  - Point — up to 2 casters in a `GL_TEXTURE_CUBE_MAP_ARRAY`, 4-tap PCF around a tangent frame.
  - Global `lighting.bxcfg`: resolution, cascade count, max distance, depth/normal bias, softness, fade-out, plus a 32-bit shadow layer mask (checkboxes in **Settings → Lighting Settings → Shadows**) that filters casters per physics layer in the CSM, spot and point shadow passes.
- **SSAO** — half-res raymarch (4–32 hemisphere samples), depth-aware bilinear upsample, two-pass separable bilateral blur.
- **SSR** — screen-space reflections on the opaque HDR buffer: view-space ray march against the depth buffer with binary hit refinement, roughness-dependent taps, fresnel weighting, screen-edge/ray-length fade, per-material opt-in through the sky-reflection flag. Tweak from the Post Processing inspector (`SSR`, max distance, thickness, intensity, steps, max roughness).
- **Contact shadows** — screen-space depth ray march along directional lights that adds near-field occlusion detail on top of the shadow maps (distance, thickness, steps, strength, dithered sampling).
- **Deferred decals** — `DecalComponent` box-projected decals blended into the G-buffer (albedo/opacity, tint, roughness/metallic override, optional normal map with strength, soft edge fade). Add from **+ New → Decal**; the Transform scale is the projection box size. Textures are bindless and hot-reload with the asset pipeline.
- **Volumetric fog / god rays** — half-res raymarch through the CSM with height mask and Henyey-Greenstein phase; animated 3D value-noise FBM for drifting smoke; separable blur + additive composite before TAA.
- **Reflection probes** — box zones, parallax-corrected box projection, bake into a cubemap array (up to 4 probes, 128–1024 px), optional skybox in the bake, binary persistence to `.bxbake`.
- **Materials** — shader types `Lit` / `Simple Lit` / `Unlit`; blend modes `Opaque` / `Alpha Test` / `Transparent` (sorted forward pass); per-material render side `Front` / `Back` / `Both` (front faces only by default; `Both` flips normals on back faces); bindless textures (`GL_ARB_bindless_texture`).
- **GPU-driven pipeline** — compute-shader frustum culling per instance-group, `glMultiDrawElementsIndirectCount`, SSBOs for instances / materials / meshes / bone palettes / draw templates.
- **GPU particles** — `ParticleSystemComponent` with compute emission, GPU simulation and culling, atomic visible-particle compaction and one indirect billboard draw. Settings live in shared SSBOs; optional bindless sprites, soft particles and horizontal plane collision. See **GPU Particles** below.
- **Post-processing** — ACES / Reinhard / Filmic / AgX / Linear tonemapping, TAA (Halton jitter + YCoCg neighbourhood clip), FXAA, bloom (13-tap downsample + tent upsample), motion blur with depth rejection, vignette, film grain, chromatic aberration, lens distortion, distance fog, full colour grading (lift/gamma/gain).
- **Selection outline** — orange screen-space dilate sharing G-Buffer depth for correct occlusion.
- **Wireframe overlay** — editor-only debug view with adjustable colour and opacity.
- **Skybox** — cubemap with rotation and brightness, or an analytic **procedural sky** (`SkyboxComponent.Mode`): zenith/horizon/ground gradient, HDR sun disc, sun glow/horizon haze, animated fbm clouds and colour controls. Works for background, ambient, reflection lookup and reflection-probe baking without any textures.

### Skeletal Animation
- Skinned import via Assimp — up to 4 influences per vertex, weights packed as normalized `u8`, per-mesh bone remap, bind-palette generation.
- GPU skinning in `geometry.vert`, `forward.vert`, `shadow_depth*.vert`, `outline.vert`, `wireframe.vert` — bone palettes streamed through a shared SSBO.
- Assets — `SkeletonAsset` (`.bxskel`) and `AnimationClip` (`.bxanim`) as JSON, with node hierarchy, default TRS, bone offsets and global inverse.
- Multithreaded posing — animator evaluation runs on the engine `JobSystem` (`ParallelFor` with adaptive grain size); worker count is adjustable live from the Stats panel.
- Animator inspector — clip picker, play/pause/restart, loop toggle, timeline scrubbing, skeleton bone count, "Import Animation…" onto an existing rig (with channel-match diagnostics for mismatched rigs).
- Evaluation cache — palettes are only re-evaluated when time / clip / skeleton actually change.

### AnimatorController
- **Asset + runtime** — `AnimatorController` (`.bxcontroller`, JSON v1) is stored by `AnimatorControllerLibrary` in `resources/controllers/` and selected by `AnimatorComponent.ControllerName`. `AnimatorRuntime` holds the per-entity parameter values, active state, cross-fade and root-motion deltas. When no controller is assigned the original single-clip Animator path still works unchanged.
- **Parameters** — Float / Int / Bool / Trigger with typed default values. Setters reject mismatched types. Triggers start cleared, can be set/reset from the Inspector or Lua, and are consumed only by the transition that actually fires.
- **State machine** — states hold a clip (or a blend tree), playback speed, loop flag and root-motion flag. Transitions are evaluated in authored order after the play-head advances; all conditions are ANDed, an optional normalised exit time can be required in addition, the first matching transition wins and at most one transition runs per frame (self-transitions restart the state). Exit-time crossing is detected across loop wraps. The first transition with no conditions/exit time fires immediately when its state is entered.
- **Conditions** — `If`, `If Not`, `Greater`, `Less`, `Equals`, `Not Equal` over the controller parameters; numeric thresholds are used for comparisons and equality.
- **Blend trees** — `Simple 1D` (linear between sorted thresholds), `Simple 2D` (inverse-distance weighting over child X/Y positions) and `Direct` (int parameter chooses a child). Children reference clips by name; all clips share the state's normalised timeline, so clips of different lengths stay in phase.
- **Cross-fade** — transitions carry a duration; outgoing and incoming poses are blended per skeleton node (positions/scales linear, rotations shortest-path weighted), the outgoing state keeps playing during the fade, and fading uses unscaled seconds. `PlayAnimatorState` can also start a cross-fade from code.
- **Root motion** — a state with `RootMotion` samples the skeleton node named by `RootMotionNode` (empty = node 0), takes the per-update translation delta and yaw rotation delta from the blended state root, and is wrap-safe for looping clips. `AnimationSystem` rotates the delta by the entity, applies it to the owning entity's local `Transform.Position`, and composes the yaw into `Transform.Rotation`. The delta is also available on `AnimatorRuntime::RootMotionDeltaPosition/Rotation`. It is applied only while the physics simulation runs; in edit mode the graph still evaluates and only Transform application is suppressed. Ragdoll snapshots use the controller pose when one is active.
- **Editor** — the Animator Inspector has a controller picker, live state/time and cross-fade readout, typed parameter controls, trigger buttons and a root-motion delta readout. **Animator Controller Editor…** edits parameters (including automatic reference renaming), states, clips, blend-tree children, transition destinations/durations/exit times/conditions, and **New Controller From Clips** seeds a controller from the entity's imported clips. **Save** validates the graph, writes `.bxcontroller`, refreshes the library and bumps the revision so live runtimes re-bind.
- **Lua** — `SetAnimatorController` / `GetAnimatorController`, `SetAnimatorFloat/Int/Bool/Trigger`, `ResetAnimatorTrigger`, `GetAnimatorFloat/Int/Bool/Trigger`, `PlayAnimatorState(name [, fade])`, `GetAnimatorState`, `GetAnimatorStateTime`, `IsAnimatorInTransition`, `GetAnimatorRootMotion`.
- **Headless test** — `BinaxEditor.exe --selftest-animator` covers validation, JSON round-trip, typed parameters, conditions/trigger consumption, cross-fade blending, exit-time transitions, 1D/2D/Direct blend trees, wrap-safe root motion (translation + yaw) and ECS Transform application.

### Camera Cinematics — `.bxcine`
- **Built-in recorder** — open **Window → Cinematics** (or press **F8**), press **F9**, fly the active view camera with RMB + WASD / QE, then press **F9** again. Every frame stores the complete pose: position, quaternion rotation, FOV, near plane and far plane. Playback is frame-rate independent and does not require a timeline editor or external animation tool.
- **Automatic camera driving** — **F10** plays/pauses/resumes the current take or the last recording; **Shift+F10** stops it. While a take plays, the engine drives the active view camera (Player Camera in Game mode, Editor Camera otherwise) and suppresses camera look input. When a non-looping take finishes, the final pose is kept and camera control returns. Child Player Cameras are handled in world space, and mouse look resumes from the final cinematic orientation.
- **Assets and safety** — takes are self-contained JSON v1 files in `Assets/Cinematics/*.bxcine`. The recorder's Stop action validates the clip, Save creates the directory when needed and writes atomically, and filenames are sanitized. `.bxcine` files are listed in the Asset Browser under **Cinematics**; double-clicking one opens the Cinematics panel. A recording must contain at least two timestamps to be playable.
- **Interpolation** — position, FOV and both clipping planes use linear interpolation; rotation uses quaternion slerp along the shortest arc. Outside the keyed range the first/last pose is held; looping wraps time at the take duration. Playback speed is clamped to 0.05x–20x.
- **Lua** — `Cinematics.Play(nameOrPath [, loop [, restart]])` returns whether the take started. The engine applies the pose automatically on every frame, so a cutscene script only needs to start it:
  ```lua
  function OnStart(self)
      Cinematics.Play("Intro")            -- Assets/Cinematics/Intro.bxcine
  end
  ```
  Other calls: `Stop`, `Pause`, `Resume`, `Seek(seconds)`, `SetSpeed/GetSpeed`, `SetLooping/IsLooping`, `IsPlaying/IsPaused/IsFinished/IsDriving`, `GetState`, `GetTime/GetDuration`, `GetTakeName/GetSourcePath`, `GetKeyCount`, `GetPose`, `Exists`, `List`. Lua can also record: `StartRecording()`, `StopRecording()`, `CancelRecording()`, `SaveRecording(name)`, `GetRecordingTime`, `GetRecordingKeyCount`, `IsRecording`, plus `Reset`. A Lua script runs while simulation/Play is active (F5); in Game mode the take drives the Player Camera.

### Physics — Jolt Physics 5.5.0
- `RigidbodyComponent` — Static / Kinematic / Dynamic, mass, linear & angular damping, gravity toggle, per-axis position and rotation locks (mapped to Jolt `EAllowedDOFs`).
- Colliders — `BoxColliderComponent`, `SphereColliderComponent`, `CapsuleColliderComponent`, each with local offset, trigger flag, friction and restitution. Offset is baked into a `RotatedTranslatedShape`; entity scale is baked into the shape.
- Collider-only entities act as static bodies — a Rigidbody is optional.
- Fixed 60 Hz timestep with an accumulator and up to 4 substeps per frame; frame delta clamped to 100 ms.
- Multithreaded — `JobSystemThreadPool` with `max(1, hardware_concurrency() - 1)` worker threads; the calling thread also executes jobs, so a 2C/4T CPU saturates all four logical cores. Deterministic regardless of thread count.
- Signature-based body sync — a hash of Transform scale + rigidbody + collider fields drives automatic body recreation when you edit a shape in the Inspector; external transform edits are detected and pushed into the simulation.
- Kinematic bodies are driven with `MoveKinematic` each substep, so they push dynamic bodies correctly.
- Play / Stop (F5) — snapshots transforms on Play, restores them on Stop, and invalidates motion-blur history so there is no ghosting.
- Editor integration — collider wireframe gizmos (triggers drawn dimmed), Play/Stop button, live velocity + awake/sleeping readout in the Inspector, body count and step time in Stats.
- Physics layers — 32 slots (0..31) stored in `resources/physics_layers.bxcfg`: built-in `Default`, `Static`, `Dynamic`, `Player`, `Trigger`, `Ragdoll`, `Projectile`, `IgnoreRaycast` (0..7) and renameable user layers 8..31, plus a symmetric 32×32 collision matrix. Edit them in **Settings → Physics Layers**. An entity's **Layer** combo is in the Inspector header and stored on `EntityFlags.Layer`; changing it recreates the Jolt body. Jolt uses the layer index as `ObjectLayer` while the broad phase stays a single compact layer.
- Built for a pure SSE2 target (no AVX/FMA), so it runs on older CPUs.

### Contact events and queries
- **Jolt `ContactListener`** — contact callbacks run on worker threads while bodies are locked. `PhysicsWorld` queues Added / Persisted / Removed events and delivers `PhysicsContactEvent` on the main thread after the step and its transform sync. Listeners: `AddContactListener` / `RemoveContactListener`; the single-callback shortcut is `SetContactCallback` / `ClearContactCallback`.
- **Lua collision and trigger hooks** — define `OnCollisionEnter`, `OnCollisionStay`, `OnCollisionExit`, `OnTriggerEnter`, `OnTriggerStay` or `OnTriggerExit` in a script. Each receives `(self, other, contact)` where `other` is the second `Entity` and `contact` contains `phase` (`"added"` / `"persisted"` / `"removed"`), `isTrigger`, `point`, `normal`, `penetrationDepth`, `entityA`, `entityB` and `other`. Events are sent to scripts on both bodies; a contact with either `IsTrigger` collider uses the Trigger hooks. Removed events reuse the last cached point/normal for that contact.
- **Sleep-safe exits** — Jolt removes contacts when an island goes to sleep. Those synthetic removals are filtered, so resting bodies do not receive `OnCollisionExit`; after waking, an unchanged contact can be reported as Enter again (there is no persistent contact state).
- **Lua raycast** — `Physics.Raycast(origin, direction [, maxDistance [, ignoreEntity [, ignoreTriggers [, layerMask]]]])`. Direction need not be normalized. Returns a table with `hit`, `point`, `normal`, `distance`, `entity` and `trigger`; `hit=false` and an invalid entity when nothing is hit. The default reach is 1000 units, trigger colliders are included unless `ignoreTriggers=true`, and `layerMask` defaults to `0xFFFFFFFF` (every layer). Build masks with `Physics.GetLayerMask("Player", "Trigger")` (names, indices or a table); `entity:GetLayer()` / `entity:GetLayerName()` expose the entity's layer. On the C++ side the same filters are available on `PhysicsWorld::Raycast`, and `PhysicsRayHit::IsTrigger` identifies sensor hits.

### Character Controller
- `CharacterControllerComponent` — kinematic capsule controller with ground snapping, step-up, slope walking and air control.
- Sweep-based collision against the Jolt world using raycasts at multiple heights and lateral offsets.
- Built-in WASD input mode (toggleable) or fully scriptable via Lua / C++ systems.
- Ground state tracking: grounded flag, ground normal, ground entity, ground distance.
- Teleport support with velocity reset and grounding invalidation.
- Inspector controls: radius, half-height, skin width, step offset, max slope, gravity, jump speed, move speed, sprint multiplier, acceleration, air control.

### Ragdoll
- `RagdollComponent` on any entity with an Animator — automatic bone selection by anatomical name priority (hips → spine → legs → neck/head → arms → feet/hands), with an exclusion list for fingers, toes, twist/IK/helper bones, plus an optional substring Bone Filter and a Max Bodies cap.
- Capsule bodies built in world space from the live animated pose — fully root-scale aware (works with centimetre-exported models squeezed by a `0.017` transform scale).
- Anatomical joints
  - Knees and elbows → `HingeConstraint`. The hinge axis is derived from the actual bend direction in the build pose (`cross(parentDir, childDir)`), with a character-forward fallback for perfectly straight limbs. Limits are computed from the current bend angle, giving ~140° of flexion and almost no hyperextension.
  - Spine, neck, head, shoulders, hips, hands, feet → `SwingTwistConstraint` with per-joint cone and twist limits.
- Per-joint friction torque to damp high-frequency flopping.
- Volume-proportional masses with clamped ratios (3 %–35 % of total mass) — avoids the inertia mismatch that makes naive ragdolls jitter.
- Self-collision filtering via a per-ragdoll `GroupFilterTable`: pairs within two steps of the bone tree and pairs that already overlap in the build pose are disabled; everything else collides, so limbs cannot pass through the torso.
- Phase machine — `Kinematic` (bodies follow animation) → `BlendingIn` → `Dynamic` → `GettingUp` (bodies interpolate back into the animated pose) → `Kinematic`.
- Hit reactions — `ApplyImpulseToBone` and `ApplyExplosion` with deferred impulse queue for safe application during the physics step.
- Correct skinning — the whole node hierarchy is rebuilt in one pass, so bones without bodies (fingers, twist bones, props) follow their physical parents instead of freezing in place.
- Inspector controls — Activate Ragdoll / Get Up, Rebuild, live body count, physics weight and phase, Test Hit and Explosion buttons.

### Audio — miniaudio
- `AudioEngine` singleton wrapping miniaudio with a custom VFS for UTF-8 path support.
- `AudioSourceComponent` — 2D/3D spatial modes, per-source volume/pitch/loop/bus, min/max distance, rolloff, Doppler factor.
- Bus routing — Master, Music, SFX, Ambience, UI groups with independent volume control.
- `AudioReverbZoneComponent` — axis-aligned box zones with smooth fade-out, priority-based overlap resolution, and preset library (`audioreverbzone_*.bxcfg`).
- Reverb DSP — custom Schroeder-style comb + allpass network with pre-delay, HF damping, diffusion and density controls; per-source wet/dry mixing driven by zone solver.
- 8 built-in presets: Off, Room, Corridor, Hall, Cave, SewerPipe, Bunker, Underwater.
- Editor integration — audio range gizmos (min/max distance spheres), reverb zone wireframes (inner + fade shell), Test Tone button, live playback status and cursor readout in the Inspector.
- Listener update every frame from the active camera with velocity estimation for Doppler.

### Prefabs — `.bxp`
- **Versioned JSON asset (v1)** — `format`, `version`, `name`, `root` plus an `entities[]` array. Every entity has a stable file-local `id`, a `parent` id and the same reflected `components` payload as a level entity.
- **Authoring** — Hierarchy context menu → **Save as Prefab...** captures the selected object and all serializable descendants into `resources/prefabs/<name>.bxp`. The source hierarchy immediately becomes an instance of the new asset.
- **Placing instances** — `.bxp` has its own Asset Browser category and icon. Double-click to spawn in front of the camera or drag into the viewport to spawn at the surface point. Each spawn is a deep ECS copy with unique runtime entities.
- **Runtime C++ API** — `PrefabSystem::Instantiate(registry, path, position, rotation, scale, parent, &error)` returns the root entity (`entt::null` on failure); `PrefabSystem::Destroy(registry, entity)` removes the instance and all its runtime-attached children. Helpers: `GetRoot`, `GetInstanceEntities`, `GetInstanceId`.
- **Scene persistence** — every instance entity stores `{ path, instanceId, prefabEntityId }` in scene JSON. Scene load and Undo/Redo restore the exact component state, hierarchy and prefab links; loading a scene does not require the asset to be present.
- **Inspector** — a prefab banner shows the source asset, instance id and local entity id, with **Select Root** and **Detach** actions.
- **Lua API** — `Prefab.Instantiate(path [, position [, rotation]])` returns an `Entity`; `Prefab.Destroy(entity)` removes the whole instance (and invalidates the handle).
- **Validation** — malformed JSON, unsupported versions, duplicate ids, missing roots, invalid parents, disconnected entities and cycles are rejected before any registry mutation. Instantiation is exception-safe and rolls back partial creation.
- **Snapshot model** — instance edits (transform, components, hierarchy) are stored in the scene as overrides. Re-saving the asset does **not** retroactively change existing instances; newly instantiated copies use the latest file. Nested prefabs are flattened on save.
- **Headless smoke test** — `BinaxEditor.exe --selftest-prefabs` covers save/load, validation, spawn, scene round-trip, destroy and error paths.

### GPU Particles
- **Component** — `ParticleSystemComponent` (shown as **Particle System** in the Inspector) can be added to any entity. All settings are reflected and persist in `.bxlvl` scenes and `.bxp` assets; runtime emission state is transient.
- **Emission** — continuous rate, start delay, duration, looping, per-emitter random seed and up to a 1–8192 particle ring buffer. Bursts have a time, count, interval and repeat count.
- **Shapes** — Point, Sphere, Hemisphere, Cone (`+Y`), Box and Circle (`XZ`). Sphere/hemisphere/circle support inner radius, cone has height, box has extents; emission can be restricted to the surface. `Direction` and `Spread (deg)` control the initial velocity cone.
- **Simulation (GPU)** — lifetime/speed ranges, gravity vector, drag, radial acceleration and 3D value-noise turbulence. Supports Local or World Space, plus optional collision with a horizontal plane (height, restitution, friction).
- **Appearance** — start/mid/end RGBA colours and sizes with a shared midpoint, initial rotation and angular-velocity ranges, intensity, edge softness, **Alpha** or **Additive** blending, optional bindless RGBA sprite texture, max render distance and soft particles against scene depth.
- **Pipeline** — the CPU only advances emission timing and packs emitter descriptors. `particle_emit.comp` spawns particles with per-particle randomisation; `particle_sim.comp` integrates motion, applies plane collision and culls by frustum + max distance. Visible particle indices are compacted atomically into a single `glDrawArraysIndirect` call. `particle.vert` builds camera-facing rotated billboards from `gl_VertexID` without vertex buffers.
- **Rendering** — particles draw into the HDR target after transparent meshes and before volumetric fog. They depth-test against G-Buffer depth (no depth writes), use premultiplied blending and can fade into opaque geometry with soft particles.
- **Storage / limits** — global pool of 131072 slots (up to 8192 per emitter); 64-byte particle records and 336-byte emitter descriptors live in SSBOs. Emission uses a 0.1 s frame-delta clamp. Adding/removing/reordering emitters or changing their capacity reinitialises the GPU pool.
- **Editor** — the Inspector exposes the full setting set, live cycle/burst/ring-cursor readout and a **Restart Emission** button; the Stats overlay reports active emitters, allocated slots and particles spawned per frame.

### Mesh LODs — `.bxlod`
- **Component** — `LodComponent` (shown as **LOD Component**) works with an entity's Mesh Component. Reflected settings: enabled, LOD asset path, level count (1–8 including LOD 0), base distance, distance scale, maximum distance, LOD 1 quality (triangle ratio), quality step, LOD bias and forced level (`-1` = automatic).
- **In-engine generation** — the Inspector's **Generate LODs & Save .bxlod** button reads the source mesh geometry and runs [meshoptimizer](https://github.com/zeux/meshoptimizer)'s `meshopt_simplify`, then `meshopt_optimizeVertexCache` and `meshopt_optimizeVertexFetch` to compact each level. It creates up to seven simplified levels; level 0 is always the original mesh.
- **Asset** — self-contained binary `.bxlod` (v1) under `resources/lods/` by default: name, source mesh name, level quality/distance metadata, and vertex/index buffers. **Reload .bxlod** re-imports the file into `MeshLibrary` and refreshes the GPU chain. Files appear under **LODs** in the Asset Browser.
- **Distance chain** — LOD 0 is used up to **Base Distance**; intermediate thresholds multiply by **Distance Scale**; the last threshold is **Max Distance**, which also culls the object. `LOD Bias > 1` divides the evaluated distance and keeps higher detail for longer. `Forced Level` pins a specific level for debugging.
- **GPU selection** — `frustum_cull.comp` chooses the level per instance from the camera distance, tests the selected mesh's AABB, and emits one indirect draw per non-empty level. A compact visible-instance index buffer lets one original mesh group draw several LOD meshes; `geometry.vert` resolves the remapped instance index. Selection and culling happen in the same compute dispatch.
- **Scene/prefab persistence** — all `LodComponent` settings (including the asset path) serialize through the reflected component system. The `.bxlod` holds geometry; distance settings stay editable on the component. `.bxlvl` v4 remains unchanged.
- **Restrictions** — generated LODs target opaque, non-skinned meshes. Transparent instances and skinned meshes always use the original mesh; shadow passes still use the original geometry.

### Input Actions — `.bxinput`
- **Versioned JSON asset (v1)** — `format: "bxinput"`, `version: 1`, `name` and an `actions[]` array. An action has a unique name, a type (**Button** or **Axis**), a dead zone/threshold and a list of bindings.
- **Bindings** — `Keyboard`, `MouseButton`, `MouseAxis`, `GamepadButton` and `GamepadAxis` sources. Each binding has a readable code (`Space`, `Left`, `X`, `LeftX`, `RightTrigger`, …), a multiplier `scale` (negative values invert an axis / keyboard pair) and optional keyboard/mouse `Shift` / `Ctrl` / `Alt` modifiers. Gamepad bindings can target one gamepad (`0–15`) or **Any** connected pad.
- **Button semantics** — a Button is pressed when any binding reaches its threshold using `abs(raw * scale)`. `IsActionJustPressed` / `IsActionJustReleased` expose edge transitions.
- **Axis semantics** — contributions from all bindings are summed, clamped to `-1..1`, then passed through the action dead zone with the remaining range rescaled. Two keys such as A/D or W/S give a keyboard axis; sticks, triggers and mouse X/Y/wheel work in the same action.
- **Runtime C++ API** — `InputActions::Get().LoadDefault()` / `LoadFromFile(path)` / `SetMap(map, path)` / `Unload()` / `Update()`, then `IsPressed`, `IsJustPressed`, `IsJustReleased`, `GetValue`, `GetAxis`, `HasAction`. The default map is `resources/input.bxinput`, loaded at startup. `Update` runs once per frame after GLFW input polling.
- **Gamepad state** — `Input` polls up to 16 GLFW-mapped gamepads and exposes connected state, button press/just-pressed/just-released and axis queries (`gamepad < 0` means any connected pad). Keyboard/mouse polling remains available alongside actions.
- **Lua API** — `Input.IsActionPressed(name)`, `IsActionJustPressed(name)`, `IsActionJustReleased(name)`, `GetActionAxis(name)`, `GetActionValue(name)`, `HasAction(name)`, `GetActiveInputMap()`.
- **Editor** — **Settings → Input Actions...** opens an editor for map name, asset path, actions, types, dead zones, bindings, device/code combos, scale, gamepad target and modifiers, with a live value readout and **Open / Load / Reload / New / Save / Apply to Runtime** actions. `.bxinput` files have an **Input Maps** Asset Browser category and icon; double-clicking one opens the editor and activates it for the current session.
- **Starter map** — `resources/input.bxinput` includes `MoveX` / `MoveY` / `LookX` / `LookY` axes and `Jump` / `Interact` / `Sprint` / `Fire` / `Pause` buttons with keyboard, mouse and gamepad bindings.

### Asset Pipeline — `.bxproj`, `.bxspec`, GUID
- **Project manifest** — `binax.bxproj` (format `bxproj`, version 1) is the ownership root. Its `assets` table is keyed by a 32-hex GUID and stores only the asset type and source location. Root, project name, import-cache path, hot-reload switch and polling interval are project-level settings. `AssetSystem::OpenProject` / `CreateProject` / `RefreshProject` / `SaveProject` manage it; startup automatically opens the workspace/exe project or creates one beside the executable.
- **Sidecar metadata** — every source `foo.ext` has `foo.ext.bxspec` (format `bxmeta`, version 1). It contains the same GUID, type, importer id/version, typed `importSettings` and a `dependencies` array of asset GUIDs. Deleting a sidecar is recoverable: the project GUID is used to recreate it. GUID/type/version mismatches and malformed JSON are reported as `AIE_META_INVALID` without guessing.
- **Import settings** — textures: sRGB, flip Y, mipmaps, max size (box-filter downsample), wrap U/V, linear/nearest filtering. Models: uniform scale, triangulate, smooth normals, tangents, join-identical-vertices, four-bone-weight limit, optional animations and skeleton/skin. Audio: gain, pitch, loop and stream. Settings are editable in **Window → Asset Pipeline** or through `SetTextureSettings` / `SetModelSettings` / `SetAudioSettings`; saving settings queues a reimport (new cache key).
- **Dependencies and reimport** — `.bxspec` dependencies are GUID-only. `SetDependencies` validates existence and rejects self/cycles before writing. A dependency is always Ready before its dependent is imported; `Reimport(guid)` bypasses the cache, reimports dependencies and cascades through dependents. A changed dependency hot-reload adds a new revision to every loaded dependent. `GetDependents(guid)` exposes reverse edges.
- **Async loading and reuse** — `RequestLoad(guid, callback)` returns immediately; two worker threads perform file I/O and CPU import. `Tick(delta)` (called once per frame / from the headless test loop) finalizes OpenGL textures and registers meshes on the main thread, resolves waiting dependencies, invokes callbacks and publishes resources. Duplicate requests coalesce, and every consumer receives the same `shared_ptr<const IAssetResource>` while the revision is unchanged. Model meshes keep a stable `MeshLibrary` handle across hot reload (`MeshLibrary::AddOrReplace`).
- **Hot reload** — every second (configurable in the project) source size/mtime and `.bxspec` mtime are polled. Stable source/meta edits schedule an async reimport; a failed reload keeps the last good resource available through `Acquire`. Fixing a broken source or sidecar hot-reloads it back to Ready and clears the active error. Material texture bindings are refreshed automatically after texture hot reload.
- **Import cache** — artifacts live under `<project>/.binax/cache/import/<guid>/<sourceHash>-<settingsHash>.bxc`. Texture pixel buffers, imported model geometry/materials/skeleton/animations and audio import descriptors are stored. Every entry is validated by magic/version/type/GUID/key, payload length and checksum; corrupt entries are logged, ignored and replaced by a fresh import. Changing source or any import setting changes the key, so stale artifacts cannot be reused accidentally.
- **Clear diagnostics** — failures carry `{guid, source, code, stage, message, hint, revision}`. Codes include `AIE_SOURCE_MISSING`, `AIE_SOURCE_READ`, `AIE_SOURCE_CHANGED`, `AIE_TEXTURE_DECODE`, `AIE_MODEL_IMPORT`, `AIE_AUDIO_IMPORT`, `AIE_DEPENDENCY_MISSING`, `AIE_DEPENDENCY_CYCLE`, `AIE_DEPENDENCY_FAILED`, `AIE_META_INVALID`, `AIE_GPU_UPLOAD` and type/request errors. Errors are logged, kept as the asset's last error and in a 64-entry history, shown in the Asset Pipeline panel and returned by blocking `Load`.
- **C++ API** — `AssetSystem::Get()` with `Load`, `LoadTexture` / `LoadMesh` / `LoadAudio`, `Acquire`, `RequestLoad`, `Load`, `Reimport`, `ReimportAll`, `Tick`, `GetAssetInfos` and `GetStats`. Resource types are `TextureAsset` (decoded pixels + owned GPU texture), `MeshAsset` (ImportedModel + mesh handles), `AudioAsset` (format, rate, channels, frames, settings) and `RawAsset`.
- **Editor** — **Window → Asset Pipeline** lists project assets with type/state and GUID/source details, exposes import settings and the GUID dependency editor, and provides Rescan, Save, Load async, Reimport, Reimport all and recent error diagnostics.
- **Scope note** — scenes, materials and components still serialize their legacy path strings; `AssetRegistry` resolves those paths through the project GUID table for project textures, and `AudioSystem` layers `.bxspec` audio gain/pitch/loop/stream on top of component values. New code should pass `AssetGuid` values, not paths. The asset pipeline is an additive layer over those existing serialization formats, not a scene-format migration.

### Standalone Builds — Build Settings and `.bxpack`
- **Build Settings window** — **Build → Build Settings...** or **Settings → Build Settings...** opens a project-local editor for target name, project-relative output directory, startup scene, window title/size, fullscreen, VSync, resizable window, run-after-build, zlib level (1–9), optional `Cache/Imported`, and the Windows player metadata: `iconPath`, `productName`, `fileDescription`, `companyName`, `legalCopyright`, `internalName`, `originalFilename`, `fileVersion` and `productVersion`. Settings are stored atomically in `Config/build.bxcfg` (format `bxbuild`, version 1). **Build**, **Build & Run**, **Save Settings**, **Refresh** (startup scenes) and **Open Output Folder** are available without leaving the editor.
- **Three build targets** — `BinaxEditor` (editor with Dear ImGui, its text/font backends, Assimp and project/import tooling), `BinaxRuntime` (`SHARED`: `BinaxRuntime.dll` / `libBinaxRuntime.so`, compiled with `BINAX_RUNTIME_ONLY=1` and `BINAX_EDITOR=0`, exporting only `BinaxRunPlayer`), and `BinaxLauncher` (the tiny C++/Win32 template with no engine code). The launcher loads the adjacent runtime DLL with `LoadLibraryW` / `GetProcAddress` and passes the UTF-8 `.bxpack` path through a POD-only C ABI. `BinaxRuntime` contains no Dear ImGui, ImGui text/font engines, Assimp, `EditorUI.cpp`, panels, project migration, asset importers or editor animation tools.
- **Build pipeline** — builds into `<project>/<outputDirectory>/<target>/` through a sibling staging directory, then swaps it into place. The published folder is exactly the renamed thin launcher `<target>.exe`, `BinaxRuntime.dll`, the runtime DLL whitelist (`Jolt.dll`), and `<target>.bxpack`. No editor exe, Assimp DLL, loose `shaders/`, loose `resources/`, source Lua or external manifest is copied. The `.exe` is the icon/VERSIONINFO-bearing copy of `BinaxLauncher.exe`; `BinaxRuntime.dll` is never modified. Editor-only content (`templates/`, `User/`, old `Build/`, editor logs) is never copied or packed. Generated build directories (detected by their `.bxpack`) are excluded from legacy project migration. A build worker keeps the editor responsive and reports a stage/progress bar and final file/byte statistics.
- **Runtime-only player** — a built `<target>.exe` loads the adjacent `.bxpack` (or `--game <pack>`), mounts the archive and starts directly in the configured scene with game mode, physics simulation and Lua scripts active. The project browser, editor docks, gizmos, selection, stats overlay and editor shortcuts do not exist in the runtime target. If the startup scene has no `Player Camera`, the player uses the startup camera view. Press **Esc** to quit. Player logs go to the content-addressed cache, not beside the exe.
- **Archive format and virtual shader filesystem** — `.bxpack` is little-endian: a 48-byte header (`BXPK\r\n\x1A\n`, format version 1, zlib flag, entry count, TOC checksum/offset/size, content offset), zlib-compressed payloads, and a binary table of contents with path, offset, stored/original size and uncompressed CRC32. Entry paths are validated, TOC CRC and all entry CRCs are verified, and corrupt archives are rejected. Engine shaders, engine resources and compiled scripts are packed. In the runtime, `Shader` and its `#include` expansion read through `PackArchive`'s read-only VFS (`SetRuntimeArchive` / `TryMapRuntimeFile` / `ReadRuntimeFile`), never from a loose shader directory.
- **Runtime mounting** — `Pack::MountForRuntime` uses a content-addressed cache (`%LOCALAPPDATA%/BinaxEngine/GameCache/bxpack-v1-<fingerprint>-<entries>`; override with `BINAX_GAME_CACHE`). A complete extraction is reused; interrupted or outdated extractions are replaced. The cache marker is written before publishing, so the game only ever uses a fully verified extraction.
- **Lua bytecode only** — every `.lua` / `.bxlua` in the pack is compiled at build time with Lua 5.4 (`lua_dump` with `strip = 1`) and only the binary chunk is written. Runtime scripts are loaded with `luaL_loadbufferx(..., "b")` through sol2's binary load mode; source text is never shipped. A Lua syntax error fails the build with the file and line, before the archive is opened, so no broken `.bxpack` is published.
- **Windows metadata** — the build generates the `RT_ICON` / `RT_GROUP_ICON` and `RT_VERSION` (`VS_VERSION_INFO`, `StringFileInfo`, `VarFileInfo`) resources and applies them with `BeginUpdateResourceW` / `UpdateResourceW` / `EndUpdateResourceW` to the copied launcher template only. The icon is parsed from the configured `.ico`; fixed and string file versions live in the selected `StringFileInfo` table.
- **Packed content** — every regular file under `Assets/`, `Config/`, `Cache/Baked/`, the project `.bxproj` manifest, engine `shaders/` and `resources/`, compiled Lua chunks, and generated `BuildInfo.json`; optionally `Cache/Imported/`. Packed settings are read before window creation.
- **CLI** — `BinaxEditor.exe --build <project.bxproj>` performs the blocking build; `BinaxEditor.exe --selftest-build` exercises settings/metadata validation, staging, bytecode compilation, shader VFS, icon/VERSIONINFO checks, CRC corruption detection, extraction, runtime mount reuse and packed-settings loading.
- **zlib** — official zlib 1.3.1 sources are vendored under `thirdparty/zlib`, built as the static `zlib_static` target and linked into the engine; no extra DLL is needed.

### Scripting — Lua 5.4 + sol2
- `ScriptEngine` — sandboxed Lua state with base/math/string/table/utf8 libraries; `dofile`/`loadfile` disabled for security.
- `ScriptComponent` — attach a `.bxlua` file to any entity; public `Properties` table is auto-extracted and exposed in the Inspector with type inference (bool, int, float, Vec3, Color3, String).
- Lifecycle hooks — `OnStart(self)`, `OnUpdate(self, dt)`, `OnDestroy(self)` called during physics simulation only.
- Hot-reload — file write-time polling every 0.5 s during Play; changed scripts are stopped, re-parsed and restarted while preserving matching Inspector property values.
- Full Entity API — position/rotation/scale (local & world), parent/children, FindByName, Create, Destroy, Translate, Rotate, LookAt.
- Physics API — AddImpulse, SetVelocity, AddForce, AddTorque, Raycast, IsAwake, plus per-script collision and trigger hooks (`OnCollisionEnter/Stay/Exit`, `OnTriggerEnter/Stay/Exit`).
- Animation API — PlayAnimation (by index or name), SetAnimationSpeed/Time/Looping, GetClipCount/Name, plus the AnimatorController API above.
- Audio API — PlayAudio, StopAudio, SetAudioVolume/Pitch/Loop, GetAudioTime.
- Character API — Move, MoveLocal, StopMoving, Jump, IsGrounded, GetGroundNormal, TeleportCharacter, SetCharacterSpeed/Sprint/Height.
- Input API — keyboard/mouse state, mouse delta, scroll offset, cursor mode, plus device-independent Input Actions (`IsActionPressed`, `IsActionJustPressed`, `IsActionJustReleased`, `GetActionAxis`, `GetActionValue`, `HasAction`, `GetActiveInputMap`).
- Math utilities — Lerp, InverseLerp, Clamp, Random, RandomRange, Deg2Rad, Rad2Deg, etc.
- Camera API — FOV, near/far, position, rotation, sensitivity, free-fly toggle.
- Cinematics API — record and save camera takes, list `.bxcine` files, and play/pause/seek/loop a take that automatically drives the active view camera (see **Camera Cinematics** above).
- Game mode API — IsActive, SetActive, HasCamera.
- Prefab API — Instantiate (path, optional position and rotation), Destroy (whole instance).
- Protected entities — system entities (EditorCamera, Skybox, PostProcessingCfg) cannot be destroyed or modified from Lua.

### BinaxUI — Dear ImGui game interface system
- **Separate `.bxcfg` documents.** UI elements live in `Assets/UI/<name>.bxcfg` as a reflected `parent -> children` tree. The level stores only a `UI Screen Reference` component (path, Active, ActiveInPause, SortOrder) and never embeds UI elements in `.bxlvl`. Release `.bxpack` archives include `.bxcfg` files through the normal `Assets/` packing rules.
- **Widgets.** Canvas/Group, Button, Slider, Dropdown, Image and Text, plus `UIRectComponent`, `UICanvasGroupComponent` and `UIAnimationComponent`. Rect edges are resolved from anchor min/max, pivot, position and size in virtual pixels; group alpha, `BlocksRaycasts` and `Interactable` are inherited down the tree using `effectiveAlpha = selfAlpha * parentEffectiveAlpha`.
- **ImAnim transitions.** Hover/pressed button scale, offset, alpha and colour states, Dropdown reveal, and Fade In/Fade Out/Pop In/Pulse/Slide In presets use the vendored ImAnim easing and tween timeline. UI timelines advance from frame delta independent of physics pauses; screens marked `ActiveInPause = false` are skipped while paused.
- **Editor.** `+ New -> BinaxUI` creates a screen or widget. The Viewport toolbar switches **3D / 2D**; 2D shows a pan/zoomable grid canvas, single-line outlines for all elements and a selected outline with eight resize handles. Drag moves, handles resize, and Ctrl enables temporary grid snapping (or enable **UI Snap** permanently). The 2D toolbar **Preview** toggle makes the screen interactive in place without a camera; **Game View (F6)** runs the same UI over the full game preview. Selection is shared by the BinaxUI hierarchy, viewport frames and Inspector. `Save` writes dirty `.bxcfg` files in addition to the scene.
- **Runtime.** `BinaxRuntime.dll` owns a minimal Dear ImGui context (core + GLFW/OpenGL backends, no docking, editor windows, grid, handles or `EditorFont.ttf`) and renders active screens above the final frame before `SwapBuffers`. Editor-only overlay code remains in `src/Editor/EditorUI.cpp`.
- **Lua 5.4 API.**

```lua
local ok = UI.Load("Assets/UI/MainMenu.bxcfg")
local play = UI.Find("Canvas/PlayButton")       -- name or hierarchical path
play:SetText("Start")
play:OnClick(function() play:SetVisible(false) end)

local music = UI.Find("Canvas/Volume")
music:OnValueChanged(function(value) print("Volume", value) end)

local quality = UI.Find("Canvas/Quality")
quality:OnSelectionChanged(function(index, text)
    Log.Info("Quality: " .. text)
end)

play:SetAlpha(0.8)
play:SetPosition(960, 620)
play:SetSize(320, 72)
play:PlayAnimation("popIn", 0.25)
UI.Unload("Assets/UI/MainMenu.bxcfg")
```

Element methods: `SetVisible` / `IsVisible`, `SetAlpha`, `SetText` / `GetText`, `SetValue` / `GetValue`, `SetSelectedIndex` / `GetSelectedIndex`, `SetImage`, `SetPosition`, `SetSize`, `PlayAnimation`, `OnClick`, `OnValueChanged`, `OnSelectionChanged`. `UI.IsLoaded(path)` and `UI.Screens()` are also available.

### Architecture
- **ECS** on [EnTT](https://github.com/skypjack/entt) — `Transform`, `WorldTransform`, `PrevTransform`, `ParentComponent`, `NameComponent`, `EntityFlags`, `MeshComponent`, `LodComponent`, `MaterialComponent`, `LightComponent`, `CameraComponent`, `SkyboxComponent`, `PostProcessComponent`, `ReflectionProbeComponent`, `DecalComponent`, `AnimatorComponent`, `SkinnedBoneOffset`, `RigidbodyComponent`, `Box/Sphere/CapsuleColliderComponent`, `RagdollComponent`, `CharacterControllerComponent`, `PlayerCameraComponent`, `AudioSourceComponent`, `AudioReverbZoneComponent`, `ScriptComponent`, `ParticleSystemComponent`, `PrefabInstanceComponent`.
- **Systems** — `TransformSystem` (cached world matrices, cycle protection), `RenderSystem` (frame data, light collection, GPU picking), `AnimationSystem` (parallel posing, AnimatorController evaluation + root motion + palette upload), `CameraDirector` (cinematic camera recording/playback), `PhysicsWorld`, `RagdollSystem`, `CharacterControllerSystem`, `PlayerCameraSystem`, `AudioSystem`, `ScriptSystem`, `ParticleSystem` (emission schedule → GPU descriptor bridge).
- **Input** — `Input` (GLFW keyboard, mouse and polled gamepad state), `InputActionMap` (`.bxinput` parsing, validation, keyboard/gamepad name tables) and `InputActions` (per-frame edge evaluation of the active map).
- **LOD** — `LodComponent` (authoring settings), `LodAsset` (`.bxlod` binary v1), `LodGenerator` (meshoptimizer simplification) and `LodLibrary` (loads generated levels into `MeshLibrary`). Per-instance LOD chain indices feed `frustum_cull.comp`.
- **Custom reflection** (`BINAX_REFLECT`) with per-field ranges, speeds, enum tables, asset types, read-only/transient flags and `VisibleWhen` predicates — drives both the Inspector and serialization automatically.
- **JobSystem** — worker pool with `ParallelFor(count, grainSize, fn)`, live worker-count control.
- **Asset pipeline** — `AssetProject` (`.bxproj`), `AssetMeta` (`.bxspec`), `ImportCache` (`.bxc`), `AssetSystem` (async worker/finalize, dependency graph, polling hot reload, diagnostics), `AssetRegistry` GUID resolution and the **Asset Pipeline** editor window.
- **Serialization** — scene `.bxlvl` (v4), prefabs `.bxp` (v1), materials `.bxmat`, post-processing and lighting `.bxcfg`, skeletons `.bxskel`, animations `.bxanim`, animator controllers `.bxcontroller`, camera takes `.bxcine` (JSON v1), audio reverb presets `audioreverbzone_*.bxcfg`, generated LOD chains `.bxlod` (binary v1); binary caches `.bxmesh` (v2, with skin data) and `.bxbake`.
- **Undo/Redo** — full-scene JSON snapshots, 30-state history with branch pruning.

### Editor
- Modern dark theme with a white accent, OKLAB colour interpolation, animated UI via [ImAnim](https://github.com/SoufianeKHIAT/im_anim).
- Hierarchy with drag-and-drop reparenting, search, multi-select, per-object enable/disable, context menus (save as prefab / duplicate / delete / unparent / import animation).
- Reflection-driven Inspector with custom sections for Material, Reflection Probe, Animator, Rigidbody, Colliders, Ragdoll, Audio Source, Audio Reverb Zone, Script, Character Controller, Player Camera, LOD generation/reload and GPU particle runtime readout (**Restart Emission**). Selecting a Texture, Model or Audio asset in the Asset Browser switches the Inspector to that asset's **Import Settings** editor.
- Mesh transform tools in the Inspector — **Apply Rotation & Scale** and **Apply All Transforms** bake the transform into a new `.bxmesh` copy and reset the object (like Blender's Apply), **Reset Transform** restores default position / rotation / scale. Direct children keep their world transforms.
- Viewport gizmos ([ImGuizmo](https://github.com/CedricGuillemet/ImGuizmo)) — translate / rotate / scale, world/local toggle, grid snapping. Affine TRS decomposition tolerates zero / negative scale, so a collapsed scale axis no longer leaves the gizmo stuck or logs `matrix decompose failed`.
- Component billboard icons in the 3D viewport — audio source / reverb, camera, directional light, spot light, point light, reflection probe and script. Icons use their PNG alpha, have a soft silhouette shadow and grow slightly when selected.
- Debug gizmos — lights (point range circles, spot cones, directional arrows), reflection probe boxes, collider wireframes, audio range spheres, reverb zone boxes (inner + fade shell), camera frustums, ragdoll capsules.
- Object picking by reading the G-Buffer position (no CPU raycasts).
- Asset Browser with thumbnail previews, asset categories (including **Prefabs**, **LODs** and **Input Maps**) and viewport drag-and-drop. It shares one bottom tab panel with the Console (Asset Browser is the default tab; `` ` `` switches to Console).
- Material editor with live **Diffuse** and **Normal** sphere previews sampled from the material's actual albedo / normal-map files; previews refresh when the maps or settings change. Asset Browser material thumbnails use the same textured spheres. The editor also exposes Shader, Blend Mode, Alpha and **Render Side** (`Front` / `Back` / `Both`).
- In-editor shader editor (F4) with syntax highlighting and hot reload; embedded console (`~`) backed by an 8192-entry ring-buffer spdlog sink.
- Import dialog — bounds preview, auto-fit / original / custom scale, floor recentering, UV and normal flip fix-ups, skinned-model detection.
- Stats overlay — FPS graph, frame budget bar, draw calls, vertices, triangles, visible/culled instances, particle emitters/slots/spawn count, TAA/PostFX state, physics bodies and step time, animation worker slider, Lua script count and timing, audio sound count.
- Viewport toolbar **Stats** button uses `resources/icons/stats.png`; toggles the overlay.
- **F11** toggles exclusive fullscreen and restores the previous window position / size; the editor launches as a Windows GUI application without a cmd console.
- Window layout is saved to `binax_layout.ini` (replacing ImGui's default `imgui.ini`).
- Toast notifications ([imgui-notify](https://github.com/patrickcjk/imgui-notify) + Font Awesome 5).
- Discard-changes confirmation dialog on scene load.
- Wireframe overlay mode (Z key) with adjustable colour and opacity.

## 🛠️ Tech Stack

| Category | Technology |
| --- | --- |
| Language | C++20 (MSVC 19.44+, `/GR-` — no RTTI) |
| Graphics | OpenGL 4.6 Core |
| Physics | [Jolt Physics 5.5.0](https://github.com/jrouwe/JoltPhysics) (shared lib, SSE2) |
| Scripting | [Lua 5.4.7](https://www.bxlua.org/) + [sol2](https://github.com/ThePhD/sol2) |
| Audio | [miniaudio](https://miniaud.io/) |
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
| Mesh simplification | [meshoptimizer](https://github.com/zeux/meshoptimizer) |
| Threading | Custom `JobSystem` + Jolt `JobSystemThreadPool` |
| Build System | CMake 3.20+ |

## 🆕 Recently Added

### Standalone builds (`.bxpack`)
- Thin `BinaxLauncher.exe` template + `BinaxRuntime.dll` architecture, three CMake targets, whitelist-only publishing, Lua 5.4 bytecode packing, archive-backed shader `#include` resolution, and icon/VERSIONINFO applied to the game exe. See **Standalone Builds** above.

### Camera Cinematics (`.bxcine`)
- Built-in camera flight recorder with a **Cinematics** panel (F8), record toggle (F9), play/pause (F10) and stop (Shift+F10); JSON camera takes with position, rotation, FOV and clipping planes; automatic active-camera playback, looping, scrubbing, speed control and final-pose handoff; Asset Browser category and Lua record/play API. See **Camera Cinematics** above.

### GPU Particle System
- `ParticleSystemComponent` with full emitter, simulation, appearance and rendering settings; compute-based emission/simulation/culling; indirect camera-facing billboards; SSBO particle pool; optional bindless sprites, soft particles and plane collision; Inspector runtime readout and scene/prefab persistence. See **GPU Particles** above for the feature list and current limitations.

### SSR, Contact Shadows, Procedural Sky, Decals
- Screen-space reflections (`ssr.frag`) with depth-buffer ray marching; screen-space contact shadows in `lighting.frag`; analytic procedural sky shared by lighting, transparency and probe-bake shaders via a GLSL `#include`; box-projected `DecalComponent` injected into the G-buffer before lighting. All settings are exposed in the Post Processing / Skybox inspectors and persisted in `postprocessing.bxcfg` / the scene.

### Mesh LODs (`.bxlod`)
- `LodComponent` with distance thresholds, quality/ratio controls, bias and forced-level debugging; in-engine meshoptimizer simplification saved as self-contained binary LOD assets; per-instance GPU LOD selection and compacted indirect draws in the frustum-cull compute pass; LOD Asset Browser category. See **Mesh LODs** above for details and restrictions.

### Input Actions (`.bxinput`)
- Device-independent Button/Axis actions with multi-binding support, keyboard/mouse/gamepad sources, per-binding scale and Shift/Ctrl/Alt modifiers; runtime `InputActions` queries, Lua API, an in-editor map editor, a dedicated Asset Browser category and a starter map. See **Input Actions** above for format and API details.

### Project asset pipeline (`.bxproj` / `.bxspec` / GUID)
- Project manifest keyed by GUID, metadata sidecars with typed texture/model/audio import settings, GUID-only dependencies, async worker import with main-thread finalization, hot reload with dependent cascade, checksummed import cache with corrupt-entry recovery, shared resources and structured `AIE_*` diagnostics; a dedicated Asset Pipeline editor window and `--selftest-assets` smoke test. See **Asset Pipeline** above.

### Prefabs (`.bxp`)
- Versioned JSON prefab assets, hierarchy authoring from the editor, Asset Browser placement, runtime instantiate/destroy, scene and undo/redo persistence, inspector tools, a Lua API and a headless self-test. See the Prefabs section above for format and API details.

### Lua Scripting
- Full `ScriptEngine` / `ScriptSystem` / `ScriptBindings` layer with sandboxed Lua 5.4 state, lifecycle hooks, hot-reload, property extraction and comprehensive Entity/Physics/Audio/Animation/Character/Input/Camera/Game APIs.

### Character Controller
- Kinematic capsule controller with sweep-based ground detection, step-up, slope walking, air control, teleport and built-in WASD input mode.

### Audio Reverb Zones
- `AudioReverbZoneComponent` with box projection, smooth fade-out, priority-based overlap resolution, preset library with 8 built-in presets, and per-source reverb mode (Auto / Override / Ignore).

### Audio Engine
- miniaudio backend with custom VFS, 3D spatialization, bus routing, per-source DSP chain with splitter + reverb node, listener velocity estimation and editor gizmos.

### Ragdoll Hit Reactions
- `ApplyImpulseToBone` and `ApplyExplosion` with deferred impulse queue for safe application during the physics step; Test Hit and Explosion buttons in the Inspector.

### Editor Polish
- Wireframe overlay mode, camera frustum gizmos, animated Stats panel with FPS graph and budget bar, discard-changes confirmation dialog, Lua auto-hot-reload toggle.

## 🐛 Recent Fixes

### Physics / Ragdoll
- Jolt 5.5 removed `PhysicsSystem::SetCollideKinematicVsNonDynamic` — the flag moved to per-body `BodyCreationSettings::mCollideKinematicVsNonDynamic`.
- Missing `RigidbodyComponent` / `PhysicsWorld` includes in `EditorUI.cpp` caused a cascade of C2653/C2065 errors.
- `JPH::GroupID` / `JPH::SubGroupID` are not namespace-scope names in Jolt 5.5 — pass plain integers to `CollisionGroup`.
- Ragdoll "spaghetti" stretching: bones without bodies kept their original animated world matrices while the simulated bones fell to the floor. The hierarchy is now rebuilt in one parent-before-child pass.
- Ragdoll joint explosion: ball-only constraints with no limits and no self-collision filtering collapsed the body into a pile. Replaced with hinge/swing-twist limits and a group filter.
- `glm::quat_cast` on a scaled matrix in the kinematic drive path — replaced with a proper rigid decomposition.

### Animation
- `AnimationSystem::Update` was never called from the main loop — skeletal posing and palette upload never ran.
- Extracting `UploadPalettes` out of `Update` left `skelLib` out of scope (C2065 ×4).

### Graphics Pipeline
- TAA reprojection Y-flip mismatch with motion blur.
- GPU frustum culling rewritten to work per instance-group instead of per instance.
- `atomicAdd` before the bounds check in the cull shader.
- Post-process `Enabled` toggle did not disable tonemapping.
- Outline rewritten from vertex inflation to screen-space dilate (fixes inflated silhouettes and z-fighting).
- `geometry.frag` unlit branch wrote `vec3` to `g_Position` instead of `vec4(worldPos, probeIdx)`.
- Spot light inner/outer cutoff defaults were swapped.
- NaN/Inf guards in TAA history and tonemap so a poisoned HDR value cannot persist.

### Shadows
- Removed the hardcoded fallback sun — with no lights the scene is ambient-only.
- FBO/texture leaks on shadow-map recreation.
- Spot `LightSpaceMatrix` was shared across cascades.
- `ShadowMode` / `ShadowStrength` / `BiasMultiplier` were never uploaded to the shader.

### Editor
- Latent double-free in font loading (`AddFontFromMemoryTTF` always owns the buffer).
- `PropertyWidgets::Draw` ignored `VisibleWhen`, duplicating the probe resolution widget.
- `LightingPass` set reflection-probe uniforms after `Unbind` (silent no-ops).
- Gizmo uses a robust affine TRS decomposition (zero / negative scale and reflections are preserved); reparent failures still roll back instead of writing NaN transforms.
- `DuplicateSingle` lost `MeshComponent::SourcePath`, breaking cache reload for duplicated imports.

### Serialization
- `MaterialSerializer` did not persist shader type / blend mode.
- `DeserializeFromString` had no rollback — it now snapshots and restores on failure.
- `MeshCache` moved to namespace `Binax`; single `MeshLibrary::Flush()` after scene load.

## ⚠️ Known Limitations

Honest list of what is wired up but not finished:

- Contact events are per sub-shape manifold, not aggregated per entity pair, and do not expose solver impulse / applied force. They are delivered only during Play. A body that wakes while still overlapping receives a fresh Enter event.
- Friction / Restitution fields exist on colliders and are hashed into the body signature, but are not yet pushed into `BodyCreationSettings`.
- Raycasts return only the closest hit; Lua has no overlap or shape-cast query yet.
- Only root entities get bodies — child colliders are ignored, so there are no compound shapes yet.
- Skinned meshes bypass GPU frustum culling (bind-pose AABBs would be wrong) — fine for a handful of characters, expensive for crowds.
- AnimatorController limits: one transition is evaluated per update in authored order, with no Any-State node, state-machine layers, avatar masks, humanoid retargeting or IK layers. The 2D blend tree uses inverse-distance weighting, not a freeform gradient. Root motion is sampled from the current state only (the outgoing state's motion is not mixed during a cross-fade), discards pitch/roll and applies while the physics simulation runs. Clip and parameter references are names, so renaming a clip leaves a configured controller pointing at the old name until it is fixed in the editor; validation does not require referenced clips to exist.
- Ragdoll has no powered/active PD-driven mode yet; Get Up returns the character to its original root position.
- Scene format v4 hard-fails on version mismatch — no migration path.
- Undo snapshots the whole scene on every edit — will not scale to large scenes.
- `TransformSystem` rebuilds an `unordered_map` every frame — allocation churn above ~1000 entities.
- Editor-only runtime. There is no standalone game executable, no standalone game UI canvas and no navmesh yet.
- Prefab instances are snapshot-based: changing a `.bxp` does not automatically update existing instances, there is no property-level revert/apply workflow yet, and nested prefabs are flattened when saved.
- GPU particles are unlit/emissive only — they do not sample scene lights, shadows or GI, and do not cast shadows.
- Particle collision is limited to one horizontal plane in simulation space. There is no collision against meshes, colliders or characters, no collision events and no sub-emitters.
- No texture atlas / flipbook support yet (one bindless sprite texture per emitter), and partially transparent particles are not sorted — use Additive or accept order-dependent Alpha overlaps.
- Particle culling is frustum + max-distance only; HZB occlusion culling does not cull individual particles. No GPU sorting or two-pass soft-particle depth resolve.
- Particles do not contribute motion vectors to the G-Buffer, so TAA/motion blur have no per-particle history.
- No Lua particle API yet: authoring is Inspector / scene / prefab only. Particle instance state is not serialised; scene load or a pool-layout change restarts the pool empty.
- Generated LODs do not cover skinned or transparent meshes, and shadow maps still render the original mesh. There is no GPU-driven LOD in the transparent forward pass.
- LOD transitions are discrete distance thresholds — no screen-space metric, cross-fade, dithered transition or automatic streaming. Changing the geometry settings requires pressing **Generate LODs & Save .bxlod** again.
- Meshoptimizer simplification is topology/position based; there are no per-material or attribute error weights, and very small or UV-seam-heavy meshes may not reach the requested triangle ratio. `.bxlod` geometry is uncompressed.
- LOD generation runs synchronously on the editor thread (can freeze the UI on very large meshes) and does not automatically regenerate when a mesh is re-imported.
- Input Actions startup always loads `resources/input.bxinput`; opening another `.bxinput` changes the active map only for the current editor session — there is no saved project-level active-map setting yet.
- Input Actions are polling-only: no runtime rebinding/remap screen, per-player maps, hold/tap/combo/sequence actions, action events or input buffering. Use two Axis actions (for example MoveX/MoveY) for 2D input.
- Gamepad support follows GLFW's gamepad mapping database; hot-plugging works, but device-specific remapping and rumble are not implemented. Mouse axis bindings read frame deltas and are not smoothed.
- Lua scripts run only during physics simulation (Play mode); no edit-mode scripting.
- Asset references in scenes still fall back to name/source-path strings even though `.bxspec` GUIDs exist; pathless GUID references are not used everywhere yet.

## 🚧 Roadmap

### Phase 1 — Gameplay Foundation ✅ (partial)
- [x] Runtime / Editor split planning
- [x] Gameplay API — native C++ systems + Lua scripting layer
- [x] Physics gameplay layer — CharacterController, C++/Lua raycast and contact events
- [ ] `EntityRef` + reference serialization — stable IDs and post-load resolve pass
- [x] Prefabs (`.bxp`) with runtime instantiate/destroy — snapshot-based instances, editor authoring, scene persistence and Lua API
- [x] Contact/trigger events via Jolt `ContactListener` — C++ listeners and Lua collision/trigger hooks
- [x] User physics layers + collision matrix
- [x] Input actions (`.bxinput`) — abstract buttons/axes, keyboard/mouse/gamepad bindings, modifiers, editor and Lua API

### Phase 2 — Game Feel
- [x] AnimatorController — state machine, transitions, parameters, blend trees, cross-fade, root motion
- [ ] Game camera — virtual cameras, follow/look-at, damping, shake, camera brain
- [ ] Sprite / quad renderer + SDF text → game UI canvas
- [x] GPU particle system — compute emission/simulation, frustum culling, indirect billboards, soft particles and plane collision
- [ ] Particle system extensions — flipbooks/atlases, sub-emitters, lit particles, scene-geometry collision, GPU sorting
- [x] Mesh LODs — reflected `LodComponent`, meshoptimizer generation, `.bxlod` assets, distance thresholds and per-instance GPU LOD selection
- [ ] LOD extensions — automatic generation on import, screen-space/cross-fade transitions, skinned and shadow LODs, compressed assets
- [ ] Input action extensions — per-player maps, runtime rebinding UI/profiles, action sequences/events and input buffering
- [ ] Ragdoll v3 — powered PD-driven mode, get-up in place, debug capsule gizmos
- [x] Lua: expose raycast with entity/trigger filters to scripts
- [ ] Lua: overlap and shape-cast queries

### Phase 3 — Scale
- [ ] Asset GUID database (`.bxspec`) + async loading
- [x] Packaging (`.bxpack`, zlib) + standalone build with Build Settings and runtime-only player
- [ ] NavMesh (Recast/Detour) + `NavMeshAgentComponent`
- [ ] Additive scenes / streaming
- [ ] Save-game system with versioning
- [ ] Compound collider shapes (child colliders)

### Phase 4 — Rendering & Polish
- [ ] Prefiltered IBL (irradiance + specular) and BRDF LUT
- [ ] SSR, procedural sky, contact shadows, decals
- [ ] Per-instance GPU culling via stream compaction; clustered lighting for >32 lights
- [ ] LOD, Hi-Z occlusion culling, lightmaps, terrain
- [ ] Radial-blur god rays; probe blending and OBB probes
- [ ] Localization, gamepad rumble, crash reporting, profiler overlay
- [ ] Potential Vulkan backend

### Editor Polish
- [ ] Marquee selection, hover preview, group transform gizmo
- [ ] Camera bookmarks, content browser with thumbnails
- [ ] Material graphs, delta-based undo
- [ ] Visual script editor (node-based)

## 🚀 Building

### Requirements
- **Compiler:** MSVC 2022+ (toolset 14.44.35207 or newer), Clang 15+, or GCC 12+ with C++20.
- The project builds with `/GR-` (RTTI disabled) — no `dynamic_cast` or `typeid` anywhere.
- **GPU:** OpenGL 4.6 with `GL_ARB_bindless_texture`, `GL_ARB_shader_draw_parameters`, `GL_ARB_shader_storage_buffer_object`, `GL_ARB_compute_shader`.
- **CMake:** 3.20+
- **Third-party** (in `thirdparty/`): GLFW, GLAD, glm, EnTT, Dear ImGui + ImGuizmo, ImAnim, imgui-notify, spdlog, stb, nlohmann/json, Assimp (`assimp-vc143-mt.lib` + DLL), Jolt Physics 5.5.0 (`Jolt.lib` + `Jolt.dll`), Lua 5.4.7 (compiled as static lib), sol2 (header-only), zlib 1.3.1 (compiled as static lib).

> Jolt is consumed as a shared library with `JPH_SHARED_LIBRARY`, `JPH_DEBUG_RENDERER`, `JPH_PROFILE_ENABLED`, `JPH_FLOATING_POINT_EXCEPTIONS_ENABLED`, `JPH_OBJECT_STREAM`, `JPH_OBJECT_LAYER_BITS=16`. The Release configuration targets **pure SSE2** (`/O2 /Oi /Ot /Oy /Gw /Gy /GS-`), so it runs on pre-AVX CPUs.

### Instructions

```bash
git clone https://github.com/atomizr/BinaxEngine.git
cd BinaxEngine
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
./build/bin/BinaxEngine
```

Assimp and Jolt DLLs, plus the `shaders/` directory, are copied next to the executable as post-build steps.

Headless prefab smoke test:

```bash
./build/Release/BinaxEditor.exe --selftest-prefabs
```

Headless asset pipeline smoke test (project/meta GUID round-trip, async loading,
dependencies, cache hit/corruption recovery, settings reimport, hot reload):

```bash
./build/Release/BinaxEditor.exe --selftest-assets
```

Headless physics smoke test (ContactListener delivery, Lua collision/trigger hooks,
raycast filters/layer masks, layer matrix + body rebuild, layer settings
round-trip and listener removal):

```bash
./build/Release/BinaxEditor.exe --selftest-physics
```

Headless build-system smoke test (settings round-trip/validation, staged
standalone build, `.bxpack` zlib/CRC verification, extraction, runtime mount
reuse and packed settings loading):

```bash
./build/Release/BinaxEditor.exe --selftest-build
```

Standalone game build (the editor uses the same pipeline from **Build → Build
Settings...**):

```bash
./build/Release/BinaxEditor.exe --build path/to/MyGame/MyGame.bxproj
# or launch an already built player directly (also works by double-clicking it)
./path/to/MyGame/Build/Windows/MyGame/MyGame.exe --game MyGame.bxpack
```

## 📂 Project Structure

```
BinaxEngine/
 ├── src/
 │   ├── Core/            # Window, Input, Timer, JobSystem, GameMode
 │   ├── Assets/          # AssetMeta (.bxspec), AssetProject (.bxproj), ImportCache,
 │   │                    # AssetSystem (async/hot-reload/dependencies), self-test
 │   ├── Input/           # InputActionMap (.bxinput), InputActions runtime evaluation
 │   ├── LOD/             # LodAsset (.bxlod), LodGenerator (meshoptimizer), LodLibrary, LodSettings
 │   ├── ECS/
 │   │   ├── Components/  # Transform, WorldTransform, PrevTransform, Parent, Name,
 │   │   │                # EntityFlags, Mesh, Material, Light, Camera, EditorCamera,
 │   │   │                # Skybox, PostProcess, ReflectionProbe, Animator,
 │   │   │                # SkinnedBoneOffset, Rigidbody, Box/Sphere/CapsuleCollider,
 │   │   │                # Ragdoll, CharacterController, PlayerCamera, AudioSource,
 │   │   │                # AudioReverbZone, Script, ParticleSystem, LodComponent, SystemEntityTag
 │   │   └── Systems/     # TransformSystem, RenderSystem, AnimationSystem,
 │   │                    # CharacterControllerSystem, PlayerCameraSystem
 │   ├── Physics/         # PhysicsWorld (Jolt), PhysicsShapeFactory, PhysicsLayers,
 │   │                    # PhysicsConvert, RagdollSystem
 │   ├── Audio/           # AudioEngine (miniaudio), AudioReverbDsp, AudioReverbLibrary,
 │   │                    # AudioReverbZoneSolver, AudioSystem
 │   ├── Scripting/       # ScriptEngine (Lua+sol2), ScriptBindings, ScriptSystem
 │   ├── BuildSystem/     # PackArchive (.bxpack/zlib), BuildSystem settings and
 │   │                    # staged standalone build, self-test
 │   ├── Editor/          # EditorUI, Viewport, EditorCamera, PropertyWidgets,
 │   │                    # AssetBrowser, AssetPipelinePanel, MaterialPreview,
 │   │                    # TextEditor, ShaderEditor, Console
 │   ├── Reflect/         # Reflection, ComponentRegistry, EngineReflection
 │   ├── Renderer/        # DeferredRenderer, GBuffer, Framebuffer, Shader,
 │   │                    # Mesh/MeshLibrary/MeshImporter, MaterialLibrary,
 │   │                    # InstanceBuffer, BonePaletteBuffer, Skeleton, AnimationClip,
 │   │                    # Texture, Cubemap, AssetRegistry, ShadowMap, ShadowCubemap,
 │   │                    # ReflectionProbeLibrary, LightingSettings, ParticleGPU, LodGPU, ImAnim
 │   ├── Serialization/   # Scene, Property, Material, PostProcess, MeshCache,
 │   │                    # AudioReverbSerializer
 │   ├── Prefab/          # PrefabAsset (.bxp), PrefabSerializer,
 │   │                    # PrefabSystem (runtime), PrefabSelfTest
 │   ├── Particles/       # ParticleSystem — emission schedule and GPU descriptor bridge
 │   ├── Runtime/         # BinaxRuntimeAPI.h (POD C ABI), RuntimePlayer entry,
 │   │                    # player-only camera/viewport
 │   ├── Launcher/        # BinaxLauncher.cpp — thin LoadLibraryW/GetProcAddress template
 │   ├── Utils/           # Log, LogSink, Paths, FileIO, Frustum, AssetPaths
 │   └── main.cpp         # BinaxEditor entry (ImGui, Assimp, project tooling)
 ├── resources/
 │   ├── fonts/           # Editor font + Font Awesome
 │   ├── icons/           # UI icons
 │   ├── imported/        # .bxmesh binary mesh caches
 │   ├── materials/       # .bxmat files
 │   ├── skeletons/       # .bxskel files
 │   ├── animations/      # .bxanim clips
 │   ├── prefabs/         # .bxp assets (created on first save)
 │   ├── lods/            # generated .bxlod LOD chains
 │   ├── input.bxinput    # Starter Input Actions map (loaded at startup)
 │   ├── audioreverb/     # audioreverbzone_*.bxcfg presets
 │   ├── reflection_bakes.bxbake
 │   ├── lighting.bxcfg
 │   └── postprocessing.bxcfg
 ├── shaders/             # GLSL, editable through the built-in Shader Editor
 ├── thirdparty/          # Dependencies (incl. jolt/, assimp/, lua/, sol2/, zlib/)
 ├── assets/              # User content (models, textures, audio, scripts)
 └── CMakeLists.txt
```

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
| Play / Stop physics | F5 |
| Toggle Game / Editor view | F6 |
| Toggle wireframe view | Z |
| Open Shader Editor | F4 |
| Open Cinematics panel | F8 |
| Start / stop camera recording | F9 |
| Play / pause / resume camera take | F10 |
| Stop camera playback | Shift + F10 |
| Open Console | ` (grave) |
| Toggle fullscreen | F11 |
| Exit | Esc |

Ragdoll controls live in the Inspector: Activate Ragdoll / Get Up, Rebuild, Test Hit, Explosion, plus live body count, physics weight and phase.

Audio controls live in the Inspector: Play/Stop, Test Tone, Master volume slider, reverb zone picker.

Script controls live in the Inspector: Reload Script button, live running/error status, auto-extracted Properties section.

## 📸 Screenshots

To be added as the project evolves. Stay tuned!

## 🤝 Contributing

The project is at an early stage, but suggestions and pull requests are welcome. If you find a bug or want to discuss a feature, feel free to open an [issue](https://github.com/atomizr/BinaxEngine/issues).

## 📄 License

Licensed under the MIT License. See [LICENSE](https://github.com/atomizr/BinaxEngine/blob/main/LICENSE).

## 🙏 Acknowledgements

- Jorrit Rouwé and contributors — [Jolt Physics](https://github.com/jrouwe/JoltPhysics), an outstanding multi-core rigid-body engine.
- EnTT — for the elegant ECS architecture.
- Dear ImGui / ImGuizmo — for the powerful and flexible editor tooling.
- ImAnim — for making the editor feel alive.
- imgui-notify — for lightweight toast notifications.
- Font Awesome — for the embedded icon set.
- ImGuiColorTextEdit — for the shader-editor foundation.
- spdlog — for the logging foundation.
- Assimp — for the robust multi-format model and animation importer.
- miniaudio — for the simple and portable audio backend.
- Lua & sol2 — for the fast, embeddable scripting language and its beautiful C++ binding.
- LearnOpenGL and The Book of Shaders — for educational material.

<p align="center">
<i>Made with ❤️ for graphics and game dev.</i>
</p>
