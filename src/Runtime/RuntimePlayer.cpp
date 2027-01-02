// Standalone player implementation.  This translation unit is only compiled
// into BinaxRuntime: it never includes Dear ImGui, Assimp, editor panels or
// project/import tooling.  The launcher reaches it through BinaxRunPlayer.

#include "Runtime/BinaxRuntimeAPI.h"

#include "Runtime/PlayerCamera.h"
#include "Runtime/PlayerViewport.h"

#include "BuildSystem/BuildSystem.h"
#include "BuildSystem/PackArchive.h"

#ifdef _WIN32
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#endif
#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtx/matrix_decompose.hpp>
#include <entt/entt.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "Core/GameMode.h"
#include "Core/Input.h"
#include "Core/JobSystem.h"
#include "Core/Timer.h"
#include "Core/Window.h"
// DeferredRenderer must be parsed before ECS/Systems/RenderSystem.h: the two
// headers form an include cycle and RenderSystem defines FrameRenderData.
#include "Renderer/DeferredRenderer.h"
#include "ECS/Components/CameraComponent.h"
#include "ECS/Components/EditorCameraComponent.h"
#include "ECS/Components/MeshComponent.h"
#include "ECS/Components/NameComponent.h"
#include "ECS/Components/ParentComponent.h"
#include "ECS/Components/PlayerCameraComponent.h"
#include "ECS/Components/PostProcessComponent.h"
#include "ECS/Components/ReflectionProbeComponent.h"
#include "ECS/Components/SkyboxComponent.h"
#include "ECS/Components/SystemEntityTag.h"
#include "ECS/Components/Transform.h"
#include "ECS/Components/VolumetricLightShaftComponent.h"
#include "ECS/Systems/AnimationSystem.h"
#include "ECS/Systems/CharacterControllerSystem.h"
#include "ECS/Systems/PlayerCameraSystem.h"
#include "ECS/Systems/RenderSystem.h"
#include "ECS/Systems/TransformSystem.h"
#include "Animation/AnimatorController.h"
#include "Animation/CameraCinematics.h"
#include "Audio/AudioEngine.h"
#include "Audio/AudioReverbLibrary.h"
#include "Audio/AudioSystem.h"
#include "Input/InputActions.h"
#include "LOD/LodLibrary.h"
#include "Particles/ParticleSystem.h"
#include "Physics/PhysicsLayerSettings.h"
#include "Physics/PhysicsWorld.h"
#include "Physics/RagdollSystem.h"
#include "Reflect/EngineReflection.h"
#include "Renderer/AnimationClip.h"
#include "Renderer/AssetRegistry.h"
#include "Renderer/BonePaletteBuffer.h"
#include "Renderer/DeferredRenderer.h"
#include "Renderer/InstanceBuffer.h"
#include "Renderer/LightingSettings.h"
#include "Renderer/MaterialLibrary.h"
#include "Renderer/Mesh.h"
#include "Renderer/MeshLibrary.h"
#include "Renderer/ReflectionProbeLibrary.h"
#include "Renderer/Skeleton.h"
#include "Scripting/ScriptEngine.h"
#include "Scripting/ScriptSystem.h"
#include "Serialization/MaterialSerializer.h"
#include "Serialization/PostProcessSerializer.h"
#include "Serialization/SceneSerializer.h"
#include "Utils/AssetPaths.h"
#include "Utils/Log.h"
#include "Utils/Paths.h"
#include "Renderer/im_anim.h"
#include "UI/UISystem.h"

