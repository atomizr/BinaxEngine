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
#include <cstdio>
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
#include "UI/UISystem.h"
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
#include "Animation/CameraCinematics.h"
#include "Renderer/BonePaletteBuffer.h"
#include "Audio/AudioEngine.h"
#include "Audio/AudioSystem.h"
#include "Audio/AudioReverbLibrary.h"
#include "Core/GameMode.h"
#include "ECS/Components/PlayerCameraComponent.h"
#include "ECS/Components/ParentComponent.h"
#include "ECS/Systems/PlayerCameraSystem.h"
#include "Scripting/ScriptEngine.h"
#include "Scripting/ScriptSystem.h"
#include "Project/ProjectBrowser.h"
#include "Project/ProjectManager.h"
#include "Project/ProjectLayout.h"
#include "BuildSystem/BuildSystem.h"
#include "BuildSystem/PackArchive.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#include "imgui_notify.h"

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
                                                 45.0f, 0.05f, 100.0f, 5.0f,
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

    // Writes a cinematic camera pose into an entity.  Player cameras can be
    // parented to characters, so the world pose is converted back into the
    // parent's local space before it is stored in Transform.
    void SetCameraEntityWorldPose(entt::registry &registry,
                                  entt::entity entity,
                                  const Binax::CameraPose &pose)
    {
        if (entity == entt::null || !registry.valid(entity))
            return;
        Binax::Transform *transform = registry.try_get<Binax::Transform>(entity);
        if (!transform)
            return;

        glm::quat worldRotation = pose.Rotation;
        const float rotationLength = glm::length(worldRotation);
        worldRotation = rotationLength > 1e-8f
            ? worldRotation / rotationLength
            : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);

        glm::vec3 localPosition = pose.Position;
        glm::quat localRotation = worldRotation;
        if (const auto *parent =
                registry.try_get<Binax::ParentComponent>(entity))
        {
            if (parent->Parent != entt::null && parent->Parent != entity &&
                registry.valid(parent->Parent) &&
                registry.any_of<Binax::Transform>(parent->Parent))
            {
                const glm::mat4 parentWorld =
                    Binax::TransformSystem::GetWorldMatrix(
                        registry, parent->Parent);
                glm::vec3 scale(1.0f), translation(0.0f), skew(0.0f);
                glm::vec4 perspective(0.0f);
                glm::quat parentRotation(1.0f, 0.0f, 0.0f, 0.0f);
                if (glm::decompose(parentWorld, scale, parentRotation,
                                   translation, skew, perspective))
                {
                    const glm::vec4 parentPosition =
                        glm::inverse(parentWorld) *
                        glm::vec4(pose.Position, 1.0f);
                    if (std::isfinite(parentPosition.w) &&
                        std::abs(parentPosition.w) > 1e-8f)
                    {
                        localPosition =
                            glm::vec3(parentPosition) / parentPosition.w;
                    }
                    const float parentRotationLength =
                        glm::length(parentRotation);
                    if (parentRotationLength > 1e-8f)
                    {
                        parentRotation /= parentRotationLength;
                        localRotation = glm::normalize(
                            glm::conjugate(parentRotation) * worldRotation);
                    }
                }
            }
        }

        transform->Position = localPosition;
        transform->Rotation = localRotation;
        if (auto *camera = registry.try_get<Binax::CameraComponent>(entity))
        {
            camera->FOV = glm::clamp(pose.FOV, 1.0f, 179.0f);
            camera->NearPlane = std::max(pose.NearPlane, 0.001f);
            camera->FarPlane =
                std::max(pose.FarPlane, camera->NearPlane + 0.1f);
        }
        if (auto *playerCamera =
                registry.try_get<Binax::PlayerCameraComponent>(entity))
        {
            // Re-derive yaw/pitch from the cinematic pose once the player
            // regains control, instead of snapping back to the old mouse look.
            playerCamera->Initialized = false;
            playerCamera->HasPrevMouse = false;
        }
    }

    void ApplyCinematicPoseToView(entt::registry &registry,
                                  entt::entity editorCameraEntity,
                                  entt::entity playerCameraEntity,
                                  Binax::EditorCamera &editorCamera,
                                  const Binax::CameraPose &pose)
    {
        entt::entity target = editorCameraEntity;
        if (playerCameraEntity != entt::null)
            target = playerCameraEntity;
        SetCameraEntityWorldPose(registry, target, pose);

        editorCamera.SetPosition(pose.Position);
        editorCamera.SetOrientation(pose.Rotation);
        editorCamera.SetFOV(pose.FOV);
        editorCamera.SetNearFar(pose.NearPlane, pose.FarPlane);
        editorCamera.RefreshMatrices();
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
    bool prefabSelfTest = false;
    bool assetSelfTest = false;
    bool physicsSelfTest = false;
    bool animatorSelfTest = false;
    bool buildSelfTest = false;
    std::string startupProject;
    std::string gamePack;
    std::string cliBuildProject;
    for (int i = 1; i < argc; ++i)
    {
        const std::string arg = argv[i] ? argv[i] : "";
        if (arg == "--selftest-prefabs")
            prefabSelfTest = true;
        else if (arg == "--selftest-assets")
            assetSelfTest = true;
        else if (arg == "--selftest-physics")
            physicsSelfTest = true;
        else if (arg == "--selftest-animator")
            animatorSelfTest = true;
        else if (arg == "--selftest-build")
            buildSelfTest = true;
        else if (arg == "--project" && i + 1 < argc)
            startupProject = argv[++i];
        else if (arg.rfind("--project=", 0) == 0)
            startupProject = arg.substr(10);
        else if ((arg == "--game" || arg == "--pack") && i + 1 < argc)
            gamePack = argv[++i];
        else if (arg.rfind("--game=", 0) == 0)
            gamePack = arg.substr(7);
        else if (arg.rfind("--pack=", 0) == 0)
            gamePack = arg.substr(7);
        else if (arg == "--build" && i + 1 < argc)
            cliBuildProject = argv[++i];
        else if (arg.rfind("--build=", 0) == 0)
            cliBuildProject = arg.substr(8);
    }
    if (startupProject.empty() && gamePack.empty())
    {
        // Double-clicking a built player (a renamed engine executable with
        // exactly one .bxpack beside it) enters the runtime directly.  The
        // editor itself never ships a .bxpack next to BinaxEngine.exe.
        std::error_code packEc;
        const std::filesystem::path exeDir = Binax::Paths::GetExecutableDir();
        std::vector<std::filesystem::path> packs;
        if (!exeDir.empty() &&
            std::filesystem::is_directory(exeDir, packEc) && !packEc)
        {
            for (const auto& entry : std::filesystem::directory_iterator(
                     exeDir, std::filesystem::directory_options::skip_permission_denied,
                     packEc))
            {
                if (packEc)
                    break;
                if (entry.is_regular_file(packEc) && !packEc &&
                    entry.path().extension() == ".bxpack")
                    packs.push_back(entry.path());
            }
        }
        if (packs.size() == 1)
        {
            gamePack = Binax::Paths::ToUtf8(packs.front());
        }
    }
#ifdef _WIN32
    if (!prefabSelfTest && !assetSelfTest && !physicsSelfTest &&
        !animatorSelfTest && !buildSelfTest && cliBuildProject.empty())
    {
        if (HWND hwnd = GetConsoleWindow())
            ShowWindow(hwnd, SW_HIDE);
    }
#endif

    Binax::Log::Init();
    Binax::Reflect::RegisterEngineComponents();
    if (buildSelfTest)
        return Binax::RunBuildSystemSelfTest() ? 0 : 1;
    if (prefabSelfTest)
        return Binax::RunPrefabSelfTest() ? 0 : 1;
    if (assetSelfTest)
        return Binax::RunAssetSystemSelfTest() ? 0 : 1;
    if (physicsSelfTest)
        return Binax::RunPhysicsSelfTest() ? 0 : 1;
    if (animatorSelfTest)
        return Binax::RunAnimatorControllerSelfTest() ? 0 : 1;

    if (!cliBuildProject.empty())
    {
        Binax::BuildResult result;
        const bool ok = Binax::BuildSystem::BuildProject(cliBuildProject, result);
        if (ok)
            std::printf("Build succeeded: %s\n  %zu files, %llu -> %llu bytes, archive %llu bytes, %.2f s\n",
                        Binax::Paths::ToUtf8(result.ExecutablePath).c_str(),
                        result.PackedFiles,
                        static_cast<unsigned long long>(result.OriginalBytes),
                        static_cast<unsigned long long>(result.PackedBytes),
                        static_cast<unsigned long long>(result.ArchiveBytes),
                        result.DurationSeconds);
        else
            std::fprintf(stderr, "Build failed: %s\n", result.Error.c_str());
        return ok ? 0 : 1;
    }

    // Standalone builds launch with --game <pack>.  The archive is mounted into
    // a content-addressed cache before any project/asset path is resolved, so
    // the normal loaders read the packed content and the editor is never shown.
    bool playerMode = false;
    std::filesystem::path gameContentRoot;
    Binax::BuildSettings gameSettings;
    if (!gamePack.empty())
    {
        playerMode = true;
        const std::filesystem::path packPath =
            std::filesystem::absolute(Binax::Paths::FromUtf8(gamePack))
                .lexically_normal();
        std::string mountError;
        BINAX_LOG_INFO("Player: mounting '{}'", Binax::Paths::ToUtf8(packPath));
        if (!Binax::Pack::MountForRuntime(packPath, gameContentRoot, mountError))
        {
            BINAX_LOG_ERROR("Player: cannot mount .bxpack: {}", mountError);
            std::fprintf(stderr, "Cannot start game: %s\n", mountError.c_str());
            return 1;
        }
        Binax::Paths::SetProjectRoot(gameContentRoot);
        std::string settingsError;
        if (!Binax::BuildSystem::LoadSettings(gameContentRoot, gameSettings,
                                              settingsError, false))
        {
            BINAX_LOG_WARN("Player: build settings could not be loaded ({}), "
                           "using defaults", settingsError);
        }
        BINAX_LOG_INFO("Player: packaged content mounted at '{}'",
                       Binax::Paths::ToUtf8(gameContentRoot));
    }
    BINAX_LOG_INFO("Binax Engine Starting...");
    Binax::JobSystem::Get().Init();

    int exitCode = 0;
    try
    {
        Binax::Window::Props props;
        props.Title = playerMode ? gameSettings.WindowTitle : "Binax Engine";
        props.Width = playerMode ? gameSettings.WindowWidth : 1280;
        props.Height = playerMode ? gameSettings.WindowHeight : 720;
        props.VSync = playerMode ? gameSettings.VSync : true;
        props.Resizable = playerMode ? gameSettings.Resizable : true;
        props.Centered = true;

        Binax::Window window(props);
        if (playerMode && gameSettings.Fullscreen)
            window.ToggleFullscreen();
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
        bool showBrowser = pendingProject.empty() && !playerMode;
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
            if (playerMode)
            {
                std::error_code dirEc;
                std::filesystem::create_directories(
                    std::filesystem::path(gameContentRoot) / "Cache" / "Temp",
                    dirEc);
                const std::filesystem::path playerProject =
                    Binax::BuildSystem::FindProjectFile(gameContentRoot);
                if (!playerProject.empty())
                {
                    if (!Binax::AssetSystem::Get().OpenProject(playerProject, openError))
                    {
                        BINAX_LOG_ERROR("Player: cannot open packaged project: {}",
                                        openError);
                        exitCode = 1;
                        break;
                    }
                }
                else
                {
                    BINAX_LOG_WARN("Player: packaged project has no .bxproj; "
                                   "GUID-based asset lookups are disabled");
                }
                Binax::Paths::SetProjectRoot(gameContentRoot);
                Binax::Log::SetProjectLogFile(
                    std::filesystem::path(gameContentRoot) / "Cache" / "Temp" /
                    "player.log");
            }
            else if (!Binax::ProjectManager::Get().OpenProject(pendingProject, openError))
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
            if (!playerMode)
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
            // DeferredRenderer::EnsureQuad() registers the fullscreen quad
            // mesh when the renderer is constructed; adding it again here only
            // repeated mesh construction and upload work.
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
            const std::string startupScene =
                playerMode && !gameSettings.StartupScene.empty()
                    ? gameSettings.StartupScene
                    : std::string(Binax::AssetFiles::kLevelFile);
            const std::string levelPath =
                Binax::Paths::Resolve(startupScene);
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
                BINAX_LOG_INFO("No {} found — starting empty", startupScene);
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
        if (playerMode)
        {
            // The player has no editor docks: the viewport fills the whole
            // backbuffer and is presented directly at the end of the frame.
            viewport.Resize(window.GetWidth(), window.GetHeight());
            if (Binax::GameMode::HasCamera(registry))
            {
                Binax::GameMode::SetActive(true);
                if (!Binax::PhysicsWorld::Get().IsSimulating())
                    Binax::PhysicsWorld::Get().StartSimulation(registry);
                BINAX_LOG_INFO("Player runtime started: game mode, physics and "
                               "scripts active for '{}'",
                               gameSettings.StartupScene);
            }
            else
            {
                BINAX_LOG_WARN("Player: startup scene '{}' has no Player Camera; "
                               "showing the startup camera without editor input",
                               gameSettings.StartupScene);
            }
        }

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

        char cineTakeName[128] = "New Take";
        std::string cineSelectedFile;

        auto SaveCinematicDraft = [&](const char *requestedName) -> bool
        {
            auto &director = Binax::CameraDirector::Get();
            Binax::CameraTake draft = director.GetDraftRecording();
            std::string error;
            if (!draft.Validate(&error))
            {
                editorUI.Notify(ImGuiToastType_Error, 3600,
                                "Camera take is not playable: %s", error.c_str());
                return false;
            }

            const std::string stem = Binax::SanitizeCameraTakeName(
                requestedName ? requestedName : "");
            draft.Name = stem;
            const std::string path = Binax::Paths::Resolve(
                std::string(Binax::AssetFiles::kCinematicsDir) + "/" + stem +
                Binax::AssetFiles::kCinematicExt);
            if (!draft.SaveToFile(path, &error))
            {
                editorUI.Notify(ImGuiToastType_Error, 4200,
                                "Could not save camera take: %s", error.c_str());
                return false;
            }

            std::snprintf(cineTakeName, sizeof(cineTakeName), "%s", stem.c_str());
            std::error_code ec;
            std::filesystem::path saved = Binax::Paths::FromUtf8(path);
            saved = std::filesystem::absolute(saved, ec).lexically_normal();
            cineSelectedFile = Binax::Paths::ToUtf8(saved);
            editorUI.RefreshAssetBrowser();
            BINAX_LOG_INFO("Cinematics: saved '{}' ({} keys, {:.2f} s)",
                                  path, draft.Keyframes.size(),
                                  draft.Duration);
            editorUI.Notify(ImGuiToastType_Success, 2800,
                            "Camera take saved: %s.bxcine", stem.c_str());
            return true;
        };

        auto PlayCinematicFile = [&](const std::string &path) -> bool
        {
            auto &director = Binax::CameraDirector::Get();
            std::string error;
            if (!director.PlayFile(path, director.IsLooping(), true, &error))
            {
                editorUI.Notify(ImGuiToastType_Error, 4200,
                                "Could not play camera take: %s", error.c_str());
                return false;
            }
            cineSelectedFile = path;
            return true;
        };

        editorUI.AddPanelDrawer([&]()
        {
            auto &director = Binax::CameraDirector::Get();
            const ImVec4 viewportRect = editorUI.GetViewportScreenRect();

            if (editorUI.HasViewport() && viewportRect.z > 80.0f &&
                viewportRect.w > 80.0f &&
                (director.IsRecording() || director.IsPlaying() ||
                 director.IsPaused()))
            {
                char status[320] = {};
                if (director.IsRecording())
                {
                    std::snprintf(
                        status, sizeof(status),
                        "REC   %.2f s   %u keys   F9 to stop",
                        director.GetRecordingTime(),
                        director.GetRecordingKeyCount());
                }
                else
                {
                    std::snprintf(
                        status, sizeof(status), "%s   %s   %.2f / %.2f s",
                        director.IsPaused() ? "PAUSED" : "PLAYING",
                        director.GetTakeName().c_str(), director.GetTime(),
                        director.GetDuration());
                }

                const ImVec2 textSize = ImGui::CalcTextSize(status);
                const ImVec2 boxMin(viewportRect.x + 12.0f,
                                    viewportRect.y + 12.0f);
                const ImVec2 boxMax(boxMin.x + textSize.x + 46.0f,
                                    boxMin.y + 34.0f);
                ImDrawList *drawList = ImGui::GetForegroundDrawList();
                drawList->AddRectFilled(boxMin, boxMax,
                                        director.IsRecording()
                                            ? IM_COL32(38, 12, 14, 225)
                                            : IM_COL32(12, 24, 34, 225),
                                        7.0f);
                drawList->AddRect(
                    boxMin, boxMax,
                    director.IsRecording()
                        ? IM_COL32(238, 78, 78, 230)
                        : IM_COL32(95, 190, 230, 210),
                    7.0f, 0, 1.5f);
                if (director.IsRecording())
                {
                    drawList->AddCircleFilled(
                        ImVec2(boxMin.x + 19.0f, boxMin.y + 17.0f),
                        6.0f, IM_COL32(242, 68, 68, 255));
                }
                else
                {
                    const ImVec2 center(boxMin.x + 19.0f, boxMin.y + 17.0f);
                    drawList->AddCircleFilled(center, 8.0f,
                                              director.IsPaused()
                                                  ? IM_COL32(224, 170, 64, 255)
                                                  : IM_COL32(80, 190, 220, 255));
                    if (director.IsPaused())
                    {
                        drawList->AddRectFilled(
                            ImVec2(center.x - 4.0f, center.y - 4.0f),
                            ImVec2(center.x - 1.0f, center.y + 4.0f),
                            IM_COL32(20, 24, 30, 255));
                        drawList->AddRectFilled(
                            ImVec2(center.x + 1.0f, center.y - 4.0f),
                            ImVec2(center.x + 4.0f, center.y + 4.0f),
                            IM_COL32(20, 24, 30, 255));
                    }
                }
                drawList->AddText(
                    ImVec2(boxMin.x + 34.0f, boxMin.y + 8.0f),
                    IM_COL32(245, 247, 250, 255), status);
            }

            if (!editorUI.IsCinematicsWindowOpen())
                return;

            bool open = true;
            ImGui::SetNextWindowSize(ImVec2(440.0f, 650.0f),
                                     ImGuiCond_FirstUseEver);
            if (viewportRect.z > 100.0f && viewportRect.w > 100.0f)
            {
                ImGui::SetNextWindowPos(
                    ImVec2(viewportRect.x + 34.0f, viewportRect.y + 34.0f),
                    ImGuiCond_FirstUseEver);
            }

            if (ImGui::Begin("Cinematics", &open,
                             ImGuiWindowFlags_NoCollapse))
            {
                ImGui::TextWrapped(
                    "Record a camera flight, then play the take from here or "
                    "with Cinematics.Play in Lua. While a take plays it drives "
                    "the active view camera.");

                auto CurrentCameraPose = [&]()
                {
                    return Binax::CameraPose{
                        editorCamera.GetPosition(),
                        editorCamera.GetOrientation(),
                        editorCamera.GetFOV(),
                        editorCamera.GetNearPlane(),
                        editorCamera.GetFarPlane()};
                };
                auto StopCameraRecording = [&]() -> bool
                {
                    const bool ok =
                        director.StopRecording(CurrentCameraPose());
                    if (ok)
                    {
                        BINAX_LOG_INFO(
                            "Cinematics: recorded '{}' ({} keys, {:.2f} s)",
                            director.GetDraftRecording().Name,
                            director.GetRecordingKeyCount(),
                            director.GetDraftRecording().Duration);
                        editorUI.Notify(
                            ImGuiToastType_Success, 2600,
                            "Camera take recorded: %.2f s, %u keys",
                            director.GetDraftRecording().Duration,
                            director.GetRecordingKeyCount());
                    }
                    else
                    {
                        editorUI.Notify(
                            ImGuiToastType_Warning, 3200,
                            "Recording is too short - record at least one frame");
                    }
                    return ok;
                };

                ImGui::Separator();
                if (director.IsRecording())
                {
                    ImGui::PushStyleColor(
                        ImGuiCol_Button, ImVec4(0.66f, 0.13f, 0.14f, 1.0f));
                    ImGui::PushStyleColor(
                        ImGuiCol_ButtonHovered,
                        ImVec4(0.78f, 0.18f, 0.18f, 1.0f));
                    if (ImGui::Button("Stop recording (F9)",
                                      ImVec2(-1.0f, 34.0f)))
                        StopCameraRecording();
                    ImGui::PopStyleColor(2);
                    ImGui::Text("REC   %.2f s   %u keyframes",
                                director.GetRecordingTime(),
                                director.GetRecordingKeyCount());
                    ImGui::TextWrapped(
                        "Fly with RMB + WASD / QE while recording. The active "
                        "view camera is sampled every frame.");
                    ImGui::SameLine(0.0f, 8.0f);
                    ImGui::TextDisabled("(F9 stops)");
                    if (ImGui::Button("Cancel recording"))
                        director.CancelRecording();
                }
                else
                {
                    ImGui::PushStyleColor(
                        ImGuiCol_Button, ImVec4(0.76f, 0.20f, 0.20f, 1.0f));
                    ImGui::PushStyleColor(
                        ImGuiCol_ButtonHovered,
                        ImVec4(0.88f, 0.26f, 0.25f, 1.0f));
                    if (ImGui::Button("Record camera (F9)",
                                      ImVec2(-1.0f, 34.0f)))
                    {
                        director.StartRecording(CurrentCameraPose());
                        BINAX_LOG_INFO("Cinematics: recording started");
                        editorUI.Notify(
                            ImGuiToastType_Info, 2400,
                            "Recording camera - press F9 to stop");
                    }
                    ImGui::PopStyleColor(2);
                    ImGui::TextDisabled(
                        "RMB + WASD / QE flies the camera; every frame is stored.");
                }

                ImGui::Separator();
                ImGui::TextDisabled("PLAYBACK");
                const float duration = director.GetDuration();
                if (duration > 0.0f)
                {
                    ImGui::Text("Take: %s", director.GetTakeName().c_str());
                    if (director.GetState() ==
                        Binax::CameraDirector::PlaybackState::Playing)
                    {
                        if (ImGui::Button("Pause (F10)"))
                            director.Pause();
                    }
                    else if (director.GetState() ==
                             Binax::CameraDirector::PlaybackState::Paused)
                    {
                        if (ImGui::Button("Resume (F10)"))
                            director.Resume();
                    }
                    else if (director.IsFinished())
                    {
                        if (ImGui::Button("Replay (F10)"))
                            director.Play(director.GetCurrentTake(),
                                          director.IsLooping(), true);
                    }
                    if (director.GetState() !=
                        Binax::CameraDirector::PlaybackState::Idle)
                    {
                        ImGui::SameLine();
                        if (ImGui::Button("Stop (Shift+F10)"))
                            director.Stop();
                    }

                    float timeline = director.GetTime();
                    ImGui::SetNextItemWidth(-1.0f);
                    if (ImGui::SliderFloat("##CinematicTimeline", &timeline,
                                           0.0f, duration, "%.2f s"))
                        director.Seek(timeline);
                    ImGui::Text("%.2f / %.2f s",
                                director.GetTime(), duration);
                    ImGui::SameLine();
                    ImGui::TextDisabled("| %s",
                        director.IsPlaying() ? "playing" :
                        director.IsPaused() ? "paused" :
                        director.IsFinished() ? "finished" : "idle");

                    bool loop = director.IsLooping();
                    if (ImGui::Checkbox("Loop", &loop))
                        director.SetLooping(loop);
                    ImGui::SameLine();
                    float speed = director.GetSpeed();
                    ImGui::SetNextItemWidth(170.0f);
                    if (ImGui::SliderFloat("Speed", &speed, 0.1f, 4.0f,
                                           "%.2fx"))
                        director.SetSpeed(speed);
                }
                else
                {
                    ImGui::TextDisabled(
                        "No take loaded. Record one or play a saved take below.");
                }

                const Binax::CameraTake &draft = director.GetDraftRecording();
                if (!director.IsRecording() && !draft.Keyframes.empty())
                {
                    ImGui::Separator();
                    ImGui::TextDisabled("RECORDED DRAFT");
                    std::string validationError;
                    const bool draftValid = draft.Validate(&validationError);
                    ImGui::Text("%.2f s   %zu keyframes",
                                draft.Duration, draft.Keyframes.size());
                    if (!draftValid)
                    {
                        ImGui::TextColored(
                            ImVec4(1.0f, 0.68f, 0.28f, 1.0f),
                            "Not playable: %s", validationError.c_str());
                    }
                    ImGui::SetNextItemWidth(-1.0f);
                    ImGui::InputText("##CinematicTakeName", cineTakeName,
                                     sizeof(cineTakeName));
                    const std::string stem =
                        Binax::SanitizeCameraTakeName(cineTakeName);
                    const std::string savePath = Binax::Paths::Resolve(
                        std::string(Binax::AssetFiles::kCinematicsDir) + "/" +
                        stem + Binax::AssetFiles::kCinematicExt);
                    std::error_code saveEc;
                    const bool willOverwrite =
                        std::filesystem::exists(Binax::Paths::FromUtf8(savePath),
                                                saveEc);
                    ImGui::TextDisabled("Assets/Cinematics/%s.bxcine",
                                        stem.c_str());
                    if (willOverwrite)
                    {
                        ImGui::TextColored(
                            ImVec4(1.0f, 0.70f, 0.32f, 1.0f),
                            "A take with this name already exists - saving overwrites it.");
                    }

                    ImGui::BeginDisabled(!draftValid);
                    char saveLabel[192] = {};
                    std::snprintf(saveLabel, sizeof(saveLabel),
                                  willOverwrite ? "Overwrite take (.bxcine)"
                                                : "Save take (.bxcine)");
                    if (ImGui::Button(saveLabel, ImVec2(-1.0f, 0.0f)))
                        SaveCinematicDraft(cineTakeName);
                    ImGui::EndDisabled();
                    if (draftValid)
                    {
                        if (ImGui::Button("Play recorded draft",
                                          ImVec2(-1.0f, 0.0f)))
                            director.Play(draft, director.IsLooping(), true);
                    }
                }

                ImGui::Separator();
                ImGui::TextDisabled("SAVED TAKES - Assets/Cinematics");
                const std::vector<std::string> files =
                    Binax::CameraDirector::ListTakeFiles();
                if (std::find(files.begin(), files.end(), cineSelectedFile) ==
                    files.end())
                    cineSelectedFile.clear();

                std::string playAfterList;
                if (files.empty())
                {
                    ImGui::TextDisabled(
                        "No camera takes yet. Record one and save it above.");
                }
                else
                {
                    ImGui::BeginChild("##CinematicTakeList",
                                      ImVec2(0.0f, 126.0f), true);
                    for (const std::string &file : files)
                    {
                        const std::filesystem::path path =
                            Binax::Paths::FromUtf8(file);
                        const std::string stem =
                            Binax::Paths::ToUtf8(path.stem());
                        const bool selected = file == cineSelectedFile;
                        if (ImGui::Selectable(
                                stem.c_str(), selected,
                                ImGuiSelectableFlags_AllowDoubleClick))
                        {
                            cineSelectedFile = file;
                            std::snprintf(cineTakeName, sizeof(cineTakeName),
                                          "%s", stem.c_str());
                            if (ImGui::IsMouseDoubleClicked(
                                    ImGuiMouseButton_Left))
                                playAfterList = file;
                        }
                    }
                    ImGui::EndChild();
                    ImGui::BeginDisabled(cineSelectedFile.empty());
                    if (ImGui::Button("Play selected", ImVec2(-1.0f, 0.0f)))
                        playAfterList = cineSelectedFile;
                    ImGui::EndDisabled();
                }
                if (!playAfterList.empty())
                    PlayCinematicFile(playAfterList);

                ImGui::Separator();
                ImGui::TextDisabled(
                    "Lua: Cinematics.Play(\"TakeName\")  |  F8 window  |  F9 record  |  F10 play/pause");
            }
            ImGui::End();
            if (!open)
                editorUI.SetCinematicsWindowOpen(false);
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

            if (playerMode)
            {
                if (static_cast<uint32_t>(viewport.GetSize().x) != window.GetWidth() ||
                    static_cast<uint32_t>(viewport.GetSize().y) != window.GetHeight())
                    viewport.Resize(window.GetWidth(), window.GetHeight());
            }
            else
            {
                editorUI.SyncViewportSize();
            }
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
                if (playerMode)
                    window.SetShouldClose(true);
                else if (Binax::GameMode::IsActive())
                    Binax::GameMode::SetActive(false);
                else
                    window.SetShouldClose(true);
            }

            if (!playerMode &&
                Binax::Input::IsKeyJustPressed(GLFW_KEY_F6) &&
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

            auto &cameraDirector = Binax::CameraDirector::Get();
            const Binax::CameraDirector::PlaybackState cineStateAtFrameStart =
                cameraDirector.GetState();
            const bool cineDrivesAtFrameStart = cameraDirector.IsDriving();
            if (!cineDrivesAtFrameStart)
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

            const bool cineDrivesNow = cameraDirector.IsDriving();
            if (playerMode)
            {
                editorCamera.SetMouseOver(false);
                editorCamera.SetGizmoActive(false);
            }
            else
            {
                editorCamera.SetMouseOver(!gameMode && !cineDrivesNow &&
                                          editorUI.IsViewportHovered());
                editorCamera.SetGizmoActive(!gameMode && !cineDrivesNow &&
                                            editorUI.IsGizmoUsing());
            }

            if (!gameMode && !playerMode)
            {
                if (!cineDrivesNow)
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

            if ((!playerMode && editorUI.ConsumeCameraTeleported()) ||
                editorCamera.ConsumeMotionStarted() ||
                editorCamera.ConsumeMotionStopped())
            {
                renderer.ResetTAAHistory();
            }

            renderer.SetTAAEnabled(frameTAA.Enabled);
            renderer.ClearGBuffer();

            if (!playerMode && Binax::Input::IsKeyJustPressed(GLFW_KEY_F5) &&
                !ImGui::GetIO().WantTextInput)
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

            {
                const auto CurrentCameraPose = [&]()
                {
                    return Binax::CameraPose{
                        editorCamera.GetPosition(),
                        editorCamera.GetOrientation(),
                        editorCamera.GetFOV(),
                        editorCamera.GetNearPlane(),
                        editorCamera.GetFarPlane()};
                };

                const bool shortcutsAllowed =
                    !playerMode &&
                    !ImGui::GetIO().WantTextInput &&
                    !ImGui::IsAnyItemActive();
                bool recordingStartedThisFrame = false;
                if (shortcutsAllowed)
                {
                    const bool shift =
                        Binax::Input::IsKeyPressed(GLFW_KEY_LEFT_SHIFT) ||
                        Binax::Input::IsKeyPressed(GLFW_KEY_RIGHT_SHIFT);

                    if (Binax::Input::IsKeyJustPressed(GLFW_KEY_F8))
                    {
                        editorUI.SetCinematicsWindowOpen(
                            !editorUI.IsCinematicsWindowOpen());
                    }

                    if (Binax::Input::IsKeyJustPressed(GLFW_KEY_F9))
                    {
                        if (cameraDirector.IsRecording())
                        {
                            const bool ok =
                                cameraDirector.StopRecording(CurrentCameraPose());
                            if (ok)
                            {
                                BINAX_LOG_INFO(
                                    "Cinematics: recorded '{}' ({} keys, {:.2f} s)",
                                    cameraDirector.GetDraftRecording().Name,
                                    cameraDirector.GetRecordingKeyCount(),
                                    cameraDirector.GetDraftRecording().Duration);
                                editorUI.Notify(
                                    ImGuiToastType_Success, 2600,
                                    "Camera take recorded: %.2f s, %u keys",
                                    cameraDirector.GetDraftRecording().Duration,
                                    cameraDirector.GetRecordingKeyCount());
                            }
                            else
                            {
                                BINAX_LOG_WARN(
                                    "Cinematics: recording is too short to play");
                                editorUI.Notify(
                                    ImGuiToastType_Warning, 3200,
                                    "Recording is too short - record at least one frame");
                            }
                            editorUI.SetCinematicsWindowOpen(true);
                        }
                        else
                        {
                            cameraDirector.StartRecording(CurrentCameraPose());
                            recordingStartedThisFrame = true;
                            BINAX_LOG_INFO("Cinematics: recording started");
                            editorUI.Notify(
                                ImGuiToastType_Info, 2400,
                                "Recording camera - press F9 to stop");
                        }
                    }

                    if (Binax::Input::IsKeyJustPressed(GLFW_KEY_F10) &&
                        !cameraDirector.IsRecording())
                    {
                        if (shift)
                        {
                            if (cameraDirector.GetState() !=
                                Binax::CameraDirector::PlaybackState::Idle)
                            {
                                cameraDirector.Stop();
                                BINAX_LOG_INFO("Cinematics: playback stopped");
                            }
                        }
                        else if (cameraDirector.IsPlaying())
                        {
                            cameraDirector.Pause();
                        }
                        else if (cameraDirector.IsPaused())
                        {
                            cameraDirector.Resume();
                        }
                        else
                        {
                            const bool loop = cameraDirector.IsLooping();
                            const Binax::CameraTake &draft =
                                cameraDirector.GetDraftRecording();
                            const Binax::CameraTake &current =
                                cameraDirector.GetCurrentTake();
                            bool started = false;
                            if (draft.Validate(nullptr))
                            {
                                started = cameraDirector.Play(draft, loop, true);
                            }
                            else if (current.Validate(nullptr))
                            {
                                started = cameraDirector.Play(current, loop, true);
                            }
                            if (!started)
                            {
                                editorUI.SetCinematicsWindowOpen(true);
                                BINAX_LOG_WARN(
                                    "Cinematics: no recorded take to play yet");
                            }
                        }
                    }
                }

                const bool wasDriving = cameraDirector.IsDriving();
                cameraDirector.Update(delta);
                if (cameraDirector.IsDriving() ||
                    (wasDriving && cameraDirector.IsFinished()))
                {
                    entt::entity editorCameraEntity = entt::null;
                    for (auto entity : cameraView)
                    {
                        editorCameraEntity = entity;
                        break;
                    }
                    entt::entity playerCameraEntity = entt::null;
                    if (gameMode)
                        playerCameraEntity =
                            Binax::GameMode::FindCameraEntity(registry);

                    ApplyCinematicPoseToView(
                        registry, editorCameraEntity, playerCameraEntity,
                        editorCamera, cameraDirector.GetCurrentPose());
                    editorUI.SetCameraMatrices(
                        editorCamera.GetViewMatrix(),
                        editorCamera.GetProjectionMatrix());
                }

                if (cameraDirector.IsRecording() &&
                    !recordingStartedThisFrame)
                {
                    if (!cameraDirector.RecordFrame(delta,
                                                    CurrentCameraPose()))
                    {
                        static bool s_RecordFrameWarningShown = false;
                        if (!s_RecordFrameWarningShown)
                        {
                            BINAX_LOG_WARN(
                                "Cinematics: a recording frame was rejected "
                                "(invalid camera pose or delta)");
                            s_RecordFrameWarningShown = true;
                        }
                    }
                }

                if (cineStateAtFrameStart != cameraDirector.GetState())
                    renderer.ResetTAAHistory();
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

                if (!playerMode && editorUI.ConsumePendingSaveProbes())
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

            if (!playerMode)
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

            if (!playerMode && editorUI.IsWireframeMode())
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

            if (playerMode)
            {
                // No ImGui/docks in the player: present the final LDR viewport
                // straight to the swap-chain backbuffer.
                glBindFramebuffer(GL_READ_FRAMEBUFFER, viewport.GetFBO());
                glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
                glBlitFramebuffer(
                    0, 0, static_cast<int>(viewport.GetSize().x),
                    static_cast<int>(viewport.GetSize().y),
                    0, 0, static_cast<int>(window.GetWidth()),
                    static_cast<int>(window.GetHeight()),
                    GL_COLOR_BUFFER_BIT, GL_LINEAR);
                glBindFramebuffer(GL_FRAMEBUFFER, 0);
            }
            else
            {
                editorUI.Draw();
            }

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
        Binax::UI::UISystem::Get().Clear();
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
        if (playerMode)
        {
            Binax::AssetSystem::Get().Shutdown();
            Binax::Paths::ClearProjectRoot();
            Binax::Log::SetProjectLogFile({});
        }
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
