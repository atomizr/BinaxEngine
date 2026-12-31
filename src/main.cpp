#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtc/matrix_inverse.hpp>
#include <entt/entt.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtx/matrix_decompose.hpp>
#include <imgui.h>
#include <imgui_internal.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>
#include <string>
#include <exception>
#include <stdexcept>
#include "Core/Window.h"
#include "Core/Input.h"
#include "Input/InputActions.h"
#include "LOD/LodLibrary.h"
#include "Core/Timer.h"
#include "Core/JobSystem.h"
#include "Utils/Log.h"
#include "Utils/Paths.h"
#include "Assets/AssetSystem.h"
#include "Editor/AssetPipelinePanel.h"
#include "Physics/PhysicsWorld.h"
#include "Physics/PhysicsLayerSettings.h"
#include "Physics/PhysicsSelfTest.h"
#include "Renderer/DeferredRenderer.h"
#include "Renderer/LightingSettings.h"
#include "Renderer/Mesh.h"
#include "Renderer/MeshLibrary.h"
#include "Renderer/MaterialLibrary.h"
#include "Renderer/InstanceBuffer.h"
#include "Renderer/GPULight.h"
#include "Renderer/AssetRegistry.h"
#include "Renderer/im_anim.h"
#include "ECS/Components/Transform.h"
#include "ECS/Components/MeshComponent.h"
#include "ECS/Components/MaterialComponent.h"
#include "ECS/Components/CameraComponent.h"
#include "ECS/Components/NameComponent.h"
#include "ECS/Components/EditorCameraComponent.h"
#include "ECS/Components/SystemEntityTag.h"
#include "ECS/Components/SkyboxComponent.h"
#include "ECS/Components/PostProcessComponent.h"
#include "ECS/Systems/RenderSystem.h"
#include "ECS/Systems/TransformSystem.h"
#include "Editor/EditorUI.h"
#include "ECS/Systems/CharacterControllerSystem.h"
#include "Editor/Viewport.h"
#include "Editor/EditorCamera.h"
#include "Serialization/SceneSerializer.h"
#include "Serialization/MaterialSerializer.h"
#include "Serialization/PostProcessSerializer.h"
#include "Utils/AssetPaths.h"
#include "Reflect/EngineReflection.h"
#include "Prefab/PrefabSelfTest.h"
#include "Assets/AssetSystemSelfTest.h"
#include "Particles/ParticleSystem.h"
#include "ECS/Components/ReflectionProbeComponent.h"
#include "ECS/Components/VolumetricLightShaftComponent.h"
#include "Renderer/ReflectionProbeLibrary.h"
#include "ECS/Systems/AnimationSystem.h"
#include "Physics/RagdollSystem.h"
#include "Renderer/Skeleton.h"
#include "Renderer/AnimationClip.h"
#include "Animation/AnimatorController.h"
#include "Animation/AnimatorControllerSelfTest.h"
#include "Renderer/BonePaletteBuffer.h"
#include "Audio/AudioEngine.h"
#include "Audio/AudioSystem.h"
#include "Audio/AudioReverbLibrary.h"
#include "Core/GameMode.h"
#include "ECS/Components/PlayerCameraComponent.h"
#include "ECS/Systems/PlayerCameraSystem.h"
#include "Scripting/ScriptEngine.h"
#include "Scripting/ScriptSystem.h"
#include "Project/ProjectBrowser.h"
#include "Project/ProjectManager.h"
#include "Project/ProjectLayout.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace
{

    entt::entity CreateEditorCameraEntity(entt::registry &registry, float aspect)
    {
        auto e = registry.create();
        registry.emplace<Binax::NameComponent>(e, "EditorCamera");
        registry.emplace<Binax::Transform>(e,
                                           glm::vec3(0.0f, 1.0f, 3.0f),
                                           glm::quat(1.0f, 0.0f, 0.0f, 0.0f),
                                           glm::vec3(1.0f));
        registry.emplace<Binax::EditorCameraComponent>(e);
        registry.emplace<Binax::CameraComponent>(e,
                                                 Binax::ProjectionType::Perspective,
                                                 45.0f, 0.1f, 100.0f, 5.0f,
                                                 aspect,
                                                 true);
        registry.emplace<Binax::SystemEntityTag>(e);
        return e;
    }

    entt::entity CreateSkyboxEntity(entt::registry &registry)
    {
        auto e = registry.create();
        registry.emplace<Binax::NameComponent>(e, "Skybox");
        registry.emplace<Binax::SkyboxComponent>(e);
        return e;
    }

    void EnsureSkyboxExists(entt::registry &registry)
    {
        auto view = registry.view<Binax::SkyboxComponent>();
        if (view.begin() == view.end())
            CreateSkyboxEntity(registry);
    }

    entt::entity CreatePostProcessCfgEntity(entt::registry &registry)
    {
        auto e = registry.create();
        registry.emplace<Binax::NameComponent>(e, "PostProcessingCfg");
        registry.emplace<Binax::Transform>(e);
        registry.emplace<Binax::PostProcessComponent>(e);
        registry.emplace<Binax::SystemEntityTag>(e);
        return e;
    }

    void EnsurePostProcessCfgExists(entt::registry &registry)
    {
        auto view = registry.view<Binax::PostProcessComponent>();
        if (view.begin() == view.end())
            CreatePostProcessCfgEntity(registry);
    }

    void ApplyGameCameraPose(entt::registry &registry, entt::entity camEntity,
                             Binax::EditorCamera &camera)
    {
        if (camEntity == entt::null || !registry.valid(camEntity) ||
            !registry.any_of<Binax::Transform>(camEntity))
            return;
        const glm::mat4 world =
            Binax::TransformSystem::GetWorldMatrix(registry, camEntity);
        glm::vec3 scale(1.0f), translation(0.0f), skew(0.0f);
        glm::vec4 perspective(0.0f);
        glm::quat rotation(1.0f, 0.0f, 0.0f, 0.0f);
        const bool ok = glm::decompose(world, scale, rotation, translation,
                                       skew, perspective);
        if (!ok ||
            !std::isfinite(translation.x) ||
            !std::isfinite(translation.y) ||
            !std::isfinite(translation.z))
        {
            const auto &tr = registry.get<Binax::Transform>(camEntity);
            camera.SetPosition(tr.Position);
            camera.SetOrientation(tr.Rotation);
            return;
        }
        const float qlen2 = rotation.w * rotation.w + rotation.x * rotation.x +
                            rotation.y * rotation.y + rotation.z * rotation.z;
        camera.SetPosition(translation);
        camera.SetOrientation((qlen2 > 1e-12f)
                                  ? glm::normalize(rotation)
                                  : glm::quat(1.0f, 0.0f, 0.0f, 0.0f));
    }

    Binax::PostProcessSettings GatherPostProcessSettings(entt::registry &registry)
    {
        Binax::PostProcessSettings s;
        s.TonemapMode = static_cast<int>(Binax::TonemapMode::Linear);

        auto view = registry.view<Binax::PostProcessComponent>();
        for (auto e : view)
        {
            const auto &c = view.get<Binax::PostProcessComponent>(e);
            if (!c.Enabled)
                return s;

            s.Enabled = true;
            s.Exposure = c.Exposure;
            s.TonemapMode = static_cast<int>(c.Tonemap);
            s.Contrast = c.Contrast;
            s.Saturation = c.Saturation;
            s.Temperature = c.Temperature;
            s.Tint = c.Tint;
            s.Lift = c.Lift;
            s.Gamma = c.Gamma;
            s.Gain = c.Gain;

            s.BloomEnabled = c.BloomEnabled;
            s.BloomThreshold = c.BloomThreshold;
            s.BloomIntensity = c.BloomIntensity;

            s.SSAOEnabled = c.SSAOEnabled;
            s.SSAORadius = c.SSAORadius;
            s.SSAOIntensity = c.SSAOIntensity;
            s.SSAOBias = c.SSAOBias;
            s.SSAOPower = c.SSAOPower;
            s.SSAOSamples = c.SSAOSamples;

            s.SSREnabled = c.SSREnabled;
            s.SSRMaxDistance = c.SSRMaxDistance;
            s.SSRThickness = c.SSRThickness;
            s.SSRIntensity = c.SSRIntensity;
            s.SSRSteps = c.SSRSteps;
            s.SSRMaxRoughness = c.SSRMaxRoughness;

            s.ContactShadowsEnabled = c.ContactShadowsEnabled;
            s.ContactShadowsDistance = c.ContactShadowsDistance;
            s.ContactShadowsThickness = c.ContactShadowsThickness;
            s.ContactShadowsSteps = c.ContactShadowsSteps;
            s.ContactShadowsStrength = c.ContactShadowsStrength;

            s.VolumetricFogEnabled = c.VolumetricFogEnabled;
            s.VolumetricFogColor = c.VolumetricFogColor;
            s.VolumetricFogIntensity = c.VolumetricFogIntensity;
            s.VolumetricFogDensity = c.VolumetricFogDensity;
            s.VolumetricFogMinHeight = c.VolumetricFogMinHeight;
            s.VolumetricFogMaxHeight = c.VolumetricFogMaxHeight;
            s.VolumetricFogDistance = c.VolumetricFogDistance;
            s.VolumetricFogSteps = c.VolumetricFogSteps;
            s.VolumetricFogBlurIterations = c.VolumetricFogBlurIterations;
            s.VolumetricFogScattering = c.VolumetricFogScattering;
            s.VolumetricFogNoiseEnabled = c.VolumetricFogNoiseEnabled;
            s.VolumetricFogNoiseSpeed = c.VolumetricFogNoiseSpeed;
            s.VolumetricFogNoiseScale = c.VolumetricFogNoiseScale;
            s.VolumetricFogNoiseIntensity = c.VolumetricFogNoiseIntensity;

            s.MotionBlurEnabled = c.MotionBlurEnabled;
            s.MotionBlurStrength = c.MotionBlurStrength;
            s.MotionBlurSamples = c.MotionBlurSamples;

            s.LensDistortionEnabled = c.LensDistortionEnabled;
            s.LensDistortion = c.LensDistortion;
            s.ChromaticAberrationEnabled = c.ChromaticAberrationEnabled;
            s.ChromaticAberration = c.ChromaticAberration;
            s.VignetteEnabled = c.VignetteEnabled;
            s.VignetteIntensity = c.VignetteIntensity;
            s.VignetteSmoothness = c.VignetteSmoothness;
            s.FilmGrainEnabled = c.FilmGrainEnabled;
            s.FilmGrainIntensity = c.FilmGrainIntensity;

            s.FogEnabled = c.FogEnabled;
            s.FogMode = static_cast<int>(c.Fog);
            s.FogColor = c.FogColor;
            s.FogDensity = c.FogDensity;
            s.FogStart = c.FogStart;
            s.FogEnd = c.FogEnd;
            return s;
        }
        return s;
    }

    Binax::SkyboxParams GatherSkyboxParams(entt::registry &registry)
    {
        Binax::SkyboxParams params;
        auto view = registry.view<Binax::SkyboxComponent>();
        for (auto e : view)
        {
            auto &sc = view.get<Binax::SkyboxComponent>(e);
            if (!sc.Enabled)
                return params;

            params.RotationRadians = glm::radians(sc.Rotation);
            params.Brightness = sc.Brightness;

            if (sc.Mode == Binax::SkyboxMode::Procedural)
            {
                params.Procedural = true;
                params.SunDirection = sc.SunDirection;
                params.ZenithColor  = sc.ZenithColor;
                params.HorizonColor = sc.HorizonColor;
                params.GroundColor  = sc.GroundColor;
                params.SunColor     = sc.SunColor;
                params.SunSize      = sc.SunSize;
                params.SunIntensity = sc.SunIntensity;
                params.SunGlow      = sc.SunGlow;
                params.Falloff      = sc.Falloff;
                params.CloudCoverage = sc.CloudCoverage;
                params.CloudDensity  = sc.CloudDensity;
                params.CloudScale    = sc.CloudScale;
                params.CloudSpeed    = sc.CloudSpeed;
                return params;
            }

            std::array<std::string, 6> faces = {
                sc.FacePX, sc.FaceNX,
                sc.FacePY, sc.FaceNY,
                sc.FacePZ, sc.FaceNZ};

            bool complete = true;
            for (const auto &p : faces)
                if (p.empty())
                {
                    complete = false;
                    break;
                }

            if (!complete)
                return params;

            params.CubemapPtr = Binax::AssetRegistry::Get().GetCubemap(faces, true);
            return params;
        }
        return params;
    }

}