namespace
{
namespace fs = std::filesystem;

entt::entity CreateFallbackCamera(entt::registry& registry, float aspect)
{
    auto entity = registry.create();
    registry.emplace<Binax::NameComponent>(entity, "PlayerStartupCamera");
    registry.emplace<Binax::Transform>(
        entity, glm::vec3(0.0f, 1.0f, 3.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f), glm::vec3(1.0f));
    registry.emplace<Binax::EditorCameraComponent>(entity);
    registry.emplace<Binax::CameraComponent>(
        entity, Binax::ProjectionType::Perspective, 45.0f, 0.1f, 100.0f, 5.0f,
        aspect, true);
    registry.emplace<Binax::SystemEntityTag>(entity);
    return entity;
}

entt::entity CreateSkyboxEntity(entt::registry& registry)
{
    auto entity = registry.create();
    registry.emplace<Binax::NameComponent>(entity, "Skybox");
    registry.emplace<Binax::SkyboxComponent>(entity);
    return entity;
}

void EnsureSkyboxExists(entt::registry& registry)
{
    auto view = registry.view<Binax::SkyboxComponent>();
    if (view.begin() == view.end())
        CreateSkyboxEntity(registry);
}

entt::entity CreatePostProcessEntity(entt::registry& registry)
{
    auto entity = registry.create();
    registry.emplace<Binax::NameComponent>(entity, "PostProcessingCfg");
    registry.emplace<Binax::Transform>(entity);
    registry.emplace<Binax::PostProcessComponent>(entity);
    registry.emplace<Binax::SystemEntityTag>(entity);
    return entity;
}

void EnsurePostProcessExists(entt::registry& registry)
{
    auto view = registry.view<Binax::PostProcessComponent>();
    if (view.begin() == view.end())
        CreatePostProcessEntity(registry);
}

void ApplyGameCameraPose(entt::registry& registry, entt::entity entity,
                         Binax::PlayerCamera& camera)
{
    if (entity == entt::null || !registry.valid(entity) ||
        !registry.any_of<Binax::Transform>(entity))
        return;
    const glm::mat4 world = Binax::TransformSystem::GetWorldMatrix(registry, entity);
    glm::vec3 scale(1.0f), translation(0.0f), skew(0.0f);
    glm::vec4 perspective(0.0f);
    glm::quat rotation(1.0f, 0.0f, 0.0f, 0.0f);
    if (glm::decompose(world, scale, rotation, translation, skew, perspective) &&
        std::isfinite(translation.x) && std::isfinite(translation.y) &&
        std::isfinite(translation.z))
    {
        const float lengthSquared = glm::dot(rotation, rotation);
        camera.SetPosition(translation);
        camera.SetOrientation(lengthSquared > 1e-12f
                                  ? glm::normalize(rotation)
                                  : glm::quat(1.0f, 0.0f, 0.0f, 0.0f));
    }
    else if (const auto* transform = registry.try_get<Binax::Transform>(entity))
    {
        camera.SetPosition(transform->Position);
        camera.SetOrientation(transform->Rotation);
    }
}

void SetCameraWorldPose(entt::registry& registry, entt::entity entity,
                        const Binax::CameraPose& pose)
{
    if (entity == entt::null || !registry.valid(entity))
        return;
    auto* transform = registry.try_get<Binax::Transform>(entity);
    if (!transform)
        return;

    glm::quat worldRotation = glm::length(pose.Rotation) > 1e-8f
        ? glm::normalize(pose.Rotation)
        : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    glm::vec3 localPosition = pose.Position;
    glm::quat localRotation = worldRotation;
    if (const auto* parent = registry.try_get<Binax::ParentComponent>(entity))
    {
        if (parent->Parent != entt::null && parent->Parent != entity &&
            registry.valid(parent->Parent) &&
            registry.any_of<Binax::Transform>(parent->Parent))
        {
            const glm::mat4 parentWorld =
                Binax::TransformSystem::GetWorldMatrix(registry, parent->Parent);
            glm::vec3 scale(1.0f), translation(0.0f), skew(0.0f);
            glm::vec4 perspective(0.0f);
            glm::quat parentRotation(1.0f, 0.0f, 0.0f, 0.0f);
            if (glm::decompose(parentWorld, scale, parentRotation, translation,
                               skew, perspective))
            {
                const glm::vec4 parentPosition =
                    glm::inverse(parentWorld) * glm::vec4(pose.Position, 1.0f);
                if (std::isfinite(parentPosition.w) &&
                    std::abs(parentPosition.w) > 1e-8f)
                    localPosition = glm::vec3(parentPosition) / parentPosition.w;
                if (glm::length(parentRotation) > 1e-8f)
                {
                    localRotation = glm::normalize(
                        glm::conjugate(glm::normalize(parentRotation)) * worldRotation);
                }
            }
        }
    }
    transform->Position = localPosition;
    transform->Rotation = localRotation;
    if (auto* camera = registry.try_get<Binax::CameraComponent>(entity))
    {
        camera->FOV = glm::clamp(pose.FOV, 1.0f, 179.0f);
        camera->NearPlane = std::max(pose.NearPlane, 0.001f);
        camera->FarPlane = std::max(pose.FarPlane, camera->NearPlane + 0.1f);
    }
    if (auto* playerCamera = registry.try_get<Binax::PlayerCameraComponent>(entity))
    {
        playerCamera->Initialized = false;
        playerCamera->HasPrevMouse = false;
    }
}

void ApplyCinematicPose(entt::registry& registry, entt::entity fallbackCamera,
                        entt::entity playerCamera, Binax::PlayerCamera& camera,
                        const Binax::CameraPose& pose)
{
    entt::entity target = fallbackCamera;
    if (playerCamera != entt::null)
        target = playerCamera;
    SetCameraWorldPose(registry, target, pose);
    camera.SetPosition(pose.Position);
    camera.SetOrientation(pose.Rotation);
    camera.SetFOV(pose.FOV);
    camera.SetNearFar(pose.NearPlane, pose.FarPlane);
    camera.RefreshMatrices();
}

Binax::PostProcessSettings GatherPostProcessSettings(entt::registry& registry)
{
    Binax::PostProcessSettings post;
    post.TonemapMode = static_cast<int>(Binax::TonemapMode::Linear);
    auto view = registry.view<Binax::PostProcessComponent>();
    for (auto entity : view)
    {
        const auto& c = view.get<Binax::PostProcessComponent>(entity);
        if (!c.Enabled)
            return post;
        post.Enabled = true;
        post.Exposure = c.Exposure;
        post.TonemapMode = static_cast<int>(c.Tonemap);
        post.Contrast = c.Contrast;
        post.Saturation = c.Saturation;
        post.Temperature = c.Temperature;
        post.Tint = c.Tint;
        post.Lift = c.Lift;
        post.Gamma = c.Gamma;
        post.Gain = c.Gain;
        post.BloomEnabled = c.BloomEnabled;
        post.BloomThreshold = c.BloomThreshold;
        post.BloomIntensity = c.BloomIntensity;
        post.SSAOEnabled = c.SSAOEnabled;
        post.SSAORadius = c.SSAORadius;
        post.SSAOIntensity = c.SSAOIntensity;
        post.SSAOBias = c.SSAOBias;
        post.SSAOPower = c.SSAOPower;
        post.SSAOSamples = c.SSAOSamples;
        post.SSREnabled = c.SSREnabled;
        post.SSRMaxDistance = c.SSRMaxDistance;
        post.SSRThickness = c.SSRThickness;
        post.SSRIntensity = c.SSRIntensity;
        post.SSRSteps = c.SSRSteps;
        post.SSRMaxRoughness = c.SSRMaxRoughness;
        post.ContactShadowsEnabled = c.ContactShadowsEnabled;
        post.ContactShadowsDistance = c.ContactShadowsDistance;
        post.ContactShadowsThickness = c.ContactShadowsThickness;
        post.ContactShadowsSteps = c.ContactShadowsSteps;
        post.ContactShadowsStrength = c.ContactShadowsStrength;
        post.VolumetricFogEnabled = c.VolumetricFogEnabled;
        post.VolumetricFogColor = c.VolumetricFogColor;
        post.VolumetricFogIntensity = c.VolumetricFogIntensity;
        post.VolumetricFogDensity = c.VolumetricFogDensity;
        post.VolumetricFogMinHeight = c.VolumetricFogMinHeight;
        post.VolumetricFogMaxHeight = c.VolumetricFogMaxHeight;
        post.VolumetricFogDistance = c.VolumetricFogDistance;
        post.VolumetricFogSteps = c.VolumetricFogSteps;
        post.VolumetricFogBlurIterations = c.VolumetricFogBlurIterations;
        post.VolumetricFogScattering = c.VolumetricFogScattering;
        post.VolumetricFogNoiseEnabled = c.VolumetricFogNoiseEnabled;
        post.VolumetricFogNoiseSpeed = c.VolumetricFogNoiseSpeed;
        post.VolumetricFogNoiseScale = c.VolumetricFogNoiseScale;
        post.VolumetricFogNoiseIntensity = c.VolumetricFogNoiseIntensity;
        post.MotionBlurEnabled = c.MotionBlurEnabled;
        post.MotionBlurStrength = c.MotionBlurStrength;
        post.MotionBlurSamples = c.MotionBlurSamples;
        post.LensDistortionEnabled = c.LensDistortionEnabled;
        post.LensDistortion = c.LensDistortion;
        post.ChromaticAberrationEnabled = c.ChromaticAberrationEnabled;
        post.ChromaticAberration = c.ChromaticAberration;
        post.VignetteEnabled = c.VignetteEnabled;
        post.VignetteIntensity = c.VignetteIntensity;
        post.VignetteSmoothness = c.VignetteSmoothness;
        post.FilmGrainEnabled = c.FilmGrainEnabled;
        post.FilmGrainIntensity = c.FilmGrainIntensity;
        post.FogEnabled = c.FogEnabled;
        post.FogMode = static_cast<int>(c.Fog);
        post.FogColor = c.FogColor;
        post.FogDensity = c.FogDensity;
        post.FogStart = c.FogStart;
        post.FogEnd = c.FogEnd;
        return post;
    }
    return post;
}

Binax::SkyboxParams GatherSkyboxParams(entt::registry& registry)
{
    Binax::SkyboxParams params;
    auto view = registry.view<Binax::SkyboxComponent>();
    for (auto entity : view)
    {
        auto& sc = view.get<Binax::SkyboxComponent>(entity);
        if (!sc.Enabled)
            return params;
        params.RotationRadians = glm::radians(sc.Rotation);
        params.Brightness = sc.Brightness;
        if (sc.Mode == Binax::SkyboxMode::Procedural)
        {
            params.Procedural = true;
            params.SunDirection = sc.SunDirection;
            params.ZenithColor = sc.ZenithColor;
            params.HorizonColor = sc.HorizonColor;
            params.GroundColor = sc.GroundColor;
            params.SunColor = sc.SunColor;
            params.SunSize = sc.SunSize;
            params.SunIntensity = sc.SunIntensity;
            params.SunGlow = sc.SunGlow;
            params.Falloff = sc.Falloff;
            params.CloudCoverage = sc.CloudCoverage;
            params.CloudDensity = sc.CloudDensity;
            params.CloudScale = sc.CloudScale;
            params.CloudSpeed = sc.CloudSpeed;
            return params;
        }
        std::array<std::string, 6> faces = {
            sc.FacePX, sc.FaceNX, sc.FacePY,
            sc.FaceNY, sc.FacePZ, sc.FaceNZ};
        bool complete = true;
        for (const auto& face : faces)
            if (face.empty())
            {
                complete = false;
                break;
            }
        if (!complete)
            return params;
        params.CubemapPtr =
            Binax::AssetRegistry::Get().GetCubemap(faces, true);
        return params;
    }
    return params;
}

fs::path LocatePack(const BinaxPlayerLaunchArgs* args, const fs::path& exeDir,
                    const fs::path& exePath)
{
    std::error_code ec;
    if (args && args->packPathUtf8 && *args->packPathUtf8)
    {
        fs::path requested = Binax::Paths::FromUtf8(args->packPathUtf8);
        if (!requested.is_absolute())
            requested = fs::absolute(requested, ec);
        return requested.lexically_normal();
    }
    const fs::path named = exeDir / (exePath.stem().wstring() + L".bxpack");
    if (fs::is_regular_file(named, ec) && !ec)
        return named;
    std::vector<fs::path> packs;
    ec.clear();
    for (const auto& entry : fs::directory_iterator(
             exeDir, fs::directory_options::skip_permission_denied, ec))
    {
        if (ec)
            break;
        if (entry.is_regular_file(ec) && !ec &&
            entry.path().extension() == L".bxpack")
            packs.push_back(entry.path());
    }
    return packs.size() == 1 ? packs.front() : fs::path{};
}
} // namespace

extern "C" BINAX_API int BinaxRunPlayer(const BinaxPlayerLaunchArgs* args)
{
    std::error_code ec;
    fs::path executablePath = args && args->executablePathUtf8 && *args->executablePathUtf8
        ? Binax::Paths::FromUtf8(args->executablePathUtf8)
        : Binax::Paths::GetExecutablePath();
    if (executablePath.empty())
        executablePath = Binax::Paths::GetExecutablePath();
    const fs::path exeDir = executablePath.parent_path();
    const fs::path packPath = LocatePack(args, exeDir, executablePath);
    if (packPath.empty() || !fs::is_regular_file(packPath, ec) || ec)
    {
        std::fprintf(stderr, "BinaxRuntime: no .bxpack beside the game executable\n");
        return 1;
    }

    Binax::Log::Init();
    BINAX_LOG_INFO("BinaxRuntime: launching '{}'", Binax::Paths::ToUtf8(packPath));

    fs::path contentRoot;
    std::string error;
    if (!Binax::Pack::MountForRuntime(packPath, contentRoot, error))
    {
        BINAX_LOG_ERROR("BinaxRuntime: cannot mount .bxpack: {}", error);
        std::fprintf(stderr, "Cannot start game: %s\n", error.c_str());
        return 1;
    }
    // Keep a second, verified view of the same archive as the runtime VFS.
    // Shader sources and their #include graph are always read from this view,
    // never from the extracted cache or a loose shaders/ directory.
    if (!Binax::Pack::SetRuntimeArchive(packPath, error))
    {
        BINAX_LOG_ERROR("BinaxRuntime: cannot open runtime archive: {}", error);
        return 1;
    }
    Binax::Paths::SetProjectRoot(contentRoot);
    fs::current_path(contentRoot, ec);
    // Player logs live in the content-addressed cache, never beside the
    // published game exe; the build folder stays limited to the whitelist.
    Binax::Log::SetProjectLogFile(contentRoot / "Cache" / "Temp" / "player.log");

    Binax::BuildSettings settings;
    std::string settingsError;
    if (!Binax::BuildSystem::LoadSettings(contentRoot, settings, settingsError, false))
        BINAX_LOG_WARN("BinaxRuntime: build settings unavailable ({}), using defaults",
                       settingsError);

    Binax::Reflect::RegisterEngineComponents();
    Binax::JobSystem::Get().Init();
    int exitCode = 0;
    try
    {
        Binax::Window::Props props;
        props.Title = settings.WindowTitle.empty() ? settings.TargetName
                                                   : settings.WindowTitle;
        props.Width = settings.WindowWidth;
        props.Height = settings.WindowHeight;
        props.VSync = settings.VSync;
        props.Resizable = settings.Resizable;
        props.Centered = true;
        Binax::Window window(props);
        if (settings.Fullscreen)
            window.ToggleFullscreen();
        Binax::Input::SetWindow(window.GetGLFWWindow());
        if (!gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress)))
            throw std::runtime_error("Failed to initialize GLAD");
        if (!GLAD_GL_ARB_bindless_texture || !GLAD_GL_ARB_shader_draw_parameters)
            throw std::runtime_error(
                "GL_ARB_bindless_texture and GL_ARB_shader_draw_parameters are required");

        Binax::InputActions::Get().LoadDefault();
        Binax::PhysicsLayerSettingsSerializer::Load(
            Binax::PhysicsLayerSettings::Active(),
            Binax::Paths::Resolve(Binax::AssetFiles::kPhysicsLayersFile));
        if (!Binax::PhysicsWorld::Get().Init())
            throw std::runtime_error("Failed to initialize physics");
        if (!Binax::AudioEngine::Get().Init())
            BINAX_LOG_WARN("BinaxRuntime: audio device unavailable");
        if (!Binax::ScriptEngine::Get().Init())
            BINAX_LOG_WARN("BinaxRuntime: Lua scripting unavailable");

        // Minimal player context: no docking, no editor fonts, no editor
        // windows.  BinaxUI renders through this context before SwapBuffers.
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGuiIO& uiIO = ImGui::GetIO();
        uiIO.IniFilename = nullptr;
        uiIO.LogFilename = nullptr;
        uiIO.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        ImGui::StyleColorsDark();
        ImGui_ImplGlfw_InitForOpenGL(window.GetGLFWWindow(), true);
        ImGui_ImplOpenGL3_Init("#version 460");

        Binax::Timer timer;
        Binax::DeferredRenderer renderer(props.Width, props.Height);
        Binax::LightingSettings lightingSettings;
        {
            const std::string newPath =
                Binax::Paths::Resolve(Binax::AssetFiles::kLightingFile);
            const std::string oldPath =
                Binax::Paths::Resolve(Binax::AssetFiles::kLegacyShadowsFile);
            if (fs::exists(Binax::Paths::FromUtf8(newPath), ec) && !ec)
                Binax::LightingSettingsSerializer::Load(lightingSettings, newPath);
            else if (fs::exists(Binax::Paths::FromUtf8(oldPath), ec) && !ec)
                Binax::LightingSettingsSerializer::Load(lightingSettings, oldPath);
        }

        {
            auto cube = Binax::Mesh::CreateCube();
            Binax::MeshLibrary::Get().Add("Cube", cube.Vertices, cube.Indices);
            // The renderer registers its own fullscreen quad in EnsureQuad().
            Binax::MeshLibrary::Get().Flush();
        }
        Binax::MaterialSerializer::LoadAll(
            Binax::MaterialLibrary::Get(),
            Binax::Paths::Resolve(Binax::AssetFiles::kMaterialsDir));
        Binax::SkeletonLibrary::Get().LoadAll(
            Binax::Paths::Resolve(Binax::AssetFiles::kSkeletonsDir));
        Binax::AnimationLibrary::Get().LoadAll(
            Binax::Paths::Resolve(Binax::AssetFiles::kAnimationsDir));
        Binax::AnimatorControllerLibrary::Get().LoadAll(
            Binax::Paths::Resolve(Binax::AssetFiles::kControllersDir));

        {
            auto& reverb = Binax::AudioReverbLibrary::Get();
            const std::string dir =
                Binax::Paths::Resolve(Binax::AssetFiles::kAudioReverbDir);
            reverb.EnsureBuiltins(dir);
            reverb.LoadAll(dir);
        }

        entt::registry registry;
        CreateFallbackCamera(registry, window.GetAspect());
        EnsureSkyboxExists(registry);
        EnsurePostProcessExists(registry);
        {
            const std::string ppPath =
                Binax::Paths::Resolve(Binax::AssetFiles::kPostProcessFile);
            if (fs::exists(Binax::Paths::FromUtf8(ppPath), ec) && !ec)
                Binax::PostProcessSerializer::Load(registry, ppPath);
        }
        {
            const std::string startupScene =
                settings.StartupScene.empty() ? std::string(Binax::AssetFiles::kLevelFile)
                                              : settings.StartupScene;
            const std::string levelPath = Binax::Paths::Resolve(startupScene);
            if (fs::exists(Binax::Paths::FromUtf8(levelPath), ec) && !ec)
            {
                if (!Binax::SceneSerializer::Deserialize(registry, levelPath))
                    BINAX_LOG_WARN("BinaxRuntime: scene load failed");
            }
            else
            {
                BINAX_LOG_ERROR("BinaxRuntime: startup scene '{}' is missing from the pack",
                                startupScene);
            }
        }
        EnsureSkyboxExists(registry);
        EnsurePostProcessExists(registry);
        // Scene references only exist after SceneSerializer::Deserialize.  The
        // UI system keeps its own entt registries, so activate the referenced
        // .bxcfg documents here (not before the level is read).
        Binax::UI::UISystem::Get().SyncScene(registry);

        {
            auto& probes = Binax::ReflectionProbeLibrary::Get();
            probes.Clear();
            auto view = registry.view<Binax::ReflectionProbeComponent>();
            uint32_t firstResolution = 256;
            bool haveFirst = false;
            for (auto entity : view)
            {
                if (!haveFirst)
                {
                    firstResolution = view.get<Binax::ReflectionProbeComponent>(entity)
                                          .Resolution;
                    if (firstResolution == 0)
                        firstResolution = 256;
                    haveFirst = true;
                }
            }
            for (auto entity : view)
            {
                auto& probe = view.get<Binax::ReflectionProbeComponent>(entity);
                probe.Resolution = firstResolution;
                probe.ProbeIndex = probes.Create(firstResolution);
                probe.NeedsBake = true;
            }
            if (haveFirst && probes.GetCount() > 0)
            {
                const std::string bakePath =
                    Binax::Paths::Resolve(Binax::AssetFiles::kReflectionBakesFile);
                if (probes.LoadFromFile(bakePath) &&
                    probes.GetResolution() == firstResolution &&
                    probes.GetCount() == view.size())
                {
                    for (auto entity : view)
                        view.get<Binax::ReflectionProbeComponent>(entity).NeedsBake = false;
                }
                else
                {
                    probes.RecreateAtResolution(firstResolution);
                }
            }
        }

        Binax::PlayerViewport viewport(props.Width, props.Height);
        Binax::PlayerCamera camera(viewport.GetAspect());
        if (Binax::GameMode::HasCamera(registry))
        {
            Binax::GameMode::SetActive(true);
            if (!Binax::PhysicsWorld::Get().IsSimulating())
                Binax::PhysicsWorld::Get().StartSimulation(registry);
        }
        else
        {
            BINAX_LOG_WARN("BinaxRuntime: startup scene has no Player Camera; "
                           "using the scene's startup camera");
        }

        Binax::FrameRenderData frameData;
        Binax::ParticleFrameData particleFrameData;
        std::vector<Binax::VolumetricLightShaftInstance> shaftInstances;
        std::vector<Binax::GPULight> lights;
        lights.reserve(Binax::kMaxLights);
        glClearColor(0.08f, 0.08f, 0.10f, 1.0f);

        bool backToBrowser = false; // unused, kept for parity with shutdown flow
        (void)backToBrowser;
        while (!window.ShouldClose())
        {
            timer.Update();
            const float delta = timer.GetDelta();
            Binax::Input::Update();
            window.Update();
            Binax::InputActions::Get().Update();
            if (Binax::Input::IsKeyJustPressed(GLFW_KEY_F11))
                window.ToggleFullscreen();
            if (Binax::Input::IsKeyJustPressed(GLFW_KEY_ESCAPE))
                window.SetShouldClose(true);

            if (static_cast<uint32_t>(viewport.GetSize().x) != window.GetWidth() ||
                static_cast<uint32_t>(viewport.GetSize().y) != window.GetHeight())
                viewport.Resize(window.GetWidth(), window.GetHeight());
            const float aspect = viewport.GetAspect();
            camera.OnResize(aspect);
            {
                const glm::vec2 size = viewport.GetSize();
                const uint32_t w = static_cast<uint32_t>(size.x);
                const uint32_t h = static_cast<uint32_t>(size.y);
                if (w > 0 && h > 0 &&
                    (w != renderer.GetGBuffer().GetWidth() ||
                     h != renderer.GetGBuffer().GetHeight()))
                    renderer.Resize(w, h);
            }

            auto& director = Binax::CameraDirector::Get();
            const auto cineState = director.GetState();
            if (!director.IsDriving())
                Binax::PlayerCameraSystem::Update(registry, delta);
            if (Binax::GameMode::ConsumeEntered() || Binax::GameMode::ConsumeExited())
                renderer.ResetTAAHistory();

            auto cameraView =
                registry.view<Binax::Transform, Binax::EditorCameraComponent,
                              Binax::CameraComponent>();
            if (cameraView.begin() == cameraView.end())
            {
                CreateFallbackCamera(registry, aspect);
                cameraView = registry.view<Binax::Transform,
                                           Binax::EditorCameraComponent,
                                           Binax::CameraComponent>();
            }
            Binax::FXAAParams fxaa{};
            Binax::TAAParams taa{};
            bool gameMode = Binax::GameMode::IsActive();
            if (gameMode && !Binax::GameMode::HasCamera(registry))
            {
                Binax::GameMode::SetActive(false);
                gameMode = false;
            }
            if (gameMode)
            {
                const entt::entity playerCamera =
                    Binax::GameMode::FindCameraEntity(registry);
                auto& pcam = registry.get<Binax::CameraComponent>(playerCamera);
                pcam.AspectRatio = aspect;
                ApplyGameCameraPose(registry, playerCamera, camera);
                camera.SetFOV(pcam.FOV);
                camera.SetNearFar(pcam.NearPlane, pcam.FarPlane);
                fxaa.Enabled = pcam.FXAAEnabled;
                fxaa.EdgeThreshold = pcam.FXAAEdgeThreshold;
                fxaa.EdgeThresholdMin = pcam.FXAAEdgeThresholdMin;
                fxaa.SubpixelBlending = pcam.FXAASubpixelBlending;
                taa.Enabled = pcam.TAAEnabled;
                taa.HistoryWeight = pcam.TAAHistoryWeight;
            }
            else
            {
                for (auto entity : cameraView)
                {
                    const auto& transform = cameraView.get<Binax::Transform>(entity);
                    auto& cam = cameraView.get<Binax::CameraComponent>(entity);
                    cam.AspectRatio = aspect;
                    camera.SetPosition(transform.Position);
                    camera.SetOrientation(transform.Rotation);
                    camera.SetFOV(cam.FOV);
                    camera.SetNearFar(cam.NearPlane, cam.FarPlane);
                    fxaa.Enabled = cam.FXAAEnabled;
                    fxaa.EdgeThreshold = cam.FXAAEdgeThreshold;
                    fxaa.EdgeThresholdMin = cam.FXAAEdgeThresholdMin;
                    fxaa.SubpixelBlending = cam.FXAASubpixelBlending;
                    taa.Enabled = cam.TAAEnabled;
                    taa.HistoryWeight = cam.TAAHistoryWeight;
                    break;
                }
            }
            camera.RefreshMatrices();

            {
                static glm::vec3 previousListenerPosition = camera.GetPosition();
                static bool hasPreviousListener = false;
                const glm::vec3 listenerPosition = camera.GetPosition();
                const glm::quat listenerRotation = camera.GetOrientation();
                const glm::vec3 listenerForward =
                    listenerRotation * glm::vec3(0.0f, 0.0f, -1.0f);
                const glm::vec3 listenerUp =
                    listenerRotation * glm::vec3(0.0f, 1.0f, 0.0f);
                glm::vec3 listenerVelocity(0.0f);
                if (hasPreviousListener && delta > 1e-5f)
                {
                    listenerVelocity =
                        (listenerPosition - previousListenerPosition) / delta;
                    const float speed = glm::length(listenerVelocity);
                    if (speed > 100.0f)
                        listenerVelocity *= 100.0f / speed;
                }
                previousListenerPosition = listenerPosition;
                hasPreviousListener = true;
                Binax::AudioEngine::Get().UpdateListener(
                    listenerPosition, listenerForward, listenerUp, listenerVelocity);
            }

            renderer.SetTAAEnabled(taa.Enabled);
            renderer.ClearGBuffer();
            Binax::ScriptSystem::Update(registry, delta);
            Binax::CharacterControllerSystem::Update(registry, delta);
            Binax::PhysicsWorld::Get().Step(registry, delta);
            Binax::AnimationSystem::Update(
                registry, delta, Binax::PhysicsWorld::Get().IsSimulating());
            Binax::RagdollSystem::Update(registry, delta);
            Binax::TransformSystem::UpdateWorldTransforms(registry);
            if (gameMode)
            {
                const entt::entity playerCamera =
                    Binax::GameMode::FindCameraEntity(registry);
                if (playerCamera != entt::null)
                {
                    ApplyGameCameraPose(registry, playerCamera, camera);
                    camera.RefreshMatrices();
                }
            }

            const bool wasDriving = director.IsDriving();
            director.Update(delta);
            if (director.IsDriving() || (wasDriving && director.IsFinished()))
            {
                entt::entity fallbackCamera = entt::null;
                for (auto entity : cameraView)
                {
                    fallbackCamera = entity;
                    break;
                }
                entt::entity playerCamera = entt::null;
                if (gameMode)
                    playerCamera = Binax::GameMode::FindCameraEntity(registry);
                ApplyCinematicPose(registry, fallbackCamera, playerCamera, camera,
                                   director.GetCurrentPose());
            }
            if (cineState != director.GetState())
                renderer.ResetTAAHistory();

            Binax::AudioSystem::Update(registry, delta);
            Binax::RenderSystem::BuildFrameData(registry, frameData);
            Binax::InstanceBuffer::Get().Upload(frameData.Instances);
            Binax::ParticleSystem::BuildFrameData(registry, delta,
                                                  particleFrameData);
            lights.clear();
            Binax::RenderSystem::CollectLights(registry, lights);
            Binax::SkyboxParams skybox = GatherSkyboxParams(registry);
            Binax::PostProcessSettings post = GatherPostProcessSettings(registry);
            post.AmbientColor = lightingSettings.AmbientColor;
            post.AmbientIntensity = lightingSettings.AmbientIntensity;

            renderer.RenderShadowPass(frameData, camera.GetViewMatrix(),
                                      camera.GetProjectionMatrix(), lights,
                                      lightingSettings);
            {
                static float probeTimer = 0.0f;
                probeTimer += delta;
                auto probes = registry.view<Binax::Transform,
                                            Binax::ReflectionProbeComponent>();
                renderer.SetAmbientLight(lightingSettings.AmbientColor,
                                         lightingSettings.AmbientIntensity);
                for (auto entity : probes)
                {
                    auto& probe =
                        probes.get<Binax::ReflectionProbeComponent>(entity);
                    const auto& transform = probes.get<Binax::Transform>(entity);
                    const bool shouldBake =
                        probe.NeedsBake || (probe.Realtime && probeTimer >= 1.0f);
                    if (shouldBake && probe.ProbeIndex > 0)
                    {
                        renderer.BakeReflectionProbe(
                            probe.ProbeIndex, transform.Position, probe.BoxExtents,
                            frameData, lights, skybox, probe.ReflectSkybox);
                        probe.NeedsBake = false;
                    }
                }
                if (probeTimer >= 1.0f)
                    probeTimer = 0.0f;
            }

            renderer.GeometryPass(frameData, camera.GetViewMatrix(),
                                  camera.GetProjectionMatrix());
            renderer.DecalPass(frameData, camera.GetViewMatrix(),
                               camera.GetProjectionMatrix());
            Binax::RenderSystem::CollectVolumetricLightShafts(registry, lights,
                                                              shaftInstances);
            renderer.RenderVolumetricLightShafts(
                frameData, shaftInstances, camera.GetPosition(),
                camera.GetViewMatrix(), camera.GetProjectionMatrix(),
                timer.GetElapsed());
            renderer.LightingPass(
                lights, camera.GetPosition(), camera.GetViewMatrix(),
                camera.GetProjectionMatrix(), skybox, viewport.GetFBO(),
                static_cast<uint32_t>(viewport.GetSize().x),
                static_cast<uint32_t>(viewport.GetSize().y), fxaa, taa, post,
                timer.GetElapsed(), frameData, particleFrameData);

            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            glViewport(0, 0, window.GetWidth(), window.GetHeight());
            glClear(GL_COLOR_BUFFER_BIT);
            glBindFramebuffer(GL_READ_FRAMEBUFFER, viewport.GetFBO());
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
            glBlitFramebuffer(
                0, 0, static_cast<int>(viewport.GetSize().x),
                static_cast<int>(viewport.GetSize().y),
                0, 0, static_cast<int>(window.GetWidth()),
                static_cast<int>(window.GetHeight()),
                GL_COLOR_BUFFER_BIT, GL_LINEAR);
            glBindFramebuffer(GL_FRAMEBUFFER, 0);

            // ImAnim's global timeline is independent from physics: UI keeps
            // animating while simulation is paused.
            Binax::UI::UISystem::Get().PrepareFonts();
            ImGui_ImplOpenGL3_NewFrame();
            ImGui_ImplGlfw_NewFrame();
            ImGui::NewFrame();
            iam_update_begin_frame();
            iam_clip_update(delta);
            Binax::UI::UISystem::Get().SetPaused(!Binax::PhysicsWorld::Get().IsSimulating());
            Binax::UI::UISystem::Get().RenderAll(
                ImGui::GetForegroundDrawList(), glm::vec2(0.0f, 0.0f),
                glm::vec2(static_cast<float>(window.GetWidth()),
                          static_cast<float>(window.GetHeight())),
                delta, true);
            ImGui::Render();
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
            {
                static float animGcTimer = 0.0f;
                if ((animGcTimer += delta) > 1.0f)
                {
                    iam_gc(600);
                    iam_clip_gc(600);
                    animGcTimer = 0.0f;
                }
            }

            window.SwapBuffers();
        }

        Binax::UI::UISystem::Get().Clear();
        ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplGlfw_Shutdown();
        ImGui::DestroyContext();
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
        Binax::AssetRegistry::Get().Clear();
        Binax::MaterialLibrary::Get().Clear();
        Binax::LodLibrary::Get().Clear();
        Binax::MeshLibrary::Get().Clear();
        Binax::ReflectionProbeLibrary::Get().Clear();
    }
    catch (const std::exception& e)
    {
        BINAX_LOG_ERROR("BinaxRuntime: exception: {}", e.what());
        std::fprintf(stderr, "BinaxRuntime failed: %s\n", e.what());
        exitCode = 1;
    }

    Binax::Pack::ClearRuntimeArchive();
    Binax::Paths::ClearProjectRoot();
    Binax::JobSystem::Get().Shutdown();
    glfwTerminate();
    return exitCode;
}