int main(int argc, char** argv)
{
    const bool prefabSelfTest =
        argc > 1 && std::strcmp(argv[1], "--selftest-prefabs") == 0;
    const bool assetSelfTest =
        argc > 1 && std::strcmp(argv[1], "--selftest-assets") == 0;
    const bool physicsSelfTest =
        argc > 1 && std::strcmp(argv[1], "--selftest-physics") == 0;
    const bool animatorSelfTest =
        argc > 1 && std::strcmp(argv[1], "--selftest-animator") == 0;
    std::string startupProject;
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "--project") == 0)
        {
            if (i + 1 < argc)
                startupProject = argv[++i];
            break;
        }
        if (std::strncmp(argv[i], "--project=", 10) == 0)
        {
            startupProject = argv[i] + 10;
            break;
        }
    }
#ifdef _WIN32
    if (!prefabSelfTest && !assetSelfTest && !physicsSelfTest && !animatorSelfTest)
    {
        if (HWND hwnd = GetConsoleWindow())
            ShowWindow(hwnd, SW_HIDE);
    }
#endif

    Binax::Log::Init();
    Binax::Reflect::RegisterEngineComponents();
    if (prefabSelfTest)
        return Binax::RunPrefabSelfTest() ? 0 : 1;
    if (assetSelfTest)
        return Binax::RunAssetSystemSelfTest() ? 0 : 1;
    if (physicsSelfTest)
        return Binax::RunPhysicsSelfTest() ? 0 : 1;
    if (animatorSelfTest)
        return Binax::RunAnimatorControllerSelfTest() ? 0 : 1;
    BINAX_LOG_INFO("Binax Engine Starting...");
    Binax::JobSystem::Get().Init();

    int exitCode = 0;
    try
    {
        Binax::Window::Props props;
        props.Title = "Binax Engine";
        props.Width = 1280;
        props.Height = 720;
        props.VSync = true;
        props.Centered = true;

        Binax::Window window(props);
        Binax::Input::SetWindow(window.GetGLFWWindow());

        if (!gladLoadGLLoader((GLADloadproc)glfwGetProcAddress))
        {
            BINAX_LOG_ERROR("Failed to initialize GLAD");
            throw std::runtime_error("Failed to initialize GLAD");
        }

        BINAX_LOG_INFO("OpenGL: {0}",
                       reinterpret_cast<const char *>(glGetString(GL_VERSION)));

        if (!GLAD_GL_ARB_bindless_texture)
        {
            BINAX_LOG_ERROR("GL_ARB_bindless_texture required but not available");
            throw std::runtime_error("Missing required extension: GL_ARB_bindless_texture");
        }
        BINAX_LOG_INFO("ARB_bindless_texture: available");

        if (!GLAD_GL_ARB_shader_draw_parameters)
        {
            BINAX_LOG_ERROR("GL_ARB_shader_draw_parameters required but not available");
            throw std::runtime_error("Missing required extension: GL_ARB_shader_draw_parameters");
        }
        BINAX_LOG_INFO("ARB_shader_draw_parameters: available");

        {
            GLint major = 0, minor = 0;
            glGetIntegerv(GL_MAJOR_VERSION, &major);
            glGetIntegerv(GL_MINOR_VERSION, &minor);
            BINAX_LOG_INFO("Context version: {}.{} (bindless handles as uvec2)",
                           major, minor);
        }

        // The only entry into the editor is an explicit project choice: either
        // --project "<path>.bxproj" or the Binax Project Browser.  The browser
        // and the editor each own their ImGui context, so returning to the
        // browser really closes the project instead of leaving project globals
        // behind in a second editor session.
        std::string pendingProject = startupProject;
        bool showBrowser = pendingProject.empty();
        std::string browserMessage;
        for (;;)
        {
            if (showBrowser)
            {
                window.RestoreWindowed(1280, 720);
                std::string selected;
                {
                    Binax::ProjectBrowser browser(window, browserMessage);
                    selected = browser.Run();
                }
                browserMessage.clear();
                if (selected.empty())
                    break;
                pendingProject = std::move(selected);
            }

            std::string openError;
            if (!Binax::ProjectManager::Get().OpenProject(pendingProject, openError))
            {
                BINAX_LOG_ERROR("ProjectManager: could not open '{}': {}",
                                pendingProject, openError);
                browserMessage = openError;
                pendingProject.clear();
                showBrowser = true;
                continue;
            }
            showBrowser = false;
            pendingProject.clear();
            window.Maximize();
            Binax::InputActions::Get().LoadDefault();
            iam_clip_init();

        Binax::PhysicsLayerSettingsSerializer::Load(
            Binax::PhysicsLayerSettings::Active(),
            Binax::Paths::Resolve(Binax::AssetFiles::kPhysicsLayersFile));

        if (!Binax::PhysicsWorld::Get().Init())
            throw std::runtime_error("Failed to initialize Jolt Physics");

        if (!Binax::AudioEngine::Get().Init())
            BINAX_LOG_WARN("AudioEngine init failed - audio disabled (check output device)");

        if (!Binax::ScriptEngine::Get().Init())
            BINAX_LOG_WARN("ScriptEngine init failed - Lua scripting disabled");

        Binax::Timer timer;
        Binax::DeferredRenderer renderer(props.Width, props.Height);
        Binax::LightingSettings lightingSettings;

        {
            const std::string newPath =
                Binax::Paths::Resolve(Binax::AssetFiles::kLightingFile);
            const std::string oldPath =
                Binax::Paths::Resolve(Binax::AssetFiles::kLegacyShadowsFile);

            std::error_code lec;
            if (std::filesystem::exists(Binax::Paths::FromUtf8(newPath), lec) && !lec)
            {
                Binax::LightingSettingsSerializer::Load(lightingSettings, newPath);
            }
            else if (std::filesystem::exists(Binax::Paths::FromUtf8(oldPath), lec) && !lec)
            {
                Binax::LightingSettingsSerializer::Load(lightingSettings, oldPath);
                Binax::LightingSettingsSerializer::Save(lightingSettings, newPath);
                BINAX_LOG_INFO("Migrated shadows.bxcfg -> lighting.bxcfg");
            }
            else
            {
                BINAX_LOG_INFO("No lighting config found - using defaults");
            }
        }

        {
            auto cube = Binax::Mesh::CreateCube();
            Binax::MeshLibrary::Get().Add("Cube", cube.Vertices, cube.Indices);
            auto quad = Binax::Mesh::CreateFullscreenQuad();
            Binax::MeshLibrary::Get().Add("FullscreenQuad", quad.Vertices, quad.Indices);
            Binax::MeshLibrary::Get().Flush();
            BINAX_LOG_INFO("Built-in meshes registered");
        }

        Binax::MaterialSerializer::LoadAll(
            Binax::MaterialLibrary::Get(),
            Binax::Paths::Resolve(Binax::AssetFiles::kMaterialsDir));

        // Project texture loads are keyed by GUID.  When AssetSystem publishes a
        // newer revision, release the old bindless handle and refresh material
        // bindings so the next frame uses the reimported texture.
        Binax::AssetSystem::Get().SetResourceChangedCallback(
            [](const Binax::AssetGuid& guid, Binax::AssetType type)
            {
                const bool hadCachedTexture =
                    Binax::AssetRegistry::Get().InvalidateAsset(guid);
                if (type == Binax::AssetType::Texture && hadCachedTexture)
                    Binax::MaterialLibrary::Get().RefreshTextureHandles();
            });

        Binax::SkeletonLibrary::Get().LoadAll(
            Binax::Paths::Resolve(Binax::AssetFiles::kSkeletonsDir));

        Binax::AnimationLibrary::Get().LoadAll(
            Binax::Paths::Resolve(Binax::AssetFiles::kAnimationsDir));
        Binax::AnimatorControllerLibrary::Get().LoadAll(
            Binax::Paths::Resolve(Binax::AssetFiles::kControllersDir));

        {
            auto &reverbLib = Binax::AudioReverbLibrary::Get();
            const std::string reverbDir =
                Binax::Paths::Resolve(Binax::AssetFiles::kAudioReverbDir);
            reverbLib.EnsureBuiltins(reverbDir);
            reverbLib.LoadAll(reverbDir);
        }

        entt::registry registry;
        CreateEditorCameraEntity(registry, window.GetAspect());
        BINAX_LOG_INFO("EditorCamera created");

        EnsureSkyboxExists(registry);
        BINAX_LOG_INFO("Skybox entity ensured");
        EnsurePostProcessCfgExists(registry);
        BINAX_LOG_INFO("PostProcessingCfg entity ensured");

        {
            const std::string ppPath =
                Binax::Paths::Resolve(Binax::AssetFiles::kPostProcessFile);
            std::error_code ec;
            if (std::filesystem::exists(Binax::Paths::FromUtf8(ppPath), ec) && !ec)
            {
                if (!Binax::PostProcessSerializer::Load(registry, ppPath))
                    BINAX_LOG_WARN("Post-processing load failed — using defaults");
            }
            else
            {
                BINAX_LOG_INFO("No {} found — using default post-processing",
                               Binax::AssetFiles::kPostProcessFile);
            }
        }

        {
            const std::string levelPath =
                Binax::Paths::Resolve(Binax::AssetFiles::kLevelFile);
            std::error_code ec;
            const bool levelExists =
                std::filesystem::exists(Binax::Paths::FromUtf8(levelPath), ec) && !ec;

            if (levelExists)
            {
                if (Binax::SceneSerializer::Deserialize(registry, levelPath))
                    BINAX_LOG_INFO("Level loaded from disk");
                else
                    BINAX_LOG_WARN("Level load failed — starting empty");
            }
            else
            {
                BINAX_LOG_INFO("No {} found — starting empty", Binax::AssetFiles::kLevelFile);
            }
        }

        EnsureSkyboxExists(registry);
        EnsurePostProcessCfgExists(registry);

        {
            auto &lib = Binax::ReflectionProbeLibrary::Get();
            lib.Clear();

            auto view = registry.view<Binax::ReflectionProbeComponent>();
            uint32_t firstRes = 256;
            bool haveFirst = false;
            for (auto e : view)
            {
                if (!haveFirst)
                {
                    firstRes = view.get<Binax::ReflectionProbeComponent>(e).Resolution;
                    if (firstRes == 0)
                        firstRes = 256;
                    haveFirst = true;
                }
            }

            for (auto e : view)
            {
                auto &rp = view.get<Binax::ReflectionProbeComponent>(e);
                rp.Resolution = firstRes;
                rp.ProbeIndex = lib.Create(firstRes);
                rp.NeedsBake = true;
            }

            const std::string bakePath =
                Binax::Paths::Resolve(Binax::AssetFiles::kReflectionBakesFile);

            uint32_t expectedProbes = 0;
            for (auto e : view)
            {
                (void)e;
                ++expectedProbes;
            }

            if (haveFirst && lib.GetCount() > 0)
            {
                if (lib.LoadFromFile(bakePath))
                {
                    if (lib.GetResolution() == firstRes &&
                        lib.GetCount() == expectedProbes)
                    {
                        for (auto e : view)
                            view.get<Binax::ReflectionProbeComponent>(e).NeedsBake = false;
                        BINAX_LOG_INFO("Reflection probes restored from bake file");
                    }
                    else
                    {
                        lib.RecreateAtResolution(firstRes);
                        BINAX_LOG_INFO("Bake file mismatch, will re-bake");
                    }
                }
            }
        }

        Binax::Viewport viewport(props.Width, props.Height);
        Binax::EditorCamera editorCamera(viewport.GetAspect());
        Binax::EditorUI editorUI(window.GetGLFWWindow(), registry);
        editorUI.SetViewport(&viewport);
        editorUI.SetLightingSettingsPtr(&lightingSettings);

        Binax::FrameRenderData frameData;
        Binax::ParticleFrameData particleFrameData;
        std::vector<Binax::VolumetricLightShaftInstance> shaftInstances;
        shaftInstances.reserve(8);

        editorUI.GetShaderEditor().SetReloadCallback(
            [&renderer](const std::string &)
            {
                renderer.ReloadShaders();
            });

        editorUI.SetPickCallback(
            [&](ImVec2 uv) -> entt::entity
            {
                return Binax::RenderSystem::PickEntityAtUV(
                    frameData,
                    renderer.GetGBuffer(),
                    uv.x, uv.y);
            });
        editorUI.SetSurfacePointCallback(
            [&](ImVec2 uv, glm::vec3& outPoint) -> bool
            {
                return Binax::RenderSystem::GetSurfacePointAtUV(
                    renderer.GetGBuffer(), uv.x, uv.y, outPoint);
            });

        bool vsyncEnabled = props.VSync;
        float smoothedFps = 0.0f;

        editorUI.AddPanelDrawer([&]()
                                {
            if (!editorUI.IsViewportStatsVisible())
                return;

            const bool wantOverlay = editorUI.HasViewport();
            if (wantOverlay)
            {
                const ImVec4 r = editorUI.GetViewportScreenRect();
                ImGui::SetNextWindowPos(
                    ImVec2(r.x + r.z - 290.0f, r.y + 8.0f),
                    ImGuiCond_Always);
                ImGui::SetNextWindowBgAlpha(0.92f);
            }

            ImGui::SetNextWindowSize(ImVec2(280.0f, 420.0f),
                ImGuiCond_FirstUseEver);

            bool open = true;
            ImGui::Begin("Stats", &open, ImGuiWindowFlags_NoCollapse);

            if (wantOverlay)
            {
                ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
            }

            const float dt = timer.GetDelta();
            const float ms = dt * 1000.0f;
            const float instFps = (dt > 1e-6f) ? (1.0f / dt) : 0.0f;
            smoothedFps = (smoothedFps <= 0.0f)
                ? instFps
                : smoothedFps * 0.9f + instFps * 0.1f;

            const float displayFps = iam_tween_float(
                ImGui::GetID("fps_display"),
                ImHashStr("v"),
                smoothedFps,
                0.4f,
                iam_ease_preset(iam_ease_out_cubic),
                iam_policy_crossfade,
                dt);

            ImGui::Text("FPS:        %.1f", displayFps);
            ImGui::Text("Frame time: %.2f ms", ms);

            static float fpsHistory[60] = {};
            static int   fpsOffset = 0;
            fpsHistory[fpsOffset] = smoothedFps;
            fpsOffset = (fpsOffset + 1) % IM_ARRAYSIZE(fpsHistory);
            ImGui::PlotLines("##fps", fpsHistory, IM_ARRAYSIZE(fpsHistory), fpsOffset,
                nullptr, 0.0f, 240.0f, ImVec2(-1, 40));

            const float frameBudget = 16.6f;
            const float currentMs = 1000.0f / std::max(1.0f, smoothedFps);
            const float budget = std::clamp(currentMs / frameBudget, 0.0f, 1.0f);
            const ImU32 barCol = (budget < 0.7f) ? IM_COL32(76, 200, 100, 255)
                               : (budget < 1.0f) ? IM_COL32(255, 200, 60, 255)
                               : IM_COL32(230, 70, 70, 255);
            ImGui::PushStyleColor(ImGuiCol_PlotHistogram, barCol);
            ImGui::ProgressBar(budget, ImVec2(-1, 6), "");
            ImGui::PopStyleColor();

            ImGui::Separator();
            if (ImGui::Checkbox("VSync", &vsyncEnabled))
                window.SetVSync(vsyncEnabled);

            bool gpuCull = renderer.IsFrustumCullingEnabled();
            if (ImGui::Checkbox("GPU Frustum Culling", &gpuCull))
                renderer.SetFrustumCullingEnabled(gpuCull);
            if (!renderer.IsFrustumCullingAvailable())
                ImGui::TextDisabled("  (compute shader unavailable)");
            bool gpuOcclusion = renderer.IsOcclusionCullingEnabled();
            if (ImGui::Checkbox("GPU Occlusion Culling", &gpuOcclusion))
                renderer.SetOcclusionCullingEnabled(gpuOcclusion);
            if (!renderer.IsOcclusionCullingAvailable())
                ImGui::TextDisabled("  (HZB shader unavailable)");

            ImGui::Separator();
            const Binax::FrameStats& s = renderer.GetFrameStats();
            ImGui::Text("Draw calls: %u", s.DrawCalls);
            ImGui::Text("Vertices:   %u", s.Vertices);
            ImGui::Text("Triangles:  %u", s.Triangles);

            {
                auto& jobs = Binax::JobSystem::Get();
                static int s_AnimWorkers = -1;
                if (s_AnimWorkers < 0)
                    s_AnimWorkers = (int)jobs.GetWorkerCount();
                ImGui::SetNextItemWidth(140.0f);
                ImGui::SliderInt("Anim Workers", &s_AnimWorkers, 0, (int)jobs.GetMaxWorkers());
                if (ImGui::IsItemDeactivatedAfterEdit())
                    jobs.SetWorkerCount((uint32_t)s_AnimWorkers);
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Worker threads for skeletal animation\n"
                                      "0 = single-threaded (main only)");
            }

            if (s.GpuCulling)
            {
                const uint32_t total = Binax::InstanceBuffer::Get().GetCount();
                ImGui::Text("Visible:    %u (GPU)", s.VisibleInstances);
                ImGui::Text("Culled:     %u",
                    total > s.VisibleInstances ? total - s.VisibleInstances : 0u);
            }

            ImGui::Text("TAA:        %s", s.TaaActive ? "on" : "off");
            ImGui::Text("PostFX:     %s", s.PostFXActive ? "on" : "off");

            ImGui::Separator();
            ImGui::Text("View:       %s",
                Binax::GameMode::IsActive() ? "GAME (F6)" : "editor (F6)");
            ImGui::Text("Physics:    %s",
                Binax::PhysicsWorld::Get().IsSimulating() ? "PLAY (F5)" : "edit (F5)");
            ImGui::Text("Bodies:     %u", Binax::PhysicsWorld::Get().GetBodyCount());
            ImGui::Text("Step time:  %.2f ms", Binax::PhysicsWorld::Get().GetLastStepMs());

            ImGui::Separator();
            ImGui::Text("Lua:        %u running, %u failed",
                Binax::ScriptSystem::GetRunningCount(),
                Binax::ScriptSystem::GetFailedCount());
            ImGui::Text("Script time: %.2f ms", Binax::ScriptSystem::GetLastUpdateMs());

            {
                bool autoReload = Binax::ScriptSystem::IsAutoReloadEnabled();
                if (ImGui::Checkbox("Lua Auto Hot-Reload", &autoReload))
                    Binax::ScriptSystem::SetAutoReload(autoReload);
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Watch .bxlua files on disk and restart changed scripts during Play\n"
                                      "Check runs every 0.5 s, inspector values are preserved");
            }

            ImGui::Separator();
            ImGui::Text("Audio:      %s",
                Binax::AudioEngine::Get().IsInitialized() ? "on" : "off");
            ImGui::Text("Sounds:     %u", Binax::AudioEngine::Get().GetSoundCount());

            ImGui::Separator();
            ImGui::Text("Meshes:     %u", Binax::MeshLibrary::Get().GetMeshCount());
            ImGui::Text("Materials:  %u", Binax::MaterialLibrary::Get().GetMaterialCount());
            ImGui::Text("Instances:  %u", Binax::InstanceBuffer::Get().GetCount());
            ImGui::Text("Transparent:%u", (uint32_t)frameData.TransparentInstances.size());
            {
                const auto& fs = renderer.GetFrameStats();
                ImGui::Text("Particles:  %u emitters / %u slots",
                            fs.ParticleEmitters, fs.ParticleCapacity);
                ImGui::Text("Particles+: %u spawned / frame", fs.ParticlesSpawned);
            }

            ImGui::End();
            if (!open)
                editorUI.SetViewportStatsVisible(false); });

        std::vector<Binax::GPULight> collectedLights;
        collectedLights.reserve(Binax::kMaxLights);

        glClearColor(0.08f, 0.08f, 0.10f, 1.0f);

        bool backToBrowser = false;
        while (!window.ShouldClose() && !backToBrowser)
        {
            timer.Update();
            float delta = timer.GetDelta();
            Binax::AssetSystem::Get().Tick(delta);

            iam_update_begin_frame();
            iam_clip_update(delta);

            Binax::Input::Update();
            window.Update();
            Binax::InputActions::Get().Update();

            if (Binax::Input::IsKeyJustPressed(GLFW_KEY_F11))
                window.ToggleFullscreen();

            editorUI.SyncViewportSize();
            const float vpAspect = viewport.GetAspect();
            editorCamera.OnResize(vpAspect);

            {
                glm::vec2 vpSize = viewport.GetSize();
                uint32_t vpW = (uint32_t)vpSize.x;
                uint32_t vpH = (uint32_t)vpSize.y;
                if (vpW > 0 && vpH > 0 &&
                    (vpW != renderer.GetGBuffer().GetWidth() ||
                     vpH != renderer.GetGBuffer().GetHeight()))
                {
                    renderer.Resize(vpW, vpH);
                }
            }

            if (Binax::Input::IsKeyJustPressed(GLFW_KEY_ESCAPE) &&
                !ImGui::GetIO().WantTextInput)
            {
                if (Binax::GameMode::IsActive())
                    Binax::GameMode::SetActive(false);
                else
                    window.SetShouldClose(true);
            }

            if (Binax::Input::IsKeyJustPressed(GLFW_KEY_F6) &&
                !ImGui::GetIO().WantTextInput)
            {
                if (Binax::GameMode::IsActive())
                {
                    Binax::GameMode::SetActive(false);
                }
                else if (Binax::GameMode::HasCamera(registry))
                {
                    Binax::GameMode::SetActive(true);
                    if (!Binax::PhysicsWorld::Get().IsSimulating())
                        Binax::PhysicsWorld::Get().StartSimulation(registry);
                }
                else
                {
                    BINAX_LOG_WARN("GameMode: create a Player Camera first "
                                   "(+ New -> Player Camera)");
                }
            }

            Binax::PlayerCameraSystem::Update(registry, delta);

            if (Binax::GameMode::ConsumeEntered() || Binax::GameMode::ConsumeExited())
                renderer.ResetTAAHistory();

            auto cameraView = registry.view<Binax::Transform,
                                            Binax::EditorCameraComponent,
                                            Binax::CameraComponent>();
            if (cameraView.begin() == cameraView.end())
            {
                BINAX_LOG_ERROR("EditorCamera missing! Recreating...");
                CreateEditorCameraEntity(registry, vpAspect);
                cameraView = registry.view<Binax::Transform,
                                           Binax::EditorCameraComponent,
                                           Binax::CameraComponent>();
            }

            Binax::FXAAParams frameFXAA{};
            Binax::TAAParams frameTAA{};

            bool gameMode = Binax::GameMode::IsActive();
            if (gameMode && !Binax::GameMode::HasCamera(registry))
            {
                BINAX_LOG_WARN("GameMode: PlayerCamera disappeared - back to editor view");
                Binax::GameMode::SetActive(false);
                gameMode = false;
            }

            if (gameMode)
            {
                const entt::entity playerCam = Binax::GameMode::FindCameraEntity(registry);
                auto &pcam = registry.get<Binax::CameraComponent>(playerCam);
                pcam.AspectRatio = vpAspect;
                ApplyGameCameraPose(registry, playerCam, editorCamera);
                editorCamera.SetFOV(pcam.FOV);
                editorCamera.SetNearFar(pcam.NearPlane, pcam.FarPlane);
                frameFXAA.Enabled = pcam.FXAAEnabled;
                frameFXAA.EdgeThreshold = pcam.FXAAEdgeThreshold;
                frameFXAA.EdgeThresholdMin = pcam.FXAAEdgeThresholdMin;
                frameFXAA.SubpixelBlending = pcam.FXAASubpixelBlending;
                frameTAA.Enabled = pcam.TAAEnabled;
                frameTAA.HistoryWeight = pcam.TAAHistoryWeight;
            }
            else
            {
                for (auto entity : cameraView)
                {
                    auto &transform = cameraView.get<Binax::Transform>(entity);
                    auto &editorCamComp = cameraView.get<Binax::EditorCameraComponent>(entity);
                    auto &camComp = cameraView.get<Binax::CameraComponent>(entity);
                    camComp.AspectRatio = vpAspect;

                    editorCamera.SetPosition(transform.Position);
                    editorCamera.SetOrientation(transform.Rotation);
                    editorCamera.SetFOV(camComp.FOV);
                    editorCamera.SetNearFar(camComp.NearPlane, camComp.FarPlane);
                    editorCamera.SetMoveSpeed(editorCamComp.MoveSpeed);
                    editorCamera.SetRotationSpeed(editorCamComp.RotationSpeed);
                    editorCamera.SetSpeedMultiplier(editorCamComp.SpeedMultiplier);

                    frameFXAA.Enabled = camComp.FXAAEnabled;
                    frameFXAA.EdgeThreshold = camComp.FXAAEdgeThreshold;
                    frameFXAA.EdgeThresholdMin = camComp.FXAAEdgeThresholdMin;
                    frameFXAA.SubpixelBlending = camComp.FXAASubpixelBlending;
                    frameTAA.Enabled = camComp.TAAEnabled;
                    frameTAA.HistoryWeight = camComp.TAAHistoryWeight;
                    break;
                }
            }

            editorCamera.SetMouseOver(!gameMode && editorUI.IsViewportHovered());
            editorCamera.SetGizmoActive(!gameMode && editorUI.IsGizmoUsing());

            if (!gameMode)
            {
                editorCamera.Update(delta);
                for (auto entity : cameraView)
                {
                    auto &transform = cameraView.get<Binax::Transform>(entity);
                    transform.Position = editorCamera.GetPosition();
                    transform.Rotation = editorCamera.GetOrientation();
                    break;
                }
            }
            else
            {
                editorCamera.RefreshMatrices();
            }

            editorUI.SetCameraMatrices(editorCamera.GetViewMatrix(),
                                       editorCamera.GetProjectionMatrix());

            {
                static glm::vec3 s_PrevListenerPos = editorCamera.GetPosition();
                static bool s_HasPrevListener = false;

                const glm::vec3 listenerPos = editorCamera.GetPosition();
                const glm::quat listenerRot = editorCamera.GetOrientation();
                const glm::vec3 listenerFwd = listenerRot * glm::vec3(0.0f, 0.0f, -1.0f);
                const glm::vec3 listenerUp = listenerRot * glm::vec3(0.0f, 1.0f, 0.0f);

                glm::vec3 listenerVel(0.0f);
                if (s_HasPrevListener && delta > 1e-5f)
                {
                    listenerVel = (listenerPos - s_PrevListenerPos) / delta;
                    const float speed = glm::length(listenerVel);
                    if (speed > 100.0f)
                        listenerVel *= 100.0f / speed;
                }
                s_PrevListenerPos = listenerPos;
                s_HasPrevListener = true;

                Binax::AudioEngine::Get().UpdateListener(
                    listenerPos, listenerFwd, listenerUp, listenerVel);
            }

            if (editorUI.ConsumeCameraTeleported() ||
                editorCamera.ConsumeMotionStarted() ||
                editorCamera.ConsumeMotionStopped())
            {
                renderer.ResetTAAHistory();
            }

            renderer.SetTAAEnabled(frameTAA.Enabled);
            renderer.ClearGBuffer();

            if (Binax::Input::IsKeyJustPressed(GLFW_KEY_F5) && !ImGui::GetIO().WantTextInput)
            {
                if (Binax::PhysicsWorld::Get().IsSimulating())
                    Binax::PhysicsWorld::Get().StopSimulation(registry);
                else
                    Binax::PhysicsWorld::Get().StartSimulation(registry);
                renderer.ResetTAAHistory();
            }

            Binax::ScriptSystem::Update(registry, delta);
            Binax::CharacterControllerSystem::Update(registry, delta);
            Binax::PhysicsWorld::Get().Step(registry, delta);
            Binax::AnimationSystem::Update(
                registry, delta, Binax::PhysicsWorld::Get().IsSimulating());
            Binax::RagdollSystem::Update(registry, delta);
            Binax::TransformSystem::UpdateWorldTransforms(registry);
            if (gameMode)
            {
                const entt::entity playerCam = Binax::GameMode::FindCameraEntity(registry);
                if (playerCam != entt::null)
                {
                    ApplyGameCameraPose(registry, playerCam, editorCamera);
                    editorCamera.RefreshMatrices();
                    editorUI.SetCameraMatrices(editorCamera.GetViewMatrix(),
                                               editorCamera.GetProjectionMatrix());
                }
            }

            Binax::AudioSystem::Update(registry, delta);

            Binax::RenderSystem::BuildFrameData(registry, frameData);
            Binax::InstanceBuffer::Get().Upload(frameData.Instances);
            Binax::ParticleSystem::BuildFrameData(registry, delta,
                                                   particleFrameData);

            collectedLights.clear();
            Binax::RenderSystem::CollectLights(registry, collectedLights);

            Binax::SkyboxParams skyboxParams = GatherSkyboxParams(registry);
            Binax::PostProcessSettings postSettings =
                GatherPostProcessSettings(registry);
            postSettings.AmbientColor = lightingSettings.AmbientColor;
            postSettings.AmbientIntensity = lightingSettings.AmbientIntensity;

            renderer.RenderShadowPass(frameData,
                                      editorCamera.GetViewMatrix(),
                                      editorCamera.GetProjectionMatrix(),
                                      collectedLights,
                                      lightingSettings);

            {
                static float probeTimer = 0.0f;
                probeTimer += delta;
                auto probeView = registry.view<Binax::Transform,
                                               Binax::ReflectionProbeComponent>();

                renderer.SetAmbientLight(lightingSettings.AmbientColor,
                                         lightingSettings.AmbientIntensity);

                static glm::vec3 s_LastProbeAmbient(-1.0f);
                static float s_LastProbeAmbientInt = -1.0f;
                if (s_LastProbeAmbient != lightingSettings.AmbientColor ||
                    s_LastProbeAmbientInt != lightingSettings.AmbientIntensity)
                {
                    s_LastProbeAmbient = lightingSettings.AmbientColor;
                    s_LastProbeAmbientInt = lightingSettings.AmbientIntensity;
                    for (auto pe : probeView)
                        probeView.get<Binax::ReflectionProbeComponent>(pe).NeedsBake = true;
                }

                for (auto pe : probeView)
                {
                    auto &rpc = probeView.get<Binax::ReflectionProbeComponent>(pe);
                    const auto &ptr = probeView.get<Binax::Transform>(pe);

                    bool shouldBake = rpc.NeedsBake ||
                                      (rpc.Realtime && probeTimer >= 1.0f);
                    if (shouldBake && rpc.ProbeIndex > 0)
                    {
                        renderer.BakeReflectionProbe(
                            rpc.ProbeIndex,
                            ptr.Position,
                            rpc.BoxExtents,
                            frameData,
                            collectedLights,
                            skyboxParams,
                            rpc.ReflectSkybox);
                        rpc.NeedsBake = false;
                    }
                }

                if (probeTimer >= 1.0f)
                    probeTimer = 0.0f;

                if (editorUI.ConsumePendingSaveProbes())
                {
                    const std::string bakePath =
                        Binax::Paths::Resolve(Binax::AssetFiles::kReflectionBakesFile);
                    if (Binax::ReflectionProbeLibrary::Get().SaveToFile(bakePath))
                        BINAX_LOG_INFO("Baked reflections saved to '{}'", bakePath);
                    else
                        BINAX_LOG_WARN("Failed to save baked reflections");
                }
            }

            renderer.GeometryPass(frameData,
                                  editorCamera.GetViewMatrix(),
                                  editorCamera.GetProjectionMatrix());

            renderer.DecalPass(frameData,
                               editorCamera.GetViewMatrix(),
                               editorCamera.GetProjectionMatrix());

            {
                const auto &selSet = editorUI.GetSelectedEntities();
                std::vector<entt::entity> selVec(selSet.begin(), selSet.end());
                renderer.RenderOutlinePass(
                    frameData,
                    selVec,
                    editorCamera.GetViewMatrix(),
                    editorCamera.GetProjectionMatrix(),
                    (uint32_t)viewport.GetSize().x,
                    (uint32_t)viewport.GetSize().y);
            }

            Binax::RenderSystem::CollectVolumetricLightShafts(registry, collectedLights, shaftInstances);
            renderer.RenderVolumetricLightShafts(frameData,
                                                 shaftInstances,
                                                 editorCamera.GetPosition(),
                                                 editorCamera.GetViewMatrix(),
                                                 editorCamera.GetProjectionMatrix(),
                                                 timer.GetElapsed());

            renderer.LightingPass(collectedLights,
                                  editorCamera.GetPosition(),
                                  editorCamera.GetViewMatrix(),
                                  editorCamera.GetProjectionMatrix(),
                                  skyboxParams,
                                  viewport.GetFBO(),
                                  (uint32_t)viewport.GetSize().x,
                                  (uint32_t)viewport.GetSize().y,
                                  frameFXAA,
                                  frameTAA,
                                  postSettings,
                                  timer.GetElapsed(),
                                  frameData,
                                  particleFrameData);

            if (editorUI.IsWireframeMode())
            {
                renderer.RenderWireframeOverlay(
                    frameData,
                    editorCamera.GetViewMatrix(),
                    editorCamera.GetProjectionMatrix(),
                    viewport.GetFBO(),
                    (uint32_t)viewport.GetSize().x,
                    (uint32_t)viewport.GetSize().y,
                    editorUI.GetWireframeColor(),
                    editorUI.GetWireframeOpacity());
            }

            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            glViewport(0, 0, window.GetWidth(), window.GetHeight());
            glClear(GL_COLOR_BUFFER_BIT);

            editorUI.Draw();

            static float animGcTimer = 0.0f;
            if ((animGcTimer += delta) > 1.0f)
            {
                iam_gc(600);
                iam_clip_gc(600);
                animGcTimer = 0.0f;
            }

            window.SwapBuffers();
            if (editorUI.ConsumeReturnToProjectBrowser())
            {
                // EditorUI::SaveLayout runs in its destructor as well, before
                // the project-global paths and ImGui context disappear.
                backToBrowser = true;
            }
        }

        editorUI.SaveLayout();
        BINAX_LOG_INFO("Shutting down...");
        Binax::ScriptSystem::Reset(registry);
        Binax::ScriptEngine::Get().Shutdown();
        Binax::RagdollSystem::Shutdown();
        Binax::PhysicsWorld::Get().Shutdown();
        Binax::AudioEngine::Get().Shutdown();
        Binax::AudioReverbLibrary::Get().Clear();
        Binax::InstanceBuffer::Get().Clear();
        Binax::InstanceBuffer::GetTransparent().Clear();
        Binax::BonePaletteBuffer::Get().Clear();
        Binax::SkeletonLibrary::Get().Clear();
        Binax::AnimationLibrary::Get().Clear();
        Binax::AnimatorControllerLibrary::Get().Clear();
        Binax::ProjectManager::Get().CloseProject();
        Binax::AssetRegistry::Get().Clear();
        Binax::MaterialLibrary::Get().Clear();

        {
            auto &lib = Binax::ReflectionProbeLibrary::Get();
            if (lib.GetCount() > 0)
            {
                const std::string bakePath =
                    Binax::Paths::Resolve(Binax::AssetFiles::kReflectionBakesFile);
                lib.SaveToFile(bakePath);
            }
            lib.Clear();
        }

        Binax::LodLibrary::Get().Clear();
        Binax::MeshLibrary::Get().Clear();
        iam_clip_shutdown();

        if (backToBrowser && !window.ShouldClose())
        {
            showBrowser = true;
            continue;
        }
        break;
        } // for (;;) project sessions
    }
    catch (const std::exception &e)
    {
        BINAX_LOG_ERROR("Exception: {0}", e.what());
        exitCode = 1;
    }

    Binax::JobSystem::Get().Shutdown();
    glfwTerminate();
    return exitCode;
}

#ifdef _WIN32
// The editor is linked as a GUI-subsystem application so launching it does not
// create a cmd window.  Keep the normal main() entry point for tests/tools and
// forward the process arguments from the Windows entry point.
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int)
{
    return main(__argc, __argv);
}
#endif
