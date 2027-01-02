#include <glad/glad.h>
#include "EditorUI.h"
#include "Editor/AssetPipelinePanel.h"
#include "Editor/MaterialPreview.h"
#include "Assets/AssetSystem.h"
#include "Viewport.h"
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>
#include <GLFW/glfw3.h>
#include "Core/Input.h"
#include "Input/InputActions.h"
#include "ECS/Components/Transform.h"
#include "ECS/Components/MeshComponent.h"
#include "ECS/Components/MaterialComponent.h"
#include "ECS/Components/LightComponent.h"
#include "ECS/Components/LensFlareComponent.h"
#include "ECS/Components/VolumetricLightShaftComponent.h"
#include "ECS/Components/CameraComponent.h"
#include "ECS/Components/NameComponent.h"
#include "ECS/Components/EditorCameraComponent.h"
#include "ECS/Components/SystemEntityTag.h"
#include "ECS/Components/SkyboxComponent.h"
#include "ECS/Components/PostProcessComponent.h"
#include "ECS/Components/DecalComponent.h"
#include "ECS/Components/ParentComponent.h"
#include "ECS/Components/EntityFlags.h"
#include "ECS/Systems/TransformSystem.h"
#include "ECS/Components/AnimatorComponent.h"
#include "ECS/Components/BoxColliderComponent.h"
#include "ECS/Components/SphereColliderComponent.h"
#include "ECS/Components/CapsuleColliderComponent.h"
#include "ECS/Components/RigidbodyComponent.h"
#include "ECS/Components/RagdollComponent.h"
#include "ECS/Components/AudioSourceComponent.h"
#include "Physics/RagdollSystem.h"
#include "ECS/Components/ScriptComponent.h"
#include "Scripting/ScriptSystem.h"
#include "ECS/Components/AudioReverbZoneComponent.h"
#include "ECS/Components/CharacterControllerComponent.h"
#include "Core/GameMode.h"
#include "ECS/Components/PlayerCameraComponent.h"
#include "UI/UISystem.h"
#include "Audio/AudioReverbLibrary.h"
#include "Serialization/AudioReverbSerializer.h"
#include "Audio/AudioReverbZoneSolver.h"
#include "Physics/PhysicsWorld.h"
#include "Physics/PhysicsLayerSettings.h"
#include "Renderer/Skeleton.h"
#include "Renderer/AnimationClip.h"
#include "Renderer/Mesh.h"
#include "Renderer/MeshLibrary.h"
#include "Renderer/MaterialLibrary.h"
#include "Renderer/im_anim.h"
#include "Renderer/MeshImporter.h"
#include "Renderer/ReflectionProbeLibrary.h"
#include "Utils/Log.h"
#include "Serialization/SceneSerializer.h"
#include "ECS/Components/PrefabInstanceComponent.h"
#include "Prefab/PrefabSystem.h"
#include "Prefab/PrefabSerializer.h"
#include "Particles/ParticleSystem.h"
#include "ECS/Components/LodComponent.h"
#include "LOD/LodAsset.h"
#include "LOD/LodGenerator.h"
#include "LOD/LodLibrary.h"
#include "LOD/LodSettings.h"
#include "Serialization/MaterialSerializer.h"
#include "Serialization/PostProcessSerializer.h"
#include "Utils/AssetPaths.h"
#include "Project/ProjectLayout.h"
#include "Editor/EditorGizmoProjection.h"
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtx/matrix_decompose.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/matrix_inverse.hpp>
#include <filesystem>
#include <fstream>
#include "ImGuizmo.h"
#include "imgui_internal.h"
#include "Reflect/Reflection.h"
#include "Reflect/ComponentRegistry.h"
#include "Reflect/EngineReflection.h"
#include "Editor/PropertyWidgets.h"
#include "Serialization/PropertySerializer.h"
#include "Serialization/MeshCache.h"
#include "Utils/FileIO.h"
#include "Utils/Paths.h"
#include "Utils/PlatformDialogs.h"
#include "imgui_notify.h"
#include <stb/stb_image.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstdarg>

namespace {
std::string SanitizeFileName(const std::string& name)
{
    std::string out;
    out.reserve(name.size());
    for (char c : name)
    {
        switch (c) {
        case '\\': case '/': case ':': case '*': case '?':
        case '"':  case '<': case '>': case '|':
            out.push_back('_'); break;
        default:
            out.push_back(c); break;
        }
    }
    if (out.empty()) out = "mesh";
    return out;
}

std::string ToLowerAscii(const std::string& s)
{
    std::string out = s;
    for (char& c : out)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

// Extracts an editable TRS from an affine matrix without ever failing on a
// collapsed/reflected scale.  glm::decompose returns false for singular
// matrices, which used to leave the gizmo stuck on a mesh.  Here the rotation
// falls back to the previous orientation only for a degenerate axis, and the
// scale is recovered as signed lengths along that basis (so reflections and
// negative scale stay intact).
void DecomposeGizmoMatrix(const glm::mat4& m, const Binax::Transform& fallback,
                          glm::vec3& translation, glm::quat& rotation,
                          glm::vec3& scale)
{
    translation = glm::vec3(m[3]);
    const glm::vec3 c0(m[0]);
    const glm::vec3 c1(m[1]);
    const glm::vec3 c2(m[2]);
    const glm::mat3 fb = glm::mat3_cast(fallback.Rotation);

    const float eps = 1e-8f;
    glm::vec3 ux, uy, uz;
    if (glm::dot(c0, c0) > eps)
        ux = glm::normalize(c0);
    else
        ux = fb[0];

    if (glm::dot(c1, c1) > eps)
    {
        uy = c1 - ux * glm::dot(ux, c1);
        if (glm::dot(uy, uy) > eps)
            uy = glm::normalize(uy);
        else
            uy = fb[1] - ux * glm::dot(ux, fb[1]);
    }
    else
    {
        uy = fb[1] - ux * glm::dot(ux, fb[1]);
    }
    if (glm::dot(uy, uy) <= eps)
    {
        // Column 0 and column 1 are parallel (or both collapsed): pick any
        // axis perpendicular to ux instead of producing a NaN quaternion.
        uy = std::abs(ux.y) < 0.9f
                 ? glm::cross(ux, glm::vec3(0.0f, 1.0f, 0.0f))
                 : glm::cross(ux, glm::vec3(1.0f, 0.0f, 0.0f));
    }
    uy = glm::normalize(uy);
    uz = glm::cross(ux, uy);
    if (glm::dot(uz, uz) <= eps)
    {
        uz = fb[2];
        uy = glm::cross(uz, ux);
    }
    uz = glm::normalize(uz);

    const glm::mat3 basis(ux, uy, uz);
    rotation = glm::normalize(glm::quat_cast(basis));
    scale.x = glm::dot(ux, c0);
    scale.y = glm::dot(uy, c1);
    scale.z = glm::dot(uz, c2);
}

GLuint UploadMaterialPreviewTexture(const std::vector<unsigned char>& rgba, int size)
{
    if (rgba.empty() || size <= 0)
        return 0;

    GLint previousTexture = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &previousTexture);

    GLuint texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, size, size, 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, rgba.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, (GLuint)previousTexture);
    return texture;
}

struct MaterialEditorPreviewCache
{
    std::string Signature;
    GLuint Diffuse = 0;
    GLuint Normal = 0;
    int Size = 0;
};

MaterialEditorPreviewCache g_MaterialEditorPreview;

GLuint LoadEditorIcon(const std::string& path)
{
    using namespace Binax;
    static std::unordered_map<std::string, GLuint> s_Cache;
    auto it = s_Cache.find(path);
    if (it != s_Cache.end())
        return it->second;

    GLuint texture = 0;
    std::FILE* file = OpenFileUtf8(Paths::Resolve(path));
    if (file)
    {
        stbi_set_flip_vertically_on_load(0);
        int width = 0, height = 0, channels = 0;
        unsigned char* pixels =
            stbi_load_from_file(file, &width, &height, &channels, 4);
        std::fclose(file);
        if (pixels && width > 0 && height > 0)
        {
            GLint previousTexture = 0;
            glGetIntegerv(GL_TEXTURE_BINDING_2D, &previousTexture);
            glGenTextures(1, &texture);
            glBindTexture(GL_TEXTURE_2D, texture);
            glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0,
                         GL_RGBA, GL_UNSIGNED_BYTE, pixels);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glBindTexture(GL_TEXTURE_2D, (GLuint)previousTexture);
        }
        if (pixels)
            stbi_image_free(pixels);
    }
    if (texture == 0)
        BINAX_LOG_WARN("Editor icon not found or failed to decode: '{}'", path);
    s_Cache[path] = texture;
    return texture;
}

// When an importable asset is selected in the Asset Browser, the Inspector
// temporarily becomes that asset's Import Settings page.
bool DrawInspectorAssetImportSettings(const std::string& assetPath)
{
    using namespace Binax;
    if (assetPath.empty())
        return false;

    AssetSystem& system = AssetSystem::Get();
    AssetGuid guid;
    if (!system.FindGuidBySource(assetPath, guid))
        return false;

    const std::vector<AssetInfo> infos = system.GetAssetInfos();
    auto it = std::find_if(infos.begin(), infos.end(),
                           [&](const AssetInfo& info)
                           {
                               return info.asset.guid == guid;
                           });
    if (it == infos.end() ||
        (it->asset.type != AssetType::Texture &&
         it->asset.type != AssetType::Model &&
         it->asset.type != AssetType::Audio))
        return false;

    const AssetInfo& info = *it;
    ImGui::TextColored(ImVec4(0.45f, 0.72f, 1.0f, 1.0f), "IMPORT SETTINGS");
    ImGui::Separator();
    ImGui::TextWrapped("%s", info.asset.source.c_str());
    ImGui::TextDisabled("%s  |  %s", AssetTypeName(info.asset.type),
                        info.asset.guid.c_str());

    AssetMeta meta;
    if (!info.metaValid || !system.GetMeta(info.asset.guid, meta))
    {
        ImGui::TextWrapped("Metadata is unavailable. Fix the .bxspec sidecar first.");
        return true;
    }

    static AssetGuid feedbackGuid;
    static std::string feedbackMessage;
    static bool feedbackFailed = false;
    if (feedbackGuid != info.asset.guid)
    {
        feedbackGuid = info.asset.guid;
        feedbackMessage.clear();
        feedbackFailed = false;
    }

    ImGui::Separator();
    DrawAssetImportSettingsControls(info, meta, feedbackMessage, feedbackFailed);
    if (!feedbackMessage.empty())
    {
        ImGui::PushStyleColor(ImGuiCol_Text, feedbackFailed
            ? ImVec4(1.0f, 0.46f, 0.42f, 1.0f)
            : ImVec4(0.55f, 0.84f, 0.64f, 1.0f));
        ImGui::TextWrapped("%s", feedbackMessage.c_str());
        ImGui::PopStyleColor();
    }
    ImGui::Separator();
    ImGui::TextDisabled("Select an entity to return to the entity Inspector.");
    return true;
}

} 

namespace Binax {

EditorUI::EditorUI(GLFWwindow* window, entt::registry& registry)
    : m_Registry(registry)
{
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.ConfigWindowsMoveFromTitleBarOnly = true;

    ApplyModernDarkStyle();
    LoadEditorFont();

    ImGui_ImplGlfw_InitForOpenGL(window, true);
    ImGui_ImplOpenGL3_Init("#version 460");

    std::string layoutError;
    const std::filesystem::path layoutPath =
        AssetSystem::Get().GetProject().GetLayoutFile();
    m_LayoutFilePath = Paths::ToUtf8(layoutPath);
    if (!ProjectLayout::PrepareFile(layoutPath, layoutError))
        BINAX_LOG_WARN("Editor layout: {}", layoutError);
    // PrepareFile writes the shipped default only when the file is missing and
    // strips legacy transient sections from an existing file.  From here on
    // ImGui owns the standard timer autosave through io.IniFilename.
    io.IniFilename = m_LayoutFilePath.c_str();
    ImGui::LoadIniSettingsFromDisk(m_LayoutFilePath.c_str());

    UI::UISystem::Get().Clear();
    UI::UISystem::Get().SyncScene(m_Registry);
    EnsureUIEditingDocument();

    InitComponentFactory();

    ResetUndo();
}

EditorUI::~EditorUI()
{
    SaveLayout();
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
}

namespace
{
ImVec2 UIHandlePoint(ImVec2 min, ImVec2 max, int handle)
{
    const float midX = (min.x + max.x) * 0.5f;
    const float midY = (min.y + max.y) * 0.5f;
    switch (handle)
    {
    case 0: return ImVec2(min.x, min.y);
    case 1: return ImVec2(midX, min.y);
    case 2: return ImVec2(max.x, min.y);
    case 3: return ImVec2(max.x, midY);
    case 4: return ImVec2(max.x, max.y);
    case 5: return ImVec2(midX, max.y);
    case 6: return ImVec2(min.x, max.y);
    default: return ImVec2(min.x, midY);
    }
}

void ComputeUIViewportTransform(const UI::UIDocument& doc, ImVec2 vpPos, ImVec2 vpSize,
                                float zoom, glm::vec2 pan, glm::vec2& origin,
                                float& scale)
{
    const float fit = std::min(vpSize.x / static_cast<float>(std::max(doc.CanvasWidth, 1)),
                               vpSize.y / static_cast<float>(std::max(doc.CanvasHeight, 1)));
    scale = std::max(fit * 0.90f * zoom, 0.02f);
    const glm::vec2 canvasSize(static_cast<float>(doc.CanvasWidth) * scale,
                               static_cast<float>(doc.CanvasHeight) * scale);
    origin = glm::vec2(vpPos.x + (vpSize.x - canvasSize.x) * 0.5f + pan.x,
                       vpPos.y + (vpSize.y - canvasSize.y) * 0.5f + pan.y);
}

entt::entity FindUISceneReference(entt::registry& registry, const std::string& path)
{
    const std::string key = UI::UISystem::NormalizePath(path);
    auto view = registry.view<UI::UIScreenRefComponent>();
    for (entt::entity entity : view)
    {
        if (UI::UISystem::NormalizePath(view.get<UI::UIScreenRefComponent>(entity).ConfigPath) == key)
            return entity;
    }
    return entt::null;
}
} // namespace

void EditorUI::SetUIEditingDocument(const std::string& path)
{
    if (path.empty())
        return;
    UI::UISystem& system = UI::UISystem::Get();
    UI::UIDocument* document = system.LoadDocument(path, false);
    if (!document)
        return;
    if (m_UIEditingPath == document->Path)
        return;
    if (!m_UIEditingPath.empty())
    {
        if (UI::UIDocument* previous = system.FindDocument(m_UIEditingPath);
            previous && previous->Dirty)
            system.SaveDocument(m_UIEditingPath);
        system.SetEditorPinned(m_UIEditingPath, false);
    }
    m_UIEditingPath = document->Path;
    system.SetEditorPinned(m_UIEditingPath, true);
    m_UIEditorEntity = entt::null;
    m_UIDragging = false;
    m_UIResizing = false;
    m_UIResizeHandle = -1;
}

void EditorUI::EnsureUIEditingDocument()
{
    UI::UISystem& system = UI::UISystem::Get();
    if (!m_UIEditingPath.empty() && system.FindDocument(m_UIEditingPath))
    {
        if (m_UIEditorEntity != entt::null)
        {
            UI::UIDocument* current = system.FindDocument(m_UIEditingPath);
            if (!current || !current->Registry.valid(m_UIEditorEntity))
                m_UIEditorEntity = entt::null;
        }
        return;
    }
    m_UIEditingPath.clear();
    m_UIEditorEntity = entt::null;
    if (m_SelectedEntity != entt::null && m_Registry.valid(m_SelectedEntity))
    {
        if (const auto* ref = m_Registry.try_get<UI::UIScreenRefComponent>(m_SelectedEntity))
        {
            SetUIEditingDocument(ref->ConfigPath);
            if (!m_UIEditingPath.empty())
                return;
        }
    }
    auto refs = m_Registry.view<UI::UIScreenRefComponent>();
    for (entt::entity entity : refs)
    {
        const auto& ref = refs.get<UI::UIScreenRefComponent>(entity);
        if (!ref.ConfigPath.empty())
        {
            SetUIEditingDocument(ref.ConfigPath);
            if (!m_UIEditingPath.empty())
                return;
        }
    }
    const std::vector<std::string> paths = system.AllDocumentPaths();
    if (!paths.empty())
        SetUIEditingDocument(paths.front());
}

void EditorUI::SelectUIEntity(const std::string& path, entt::entity entity)
{
    UI::UIDocument* document = UI::UISystem::Get().FindDocument(path);
    if (!document || entity == entt::null || !document->Registry.valid(entity))
        return;
    SetUIEditingDocument(document->Path);
    const entt::entity sceneRef = FindUISceneReference(m_Registry, document->Path);
    if (sceneRef != entt::null)
        SelectOnly(sceneRef);
    else
    {
        m_SelectedEntities.clear();
        m_SelectedEntity = entt::null;
    }
    m_UIEditorEntity = entity;
}

void EditorUI::CreateUIScreen()
{
    UI::UISystem& system = UI::UISystem::Get();
    const std::string path = system.MakeDefaultPath(m_Registry);
    UI::UIDocument* document = system.LoadDocument(path, true);
    if (!document)
    {
        Notify(ImGuiToastType_Error, 3200, "Could not create %s", path.c_str());
        return;
    }
    int sortOrder = 0;
    auto refs = m_Registry.view<UI::UIScreenRefComponent>();
    for (entt::entity entity : refs)
        sortOrder = std::max(sortOrder, refs.get<UI::UIScreenRefComponent>(entity).SortOrder + 1);

    const entt::entity sceneEntity = m_Registry.create();
    m_Registry.emplace<Transform>(sceneEntity);
    m_Registry.emplace<UI::UIScreenRefComponent>(
        sceneEntity, UI::UIScreenRefComponent{path, true, true, sortOrder});
    std::filesystem::path displayPath = Paths::FromUtf8(path);
    m_Registry.emplace<NameComponent>(sceneEntity,
                                      "UI Screen - " + Paths::ToUtf8(displayPath.stem()));
    m_Viewport2D = true;
    entt::entity root = entt::null;
    for (auto entity : document->Registry.view<UI::UIRectComponent>())
    {
        const auto* parent = document->Registry.try_get<ParentComponent>(entity);
        if (!parent || parent->Parent == entt::null)
        {
            root = entity;
            break;
        }
    }
    if (root != entt::null)
        SelectUIEntity(path, root);
    else
        SelectOnly(sceneEntity);
    InvalidateHierarchyCache();
    RecordUndo();
    BINAX_LOG_INFO("Created BinaxUI screen '{}'", path);
    Notify(ImGuiToastType_Success, 2600, "BinaxUI screen created: %s", path.c_str());
}

void EditorUI::CreateUIWidget(const std::string& typeName)
{
    EnsureUIEditingDocument();
    UI::UISystem& system = UI::UISystem::Get();
    UI::UIDocument* document = system.FindDocument(m_UIEditingPath);
    if (!document)
    {
        CreateUIScreen();
        document = system.FindDocument(m_UIEditingPath);
        if (!document)
            return;
    }
    entt::entity parent = entt::null;
    if (m_UIEditorEntity != entt::null && document->Registry.valid(m_UIEditorEntity) &&
        typeName != "Canvas" && typeName != "Group")
        parent = m_UIEditorEntity;
    if (parent == entt::null && typeName != "Canvas")
    {
        for (auto entity : document->Registry.view<UI::UIRectComponent>())
        {
            const auto* pc = document->Registry.try_get<ParentComponent>(entity);
            if ((!pc || pc->Parent == entt::null) &&
                document->Registry.any_of<UI::UICanvasGroupComponent>(entity))
            {
                parent = entity;
                break;
            }
        }
    }
    if (typeName == "Group" && parent == entt::null)
        parent = m_UIEditorEntity;
    const entt::entity entity = system.AddElement(*document, typeName, parent, typeName);
    const std::string documentPath = document->Path;
    system.SaveDocument(documentPath);
    SelectUIEntity(documentPath, entity);
    m_Viewport2D = true;
    InvalidateHierarchyCache();
    Notify(ImGuiToastType_Success, 2000, "%s added to %s", typeName.c_str(), documentPath.c_str());
}

void EditorUI::DrawUIHierarchy()
{
    EnsureUIEditingDocument();
    UI::UIDocument* document = UI::UISystem::Get().FindDocument(m_UIEditingPath);
    if (!document)
        return;

    ImGui::SeparatorText("BinaxUI");
    ImGui::TextDisabled("%s", document->Path.c_str());
    if (ImGui::SmallButton("Save .bxcfg"))
    {
        if (UI::UISystem::Get().SaveDocument(document->Path))
            Notify(ImGuiToastType_Success, 1800, "Saved %s", document->Path.c_str());
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("2D Edit"))
    {
        m_Viewport2D = true;
        m_UIZoom = 1.0f;
        m_UIPan = glm::vec2(0.0f);
    }

    const std::string filter = ToLowerAscii(m_HierarchySearch);
    if (!filter.empty() &&
        ToLowerAscii(document->Path + " " + document->Path).find(filter) == std::string::npos)
    {
        bool any = false;
        for (auto entity : document->Registry.view<NameComponent>())
            if (ToLowerAscii(document->Registry.get<NameComponent>(entity).Name).find(filter) != std::string::npos)
                any = true;
        if (!any)
            return;
    }

    auto& registry = document->Registry;
    std::unordered_map<entt::entity, std::vector<entt::entity>> children;
    std::vector<entt::entity> roots;
    auto sortNodes = [&](std::vector<entt::entity>& nodes)
    {
        std::sort(nodes.begin(), nodes.end(), [&](entt::entity a, entt::entity b)
        {
            const auto* ra = registry.try_get<UI::UIRectComponent>(a);
            const auto* rb = registry.try_get<UI::UIRectComponent>(b);
            const int za = ra ? ra->ZOrder : 0;
            const int zb = rb ? rb->ZOrder : 0;
            if (za != zb)
                return za < zb;
            return static_cast<uint32_t>(a) < static_cast<uint32_t>(b);
        });
    };
    for (auto entity : registry.view<UI::UIRectComponent>())
    {
        const auto* pc = registry.try_get<ParentComponent>(entity);
        if (pc && pc->Parent != entt::null && registry.valid(pc->Parent) &&
            registry.any_of<UI::UIRectComponent>(pc->Parent))
            children[pc->Parent].push_back(entity);
        else
            roots.push_back(entity);
    }
    sortNodes(roots);
    for (auto& [_, nodes] : children)
        sortNodes(nodes);

    std::function<void(entt::entity)> drawNode = [&](entt::entity entity)
    {
        if (!registry.valid(entity))
            return;
        const auto* name = registry.try_get<NameComponent>(entity);
        const std::string display = name ? name->Name : "Element";
        if (!filter.empty() && ToLowerAscii(display).find(filter) == std::string::npos &&
            !children.count(entity))
            return;
        ImGui::PushID(static_cast<int>(static_cast<uint32_t>(entity)));
        ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow |
                                   ImGuiTreeNodeFlags_OpenOnDoubleClick |
                                   ImGuiTreeNodeFlags_SpanAvailWidth;
        if (m_UIEditorEntity == entity)
            flags |= ImGuiTreeNodeFlags_Selected;
        if (!children.count(entity))
            flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
        const bool open = ImGui::TreeNodeEx("##ui_node", flags, "%s", display.c_str());
        const bool clicked = ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen();
        if (clicked)
            SelectUIEntity(document->Path, entity);
        if (open && children.count(entity))
        {
            for (entt::entity child : children[entity])
                drawNode(child);
            ImGui::TreePop();
        }
        ImGui::PopID();
    };
    for (entt::entity root : roots)
        drawNode(root);
}

void EditorUI::DrawUIInspector(UI::UIDocument& document, entt::entity entity)
{
    UI::UISystem& system = UI::UISystem::Get();
    ImGui::TextColored(ImVec4(0.34f, 0.76f, 1.0f, 1.0f), "BINAXUI ELEMENT");
    ImGui::TextWrapped("%s", system.ElementPath(document, entity).c_str());
    ImGui::TextDisabled("%s", document.Path.c_str());
    int canvasSize[2] = {document.CanvasWidth, document.CanvasHeight};
    ImGui::SetNextItemWidth(220.0f);
    if (ImGui::InputInt2("Canvas Resolution", canvasSize,
                         ImGuiInputTextFlags_CharsDecimal))
    {
        document.CanvasWidth = std::clamp(canvasSize[0], 64, 16384);
        document.CanvasHeight = std::clamp(canvasSize[1], 64, 16384);
        document.Dirty = true;
        document.LayoutDirty = true;
    }
    if (ImGui::Button("Save .bxcfg", ImVec2(130.0f, 0.0f)))
    {
        if (system.SaveDocument(document.Path))
            Notify(ImGuiToastType_Success, 1800, "Saved %s", document.Path.c_str());
    }
    ImGui::SameLine();
    if (ImGui::Button("2D Viewport", ImVec2(130.0f, 0.0f)))
    {
        m_Viewport2D = true;
        m_UIZoom = 1.0f;
        m_UIPan = glm::vec2(0.0f);
    }
    ImGui::Separator();

    for (const auto& entryPtr : Reflect::ComponentRegistry::Get().All())
    {
        const auto& entry = *entryPtr;
        if (entry.Name == "UI Screen Reference" ||
            !entry.Has(document.Registry, entity))
            continue;
        ImGui::PushID(entry.TypeId);
        ImGui::TextUnformatted(entry.Name.c_str());
        ImGui::Indent();
        void* object = entry.GetPtr(document.Registry, entity);
        const Reflect::ClassInfo* info =
            Reflect::TypeRegistry::Get().Find(entry.TypeId);
        if (object && info)
        {
            for (const auto& property : info->Properties)
            {
                if (PropertyWidgets::Draw(object, property))
                {
                    document.Dirty = true;
                    document.LayoutDirty = true;
                }
            }
        }
        ImGui::Unindent();
        ImGui::Separator();
        ImGui::PopID();
    }
    ImGui::TextDisabled("Enable Preview in the 2D viewport toolbar (or Game View F6) to test input.");
}

void EditorUI::DrawUIViewportOverlay(ImDrawList* drawList, ImVec2 vpPos, ImVec2 vpSize,
                                     UI::UIDocument& document)
{
    if (!drawList || !m_Viewport2D)
        return;
    glm::vec2 origin;
    float scale = 1.0f;
    ComputeUIViewportTransform(document, vpPos, vpSize, m_UIZoom, m_UIPan, origin, scale);
    const ImVec2 clipMax(vpPos.x + vpSize.x, vpPos.y + vpSize.y);

    for (entt::entity entity : document.DrawOrder)
    {
        const UI::UILayout* layout = UI::UISystem::Get().GetLayout(document, entity);
        if (!layout || !layout->Visible)
            continue;
        const ImVec2 min(origin.x + layout->Pos.x * scale, origin.y + layout->Pos.y * scale);
        const ImVec2 max(min.x + layout->Size.x * scale, min.y + layout->Size.y * scale);
        if (max.x < vpPos.x || max.y < vpPos.y || min.x > clipMax.x || min.y > clipMax.y)
            continue;
        const bool selected = entity == m_UIEditorEntity;
        if (!selected)
        {
            drawList->AddRect(min, max, IM_COL32(96, 160, 224, 72), 0.0f, 0,
                              1.0f);
            continue;
        }
        drawList->AddRect(min, max, IM_COL32(86, 204, 255, 255), 0.0f, 0, 2.0f);
        drawList->AddRect(ImVec2(min.x - 1.0f, min.y - 1.0f),
                          ImVec2(max.x + 1.0f, max.y + 1.0f),
                          IM_COL32(8, 20, 32, 220), 0.0f, 0, 1.0f);
        for (int handle = 0; handle < 8; ++handle)
        {
            const ImVec2 center = UIHandlePoint(min, max, handle);
            const float half = 4.0f;
            drawList->AddRectFilled(ImVec2(center.x - half, center.y - half),
                                    ImVec2(center.x + half, center.y + half),
                                    IM_COL32(245, 251, 255, 255), 1.0f);
            drawList->AddRect(ImVec2(center.x - half, center.y - half),
                              ImVec2(center.x + half, center.y + half),
                              IM_COL32(36, 150, 228, 255), 1.0f, 0, 1.5f);
        }
    }
}

void EditorUI::DrawUIViewport(ImDrawList* drawList, ImVec2 vpPos, ImVec2 vpSize,
                              float delta)
{
    EnsureUIEditingDocument();
    UI::UISystem& system = UI::UISystem::Get();
    UI::UIDocument* document = system.FindDocument(m_UIEditingPath);
    if (!document || !drawList)
        return;
    if (m_UIEditorEntity != entt::null && !document->Registry.valid(m_UIEditorEntity))
        m_UIEditorEntity = entt::null;

    // 2D editing shows the authored (neutral) presentation.  The optional
    // in-viewport Preview toggle runs the real interactive ImAnim renderer.
    const bool preview = m_UIPreview;
    document->EditorNeutral = !preview;
    if (!preview)
    {
        for (auto& [_, state] : document->Widgets)
        {
            state.DropdownOpen = false;
            state.PressedInside = false;
            state.DraggingSlider = false;
        }
    }

    const ImVec2 vpMax(vpPos.x + vpSize.x, vpPos.y + vpSize.y);
    drawList->AddRectFilled(vpPos, vpMax, IM_COL32(12, 15, 20, 255));
    glm::vec2 origin;
    float scale = 1.0f;
    ComputeUIViewportTransform(*document, vpPos, vpSize, m_UIZoom, m_UIPan, origin, scale);
    const ImVec2 canvasMin(origin.x, origin.y);
    const ImVec2 canvasMax(origin.x + document->CanvasWidth * scale,
                           origin.y + document->CanvasHeight * scale);
    drawList->AddRectFilled(canvasMin, canvasMax, IM_COL32(23, 28, 36, 255));

    const ImVec2 clipMin(std::max(vpPos.x, canvasMin.x), std::max(vpPos.y, canvasMin.y));
    const ImVec2 clipMax(std::min(vpMax.x, canvasMax.x), std::min(vpMax.y, canvasMax.y));
    if (clipMax.x > clipMin.x && clipMax.y > clipMin.y)
    {
        drawList->PushClipRect(clipMin, clipMax, true);
        float worldStep = std::max(m_UIGridStep, 1.0f);
        while (worldStep * scale < 7.0f)
            worldStep *= 2.0f;
        const float stepPx = worldStep * scale;
        int column = 0;
        for (float x = canvasMin.x; x <= canvasMax.x + 0.5f; x += stepPx, ++column)
        {
            const bool major = (column % 8) == 0;
            drawList->AddLine(ImVec2(x, canvasMin.y), ImVec2(x, canvasMax.y),
                              major ? IM_COL32(70, 86, 108, 115)
                                    : IM_COL32(55, 66, 82, 55));
        }
        int row = 0;
        for (float y = canvasMin.y; y <= canvasMax.y + 0.5f; y += stepPx, ++row)
        {
            const bool major = (row % 8) == 0;
            drawList->AddLine(ImVec2(canvasMin.x, y), ImVec2(canvasMax.x, y),
                              major ? IM_COL32(70, 86, 108, 115)
                                    : IM_COL32(55, 66, 82, 55));
        }
        drawList->PopClipRect();
    }
    (void)canvasMax;
    drawList->AddRect(canvasMin, canvasMax, IM_COL32(78, 150, 214, 190), 0.0f, 0, 1.5f);

    system.RenderDocument(document->Path, drawList, glm::vec2(vpPos.x, vpPos.y),
                          glm::vec2(vpMax.x, vpMax.y), origin, scale, delta,
                          preview && m_ViewportHovered);
    if (!preview)
        DrawUIViewportOverlay(drawList, vpPos, vpSize, *document);

    // Header / status strip (drawn last so handles never cover it).
    drawList->AddRectFilled(ImVec2(vpPos.x + 10.0f, vpPos.y + 10.0f),
                            ImVec2(vpPos.x + 318.0f, vpPos.y + 34.0f),
                            IM_COL32(12, 23, 34, 225), 5.0f);
    char status[160];
    if (preview)
        std::snprintf(status, sizeof(status), "BINAXUI PREVIEW  |  %dx%d  |  zoom %.0f%%  |  input active",
                      document->CanvasWidth, document->CanvasHeight, m_UIZoom * 100.0f);
    else
        std::snprintf(status, sizeof(status), "BINAXUI 2D  |  %dx%d  |  zoom %.0f%%  |  grid %.0f px",
                      document->CanvasWidth, document->CanvasHeight, m_UIZoom * 100.0f,
                      m_UIGridStep);
    drawList->AddText(ImVec2(vpPos.x + 19.0f, vpPos.y + 15.0f),
                      IM_COL32(138, 211, 255, 255), status);

    // Mouse navigation and geometry editing.  Widgets themselves are rendered
    // non-interactive here; Preview/Game (F6) is the only interactive path.
    ImGuiIO& io = ImGui::GetIO();
    const bool viewportHovered = m_ViewportHovered;
    if (viewportHovered && io.MouseWheel != 0.0f)
    {
        const glm::vec2 mouse(io.MousePos.x, io.MousePos.y);
        const glm::vec2 mouseWorld((mouse.x - origin.x) / scale,
                                   (mouse.y - origin.y) / scale);
        m_UIZoom = std::clamp(m_UIZoom * std::pow(1.12f, io.MouseWheel), 0.15f, 6.0f);
        const float newFit = std::min(vpSize.x / static_cast<float>(std::max(document->CanvasWidth, 1)),
                                      vpSize.y / static_cast<float>(std::max(document->CanvasHeight, 1)));
        const float newScale = std::max(newFit * 0.90f * m_UIZoom, 0.02f);
        const glm::vec2 newCanvasSize(document->CanvasWidth * newScale,
                                      document->CanvasHeight * newScale);
        const glm::vec2 baseOrigin(vpPos.x + (vpSize.x - newCanvasSize.x) * 0.5f,
                                   vpPos.y + (vpSize.y - newCanvasSize.y) * 0.5f);
        m_UIPan = mouse - mouseWorld * newScale - baseOrigin;
        origin = mouse - mouseWorld * newScale;
        scale = newScale;
    }
    if (viewportHovered && ImGui::IsMouseDown(ImGuiMouseButton_Middle))
        m_UIPan += glm::vec2(io.MouseDelta.x, io.MouseDelta.y);

    const glm::vec2 mouseCanvas((io.MousePos.x - origin.x) / scale,
                                (io.MousePos.y - origin.y) / scale);
    const bool snap = io.KeyCtrl || m_UISnapToGrid;
    const float grid = std::max(m_UIGridStep, 1.0f);
    auto snapValue = [&](float value) { return snap ? std::round(value / grid) * grid : value; };

    if (!preview)
    {
    if ((io.MouseClicked[ImGuiMouseButton_Left] || m_UIDragging || m_UIResizing) &&
        (viewportHovered || m_UIDragging || m_UIResizing))
    {
        UI::UIRectComponent* selectedRect = m_UIEditorEntity != entt::null
            ? document->Registry.try_get<UI::UIRectComponent>(m_UIEditorEntity) : nullptr;
        const UI::UILayout* selectedLayout = m_UIEditorEntity != entt::null
            ? system.GetLayout(*document, m_UIEditorEntity) : nullptr;

        if (io.MouseClicked[ImGuiMouseButton_Left] && !m_UIDragging && !m_UIResizing)
        {
            int handleHit = -1;
            if (selectedRect && selectedLayout)
            {
                const ImVec2 min(origin.x + selectedLayout->Pos.x * scale,
                                 origin.y + selectedLayout->Pos.y * scale);
                const ImVec2 max(min.x + selectedLayout->Size.x * scale,
                                 min.y + selectedLayout->Size.y * scale);
                float best = 9.0f;
                for (int handle = 0; handle < 8; ++handle)
                {
                    const ImVec2 point = UIHandlePoint(min, max, handle);
                    const float dx = io.MousePos.x - point.x;
                    const float dy = io.MousePos.y - point.y;
                    const float distance = dx * dx + dy * dy;
                    if (distance <= best * best)
                    {
                        best = distance;
                        handleHit = handle;
                    }
                }
            }
            if (handleHit >= 0 && selectedRect && selectedLayout)
            {
                m_UIResizing = true;
                m_UIResizeHandle = handleHit;
                m_UIDragStartMouse = mouseCanvas;
                m_UIDragStartTopLeft = selectedLayout->Pos;
                m_UIDragStartSize = selectedLayout->Size;
                m_UIDragStartPosition = selectedRect->Position;
            }
            else
            {
                const entt::entity picked =
                    system.HitTest(*document, mouseCanvas, false);
                if (picked != entt::null)
                {
                    SelectUIEntity(document->Path, picked);
                    selectedRect = document->Registry.try_get<UI::UIRectComponent>(picked);
                    selectedLayout = system.GetLayout(*document, picked);
                    if (selectedRect && selectedLayout)
                    {
                        m_UIDragging = true;
                        m_UIDragStartMouse = mouseCanvas;
                        m_UIDragStartTopLeft = selectedLayout->Pos;
                        m_UIDragStartSize = selectedLayout->Size;
                        m_UIDragStartPosition = selectedRect->Position;
                    }
                }
                else
                {
                    ClearSelection();
                }
            }
        }

        UI::UIRectComponent* rect = m_UIEditorEntity != entt::null
            ? document->Registry.try_get<UI::UIRectComponent>(m_UIEditorEntity) : nullptr;
        if (rect && m_UIDragging && io.MouseDown[ImGuiMouseButton_Left])
        {
            const glm::vec2 delta = mouseCanvas - m_UIDragStartMouse;
            glm::vec2 topLeft = m_UIDragStartTopLeft + delta;
            topLeft.x = snapValue(topLeft.x);
            topLeft.y = snapValue(topLeft.y);
            rect->Position = UI::UISystem::ComputePositionForRect(*document, m_UIEditorEntity, topLeft);
            document->Dirty = true;
            document->LayoutDirty = true;
        }
        else if (rect && m_UIResizing && io.MouseDown[ImGuiMouseButton_Left])
        {
            const glm::vec2 delta = mouseCanvas - m_UIDragStartMouse;
            glm::vec2 topLeft = m_UIDragStartTopLeft;
            glm::vec2 size = m_UIDragStartSize;
            const bool left = m_UIResizeHandle == 0 || m_UIResizeHandle == 6 || m_UIResizeHandle == 7;
            const bool right = m_UIResizeHandle == 2 || m_UIResizeHandle == 3 || m_UIResizeHandle == 4;
            const bool top = m_UIResizeHandle == 0 || m_UIResizeHandle == 1 || m_UIResizeHandle == 2;
            const bool bottom = m_UIResizeHandle == 4 || m_UIResizeHandle == 5 || m_UIResizeHandle == 6;
            if (left) { topLeft.x += delta.x; size.x -= delta.x; }
            if (right) size.x += delta.x;
            if (top) { topLeft.y += delta.y; size.y -= delta.y; }
            if (bottom) size.y += delta.y;
            size.x = std::max(size.x, 2.0f);
            size.y = std::max(size.y, 2.0f);
            if (snap)
            {
                if (left) topLeft.x = std::round(topLeft.x / grid) * grid;
                if (top) topLeft.y = std::round(topLeft.y / grid) * grid;
                size.x = std::max(grid, std::round(size.x / grid) * grid);
                size.y = std::max(grid, std::round(size.y / grid) * grid);
            }
            rect->Size = size;
            rect->Position = UI::UISystem::ComputePositionForRect(*document, m_UIEditorEntity, topLeft);
            document->Dirty = true;
            document->LayoutDirty = true;
        }
    }

    if (m_UIDragging && !io.MouseDown[ImGuiMouseButton_Left])
    {
        m_UIDragging = false;
        if (document->Dirty)
            system.SaveDocument(document->Path);
    }
    if (m_UIResizing && !io.MouseDown[ImGuiMouseButton_Left])
    {
        m_UIResizing = false;
        m_UIResizeHandle = -1;
        if (document->Dirty)
            system.SaveDocument(document->Path);
    }
    }
}

void EditorUI::SaveLayout()
{
    if (!ImGui::GetCurrentContext() || m_LayoutFilePath.empty())
        return;
    // Standard ImGui save (io.IniFilename points at m_LayoutFilePath), then
    // strip transient sections that may have survived in an older file.  New
    // transient windows carry NoSavedSettings, so timer autosaves stay clean.
    ImGui::SaveIniSettingsToDisk(m_LayoutFilePath.c_str());
    std::string error;
    if (!ProjectLayout::PrepareFile(Paths::FromUtf8(m_LayoutFilePath), error))
        BINAX_LOG_WARN("Editor layout: {}", error);
    ImGui::GetIO().WantSaveIniSettings = false;
}

void EditorUI::InitComponentFactory()
{
    Reflect::RegisterEngineComponents();
}





void EditorUI::AddComponentToEntity(entt::entity entity, const std::string& componentName)
{
    if (IsEditorCamera(entity) && componentName != "EditorCameraComponent")
    {
        BINAX_LOG_WARN("Cannot add '{}' to EditorCamera", componentName);
        return;
    }
    if (m_Registry.any_of<SkyboxComponent>(entity))
    {
        BINAX_LOG_WARN("Cannot add '{}' to Skybox", componentName);
        return;
    }

    if (componentName == "Post Processing")
    {
        auto ppView = m_Registry.view<PostProcessComponent>();
        if (ppView.begin() != ppView.end())
        {
            BINAX_LOG_WARN("Post Processing config already exists — only one is allowed");
            return;
        }
    }

    const auto* entry = Reflect::ComponentRegistry::Get().Find(componentName);
    if (!entry)
    {
        BINAX_LOG_WARN("Unknown component '{}'", componentName);
        return;
    }
    entry->AddDefault(m_Registry, entity);
    BINAX_LOG_INFO("Added '{}' to entity {}", componentName, (uint32_t)entity);
    Notify(ImGuiToastType_Success, 2000, "Added '%s'", componentName.c_str());
    InvalidateHierarchyCache();
    RecordUndo();
}

void EditorUI::RemoveComponentFromEntity(entt::entity entity, const std::string& componentName)
{
    if (IsEditorCamera(entity))
    {
        if (componentName == "Transform" ||
            componentName == "EditorCameraComponent" ||
            componentName == "Camera Component")
        {
            BINAX_LOG_WARN("Cannot remove '{}' from EditorCamera", componentName);
            return;
        }
    }
    if (m_Registry.any_of<SkyboxComponent>(entity))
    {
        BINAX_LOG_WARN("Cannot remove '{}' from Skybox", componentName);
        return;
    }
    if (componentName == "Transform" || componentName == "Name" ||
        componentName == "Post Processing")
    {
        BINAX_LOG_WARN("Cannot remove '{}'", componentName);
        return;
    }

    const auto* entry = Reflect::ComponentRegistry::Get().Find(componentName);
    if (!entry || !entry->Has(m_Registry, entity))
        return;

    entry->Remove(m_Registry, entity);
    BINAX_LOG_INFO("Removed '{}' from entity {}", componentName, (uint32_t)entity);
    Notify(ImGuiToastType_Info, 2000, "Removed '%s'", componentName.c_str());
    InvalidateHierarchyCache();

    RecordUndo();
}




void EditorUI::SaveScene()
{
    const std::string materialDir = Paths::Resolve(AssetFiles::kMaterialsDir);
    const std::string levelPath   = Paths::Resolve(AssetFiles::kLevelFile);
    const std::string ppPath      = Paths::Resolve(AssetFiles::kPostProcessFile);

    MaterialSerializer::SaveAll(MaterialLibrary::Get(), materialDir);
    SceneSerializer::SerializeToFile(m_Registry, levelPath);
    PostProcessSerializer::Save(m_Registry, ppPath);
    UI::UISystem::Get().SaveAllDirty();

    
    
    if (m_LightingSettings)
    {
        LightingSettingsSerializer::Save(
            *m_LightingSettings,
            Paths::Resolve(AssetFiles::kLightingFile));
    }

    m_PendingSaveProbes = true;

    
    m_HasUnsavedChanges = false;

    Notify(ImGuiToastType_Success, 3000, "Scene saved");
}

entt::entity EditorUI::InstantiatePrefabAt(const std::string& prefabPath,
                                           const glm::vec3& position,
                                           bool select)
{
    std::string error;
    const entt::entity root = PrefabSystem::Instantiate(
        m_Registry, prefabPath, position, glm::quat(1.0f, 0.0f, 0.0f, 0.0f),
        glm::vec3(1.0f), entt::null, &error);
    if (root == entt::null)
    {
        if (error.empty())
            error = "invalid prefab file";
        BINAX_LOG_WARN("Failed to instantiate prefab '{}': {}", prefabPath, error);
        Notify(ImGuiToastType_Error, 3500, "Failed to instantiate prefab: %s",
               error.c_str());
        return entt::null;
    }

    if (auto* name = m_Registry.try_get<NameComponent>(root))
        name->Name = MakeUniqueName(name->Name);

    if (select)
        SelectOnly(root);
    InvalidateHierarchyCache();
    RecordUndo();
    BINAX_LOG_INFO("Instantiated prefab '{}' at ({:.2f}, {:.2f}, {:.2f})",
                   prefabPath, position.x, position.y, position.z);
    Notify(ImGuiToastType_Success, 2500, "Instantiated prefab '%s'",
           GetEntityName(root).c_str());
    return root;
}

void EditorUI::DrawPrefabSaveDialog()
{
    static const char* const kPopup = "Save as Prefab##prefab_save";
    static entt::entity s_Entity = entt::null;
    static std::string s_LastError;

    if (m_PendingPrefabSave != entt::null)
    {
        s_Entity = m_PendingPrefabSave;
        m_PendingPrefabSave = entt::null;
        s_LastError.clear();
        const std::string defaultName = SanitizeFileName(GetEntityName(s_Entity));
        std::snprintf(m_PrefabSaveName, sizeof(m_PrefabSaveName), "%s",
                      defaultName.c_str());
        ImGui::OpenPopup(kPopup);
    }

    if (!ImGui::BeginPopupModal(kPopup, nullptr,
                                ImGuiWindowFlags_AlwaysAutoResize |
                                ImGuiWindowFlags_NoSavedSettings))
    {
        if (!ImGui::IsPopupOpen(kPopup))
            s_Entity = entt::null;
        return;
    }

    if (s_Entity == entt::null || !m_Registry.valid(s_Entity))
    {
        ImGui::TextDisabled("The selected object is no longer available.");
        if (ImGui::Button("Close", ImVec2(100, 0)))
        {
            s_Entity = entt::null;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
        return;
    }

    ImGui::Text("Selected object: %s", GetEntityName(s_Entity).c_str());
    ImGui::TextDisabled("All serializable children are included.");
    ImGui::Separator();

    const bool enterPressed = ImGui::InputText(
        "Prefab name", m_PrefabSaveName, sizeof(m_PrefabSaveName),
        ImGuiInputTextFlags_EnterReturnsTrue);
    if (ImGui::IsItemEdited())
        s_LastError.clear();

    std::string stem = SanitizeFileName(m_PrefabSaveName);
    while (!stem.empty() &&
           (std::isspace(static_cast<unsigned char>(stem.back())) ||
            stem.back() == '.'))
        stem.pop_back();
    while (!stem.empty() &&
           std::isspace(static_cast<unsigned char>(stem.front())))
        stem.erase(stem.begin());
    if (stem.empty() || stem == "." || stem == "..")
        stem = "Prefab";

    const std::filesystem::path resourcesDir =
        Paths::FromUtf8(Paths::Resolve(AssetFiles::kPrefabsDir));
    const std::filesystem::path targetPath =
        resourcesDir / (stem + ".bxp");
    ImGui::TextDisabled("File: %s", Paths::ToUtf8(targetPath).c_str());

    std::error_code ec;
    const bool exists = std::filesystem::exists(targetPath, ec) && !ec;
    if (exists)
    {
        ImGui::TextColored(ImVec4(1.0f, 0.68f, 0.3f, 1.0f),
                           "That prefab already exists and will be overwritten.");
    }
    ImGui::TextWrapped("Saving tags this hierarchy as an instance. Existing instances "
                       "of the prefab are not changed until they are instantiated again.");
    if (!s_LastError.empty())
    {
        ImGui::TextColored(ImVec4(1.0f, 0.42f, 0.42f, 1.0f), "%s",
                           s_LastError.c_str());
    }
    ImGui::Separator();

    const bool saveRequested =
        ImGui::Button(exists ? "Overwrite" : "Save", ImVec2(120, 0)) || enterPressed;
    ImGui::SameLine();
    const bool cancelRequested = ImGui::Button("Cancel", ImVec2(100, 0));
    if (cancelRequested)
    {
        s_Entity = entt::null;
        s_LastError.clear();
        ImGui::CloseCurrentPopup();
    }
    else if (saveRequested)
    {
        std::string error;
        int entityCount = 0;
        const std::string target = Paths::ToUtf8(targetPath);
        if (PrefabSerializer::SaveFromEntity(m_Registry, s_Entity, target,
                                             &error, &entityCount))
        {
            m_HasUnsavedChanges = true;
            InvalidateHierarchyCache();
            m_AssetBrowser.Refresh();
            RecordUndo();
            BINAX_LOG_INFO("Saved prefab '{}' ({} entities)", stem, entityCount);
            Notify(ImGuiToastType_Success, 3000, "Saved prefab '%s' (%d entities)",
                   stem.c_str(), entityCount);
            s_Entity = entt::null;
            s_LastError.clear();
            ImGui::CloseCurrentPopup();
        }
        else
        {
            s_LastError = error.empty() ? "Failed to save prefab" : error;
        }
    }
    ImGui::EndPopup();
}

void EditorUI::LoadScene()
{
    PhysicsWorld::Get().StopSimulation(m_Registry);
    ScriptSystem::Reset(m_Registry);
    m_ScriptLastPath.clear();
    m_SelectedEntity = entt::null;
    m_SelectedEntities.clear();          

    m_EditingMaterial    = kInvalidMaterial;
    m_ShowMaterialEditor = false;

    
    
    
    m_PendingDelete       = entt::null;
    m_PendingDuplicate    = entt::null;
    m_PendingPrefabSave   = entt::null;
    m_PendingImport       = {};
    m_GizmoWasUsing       = false;
    m_InspectorPendingRec = false;
    m_PendingSaveProbes   = false;

    const std::string materialDir = Paths::Resolve(AssetFiles::kMaterialsDir);
    const std::string levelPath   = Paths::Resolve(AssetFiles::kLevelFile);
    const std::string ppPath      = Paths::Resolve(AssetFiles::kPostProcessFile);

    std::error_code ec;
    if (!std::filesystem::exists(Paths::FromUtf8(levelPath), ec) || ec)
    {
        BINAX_LOG_WARN("Level file not found: {}", levelPath);
        Notify(ImGuiToastType_Error, 3500, "Level file not found");
        return;
    }

    
    
    
    auto materialSnapshot = MaterialLibrary::Get().TakeSnapshot();

    {
        const uint32_t loaded =
            MaterialSerializer::LoadAll(MaterialLibrary::Get(), materialDir);
        if (loaded == 0)
        {
            BINAX_LOG_WARN("No materials loaded from '{}'", materialDir);
            Notify(ImGuiToastType_Warning, 3500,
                   "No materials loaded — check '%s'",
                   AssetFiles::kMaterialsDir);
        }
    }

    if (!SceneSerializer::Deserialize(m_Registry, levelPath))
    {
        BINAX_LOG_WARN("Level load failed — rolling back materials");
        MaterialLibrary::Get().RestoreSnapshot(std::move(materialSnapshot));
        MaterialLibrary::Get().Flush();
        Notify(ImGuiToastType_Error, 3500, "Failed to load level");
        return;
    }

    UI::UISystem& uiSystem = UI::UISystem::Get();
    uiSystem.Clear();
    m_UIEditingPath.clear();
    m_UIEditorEntity = entt::null;
    m_UIDragging = false;
    m_UIResizing = false;
    uiSystem.SyncScene(m_Registry);
    EnsureUIEditingDocument();

    SkeletonLibrary::Get().LoadAll(Paths::Resolve(AssetFiles::kSkeletonsDir));
    AnimationLibrary::Get().LoadAll(Paths::Resolve(AssetFiles::kAnimationsDir));
    AnimatorControllerLibrary::Get().LoadAll(Paths::Resolve(AssetFiles::kControllersDir));

    if (std::filesystem::exists(Paths::FromUtf8(ppPath), ec) && !ec)
        PostProcessSerializer::Load(m_Registry, ppPath);

    {
        auto skyView = m_Registry.view<SkyboxComponent>();
        if (skyView.begin() == skyView.end())
        {
            auto e = m_Registry.create();
            m_Registry.emplace<NameComponent>(e, "Skybox");
            m_Registry.emplace<SkyboxComponent>(e);
            BINAX_LOG_INFO("Skybox recreated after level load");
        }
    }

    {
        auto ppView = m_Registry.view<PostProcessComponent>();
        if (ppView.begin() == ppView.end())
        {
            auto e = m_Registry.create();
            m_Registry.emplace<NameComponent>(e, "PostProcessingCfg");
            m_Registry.emplace<Transform>(e);
            m_Registry.emplace<PostProcessComponent>(e);
            m_Registry.emplace<SystemEntityTag>(e);
            BINAX_LOG_INFO("PostProcessingCfg recreated after level load");
        }
    }

    BINAX_LOG_INFO("Level loaded");

    RebuildReflectionProbeLibrary();
    MarkCameraTeleported();
    InvalidateHierarchyCache();          

    m_HasUnsavedChanges = false;
    ResetUndo();
    Notify(ImGuiToastType_Success, 3000, "Level loaded");
}

void EditorUI::DeleteEntity(entt::entity entity)
{
    if (!m_Registry.valid(entity))
    {
        BINAX_LOG_WARN("Entity {0} is not valid", (uint32_t)entity);
        Notify(ImGuiToastType_Warning, 2500, "Invalid entity");
        return;
    }
    if (m_Registry.any_of<SystemEntityTag>(entity))
    {
        BINAX_LOG_WARN("Cannot delete system entity (tagged SystemEntityTag)");
        Notify(ImGuiToastType_Warning, 2500, "Cannot delete system entity");
        return;
    }
    if (IsProtectedEntity(entity))
    {
        BINAX_LOG_WARN("Cannot delete system entity (camera / skybox / post-process)");
        Notify(ImGuiToastType_Warning, 2500, "Protected entity");
        return;
    }

    const std::string name = GetEntityName(entity);

    BINAX_LOG_INFO("Deleting entity {0} (name: {1})", (uint32_t)entity, name);

    const std::vector<entt::entity> subtree = CollectSubtree(entity);
    std::vector<std::string> removedUIScreens;

    uint32_t destroyed = 0;
    for (auto e : subtree)
    {
        if (!m_Registry.valid(e))
            continue;
        if (m_Registry.any_of<SystemEntityTag>(e) || IsProtectedEntity(e))
            continue;

        m_SelectedEntities.erase(e);
        if (m_SelectedEntity == e)
            m_SelectedEntity = entt::null;

        if (const auto* uiScreen = m_Registry.try_get<UI::UIScreenRefComponent>(e))
            removedUIScreens.push_back(uiScreen->ConfigPath);
        m_Registry.destroy(e);
        ++destroyed;
    }

    for (const std::string& path : removedUIScreens)
    {
        if (FindUISceneReference(m_Registry, path) != entt::null)
            continue;
        UI::UISystem& system = UI::UISystem::Get();
        system.SetEditorPinned(path, false);
        system.UnloadDocument(path);
        if (UI::UISystem::NormalizePath(m_UIEditingPath) == UI::UISystem::NormalizePath(path))
        {
            m_UIEditingPath.clear();
            m_UIEditorEntity = entt::null;
        }
    }

    BINAX_LOG_INFO("Entity {0} destroyed (with subtree: {1} entities)",
                   (uint32_t)entity, destroyed);
    Notify(ImGuiToastType_Info, 2500, "Deleted '%s'", name.c_str());
    InvalidateHierarchyCache();

    RecordUndo();
}

bool EditorUI::IsDescendantOf(entt::entity candidate, entt::entity ancestor) const
{
    int guard = 0;
    while (candidate != entt::null && m_Registry.valid(candidate) && guard++ < 256)
    {
        const auto* pc = m_Registry.try_get<ParentComponent>(candidate);
        if (!pc || pc->Parent == entt::null)
            return false;
        if (pc->Parent == ancestor)
            return true;
        candidate = pc->Parent;
    }
    return false;
}

void EditorUI::SetParent(entt::entity child, entt::entity parent)
{
    if (child == entt::null || !m_Registry.valid(child) || child == parent)
        return;
    if (!m_Registry.any_of<Transform>(child) || IsProtectedEntity(child))
        return;

    if (parent != entt::null)
    {
        if (!m_Registry.valid(parent) || !m_Registry.any_of<Transform>(parent))
            return;
        if (IsProtectedEntity(parent))
        {
            BINAX_LOG_WARN("Cannot parent to a system entity");
            return;
        }
        if (IsDescendantOf(parent, child))
        {
            BINAX_LOG_WARN("Cannot parent: would create a cycle");
            return;
        }
    }

    
    const bool         hadParent = m_Registry.any_of<ParentComponent>(child);
    const entt::entity oldParent = hadParent
        ? m_Registry.get<ParentComponent>(child).Parent
        : entt::null;

    auto rollback = [&]()
    {
        if (hadParent)
            m_Registry.get_or_emplace<ParentComponent>(child).Parent = oldParent;
        else
            m_Registry.remove<ParentComponent>(child);
    };

    const glm::mat4 worldBefore = TransformSystem::GetWorldMatrix(m_Registry, child);

    if (parent == entt::null)
        m_Registry.remove<ParentComponent>(child);
    else
        m_Registry.get_or_emplace<ParentComponent>(child).Parent = parent;

    const glm::mat4 parentWorld = (parent == entt::null)
                                      ? glm::mat4(1.0f)
                                      : TransformSystem::GetWorldMatrix(m_Registry, parent);

    const glm::mat4 local = glm::inverse(parentWorld) * worldBefore;

    glm::vec3 scale, translation, skew;
    glm::vec4 perspective;
    glm::quat rotation;
    if (!glm::decompose(local, scale, rotation, translation, skew, perspective))
    {
        
        rollback();
        BINAX_LOG_WARN("Reparent failed: matrix decompose failed, rolled back");
        return;
    }

    if (!std::isfinite(translation.x) || !std::isfinite(translation.y) ||
        !std::isfinite(translation.z))
    {
        rollback();
        BINAX_LOG_WARN("Reparent failed: non-finite translation, rolled back");
        return;
    }

    auto clampScale = [](float s)
    {
        constexpr float kMin = 1e-4f;
        if (!std::isfinite(s) || std::abs(s) < kMin)
            return (s < 0.0f) ? -kMin : kMin;
        return s;
    };
    scale.x = clampScale(scale.x);
    scale.y = clampScale(scale.y);
    scale.z = clampScale(scale.z);

    const float qlen2 = rotation.w * rotation.w + rotation.x * rotation.x +
                        rotation.y * rotation.y + rotation.z * rotation.z;

    Transform& tr = m_Registry.get<Transform>(child);
    tr.Position = translation;
    tr.Rotation = (qlen2 > 1e-12f) ? glm::normalize(rotation)
                                   : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    tr.Scale    = scale;

    BINAX_LOG_INFO("Reparented '{0}' -> '{1}'",
                   GetEntityName(child),
                   (parent == entt::null) ? std::string("<root>") : GetEntityName(parent));
    Notify(ImGuiToastType_Info, 2000, "Reparented");
    InvalidateHierarchyCache();

    RecordUndo();
}

bool EditorUI::IsEditorCamera(entt::entity entity) const
{
    return m_Registry.any_of<EditorCameraComponent>(entity);
}

bool EditorUI::IsProtectedEntity(entt::entity entity) const
{
    return m_Registry.any_of<EditorCameraComponent>(entity) ||
           m_Registry.any_of<SkyboxComponent>(entity) ||
           m_Registry.any_of<PostProcessComponent>(entity);
}

std::string EditorUI::GetEntityName(entt::entity entity) const
{
    if (m_Registry.any_of<NameComponent>(entity))
        return m_Registry.get<NameComponent>(entity).Name;
    return "Entity " + std::to_string((uint32_t)entity);
}

void EditorUI::HandleShortcuts()
{
    if (GameMode::IsActive())
        return;
    if (ImGui::GetIO().WantTextInput || ImGui::IsAnyItemActive())
        return;
    if (PropertyWidgets::IsFileBrowserOpen())
        return;

    const bool ctrl = Input::IsKeyPressed(GLFW_KEY_LEFT_CONTROL) ||
                      Input::IsKeyPressed(GLFW_KEY_RIGHT_CONTROL);

    if (ctrl && Input::IsKeyJustPressed(GLFW_KEY_D))
    {
        if (m_SelectedEntity != entt::null && m_Registry.valid(m_SelectedEntity))
            DuplicateEntity(m_SelectedEntity);
    }

    if (Input::IsKeyJustPressed(GLFW_KEY_DELETE))
    {
        
        
        
        
        
        const std::vector<entt::entity> snapshot(
            m_SelectedEntities.begin(), m_SelectedEntities.end());
        for (auto e : snapshot)
        {
            if (!m_Registry.valid(e))
                continue;
            if (m_Registry.any_of<SystemEntityTag>(e) || IsProtectedEntity(e))
                continue;
            DeleteEntity(e);
        }
    }

    
    if (ctrl && Input::IsKeyJustPressed(GLFW_KEY_F))
    {
        m_FocusSearch = true;
    }
    else if (!ctrl && Input::IsKeyJustPressed(GLFW_KEY_F))
    {
        FocusOnSelection();
    }

    if (Input::IsKeyJustPressed(GLFW_KEY_Z) && !ctrl)
    {
        m_ViewMode = (m_ViewMode == ViewMode::Base)
                         ? ViewMode::Wireframe
                         : ViewMode::Base;
    }

    if (Input::IsKeyJustPressed(GLFW_KEY_F4))
        m_ShaderEditor.ToggleVisible();

    if (Input::IsKeyJustPressed(GLFW_KEY_GRAVE_ACCENT))
    {
        if (m_ShowBottomPanel && m_BottomPanelTab == 1)
            m_ShowBottomPanel = false;
        else
        {
            m_ShowBottomPanel = true;
            m_BottomPanelTab = 1;
        }
    }
    const bool shift = Input::IsKeyPressed(GLFW_KEY_LEFT_SHIFT) ||
                       Input::IsKeyPressed(GLFW_KEY_RIGHT_SHIFT);
    if (ctrl && Input::IsKeyJustPressed(GLFW_KEY_S))
        SaveScene();

    if (ctrl && Input::IsKeyJustPressed(GLFW_KEY_O))
    {
        
        if (m_HasUnsavedChanges)
            m_RequestDiscardConfirm = true;
        else
            LoadScene();
    }

    if (ctrl && Input::IsKeyJustPressed(GLFW_KEY_Z))
    {
        if (shift) Redo();
        else       Undo();
    }

    if (ctrl && Input::IsKeyJustPressed(GLFW_KEY_Y))
    {
        Redo();
    }
}

void EditorUI::RebuildReflectionProbeLibrary()
{
    
    
    auto& lib = ReflectionProbeLibrary::Get();
    lib.Clear();

    auto view = m_Registry.view<ReflectionProbeComponent>();

    
    
    uint32_t firstRes = 256;
    for (auto e : view)
    {
        const uint32_t r = view.get<ReflectionProbeComponent>(e).Resolution;
        if (r > 0) { firstRes = r; break; }
    }

    for (auto e : view)
    {
        auto& rp = view.get<ReflectionProbeComponent>(e);
        rp.Resolution = firstRes;
        rp.ProbeIndex = lib.Create(firstRes);
        rp.NeedsBake  = true;             
    }

    BINAX_LOG_INFO("Rebuilt reflection probe library: {} probes @ {}",
                   lib.GetCount(), lib.GetResolution());
}

void EditorUI::FocusOnSelection()
{
    entt::entity camEntity = entt::null;
    auto camView = m_Registry.view<Transform, EditorCameraComponent, CameraComponent>();
    for (auto e : camView)
    {
        camEntity = e;
        break;
    }
    if (camEntity == entt::null)
        return;

    Transform& camTransform = m_Registry.get<Transform>(camEntity);
    const CameraComponent& camera = m_Registry.get<CameraComponent>(camEntity);

    
    
    glm::vec3 boundsMin(0.0f);
    glm::vec3 boundsMax(0.0f);
    bool hasBounds = false;

    if (m_SelectedEntity != entt::null && m_Registry.valid(m_SelectedEntity))
    {
        for (auto e : CollectSubtree(m_SelectedEntity))
        {
            if (!m_Registry.valid(e) || !m_Registry.any_of<MeshComponent>(e))
                continue;

            const MeshHandle h = m_Registry.get<MeshComponent>(e).MeshId;
            if (!MeshLibrary::Get().IsValid(h))
                continue;

            const MeshGPU& mesh = MeshLibrary::Get().Get(h);
            const glm::mat4 world = TransformSystem::GetWorldMatrix(m_Registry, e);

            for (int corner = 0; corner < 8; ++corner)
            {
                const glm::vec3 local(
                    (corner & 1) ? mesh.AABBMax.x : mesh.AABBMin.x,
                    (corner & 2) ? mesh.AABBMax.y : mesh.AABBMin.y,
                    (corner & 4) ? mesh.AABBMax.z : mesh.AABBMin.z);
                const glm::vec3 p = glm::vec3(world * glm::vec4(local, 1.0f));

                if (!hasBounds)
                {
                    boundsMin = boundsMax = p;
                    hasBounds = true;
                }
                else
                {
                    boundsMin = glm::min(boundsMin, p);
                    boundsMax = glm::max(boundsMax, p);
                }
            }
        }
    }

    glm::vec3 target(0.0f);
    float radius = 0.5f;

    if (hasBounds)
    {
        target = (boundsMin + boundsMax) * 0.5f;
        radius = glm::max(glm::length(boundsMax - boundsMin) * 0.5f, 0.05f);
    }
    else if (m_SelectedEntity != entt::null && m_Registry.valid(m_SelectedEntity))
    {
        target = glm::vec3(TransformSystem::GetWorldMatrix(m_Registry, m_SelectedEntity)[3]);
    }

    
    
    const glm::vec3 forward = camTransform.Rotation * glm::vec3(0.0f, 0.0f, -1.0f);
    const float fovRad = glm::radians(glm::clamp(camera.FOV, 1.0f, 179.0f));
    const float distance = radius / glm::max(glm::tan(fovRad * 0.5f), 0.01f) * 1.8f;

    camTransform.Position = target - forward * glm::max(distance, 0.1f);

    MarkCameraTeleported();   

    BINAX_LOG_INFO("Focus camera on '{0}'",
                   (m_SelectedEntity == entt::null)
                       ? std::string("<origin>")
                       : GetEntityName(m_SelectedEntity));
    Notify(ImGuiToastType_Info, 1500, "Camera focused on '%s'",
       (m_SelectedEntity == entt::null) ? "<origin>"
                                        : GetEntityName(m_SelectedEntity).c_str());
}

bool EditorUI::IsNameTaken(const std::string& name) const
{
    auto view = m_Registry.view<NameComponent>();
    for (auto entity : view)
    {
        if (view.get<NameComponent>(entity).Name == name)
            return true;
    }
    return false;
}

std::string EditorUI::MakeUniqueName(const std::string& sourceName) const
{
    std::string base = sourceName;

    auto stripNumericSuffix = [](std::string& s, char separator)
    {
        const size_t pos = s.find_last_of(separator);
        if (pos == std::string::npos || pos == 0 || pos + 1 >= s.size())
            return;
        for (size_t i = pos + 1; i < s.size(); ++i)
        {
            if (!std::isdigit(static_cast<unsigned char>(s[i])))
                return;
        }
        s = s.substr(0, pos);
    };

    stripNumericSuffix(base, '_');
    stripNumericSuffix(base, ' ');

    if (base.empty())
        base = "Object";

    
    
    std::unordered_set<std::string> existingNames;
    existingNames.reserve(64);

    auto view = m_Registry.view<NameComponent>();
    for (auto entity : view)
        existingNames.insert(view.get<NameComponent>(entity).Name);

    for (int index = 1; index < 100000; ++index)
    {
        std::string candidate = base + "_" + std::to_string(index);
        if (existingNames.find(candidate) == existingNames.end())
            return candidate;
    }

    return base;
}




void EditorUI::Draw()
{
    UI::UISystem::Get().PrepareFonts();
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();
    ImGuizmo::BeginFrame();
    if (!ImGui::IsAnyItemActive() && !ImGuizmo::IsUsing())
        m_EditGestureActive = false;
    HandleShortcuts();
    DrawViewport();
    DrawHierarchy();
    DrawInspector();
    DrawBottomPanel();
    if (m_ShowAssetPipeline)
        DrawAssetPipelinePanel(&m_ShowAssetPipeline);

    if (m_ShowMaterialEditor && m_EditingMaterial != kInvalidMaterial)
        DrawMaterialEditor();

    PropertyWidgets::DrawFileBrowser();
    if (PropertyWidgets::ConsumeExternalChange())
    {
        InvalidateHierarchyCache();
        RecordUndo();
    }
    DrawImportDialog();
    DrawLightingSettingsWindow();
    DrawPhysicsLayersWindow();
    DrawBuildSettingsWindow();
    DrawInputActionsWindow();
    DrawAnimatorControllersWindow();
    DrawDiscardConfirmDialog();
    DrawPrefabSaveDialog();

    for (auto& cb : m_ExtraPanelDrawers)
        if (cb) cb();

    m_ShaderEditor.Draw();


    ImGui::RenderNotifications();

    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}

void EditorUI::Notify(int type, int dismissMs, const char* format, ...)
{
    char buffer[NOTIFY_MAX_MSG_LENGTH] = {};

    if (format)
    {
        va_list args;
        va_start(args, format);
        vsnprintf(buffer, sizeof(buffer), format, args);
        va_end(args);
    }


    const ImGuiToastType toastType = static_cast<ImGuiToastType>(type);

    if (buffer[0] != '\0')
        ImGui::InsertNotification(ImGuiToast(toastType, dismissMs, "%s", buffer));
    else
        ImGui::InsertNotification(ImGuiToast(toastType, dismissMs));
}

void EditorUI::SyncViewportSize()
{
    if (!m_Viewport)
        return;

    const uint32_t w = static_cast<uint32_t>(m_PendingViewportW);
    const uint32_t h = static_cast<uint32_t>(m_PendingViewportH);
    if (w == 0 || h == 0)
        return;

    const glm::vec2 current = m_Viewport->GetSize();
    if (static_cast<uint32_t>(current.x) != w ||
        static_cast<uint32_t>(current.y) != h)
    {
        m_Viewport->Resize(w, h);
    }
}

void EditorUI::DrawBottomPanel()
{
    if (!m_ShowBottomPanel)
        return;

    if (m_ViewportScreenW > 100.0f && m_ViewportScreenH > 100.0f)
    {
        const float winW = std::clamp(m_ViewportScreenW, 640.0f, 1100.0f);
        const float winH = 360.0f;
        ImGui::SetNextWindowPos(
            ImVec2(m_ViewportScreenX + 8.0f,
                   m_ViewportScreenY + m_ViewportScreenH - winH - 8.0f),
            ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSize(ImVec2(winW, winH), ImGuiCond_FirstUseEver);
    }
    else
    {
        ImGui::SetNextWindowSize(ImVec2(820.0f, 360.0f), ImGuiCond_FirstUseEver);
    }

    if (!ImGui::Begin("Asset Browser / Console", &m_ShowBottomPanel,
                      ImGuiWindowFlags_NoCollapse))
    {
        ImGui::End();
        return;
    }

    if (ImGui::BeginTabBar("##BottomPanelTabs"))
    {
        // Only request a tab once when the selection was changed by code
        // (shortcut/menu).  Passing SetSelected every frame would override the
        // user's click and make the Console tab snap back to Asset Browser.
        const bool selectionRequested =
            (m_BottomPanelTab != m_BottomPanelShownTab);
        const ImGuiTabItemFlags assetsFlags =
            (selectionRequested && m_BottomPanelTab == 0)
                ? ImGuiTabItemFlags_SetSelected : 0;
        if (ImGui::BeginTabItem("Asset Browser", nullptr, assetsFlags))
        {
            m_BottomPanelTab = 0;
            m_AssetBrowser.DrawPanel(*this);
            ImGui::EndTabItem();
        }

        const ImGuiTabItemFlags consoleFlags =
            (selectionRequested && m_BottomPanelTab == 1)
                ? ImGuiTabItemFlags_SetSelected : 0;
        if (ImGui::BeginTabItem("Console", nullptr, consoleFlags))
        {
            m_BottomPanelTab = 1;
            m_Console.DrawPanel();
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
        m_BottomPanelShownTab = m_BottomPanelTab;
    }

    ImGui::End();
}

void EditorUI::DrawViewport()
{
    if (!m_Viewport) return;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoScrollbar
                           | ImGuiWindowFlags_NoScrollWithMouse
                           | ImGuiWindowFlags_NoMove
                           | ImGuiWindowFlags_NoCollapse;

    if (ImGui::Begin("Viewport", nullptr, flags))
    {

        if (AnimatedIconButton("M", "Move (W)",  m_GizmoOperation == 0))
            m_GizmoOperation = 0;
        ImGui::SameLine();
        if (AnimatedIconButton("R", "Rotate (E)", m_GizmoOperation == 1))
            m_GizmoOperation = 1;
        ImGui::SameLine();
        if (AnimatedIconButton("S", "Scale (R)",  m_GizmoOperation == 2))
            m_GizmoOperation = 2;

        ImGui::SameLine();
        ImGui::TextDisabled("|");
        ImGui::SameLine();

        if (AnimatedIconButton(m_GizmoMode == 0 ? "W" : "L",
                               m_GizmoMode == 0 ? "World → Local" : "Local → World",
                               false))
        {
            m_GizmoMode = (m_GizmoMode == 0) ? 1 : 0;
        }

        ImGui::SameLine();
        ImGui::TextDisabled("|");
        ImGui::SameLine();
        if (AnimatedButton("3D", ImVec2(44, 28), !m_Viewport2D))
            m_Viewport2D = false;
        ImGui::SameLine();
        if (AnimatedButton("2D", ImVec2(44, 28), m_Viewport2D))
            m_Viewport2D = true;
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("2D BinaxUI editing viewport\n"
                              "Wheel: zoom at cursor | Middle drag: pan\n"
                              "Drag: move | 8 handles: resize | Ctrl: grid snap");
        if (m_Viewport2D)
        {
            ImGui::SameLine();
            ImGui::Checkbox("UI Snap##vp", &m_UISnapToGrid);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Always snap BinaxUI move/resize to the grid. Hold Ctrl for temporary snapping.");
            ImGui::SameLine();
            ImGui::SetNextItemWidth(70.0f);
            ImGui::DragFloat("##UIGrid", &m_UIGridStep, 0.5f, 1.0f, 512.0f, "%.0f");
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("BinaxUI grid step in virtual pixels");
            ImGui::SameLine();
            if (ImGui::SmallButton("Reset View##ui2d"))
            {
                m_UIZoom = 1.0f;
                m_UIPan = glm::vec2(0.0f);
            }
            ImGui::SameLine();
            if (ImGui::Checkbox("Preview##ui2d", &m_UIPreview))
            {
                m_UIDragging = false;
                m_UIResizing = false;
                m_UIResizeHandle = -1;
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Interactive BinaxUI preview without leaving the 2D viewport.\n"
                                  "Geometry handles are paused; F6 still starts full Game View.");
        }
        ImGui::SameLine();
        ImGui::TextDisabled("|");
        ImGui::SameLine();
        ImGui::Checkbox("Snap", &m_SnapEnabled);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Grid snapping for the current gizmo mode");
        ImGui::SameLine();
        ImGui::TextDisabled("|");
        ImGui::SameLine();
        ImGui::Checkbox("Lights", &m_ShowLightGizmos);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Show debug wireframes for point / spot / directional lights");
        ImGui::SameLine();
        ImGui::TextDisabled("|");
        ImGui::SameLine();
        ImGui::Checkbox("Audio", &m_ShowAudioGizmos);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Show audio range gizmos (min / max distance) for selected sources");
        ImGui::SameLine();
        ImGui::Checkbox("Reverb", &m_ShowReverbZones);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Show reverb zone boxes (inner = full effect, outer = fade shell)");
        ImGui::SameLine();
        ImGui::Checkbox("Cams", &m_ShowCameraFrustums);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Show camera frustums for all scene cameras\n"
                              "Selected camera always shows its frustum\n"
                              "Far plane is clipped to 15 m for readability");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(110.0f);
        {
            const char *viewModeItems[] = {"Base", "Wireframe"};
            int viewModeIdx = static_cast<int>(m_ViewMode);
            if (ImGui::Combo("##ViewMode", &viewModeIdx, viewModeItems, 2))
                m_ViewMode = static_cast<ViewMode>(viewModeIdx);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip(
                    "Base: full shaded render\n"
                    "Wireframe: mesh edges over the shaded image\n"
                    "Editor-only, not saved into the scene");
        }

        if (m_ViewMode == ViewMode::Wireframe)
        {
            ImGui::SameLine();
            ImGui::SetNextItemWidth(70.0f);
            ImGui::SliderFloat("##WireOpacity", &m_WireframeOpacity,
                               0.05f, 1.0f, "%.2f");
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Wireframe brightness");

            ImGui::SameLine();
            ImGui::ColorEdit3("##WireColor", &m_WireframeColor.x,
                              ImGuiColorEditFlags_NoInputs |
                                  ImGuiColorEditFlags_NoLabel);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Wireframe color");
        }

        if (m_SnapEnabled)
        {
            float& step = SnapStep();
            const bool rotation = (m_GizmoOperation == 1);

            ImGui::SameLine();
            ImGui::SetNextItemWidth(80.0f);
            ImGui::DragFloat("##SnapStep", &step,
                             rotation ? 0.5f : 0.01f,
                             rotation ? 1.0f : 0.01f,
                             rotation ? 180.0f : 100.0f,
                             rotation ? "%.1f" : "%.2f");
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Snap step: units (move), degrees (rotate), factor (scale)");
            ImGui::SameLine();
            ImGui::TextDisabled(rotation ? "deg" : (m_GizmoOperation == 2 ? "x" : "units"));
        }

        const float statsBtnW = 32.0f;
        ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - statsBtnW);
        if (AnimatedIconButton("Stats##vp", "Toggle Stats Overlay",
                               m_ShowViewportStats,
                               LoadEditorIcon("resources/icons/stats.png")))
        {
            m_ShowViewportStats = !m_ShowViewportStats;
        }

        ImGui::Separator();

        ImVec2 vpPos  = ImGui::GetCursorScreenPos();
        ImVec2 vpSize = ImGui::GetContentRegionAvail();

        m_ViewportScreenX = vpPos.x;
        m_ViewportScreenY = vpPos.y;
        m_ViewportScreenW = vpSize.x;
        m_ViewportScreenH = vpSize.y;

        m_ViewportHovered = ImGui::IsMouseHoveringRect(
                        vpPos, ImVec2(vpPos.x + vpSize.x, vpPos.y + vpSize.y))
                    && ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows);

        if (vpSize.x > 0 && vpSize.y > 0)
        {
            const ImVec2 fbScale = ImGui::GetIO().DisplayFramebufferScale;
            m_PendingViewportW = vpSize.x * (fbScale.x > 0.0f ? fbScale.x : 1.0f);
            m_PendingViewportH = vpSize.y * (fbScale.y > 0.0f ? fbScale.y : 1.0f);
        }

        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddImage(
            reinterpret_cast<ImTextureID>((intptr_t)m_Viewport->GetTextureID()),
            vpPos,
            ImVec2(vpPos.x + vpSize.x, vpPos.y + vpSize.y),
            ImVec2(0.0f, 1.0f),
            ImVec2(1.0f, 0.0f));

        ImGui::Dummy(vpSize);
        if (!GameMode::IsActive())
            m_AssetBrowser.HandleViewportDrop(*this);

        ViewportFocusGlow();
        if (m_Viewport2D && !GameMode::IsActive())
        {
            DrawUIViewport(dl, vpPos, vpSize, ImGui::GetIO().DeltaTime);
        }
        else
        {
            const bool playing = GameMode::IsActive();
            if (playing)
            {
                // BinaxUI only appears in Game View while playing (and in the
                // runtime build); editing the 3D scene keeps the viewport
                // free of UI overlays.  Animations are never neutral here.
                for (const std::string& path : UI::UISystem::Get().AllDocumentPaths())
                    if (UI::UIDocument* uiDocument = UI::UISystem::Get().FindDocument(path))
                        uiDocument->EditorNeutral = false;
                UI::UISystem::Get().SetPaused(!PhysicsWorld::Get().IsSimulating());
                UI::UISystem::Get().RenderAll(
                    dl, glm::vec2(vpPos.x, vpPos.y), glm::vec2(vpSize.x, vpSize.y),
                    ImGui::GetIO().DeltaTime, m_ViewportHovered);
            }

            if (!playing)
            {
                DrawComponentIcons();
                DrawLightGizmos();
                DrawReflectionProbeGizmos();
                DrawColliderGizmos();
                DrawAudioGizmos();
                DrawReverbZoneGizmos();
                DrawCameraGizmos();
                if (!m_Viewport2D && (m_ViewportHovered || ImGuizmo::IsUsing()))
                    DrawGizmo();
            }
            else
            {
                ImDrawList *gdl = ImGui::GetWindowDrawList();
                gdl->AddRectFilled(
                    ImVec2(vpPos.x + 10.0f, vpPos.y + 10.0f),
                    ImVec2(vpPos.x + 104.0f, vpPos.y + 34.0f),
                    IM_COL32(190, 55, 55, 210), 4.0f);
                gdl->AddText(ImVec2(vpPos.x + 20.0f, vpPos.y + 15.0f),
                             IM_COL32(255, 255, 255, 255), "GAME   F6");
            }
        }

        if (m_PickCallback &&
            !GameMode::IsActive() &&
            !m_Viewport2D &&
            m_ViewportHovered &&
            !ImGuizmo::IsOver() &&
            !ImGuizmo::IsUsing() &&
            !ImGui::GetIO().WantTextInput &&
            ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
            vpSize.x > 0 && vpSize.y > 0)
        {
            const ImVec2 mouse = ImGui::GetIO().MousePos;
            const ImVec2 uv(
                (mouse.x - vpPos.x) / vpSize.x,
                1.0f - (mouse.y - vpPos.y) / vpSize.y);

            if (uv.x >= 0.0f && uv.x <= 1.0f &&
                uv.y >= 0.0f && uv.y <= 1.0f)
            {
                const entt::entity picked = m_PickCallback(uv);

                if (ImGui::GetIO().KeyShift)
                    ToggleSelect(picked);
                else
                    SelectOnly(picked);
            }
        }
    }
    else
    {
        m_ViewportHovered = false;
    }

    ImGui::End();
    ImGui::PopStyleVar();
}

float& EditorUI::SnapStep()
{
    switch (m_GizmoOperation)
    {
    case 1:  return m_SnapRotate;    
    case 2:  return m_SnapScale;     
    default: return m_SnapTranslate; 
    }
}

void EditorUI::DrawComponentIcons()
{
    if (!m_Viewport)
        return;

    const ImVec2 vpPos(m_ViewportScreenX, m_ViewportScreenY);
    const ImVec2 vpSize(m_ViewportScreenW, m_ViewportScreenH);
    if (vpSize.x <= 0.0f || vpSize.y <= 0.0f)
        return;

    const glm::mat4 viewProj = m_ProjectionMatrix * m_ViewMatrix;
    const glm::vec3 camPos =
        glm::vec3(glm::inverse(m_ViewMatrix) * glm::vec4(0.0f, 0.0f, 0.0f, 1.0f));
    ImDrawList* dl = ImGui::GetWindowDrawList();

    struct IconDraw
    {
        entt::entity Entity;
        GLuint Texture;
        ImVec2 Center;
        float Depth;
        bool Selected;
    };
    std::vector<IconDraw> draws;

    auto view = m_Registry.view<Transform>();
    for (auto entity : view)
    {
        if (m_Registry.any_of<EntityFlags>(entity) &&
            !m_Registry.get<EntityFlags>(entity).Enabled)
            continue;
        if (IsEditorCamera(entity))
            continue;

        std::string iconPath;
        if (const auto* light = m_Registry.try_get<LightComponent>(entity))
        {
            switch (light->Type)
            {
                case LightType::Directional:
                    iconPath = "resources/icons/directional_light.png";
                    break;
                case LightType::Spot:
                    iconPath = "resources/icons/spot_light.png";
                    break;
                case LightType::Point:
                default:
                    iconPath = "resources/icons/point_light.png";
                    break;
            }
        }
        else if (m_Registry.any_of<CameraComponent>(entity))
            iconPath = "resources/icons/camera.png";
        else if (m_Registry.any_of<AudioSourceComponent>(entity) ||
                 m_Registry.any_of<AudioReverbZoneComponent>(entity))
            iconPath = "resources/icons/audio.png";
        else if (m_Registry.any_of<ReflectionProbeComponent>(entity))
            iconPath = "resources/icons/reflection_probe.png";
        else if (m_Registry.any_of<ScriptComponent>(entity))
            iconPath = "resources/icons/script.png";
        if (iconPath.empty())
            continue;

        const GLuint texture = LoadEditorIcon(iconPath);
        if (texture == 0)
            continue;

        const glm::mat4 world = TransformSystem::GetWorldMatrix(m_Registry, entity);
        const glm::vec3 worldPos(world[3]);
        const glm::vec4 clip = viewProj * glm::vec4(worldPos, 1.0f);
        if (clip.w <= 1e-4f)
            continue;
        const glm::vec3 ndc = glm::vec3(clip) / clip.w;
        if (ndc.x < -1.08f || ndc.x > 1.08f ||
            ndc.y < -1.08f || ndc.y > 1.08f)
            continue;

        IconDraw draw;
        draw.Entity = entity;
        draw.Texture = texture;
        draw.Center = ImVec2(vpPos.x + (ndc.x * 0.5f + 0.5f) * vpSize.x,
                             vpPos.y + (-ndc.y * 0.5f + 0.5f) * vpSize.y);
        draw.Depth = glm::dot(worldPos - camPos, worldPos - camPos);
        draw.Selected = (m_SelectedEntity == entity) ||
                        (m_SelectedEntities.count(entity) != 0);
        draws.push_back(draw);
    }

    // Draw far icons first; selected icons last so they stay readable.
    std::sort(draws.begin(), draws.end(),
              [](const IconDraw& a, const IconDraw& b)
              {
                  if (a.Selected != b.Selected)
                      return b.Selected;
                  return a.Depth > b.Depth;
              });

    for (const IconDraw& draw : draws)
    {
        const float half = draw.Selected ? 21.0f : 16.0f;
        const ImVec2 p0(draw.Center.x - half, draw.Center.y - half);
        const ImVec2 p1(draw.Center.x + half, draw.Center.y + half);
        // No rectangular backdrop: keep the PNG alpha so billboards read as
        // transparent icons in the 3D viewport.  A tinted copy of the same
        // silhouette acts as a soft drop shadow for contrast.
        dl->AddImage(reinterpret_cast<ImTextureID>((intptr_t)draw.Texture),
                     ImVec2(p0.x + 2.0f, p0.y + 3.0f),
                     ImVec2(p1.x + 2.0f, p1.y + 3.0f),
                     ImVec2(0, 0), ImVec2(1, 1),
                     IM_COL32(0, 0, 0, draw.Selected ? 160 : 110));
        dl->AddImage(reinterpret_cast<ImTextureID>((intptr_t)draw.Texture),
                     p0, p1, ImVec2(0, 0), ImVec2(1, 1),
                     draw.Selected ? IM_COL32_WHITE
                                   : IM_COL32(235, 240, 250, 220));
    }
}

void EditorUI::DrawLightGizmos()
{
    if (!m_ShowLightGizmos) return;
    if (!m_Viewport)        return;

    const ImVec2 vpPos (m_ViewportScreenX, m_ViewportScreenY);
    const ImVec2 vpSize(m_ViewportScreenW, m_ViewportScreenH);
    if (vpSize.x <= 0.0f || vpSize.y <= 0.0f) return;

    const glm::mat4 viewProj = m_ProjectionMatrix * m_ViewMatrix;
    const glm::vec2 vpOrigin(vpPos.x, vpPos.y);
    const glm::vec2 vpExtent(vpSize.x, vpSize.y);

    auto worldToScreen = [&](const glm::vec3& p, ImVec2& out) -> bool
    {
        glm::vec2 screen;
        if (!EditorGizmoProjection::ProjectPoint(viewProj, p, vpOrigin,
                                                 vpExtent, 1.5f, screen))
            return false;
        out = ImVec2(screen.x, screen.y);
        return true;
    };

    ImDrawList* dl = ImGui::GetWindowDrawList();

    auto drawPolyline = [&](const std::vector<glm::vec3>& pts,
                            ImU32 color, float thick)
    {
        for (size_t i = 1; i < pts.size(); ++i)
        {
            glm::vec2 a, b;
            if (EditorGizmoProjection::ProjectSegment(
                    viewProj, pts[i - 1], pts[i], vpOrigin, vpExtent, a, b))
                dl->AddLine(ImVec2(a.x, a.y), ImVec2(b.x, b.y), color, thick);
        }
    };

    auto drawCircle3D = [&](const glm::vec3& c, float r,
                            const glm::vec3& a1, const glm::vec3& a2,
                            ImU32 color, float thick, int seg = 48)
    {
        std::vector<glm::vec3> pts;
        pts.reserve(seg + 1);
        for (int i = 0; i <= seg; ++i)
        {
            const float t = 2.0f * 3.14159265f * float(i) / float(seg);
            pts.push_back(c + r * (std::cos(t) * a1 + std::sin(t) * a2));
        }
        drawPolyline(pts, color, thick);
    };

    auto drawCross = [&](const ImVec2& p, ImU32 color, float size)
    {
        dl->AddLine(ImVec2(p.x - size, p.y), ImVec2(p.x + size, p.y), color, 1.5f);
        dl->AddLine(ImVec2(p.x, p.y - size), ImVec2(p.x, p.y + size), color, 1.5f);
    };

    auto view = m_Registry.view<Transform, LightComponent>();
    for (auto entity : view)
    {
        if (m_Registry.any_of<EntityFlags>(entity) &&
            !m_Registry.get<EntityFlags>(entity).Enabled)
            continue;

        const bool selected = (m_SelectedEntity == entity) ||
                              (m_SelectedEntities.count(entity) > 0);
        if (!selected)
            continue;

        const auto& lc = view.get<LightComponent>(entity);

        
        const glm::mat4 world = TransformSystem::GetWorldMatrix(m_Registry, entity);
        const glm::vec3 worldPos(world[3]);
        glm::vec3 worldFwd = glm::vec3(world * glm::vec4(0.0f, 0.0f, -1.0f, 0.0f));
        const float fwdLen2 = glm::dot(worldFwd, worldFwd);
        if (fwdLen2 > 1e-8f)
            worldFwd = glm::normalize(worldFwd);
        else
            worldFwd = glm::vec3(0.0f, 0.0f, -1.0f);
        

        const ImU32 color = IM_COL32(
            int(lc.Color.x * 255.0f),
            int(lc.Color.y * 255.0f),
            int(lc.Color.z * 255.0f),
            selected ? 255 : 180);
        const ImU32 dim = IM_COL32(
            int(lc.Color.x * 255.0f),
            int(lc.Color.y * 255.0f),
            int(lc.Color.z * 255.0f),
            selected ? 160 : 90);

        ImVec2 iconPos;
        const bool iconVisible = worldToScreen(worldPos, iconPos);

        if (lc.Type == LightType::Point)
        {
            const float r = glm::max(lc.Range, 0.01f);
            drawCircle3D(worldPos, r, {1,0,0}, {0,1,0}, dim, 1.0f);
            drawCircle3D(worldPos, r, {0,1,0}, {0,0,1}, dim, 1.0f);
            drawCircle3D(worldPos, r, {1,0,0}, {0,0,1}, dim, 1.0f);

            if (iconVisible) drawCross(iconPos, color, 6.0f);
        }
        else if (lc.Type == LightType::Spot)
        {
            const glm::vec3 fwd = worldFwd;

            const glm::vec3 upRef = (std::abs(fwd.y) < 0.99f)
                ? glm::vec3(0,1,0) : glm::vec3(1,0,0);
            const glm::vec3 right = glm::normalize(glm::cross(fwd, upRef));
            const glm::vec3 up    = glm::normalize(glm::cross(right, fwd));

            const float range    = glm::max(lc.Range, 0.01f);
            const float outerAng = std::acos(glm::clamp(lc.OuterCutoff, -0.9999f, 0.9999f));
            const float innerAng = std::acos(glm::clamp(lc.InnerCutoff, -0.9999f, 0.9999f));
            const float outerR   = range * std::tan(outerAng);
            const float innerR   = range * std::tan(innerAng);

            const glm::vec3 baseC = worldPos + fwd * range;

            drawCircle3D(baseC, outerR, right, up, dim, 1.0f);
            drawCircle3D(baseC, innerR, right, up, dim, 1.0f, 32);

            for (int i = 0; i < 4; ++i)
            {
                const float a = 0.5f * 3.14159265f * float(i);
                const glm::vec3 edge =
                    baseC + outerR * (std::cos(a) * right + std::sin(a) * up);
                drawPolyline({ worldPos, edge }, dim, 1.0f);
            }

            drawPolyline({ worldPos, baseC }, color, 1.5f);

            if (iconVisible) drawCross(iconPos, color, 6.0f);
        }
        else
        {
            const glm::vec3 fwd = worldFwd;
            const float len  = 3.0f;
            const glm::vec3 tail = worldPos - fwd * len * 0.5f;
            const glm::vec3 head = worldPos + fwd * len * 0.5f;
            drawPolyline({ tail, head }, color, 2.0f);

            const glm::vec3 upRef = (std::abs(fwd.y) < 0.99f)
                ? glm::vec3(0,1,0) : glm::vec3(1,0,0);
            const glm::vec3 right = glm::normalize(glm::cross(fwd, upRef));
            const glm::vec3 up    = glm::normalize(glm::cross(right, fwd));
            const float hw = 0.15f * len;
            drawPolyline({ head, head - fwd * hw + right * hw * 0.5f }, color, 1.5f);
            drawPolyline({ head, head - fwd * hw - right * hw * 0.5f }, color, 1.5f);
            drawPolyline({ head, head - fwd * hw + up * hw * 0.5f },    color, 1.5f);
            drawPolyline({ head, head - fwd * hw - up * hw * 0.5f },    color, 1.5f);

            if (iconVisible) drawCross(iconPos, color, 6.0f);
        }
    }
}

void EditorUI::DrawCameraGizmos()
{
    if (!m_Viewport)
        return;
    const ImVec2 vpPos(m_ViewportScreenX, m_ViewportScreenY);
    const ImVec2 vpSize(m_ViewportScreenW, m_ViewportScreenH);
    if (vpSize.x <= 0.0f || vpSize.y <= 0.0f)
        return;
    const glm::mat4 viewProj = m_ProjectionMatrix * m_ViewMatrix;
    const glm::vec2 vpOrigin(vpPos.x, vpPos.y);
    const glm::vec2 vpExtent(vpSize.x, vpSize.y);
    auto worldToScreen = [&](const glm::vec3 &p, ImVec2 &out) -> bool
    {
        glm::vec2 screen;
        if (!EditorGizmoProjection::ProjectPoint(viewProj, p, vpOrigin,
                                                 vpExtent, 1.5f, screen))
            return false;
        out = ImVec2(screen.x, screen.y);
        return true;
    };
    ImDrawList *dl = ImGui::GetWindowDrawList();
    auto drawLine3D = [&](const glm::vec3 &a, const glm::vec3 &b,
                          ImU32 col, float thick)
    {
        glm::vec2 sa, sb;
        if (EditorGizmoProjection::ProjectSegment(viewProj, a, b, vpOrigin,
                                                  vpExtent, sa, sb))
            dl->AddLine(ImVec2(sa.x, sa.y), ImVec2(sb.x, sb.y), col, thick);
    };
    constexpr float kGizmoFarClip = 15.0f;
    static const int kQuad[4][2] = {{0, 1}, {1, 3}, {3, 2}, {2, 0}};
    auto view = m_Registry.view<Transform, CameraComponent>();
    for (auto entity : view)
    {
        if (IsEditorCamera(entity))
            continue;
        if (m_Registry.any_of<EntityFlags>(entity) &&
            !m_Registry.get<EntityFlags>(entity).Enabled)
            continue;
        const auto &cam = view.get<CameraComponent>(entity);
        const glm::mat4 world = TransformSystem::GetWorldMatrix(m_Registry, entity);
        const glm::vec3 pos(world[3]);
        const bool selected = (m_SelectedEntity == entity) ||
                              (m_SelectedEntities.count(entity) > 0);
        const ImU32 iconCol = selected ? IM_COL32(235, 237, 242, 255)
                                       : IM_COL32(170, 180, 195, 210);
        const float iconThick = selected ? 2.0f : 1.5f;
        ImVec2 icon;
        if (worldToScreen(pos, icon))
        {
            dl->AddRect(ImVec2(icon.x - 9.0f, icon.y - 6.0f),
                        ImVec2(icon.x + 4.0f, icon.y + 6.0f),
                        iconCol, 2.0f, 0, iconThick);
            dl->AddTriangle(ImVec2(icon.x + 4.0f, icon.y - 3.0f),
                            ImVec2(icon.x + 11.0f, icon.y - 6.0f),
                            ImVec2(icon.x + 11.0f, icon.y + 6.0f),
                            iconCol, iconThick);
            dl->AddCircleFilled(ImVec2(icon.x - 2.5f, icon.y), 2.0f, iconCol, 8);
        }
        if (!selected && !m_ShowCameraFrustums)
            continue;
        const float aspect = (vpSize.y > 0.0f) ? (vpSize.x / vpSize.y) : 1.777f;
        const float nearP = std::max(cam.NearPlane, 0.01f);
        const float farP = std::min(std::max(cam.FarPlane, nearP + 0.05f),
                                    kGizmoFarClip);
        const glm::mat4 proj =
            (cam.Projection == ProjectionType::Orthographic)
                ? glm::ortho(-cam.OrthoSize * aspect, cam.OrthoSize * aspect,
                             -cam.OrthoSize, cam.OrthoSize, nearP, farP)
                : glm::perspective(glm::radians(glm::clamp(cam.FOV, 1.0f, 179.0f)),
                                   aspect, nearP, farP);
        const glm::mat4 invViewProj = glm::inverse(proj * glm::inverse(world));
        glm::vec3 corner[8];
        bool valid = true;
        for (int i = 0; i < 8; ++i)
        {
            const glm::vec4 ndc((i & 1) ? 1.0f : -1.0f,
                                (i & 2) ? 1.0f : -1.0f,
                                (i & 4) ? 1.0f : -1.0f,
                                1.0f);
            const glm::vec4 h = invViewProj * ndc;
            if (!std::isfinite(h.w) || std::abs(h.w) < 1e-6f)
            {
                valid = false;
                break;
            }
            corner[i] = glm::vec3(h) / h.w;
            if (!std::isfinite(corner[i].x) ||
                !std::isfinite(corner[i].y) ||
                !std::isfinite(corner[i].z))
            {
                valid = false;
                break;
            }
        }
        if (!valid)
            continue;
        const ImU32 nearCol = selected ? IM_COL32(235, 237, 242, 255)
                                       : IM_COL32(150, 160, 175, 150);
        const ImU32 farCol = selected ? IM_COL32(235, 237, 242, 170)
                                      : IM_COL32(150, 160, 175, 90);
        const ImU32 sideCol = selected ? IM_COL32(235, 237, 242, 120)
                                       : IM_COL32(150, 160, 175, 60);
        const float thick = selected ? 2.0f : 1.0f;
        for (int i = 0; i < 4; ++i)
        {
            const int a = kQuad[i][0];
            const int b = kQuad[i][1];
            drawLine3D(corner[a], corner[b], nearCol, thick);
            drawLine3D(corner[a + 4], corner[b + 4], farCol, thick);
            drawLine3D(corner[a], corner[a + 4], sideCol, thick);
        }
        const glm::vec3 topMid = (corner[2] + corner[3]) * 0.5f;
        const glm::vec3 topEdge = corner[3] - corner[2];
        glm::vec3 up(world[1]);
        const float upLen = glm::length(up);
        up = (upLen > 1e-6f) ? (up / upLen) : glm::vec3(0.0f, 1.0f, 0.0f);
        const float triSize = std::max(glm::length(topEdge) * 0.16f, 0.02f);
        const glm::vec3 baseA = topMid - topEdge * 0.10f;
        const glm::vec3 baseB = topMid + topEdge * 0.10f;
        const glm::vec3 apex = topMid + up * triSize;
        drawLine3D(baseA, baseB, nearCol, thick);
        drawLine3D(baseB, apex, nearCol, thick);
        drawLine3D(apex, baseA, nearCol, thick);
        drawLine3D(pos, topMid, sideCol, 1.0f);
    }
}

void EditorUI::DrawGizmo()
{
    if (m_SelectedEntity == entt::null || !m_Registry.valid(m_SelectedEntity))
        return;
    if (!m_Registry.any_of<Transform>(m_SelectedEntity))
        return;
    if (IsEditorCamera(m_SelectedEntity))
        return;

    ImGuiContext& g = *ImGui::GetCurrentContext();
    ImGuiWindow* win = ImGui::GetCurrentWindow();

    const bool overGizmo    = ImGuizmo::IsOver() || ImGuizmo::IsUsing();
    const bool activeIsMove = (g.ActiveId != 0) && (g.ActiveId == win->MoveId);

    if (activeIsMove && overGizmo)
        ImGui::ClearActiveID();

    if (m_ViewportHovered)
    {
        g.HoveredWindow = win;
        g.HoveredWindowUnderMovingWindow = win;
    }

    const bool rmbHeld    = Input::IsMouseButtonPressed(GLFW_MOUSE_BUTTON_RIGHT);
    const bool textInput  = ImGui::GetIO().WantTextInput;
    const bool gizmoUsing = ImGuizmo::IsUsing();

    if (!rmbHeld && !textInput && !gizmoUsing)
    {
        if (Input::IsKeyJustPressed(GLFW_KEY_W)) m_GizmoOperation = 0;
        if (Input::IsKeyJustPressed(GLFW_KEY_E)) m_GizmoOperation = 1;
        if (Input::IsKeyJustPressed(GLFW_KEY_R)) m_GizmoOperation = 2;
        if (Input::IsKeyJustPressed(GLFW_KEY_X))
            m_GizmoMode = (m_GizmoMode == 0) ? 1 : 0;
    }

    ImGuizmo::SetDrawlist();
    ImGuizmo::SetRect(m_ViewportScreenX, m_ViewportScreenY,
                      m_ViewportScreenW, m_ViewportScreenH);

    auto& transform = m_Registry.get<Transform>(m_SelectedEntity);

    glm::mat4 parentWorld = glm::mat4(1.0f);
    if (const auto* pc = m_Registry.try_get<ParentComponent>(m_SelectedEntity))
    {
        if (pc->Parent != entt::null && m_Registry.valid(pc->Parent))
            parentWorld = TransformSystem::GetWorldMatrix(m_Registry, pc->Parent);
    }

    glm::mat4 model = TransformSystem::GetWorldMatrix(m_Registry, m_SelectedEntity);

    ImGuizmo::OPERATION op = ImGuizmo::TRANSLATE;
    switch (m_GizmoOperation)
    {
        case 0: op = ImGuizmo::TRANSLATE; break;
        case 1: op = ImGuizmo::ROTATE;    break;
        case 2: op = ImGuizmo::SCALE;     break;
    }
    const ImGuizmo::MODE mode = (m_GizmoMode == 0) ? ImGuizmo::WORLD : ImGuizmo::LOCAL;

    const bool manipulated = ImGuizmo::Manipulate(
        glm::value_ptr(m_ViewMatrix),
        glm::value_ptr(m_ProjectionMatrix),
        op, mode, glm::value_ptr(model));

    if (manipulated)
    {
        glm::mat4 local = glm::inverse(parentWorld) * model;

        glm::vec3 translation, scale;
        glm::quat rotation;
        DecomposeGizmoMatrix(local, transform, translation, rotation, scale);

        if (m_SnapEnabled)
        {
            const float step = SnapStep();
            if (step > 1e-5f)
            {
                if (m_GizmoOperation == 0)
                {
                    glm::vec3 worldPos(model[3]);
                    worldPos = glm::round(worldPos / step) * step;

                    glm::mat4 snappedWorld = model;
                    snappedWorld[3] = glm::vec4(worldPos, 1.0f);

                    const glm::mat4 snappedLocal =
                        glm::inverse(parentWorld) * snappedWorld;
                    DecomposeGizmoMatrix(snappedLocal, transform,
                                         translation, rotation, scale);
                }
                else if (m_GizmoOperation == 1)
                {
                    const glm::vec3 euler = glm::degrees(glm::eulerAngles(rotation));
                    rotation = glm::quat(glm::radians(glm::round(euler / step) * step));
                }
                else
                {
                    const glm::vec3 snapped = glm::round(scale / step) * step;
                    auto keepNonZero = [step](float v)
                    {
                        if (std::abs(v) < step)
                            return (v < 0.0f) ? -step : step;
                        return v;
                    };
                    scale.x = keepNonZero(snapped.x);
                    scale.y = keepNonZero(snapped.y);
                    scale.z = keepNonZero(snapped.z);
                }
            }
        }

        constexpr float kMinScale = 1e-4f;
        auto clampScale = [&](float s)
        {
            if (!std::isfinite(s) || std::abs(s) < kMinScale)
                return (s < 0.0f) ? -kMinScale : kMinScale;
            return s;
        };
        scale.x = clampScale(scale.x);
        scale.y = clampScale(scale.y);
        scale.z = clampScale(scale.z);

        if (std::isfinite(translation.x) && std::isfinite(translation.y) &&
            std::isfinite(translation.z))
            transform.Position = translation;

        const float qlen2 = rotation.w * rotation.w + rotation.x * rotation.x +
                            rotation.y * rotation.y + rotation.z * rotation.z;
        transform.Rotation = (qlen2 > 1e-12f) ? glm::normalize(rotation)
                                              : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
        transform.Scale    = scale;
    }

    if (gizmoUsing)
    {
        if (!m_GizmoWasUsing)
            m_EditGestureActive = true;
        m_GizmoWasUsing = true;
    }
    else if (m_GizmoWasUsing)
    {
        m_GizmoWasUsing = false;
        m_EditGestureActive = false;
        InvalidateHierarchyCache();
        RecordUndo();
    }
}

void EditorUI::DrawCreateObjectDropdown()
{
    if (ImGui::Button("Create Object"))
        ImGui::OpenPopup("CreateObjectPopup");

    if (ImGui::BeginPopup("CreateObjectPopup"))
    {
        if (ImGui::MenuItem("Empty Object")) CreateEmptyEntity();
        if (ImGui::MenuItem("3D Cube"))      CreateCubeEntity();
        if (ImGui::BeginMenu("BinaxUI"))
        {
            if (ImGui::MenuItem("Canvas / Group (New Screen)")) CreateUIScreen();
            ImGui::Separator();
            if (ImGui::MenuItem("Canvas / Group")) CreateUIWidget("Group");
            if (ImGui::MenuItem("Button")) CreateUIWidget("Button");
            if (ImGui::MenuItem("Slider")) CreateUIWidget("Slider");
            if (ImGui::MenuItem("Dropdown")) CreateUIWidget("Dropdown");
            if (ImGui::MenuItem("Image")) CreateUIWidget("Image");
            if (ImGui::MenuItem("Text")) CreateUIWidget("Text");
            ImGui::EndMenu();
        }
        ImGui::EndPopup();
    }
}

void EditorUI::DrawHierarchy()
{
    ImGui::Begin("Hierarchy", nullptr,
                 ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_MenuBar);

    
    
    if (ImGui::BeginMenuBar())
    {
        if (ImGui::BeginMenu("File"))
        {
            if (ImGui::MenuItem("Save", "Ctrl+S")) SaveScene();
            if (ImGui::MenuItem("Load", "Ctrl+O")) LoadScene();
            ImGui::Separator();
            if (ImGui::MenuItem("Return to Binax Project Browser"))
                m_ReturnToProjectBrowserRequested = true;
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Settings"))
        {
            if (ImGui::MenuItem("Build Settings..."))
                OpenBuildSettings();
            ImGui::Separator();
            if (ImGui::MenuItem("Lighting Settings"))
                m_ShowLightingSettings = true;
            if (ImGui::MenuItem("Physics Layers..."))
                m_ShowPhysicsLayers = true;
            if (ImGui::MenuItem("Input Actions..."))
                OpenInputMapEditor();
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Build"))
        {
            if (ImGui::MenuItem("Build Settings..."))
                OpenBuildSettings();
            ImGui::Separator();
            if (ImGui::MenuItem("Build & Run"))
            {
                OpenBuildSettings();
                if (m_BuildSettingsLoaded)
                    SaveAndStartBuild(true);
            }
            if (ImGui::MenuItem("Open Build Output Folder"))
            {
                OpenBuildSettings();
                std::string buildError;
                if (!BuildSystem::RevealBuilt(Paths::GetProjectRoot(),
                                              m_BuildSettings, buildError))
                    Notify(ImGuiToastType_Warning, 3600, "%s", buildError.c_str());
            }
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Window"))
        {
            if (ImGui::MenuItem("Asset Browser / Console", nullptr,
                                &m_ShowBottomPanel))
            {
                if (m_ShowBottomPanel)
                    m_BottomPanelTab = 0;
            }
            if (ImGui::MenuItem("Asset Pipeline", nullptr, &m_ShowAssetPipeline))
            {
            }
            if (ImGui::MenuItem("Cinematics", "F8", &m_ShowCinematics))
            {
            }
            ImGui::EndMenu();
        }
        ImGui::EndMenuBar();
    }

    
    if (AnimatedButton("+ New", ImVec2(80, 28), true))
        ImGui::OpenPopup("CreateMenuPopup");

    if (ImGui::BeginPopup("CreateMenuPopup"))
    {
        if (ImGui::MenuItem("Create Empty"))
            CreateEmptyEntity();

        if (ImGui::BeginMenu("Light"))
        {
            if (ImGui::MenuItem("Directional (Sun)")) CreateLightEntity(LightType::Directional);
            if (ImGui::MenuItem("Spot"))              CreateLightEntity(LightType::Spot);
            if (ImGui::MenuItem("Point"))             CreateLightEntity(LightType::Point);
            ImGui::EndMenu();
        }

        if (ImGui::MenuItem("Audio Source"))
            CreateAudioSourceEntity();
        if (ImGui::MenuItem("Script"))
            CreateScriptEntity();
        if (ImGui::MenuItem("Player"))
            CreatePlayerEntity();
        if (ImGui::MenuItem("Player Camera"))
            CreatePlayerCameraEntity();
        if (ImGui::MenuItem("Audio Reverb Zone"))
            CreateAudioReverbZoneEntity();
        if (ImGui::MenuItem("Reflection Box"))
            CreateReflectionProbeEntity();
        if (ImGui::MenuItem("Decal"))
            CreateDecalEntity();

        if (ImGui::BeginMenu("BinaxUI"))
        {
            if (ImGui::MenuItem("Canvas / Group (New Screen)"))
                CreateUIScreen();
            ImGui::Separator();
            if (ImGui::MenuItem("Canvas / Group"))
                CreateUIWidget("Group");
            if (ImGui::MenuItem("Button"))
                CreateUIWidget("Button");
            if (ImGui::MenuItem("Slider"))
                CreateUIWidget("Slider");
            if (ImGui::MenuItem("Dropdown"))
                CreateUIWidget("Dropdown");
            if (ImGui::MenuItem("Image"))
                CreateUIWidget("Image");
            if (ImGui::MenuItem("Text"))
                CreateUIWidget("Text");
            ImGui::EndMenu();
        }

        if (ImGui::MenuItem("Import Mesh..."))
        {
            PropertyWidgets::OpenFileBrowser(
                "Import Mesh",
                MeshImporter::GetSupportedExtensions(),
                [this](const std::string& path) { ImportMeshFromFile(path); });
        }

        if (ImGui::BeginMenu("Primitives"))
        {
            if (ImGui::MenuItem("Cube"))
                CreateCubeEntity();
            ImGui::EndMenu();
        }

        ImGui::EndPopup();
    }

    
    ImGui::SameLine();
    ImGui::BeginDisabled(!CanUndo());
    if (AnimatedButton("Undo", ImVec2(64, 28), false)) Undo();
    ImGui::EndDisabled();

    ImGui::SameLine();
    ImGui::BeginDisabled(!CanRedo());
    if (AnimatedButton("Redo", ImVec2(64, 28), false))
        Redo();
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::TextDisabled("|");
    ImGui::SameLine();
    {
        const bool gm = GameMode::IsActive();
        if (AnimatedButton(gm ? "Editor" : "Game", ImVec2(70, 28), gm))
        {
            if (gm)
            {
                GameMode::SetActive(false);
            }
            else if (GameMode::HasCamera(m_Registry))
            {
                GameMode::SetActive(true);
                if (!PhysicsWorld::Get().IsSimulating())
                    PhysicsWorld::Get().StartSimulation(m_Registry);
                MarkCameraTeleported();
            }
            else
            {
                Notify(ImGuiToastType_Warning, 3000,
                       "No Player Camera - create one via + New -> Player Camera");
            }
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Toggle first-person Game View (F6)\nESC returns to the editor");
    }
    ImGui::SameLine();
    if (AnimatedButton("Reload Scripts", ImVec2(120, 28), false))
    {
        const int n = ScriptSystem::ReloadAll(m_Registry);
        Notify(ImGuiToastType_Info, 2000, "Reloaded %d script(s)", n);
        InvalidateHierarchyCache();
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Hot-reload all .bxlua scripts in the scene (keeps inspector values)");
    ImGui::SameLine();
    {
        const bool sim = PhysicsWorld::Get().IsSimulating();
        if (AnimatedButton(sim ? "Stop" : "Play", ImVec2(70, 28), sim))
        {
            if (sim)
                PhysicsWorld::Get().StopSimulation(m_Registry);
            else
                PhysicsWorld::Get().StartSimulation(m_Registry);
            MarkCameraTeleported();
            InvalidateHierarchyCache();
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Play / Stop physics simulation (F5)\nStop restores original transforms");
    }
    ImGui::Separator();

    
    if (m_FocusSearch)
    {
        ImGui::SetKeyboardFocusHere();
        m_FocusSearch = false;
    }
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x -
                            (m_HierarchySearch[0] ? 24.0f : 0.0f));
    ImGui::InputTextWithHint("##HierarchySearch", "Search...",
                             m_HierarchySearch, IM_ARRAYSIZE(m_HierarchySearch));
    if (m_HierarchySearch[0] != '\0')
    {
        ImGui::SameLine();
        if (ImGui::SmallButton("X"))
            m_HierarchySearch[0] = '\0';
    }
    ImGui::Separator();

    DrawUIHierarchy();
    ImGui::Separator();

    
    if (m_HierarchySearch[0] != '\0')
    {
        const std::string filter = ToLowerAscii(m_HierarchySearch);
        bool anyMatch = false;

        for (auto entity : m_Registry.view<NameComponent>())
        {
            const std::string& name = m_Registry.get<NameComponent>(entity).Name;
            if (ToLowerAscii(name).find(filter) == std::string::npos)
                continue;

            anyMatch = true;
            ImGui::PushID(static_cast<int>(entity));

            const bool enabled = !m_Registry.any_of<EntityFlags>(entity) ||
                                 m_Registry.get<EntityFlags>(entity).Enabled;
            if (!enabled)
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.5f, 0.5f, 0.5f, 1.0f));

            const bool isSelected = (m_SelectedEntities.count(entity) != 0);
            if (ImGui::Selectable(name.c_str(), isSelected))
            {
                if (ImGui::GetIO().KeyShift)
                    ToggleSelect(entity);
                else
                    SelectOnly(entity);
            }

            if (!enabled)
                ImGui::PopStyleColor();

            ImGui::PopID();
        }

        if (!anyMatch)
            ImGui::TextDisabled("No matches");
    }
    else
    {
        
        if (m_HierarchyDirty)
            RebuildHierarchyCache();

        std::unordered_set<entt::entity> visited;
        for (auto entity : m_HierarchyRootsCache)
            DrawEntityRow(entity, m_HierarchyCache, visited);

        const ImVec2 avail = ImGui::GetContentRegionAvail();
        const ImVec2 emptySize(avail.x > 1.0f ? avail.x : 1.0f,
                               avail.y > 28.0f ? avail.y : 28.0f);
        ImGui::InvisibleButton("##HierarchyEmptySpace", emptySize);
        if (ImGui::IsItemClicked(ImGuiMouseButton_Left))
            ClearSelection();
        if (ImGui::BeginDragDropTarget())
        {
            if (const ImGuiPayload *payload = ImGui::AcceptDragDropPayload("BINAX_ENTITY"))
            {
                const auto dragged = *static_cast<const entt::entity *>(payload->Data);
                SetParent(dragged, entt::null);
            }
            ImGui::EndDragDropTarget();
        }
    }

    if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) &&
        ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
        !ImGui::IsAnyItemHovered() &&
        !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup))
    {
        ClearSelection();
    }

    if ((m_SelectedEntity != entt::null || !m_SelectedEntities.empty()) &&
        ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) &&
        ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
        !ImGui::IsAnyItemHovered() &&
        !ImGui::IsAnyItemActive() &&
        !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId))
    {
        ClearSelection();
    }
    if (m_PendingDuplicate != entt::null)
    {
        const entt::entity e = m_PendingDuplicate;
        m_PendingDuplicate = entt::null;
        DuplicateEntity(e);
    }
    else if (m_PendingDelete != entt::null)
    {
        const entt::entity e = m_PendingDelete;
        m_PendingDelete = entt::null;
        DeleteEntity(e);
    }

    ImGui::End();
}

void EditorUI::RebuildHierarchyCache()
{
    
    m_HierarchyCache.clear();
    m_HierarchyRootsCache.clear();

    auto view = m_Registry.view<NameComponent>();

    
    
    
    

    for (auto entity : view)
    {
        const auto* pc = m_Registry.try_get<ParentComponent>(entity);
        if (pc && pc->Parent != entt::null && pc->Parent != entity &&
            m_Registry.valid(pc->Parent) &&
            m_Registry.any_of<NameComponent>(pc->Parent))
        {
            m_HierarchyCache[pc->Parent].push_back(entity);
        }
        else
        {
            m_HierarchyRootsCache.push_back(entity);
        }
    }

    m_HierarchyDirty = false;
}

void EditorUI::DrawEntityRow(
    entt::entity entity,
    const std::unordered_map<entt::entity, std::vector<entt::entity>>& children,
    std::unordered_set<entt::entity>& visited)
{
    if (!m_Registry.valid(entity) || !m_Registry.any_of<NameComponent>(entity))
        return;
    if (!visited.insert(entity).second)
        return;   

    const auto childIt = children.find(entity);
    const bool hasChildren = (childIt != children.end() && !childIt->second.empty());

    ImGui::PushID(static_cast<int>(entity));

    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow |
                               ImGuiTreeNodeFlags_SpanAvailWidth |
                               ImGuiTreeNodeFlags_DefaultOpen;
    if (m_SelectedEntities.count(entity))
        flags |= ImGuiTreeNodeFlags_Selected;
    if (!hasChildren)
        flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
    if (m_ForceOpenNodes.erase(entity) > 0)
        ImGui::SetNextItemOpen(true, ImGuiCond_Always);

    const bool isProtected = IsProtectedEntity(entity);

    const bool enabled = !m_Registry.any_of<EntityFlags>(entity) ||
                         m_Registry.get<EntityFlags>(entity).Enabled;
    if (!enabled)
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.5f, 0.5f, 0.5f, 1.0f));

    const bool open = ImGui::TreeNodeEx("##node", flags, "%s",
                                        GetEntityName(entity).c_str());

    if (!enabled)
        ImGui::PopStyleColor();

    if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen())
    {
        if (ImGui::GetIO().KeyShift)
            ToggleSelect(entity);
        else
            SelectOnly(entity);
    }

    
    if (!isProtected && ImGui::BeginDragDropSource())
    {
        ImGui::SetDragDropPayload("BINAX_ENTITY", &entity, sizeof(entt::entity));
        ImGui::TextUnformatted(GetEntityName(entity).c_str());
        ImGui::EndDragDropSource();
    }

    
    if (!isProtected && ImGui::BeginDragDropTarget())
    {
        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("BINAX_ENTITY"))
        {
            const auto dragged = *static_cast<const entt::entity*>(payload->Data);
            if (dragged != entity)
                SetParent(dragged, entity);
        }
        ImGui::EndDragDropTarget();
    }

    if (ImGui::BeginPopupContextItem())
    {
        if (!isProtected)
        {
            if (m_Registry.any_of<Transform>(entity) &&
                ImGui::MenuItem("Save as Prefab..."))
            {
                m_PendingPrefabSave = entity;
            }
            if (ImGui::MenuItem("Duplicate Object")) m_PendingDuplicate = entity;
            if (ImGui::MenuItem("Delete Object"))    m_PendingDelete = entity;
            if (m_Registry.any_of<ParentComponent>(entity))
            {
                if (ImGui::MenuItem("Unparent")) SetParent(entity, entt::null);
            }
            if (m_Registry.any_of<AnimatorComponent>(entity))
            {
                if (ImGui::MenuItem("Import Animation..."))
                {
                    SelectOnly(entity);
                    PropertyWidgets::OpenFileBrowser("Import Animation",
                                                     MeshImporter::GetSupportedExtensions(),
                                                     [this](const std::string &p)
                                                     { ImportAnimationFromFile(p); });
                }
            }
        }
        else
        {
            ImGui::Text("System object - cannot modify");
        }
        ImGui::EndPopup();
    }

    if (open && hasChildren)
    {
        for (auto child : childIt->second)
            DrawEntityRow(child, children, visited);
        ImGui::TreePop();
    }

    ImGui::PopID();
}

void EditorUI::DrawInspector()
{
    ImGui::Begin("Inspector", nullptr, ImGuiWindowFlags_NoCollapse);

    if (DrawInspectorAssetImportSettings(
            m_AssetBrowser.GetSelectedAssetPath()))
    {
        ImGui::End();
        return;
    }

    if (m_SelectedEntity == entt::null || !m_Registry.valid(m_SelectedEntity))
    {
        ImGui::TextUnformatted("No entity selected");
        ImGui::End();
        return;
    }

    EnsureUIEditingDocument();
    if (m_UIEditorEntity != entt::null)
    {
        UI::UIDocument* uiDocument = UI::UISystem::Get().FindDocument(m_UIEditingPath);
        if (uiDocument && uiDocument->Registry.valid(m_UIEditorEntity))
        {
            DrawUIInspector(*uiDocument, m_UIEditorEntity);
            ImGui::End();
            return;
        }
        m_UIEditorEntity = entt::null;
    }

    if (auto* uiScreen = m_Registry.try_get<UI::UIScreenRefComponent>(m_SelectedEntity))
    {
        ImGui::PushID("##BinaxUIScreenRef");
        ImGui::TextColored(ImVec4(0.34f, 0.76f, 1.0f, 1.0f), "BINAXUI SCREEN REFERENCE");
        if (ImGui::Button("Edit in 2D Viewport", ImVec2(190.0f, 0.0f)))
        {
            SetUIEditingDocument(uiScreen->ConfigPath);
            m_UIEditorEntity = entt::null;
            m_Viewport2D = true;
            m_UIZoom = 1.0f;
            m_UIPan = glm::vec2(0.0f);
        }
        ImGui::SameLine();
        if (ImGui::Button("Play / Preview", ImVec2(120.0f, 0.0f)))
        {
            SetUIEditingDocument(uiScreen->ConfigPath);
            m_UIEditorEntity = entt::null;
            if (GameMode::HasCamera(m_Registry))
            {
                GameMode::SetActive(true);
                if (!PhysicsWorld::Get().IsSimulating())
                    PhysicsWorld::Get().StartSimulation(m_Registry);
                MarkCameraTeleported();
            }
            else
            {
                Notify(ImGuiToastType_Warning, 3000,
                       "No Player Camera - create one via + New -> Player Camera");
            }
        }
        ImGui::TextDisabled("The scene stores only this .bxcfg reference. Active in pause: %s",
                            uiScreen->ActiveInPause ? "yes" : "no");
        ImGui::Separator();
        ImGui::PopID();
    }

    if (const auto* prefabLink =
            m_Registry.try_get<PrefabInstanceComponent>(m_SelectedEntity))
    {
        ImGui::PushID("##PrefabInstanceBanner");
        ImGui::TextColored(ImVec4(0.45f, 0.72f, 1.0f, 1.0f),
                           "PREFAB INSTANCE");
        ImGui::TextWrapped("%s", prefabLink->PrefabPath.c_str());
        const std::uint64_t instanceId = prefabLink->InstanceId;
        const std::string prefabPath = prefabLink->PrefabPath;
        ImGui::TextDisabled("Local entity %d  |  instance %llu",
                            prefabLink->PrefabEntityId,
                            static_cast<unsigned long long>(
                                instanceId));
        const entt::entity prefabRoot =
            PrefabSystem::GetRoot(m_Registry, m_SelectedEntity);
        if (prefabRoot != entt::null && prefabRoot != m_SelectedEntity)
        {
            if (ImGui::SmallButton("Select Root"))
                SelectOnly(prefabRoot);
            ImGui::SameLine();
        }
        if (ImGui::SmallButton("Detach"))
        {
            const auto members = PrefabSystem::GetInstanceEntities(
                m_Registry, instanceId);
            for (const entt::entity member : members)
            {
                if (m_Registry.valid(member))
                    m_Registry.remove<PrefabInstanceComponent>(member);
            }
            InvalidateHierarchyCache();
            RecordUndo();
            BINAX_LOG_INFO("Detached prefab instance {} from '{}'",
                           static_cast<unsigned long long>(instanceId),
                           prefabPath);
            Notify(ImGuiToastType_Info, 2500, "Prefab instance detached");
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Keep the objects, but remove their asset link");
        ImGui::TextDisabled("Edits are stored in this scene as instance overrides.");
        ImGui::Separator();
        ImGui::PopID();
    }

        
    
    const bool isSystemEntity =
        IsEditorCamera(m_SelectedEntity) ||
        m_Registry.any_of<SkyboxComponent>(m_SelectedEntity) ||
        m_Registry.any_of<PostProcessComponent>(m_SelectedEntity);

    if (!isSystemEntity)
    {
        auto& flags = m_Registry.get_or_emplace<EntityFlags>(m_SelectedEntity);

        bool flagsChanged = false;
        ImGui::PushID("##EntityFlagsHeader");

        if (ImGui::Checkbox("Enabled", &flags.Enabled))
            flagsChanged = true;
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Enable / disable this object (hidden = not rendered)");

        
        const float staticW = ImGui::CalcTextSize("Static").x +
                              ImGui::GetFrameHeight() +
                              ImGui::GetStyle().ItemInnerSpacing.x;
        ImGui::SameLine(ImGui::GetContentRegionMax().x - staticW);
        if (ImGui::Checkbox("Static", &flags.Static))
            flagsChanged = true;
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Static object (future: baked lighting / culling)");

        {
            const PhysicsLayerSettings &layerSettings = PhysicsLayerSettings::Active();
            const int layer = PhysicsLayerSettings::ClampLayer(flags.Layer);
            const std::string preview =
                std::to_string(layer) + ": " + layerSettings.GetLayerName(layer);
            ImGui::SetNextItemWidth(260.0f);
            if (ImGui::BeginCombo("Layer", preview.c_str()))
            {
                for (int i = 0; i < PhysicsLayerSettings::LayerCount; ++i)
                {
                    const std::string label =
                        std::to_string(i) + ": " + layerSettings.GetLayerName(i);
                    const bool selected = (layer == i);
                    if (ImGui::Selectable(label.c_str(), selected))
                    {
                        flags.Layer = i;
                        flagsChanged = true;
                    }
                    if (selected)
                        ImGui::SetItemDefaultFocus();
                }
                ImGui::EndCombo();
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Physics layer (0..31). Changing it rebuilds the Jolt body.\n"
                                  "The collision matrix is edited in Settings -> Physics Layers.");
        }

        ImGui::PopID();

        if (flagsChanged)
        {
            InvalidateHierarchyCache();
            RecordUndo();
        }
        ImGui::Separator();
    }

    if (!isSystemEntity)
    {
        const bool hasMesh = m_Registry.any_of<MeshComponent>(m_SelectedEntity);
        const MeshSkinData* skin = hasMesh
            ? MeshLibrary::Get().GetSkin(
                  m_Registry.get<MeshComponent>(m_SelectedEntity).MeshId)
            : nullptr;
        const bool skinned = skin && skin->HasSkin;
        ImGui::TextDisabled("TRANSFORM TOOLS");
        if (hasMesh)
        {
            ImGui::BeginDisabled(skinned);
            if (ImGui::Button("Apply Rotation & Scale", ImVec2(200, 0)))
                ApplyMeshTransformInPlace(false);
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip(
                    "Bake local rotation and scale into a new mesh copy, then set\n"
                    "Rotation 0 and Scale 1 (like Apply Rotation & Scale in Blender).\n"
                    "The result is saved as a .bxmesh and stays unchanged after reload.");
            ImGui::EndDisabled();
            if (ImGui::Button("Apply All Transforms", ImVec2(200, 0)))
                ApplyMeshTransformInPlace(true);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip(
                    "Bake position, rotation and scale into a new mesh copy and\n"
                    "reset the object to Location 0 / Rotation 0 / Scale 1.");
        }
        if (ImGui::Button("Reset Transform", ImVec2(200, 0)))
            ResetSelectedTransform();
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Reset local position, rotation and scale to defaults");
        ImGui::Separator();
    }

    const bool isCamera = IsEditorCamera(m_SelectedEntity);
    const bool isSkybox = m_Registry.any_of<SkyboxComponent>(m_SelectedEntity);

    std::string pendingRemove;

    for (const auto& entryPtr : Reflect::ComponentRegistry::Get().All())
    {
        const auto& entry = *entryPtr;
        if (!entry.Has(m_Registry, m_SelectedEntity)) continue;

        ImGui::PushID(entry.TypeId);
        ImGui::TextUnformatted(entry.Name.c_str());

        const bool isTransform = (entry.Name == "Transform");
        const bool isName      = (entry.Name == "Name");
        const bool canRemove   = !isCamera && !isSkybox && !isTransform && !isName &&
                                 entry.Name != "UI Screen Reference";

        if (canRemove)
        {
            const float buttonW = ImGui::CalcTextSize("Remove").x +
                                  ImGui::GetStyle().FramePadding.x * 2.0f;
            ImGui::SameLine(ImGui::GetContentRegionMax().x - buttonW);
            if (ImGui::SmallButton("Remove"))
                pendingRemove = entry.Name;
        }

        ImGui::Indent();

        void* obj = entry.GetPtr(m_Registry, m_SelectedEntity);
        const Reflect::ClassInfo* info = Reflect::TypeRegistry::Get().Find(entry.TypeId);
        if (obj && info)
        {
            for (const auto &prop : info->Properties)
            {
                if (PropertyWidgets::Draw(obj, prop))
                    m_InspectorPendingRec = true;
                if (ImGui::IsItemActivated())
                    m_EditGestureActive = true;
            }
        }
        if (entry.Name == "Particle System" &&
            m_Registry.any_of<ParticleSystemComponent>(m_SelectedEntity))
        {
            auto& ps = m_Registry.get<ParticleSystemComponent>(m_SelectedEntity);
            ImGui::Separator();
            ImGui::TextDisabled("GPU ring cursor: %u  |  slots: %d",
                                ps.EmissionCursor,
                                std::clamp(ps.MaxParticles, 1,
                                           static_cast<int>(kMaxParticlesPerEmitter)));
            ImGui::TextDisabled("Cycle: %.2f / %.2f s  |  bursts fired: %d",
                                ps.CycleTime, std::max(ps.Duration, 0.01f),
                                ps.BurstsFired);
            if (ImGui::SmallButton("Restart Emission"))
            {
                ResetParticleRuntime(ps);
                Notify(ImGuiToastType_Info, 1800, "Particle emission restarted");
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Resets emission timing, bursts and the start delay.\n"
                                  "Already alive particles finish their lifetime normally.");
            ImGui::TextDisabled("Spawn, simulate, cull and indirect draw run on the GPU.");
        }
        if (entry.Name == "LOD Component" &&
            m_Registry.any_of<LodComponent>(m_SelectedEntity))
        {
            DrawLodComponentUI(m_SelectedEntity);
        }
        if (entry.Name == "Rigidbody" &&
            m_Registry.any_of<RigidbodyComponent>(m_SelectedEntity))
        {
            glm::vec3 vel(0.0f);
            if (PhysicsWorld::Get().GetBodyVelocity(m_SelectedEntity, vel))
            {
                const bool awake = PhysicsWorld::Get().IsBodyAwake(m_SelectedEntity);
                ImGui::Separator();
                ImGui::Text("Velocity: %.2f, %.2f, %.2f  (%.2f m/s)",
                            vel.x, vel.y, vel.z, glm::length(vel));
                ImGui::TextDisabled("Body: %s", awake ? "awake" : "sleeping");
            }
            else
            {
                ImGui::TextDisabled("Press F5 (Play) to simulate");
            }
        }
        if (entry.Name == "Box Collider" ||
            entry.Name == "Sphere Collider" ||
            entry.Name == "Capsule Collider")
        {
            if (!m_Registry.any_of<RigidbodyComponent>(m_SelectedEntity))
                ImGui::TextDisabled("No Rigidbody - acts as a STATIC collider");
        }
        if (entry.Name == "Ragdoll" &&
            m_Registry.any_of<RagdollComponent>(m_SelectedEntity))
        {
            auto &rc = m_Registry.get<RagdollComponent>(m_SelectedEntity);
            ImGui::Separator();
            if (!m_Registry.any_of<AnimatorComponent>(m_SelectedEntity))
            {
                ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.3f, 1.0f),
                                   "Needs Animator with a skeleton on this entity");
            }
            else if (!PhysicsWorld::Get().IsSimulating())
            {
                ImGui::TextDisabled("Press F5 (Play) - ragdoll builds in simulation");
            }
            else
            {
                const int bodies = RagdollSystem::GetBodyCount(m_SelectedEntity);
                if (bodies == 0)
                {
                    ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.3f, 1.0f),
                                       "No bones matched - fill Bone Filter (e.g. Hips,Spine,Head)");
                }
                else
                {
                    ImGui::Text("Bodies: %d   Physics: %.0f%%", bodies,
                                RagdollSystem::GetPhysicsWeight(m_SelectedEntity) * 100.0f);
                    ImGui::TextDisabled("Phase: %s",
                                        RagdollSystem::GetPhaseName(m_SelectedEntity));
                }
                if (ImGui::Button(rc.Active ? "Get Up" : "Activate Ragdoll", ImVec2(170, 0)))
                {
                    rc.Active = !rc.Active;
                    m_InspectorPendingRec = true;
                }
                ImGui::SameLine();
                if (ImGui::Button("Rebuild", ImVec2(90, 0)))
                    RagdollSystem::Invalidate(m_SelectedEntity);
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Rebuild bodies after changing shape/mass parameters");
                ImGui::Separator();
                static float s_HitPower = 60.0f;
                ImGui::SetNextItemWidth(150.0f);
                ImGui::DragFloat("Hit Power", &s_HitPower, 1.0f, 1.0f, 500.0f, "%.0f N.s");
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Impulse magnitude applied to the body (kg*m/s)");
                const glm::vec3 camFwd = -glm::normalize(glm::vec3(
                    m_ViewMatrix[0][2], m_ViewMatrix[1][2], m_ViewMatrix[2][2]));
                if (ImGui::Button("Test Hit", ImVec2(110, 0)))
                {
                    rc.Active = true;
                    if (!RagdollSystem::ApplyImpulseToBone(m_SelectedEntity, "spine",
                                                           camFwd * s_HitPower))
                        RagdollSystem::ApplyImpulseToBone(m_SelectedEntity, "hips",
                                                          camFwd * s_HitPower);
                    m_InspectorPendingRec = true;
                }
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Push the chest along the camera direction");
                ImGui::SameLine();
                if (ImGui::Button("Explosion", ImVec2(110, 0)))
                {
                    rc.Active = true;
                    const glm::vec3 rootPos = glm::vec3(
                        TransformSystem::GetWorldMatrix(m_Registry, m_SelectedEntity)[3]);
                    RagdollSystem::ApplyExplosion(m_SelectedEntity,
                                                  rootPos + glm::vec3(0.0f, 0.3f, 1.0f), 3.0f, s_HitPower * 2.0f);
                    m_InspectorPendingRec = true;
                }
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Radial impulse from a point in front of the character");
                ImGui::TextDisabled("Sleeping: %s",
                                    RagdollSystem::IsSleeping(m_SelectedEntity) ? "yes" : "no");
            }
        }
        if (entry.Name == "Audio Reverb Zone" &&
            m_Registry.any_of<AudioReverbZoneComponent>(m_SelectedEntity))
        {
            DrawAudioReverbZoneUI(m_Registry.get<AudioReverbZoneComponent>(m_SelectedEntity));
        }
        if (entry.Name == "Audio Source" &&
            m_Registry.any_of<AudioSourceComponent>(m_SelectedEntity))
        {
            auto &audio = AudioEngine::Get();
            ImGui::Separator();
            if (!audio.IsInitialized())
            {
                ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.3f, 1.0f),
                                   "Audio engine failed to init - check debug.log");
            }
            else
            {
                ImGui::TextDisabled("Output: %s", audio.GetDeviceInfo().c_str());
                if (ImGui::Button("Test Tone", ImVec2(110, 0)))
                    audio.PlayTestTone(440.0f, 1.0f);
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Play a 440 Hz sine to verify audio output");
                ImGui::SameLine();
                static float s_Master = 1.0f;
                ImGui::SetNextItemWidth(120.0f);
                if (ImGui::SliderFloat("Master", &s_Master, 0.0f, 2.0f, "%.2f"))
                    audio.SetMasterVolume(s_Master);
                ImGui::Separator();
                if (!audio.HasSound(m_SelectedEntity))
                {
                    ImGui::TextDisabled("Clip not loaded - pick an existing audio file");
                }
                else
                {
                    const bool playing = audio.IsPlaying(m_SelectedEntity);
                    ImGui::Text("Status: %s", playing ? "playing" : "stopped");
                    if (playing)
                    {
                        ImGui::SameLine();
                        ImGui::TextDisabled("(%.1f s)",
                                            audio.GetCursorSeconds(m_SelectedEntity));
                    }
                    if (ImGui::Button("Play", ImVec2(80, 0)))
                        audio.Play(m_SelectedEntity);
                    ImGui::SameLine();
                    if (ImGui::Button("Stop", ImVec2(80, 0)))
                        audio.Stop(m_SelectedEntity);
                    ImGui::Separator();
                    DrawAudioSourceReverbUI(m_Registry.get<AudioSourceComponent>(m_SelectedEntity));
                }
            }
        }
        if (entry.Name == "Script" &&
            m_Registry.any_of<ScriptComponent>(m_SelectedEntity))
        {
            auto &sc = m_Registry.get<ScriptComponent>(m_SelectedEntity);
            {
                auto pathIt = m_ScriptLastPath.find(m_SelectedEntity);
                const std::string lastPath =
                    (pathIt != m_ScriptLastPath.end()) ? pathIt->second : std::string();
                if (sc.ScriptPath != lastPath)
                {
                    m_ScriptLastPath[m_SelectedEntity] = sc.ScriptPath;
                    if (!sc.ScriptPath.empty())
                        ScriptSystem::RefreshProperties(m_Registry, m_SelectedEntity);
                    else
                        sc.Properties.clear();
                }
            }
            ImGui::Separator();
            if (sc.ScriptPath.empty())
            {
                ImGui::TextDisabled("No script assigned - pick a .bxlua file");
            }
            else
            {
                if (sc.RuntimeFailed)
                    ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.35f, 1.0f),
                                       "Script error: %s", sc.RuntimeError.c_str());
                else if (ScriptSystem::IsRunning(m_SelectedEntity))
                {
                    ImGui::TextColored(ImVec4(0.55f, 0.85f, 0.6f, 1.0f), "Running");
                    ImGui::SameLine();
                    ImGui::TextDisabled("(%.2f ms)",
                                        ScriptSystem::GetUpdateMs(m_SelectedEntity));
                }
                else if (PhysicsWorld::Get().IsSimulating())
                    ImGui::TextDisabled("Simulating (script not running)");
                else
                    ImGui::TextDisabled("Edit mode - press F5 to run");
                if (ImGui::Button("Reload Script", ImVec2(140, 0)))
                {
                    if (ScriptSystem::RefreshProperties(m_Registry, m_SelectedEntity))
                    {
                        Notify(ImGuiToastType_Success, 2000, "Script properties refreshed");
                        m_InspectorPendingRec = true;
                    }
                    else
                    {
                        Notify(ImGuiToastType_Error, 2500, "Failed to parse script");
                    }
                }
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Re-read the .bxlua file and refresh public fields (keeps matching values)");
                if (!sc.Properties.empty())
                {
                    ImGui::Separator();
                    ImGui::TextUnformatted("Script Properties");
                    for (auto &prop : sc.Properties)
                    {
                        ImGui::PushID(prop.Name.c_str());
                        bool changed = false;
                        switch (prop.Type)
                        {
                        case ScriptPropertyType::Bool:
                            changed = ImGui::Checkbox(prop.Name.c_str(), &prop.BoolValue);
                            break;
                        case ScriptPropertyType::Int:
                            changed = ImGui::DragInt(prop.Name.c_str(), &prop.IntValue, 1.0f);
                            break;
                        case ScriptPropertyType::Float:
                            changed = ImGui::DragFloat(prop.Name.c_str(), &prop.FloatValue, 0.1f);
                            break;
                        case ScriptPropertyType::Vec3:
                            changed = ImGui::DragFloat3(prop.Name.c_str(), &prop.Vec3Value.x, 0.1f);
                            break;
                        case ScriptPropertyType::Color3:
                            changed = ImGui::ColorEdit3(prop.Name.c_str(), &prop.Vec3Value.x);
                            break;
                        case ScriptPropertyType::String:
                        {
                            auto resizeCb = [](ImGuiInputTextCallbackData *data) -> int
                            {
                                if (data->EventFlag == ImGuiInputTextFlags_CallbackResize)
                                {
                                    auto *s = static_cast<std::string *>(data->UserData);
                                    s->resize(static_cast<size_t>(data->BufTextLen));
                                    data->Buf = s->data();
                                }
                                return 0;
                            };
                            changed = ImGui::InputText(prop.Name.c_str(),
                                                       prop.StringValue.data(), prop.StringValue.capacity() + 1,
                                                       ImGuiInputTextFlags_CallbackResize, resizeCb, &prop.StringValue);
                            break;
                        }
                        }
                        if (changed)
                            m_InspectorPendingRec = true;
                        ImGui::PopID();
                    }
                }
            }
        }
        if (entry.Name == "Reflection Probe" &&
            m_Registry.any_of<ReflectionProbeComponent>(m_SelectedEntity))
        {
            auto& rp = m_Registry.get<ReflectionProbeComponent>(m_SelectedEntity);
            auto& lib = ReflectionProbeLibrary::Get();

        const std::string bakePath = Paths::Resolve(AssetFiles::kReflectionBakesFile);

            ImGui::Text("Slot %u / %u", rp.ProbeIndex, lib.GetCount());
            ImGui::SameLine();
            ImGui::TextDisabled("[%s]  [lib: %ux%u]",
                                rp.NeedsBake ? "dirty" : "baked",
                                lib.GetResolution(), lib.GetCount());

            ImGui::Separator();


                        
            {
                const uint32_t resList[] = { 128, 256, 512, 1024 };
                const char*   resStrs[]  = { "128", "256", "512", "1024" };

                int curIdx = 1;
                for (int i = 0; i < 4; ++i)
                    if (resList[i] == rp.Resolution) { curIdx = i; break; }

                ImGui::SetNextItemWidth(150.0f);
                if (ImGui::Combo("Resolution", &curIdx, resStrs, 4))
                {
                    const uint32_t newRes = resList[curIdx];

                    
                    auto probeView = m_Registry.view<ReflectionProbeComponent>();
                    for (auto pe : probeView)
                    {
                        auto& p = probeView.get<ReflectionProbeComponent>(pe);
                        p.Resolution = newRes;
                        p.NeedsBake  = true;
                    }

                    
                    if (lib.GetCount() > 0)
                        lib.RecreateAtResolution(newRes);

                    Notify(ImGuiToastType_Info, 2000,
                           "Resolution set to %u — all probes need re-bake",
                           newRes);
                }
            }

            
            if (ImGui::Button("Bake Now", ImVec2(150, 0)))
            {
                rp.NeedsBake = true;
                Notify(ImGuiToastType_Info, 1500, "Probe queued for bake");
            }
            ImGui::SameLine();
            if (ImGui::Button("Bake + Save", ImVec2(150, 0)))
            {
                
                auto probeView = m_Registry.view<Binax::Transform,
                                                 Binax::ReflectionProbeComponent>();
                for (auto pe : probeView)
                {
                    probeView.get<Binax::ReflectionProbeComponent>(pe).NeedsBake = true;
                }
                Notify(ImGuiToastType_Info, 1500,
                       "Baking all probes, will save at end of frame");
                m_PendingSaveProbes = true;
            }

            ImGui::SameLine();
            if (ImGui::Button("Load From File", ImVec2(150, 0)))
            {
                if (lib.LoadFromFile(bakePath))
                {
                    
                    auto probeView = m_Registry.view<ReflectionProbeComponent>();
                    for (auto pe : probeView)
                    {
                        auto& p = probeView.get<ReflectionProbeComponent>(pe);
                        p.NeedsBake  = false;
                        p.Resolution = lib.GetResolution();
                    }
                    Notify(ImGuiToastType_Success, 2500, "Loaded baked reflections");
                }
                else
                {
                    Notify(ImGuiToastType_Warning, 2500, "No baked file or invalid");
                }
            }
        }

        if (entry.Name == "Animator" &&
            m_Registry.any_of<AnimatorComponent>(m_SelectedEntity))
        {
            auto &ac = m_Registry.get<AnimatorComponent>(m_SelectedEntity);
            auto &animLib = AnimationLibrary::Get();
            auto &skelLib = SkeletonLibrary::Get();
            ImGui::Separator();
            if (skelLib.IsValid(ac.Skeleton))
                ImGui::Text("Skeleton: %u bones",
                            (uint32_t)skelLib.Get(ac.Skeleton).Bones.size());
            else if (!ac.SkeletonName.empty())
                ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.3f, 1.0f),
                                   "Skeleton '%s' not found", ac.SkeletonName.c_str());
            else
                ImGui::TextDisabled("No skeleton — import a skinned model");

            auto &ctrlLib = AnimatorControllerLibrary::Get();
            const char *ctrlPreview = ac.ControllerName.empty()
                                          ? "(none)"
                                          : ac.ControllerName.c_str();
            ImGui::SetNextItemWidth(260.0f);
            if (ImGui::BeginCombo("Controller", ctrlPreview))
            {
                if (ImGui::Selectable("(none)", ac.ControllerName.empty()))
                {
                    ac.ControllerName.clear();
                    ac.Runtime = AnimatorRuntime{};
                    m_InspectorPendingRec = true;
                }
                for (uint32_t ci = 0; ci < ctrlLib.GetCount(); ++ci)
                {
                    const std::string &name = ctrlLib.GetName(ci);
                    const bool sel = ac.ControllerName == name;
                    if (ImGui::Selectable(name.c_str(), sel))
                    {
                        ac.ControllerName = name;
                        ac.Runtime = AnimatorRuntime{};
                        m_InspectorPendingRec = true;
                    }
                    if (sel)
                        ImGui::SetItemDefaultFocus();
                }
                if (ctrlLib.GetCount() == 0)
                    ImGui::TextDisabled("No .bxcontroller files loaded");
                ImGui::EndCombo();
            }

            if (ImGui::Button("Animator Controller Editor..."))
            {
                const AnimatorControllerHandle h = ctrlLib.Find(ac.ControllerName);
                if (ctrlLib.IsValid(h))
                {
                    m_AnimatorControllerEditing = ctrlLib.Get(h);
                    m_AnimatorControllerPath =
                        std::string(AssetFiles::kControllersDir) + "/" +
                        SanitizeFileName(m_AnimatorControllerEditing.Name) +
                        AssetFiles::kControllerExt;
                    m_AnimatorControllerState = 0;
                    m_AnimatorControllerDirty = false;
                    m_AnimatorControllerError.clear();
                    m_ShowAnimatorControllers = true;
                }
                else
                {
                    OpenAnimatorControllerEditor();
                }
            }
            ImGui::SameLine();
            if (ImGui::Button("New Controller From Clips") && !ac.ClipNames.empty())
            {
                AnimatorController controller;
                controller.Name = GetEntityName(m_SelectedEntity) + " Controller";
                for (size_t ci = 0; ci < ac.ClipNames.size(); ++ci)
                {
                    AnimatorState state;
                    state.Name = ac.ClipNames[ci];
                    state.Clip = ac.ClipNames[ci];
                    controller.States.push_back(std::move(state));
                }
                controller.DefaultState = ac.ClipNames.front();
                m_AnimatorControllerEditing = std::move(controller);
                m_AnimatorControllerPath =
                    std::string(AssetFiles::kControllersDir) + "/" +
                    SanitizeFileName(m_AnimatorControllerEditing.Name) +
                    AssetFiles::kControllerExt;
                m_AnimatorControllerState = 0;
                m_AnimatorControllerDirty = true;
                m_AnimatorControllerError.clear();
                m_ShowAnimatorControllers = true;
            }

            bool controllerActive = false;
            if (!ac.ControllerName.empty())
            {
                const AnimatorControllerHandle ch = ctrlLib.Find(ac.ControllerName);
                if (ctrlLib.IsValid(ch))
                {
                    controllerActive = true;
                    const AnimatorController &ctrl = ctrlLib.Get(ch);
                    if (!ac.Runtime.Bound || ac.Runtime.BoundRevision != ctrl.Revision)
                        ac.Runtime.Bind(ctrl, true);
                    ImGui::Text("State: %s  |  time %.2f",
                                ac.Runtime.GetCurrentStateName(ctrl).c_str(),
                                ac.Runtime.StateTime);
                    if (ac.Runtime.IsInTransition())
                    {
                        ImGui::SameLine();
                        ImGui::TextDisabled("fade %.2f", ac.Runtime.GetFadeAlpha());
                    }
                    if (ImGui::CollapsingHeader("Parameters##animatorcontroller",
                                                ImGuiTreeNodeFlags_DefaultOpen))
                    {
                        for (size_t pi = 0; pi < ctrl.Parameters.size(); ++pi)
                        {
                            const AnimatorParameter &p = ctrl.Parameters[pi];
                            ImGui::PushID(static_cast<int>(pi));
                            ImGui::TextUnformatted(p.Name.c_str());
                            ImGui::SameLine(150.0f);
                            ImGui::SetNextItemWidth(140.0f);
                            switch (p.Type)
                            {
                            case AnimatorParameterType::Float:
                            {
                                float v = ac.Runtime.GetFloat(ctrl, p.Name);
                                if (ImGui::DragFloat("##param", &v, 0.05f))
                                {
                                    ac.Runtime.SetFloat(ctrl, p.Name, v);
                                    m_InspectorPendingRec = true;
                                }
                                break;
                            }
                            case AnimatorParameterType::Int:
                            {
                                int v = ac.Runtime.GetInt(ctrl, p.Name);
                                if (ImGui::InputInt("##param", &v))
                                {
                                    ac.Runtime.SetInt(ctrl, p.Name, v);
                                    m_InspectorPendingRec = true;
                                }
                                break;
                            }
                            case AnimatorParameterType::Bool:
                            {
                                bool v = ac.Runtime.GetBool(ctrl, p.Name);
                                if (ImGui::Checkbox("##param", &v))
                                {
                                    ac.Runtime.SetBool(ctrl, p.Name, v);
                                    m_InspectorPendingRec = true;
                                }
                                break;
                            }
                            case AnimatorParameterType::Trigger:
                            {
                                if (ImGui::Button("Trigger"))
                                {
                                    ac.Runtime.SetTrigger(ctrl, p.Name);
                                    m_InspectorPendingRec = true;
                                }
                                ImGui::SameLine();
                                ImGui::TextDisabled(ac.Runtime.GetTrigger(ctrl, p.Name)
                                                        ? "set"
                                                        : "clear");
                                break;
                            }
                            }
                            ImGui::PopID();
                        }
                    }
                    ImGui::TextDisabled("Root motion delta: (%.3f, %.3f, %.3f)%s",
                                        ac.Runtime.RootMotionDeltaPosition.x,
                                        ac.Runtime.RootMotionDeltaPosition.y,
                                        ac.Runtime.RootMotionDeltaPosition.z,
                                        ac.Runtime.RootMotionActive ? "" : "  [off]");
                }
                else
                {
                    ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.3f, 1.0f),
                                       "Controller '%s' not found",
                                       ac.ControllerName.c_str());
                }
            }

            if (!controllerActive)
            {
            float duration = 0.0f;
            if (ac.CurrentClip >= 0 && ac.CurrentClip < (int)ac.ClipNames.size())
            {
                const AnimationHandle h = animLib.Find(ac.ClipNames[ac.CurrentClip]);
                if (animLib.IsValid(h))
                    duration = animLib.Get(h).Duration;
            }
            const char *preview =
                (ac.CurrentClip >= 0 && ac.CurrentClip < (int)ac.ClipNames.size())
                    ? ac.ClipNames[ac.CurrentClip].c_str()
                    : "(none)";
            ImGui::SetNextItemWidth(220.0f);
            if (ImGui::BeginCombo("Clip", preview))
            {
                for (int i = 0; i < (int)ac.ClipNames.size(); ++i)
                {
                    const bool sel = (ac.CurrentClip == i);
                    if (ImGui::Selectable(ac.ClipNames[i].c_str(), sel))
                    {
                        ac.CurrentClip = i;
                        ac.Time = 0.0f;
                        ac.Playing = true;
                        m_InspectorPendingRec = true;
                    }
                    if (sel)
                        ImGui::SetItemDefaultFocus();
                }
                if (ac.ClipNames.empty())
                    ImGui::TextDisabled("No clips — import animation");
                ImGui::EndCombo();
            }
            if (ImGui::Button(ac.Playing ? "Pause" : "Play", ImVec2(80, 0)))
            {
                if (!ac.Playing && duration > 0.0f && ac.Time >= duration - 1e-4f)
                    ac.Time = 0.0f;
                ac.Playing = !ac.Playing;
                m_InspectorPendingRec = true;
            }
            ImGui::SameLine();
            if (ImGui::Button("Restart", ImVec2(80, 0)))
            {
                ac.Time = 0.0f;
                ac.Playing = true;
                m_InspectorPendingRec = true;
            }
            ImGui::SameLine();
            if (ImGui::Checkbox("Loop", &ac.Looping))
                m_InspectorPendingRec = true;
            ImGui::SetNextItemWidth(-1.0f);
            float t = ac.Time;
            const float maxT = (duration > 1e-4f) ? duration : 1.0f;
            if (ImGui::SliderFloat("##AnimTime", &t, 0.0f, maxT, "%.2f s"))
            {
                ac.Time = t;
                m_InspectorPendingRec = true;
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Scrub timeline");
            if (ImGui::Button("Import Animation...", ImVec2(200, 0)))
            {
                PropertyWidgets::OpenFileBrowser("Import Animation",
                                                 MeshImporter::GetSupportedExtensions(),
                                                 [this](const std::string &p)
                                                 { ImportAnimationFromFile(p); });
            }
            ImGui::TextDisabled("%u clip(s)  |  %.2f s",
                                (uint32_t)ac.ClipNames.size(), duration);
            }
        }

        if (entry.Name == "Material" &&
            m_Registry.any_of<MaterialComponent>(m_SelectedEntity))
        {
            auto& mc  = m_Registry.get<MaterialComponent>(m_SelectedEntity);
            auto& lib = MaterialLibrary::Get();

            
            {
                const MaterialShaderType cur =
                    lib.IsValid(mc.MaterialId) ? lib.GetShaderType(mc.MaterialId)
                                               : MaterialShaderType::Lit;

                const char* items[] = {
                    MaterialShaderTypeName(MaterialShaderType::Lit),
                    MaterialShaderTypeName(MaterialShaderType::SimpleLit),
                    MaterialShaderTypeName(MaterialShaderType::Unlit),
                };
                int curIdx = static_cast<int>(cur);

                ImGui::SetNextItemWidth(220.0f);
                if (ImGui::Combo("Shader", &curIdx, items, IM_ARRAYSIZE(items)) &&
                    lib.IsValid(mc.MaterialId))
                {
                    lib.SetShaderType(mc.MaterialId,
                        static_cast<MaterialShaderType>(curIdx));
                    lib.Flush();
                    InvalidateHierarchyCache();
                    RecordUndo();
                }
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip(
                        "Lit: full PBR + IBL\n"
                        "Simple Lit: Lambert, no PBR maps, no IBL\n"
                        "Unlit: albedo only, no lighting");
            }

            
            const std::string currentName = lib.IsValid(mc.MaterialId)
                                                ? lib.GetName(mc.MaterialId)
                                                : std::string("(none)");

            static char matFilter[64] = {};
            ImGui::SetNextItemWidth(220.0f);
            ImGui::InputTextWithHint("##matFilter", "Search material...",
                                     matFilter, sizeof(matFilter));

            ImGui::SetNextItemWidth(220.0f);
            if (ImGui::BeginCombo("Material Asset", currentName.c_str()))
            {
                const auto& editData = lib.GetEditData();
                const std::string filter = ToLowerAscii(matFilter);
                bool anyShown = false;

                for (uint32_t i = 0; i < (uint32_t)editData.size(); ++i)
                {
                    const std::string& name = editData[i].Name;
                    if (!filter.empty() &&
                        ToLowerAscii(name).find(filter) == std::string::npos)
                        continue;

                    anyShown = true;
                    const bool selected = (mc.MaterialId == i);
                    std::string label = name + "  (" + std::to_string(i) + ")";

                    if (ImGui::Selectable(label.c_str(), selected))
                    {
                        mc.MaterialId = i;
                        InvalidateHierarchyCache();
                        RecordUndo();
                    }
                    if (selected)
                        ImGui::SetItemDefaultFocus();
                }
                if (!anyShown) ImGui::TextDisabled("No matches");
                ImGui::EndCombo();
            }

            
            if (lib.IsValid(mc.MaterialId))
            {
                if (ImGui::SmallButton("Edit Material..."))
                {
                    m_EditingMaterial    = mc.MaterialId;
                    m_ShowMaterialEditor = true;
                }
                ImGui::SameLine();
                if (ImGui::SmallButton("Make Unique"))
                {
                    const std::string baseName = lib.GetName(mc.MaterialId);
                    std::string newName = baseName + "_unique";
                    int suffix = 1;
                    while (lib.Find(newName) != kInvalidMaterial)
                        newName = baseName + "_unique" + std::to_string(suffix++);

                    const MaterialHandle nh = lib.Copy(newName, mc.MaterialId);
                    lib.Flush();
                    mc.MaterialId = nh;
                    BINAX_LOG_INFO("Material '{}' made unique for entity {}",
                                   newName, (uint32_t)m_SelectedEntity);
                    Notify(ImGuiToastType_Info, 2000,
                           "Material cloned as '%s'", newName.c_str());
                           InvalidateHierarchyCache();
                    RecordUndo();
                }

                uint32_t users = 0;
                auto mv = m_Registry.view<MaterialComponent>();
                for (auto e : mv)
                    if (mv.get<MaterialComponent>(e).MaterialId == mc.MaterialId)
                        ++users;
                ImGui::TextDisabled(users > 1
                    ? "Shared by %u entities" : "Used by 1 entity", users);
            }
            else
            {
                ImGui::TextDisabled("No material assigned — pick one above.");
            }
        }

        ImGui::Unindent();
        ImGui::Separator();
        ImGui::PopID();

        if (!pendingRemove.empty()) break;
    }

    if (!pendingRemove.empty())
        RemoveComponentFromEntity(m_SelectedEntity, pendingRemove);

    if (!isCamera && !isSkybox)
        DrawAddComponentMenu();

    if (m_InspectorPendingRec && !m_EditGestureActive && !ImGui::IsAnyItemActive())
    {
        m_InspectorPendingRec = false;
        InvalidateHierarchyCache();
        RecordUndo();
    }

    ImGui::End();
}

void EditorUI::DrawAddComponentMenu()
{
    if (ImGui::Button("Add Component"))
        ImGui::OpenPopup("AddComponentPopup");

    if (ImGui::BeginPopup("AddComponentPopup"))
    {
        for (const auto& entryPtr : Reflect::ComponentRegistry::Get().All())
        {
            const auto& entry = *entryPtr;
            if (entry.Hidden) continue;
            if (entry.Has(m_Registry, m_SelectedEntity)) continue;
            if (entry.Name == "Skybox") continue;
            if (entry.Name == "EditorCameraComponent") continue;

            if (ImGui::MenuItem(entry.Name.c_str()))
                AddComponentToEntity(m_SelectedEntity, entry.Name);
        }
        ImGui::EndPopup();
    }
}
void EditorUI::GenerateLodAsset(entt::entity entity)
{
    if (!m_Registry.valid(entity) ||
        !m_Registry.any_of<LodComponent, MeshComponent>(entity))
        return;

    LodComponent& lc = m_Registry.get<LodComponent>(entity);
    const MeshComponent& mc = m_Registry.get<MeshComponent>(entity);
    if (!MeshLibrary::Get().IsValid(mc.MeshId))
    {
        Notify(ImGuiToastType_Error, 3200, "LOD generation needs a valid Mesh Component");
        return;
    }
    const MeshSkinData* skin = MeshLibrary::Get().GetSkin(mc.MeshId);
    if (skin && skin->HasSkin)
    {
        Notify(ImGuiToastType_Error, 3200,
               "Skinned meshes do not support generated LODs yet");
        return;
    }

    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    if (!MeshLibrary::Get().GetGeometry(mc.MeshId, vertices, indices))
    {
        Notify(ImGuiToastType_Error, 3200, "Cannot read the source mesh geometry");
        return;
    }

    const int levelCount = std::clamp(lc.LevelCount, 2, kMaxLodLevels);
    lc.LevelCount = levelCount;
    const int generatedLevels = levelCount - 1;
    std::vector<LodLevelData> levels;
    std::string error;
    if (!LodGenerator::Generate(vertices, indices, generatedLevels,
                                lc.SimplifyRatio, lc.SimplifyStep, levels, &error))
    {
        Notify(ImGuiToastType_Error, 4000, "LOD generation failed: %s", error.c_str());
        return;
    }

    for (int i = 0; i < generatedLevels; ++i)
        levels[i].MaxDistance = LodSettings::LevelMaxDistance(lc, i + 1, levelCount);

    LodAssetData data;
    data.SourceMeshName = MeshLibrary::Get().GetName(mc.MeshId);
    data.Name = data.SourceMeshName + " LODs";
    data.Levels = std::move(levels);

    std::string path = lc.LodAssetPath;
    if (path.empty())
    {
        path = std::string(AssetFiles::kLodsDir) + "/" +
               SanitizeFileName(data.SourceMeshName) + AssetFiles::kLodExt;
    }
    const std::string resolved = Paths::Resolve(path);
    if (!LodAsset::SaveToFile(resolved, data, &error))
    {
        Notify(ImGuiToastType_Error, 4000, "Cannot save LOD asset: %s", error.c_str());
        return;
    }

    lc.LodAssetPath = path;
    if (!LodLibrary::Get().Reload(path, &error))
    {
        Notify(ImGuiToastType_Error, 4000, "Cannot load generated LODs: %s", error.c_str());
        return;
    }

    m_InspectorPendingRec = true;
    m_AssetBrowser.Refresh();
    Notify(ImGuiToastType_Success, 3500, "Generated %d LODs -> %s",
           generatedLevels, path.c_str());
}

void EditorUI::DrawLodComponentUI(entt::entity entity)
{
    if (!m_Registry.valid(entity) || !m_Registry.any_of<LodComponent>(entity))
        return;

    LodComponent& lc = m_Registry.get<LodComponent>(entity);
    ImGui::Separator();

    if (!m_Registry.any_of<MeshComponent>(entity) ||
        !MeshLibrary::Get().IsValid(m_Registry.get<MeshComponent>(entity).MeshId))
    {
        ImGui::TextDisabled("Add a valid Mesh Component before generating LODs.");
        return;
    }
    const MeshHandle meshId = m_Registry.get<MeshComponent>(entity).MeshId;
    const MeshSkinData* skin = MeshLibrary::Get().GetSkin(meshId);
    if (skin && skin->HasSkin)
    {
        ImGui::TextDisabled("Skinned meshes do not support generated LODs yet.");
        return;
    }

    const LodAssetRuntime* asset =
        lc.LodAssetPath.empty() ? nullptr : LodLibrary::Get().Find(lc.LodAssetPath);
    const int generated = asset ? static_cast<int>(asset->MeshIds.size()) : 0;
    const int levels = LodSettings::ResolveLevelCount(lc, generated);

    if (!asset)
    {
        ImGui::TextDisabled("No generated .bxlod loaded. Generate & Save to create one.");
    }
    else
    {
        ImGui::TextDisabled("GPU LOD chain: %d levels (%d generated meshes)",
                            levels, generated);
        for (int level = 0; level < levels; ++level)
        {
            ImGui::BulletText("LOD %d  |  quality %.0f%%  |  <= %.1f m",
                              level,
                              LodSettings::QualityForLevel(lc, level) * 100.0f,
                              LodSettings::LevelMaxDistance(lc, level, levels));
        }
        if (lc.LevelCount > levels)
        {
            ImGui::TextColored(ImVec4(1.0f, 0.72f, 0.25f, 1.0f),
                               "Asset has %d generated levels. Regenerate to add more.",
                               generated);
        }
    }

    if (ImGui::Button("Generate LODs & Save .bxlod"))
        GenerateLodAsset(entity);
    ImGui::SameLine();
    ImGui::BeginDisabled(lc.LodAssetPath.empty());
    if (ImGui::Button("Reload .bxlod"))
    {
        std::string error;
        if (LodLibrary::Get().Reload(lc.LodAssetPath, &error))
            Notify(ImGuiToastType_Info, 2000, "Reloaded LOD asset");
        else
            Notify(ImGuiToastType_Error, 3500, "Cannot reload LOD asset: %s", error.c_str());
    }
    ImGui::EndDisabled();
    ImGui::TextDisabled("Level 0 is the original mesh. Quality is a target triangle ratio.");
    ImGui::TextDisabled("The final level distance is also the cull distance; LOD Bias > 1 keeps detail longer.");
}

void EditorUI::DrawLightingSettingsWindow()
{
    if (!m_ShowLightingSettings)
        return;
    if (!m_LightingSettings)
        return;

    ImGui::SetNextWindowSize(ImVec2(460, 640), ImGuiCond_FirstUseEver);
    bool open = m_ShowLightingSettings;

    if (ImGui::Begin("Lighting Settings", &open, ImGuiWindowFlags_NoCollapse))
    {
        auto &s = *m_LightingSettings;
        bool changed = false;

        
        if (ImGui::CollapsingHeader("Global Ambient", ImGuiTreeNodeFlags_DefaultOpen))
        {
            ImGui::TextDisabled("Base light applied to every lit surface.");
            ImGui::TextDisabled("Black = pure realism, White = fully flat visibility.");

            if (ImGui::ColorEdit3("Ambient Color", &s.AmbientColor.x))
                changed = true;
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Multiplied by albedo and AO. Skybox and Unlit materials are unaffected.");

            if (ImGui::SliderFloat("Ambient Intensity", &s.AmbientIntensity, 0.0f, 2.0f, "%.3f"))
                changed = true;

            if (ImGui::SmallButton("Off"))
            {
                s.AmbientColor = glm::vec3(0.0f);
                changed = true;
            }
            ImGui::SameLine();
            if (ImGui::SmallButton("Dim"))
            {
                s.AmbientColor = glm::vec3(0.03f, 0.035f, 0.045f);
                s.AmbientIntensity = 1.0f;
                changed = true;
            }
            ImGui::SameLine();
            if (ImGui::SmallButton("Neutral"))
            {
                s.AmbientColor = glm::vec3(0.15f);
                s.AmbientIntensity = 1.0f;
                changed = true;
            }
            ImGui::SameLine();
            if (ImGui::SmallButton("Full"))
            {
                s.AmbientColor = glm::vec3(1.0f);
                s.AmbientIntensity = 1.0f;
                changed = true;
            }

            ImGui::Separator();
        }

        
        if (ImGui::CollapsingHeader("Shadows", ImGuiTreeNodeFlags_DefaultOpen))
        {
            changed |= ImGui::Checkbox("Enabled##Shadows", &s.Enabled);

            ImGui::Separator();
            ImGui::TextDisabled("Cascaded Shadow Maps (Directional)");

            const char *cascadeItems[] = {"1", "2", "3", "4"};
            int cascadeIdx = glm::clamp(s.CascadeCount - 1, 0, 3);
            if (ImGui::Combo("Cascade Count", &cascadeIdx, cascadeItems, 4))
            {
                s.CascadeCount = cascadeIdx + 1;
                changed = true;
            }

            const int resVals[] = {512, 1024, 2048, 4096};
            const char *resItems[] = {"512", "1024", "2048", "4096"};
            int resIdx = 2;
            for (int i = 0; i < 4; ++i)
                if (s.GlobalResolution == resVals[i])
                {
                    resIdx = i;
                    break;
                }
            if (ImGui::Combo("Resolution", &resIdx, resItems, 4))
            {
                s.GlobalResolution = resVals[resIdx];
                changed = true;
            }

            changed |= ImGui::SliderFloat("Max Distance", &s.MaxShadowDistance, 5.0f, 500.0f, "%.1f m");
            changed |= ImGui::SliderFloat("Split Lambda", &s.CascadeSplitLambda, 0.0f, 1.0f);

            ImGui::Separator();
            ImGui::TextDisabled("Bias & Filtering");
            changed |= ImGui::SliderFloat("Depth Bias", &s.DepthBias, 0.0f, 0.02f, "%.5f");
            changed |= ImGui::SliderFloat("Normal Bias", &s.NormalBias, 0.0f, 0.20f, "%.4f");
            changed |= ImGui::SliderFloat("Softness", &s.ShadowSoftness, 0.0f, 4.0f);

            ImGui::Separator();
            ImGui::TextDisabled("Fade Out");
            changed |= ImGui::SliderFloat("Fade Out Distance", &s.FadeOutDistance, 0.0f, 100.0f);

            ImGui::Separator();
            ImGui::TextDisabled("Shadow Casting Layers (CSM, Spot, Point)");
            ImGui::TextDisabled("Only objects on checked layers cast shadows.");
            if (ImGui::SmallButton("All##ShadowLayers"))
            {
                s.ShadowLayerMask = 0xFFFFFFFFu;
                changed = true;
            }
            ImGui::SameLine();
            if (ImGui::SmallButton("None##ShadowLayers"))
            {
                s.ShadowLayerMask = 0u;
                changed = true;
            }
            {
                const PhysicsLayerSettings &layerSettings = PhysicsLayerSettings::Active();
                if (ImGui::BeginTable("##ShadowLayerMaskTable", 2,
                                      ImGuiTableFlags_SizingStretchSame))
                {
                    for (int i = 0; i < PhysicsLayerSettings::LayerCount; ++i)
                    {
                        if ((i % 2) == 0)
                            ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(i % 2);
                        ImGui::PushID(i);
                        bool casting = (s.ShadowLayerMask & (1u << i)) != 0u;
                        const std::string label =
                            std::to_string(i) + ": " + layerSettings.GetLayerName(i);
                        if (ImGui::Checkbox(label.c_str(), &casting))
                        {
                            if (casting)
                                s.ShadowLayerMask |= (1u << i);
                            else
                                s.ShadowLayerMask &= ~(1u << i);
                            changed = true;
                        }
                        ImGui::PopID();
                    }
                    ImGui::EndTable();
                }
            }
        }

        ImGui::Separator();

        if (ImGui::Button("Save", ImVec2(120, 0)))
        {
            LightingSettingsSerializer::Save(s, Paths::Resolve(AssetFiles::kLightingFile));
            Notify(ImGuiToastType_Success, 2000, "Lighting settings saved");
        }
        ImGui::SameLine();
        if (ImGui::Button("Reset Defaults", ImVec2(150, 0)))
        {
            s = LightingSettings{};
            LightingSettingsSerializer::Save(s, Paths::Resolve(AssetFiles::kLightingFile));
            Notify(ImGuiToastType_Info, 2000, "Lighting settings reset");
        }

        if (changed && !ImGui::IsAnyItemActive())
            LightingSettingsSerializer::Save(s, Paths::Resolve(AssetFiles::kLightingFile));
    }

    ImGui::End();
    m_ShowLightingSettings = open;
}

void EditorUI::DrawPhysicsLayersWindow()
{
    if (!m_ShowPhysicsLayers)
        return;

    ImGui::SetNextWindowSize(ImVec2(960, 720), ImGuiCond_FirstUseEver);
    bool open = m_ShowPhysicsLayers;

    if (ImGui::Begin("Physics Layers", &open, ImGuiWindowFlags_NoCollapse))
    {
        auto &s = PhysicsLayerSettings::Active();
        bool changed = false;

        ImGui::TextDisabled("Object layer = layer index 0..31 (Jolt ObjectLayer).");
        ImGui::TextDisabled("The broad phase stays compact; collisions are defined by the matrix below.");
        ImGui::Separator();

        if (ImGui::CollapsingHeader("Layer Names", ImGuiTreeNodeFlags_DefaultOpen))
        {
            if (ImGui::BeginTable("##PhysicsLayerNames", 2,
                                  ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH |
                                      ImGuiTableFlags_ScrollY,
                                  ImVec2(0.0f, 180.0f)))
            {
                ImGui::TableSetupColumn("Index", ImGuiTableColumnFlags_WidthFixed, 56.0f);
                ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch);
                ImGui::TableSetupScrollFreeze(0, 1);
                ImGui::TableHeadersRow();

                for (int i = 0; i < PhysicsLayerSettings::LayerCount; ++i)
                {
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::AlignTextToFramePadding();
                    ImGui::Text("%d", i);
                    ImGui::TableSetColumnIndex(1);

                    ImGui::PushID(i);
                    if (PhysicsLayerSettings::IsBuiltin(i))
                    {
                        ImGui::AlignTextToFramePadding();
                        ImGui::TextUnformatted(s.Names[i].c_str());
                        ImGui::SameLine();
                        ImGui::TextDisabled("(built-in)");
                    }
                    else
                    {
                        char buffer[128];
                        std::snprintf(buffer, sizeof(buffer), "%s", s.Names[i].c_str());
                        ImGui::SetNextItemWidth(-1.0f);
                        if (ImGui::InputText("##LayerName", buffer, sizeof(buffer)))
                        {
                            s.Names[i] = buffer;
                            changed = true;
                        }
                    }
                    ImGui::PopID();
                }
                ImGui::EndTable();
            }
        }

        if (ImGui::CollapsingHeader("Collision Matrix", ImGuiTreeNodeFlags_DefaultOpen))
        {
            ImGui::TextDisabled("Symmetric 32x32 matrix: toggling a cell also toggles its mirror cell.");
            if (ImGui::SmallButton("All On"))
            {
                for (int i = 0; i < PhysicsLayerSettings::LayerCount; ++i)
                    for (int k = 0; k < PhysicsLayerSettings::LayerCount; ++k)
                        s.SetCollide(i, k, true);
                changed = true;
            }
            ImGui::SameLine();
            if (ImGui::SmallButton("All Off"))
            {
                for (int i = 0; i < PhysicsLayerSettings::LayerCount; ++i)
                    for (int k = 0; k < PhysicsLayerSettings::LayerCount; ++k)
                        s.SetCollide(i, k, false);
                changed = true;
            }
            ImGui::SameLine();
            if (ImGui::SmallButton("Collide With Self Only"))
            {
                for (int i = 0; i < PhysicsLayerSettings::LayerCount; ++i)
                    for (int k = 0; k < PhysicsLayerSettings::LayerCount; ++k)
                        s.SetCollide(i, k, i == k);
                changed = true;
            }

            if (ImGui::BeginTable("##PhysicsCollisionMatrix", PhysicsLayerSettings::LayerCount + 1,
                                  ImGuiTableFlags_Borders | ImGuiTableFlags_ScrollX |
                                      ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingFixedFit |
                                      ImGuiTableFlags_RowBg,
                                  ImVec2(0.0f, 300.0f)))
            {
                ImGui::TableSetupColumn("Layer", ImGuiTableColumnFlags_WidthFixed, 150.0f);
                for (int i = 0; i < PhysicsLayerSettings::LayerCount; ++i)
                {
                    const std::string label = std::to_string(i);
                    ImGui::TableSetupColumn(label.c_str(), ImGuiTableColumnFlags_WidthFixed, 26.0f);
                }
                ImGui::TableSetupScrollFreeze(1, 1);
                ImGui::TableHeadersRow();

                for (int i = 0; i < PhysicsLayerSettings::LayerCount; ++i)
                {
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::AlignTextToFramePadding();
                    ImGui::Text("%d: %s", i, s.GetLayerName(i).c_str());

                    for (int k = 0; k < PhysicsLayerSettings::LayerCount; ++k)
                    {
                        ImGui::TableSetColumnIndex(k + 1);
                        ImGui::PushID(i * PhysicsLayerSettings::LayerCount + k);
                        bool collide = s.ShouldCollide(i, k);
                        if (ImGui::Checkbox("##collide", &collide))
                        {
                            s.SetCollide(i, k, collide);
                            changed = true;
                        }
                        ImGui::PopID();
                    }
                }
                ImGui::EndTable();
            }
        }

        ImGui::Separator();
        const std::string path = Paths::Resolve(AssetFiles::kPhysicsLayersFile);
        if (ImGui::Button("Save", ImVec2(120, 0)))
        {
            PhysicsLayerSettingsSerializer::Save(s, path);
            Notify(ImGuiToastType_Success, 2000, "Physics layers saved");
        }
        ImGui::SameLine();
        if (ImGui::Button("Reset Defaults", ImVec2(150, 0)))
        {
            s.ResetToDefaults();
            changed = true;
        }
        ImGui::SameLine();
        ImGui::TextDisabled("%s", path.c_str());

        // Save immediately: names are typed with InputText, and waiting for
        // the field to become inactive would lose the last edit.
        if (changed)
            PhysicsLayerSettingsSerializer::Save(s, path);
    }

    ImGui::End();
    m_ShowPhysicsLayers = open;
}

void EditorUI::OpenInputMapAsset(const std::string& path)
{
    if (path.empty())
        return;
    InputActionMap map;
    std::string error;
    const std::string resolved = Paths::Resolve(path);
    if (!InputActionMap::LoadFromFile(resolved, map, &error))
    {
        Notify(ImGuiToastType_Error, 3500, "Input map failed: %s", error.c_str());
        return;
    }
    m_InputMapEditing = std::move(map);
    m_InputMapPath = path;
    m_InputMapError.clear();
    m_InputMapLoaded = true;
    m_InputMapDirty = false;
    m_ShowInputActions = true;
    InputActions::Get().SetMap(m_InputMapEditing, resolved);
    BINAX_LOG_INFO("InputActions: editor opened '{}'", resolved);
}

void EditorUI::OpenInputMapEditor()
{
    if (!m_InputMapLoaded)
    {
        std::string candidate = InputActions::Get().GetSourcePath();
        if (candidate.empty())
            candidate = kDefaultInputMapPath;
        std::error_code ec;
        if (std::filesystem::exists(Paths::FromUtf8(Paths::Resolve(candidate)), ec) && !ec)
        {
            OpenInputMapAsset(candidate);
        }
        else
        {
            m_InputMapEditing = InputActionMap{};
            m_InputMapPath = "Config/new_input.bxinput";
            m_InputMapError.clear();
            m_InputMapLoaded = true;
            m_InputMapDirty = true;
        }
    }
    m_ShowInputActions = true;
}

static bool AnimatorUiStringCombo(const char* label, std::string& value,
                                  const std::vector<std::string>& options)
{
    bool changed = false;
    const char* preview = value.empty() ? "(none)" : value.c_str();
    if (ImGui::BeginCombo(label, preview))
    {
        const bool noneSelected = value.empty();
        if (ImGui::Selectable("(none)", noneSelected))
        {
            value.clear();
            changed = true;
        }
        if (noneSelected)
            ImGui::SetItemDefaultFocus();
        for (size_t i = 0; i < options.size(); ++i)
        {
            const bool selected = value == options[i];
            ImGui::PushID(static_cast<int>(i));
            if (ImGui::Selectable(options[i].c_str(), selected))
            {
                value = options[i];
                changed = true;
            }
            ImGui::PopID();
            if (selected)
                ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    return changed;
}

static bool AnimatorUiIntCombo(const char* label, int& value,
                               const char* const* items, int count)
{
    bool changed = false;
    const int clamped = (value >= 0 && value < count) ? value : 0;
    if (ImGui::BeginCombo(label, items[clamped]))
    {
        for (int i = 0; i < count; ++i)
        {
            const bool selected = (i == value);
            if (ImGui::Selectable(items[i], selected))
            {
                value = i;
                changed = true;
            }
            if (selected)
                ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    return changed;
}

static void AnimatorUiRenameParameter(AnimatorController& controller,
                                      const std::string& oldName,
                                      const std::string& newName)
{
    for (AnimatorState& state : controller.States)
    {
        if (state.Blend.Parameter == oldName) state.Blend.Parameter = newName;
        if (state.Blend.ParameterX == oldName) state.Blend.ParameterX = newName;
        if (state.Blend.ParameterY == oldName) state.Blend.ParameterY = newName;
        for (AnimatorTransition& transition : state.Transitions)
            for (AnimatorCondition& condition : transition.Conditions)
                if (condition.Parameter == oldName)
                    condition.Parameter = newName;
    }
}

static void AnimatorUiRenameState(AnimatorController& controller,
                                  const std::string& oldName,
                                  const std::string& newName)
{
    for (AnimatorState& state : controller.States)
        for (AnimatorTransition& transition : state.Transitions)
            if (transition.Destination == oldName)
                transition.Destination = newName;
    if (controller.DefaultState == oldName)
        controller.DefaultState = newName;
}

void EditorUI::OpenAnimatorControllerAsset(const std::string& path)
{
    auto& lib = AnimatorControllerLibrary::Get();
    if (!lib.Load(path))
    {
        m_AnimatorControllerError = "Failed to load " + path;
        Notify(ImGuiToastType_Error, 3500, "Failed to load '%s'", path.c_str());
        return;
    }
    AnimatorControllerHandle best = kInvalidAnimatorController;
    uint64_t bestRevision = 0;
    for (uint32_t i = 0; i < lib.GetCount(); ++i)
    {
        if (lib.Get(i).Revision >= bestRevision)
        {
            bestRevision = lib.Get(i).Revision;
            best = i;
        }
    }
    if (!lib.IsValid(best))
        return;
    m_AnimatorControllerEditing = lib.Get(best);
    m_AnimatorControllerPath = path;
    m_AnimatorControllerState = 0;
    m_AnimatorControllerDirty = false;
    m_AnimatorControllerError.clear();
    m_ShowAnimatorControllers = true;
    Notify(ImGuiToastType_Success, 2200, "Loaded controller: %s",
           m_AnimatorControllerEditing.Name.c_str());
}

void EditorUI::OpenAnimatorControllerEditor()
{
    if (m_AnimatorControllerEditing.Name.empty() &&
        m_AnimatorControllerEditing.States.empty())
    {
        m_AnimatorControllerEditing = AnimatorController{};
        m_AnimatorControllerEditing.Name = "New Controller";
        m_AnimatorControllerPath = std::string(AssetFiles::kControllersDir) + "/new_controller.bxcontroller";
        m_AnimatorControllerState = 0;
        m_AnimatorControllerDirty = true;
        m_AnimatorControllerError.clear();
    }
    m_ShowAnimatorControllers = true;
}

void EditorUI::DrawAnimatorControllersWindow()
{
    if (!m_ShowAnimatorControllers)
        return;

    ImGui::SetNextWindowSize(ImVec2(920.0f, 820.0f), ImGuiCond_FirstUseEver);
    bool open = m_ShowAnimatorControllers;
    if (!ImGui::Begin("Animator Controllers", &open, ImGuiWindowFlags_NoCollapse))
    {
        ImGui::End();
        m_ShowAnimatorControllers = open;
        return;
    }

    AnimatorController& c = m_AnimatorControllerEditing;
    auto& lib = AnimatorControllerLibrary::Get();
    auto& animLib = AnimationLibrary::Get();
    bool changed = false;

    std::vector<std::string> clipNames;
    clipNames.reserve(animLib.GetCount());
    for (uint32_t i = 0; i < animLib.GetCount(); ++i)
        clipNames.push_back(animLib.GetName(i));

    std::vector<std::string> stateNames;
    stateNames.reserve(c.States.size());
    for (const AnimatorState& state : c.States)
        stateNames.push_back(state.Name);

    std::vector<std::string> parameterNames;
    std::vector<std::string> floatParameterNames;
    std::vector<std::string> intParameterNames;
    for (const AnimatorParameter& p : c.Parameters)
    {
        parameterNames.push_back(p.Name);
        if (p.Type == AnimatorParameterType::Float)
            floatParameterNames.push_back(p.Name);
        else if (p.Type == AnimatorParameterType::Int)
            intParameterNames.push_back(p.Name);
    }

    char buf[512] = {};
    std::snprintf(buf, sizeof(buf), "%s", c.Name.c_str());
    if (ImGui::InputText("Controller Name", buf, sizeof(buf)))
    {
        c.Name = buf;
        changed = true;
    }
    std::snprintf(buf, sizeof(buf), "%s", m_AnimatorControllerPath.c_str());
    if (ImGui::InputText("Asset Path", buf, sizeof(buf)))
        m_AnimatorControllerPath = buf;

    if (ImGui::Button("New"))
    {
        c = AnimatorController{};
        c.Name = "New Controller";
        m_AnimatorControllerPath = std::string(AssetFiles::kControllersDir) + "/new_controller.bxcontroller";
        m_AnimatorControllerState = 0;
        m_AnimatorControllerError.clear();
        m_AnimatorControllerDirty = true;
        changed = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("Load"))
    {
        OpenAnimatorControllerAsset(m_AnimatorControllerPath);
        ImGui::End();
        m_ShowAnimatorControllers = open;
        return;
    }
    ImGui::SameLine();
    if (ImGui::Button("Save"))
    {
        std::string error;
        if (m_AnimatorControllerPath.empty())
            error = "Enter an asset path before saving";
        else if (c.Name.empty())
            error = "Controller name must not be empty";
        else if (!c.Validate(&error))
        {
            // Validate filled the error text.
        }
        else
        {
            const AnimatorControllerHandle h = lib.Add(c.Name, c);
            const std::string resolved = Paths::Resolve(m_AnimatorControllerPath);
            std::error_code ec;
            const auto parent = std::filesystem::path(Paths::FromUtf8(resolved)).parent_path();
            if (!parent.empty())
                std::filesystem::create_directories(parent, ec);
            if (!lib.Save(h, resolved))
                error = "Cannot write " + resolved;
            else
            {
                c = lib.Get(h);
                m_AnimatorControllerError.clear();
                m_AnimatorControllerDirty = false;
                m_AssetBrowser.Refresh();
                Notify(ImGuiToastType_Success, 2400, "Animator controller saved: %s",
                       c.Name.c_str());
            }
        }
        if (!error.empty())
        {
            m_AnimatorControllerError = error;
            Notify(ImGuiToastType_Error, 3500, "Controller invalid: %s", error.c_str());
        }
    }
    ImGui::SameLine();
    if (m_AnimatorControllerDirty)
        ImGui::TextColored(ImVec4(1.0f, 0.7f, 0.3f, 1.0f), "Unsaved changes");

    ImGui::SetNextItemWidth(320.0f);
    if (ImGui::BeginCombo("Loaded Controller", "(pick to edit)"))
    {
        for (uint32_t i = 0; i < lib.GetCount(); ++i)
        {
            const std::string& name = lib.GetName(i);
            if (ImGui::Selectable(name.c_str()))
            {
                c = lib.Get(i);
                m_AnimatorControllerPath =
                    std::string(AssetFiles::kControllersDir) + "/" +
                    SanitizeFileName(c.Name) + AssetFiles::kControllerExt;
                m_AnimatorControllerState = 0;
                m_AnimatorControllerError.clear();
                m_AnimatorControllerDirty = false;
                changed = true;
            }
        }
        ImGui::EndCombo();
    }
    if (!m_AnimatorControllerError.empty())
        ImGui::TextColored(ImVec4(1.0f, 0.5f, 0.4f, 1.0f), "%s",
                           m_AnimatorControllerError.c_str());

    ImGui::SetNextItemWidth(220.0f);
    AnimatorUiStringCombo("Default State", c.DefaultState, stateNames);
    std::snprintf(buf, sizeof(buf), "%s", c.RootMotionNode.c_str());
    if (ImGui::InputText("Root Motion Node", buf, sizeof(buf)))
    {
        c.RootMotionNode = buf;
        changed = true;
    }

    ImGui::Separator();
    if (ImGui::CollapsingHeader("Parameters##animatorcontroller",
                                ImGuiTreeNodeFlags_DefaultOpen))
    {
        static const char* kTypeNames[] = { "Float", "Int", "Bool", "Trigger" };
        int removeParameter = -1;
        for (int i = 0; i < static_cast<int>(c.Parameters.size()); ++i)
        {
            ImGui::PushID(i);
            AnimatorParameter& p = c.Parameters[static_cast<size_t>(i)];
            std::snprintf(buf, sizeof(buf), "%s", p.Name.c_str());
            if (ImGui::InputText("##pname", buf, sizeof(buf)))
            {
                const std::string oldName = p.Name;
                p.Name = buf;
                if (!oldName.empty() && oldName != p.Name)
                    AnimatorUiRenameParameter(c, oldName, p.Name);
                changed = true;
            }
            ImGui::SameLine();
            ImGui::SetNextItemWidth(95.0f);
            int type = static_cast<int>(p.Type);
            if (AnimatorUiIntCombo("##ptype", type, kTypeNames, 4))
            {
                p.Type = static_cast<AnimatorParameterType>(type);
                changed = true;
            }
            ImGui::SameLine();
            ImGui::SetNextItemWidth(120.0f);
            switch (p.Type)
            {
            case AnimatorParameterType::Float:
                if (ImGui::DragFloat("##pdefault", &p.DefaultFloat, 0.05f))
                    changed = true;
                break;
            case AnimatorParameterType::Int:
                if (ImGui::InputInt("##pdefault", &p.DefaultInt))
                    changed = true;
                break;
            case AnimatorParameterType::Bool:
                if (ImGui::Checkbox("##pdefault", &p.DefaultBool))
                    changed = true;
                break;
            case AnimatorParameterType::Trigger:
                ImGui::TextDisabled("edge");
                break;
            }
            ImGui::SameLine();
            if (ImGui::SmallButton("Remove"))
                removeParameter = i;
            ImGui::PopID();
        }
        if (removeParameter >= 0)
        {
            c.Parameters.erase(c.Parameters.begin() + removeParameter);
            changed = true;
        }
        if (ImGui::Button("Add Parameter"))
        {
            AnimatorParameter p;
            p.Name = "NewParameter";
            for (int suffix = 2; c.FindParameter(p.Name) >= 0; ++suffix)
                p.Name = "NewParameter" + std::to_string(suffix);
            c.Parameters.push_back(std::move(p));
            changed = true;
        }
    }

    ImGui::Separator();
    if (ImGui::CollapsingHeader("States", ImGuiTreeNodeFlags_DefaultOpen))
    {
        if (ImGui::Button("Add State"))
        {
            AnimatorState state;
            state.Name = "New State";
            for (int suffix = 2; c.FindState(state.Name) >= 0; ++suffix)
                state.Name = "New State" + std::to_string(suffix);
            c.States.push_back(std::move(state));
            m_AnimatorControllerState = static_cast<int>(c.States.size()) - 1;
            if (c.DefaultState.empty())
                c.DefaultState = c.States.back().Name;
            changed = true;
        }
        ImGui::SameLine();
        if (ImGui::Button("Remove State") && !c.States.empty())
        {
            if (m_AnimatorControllerState >= 0 &&
                m_AnimatorControllerState < static_cast<int>(c.States.size()))
            {
                c.States.erase(c.States.begin() + m_AnimatorControllerState);
                m_AnimatorControllerState = std::min(
                    m_AnimatorControllerState, static_cast<int>(c.States.size()) - 1);
                changed = true;
            }
        }
        if (m_AnimatorControllerState < 0 ||
            m_AnimatorControllerState >= static_cast<int>(c.States.size()))
            m_AnimatorControllerState = c.States.empty()
                ? 0 : static_cast<int>(c.States.size()) - 1;

        ImGui::BeginChild("##AnimatorStateList", ImVec2(0.0f, 100.0f), true);
        for (int i = 0; i < static_cast<int>(c.States.size()); ++i)
        {
            ImGui::PushID(i);
            const std::string& name = c.States[static_cast<size_t>(i)].Name;
            if (ImGui::Selectable(name.empty() ? "(unnamed)" : name.c_str(),
                                  i == m_AnimatorControllerState))
                m_AnimatorControllerState = i;
            ImGui::PopID();
        }
        ImGui::EndChild();

        if (m_AnimatorControllerState >= 0 &&
            m_AnimatorControllerState < static_cast<int>(c.States.size()))
        {
            AnimatorState& s = c.States[static_cast<size_t>(m_AnimatorControllerState)];
            std::snprintf(buf, sizeof(buf), "%s", s.Name.c_str());
            if (ImGui::InputText("State Name", buf, sizeof(buf)))
            {
                const std::string oldName = s.Name;
                s.Name = buf;
                if (!oldName.empty() && oldName != s.Name)
                    AnimatorUiRenameState(c, oldName, s.Name);
                changed = true;
            }
            ImGui::SetNextItemWidth(220.0f);
            AnimatorUiStringCombo("Clip", s.Clip, clipNames);
            ImGui::SetNextItemWidth(110.0f);
            if (ImGui::DragFloat("Speed", &s.Speed, 0.05f, -5.0f, 5.0f))
                changed = true;
            ImGui::SameLine();
            if (ImGui::Checkbox("Loop", &s.Loop))
                changed = true;
            ImGui::SameLine();
            if (ImGui::Checkbox("Root Motion", &s.RootMotion))
                changed = true;

            if (ImGui::Checkbox("Blend Tree", &s.Blend.Enabled))
                changed = true;
            if (s.Blend.Enabled)
            {
                static const char* kBlendNames[] = { "Simple 1D", "Simple 2D", "Direct" };
                int blendType = static_cast<int>(s.Blend.Type);
                if (AnimatorUiIntCombo("Blend Type", blendType, kBlendNames, 3))
                {
                    s.Blend.Type = static_cast<AnimatorBlendType>(blendType);
                    changed = true;
                }
                if (s.Blend.Type == AnimatorBlendType::Simple2D)
                {
                    AnimatorUiStringCombo("Parameter X", s.Blend.ParameterX, floatParameterNames);
                    AnimatorUiStringCombo("Parameter Y", s.Blend.ParameterY, floatParameterNames);
                }
                else if (s.Blend.Type == AnimatorBlendType::Direct)
                    AnimatorUiStringCombo("Parameter", s.Blend.Parameter, intParameterNames);
                else
                    AnimatorUiStringCombo("Parameter", s.Blend.Parameter, floatParameterNames);

                int removeChild = -1;
                for (int ci = 0; ci < static_cast<int>(s.Blend.Children.size()); ++ci)
                {
                    ImGui::PushID(ci);
                    AnimatorBlendChild& child = s.Blend.Children[static_cast<size_t>(ci)];
                    AnimatorUiStringCombo("Child Clip", child.Clip, clipNames);
                    if (s.Blend.Type == AnimatorBlendType::Simple1D)
                    {
                        ImGui::SetNextItemWidth(100.0f);
                        if (ImGui::DragFloat("Threshold", &child.Threshold, 0.1f))
                            changed = true;
                    }
                    else if (s.Blend.Type == AnimatorBlendType::Simple2D)
                    {
                        ImGui::SetNextItemWidth(90.0f);
                        if (ImGui::DragFloat("X", &child.X, 0.1f))
                            changed = true;
                        ImGui::SameLine();
                        ImGui::SetNextItemWidth(90.0f);
                        if (ImGui::DragFloat("Y", &child.Y, 0.1f))
                            changed = true;
                    }
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Remove##blendchild"))
                        removeChild = ci;
                    ImGui::PopID();
                }
                if (removeChild >= 0)
                {
                    s.Blend.Children.erase(s.Blend.Children.begin() + removeChild);
                    changed = true;
                }
                if (ImGui::Button("Add Blend Child"))
                {
                    AnimatorBlendChild child;
                    if (!clipNames.empty())
                        child.Clip = clipNames.front();
                    s.Blend.Children.push_back(std::move(child));
                    changed = true;
                }
            }

            ImGui::Separator();
            ImGui::TextUnformatted("Transitions");
            static const char* kConditionNames[] = {
                "If", "If Not", "Greater", "Less", "Equals", "Not Equal"
            };
            int removeTransition = -1;
            for (int ti = 0; ti < static_cast<int>(s.Transitions.size()); ++ti)
            {
                ImGui::PushID(ti);
                AnimatorTransition& t = s.Transitions[static_cast<size_t>(ti)];
                const std::string header = "Transition " + std::to_string(ti + 1) +
                    " -> " + (t.Destination.empty() ? "(none)" : t.Destination);
                if (ImGui::CollapsingHeader(header.c_str()))
                {
                    AnimatorUiStringCombo("To", t.Destination, stateNames);
                    ImGui::SetNextItemWidth(120.0f);
                    if (ImGui::DragFloat("Duration", &t.Duration, 0.02f, 0.0f, 10.0f))
                        changed = true;
                    if (ImGui::Checkbox("Has Exit Time", &t.HasExitTime))
                        changed = true;
                    if (t.HasExitTime)
                    {
                        ImGui::SetNextItemWidth(120.0f);
                        if (ImGui::SliderFloat("Exit Time", &t.ExitTime, 0.0f, 1.0f, "%.2f"))
                            changed = true;
                    }
                    int removeCondition = -1;
                    for (int ci = 0; ci < static_cast<int>(t.Conditions.size()); ++ci)
                    {
                        ImGui::PushID(ci);
                        AnimatorCondition& condition = t.Conditions[static_cast<size_t>(ci)];
                        AnimatorUiStringCombo("Parameter", condition.Parameter, parameterNames);
                        int mode = static_cast<int>(condition.Mode);
                        if (AnimatorUiIntCombo("Mode", mode, kConditionNames, 6))
                        {
                            condition.Mode = static_cast<AnimatorConditionMode>(mode);
                            changed = true;
                        }
                        ImGui::SetNextItemWidth(120.0f);
                        if (ImGui::DragFloat("Threshold", &condition.Threshold, 0.05f))
                            changed = true;
                        ImGui::SameLine();
                        if (ImGui::SmallButton("Remove##condition"))
                            removeCondition = ci;
                        ImGui::PopID();
                    }
                    if (removeCondition >= 0)
                    {
                        t.Conditions.erase(t.Conditions.begin() + removeCondition);
                        changed = true;
                    }
                    if (ImGui::Button("Add Condition"))
                    {
                        AnimatorCondition condition;
                        if (!parameterNames.empty())
                            condition.Parameter = parameterNames.front();
                        t.Conditions.push_back(std::move(condition));
                        changed = true;
                    }
                    ImGui::SameLine();
                    if (ImGui::Button("Remove Transition"))
                        removeTransition = ti;
                }
                ImGui::PopID();
            }
            if (removeTransition >= 0)
            {
                s.Transitions.erase(s.Transitions.begin() + removeTransition);
                changed = true;
            }
            if (ImGui::Button("Add Transition"))
            {
                AnimatorTransition t;
                if (!stateNames.empty())
                {
                    t.Destination = stateNames.front() == s.Name && stateNames.size() > 1
                        ? stateNames[1] : stateNames.front();
                }
                s.Transitions.push_back(std::move(t));
                changed = true;
            }
        }
    }

    if (changed)
        m_AnimatorControllerDirty = true;
    ImGui::Separator();
    if (ImGui::Button("Validate"))
    {
        std::string error;
        if (c.Validate(&error))
            Notify(ImGuiToastType_Success, 1800, "Controller is valid");
        else
            Notify(ImGuiToastType_Error, 3500, "Controller invalid: %s", error.c_str());
    }
    ImGui::SameLine();
    ImGui::TextDisabled("%zu parameter(s)  |  %zu state(s)",
                        c.Parameters.size(), c.States.size());

    ImGui::End();
    m_ShowAnimatorControllers = open;
}

void EditorUI::DrawInputActionsWindow()
{
    if (!m_ShowInputActions)
        return;

    ImGui::SetNextWindowSize(ImVec2(780.0f, 760.0f), ImGuiCond_FirstUseEver);
    bool open = m_ShowInputActions;
    if (!ImGui::Begin("Input Actions", &open, ImGuiWindowFlags_NoCollapse))
    {
        ImGui::End();
        m_ShowInputActions = open;
        return;
    }

    bool changed = false;
    char nameBuffer[129] = {};
    std::snprintf(nameBuffer, sizeof(nameBuffer), "%s", m_InputMapEditing.Name.c_str());
    if (ImGui::InputText("Map Name", nameBuffer, sizeof(nameBuffer)))
    {
        m_InputMapEditing.Name = nameBuffer;
        changed = true;
    }

    char pathBuffer[520] = {};
    std::snprintf(pathBuffer, sizeof(pathBuffer), "%s", m_InputMapPath.c_str());
    if (ImGui::InputText("Asset Path", pathBuffer, sizeof(pathBuffer)))
        m_InputMapPath = pathBuffer;
    if (ImGui::Button("Open..."))
    {
        PropertyWidgets::OpenFileBrowser("Open .bxinput", { ".bxinput" },
                                        [this](const std::string& chosen)
                                        { OpenInputMapAsset(chosen); });
    }
    ImGui::SameLine();
    if (ImGui::Button("Load"))
        OpenInputMapAsset(m_InputMapPath);
    ImGui::SameLine();
    if (ImGui::Button("Reload"))
        OpenInputMapAsset(m_InputMapPath);
    ImGui::SameLine();
    if (ImGui::Button("New"))
    {
        m_InputMapEditing = InputActionMap{};
        m_InputMapEditing.Name = "New Input Map";
        m_InputMapPath = "Config/new_input.bxinput";
        m_InputMapError.clear();
        m_InputMapDirty = true;
        m_InputMapLoaded = true;
        changed = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("Save"))
    {
        std::string error;
        if (m_InputMapPath.empty())
        {
            m_InputMapError = "Enter an asset path before saving";
        }
        else if (!InputActionMap::Validate(m_InputMapEditing, &error))
        {
            m_InputMapError = error;
        }
        else
        {
            const std::string resolved = Paths::Resolve(m_InputMapPath);
            if (!m_InputMapEditing.SaveToFile(resolved, &error))
            {
                m_InputMapError = error;
            }
            else
            {
                m_InputMapError.clear();
                m_InputMapDirty = false;
                InputActions::Get().SetMap(m_InputMapEditing, resolved);
                m_AssetBrowser.Refresh();
                Notify(ImGuiToastType_Success, 2200, "Input map saved: %s",
                       m_InputMapPath.c_str());
            }
        }
        if (!m_InputMapError.empty())
            Notify(ImGuiToastType_Error, 3500, "Input map invalid: %s",
                   m_InputMapError.c_str());
    }
    ImGui::SameLine();
    if (ImGui::Button("Apply to Runtime"))
    {
        std::string error;
        if (!InputActionMap::Validate(m_InputMapEditing, &error))
        {
            m_InputMapError = error;
            Notify(ImGuiToastType_Error, 3500, "Input map invalid: %s", error.c_str());
        }
        else
        {
            m_InputMapError.clear();
            const std::string resolved = m_InputMapPath.empty()
                                             ? std::string()
                                             : Paths::Resolve(m_InputMapPath);
            InputActions::Get().SetMap(m_InputMapEditing, resolved);
            Notify(ImGuiToastType_Info, 2000, "Input map applied to runtime");
        }
    }

    const std::string activePath = InputActions::Get().GetSourcePath();
    ImGui::TextDisabled("Active runtime map: %s",
                        activePath.empty() ? "(none)" : activePath.c_str());
    ImGui::TextDisabled("Gamepads connected: %d  |  actions: %d  |  bindings: %d",
                        Input::GetGamepadCount(),
                        static_cast<int>(m_InputMapEditing.Actions.size()),
                        [this]()
                        {
                            int count = 0;
                            for (const auto& action : m_InputMapEditing.Actions)
                                count += static_cast<int>(action.Bindings.size());
                            return count;
                        }());
    if (m_InputMapDirty)
    {
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(1.0f, 0.72f, 0.25f, 1.0f), "Unsaved changes");
    }
    if (!m_InputMapError.empty())
        ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.35f, 1.0f), "%s",
                           m_InputMapError.c_str());
    ImGui::Separator();

    auto uniqueActionName = [this](const char* base)
    {
        std::string name = base;
        int suffix = 2;
        while (m_InputMapEditing.HasAction(name))
            name = std::string(base) + std::to_string(suffix++);
        return name;
    };
    if (ImGui::Button("+ Button Action"))
    {
        InputActionDefinition action;
        action.Name = uniqueActionName("NewButton");
        action.Type = InputActionType::Button;
        action.DeadZone = 0.5f;
        InputActionBinding binding;
        binding.Source = InputBindingSource::Keyboard;
        binding.Code = GLFW_KEY_SPACE;
        action.Bindings.push_back(binding);
        m_InputMapEditing.Actions.push_back(std::move(action));
        changed = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("+ Axis Action"))
    {
        InputActionDefinition action;
        action.Name = uniqueActionName("NewAxis");
        action.Type = InputActionType::Axis;
        action.DeadZone = 0.2f;
        InputActionBinding negative;
        negative.Source = InputBindingSource::Keyboard;
        negative.Code = GLFW_KEY_A;
        negative.Scale = -1.0f;
        action.Bindings.push_back(negative);
        InputActionBinding positive;
        positive.Source = InputBindingSource::Keyboard;
        positive.Code = GLFW_KEY_D;
        positive.Scale = 1.0f;
        action.Bindings.push_back(positive);
        m_InputMapEditing.Actions.push_back(std::move(action));
        changed = true;
    }
    ImGui::TextDisabled("Actions are device-independent. Buttons use the threshold, axes use the dead zone.");

    static const char* const kSourceNames[] = {
        "Keyboard", "MouseButton", "MouseAxis", "GamepadButton", "GamepadAxis"
    };
    int removeAction = -1;
    for (int actionIndex = 0;
         actionIndex < static_cast<int>(m_InputMapEditing.Actions.size());
         ++actionIndex)
    {
        InputActionDefinition& action = m_InputMapEditing.Actions[actionIndex];
        ImGui::PushID(actionIndex);
        const std::string header =
            std::string(action.Name.empty() ? "(unnamed)" : action.Name) +
            "##input_action_" + std::to_string(actionIndex);
        if (ImGui::CollapsingHeader(header.c_str(), ImGuiTreeNodeFlags_DefaultOpen))
        {
            char actionName[80] = {};
            std::snprintf(actionName, sizeof(actionName), "%s", action.Name.c_str());
            if (ImGui::InputText("Name", actionName, sizeof(actionName)))
            {
                action.Name = actionName;
                changed = true;
            }

            int type = static_cast<int>(action.Type);
            if (ImGui::Combo("Type", &type, "Button\0Axis\0"))
            {
                action.Type = static_cast<InputActionType>(type);
                action.DeadZone = action.Type == InputActionType::Button ? 0.5f : 0.2f;
                changed = true;
            }
            if (ImGui::SliderFloat(action.Type == InputActionType::Button
                                       ? "Threshold"
                                       : "Dead Zone",
                                   &action.DeadZone, 0.0f, 0.99f, "%.2f"))
                changed = true;
            if (ImGui::IsItemHovered())
            {
                ImGui::SetTooltip(
                    action.Type == InputActionType::Button
                        ? "A binding counts as pressed when abs(value * scale) reaches this threshold."
                        : "Axis values below this magnitude become zero and the rest is rescaled.");
            }

            ImGui::TextDisabled("Bindings");
            int removeBinding = -1;
            for (int bindingIndex = 0;
                 bindingIndex < static_cast<int>(action.Bindings.size());
                 ++bindingIndex)
            {
                InputActionBinding& binding = action.Bindings[bindingIndex];
                ImGui::PushID(bindingIndex);
                ImGui::Separator();
                if (ImGui::BeginCombo("Device", InputNames::SourceName(binding.Source)))
                {
                    for (int source = 0; source < 5; ++source)
                    {
                        const bool selected =
                            static_cast<int>(binding.Source) == source;
                        if (ImGui::Selectable(kSourceNames[source], selected))
                        {
                            binding.Source = static_cast<InputBindingSource>(source);
                            binding.Code = InputNames::FirstCode(binding.Source);
                            if (!InputNames::IsKeyboardOrMouse(binding.Source))
                                binding.Modifiers = 0u;
                            if (!InputNames::IsGamepadSource(binding.Source))
                                binding.Gamepad = -1;
                            changed = true;
                        }
                        if (selected)
                            ImGui::SetItemDefaultFocus();
                    }
                    ImGui::EndCombo();
                }

                const std::string currentCode =
                    InputNames::CodeName(binding.Source, binding.Code);
                const char* codeLabel = currentCode.empty() ? "(invalid)" : currentCode.c_str();
                if (ImGui::BeginCombo("Input", codeLabel))
                {
                    for (const InputCodeOption& option :
                         InputNames::OptionsFor(binding.Source))
                    {
                        const bool selected = option.Code == binding.Code;
                        if (ImGui::Selectable(option.Name, selected))
                        {
                            binding.Code = option.Code;
                            changed = true;
                        }
                        if (selected)
                            ImGui::SetItemDefaultFocus();
                    }
                    ImGui::EndCombo();
                }

                if (InputNames::IsGamepadSource(binding.Source))
                {
                    if (ImGui::BeginCombo("Gamepad", InputNames::GamepadName(binding.Gamepad)))
                    {
                        if (ImGui::Selectable("Any", binding.Gamepad < 0))
                        {
                            binding.Gamepad = -1;
                            changed = true;
                        }
                        for (int gamepad = 0; gamepad < 16; ++gamepad)
                        {
                            const std::string label = InputNames::GamepadName(gamepad);
                            if (ImGui::Selectable(label.c_str(), binding.Gamepad == gamepad))
                            {
                                binding.Gamepad = gamepad;
                                changed = true;
                            }
                        }
                        ImGui::EndCombo();
                    }
                }

                if (ImGui::DragFloat("Scale", &binding.Scale, 0.05f, -100.0f, 100.0f, "%.2f"))
                    changed = true;
                if (ImGui::IsItemHovered())
                {
                    ImGui::SetTooltip(
                        "Multiplier: use -1 for an opposite keyboard key, or a sensitivity "
                        "for mouse/gamepad axes. Button bindings use abs(value * scale).");
                }

                if (InputNames::IsKeyboardOrMouse(binding.Source))
                {
                    bool shift = (binding.Modifiers & InputModifier_Shift) != 0u;
                    bool ctrl = (binding.Modifiers & InputModifier_Ctrl) != 0u;
                    bool alt = (binding.Modifiers & InputModifier_Alt) != 0u;
                    if (ImGui::Checkbox("Shift", &shift))
                    {
                        binding.Modifiers = shift ? (binding.Modifiers | InputModifier_Shift)
                                                   : (binding.Modifiers & ~InputModifier_Shift);
                        changed = true;
                    }
                    ImGui::SameLine();
                    if (ImGui::Checkbox("Ctrl", &ctrl))
                    {
                        binding.Modifiers = ctrl ? (binding.Modifiers | InputModifier_Ctrl)
                                                 : (binding.Modifiers & ~InputModifier_Ctrl);
                        changed = true;
                    }
                    ImGui::SameLine();
                    if (ImGui::Checkbox("Alt", &alt))
                    {
                        binding.Modifiers = alt ? (binding.Modifiers | InputModifier_Alt)
                                                : (binding.Modifiers & ~InputModifier_Alt);
                        changed = true;
                    }
                }

                if (ImGui::SmallButton("Remove Binding"))
                    removeBinding = bindingIndex;
                ImGui::PopID();
            }
            if (removeBinding >= 0)
            {
                action.Bindings.erase(action.Bindings.begin() + removeBinding);
                changed = true;
            }
            if (ImGui::Button("+ Add Binding"))
            {
                InputActionBinding binding;
                binding.Source = InputBindingSource::Keyboard;
                binding.Code = action.Type == InputActionType::Axis ? GLFW_KEY_D : GLFW_KEY_SPACE;
                action.Bindings.push_back(binding);
                changed = true;
            }

            if (InputActions::Get().HasAction(action.Name))
            {
                ImGui::SameLine();
                ImGui::TextDisabled("Live: %.2f  |  pressed %s  |  just pressed %s",
                                    InputActions::Get().GetValue(action.Name),
                                    InputActions::Get().IsPressed(action.Name) ? "yes" : "no",
                                    InputActions::Get().IsJustPressed(action.Name) ? "yes" : "no");
            }
            if (ImGui::SmallButton("Remove Action"))
                removeAction = actionIndex;
        }
        ImGui::PopID();
    }
    if (removeAction >= 0)
    {
        m_InputMapEditing.Actions.erase(m_InputMapEditing.Actions.begin() + removeAction);
        changed = true;
    }

    if (changed)
    {
        m_InputMapDirty = true;
        m_InputMapError.clear();
    }
    ImGui::Separator();
    ImGui::TextDisabled("Use Input.IsActionPressed(name), IsActionJustPressed(name), "
                        "GetActionAxis(name) in Lua. C++: InputActions::Get().");

    ImGui::End();
    m_ShowInputActions = open;
}

void EditorUI::DrawMaterialEditor()
{
    if (!MaterialLibrary::Get().IsValid(m_EditingMaterial))
    {
        m_ShowMaterialEditor = false;
        m_EditingMaterial = kInvalidMaterial;
        return;
    }

    const float dt = ImGui::GetIO().DeltaTime;
    const ImGuiID open_id = ImHashStr("mat_editor_open");


    const float anim = iam_tween_float(open_id, ImHashStr("open"),
        m_ShowMaterialEditor ? 1.0f : 0.0f,
        0.25f, iam_ease_preset(iam_ease_out_cubic),
        iam_policy_crossfade, dt);

    std::string title = "Material: " + MaterialLibrary::Get().GetName(m_EditingMaterial);
    bool open = true;

    ImGui::SetNextWindowSize(ImVec2(480, 620), ImGuiCond_FirstUseEver);


    ImVec2 display = ImGui::GetIO().DisplaySize;
    ImVec2 base_pos(display.x - 500.0f, 40.0f);
    ImVec2 pos(base_pos.x + (1.0f - anim) * 60.0f, base_pos.y);
    ImGui::SetNextWindowPos(pos, ImGuiCond_Always);

    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, anim);

    if (ImGui::Begin(title.c_str(), &open, ImGuiWindowFlags_NoSavedSettings))
    {
        MaterialGPU&  m  = MaterialLibrary::Get().GetMutable(m_EditingMaterial);
        const auto&   ed = MaterialLibrary::Get().GetEdit(m_EditingMaterial);
        const MaterialHandle h = m_EditingMaterial;

        if (ImGui::CollapsingHeader("Preview", ImGuiTreeNodeFlags_DefaultOpen))
        {
            constexpr int kPreviewSize = 176;
            const MaterialPreviewSettings preview =
                MakeMaterialPreviewSettings(m, ed);
            const std::string signature = MaterialPreviewSignature(preview);
            if (g_MaterialEditorPreview.Signature != signature ||
                g_MaterialEditorPreview.Size != kPreviewSize)
            {
                if (g_MaterialEditorPreview.Diffuse)
                    glDeleteTextures(1, &g_MaterialEditorPreview.Diffuse);
                if (g_MaterialEditorPreview.Normal)
                    glDeleteTextures(1, &g_MaterialEditorPreview.Normal);
                g_MaterialEditorPreview = {};

                std::vector<unsigned char> diffuseRgba;
                std::vector<unsigned char> normalRgba;
                RenderMaterialPreview(preview, kPreviewSize,
                                      MaterialPreviewMode::Diffuse, diffuseRgba);
                RenderMaterialPreview(preview, kPreviewSize,
                                      MaterialPreviewMode::Normal, normalRgba);
                g_MaterialEditorPreview.Diffuse =
                    UploadMaterialPreviewTexture(diffuseRgba, kPreviewSize);
                g_MaterialEditorPreview.Normal =
                    UploadMaterialPreviewTexture(normalRgba, kPreviewSize);
                g_MaterialEditorPreview.Size = kPreviewSize;
                g_MaterialEditorPreview.Signature = signature;
            }

            const ImVec2 imageSize((float)kPreviewSize, (float)kPreviewSize);
            ImGui::BeginGroup();
            ImGui::TextUnformatted("Diffuse");
            if (g_MaterialEditorPreview.Diffuse)
                ImGui::Image(
                    reinterpret_cast<ImTextureID>(
                        (intptr_t)g_MaterialEditorPreview.Diffuse),
                    imageSize, ImVec2(0, 0), ImVec2(1, 1));
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Albedo map / base colour sampled on a sphere");
            ImGui::EndGroup();

            ImGui::SameLine();
            ImGui::BeginGroup();
            ImGui::TextUnformatted(ed.NormalMapPath.empty()
                                       ? "Normal (no map)"
                                       : "Normal");
            if (g_MaterialEditorPreview.Normal)
                ImGui::Image(
                    reinterpret_cast<ImTextureID>(
                        (intptr_t)g_MaterialEditorPreview.Normal),
                    imageSize, ImVec2(0, 0), ImVec2(1, 1));
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Tangent-space normal map on a sphere");
            ImGui::EndGroup();
            ImGui::TextDisabled("Live preview: textures update when the files or settings change.");
        }

        if (ImGui::CollapsingHeader("Base", ImGuiTreeNodeFlags_DefaultOpen))
        {
                    ImGui::TextDisabled("Shader: %s",
            MaterialShaderTypeName(MaterialLibrary::Get().GetShaderType(h)));
        ImGui::Separator();
            if (ImGui::ColorEdit3("Albedo", &m.AlbedoRoughness.x))
                MaterialLibrary::Get().MarkDirty();
            if (ImGui::SliderFloat("Roughness", &m.AlbedoRoughness.w, 0.04f, 1.0f))
                MaterialLibrary::Get().MarkDirty();
            if (ImGui::SliderFloat("Metallic",  &m.MetallicAOEms.x,   0.0f, 1.0f))
                MaterialLibrary::Get().MarkDirty();
            if (ImGui::SliderFloat("AO",        &m.MetallicAOEms.y,   0.0f, 1.0f))
                MaterialLibrary::Get().MarkDirty();
            if (ImGui::SliderFloat("Emissive",  &m.MetallicAOEms.z,   0.0f, 5.0f))
                MaterialLibrary::Get().MarkDirty();
            if (ImGui::SliderFloat("Tiling",    &m.MetallicAOEms.w,   0.01f, 20.0f))
                MaterialLibrary::Get().MarkDirty();
        }

                if (ImGui::CollapsingHeader("Blending", ImGuiTreeNodeFlags_DefaultOpen))
        {
            auto& lib = MaterialLibrary::Get();

            const MaterialBlendMode cur = lib.GetBlendMode(h);
            const char* items[] = {
                MaterialBlendModeName(MaterialBlendMode::Opaque),
                MaterialBlendModeName(MaterialBlendMode::AlphaTest),
                MaterialBlendModeName(MaterialBlendMode::Transparent),
            };
            int idx = static_cast<int>(cur);
            ImGui::SetNextItemWidth(220.0f);
            if (ImGui::Combo("Blend Mode", &idx, items, 3))
            {
                lib.SetBlendMode(h, static_cast<MaterialBlendMode>(idx));
                lib.Flush();
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip(
                    "Opaque: solid, rendered in G-Buffer\n"
                    "Alpha Test: discard below cutoff (foliage, fences)\n"
                    "Transparent: alpha blended forward pass (glass, water)");

            const MaterialRenderSide curSide = lib.GetRenderSide(h);
            const char* sideItems[] = {
                MaterialRenderSideName(MaterialRenderSide::Front),
                MaterialRenderSideName(MaterialRenderSide::Back),
                MaterialRenderSideName(MaterialRenderSide::Both),
            };
            int sideIdx = static_cast<int>(curSide);
            ImGui::SetNextItemWidth(220.0f);
            if (ImGui::Combo("Render Side", &sideIdx, sideItems, 3))
            {
                lib.SetRenderSide(h, static_cast<MaterialRenderSide>(sideIdx));
                lib.Flush();
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip(
                    "Front: draw front faces only (cull back faces)\n"
                    "Back: draw back faces only (cull front faces)\n"
                    "Both: double-sided; back faces use flipped normals");

            if (cur == MaterialBlendMode::AlphaTest)
            {
                float cutoff = lib.GetAlphaCutoff(h);
                ImGui::SetNextItemWidth(220.0f);
                if (ImGui::SliderFloat("Alpha Cutoff", &cutoff, 0.0f, 1.0f))
                {
                    lib.SetAlphaCutoff(h, cutoff);
                    lib.Flush();
                }
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Pixels with alpha < cutoff are discarded");
            }

            if (cur != MaterialBlendMode::Opaque)
            {
                float mult = lib.GetAlphaMultiplier(h);
                ImGui::SetNextItemWidth(220.0f);
                if (ImGui::SliderFloat("Alpha Multiplier", &mult, 0.0f, 1.0f))
                {
                    lib.SetAlphaMultiplier(h, mult);
                    lib.Flush();
                }
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Multiplied with alpha from albedo texture");
            }
        }

        if (ImGui::CollapsingHeader("Sky reflections"))
        {
            bool skyEn = (m.SkyReflParams.x > 0.5f);
            if (ImGui::Checkbox("Enabled", &skyEn))
            {
                m.SkyReflParams.x = skyEn ? 1.0f : 0.0f;
                MaterialLibrary::Get().MarkDirty();
            }
            if (ImGui::SliderFloat("Strength", &m.SkyReflParams.y, 0.0f, 5.0f))
                MaterialLibrary::Get().MarkDirty();
        }

        if (ImGui::CollapsingHeader("Strengths"))
        {
            if (ImGui::SliderFloat("Albedo Str",    &m.StrengthB.x, 0.0f, 10.0f)) MaterialLibrary::Get().MarkDirty();
            if (ImGui::SliderFloat("Normal Str",    &m.StrengthB.y, 0.0f, 10.0f)) MaterialLibrary::Get().MarkDirty();
            if (ImGui::SliderFloat("Metallic Str",  &m.StrengthA.x, 0.0f, 10.0f)) MaterialLibrary::Get().MarkDirty();
            if (ImGui::SliderFloat("Roughness Str", &m.StrengthA.y, 0.0f, 10.0f)) MaterialLibrary::Get().MarkDirty();
            if (ImGui::SliderFloat("AO Str",        &m.StrengthA.z, 0.0f, 10.0f)) MaterialLibrary::Get().MarkDirty();
            if (ImGui::SliderFloat("Emissive Str",  &m.StrengthA.w, 0.0f, 10.0f)) MaterialLibrary::Get().MarkDirty();
        }

        if (ImGui::CollapsingHeader("Textures", ImGuiTreeNodeFlags_DefaultOpen))
        {
            auto TextureRow = [&](const char* label,
                                  const std::string& currentPath,
                                  std::function<void(const std::string&)> setter)
            {
                ImGui::PushID(label);
                ImGui::Text("%s", label);
                ImGui::SameLine(110.0f);

                std::string display = currentPath.empty()
                    ? "(none)"
                    : Paths::ToUtf8(Paths::FromUtf8(currentPath).filename());
                ImGui::TextWrapped("%s", display.c_str());
                ImGui::SameLine();

                if (ImGui::SmallButton("..."))
                {
                    PropertyWidgets::OpenFileBrowser(
                        std::string("Select ") + label,
                        { ".png", ".jpg", ".jpeg", ".tga", ".bmp", ".hdr" },
                        [setter](const std::string& path) { setter(path); });
                }
                ImGui::SameLine();
                if (ImGui::SmallButton("X") && !currentPath.empty())
                    setter("");

                ImGui::PopID();
            };

            TextureRow("Albedo", ed.AlbedoMapPath,
                [h](const std::string& p){ MaterialLibrary::Get().SetAlbedoMap(h, p); MaterialLibrary::Get().Flush(); });
            TextureRow("Normal", ed.NormalMapPath,
                [h](const std::string& p){ MaterialLibrary::Get().SetNormalMap(h, p); MaterialLibrary::Get().Flush(); });
            TextureRow("Metallic", ed.MetallicMapPath,
                [h](const std::string& p){ MaterialLibrary::Get().SetMetallicMap(h, p); MaterialLibrary::Get().Flush(); });
            TextureRow("Roughness", ed.RoughnessMapPath,
                [h](const std::string& p){ MaterialLibrary::Get().SetRoughnessMap(h, p); MaterialLibrary::Get().Flush(); });
            TextureRow("AO", ed.AOMapPath,
                [h](const std::string& p){ MaterialLibrary::Get().SetAOMap(h, p); MaterialLibrary::Get().Flush(); });
            TextureRow("Emissive", ed.EmissiveMapPath,
                [h](const std::string& p){ MaterialLibrary::Get().SetEmissiveMap(h, p); MaterialLibrary::Get().Flush(); });
        }

        ImGui::Separator();
        ImGui::TextDisabled("Handle: %u", m_EditingMaterial);
    }
    ImGui::End();
    ImGui::PopStyleVar();

    if (!open)
    {
        m_ShowMaterialEditor = false;
        m_EditingMaterial = kInvalidMaterial;
    }
}

void EditorUI::AttachNewEntityToSelection(entt::entity child)
{
    if (child == entt::null || !m_Registry.valid(child))
        return;
    const entt::entity parent = m_SelectedEntity;
    if (parent == entt::null || parent == child || !m_Registry.valid(parent))
        return;
    if (!m_Registry.any_of<Transform>(child) ||
        !m_Registry.any_of<Transform>(parent))
        return;
    if (IsProtectedEntity(child) || IsProtectedEntity(parent))
        return;
    if (IsDescendantOf(parent, child))
        return;
    if (m_Registry.any_of<CharacterControllerComponent>(child) ||
        m_Registry.any_of<ReflectionProbeComponent>(child))
    {
        Notify(ImGuiToastType_Info, 2500,
               "Created at root: this object works in world space");
        return;
    }
    m_Registry.get_or_emplace<ParentComponent>(child).Parent = parent;
    auto &tr = m_Registry.get<Transform>(child);
    tr.Position = glm::vec3(0.0f);
    if (m_Registry.any_of<PlayerCameraComponent>(child))
    {
        if (const auto *cc = m_Registry.try_get<CharacterControllerComponent>(parent))
            tr.Position.y = 0.8f * (std::max(cc->HalfHeight, 0.0f) +
                                    std::max(cc->Radius, 0.02f));
    }
    m_ForceOpenNodes.insert(parent);
    InvalidateHierarchyCache();
    BINAX_LOG_INFO("Auto-parented new entity {0} under '{1}'",
                   static_cast<uint32_t>(child), GetEntityName(parent));
}

void EditorUI::CreateEmptyEntity()
{
    auto entity = m_Registry.create();
    m_Registry.emplace<Transform>(entity);
    AttachNewEntityToSelection(entity);
    m_Registry.emplace<NameComponent>(entity,
        "Entity " + std::to_string((uint32_t)entity));
        AttachNewEntityToSelection(entity);
        SelectOnly(entity);
    BINAX_LOG_INFO("Created empty entity {0}", (uint32_t)entity);
    Notify(ImGuiToastType_Info, 2000, "Empty entity created");

    InvalidateHierarchyCache();
    RecordUndo();
}

void EditorUI::CreateCubeEntity()
{
    MeshHandle cube = MeshLibrary::Get().Find("Cube");
    if (cube == kInvalidMesh)
    {
        BINAX_LOG_ERROR("Cube mesh not registered in MeshLibrary");
        return;
    }

    int nextIndex = 1;
    auto nameView = m_Registry.view<NameComponent>();
    for (auto e : nameView)
    {
        const std::string& n = nameView.get<NameComponent>(e).Name;
        constexpr size_t kPrefixLen = 5;
        if (n.size() <= kPrefixLen)
            continue;
        if (n.compare(0, kPrefixLen, "Cube ") != 0 &&
            n.compare(0, kPrefixLen, "Cube_") != 0)
            continue;

        try
        {
            const int v = std::stoi(n.substr(kPrefixLen));
            if (v >= nextIndex) nextIndex = v + 1;
        }
        catch (...) {}
    }

    entt::entity entity = m_Registry.create();

    
    
    
    constexpr int kGridSize = 5;   
    constexpr float kStep   = 1.5f;

    const int gridIdx  = nextIndex - 1;
    const int layer    = gridIdx / (kGridSize * kGridSize);
    const float offsetX = kStep * (gridIdx % kGridSize);
    const float offsetY = kStep * layer;
    const float offsetZ = kStep * ((gridIdx / kGridSize) % kGridSize);

    m_Registry.emplace<Transform>(entity,
                                  glm::vec3(offsetX, offsetY, offsetZ),
                                  glm::quat(1.0f, 0.0f, 0.0f, 0.0f),
                                  glm::vec3(1.0f));

    m_Registry.emplace<MeshComponent>(entity, MeshComponent{ cube });
    std::string matName = "CubeMaterial_" + std::to_string(nextIndex);
    for (int suffix = 1; MaterialLibrary::Get().Find(matName) != kInvalidMaterial; ++suffix)
        matName = "CubeMaterial_" + std::to_string(nextIndex) + "_" + std::to_string(suffix);
    MaterialGPU gpu{};
    gpu.AlbedoRoughness = glm::vec4(1.0f, 0.5f, 0.2f, 0.4f);
    gpu.MetallicAOEms   = glm::vec4(0.0f, 1.0f, 0.0f, 1.0f);
    gpu.SkyReflParams   = glm::vec4(1.0f, 1.0f, 0.0f, 0.0f);
    gpu.StrengthA       = glm::vec4(1.0f);
    gpu.StrengthB       = glm::vec4(1.0f);
    MaterialHandle mat  = MaterialLibrary::Get().Add(matName, gpu);
    MaterialLibrary::Get().Flush();
    m_Registry.emplace<MaterialComponent>(entity, MaterialComponent{ mat });
    m_Registry.emplace<NameComponent>(entity, MakeUniqueName("Cube"));
    AttachNewEntityToSelection(entity);
    SelectOnly(entity);
    BINAX_LOG_INFO("Created cube entity {0} at ({1:.2f}, 0, {2:.2f})",
                   (uint32_t)entity, offsetX, offsetZ);
    Notify(ImGuiToastType_Success, 2000, "Cube created");
    InvalidateHierarchyCache();

    RecordUndo();
}

entt::entity EditorUI::DuplicateSingle(entt::entity src)
{
    const entt::entity dst = m_Registry.create();

    auto snapshot = Serialization::PropertySerializer::SerializeEntity(m_Registry, src);
    Serialization::PropertySerializer::DeserializeEntity(m_Registry, dst, snapshot);

    if (m_Registry.any_of<EditorCameraComponent>(dst))
        m_Registry.remove<EditorCameraComponent>(dst);
 
    if (m_Registry.any_of<MaterialComponent>(src))
    {
        const auto srcH = m_Registry.get<MaterialComponent>(src).MaterialId;
        m_Registry.get_or_emplace<MaterialComponent>(dst).MaterialId = srcH;
    }

    if (m_Registry.any_of<AnimatorComponent>(src))
    {
        const auto &srcA = m_Registry.get<AnimatorComponent>(src);
        auto &dstA = m_Registry.get_or_emplace<AnimatorComponent>(dst);
        dstA.SkeletonName = srcA.SkeletonName;
        dstA.Skeleton = srcA.Skeleton;
        dstA.ClipNames = srcA.ClipNames;
        dstA.Clips = srcA.Clips;
        dstA.ControllerName = srcA.ControllerName;
        dstA.Runtime = AnimatorRuntime{};
        dstA.CurrentClip = srcA.CurrentClip;
        dstA.Time = 0.0f;
    }

    if (m_Registry.any_of<CameraComponent>(dst))
        m_Registry.get<CameraComponent>(dst).Primary = false;

    if (m_Registry.any_of<NameComponent>(dst))
    {
        
        m_Registry.get<NameComponent>(dst).Name =
            MakeUniqueName(m_Registry.get<NameComponent>(dst).Name);
    }

        if (m_Registry.any_of<MeshComponent>(src))
    {
        if (!m_Registry.any_of<MeshComponent>(dst))
            m_Registry.emplace<MeshComponent>(dst);
        auto&       dstMc = m_Registry.get<MeshComponent>(dst);
        const auto& srcMc = m_Registry.get<MeshComponent>(src);
        dstMc.MeshId     = srcMc.MeshId;
        dstMc.SourcePath = srcMc.SourcePath;
    }

    return dst;
}

void EditorUI::CreateReflectionProbeEntity()
{
    auto entity = m_Registry.create();
    m_Registry.emplace<Transform>(entity,
        glm::vec3(0.0f, 3.0f, 0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f),
        glm::vec3(1.0f));
    m_Registry.emplace<EntityFlags>(entity);
    m_Registry.emplace<NameComponent>(entity, MakeUniqueName("Reflection Probe"));

    ReflectionProbeComponent rp;
    rp.ProbeIndex = ReflectionProbeLibrary::Get().Create(
        ReflectionProbeLibrary::kDefaultResolution);
    rp.NeedsBake = true;

    if (rp.ProbeIndex == 0)
    {
        Notify(ImGuiToastType_Warning, 2500,
               "Reflection probe limit reached (max %u)",
               ReflectionProbeLibrary::kMaxProbes);
        m_Registry.destroy(entity);
        return;
    }

    m_Registry.emplace<ReflectionProbeComponent>(entity, rp);

    SelectOnly(entity);
    BINAX_LOG_INFO("Created reflection probe entity {} (slot {})",
                   (uint32_t)entity, rp.ProbeIndex);
    Notify(ImGuiToastType_Success, 2000, "Reflection Probe created");
    InvalidateHierarchyCache();
    RecordUndo();
}

void EditorUI::CreateDecalEntity()
{
    auto entity = m_Registry.create();
    m_Registry.emplace<Transform>(entity,
        glm::vec3(0.0f, 1.0f, 0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f),
        glm::vec3(1.0f));
    m_Registry.emplace<EntityFlags>(entity);
    m_Registry.emplace<NameComponent>(entity, MakeUniqueName("Decal"));
    m_Registry.emplace<DecalComponent>(entity);

    SelectOnly(entity);
    BINAX_LOG_INFO("Created decal entity {}", (uint32_t)entity);
    Notify(ImGuiToastType_Success, 2500,
           "Decal created - scale the transform box to fit the surface");
    InvalidateHierarchyCache();
    RecordUndo();
}

void EditorUI::DrawReflectionProbeGizmos()
{
    if (!m_Viewport) return;

    const ImVec2 vpPos (m_ViewportScreenX, m_ViewportScreenY);
    const ImVec2 vpSize(m_ViewportScreenW, m_ViewportScreenH);
    if (vpSize.x <= 0.0f || vpSize.y <= 0.0f) return;

    const glm::mat4 viewProj = m_ProjectionMatrix * m_ViewMatrix;
    const glm::vec2 vpOrigin(vpPos.x, vpPos.y);
    const glm::vec2 vpExtent(vpSize.x, vpSize.y);

    auto worldToScreen = [&](const glm::vec3& p, ImVec2& out) -> bool
    {
        glm::vec2 screen;
        if (!EditorGizmoProjection::ProjectPoint(viewProj, p, vpOrigin,
                                                 vpExtent, 1.5f, screen))
            return false;
        out = ImVec2(screen.x, screen.y);
        return true;
    };

    ImDrawList* dl = ImGui::GetWindowDrawList();

    auto drawLine3D = [&](const glm::vec3& a, const glm::vec3& b,
                          ImU32 col, float thick)
    {
        glm::vec2 sa, sb;
        if (EditorGizmoProjection::ProjectSegment(viewProj, a, b, vpOrigin,
                                                  vpExtent, sa, sb))
            dl->AddLine(ImVec2(sa.x, sa.y), ImVec2(sb.x, sb.y), col, thick);
    };

    auto view = m_Registry.view<Transform, ReflectionProbeComponent>();
    for (auto entity : view)
    {
        if (m_Registry.any_of<EntityFlags>(entity) &&
            !m_Registry.get<EntityFlags>(entity).Enabled)
            continue;

        const bool selected = (m_SelectedEntity == entity) ||
                              (m_SelectedEntities.count(entity) > 0);

        const auto& tr = view.get<Transform>(entity);
        const auto& rp = view.get<ReflectionProbeComponent>(entity);

        const glm::vec3 c = tr.Position;
        const glm::vec3 e = rp.BoxExtents;

        
        glm::vec3 corners[8] = {
            {c.x - e.x, c.y - e.y, c.z - e.z},
            {c.x + e.x, c.y - e.y, c.z - e.z},
            {c.x + e.x, c.y + e.y, c.z - e.z},
            {c.x - e.x, c.y + e.y, c.z - e.z},
            {c.x - e.x, c.y - e.y, c.z + e.z},
            {c.x + e.x, c.y - e.y, c.z + e.z},
            {c.x + e.x, c.y + e.y, c.z + e.z},
            {c.x - e.x, c.y + e.y, c.z + e.z}
        };

        
        const int edges[12][2] = {
            {0,1},{1,2},{2,3},{3,0},
            {4,5},{5,6},{6,7},{7,4},
            {0,4},{1,5},{2,6},{3,7}
        };

        const ImU32 col = selected
            ? IM_COL32(255, 200, 80, 255)     
            : IM_COL32(255, 200, 80, 100);
        const float thick = selected ? 2.0f : 1.0f;

        for (int i = 0; i < 12; ++i)
            drawLine3D(corners[edges[i][0]], corners[edges[i][1]], col, thick);
    }
}

void EditorUI::DrawColliderGizmos()
{
    if (!m_Viewport)
        return;
    if (m_SelectedEntity == entt::null && m_SelectedEntities.empty())
        return;

    const ImVec2 vpPos(m_ViewportScreenX, m_ViewportScreenY);
    const ImVec2 vpSize(m_ViewportScreenW, m_ViewportScreenH);
    if (vpSize.x <= 0.0f || vpSize.y <= 0.0f)
        return;

    const glm::mat4 viewProj = m_ProjectionMatrix * m_ViewMatrix;
    const glm::vec2 vpOrigin(vpPos.x, vpPos.y);
    const glm::vec2 vpExtent(vpSize.x, vpSize.y);

    auto worldToScreen = [&](const glm::vec3 &p, ImVec2 &out) -> bool
    {
        glm::vec2 screen;
        if (!EditorGizmoProjection::ProjectPoint(viewProj, p, vpOrigin,
                                                 vpExtent, 1.5f, screen))
            return false;
        out = ImVec2(screen.x, screen.y);
        return true;
    };

    ImDrawList *dl = ImGui::GetWindowDrawList();

    auto drawLine3D = [&](const glm::vec3 &a, const glm::vec3 &b,
                          ImU32 col, float thick)
    {
        glm::vec2 sa, sb;
        if (EditorGizmoProjection::ProjectSegment(viewProj, a, b, vpOrigin,
                                                  vpExtent, sa, sb))
            dl->AddLine(ImVec2(sa.x, sa.y), ImVec2(sb.x, sb.y), col, thick);
    };

    auto drawArc3D = [&](const glm::vec3 &center,
                         const glm::vec3 &axisA, const glm::vec3 &axisB,
                         float t0, float t1,
                         ImU32 col, float thick, int seg)
    {
        for (int i = 1; i <= seg; ++i)
        {
            const float tPrev = t0 + (t1 - t0) * (float(i - 1) / float(seg));
            const float tCurr = t0 + (t1 - t0) * (float(i) / float(seg));
            const glm::vec3 a = center + axisA * std::cos(tPrev) + axisB * std::sin(tPrev);
            const glm::vec3 b = center + axisA * std::cos(tCurr) + axisB * std::sin(tCurr);
            glm::vec2 sa, sb;
            if (EditorGizmoProjection::ProjectSegment(viewProj, a, b, vpOrigin,
                                                      vpExtent, sa, sb))
                dl->AddLine(ImVec2(sa.x, sa.y), ImVec2(sb.x, sb.y), col, thick);
        }
    };

    const float kPi = 3.14159265358979f;
    const ImU32 kSolid = IM_COL32(90, 230, 120, 255);
    const ImU32 kTrigger = IM_COL32(90, 230, 120, 110);

    std::unordered_set<entt::entity> targets = m_SelectedEntities;
    if (m_SelectedEntity != entt::null)
        targets.insert(m_SelectedEntity);

    for (entt::entity e : targets)
    {
        if (!m_Registry.valid(e) || !m_Registry.any_of<Transform>(e))
            continue;
        if (m_Registry.any_of<EntityFlags>(e) &&
            !m_Registry.get<EntityFlags>(e).Enabled)
            continue;

        const glm::mat4 world = TransformSystem::GetWorldMatrix(m_Registry, e);

        const glm::vec3 ax(world[0]);
        const glm::vec3 ay(world[1]);
        const glm::vec3 az(world[2]);
        const float sx = glm::length(ax);
        const float sy = glm::length(ay);
        const float sz = glm::length(az);
        if (sx < 1e-6f || sy < 1e-6f || sz < 1e-6f)
            continue;
        const glm::vec3 ux = ax / sx;
        const glm::vec3 uy = ay / sy;
        const glm::vec3 uz = az / sz;

        auto toWorld = [&](const glm::vec3 &local) -> glm::vec3
        {
            return glm::vec3(world * glm::vec4(local, 1.0f));
        };

        if (const auto *box = m_Registry.try_get<BoxColliderComponent>(e))
        {
            const glm::vec3 h = box->HalfExtents;
            const glm::vec3 c = box->Offset;
            const ImU32 col = box->IsTrigger ? kTrigger : kSolid;

            glm::vec3 corners[8];
            for (int i = 0; i < 8; ++i)
            {
                const glm::vec3 local = c + glm::vec3(
                                                (i & 1) ? h.x : -h.x,
                                                (i & 2) ? h.y : -h.y,
                                                (i & 4) ? h.z : -h.z);
                corners[i] = toWorld(local);
            }

            const int edges[12][2] = {
                {0, 1}, {1, 3}, {3, 2}, {2, 0}, {4, 5}, {5, 7}, {7, 6}, {6, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
            for (int i = 0; i < 12; ++i)
                drawLine3D(corners[edges[i][0]], corners[edges[i][1]], col, 2.0f);
        }
        else if (const auto *cap = m_Registry.try_get<CapsuleColliderComponent>(e))
        {
            const ImU32 col = cap->IsTrigger ? kTrigger : kSolid;
            const float r = cap->Radius;
            const float hh = cap->HalfHeight;
            const glm::vec3 c = cap->Offset;

            const float rx = r * sx;
            const float ry = r * sy;
            const float rz = r * sz;

            const glm::vec3 top = toWorld(c + glm::vec3(0.0f, hh, 0.0f));
            const glm::vec3 bot = toWorld(c + glm::vec3(0.0f, -hh, 0.0f));

            const glm::vec3 exX = ux * rx;
            const glm::vec3 exY = uy * ry;
            const glm::vec3 exZ = uz * rz;

            drawArc3D(top, exX, exZ, 0.0f, 2.0f * kPi, col, 2.0f, 48);
            drawArc3D(bot, exX, exZ, 0.0f, 2.0f * kPi, col, 2.0f, 48);

            drawLine3D(top + exX, bot + exX, col, 2.0f);
            drawLine3D(top - exX, bot - exX, col, 2.0f);
            drawLine3D(top + exZ, bot + exZ, col, 2.0f);
            drawLine3D(top - exZ, bot - exZ, col, 2.0f);

            drawArc3D(top, exX, exY, 0.0f, kPi, col, 2.0f, 24);
            drawArc3D(top, exZ, exY, 0.0f, kPi, col, 2.0f, 24);
            drawArc3D(bot, exX, exY, kPi, 2.0f * kPi, col, 2.0f, 24);
            drawArc3D(bot, exZ, exY, kPi, 2.0f * kPi, col, 2.0f, 24);
        }
        else if (const auto *sph = m_Registry.try_get<SphereColliderComponent>(e))
        {
            const ImU32 col = sph->IsTrigger ? kTrigger : kSolid;
            const float r = sph->Radius;
            const glm::vec3 c = toWorld(sph->Offset);

            const glm::vec3 exX = ux * (r * sx);
            const glm::vec3 exY = uy * (r * sy);
            const glm::vec3 exZ = uz * (r * sz);

            drawArc3D(c, exX, exY, 0.0f, 2.0f * kPi, col, 2.0f, 48);
            drawArc3D(c, exY, exZ, 0.0f, 2.0f * kPi, col, 2.0f, 48);
            drawArc3D(c, exX, exZ, 0.0f, 2.0f * kPi, col, 2.0f, 48);
        }
        {
            std::vector<RagdollDebugCapsule> caps;
            if (RagdollSystem::GetDebugCapsules(e, caps))
            {
                for (const auto &c : caps)
                {
                    const ImU32 rc = c.Asleep
                                         ? IM_COL32(110, 150, 210, 170)
                                         : IM_COL32(255, 150, 60, 255);
                    const glm::vec3 upRef = (std::abs(c.Axis.y) < 0.99f)
                                                ? glm::vec3(0.0f, 1.0f, 0.0f)
                                                : glm::vec3(1.0f, 0.0f, 0.0f);
                    const glm::vec3 u = glm::normalize(glm::cross(c.Axis, upRef));
                    const glm::vec3 v = glm::normalize(glm::cross(c.Axis, u));
                    const glm::vec3 exU = u * c.Radius;
                    const glm::vec3 exV = v * c.Radius;
                    const glm::vec3 exA = c.Axis * c.Radius;
                    const glm::vec3 top = c.Center + c.Axis * c.HalfHeight;
                    const glm::vec3 bot = c.Center - c.Axis * c.HalfHeight;
                    drawArc3D(top, exU, exV, 0.0f, 2.0f * kPi, rc, 1.5f, 24);
                    drawArc3D(bot, exU, exV, 0.0f, 2.0f * kPi, rc, 1.5f, 24);
                    drawLine3D(top + exU, bot + exU, rc, 1.5f);
                    drawLine3D(top - exU, bot - exU, rc, 1.5f);
                    drawLine3D(top + exV, bot + exV, rc, 1.5f);
                    drawLine3D(top - exV, bot - exV, rc, 1.5f);
                    drawArc3D(top, exU, exA, 0.0f, kPi, rc, 1.0f, 16);
                    drawArc3D(top, exV, exA, 0.0f, kPi, rc, 1.0f, 16);
                    drawArc3D(bot, exU, exA, kPi, 2.0f * kPi, rc, 1.0f, 16);
                    drawArc3D(bot, exV, exA, kPi, 2.0f * kPi, rc, 1.0f, 16);
                    drawLine3D(c.Center,
                               c.Center + c.Axis * (c.HalfHeight + c.Radius),
                               IM_COL32(255, 255, 255, 90), 1.0f);
                }
            }
        }
    }
}

void EditorUI::CreateLightEntity(LightType type)
{
    const entt::entity entity = m_Registry.create();

    
    glm::vec3 pos(0.0f, 3.0f, 0.0f);
    glm::quat rot(1.0f, 0.0f, 0.0f, 0.0f);

    if (type == LightType::Directional)
    {
        
        pos = glm::vec3(0.0f, 10.0f, 0.0f);
        rot = glm::angleAxis(glm::radians(-50.0f), glm::vec3(1.0f, 0.0f, 0.0f)) *
              glm::angleAxis(glm::radians( 30.0f), glm::vec3(0.0f, 1.0f, 0.0f));
    }
    else if (type == LightType::Spot)
    {
        
        pos = glm::vec3(0.0f, 5.0f, 0.0f);
        rot = glm::angleAxis(glm::radians(-90.0f), glm::vec3(1.0f, 0.0f, 0.0f));
    }
    else
    {
        
        pos = glm::vec3(0.0f, 3.0f, 0.0f);
    }

    m_Registry.emplace<Transform>(entity, pos, rot, glm::vec3(1.0f));

    LightComponent lc;
    lc.Type        = type;
    lc.Color       = glm::vec3(1.0f, 0.95f, 0.9f);
    lc.Intensity   = (type == LightType::Directional) ? 3.0f : 2.0f;
    lc.Range       = (type == LightType::Point) ? 12.0f : 25.0f;
    lc.InnerCutoff = 0.92f;
    lc.OuterCutoff = 0.80f;
    m_Registry.emplace<LightComponent>(entity, lc);
    {
        LensFlareComponent flare;
        flare.Intensity = (type == LightType::Directional) ? 0.55f : 0.3f;
        flare.GhostIntensity = (type == LightType::Directional) ? 0.55f : 0.35f;
        m_Registry.emplace<LensFlareComponent>(entity, flare);
    }
    if (type == LightType::Spot)
        m_Registry.emplace<VolumetricLightShaftComponent>(entity);

    m_Registry.emplace<EntityFlags>(entity);

    const std::string baseName =
        (type == LightType::Directional) ? "Directional Light"
      : (type == LightType::Spot)        ? "Spot Light"
                                         : "Point Light";
    m_Registry.emplace<NameComponent>(entity, MakeUniqueName(baseName));

    AttachNewEntityToSelection(entity);
    SelectOnly(entity);

    BINAX_LOG_INFO("Created {} entity {}", baseName, (uint32_t)entity);
    Notify(ImGuiToastType_Success, 2000, "%s created", baseName.c_str());
    InvalidateHierarchyCache();

    RecordUndo();
}

void EditorUI::CreateAudioSourceEntity()
{
    const entt::entity entity = m_Registry.create();
    m_Registry.emplace<Transform>(entity,
                                  glm::vec3(0.0f, 1.0f, 0.0f),
                                  glm::quat(1.0f, 0.0f, 0.0f, 0.0f),
                                  glm::vec3(1.0f));
    m_Registry.emplace<EntityFlags>(entity);
    m_Registry.emplace<AudioSourceComponent>(entity);
    m_Registry.emplace<NameComponent>(entity, MakeUniqueName("Audio Source"));
    AttachNewEntityToSelection(entity);
    SelectOnly(entity);
    BINAX_LOG_INFO("Created Audio Source entity {}", (uint32_t)entity);
    Notify(ImGuiToastType_Success, 2000, "Audio Source created");
    InvalidateHierarchyCache();
    RecordUndo();
}
void EditorUI::CreatePlayerCameraEntity()
{
    const entt::entity entity = m_Registry.create();
    m_Registry.emplace<Transform>(entity,
                                  glm::vec3(0.0f, 1.7f, 3.0f),
                                  glm::quat(1.0f, 0.0f, 0.0f, 0.0f),
                                  glm::vec3(1.0f));
    m_Registry.emplace<EntityFlags>(entity);
    CameraComponent cc;
    cc.FOV = 70.0f;
    cc.NearPlane = 0.05f;
    cc.FarPlane = 300.0f;
    cc.Primary = false;
    cc.TAAEnabled = false;
    cc.FXAAEnabled = true;
    m_Registry.emplace<CameraComponent>(entity, cc);
    m_Registry.emplace<PlayerCameraComponent>(entity);
    m_Registry.emplace<NameComponent>(entity, MakeUniqueName("Player Camera"));
    AttachNewEntityToSelection(entity);
    SelectOnly(entity);
    BINAX_LOG_INFO("Created Player Camera entity {}", (uint32_t)entity);
    Notify(ImGuiToastType_Success, 2500, "Player Camera created - press F6");
    InvalidateHierarchyCache();
    RecordUndo();
}
void EditorUI::CreatePlayerEntity()
{
    const entt::entity entity = m_Registry.create();
    CharacterControllerComponent cc;
    const float startY = cc.HalfHeight + cc.Radius + 0.05f;
    m_Registry.emplace<Transform>(entity,
                                  glm::vec3(0.0f, startY, 0.0f),
                                  glm::quat(1.0f, 0.0f, 0.0f, 0.0f),
                                  glm::vec3(1.0f));
    m_Registry.emplace<EntityFlags>(entity);
    CapsuleColliderComponent cap;
    cap.Radius = cc.Radius;
    cap.HalfHeight = cc.HalfHeight;
    cap.IsTrigger = false;
    cap.Friction = 0.0f;
    m_Registry.emplace<CapsuleColliderComponent>(entity, cap);
    RigidbodyComponent rb;
    rb.Motion = RigidbodyMotionType::Kinematic;
    rb.UseGravity = false;
    rb.LockRotationX = true;
    rb.LockRotationY = true;
    rb.LockRotationZ = true;
    m_Registry.emplace<RigidbodyComponent>(entity, rb);
    m_Registry.emplace<CharacterControllerComponent>(entity, cc);
    m_Registry.emplace<NameComponent>(entity, MakeUniqueName("Player"));
    AttachNewEntityToSelection(entity);
    SelectOnly(entity);
    BINAX_LOG_INFO("Created Player entity {} (capsule h={:.2f}, kinematic body)",
                   (uint32_t)entity, 2.0f * (cc.HalfHeight + cc.Radius));
    Notify(ImGuiToastType_Success, 2500,
           "Player created - parent your Player Camera under it");
    InvalidateHierarchyCache();
    RecordUndo();
}
void EditorUI::CreateScriptEntity()
{
    const entt::entity entity = m_Registry.create();
    m_Registry.emplace<Transform>(entity,
                                  glm::vec3(0.0f, 0.0f, 0.0f),
                                  glm::quat(1.0f, 0.0f, 0.0f, 0.0f),
                                  glm::vec3(1.0f));
    m_Registry.emplace<EntityFlags>(entity);
    m_Registry.emplace<ScriptComponent>(entity);
    m_Registry.emplace<NameComponent>(entity, MakeUniqueName("Script"));
    AttachNewEntityToSelection(entity);
    SelectOnly(entity);
    BINAX_LOG_INFO("Created Script entity {}", (uint32_t)entity);
    Notify(ImGuiToastType_Success, 2000, "Script entity created");
    InvalidateHierarchyCache();
    RecordUndo();
}
void EditorUI::DrawAudioGizmos()
{
    if (!m_ShowAudioGizmos)
        return;
    if (!m_Viewport)
        return;
    const ImVec2 vpPos(m_ViewportScreenX, m_ViewportScreenY);
    const ImVec2 vpSize(m_ViewportScreenW, m_ViewportScreenH);
    if (vpSize.x <= 0.0f || vpSize.y <= 0.0f)
        return;
    const glm::mat4 viewProj = m_ProjectionMatrix * m_ViewMatrix;
    const glm::vec2 vpOrigin(vpPos.x, vpPos.y);
    const glm::vec2 vpExtent(vpSize.x, vpSize.y);
    auto worldToScreen = [&](const glm::vec3 &p, ImVec2 &out) -> bool
    {
        glm::vec2 screen;
        if (!EditorGizmoProjection::ProjectPoint(viewProj, p, vpOrigin,
                                                 vpExtent, 1.5f, screen))
            return false;
        out = ImVec2(screen.x, screen.y);
        return true;
    };
    ImDrawList *dl = ImGui::GetWindowDrawList();
    auto drawPolyline = [&](const std::vector<glm::vec3> &pts,
                            ImU32 color, float thick)
    {
        for (size_t i = 1; i < pts.size(); ++i)
        {
            glm::vec2 a, b;
            if (EditorGizmoProjection::ProjectSegment(
                    viewProj, pts[i - 1], pts[i], vpOrigin, vpExtent, a, b))
                dl->AddLine(ImVec2(a.x, a.y), ImVec2(b.x, b.y), color, thick);
        }
    };
    auto drawCircle3D = [&](const glm::vec3 &c, float r,
                            const glm::vec3 &a1, const glm::vec3 &a2,
                            ImU32 color, float thick, int seg = 48)
    {
        std::vector<glm::vec3> pts;
        pts.reserve(seg + 1);
        for (int i = 0; i <= seg; ++i)
        {
            const float t = 2.0f * 3.14159265f * float(i) / float(seg);
            pts.push_back(c + r * (std::cos(t) * a1 + std::sin(t) * a2));
        }
        drawPolyline(pts, color, thick);
    };
    auto view = m_Registry.view<Transform, AudioSourceComponent>();
    for (auto entity : view)
    {
        if (m_Registry.any_of<EntityFlags>(entity) &&
            !m_Registry.get<EntityFlags>(entity).Enabled)
            continue;
        const bool selected = (m_SelectedEntity == entity) ||
                              (m_SelectedEntities.count(entity) > 0);
        if (!selected)
            continue;
        const auto &ac = view.get<AudioSourceComponent>(entity);
        const glm::mat4 world = TransformSystem::GetWorldMatrix(m_Registry, entity);
        const glm::vec3 worldPos(world[3]);
        const ImU32 iconCol = IM_COL32(120, 220, 255, 255);
        ImVec2 iconPos;
        const bool iconVisible = worldToScreen(worldPos, iconPos);
        if (ac.Spatial == AudioSpatialMode::Mode3D)
        {
            const float maxD = glm::max(ac.MaxDistance, 0.05f);
            const float minD = glm::clamp(ac.MinDistance, 0.01f, maxD);
            const ImU32 maxCol = IM_COL32(120, 220, 255, 100);
            const ImU32 minCol = IM_COL32(120, 220, 255, 210);
            drawCircle3D(worldPos, maxD, {1, 0, 0}, {0, 1, 0}, maxCol, 1.0f);
            drawCircle3D(worldPos, maxD, {0, 1, 0}, {0, 0, 1}, maxCol, 1.0f);
            drawCircle3D(worldPos, maxD, {1, 0, 0}, {0, 0, 1}, maxCol, 1.0f);
            drawCircle3D(worldPos, minD, {1, 0, 0}, {0, 1, 0}, minCol, 1.5f);
            drawCircle3D(worldPos, minD, {0, 1, 0}, {0, 0, 1}, minCol, 1.5f);
            drawCircle3D(worldPos, minD, {1, 0, 0}, {0, 0, 1}, minCol, 1.5f);
        }
        else if (iconVisible)
        {
            dl->AddCircle(iconPos, 10.0f, IM_COL32(120, 220, 255, 160), 24, 1.5f);
        }
        if (iconVisible)
        {
            dl->AddLine(ImVec2(iconPos.x - 6.0f, iconPos.y),
                        ImVec2(iconPos.x + 6.0f, iconPos.y), iconCol, 1.5f);
            dl->AddLine(ImVec2(iconPos.x, iconPos.y - 6.0f),
                        ImVec2(iconPos.x, iconPos.y + 6.0f), iconCol, 1.5f);
        }
    }
}

void EditorUI::CreateAudioReverbZoneEntity()
{
    const entt::entity entity = m_Registry.create();
    m_Registry.emplace<Transform>(entity,
                                  glm::vec3(0.0f, 2.0f, 0.0f),
                                  glm::quat(1.0f, 0.0f, 0.0f, 0.0f),
                                  glm::vec3(1.0f));
    m_Registry.emplace<EntityFlags>(entity);
    m_Registry.emplace<AudioReverbZoneComponent>(entity);
    m_Registry.emplace<NameComponent>(entity, MakeUniqueName("Audio Reverb Zone"));
    AttachNewEntityToSelection(entity);
    SelectOnly(entity);
    BINAX_LOG_INFO("Created Audio Reverb Zone entity {}", (uint32_t)entity);
    Notify(ImGuiToastType_Success, 2000, "Audio Reverb Zone created");
    InvalidateHierarchyCache();
    RecordUndo();
}
void EditorUI::DrawAudioReverbZoneUI(AudioReverbZoneComponent &zc)
{
    auto &lib = AudioReverbLibrary::Get();
    ImGui::Separator();
    ImGui::TextUnformatted("Preset Asset");
    const std::string currentFile = zc.PresetPath.empty()
                                        ? std::string()
                                        : Paths::ToUtf8(Paths::FromUtf8(zc.PresetPath).filename());
    std::string preview = currentFile.empty() ? "None (Empty)" : currentFile;
    for (const auto &e : lib.GetAll())
    {
        if (!currentFile.empty() && e.FileName == currentFile)
        {
            preview = e.Settings.Name + "  (" + e.FileName + ")";
            break;
        }
    }
    ImGui::SetNextItemWidth(260.0f);
    if (ImGui::BeginCombo("##ReverbPresetAsset", preview.c_str()))
    {
        if (ImGui::Selectable("None (Empty)", zc.PresetPath.empty()))
        {
            zc.PresetPath.clear();
            m_InspectorPendingRec = true;
        }
        for (const auto &e : lib.GetAll())
        {
            const bool sel = (!currentFile.empty() && e.FileName == currentFile);
            const std::string label = e.Settings.Name + "  (" + e.FileName + ")";
            if (ImGui::Selectable(label.c_str(), sel))
            {
                zc.PresetPath = e.Path;
                zc.LoadPreset();
                m_InspectorPendingRec = true;
            }
            if (sel)
                ImGui::SetItemDefaultFocus();
        }
        if (lib.GetCount() == 0)
            ImGui::TextDisabled("No audioreverbzone_*.bxcfg found");
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("...##ReverbBrowse"))
    {
        entt::registry *reg = &m_Registry;
        const entt::entity target = m_SelectedEntity;
        PropertyWidgets::OpenFileBrowser("Select Reverb Preset", {".bxcfg"},
                                         [reg, target](const std::string &chosen)
                                         {
                                             if (!reg->valid(target) ||
                                                 !reg->any_of<AudioReverbZoneComponent>(target))
                                                 return;
                                             auto &c = reg->get<AudioReverbZoneComponent>(target);
                                             c.PresetPath = chosen;
                                             c.LoadPreset();
                                             PropertyWidgets::MarkExternalChange();
                                         });
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Browse for audioreverbzone_*.bxcfg");
    ImGui::SetNextItemWidth(260.0f);
    if (ImGui::BeginCombo("##ReverbBuiltin", "Apply Built-in Preset..."))
    {
        for (int i = 0; i < kAudioReverbPresetCount; ++i)
        {
            const auto preset = static_cast<AudioReverbPreset>(i);
            if (ImGui::Selectable(AudioReverbPresetName(preset)))
            {
                zc.ApplyBuiltin(preset);
                m_InspectorPendingRec = true;
            }
        }
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Fill sliders from a built-in preset (Off / Room / Corridor / Hall / Cave / SewerPipe / Bunker / Underwater)");
    if (ImGui::Button("Load Preset", ImVec2(120, 0)))
    {
        if (zc.LoadPreset())
        {
            Notify(ImGuiToastType_Success, 2000,
                   "Loaded preset '%s'", zc.PresetName.c_str());
            m_InspectorPendingRec = true;
        }
        else
        {
            Notify(ImGuiToastType_Warning, 2500,
                   "Preset not loaded - pick an existing .bxcfg");
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Save Preset", ImVec2(120, 0)))
    {
        if (zc.SavePreset())
        {
            Notify(ImGuiToastType_Success, 2500,
                   "Saved audioreverbzone_%s.bxcfg", zc.PresetName.c_str());
            m_InspectorPendingRec = true;
        }
        else
        {
            Notify(ImGuiToastType_Error, 2500, "Failed to save reverb preset");
        }
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Write current sliders to Assets/Audio/audioreverbzone_<Preset Name>.bxcfg");
    ImGui::TextDisabled("Box %.1f x %.1f x %.1f m | fade %.1f m | priority %d | wet %.2f",
                        zc.BoxSize.x, zc.BoxSize.y, zc.BoxSize.z,
                        zc.FadeDistance, zc.Priority, zc.WetMix);
    if (!zc.Enabled)
        ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.3f, 1.0f), "Zone disabled");
}
void EditorUI::DrawAudioSourceReverbUI(AudioSourceComponent &ac)
{
    auto &lib = AudioReverbLibrary::Get();
    if (ac.ReverbMode == AudioReverbMode::OverrideZone)
    {
        const std::string currentFile = ac.ReverbZonePath.empty()
                                            ? std::string()
                                            : Paths::ToUtf8(Paths::FromUtf8(ac.ReverbZonePath).filename());
        std::string preview = currentFile.empty() ? "None (Empty)" : currentFile;
        for (const auto &e : lib.GetAll())
        {
            if (!currentFile.empty() && e.FileName == currentFile)
            {
                preview = e.Settings.Name + "  (" + e.FileName + ")";
                break;
            }
        }
        ImGui::SetNextItemWidth(260.0f);
        if (ImGui::BeginCombo("##SourceReverbPreset", preview.c_str()))
        {
            if (ImGui::Selectable("None (Empty)", ac.ReverbZonePath.empty()))
            {
                ac.ReverbZonePath.clear();
                m_InspectorPendingRec = true;
            }
            for (const auto &e : lib.GetAll())
            {
                const bool sel = (!currentFile.empty() && e.FileName == currentFile);
                const std::string label = e.Settings.Name + "  (" + e.FileName + ")";
                if (ImGui::Selectable(label.c_str(), sel))
                {
                    ac.ReverbZonePath = e.Path;
                    m_InspectorPendingRec = true;
                }
                if (sel)
                    ImGui::SetItemDefaultFocus();
            }
            if (lib.GetCount() == 0)
                ImGui::TextDisabled("No audioreverbzone_*.bxcfg found");
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("...##SourceReverbBrowse"))
        {
            entt::registry *reg = &m_Registry;
            const entt::entity target = m_SelectedEntity;
            PropertyWidgets::OpenFileBrowser("Select Reverb Preset", {".bxcfg"},
                                             [reg, target](const std::string &chosen)
                                             {
                                                 if (!reg->valid(target) ||
                                                     !reg->any_of<AudioSourceComponent>(target))
                                                     return;
                                                 reg->get<AudioSourceComponent>(target).ReverbZonePath = chosen;
                                                 PropertyWidgets::MarkExternalChange();
                                             });
        }
    }
    else if (ac.ReverbMode == AudioReverbMode::IgnoreZones)
    {
        ImGui::TextDisabled("Dry signal - zones ignored (UI / music)");
    }
    else
    {
        ImGui::TextDisabled("Zone picked automatically by source position");
    }
    const glm::vec3 srcPos = glm::vec3(
        TransformSystem::GetWorldMatrix(m_Registry, m_SelectedEntity)[3]);
    const glm::vec3 listenerPos = glm::vec3(glm::inverse(m_ViewMatrix)[3]);
    const AudioReverbResult rv = AudioReverbZoneSolver::Solve(
        m_Registry, ac, srcPos, listenerPos);
    ImGui::Text("Reverb: %s",
                rv.Weight > 0.0f ? rv.Settings.Name.c_str() : "dry");
    ImGui::SameLine();
    ImGui::TextDisabled("(wet %.0f%%)", rv.EffectiveWet() * 100.0f);
    if (rv.Zone != entt::null)
        ImGui::TextDisabled("Zone: %s  [priority %d]",
                            GetEntityName(rv.Zone).c_str(),
                            m_Registry.get<AudioReverbZoneComponent>(rv.Zone).Priority);
    else if (rv.FromOverride)
        ImGui::TextDisabled("Zone: override preset");
    else
        ImGui::TextDisabled("Zone: none");
}
void EditorUI::DrawReverbZoneGizmos()
{
    if (!m_ShowReverbZones)
        return;
    if (!m_Viewport)
        return;
    const ImVec2 vpPos(m_ViewportScreenX, m_ViewportScreenY);
    const ImVec2 vpSize(m_ViewportScreenW, m_ViewportScreenH);
    if (vpSize.x <= 0.0f || vpSize.y <= 0.0f)
        return;
    const glm::mat4 viewProj = m_ProjectionMatrix * m_ViewMatrix;
    const glm::vec2 vpOrigin(vpPos.x, vpPos.y);
    const glm::vec2 vpExtent(vpSize.x, vpSize.y);
    auto worldToScreen = [&](const glm::vec3 &p, ImVec2 &out) -> bool
    {
        glm::vec2 screen;
        if (!EditorGizmoProjection::ProjectPoint(viewProj, p, vpOrigin,
                                                 vpExtent, 1.5f, screen))
            return false;
        out = ImVec2(screen.x, screen.y);
        return true;
    };
    ImDrawList *dl = ImGui::GetWindowDrawList();
    auto drawLine3D = [&](const glm::vec3 &a, const glm::vec3 &b,
                          ImU32 col, float thick)
    {
        glm::vec2 sa, sb;
        if (EditorGizmoProjection::ProjectSegment(viewProj, a, b, vpOrigin,
                                                  vpExtent, sa, sb))
            dl->AddLine(ImVec2(sa.x, sa.y), ImVec2(sb.x, sb.y), col, thick);
    };
    static const int kEdges[12][2] = {
        {0, 1}, {1, 3}, {3, 2}, {2, 0}, {4, 5}, {5, 7}, {7, 6}, {6, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
    auto drawBox = [&](const glm::mat4 &world, const glm::vec3 &half,
                       ImU32 col, float thick)
    {
        glm::vec3 corners[8];
        for (int i = 0; i < 8; ++i)
        {
            const glm::vec3 local(
                (i & 1) ? half.x : -half.x,
                (i & 2) ? half.y : -half.y,
                (i & 4) ? half.z : -half.z);
            corners[i] = glm::vec3(world * glm::vec4(local, 1.0f));
        }
        for (int i = 0; i < 12; ++i)
            drawLine3D(corners[kEdges[i][0]], corners[kEdges[i][1]], col, thick);
    };
    auto view = m_Registry.view<Transform, AudioReverbZoneComponent>();
    for (auto entity : view)
    {
        const auto &zc = view.get<AudioReverbZoneComponent>(entity);
        const bool entityEnabled = !m_Registry.any_of<EntityFlags>(entity) ||
                                   m_Registry.get<EntityFlags>(entity).Enabled;
        const bool selected = (m_SelectedEntity == entity) ||
                              (m_SelectedEntities.count(entity) > 0);
        if (!selected && (!zc.Enabled || !entityEnabled))
            continue;
        const glm::mat4 world = TransformSystem::GetWorldMatrix(m_Registry, entity);
        const glm::vec3 innerHalf = glm::max(zc.BoxSize, glm::vec3(0.0f)) * 0.5f;
        const float fade = glm::max(zc.FadeDistance, 0.0f);
        const glm::vec3 outerHalf = innerHalf + glm::vec3(fade);
        const bool active = zc.Enabled && entityEnabled;
        ImU32 innerCol;
        ImU32 outerCol;
        float innerThick;
        if (selected)
        {
            innerCol = active ? IM_COL32(70, 200, 255, 255)
                              : IM_COL32(120, 130, 140, 200);
            outerCol = IM_COL32(70, 200, 255, 110);
            innerThick = 2.0f;
        }
        else
        {
            innerCol = IM_COL32(70, 200, 255, 70);
            outerCol = IM_COL32(70, 200, 255, 35);
            innerThick = 1.0f;
        }
        drawBox(world, innerHalf, innerCol, innerThick);
        if (fade > 1e-4f)
            drawBox(world, outerHalf, outerCol, 1.0f);
        if (selected)
        {
            ImVec2 iconPos;
            if (worldToScreen(glm::vec3(world[3]), iconPos))
            {
                const ImU32 iconCol = IM_COL32(70, 200, 255, 255);
                dl->AddLine(ImVec2(iconPos.x - 6.0f, iconPos.y),
                            ImVec2(iconPos.x + 6.0f, iconPos.y), iconCol, 1.5f);
                dl->AddLine(ImVec2(iconPos.x, iconPos.y - 6.0f),
                            ImVec2(iconPos.x, iconPos.y + 6.0f), iconCol, 1.5f);
                dl->AddCircle(iconPos, 9.0f, IM_COL32(70, 200, 255, 140), 20, 1.0f);
            }
        }
    }
}

void EditorUI::ImportMeshFromFile(const std::string& path)
{
    ImportedModel model;
    if (!MeshImporter::LoadFromFile(path, model))
    {
        Notify(ImGuiToastType_Error, 3500,
               "Failed to import '%s'",
               std::filesystem::path(path).filename().string().c_str());
        return;
    }
    if (model.Meshes.empty() && !model.Animations.empty())
    {
        if (m_SelectedEntity != entt::null && m_Registry.valid(m_SelectedEntity) &&
            m_Registry.any_of<AnimatorComponent>(m_SelectedEntity))
        {
            const int added = AddClipsToAnimator(m_SelectedEntity, model, path);
            if (added > 0)
            {
                Notify(ImGuiToastType_Success, 2500,
                       "Imported %d animation clip(s)", added);
                RecordUndo();
            }
            else
            {
                Notify(ImGuiToastType_Warning, 2500, "No clips imported");
            }
        }
        else
        {
            Notify(ImGuiToastType_Warning, 3500,
                   "Animation-only file: select a character with Animator first");
        }
        return;
    }

    
    m_PendingImport            = {};   
    m_PendingImport.Active     = true;
    m_PendingImport.Path       = path;
    m_PendingImport.Model      = std::move(model);
    m_PendingImport.OpenPopupRequested = true;
}

int EditorUI::AddClipsToAnimator(entt::entity target, ImportedModel &model,
                                 const std::string &sourcePath)
{
    if (target == entt::null || !m_Registry.valid(target) ||
        !m_Registry.any_of<AnimatorComponent>(target))
        return 0;
    auto &ac = m_Registry.get<AnimatorComponent>(target);
    auto &lib = AnimationLibrary::Get();
    const std::string stem =
        std::filesystem::path(sourcePath).stem().string();
    int added = 0;
    for (auto &clip : model.Animations)
    {
        std::string base = clip.Name.empty() ? stem : clip.Name;
        if (base == "mixamo.com" || base == "Take 001")
            base = stem;
        std::string name = base;
        for (int suffix = 1; lib.Find(name) != kInvalidAnimation; ++suffix)
            name = base + "_" + std::to_string(suffix);
        clip.Name = name;
        clip.Rebuild();
        if (SkeletonLibrary::Get().IsValid(ac.Skeleton))
        {
            const auto &skel = SkeletonLibrary::Get().Get(ac.Skeleton);
            size_t matched = 0;
            for (const auto &ch : clip.Channels)
                if (skel.NodeByName.count(ch.NodeName) != 0)
                    ++matched;
            if (matched == 0)
                BINAX_LOG_WARN("Animation '{}': 0/{} channels match skeleton '{}' "
                               "(rig node names differ — clip will not deform the mesh)",
                               name, clip.Channels.size(), ac.SkeletonName);
            else
                BINAX_LOG_INFO("Animation '{}': {}/{} channels match skeleton '{}'",
                               name, matched, clip.Channels.size(), ac.SkeletonName);
        }
        const AnimationHandle h = lib.Add(name, clip);
        lib.Save(h, Paths::Resolve(
                        std::string(AssetFiles::kAnimationsDir) + "/" +
                        SanitizeFileName(name) + AssetFiles::kAnimationExt));
        ac.ClipNames.push_back(name);
        ac.Clips.push_back(h);
        ++added;
        BINAX_LOG_INFO("Animation clip '{}' added to entity {} ({:.2f}s)",
                       name, (uint32_t)target, clip.Duration);
    }
    if (ac.CurrentClip < 0)
        ac.CurrentClip = 0;
    return added;
}

void EditorUI::ImportAnimationFromFile(const std::string &path)
{
    const entt::entity target = m_SelectedEntity;
    if (target == entt::null || !m_Registry.valid(target) ||
        !m_Registry.any_of<AnimatorComponent>(target))
    {
        Notify(ImGuiToastType_Warning, 3000,
               "Select an entity with Animator component");
        return;
    }
    ImportedModel model;
    if (!MeshImporter::LoadFromFile(path, model))
    {
        Notify(ImGuiToastType_Error, 3500, "Failed to open '%s'",
               std::filesystem::path(path).filename().string().c_str());
        return;
    }
    if (model.Animations.empty())
    {
        Notify(ImGuiToastType_Warning, 3000, "No animations in file");
        return;
    }
    const int added = AddClipsToAnimator(target, model, path);
    if (added > 0)
    {
        auto &ac = m_Registry.get<AnimatorComponent>(target);
        if ((int)ac.ClipNames.size() == added)
        {
            ac.CurrentClip = 0;
            ac.Time = 0.0f;
            ac.Playing = true;
        }
        Notify(ImGuiToastType_Success, 2500,
               "Imported %d animation clip(s)", added);
        InvalidateHierarchyCache();
        RecordUndo();
    }
}

void EditorUI::DrawImportDialog()
{
    if (!m_PendingImport.Active)
        return;

    if (m_PendingImport.OpenPopupRequested)
    {
        ImGui::OpenPopup("Import Model##dialog");
        m_PendingImport.OpenPopupRequested = false;
    }

    ImGui::SetNextWindowSize(ImVec2(460, 0), ImGuiCond_Appearing);
    if (!ImGui::BeginPopupModal("Import Model##dialog", nullptr,
                                ImGuiWindowFlags_AlwaysAutoResize |
                                ImGuiWindowFlags_NoSavedSettings))
    {
        
        if (!ImGui::IsPopupOpen("Import Model##dialog"))
            m_PendingImport.Active = false;
        return;
    }

    const ImportedModel& m = m_PendingImport.Model;
    const std::string fileName =
        std::filesystem::path(m_PendingImport.Path).filename().string();

    ImGui::Text("File:      %s", fileName.c_str());
    ImGui::Text("Meshes:    %zu", m.Meshes.size());
    ImGui::Text("Materials: %zu", m.Materials.size());
    if (m.HasSkeleton)
        ImGui::Text("Skeleton:  %zu bones", m.Skeleton.Bones.size());
    if (!m.Animations.empty())
        ImGui::Text("Clips:     %zu", m.Animations.size());
    ImGui::Separator();

    ImGui::Text("Bounds (local units):");
    ImGui::Text("  size = %.3f x %.3f x %.3f",
                m.BoundsSize.x, m.BoundsSize.y, m.BoundsSize.z);
    ImGui::Text("  max dimension = %.4f", m.MaxDimension);

    if (m.MaxDimension > 100.0f)
        ImGui::TextColored(ImVec4(1.0f, 0.7f, 0.3f, 1.0f),
                           "Model is very large — probably exported in cm/mm.");
    else if (m.MaxDimension < 0.01f)
        ImGui::TextColored(ImVec4(1.0f, 0.7f, 0.3f, 1.0f),
                           "Model is very small — probably in meters, exported in mm.");

    ImGui::Separator();

    
    ImGui::TextUnformatted("Scale:");
    if (ImGui::RadioButton("Auto-fit to scene", m_PendingImport.ScaleMode == ImportScaleMode::AutoFit))
        m_PendingImport.ScaleMode = ImportScaleMode::AutoFit;
    if (m_PendingImport.ScaleMode == ImportScaleMode::AutoFit)
    {
        ImGui::Indent();
        ImGui::SetNextItemWidth(220.0f);
        ImGui::SliderFloat("##TargetSize", &m_PendingImport.TargetSize,
                           0.1f, 20.0f, "Target = %.2f units");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Максимальный габарит модели станет равен этому значению");
        ImGui::Unindent();
    }

    if (ImGui::RadioButton("Original scale", m_PendingImport.ScaleMode == ImportScaleMode::Original))
        m_PendingImport.ScaleMode = ImportScaleMode::Original;

    if (ImGui::RadioButton("Custom multiplier", m_PendingImport.ScaleMode == ImportScaleMode::Custom))
        m_PendingImport.ScaleMode = ImportScaleMode::Custom;
    if (m_PendingImport.ScaleMode == ImportScaleMode::Custom)
    {
        ImGui::Indent();
        ImGui::SetNextItemWidth(220.0f);
        ImGui::DragFloat("##CustomScale", &m_PendingImport.CustomScale,
                         0.01f, 0.0001f, 1000.0f, "x%.4f");
        ImGui::Unindent();
    }

    ImGui::BeginDisabled(m_PendingImport.Model.HasSkeleton);
    ImGui::Checkbox("Place on floor (recenter)", &m_PendingImport.Recenter);
    ImGui::EndDisabled();
    if (m_PendingImport.Model.HasSkeleton &&
        ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("Skinned model: recenter would break the bind pose");
    
    ImGui::Separator();
    ImGui::TextUnformatted("UV / Normal fix-ups (if model looks wrong):");

    ImGui::Checkbox("Flip V  (текстура вверх ногами)", &m_PendingImport.FlipUV_V);
    ImGui::SameLine();
    ImGui::TextDisabled("(V = 1 - V)");

    ImGui::Checkbox("Flip U  (текстура зеркальная)",  &m_PendingImport.FlipUV_U);
    ImGui::SameLine();
    ImGui::TextDisabled("(U = 1 - U)");

    ImGui::Checkbox("Flip normals  (модель «наизнанку»)", &m_PendingImport.FlipNormals);
    ImGui::SameLine();
    ImGui::TextDisabled("(N = -N)");

    
    float previewScale = 1.0f;
    switch (m_PendingImport.ScaleMode)
    {
    case ImportScaleMode::AutoFit:
        previewScale = (m.MaxDimension > 1e-6f)
            ? (m_PendingImport.TargetSize / m.MaxDimension) : 1.0f;
        break;
    case ImportScaleMode::Original: previewScale = 1.0f; break;
    case ImportScaleMode::Custom:   previewScale = m_PendingImport.CustomScale; break;
    }
    if (!std::isfinite(previewScale) || std::abs(previewScale) < 1e-6f)
        previewScale = 1.0f;

    ImGui::Separator();
    ImGui::TextDisabled("Result size: %.2f x %.2f x %.2f",
                        m.BoundsSize.x * previewScale,
                        m.BoundsSize.y * previewScale,
                        m.BoundsSize.z * previewScale);

    ImGui::Separator();

    if (ImGui::Button("Import", ImVec2(140, 0)))
    {
        ExecutePendingImport();
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(140, 0)))
    {
        m_PendingImport = {};
        ImGui::CloseCurrentPopup();
    }

    ImGui::EndPopup();
}

void EditorUI::ExecutePendingImport()
{
    ImportedModel& model = m_PendingImport.Model;
    if (model.Meshes.empty())
    {
        m_PendingImport = {};
        return;
    }

    
    float scale = 1.0f;
    switch (m_PendingImport.ScaleMode)
    {
    case ImportScaleMode::AutoFit:
        scale = (model.MaxDimension > 1e-6f)
            ? (m_PendingImport.TargetSize / model.MaxDimension) : 1.0f;
        break;
    case ImportScaleMode::Original: scale = 1.0f; break;
    case ImportScaleMode::Custom:   scale = m_PendingImport.CustomScale; break;
    }
    if (!std::isfinite(scale) || std::abs(scale) < 1e-6f)
        scale = 1.0f;

    
    if (m_PendingImport.FlipUV_U ||
        m_PendingImport.FlipUV_V ||
        m_PendingImport.FlipNormals)
    {
        const bool fU = m_PendingImport.FlipUV_U;
        const bool fV = m_PendingImport.FlipUV_V;
        const bool fN = m_PendingImport.FlipNormals;

        for (auto& im : model.Meshes)
            for (auto& v : im.Data.Vertices)
            {
                if (fU) v.UV.x   = 1.0f - v.UV.x;
                if (fV) v.UV.y   = 1.0f - v.UV.y;
                if (fN) v.Normal = -v.Normal;
            }
    }

    
    
    
    
    
    if (m_PendingImport.Recenter && !model.HasSkeleton)
    {
        const glm::vec3 anchor(
            model.BoundsCenter.x,
            model.BoundsMin.y,
            model.BoundsCenter.z);
        const glm::vec3 offset = -anchor;

        for (auto& im : model.Meshes)
            for (auto& v : im.Data.Vertices)
                v.Position += offset;

        
        model.BoundsMin    += offset;
        model.BoundsMax    += offset;
        model.BoundsCenter += offset;
    }

    
    glm::vec3 spawnPos(0.0f);
    if (m_PendingImport.HasDropPosition)
    {
        spawnPos = m_PendingImport.DropPosition;
    }
    else
    {
        float baseX = 0.0f;
        auto view = m_Registry.view<Transform>();
        float maxX = 0.0f;
        bool  hasAny = false;
        for (auto e : view)
        {
            const glm::vec3& p = view.get<Transform>(e).Position;
            if (!hasAny || p.x > maxX) { maxX = p.x; hasAny = true; }
        }
        baseX = hasAny ? (maxX + 3.0f) : 0.0f;
        spawnPos = glm::vec3(baseX, 0.0f, 0.0f);
    }

    
    const std::filesystem::path modelDir =
        std::filesystem::path(m_PendingImport.Path).parent_path();

    auto resolveTexPath = [&](const std::string& p) -> std::string
    {
        if (p.empty()) return {};
        std::filesystem::path tp = Paths::FromUtf8(p);
        if (tp.is_absolute()) return Paths::ToUtf8(tp);
        return Paths::ToUtf8(modelDir / tp);
    };

    
    std::vector<MaterialHandle> matHandles;
    matHandles.reserve(model.Materials.size());

    for (size_t i = 0; i < model.Materials.size(); ++i)
    {
        const ImportedMaterial& im = model.Materials[i];

        MaterialGPU gpu{};
        gpu.AlbedoRoughness = glm::vec4(im.Albedo[0], im.Albedo[1], im.Albedo[2],
                                        im.Roughness);
        gpu.MetallicAOEms   = glm::vec4(im.Metallic, 1.0f, im.Emissive, 1.0f);
        gpu.SkyReflParams   = glm::vec4(1.0f, 1.0f, 0.0f, 0.0f);
        gpu.StrengthA       = glm::vec4(1.0f);
        gpu.StrengthB       = glm::vec4(1.0f);

        const std::string baseName = im.Name.empty()
            ? (model.Name + "_Mat" + std::to_string(i))
            : im.Name;
        std::string matName = baseName;
        for (int suffix = 1;
             MaterialLibrary::Get().Find(matName) != kInvalidMaterial;
             ++suffix)
            matName = baseName + "_" + std::to_string(suffix);

        MaterialHandle h = MaterialLibrary::Get().Add(matName, gpu);

        const std::string albedo = resolveTexPath(im.AlbedoPath);
        if (!albedo.empty())    MaterialLibrary::Get().SetAlbedoMap(h, albedo);
        const std::string normal = resolveTexPath(im.NormalPath);
        if (!normal.empty())    MaterialLibrary::Get().SetNormalMap(h, normal);
        const std::string metal  = resolveTexPath(im.MetallicPath);
        if (!metal.empty())     MaterialLibrary::Get().SetMetallicMap(h, metal);
        const std::string rough  = resolveTexPath(im.RoughnessPath);
        if (!rough.empty())     MaterialLibrary::Get().SetRoughnessMap(h, rough);
        const std::string ao     = resolveTexPath(im.AOPath);
        if (!ao.empty())        MaterialLibrary::Get().SetAOMap(h, ao);
        const std::string emi    = resolveTexPath(im.EmissivePath);
        if (!emi.empty())       MaterialLibrary::Get().SetEmissiveMap(h, emi);

        matHandles.push_back(h);
    }
    MaterialLibrary::Get().Flush();

    
    std::vector<MeshHandle> meshHandles;
    std::vector<std::string> meshSourcePaths;
    meshHandles.reserve(model.Meshes.size());
    meshSourcePaths.reserve(model.Meshes.size());

    SkeletonHandle skelH = kInvalidSkeleton;
    std::string skeletonName;
    if (model.HasSkeleton && !model.Skeleton.Bones.empty())
    {
        skeletonName = model.Name.empty() ? std::string("Skeleton") : model.Name;
        for (int suffix = 1;
             SkeletonLibrary::Get().Find(skeletonName) != kInvalidSkeleton;
             ++suffix)
            skeletonName = model.Name + "_" + std::to_string(suffix);
        model.Skeleton.Name = skeletonName;
        model.Skeleton.Rebuild();
        skelH = SkeletonLibrary::Get().Add(skeletonName, model.Skeleton);
        SkeletonLibrary::Get().Save(skelH, Paths::Resolve(
                                               std::string(AssetFiles::kSkeletonsDir) + "/" +
                                               SanitizeFileName(skeletonName) + AssetFiles::kSkeletonExt));
        BINAX_LOG_INFO("Import: skeleton '{}' ({} bones, {} nodes)",
                       skeletonName, model.Skeleton.Bones.size(), model.Skeleton.Nodes.size());
    }

    for (size_t i = 0; i < model.Meshes.size(); ++i)
    {
        const ImportedMesh &im = model.Meshes[i];
        if (im.Data.Vertices.empty() || im.Data.Indices.empty())
        {
            meshHandles.push_back(kInvalidMesh);
            meshSourcePaths.push_back({});
            continue;
        }
        const std::string baseName = model.Name + "_" + im.Name;
        std::string meshName = baseName;
        for (int suffix = 1;
             MeshLibrary::Get().Find(meshName) != kInvalidMesh;
             ++suffix)
            meshName = baseName + "_" + std::to_string(suffix);

        MeshSkinData skin;
        if (im.HasSkin && skelH != kInvalidSkeleton)
        {
            skin.HasSkin = true;
            skin.SkeletonName = skeletonName;
            skin.Skeleton = skelH;
            skin.BoneRemap = im.BoneRemap;
        }

        const MeshHandle h = MeshLibrary::Get().Add(meshName,
                                                    im.Data.Vertices, im.Data.Indices, skin);
        meshHandles.push_back(h);

        const std::string relPath =
            std::string(AssetFiles::kImportedCacheDir) + "/" +
                SanitizeFileName(meshName) + ".bxmesh";
        if (!MeshCache::Save(Paths::Resolve(relPath),
                             im.Data.Vertices, im.Data.Indices,
                             skin.HasSkin ? &skin : nullptr))
        {
            BINAX_LOG_WARN("Import '{}': mesh cache not written for '{}'",
                           m_PendingImport.Path, meshName);
            meshSourcePaths.push_back({});
        }
        else
        {
            meshSourcePaths.push_back(relPath);
        }
    }
    MeshLibrary::Get().Flush();

    MaterialHandle fallbackMat = MaterialLibrary::Get().GetOrCreateDefault();
    const bool skinned = (skelH != kInvalidSkeleton);
    entt::entity animatorRoot = entt::null;
    if (skinned)
    {
        animatorRoot = m_Registry.create();
        m_Registry.emplace<Transform>(animatorRoot,
                                      spawnPos,
                                      glm::quat(1.0f, 0.0f, 0.0f, 0.0f),
                                      glm::vec3(scale));
        m_Registry.emplace<EntityFlags>(animatorRoot);
        m_Registry.emplace<NameComponent>(animatorRoot, MakeUniqueName(model.Name));
        AnimatorComponent ac;
        ac.SkeletonName = skeletonName;
        ac.Skeleton = skelH;
        m_Registry.emplace<AnimatorComponent>(animatorRoot, std::move(ac));
        const int clips = AddClipsToAnimator(animatorRoot, model, m_PendingImport.Path);
        auto &acRef = m_Registry.get<AnimatorComponent>(animatorRoot);
        acRef.CurrentClip = 0;
        acRef.Time = 0.0f;
        acRef.Playing = clips > 0;
    }

    uint32_t created = 0;
    entt::entity firstEntity = animatorRoot;
    for (size_t i = 0; i < meshHandles.size(); ++i)
    {
        const MeshHandle mh = meshHandles[i];
        if (mh == kInvalidMesh)
            continue;
        MaterialHandle mat = fallbackMat;
        const uint32_t matIdx = model.Meshes[i].MaterialIndex;
        if (matIdx < matHandles.size() && matHandles[matIdx] != kInvalidMaterial)
            mat = matHandles[matIdx];
        const entt::entity entity = m_Registry.create();
        if (skinned)
        {
            m_Registry.emplace<Transform>(entity,
                                          glm::vec3(0.0f),
                                          glm::quat(1.0f, 0.0f, 0.0f, 0.0f),
                                          glm::vec3(1.0f));
            m_Registry.emplace<ParentComponent>(entity, ParentComponent{animatorRoot});
        }
        else
        {
            m_Registry.emplace<Transform>(entity,
                                          spawnPos,
                                          glm::quat(1.0f, 0.0f, 0.0f, 0.0f),
                                          glm::vec3(scale));
        }
        MeshComponent mc;
        mc.MeshId = mh;
        mc.SourcePath = meshSourcePaths[i];
        m_Registry.emplace<MeshComponent>(entity, mc);
        m_Registry.emplace<MaterialComponent>(entity, MaterialComponent{mat});
        const std::string baseName = model.Name + "_" + model.Meshes[i].Name;
        m_Registry.emplace<NameComponent>(entity, MakeUniqueName(baseName));
        if (firstEntity == entt::null)
            firstEntity = entity;
        ++created;
    }

    if (firstEntity == entt::null)
    {
        BINAX_LOG_WARN("Import '{}': no valid meshes", m_PendingImport.Path);
        Notify(ImGuiToastType_Warning, 3000, "No valid meshes in '%s'", model.Name.c_str());
        if (animatorRoot != entt::null && m_Registry.valid(animatorRoot))
            m_Registry.destroy(animatorRoot);
        m_PendingImport = {};
        return;
    }

    BINAX_LOG_INFO("Imported '{}' — {} meshes (scale {:.3f}x), {} materials, skeleton: {}",
                   m_PendingImport.Path, created, scale, matHandles.size(),
                   skinned ? skeletonName : std::string("none"));
    Notify(ImGuiToastType_Success, 3000, "Imported '%s' (%u meshes%s)",
           model.Name.c_str(), created, skinned ? ", skinned" : "");
    SelectOnly(firstEntity);
    FocusOnSelection();
    InvalidateHierarchyCache();
    RecordUndo();
    m_PendingImport = {};
    m_AssetBrowser.Refresh();
}

void EditorUI::DuplicateEntity(entt::entity entity)
{
    if (IsProtectedEntity(entity))
    {
        BINAX_LOG_WARN("Cannot duplicate system entity");
        return;
    }

    if (!m_Registry.valid(entity) || !m_Registry.any_of<Transform>(entity))
    {
        BINAX_LOG_WARN("Invalid entity to duplicate");
        return;
    }

    const std::vector<entt::entity> subtree = CollectSubtree(entity);

    std::unordered_map<entt::entity, entt::entity> remap;
    remap.reserve(subtree.size());

    for (auto src : subtree)
    {
        if (!m_Registry.valid(src))
            continue;
        remap[src] = DuplicateSingle(src);
    }

    for (auto src : subtree)
    {
        const auto dstIt = remap.find(src);
        if (dstIt == remap.end())
            continue;

        const entt::entity dst = dstIt->second;
        const auto* pc = m_Registry.try_get<ParentComponent>(src);
        if (!pc || pc->Parent == entt::null)
        {
            m_Registry.remove<ParentComponent>(dst);
            continue;
        }

        const auto parentIt = remap.find(pc->Parent);
        const entt::entity newParent =
            (parentIt != remap.end()) ? parentIt->second : pc->Parent;

        m_Registry.get_or_emplace<ParentComponent>(dst).Parent = newParent;
    }

    const auto rootIt = remap.find(entity);
    if (rootIt != remap.end())
    {
        if (m_Registry.any_of<Transform>(rootIt->second))
            m_Registry.get<Transform>(rootIt->second).Position += glm::vec3(1.5f, 0.0f, 0.0f);

        
        
        SelectOnly(rootIt->second);
    }

    BINAX_LOG_INFO("Duplicated '{0}' with {1} entities",
                   GetEntityName(entity), remap.size());
    Notify(ImGuiToastType_Success, 2000, "Duplicated '%s'", GetEntityName(entity).c_str());
    InvalidateHierarchyCache();

    RecordUndo();
}

std::vector<entt::entity> EditorUI::CollectSubtree(entt::entity root) const
{
    std::vector<entt::entity> out;
    if (!m_Registry.valid(root))
        return out;

    
    
    
    std::unordered_map<entt::entity, std::vector<entt::entity>> children;
    children.reserve(64);

    auto view = m_Registry.view<ParentComponent>();
    for (auto e : view)
    {
        const auto parent = view.get<ParentComponent>(e).Parent;
        if (parent == entt::null || parent == e || !m_Registry.valid(parent))
            continue;
        children[parent].push_back(e);
    }

    out.push_back(root);
    std::unordered_set<entt::entity> seen{ root };

    for (size_t i = 0; i < out.size(); ++i)
    {
        const auto it = children.find(out[i]);
        if (it == children.end())
            continue;

        for (auto child : it->second)
        {
            if (seen.insert(child).second)
                out.push_back(child);
        }
    }

    return out;
}





void EditorUI::ApplyModernDarkStyle()
{
    ImGuiStyle& s = ImGui::GetStyle();
    ImVec4* c = s.Colors;


    s.WindowRounding    = 8.0f;
    s.ChildRounding     = 6.0f;
    s.FrameRounding     = 5.0f;
    s.PopupRounding     = 8.0f;
    s.ScrollbarRounding = 8.0f;
    s.GrabRounding      = 5.0f;
    s.TabRounding       = 5.0f;

    s.WindowBorderSize  = 0.0f;
    s.FrameBorderSize   = 0.0f;
    s.PopupBorderSize   = 1.0f;
    s.WindowPadding     = ImVec2(10, 8);
    s.FramePadding      = ImVec2(10, 5);
    s.ItemSpacing       = ImVec2(10, 7);
    s.ItemInnerSpacing  = ImVec2(8, 5);
    s.ScrollbarSize     = 14.0f;
    s.GrabMinSize       = 12.0f;
    s.WindowTitleAlign  = ImVec2(0.0f, 0.5f);


    const ImVec4 bg0    (0.055f, 0.065f, 0.085f, 1.0f);
    const ImVec4 bg1    (0.085f, 0.095f, 0.120f, 1.0f);
    const ImVec4 bg2    (0.125f, 0.140f, 0.175f, 1.0f);
    const ImVec4 bg3    (0.170f, 0.195f, 0.240f, 1.0f);
    const ImVec4 acc    (0.920f, 0.930f, 0.950f, 1.0f);
    const ImVec4 accDim (0.680f, 0.700f, 0.740f, 1.0f);
    const ImVec4 txt    (0.860f, 0.880f, 0.920f, 1.0f);
    const ImVec4 txtDim (0.520f, 0.545f, 0.600f, 1.0f);
    const ImVec4 bdr    (0.160f, 0.180f, 0.220f, 1.0f);

    c[ImGuiCol_Text]                 = txt;
    c[ImGuiCol_TextDisabled]         = txtDim;
    c[ImGuiCol_WindowBg]             = bg0;
    c[ImGuiCol_ChildBg]              = bg0;
    c[ImGuiCol_PopupBg]              = ImVec4(0.075f, 0.085f, 0.105f, 0.98f);
    c[ImGuiCol_Border]               = bdr;
    c[ImGuiCol_BorderShadow]         = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_FrameBg]              = bg1;
    c[ImGuiCol_FrameBgHovered]       = bg2;
    c[ImGuiCol_FrameBgActive]        = bg3;
    c[ImGuiCol_TitleBg]              = bg0;
    c[ImGuiCol_TitleBgActive]        = bg0;
    c[ImGuiCol_TitleBgCollapsed]     = bg0;
    c[ImGuiCol_MenuBarBg]            = bg0;
    c[ImGuiCol_ScrollbarBg]          = bg0;
    c[ImGuiCol_ScrollbarGrab]        = bg2;
    c[ImGuiCol_ScrollbarGrabHovered] = bg3;
    c[ImGuiCol_ScrollbarGrabActive]  = acc;
    c[ImGuiCol_CheckMark]            = acc;
    c[ImGuiCol_SliderGrab]           = accDim;
    c[ImGuiCol_SliderGrabActive]     = acc;
    c[ImGuiCol_Button]               = bg1;
    c[ImGuiCol_ButtonHovered]        = bg2;
    c[ImGuiCol_ButtonActive]         = acc;
    c[ImGuiCol_Header]               = bg1;
    c[ImGuiCol_HeaderHovered]        = bg2;
    c[ImGuiCol_HeaderActive]         = bg3;
    c[ImGuiCol_Separator]            = bdr;
    c[ImGuiCol_SeparatorHovered]     = acc;
    c[ImGuiCol_SeparatorActive]      = acc;
    c[ImGuiCol_ResizeGrip]           = ImVec4(acc.x, acc.y, acc.z, 0.20f);
    c[ImGuiCol_ResizeGripHovered]    = ImVec4(acc.x, acc.y, acc.z, 0.45f);
    c[ImGuiCol_ResizeGripActive]     = ImVec4(acc.x, acc.y, acc.z, 0.80f);
    c[ImGuiCol_Tab]                  = bg0;
    c[ImGuiCol_TabHovered]           = bg2;
    c[ImGuiCol_TabActive]            = bg1;
    c[ImGuiCol_TabUnfocused]         = bg0;
    c[ImGuiCol_TabUnfocusedActive]   = bg1;
    c[ImGuiCol_PlotLines]            = acc;
    c[ImGuiCol_PlotHistogram]        = acc;
    c[ImGuiCol_TextSelectedBg]       = ImVec4(acc.x, acc.y, acc.z, 0.35f);
    c[ImGuiCol_NavHighlight]         = acc;
    c[ImGuiCol_DragDropTarget]       = ImVec4(acc.x, acc.y, acc.z, 0.9f);
}

void EditorUI::LoadEditorFont()
{
    ImGuiIO& io = ImGui::GetIO();

    const float       fontSize = 16.0f;
    const std::string fontPath = Paths::Resolve("resources/fonts/EditorFont.ttf");

    bool textFontLoaded = false;

    if (std::FILE* file = OpenFileUtf8(fontPath))
    {
        std::fseek(file, 0, SEEK_END);
        const long sz = std::ftell(file);
        std::fseek(file, 0, SEEK_SET);

        if (sz > 0)
        {
            char* buf = static_cast<char*>(std::malloc(static_cast<size_t>(sz)));
            if (buf)
            {
                const size_t readBytes =
                    std::fread(buf, 1, static_cast<size_t>(sz), file);

                if (readBytes == static_cast<size_t>(sz))
                {
                    
                    
                    
                    ImFontConfig cfg;
                    cfg.FontDataOwnedByAtlas = true;   
                    cfg.SizePixels           = fontSize;

                    ImFont* font = io.Fonts->AddFontFromMemoryTTF(
                        buf, static_cast<int>(sz), fontSize, &cfg);

                    if (font)
                    {
                        io.FontDefault = font;
                        textFontLoaded = true;
                        BINAX_LOG_INFO("[Editor] Loaded text font: {}", fontPath);
                    }
                    else
                    {
                        
                        std::free(buf);
                        BINAX_LOG_WARN("[Editor] Failed to parse font '{}'", fontPath);
                    }
                }
                else
                {
                    
                    
                    std::free(buf);
                    BINAX_LOG_WARN("[Editor] Short read while loading font '{}'", fontPath);
                }
            }
        }
        std::fclose(file);
    }
    else
    {
        BINAX_LOG_INFO("[Editor] Font not found at '{}', using default", fontPath);
    }

    if (!textFontLoaded)
        io.Fonts->AddFontDefault();

    ImGui::MergeIconsWithLatestFont(fontSize);
    BINAX_LOG_INFO("[Editor] Font Awesome 5 icons merged");
}

bool EditorUI::IsGizmoUsing() const   { return ImGuizmo::IsUsing(); }
bool EditorUI::IsGizmoHovered() const { return ImGuizmo::IsOver(); }

void EditorUI::AddPanelDrawer(std::function<void()> cb)
{
    m_ExtraPanelDrawers.push_back(std::move(cb));
}

bool EditorUI::AnimatedButton(const char* label, const ImVec2& size, bool primary)
{
    const float dt = ImGui::GetIO().DeltaTime;
    const ImGuiID id = ImHashStr(label);

    ImGui::InvisibleButton(label, size);
    const bool hovered = ImGui::IsItemHovered();
    const bool active  = ImGui::IsItemActive();
    const bool clicked = ImGui::IsItemClicked();

    const auto ez = iam_ease_preset(iam_ease_out_cubic);


    const float target_scale = active ? 0.96f : (hovered ? 1.04f : 1.0f);
    const float scale = iam_tween_float(id, ImHashStr("scl"),
        target_scale, 0.15f, iam_ease_preset(iam_ease_out_back),
        iam_policy_crossfade, dt);

    const ImVec4 base = primary ? ImVec4(0.92f, 0.93f, 0.95f, 1.0f)
                                : ImVec4(0.085f, 0.095f, 0.12f, 1.0f);
    const ImVec4 hover_c = primary ? ImVec4(1.00f, 1.00f, 1.00f, 1.0f)
                                   : ImVec4(0.13f, 0.15f, 0.19f, 1.0f);
    const ImVec4 press_c = primary ? ImVec4(0.72f, 0.74f, 0.78f, 1.0f)
                                   : ImVec4(0.18f, 0.20f, 0.25f, 1.0f);
    const ImVec4 target_col = active ? press_c : (hovered ? hover_c : base);
    const ImVec4 col = iam_tween_color(id, ImHashStr("bg"),
        target_col, 0.20f, ez, iam_policy_crossfade, iam_col_oklab, dt);

    const ImVec2 pos  = ImGui::GetItemRectMin();
    const ImVec2 ctr  = ImVec2(pos.x + size.x * 0.5f, pos.y + size.y * 0.5f);
    const ImVec2 half = ImVec2(size.x * 0.5f * scale, size.y * 0.5f * scale);

    ImDrawList* dl = ImGui::GetWindowDrawList();


    if (hovered)
    {
        dl->AddRectFilled(
            ImVec2(ctr.x - half.x + 2, ctr.y - half.y + 3),
            ImVec2(ctr.x + half.x + 2, ctr.y + half.y + 3),
            IM_COL32(0, 0, 0, 50), 5.0f);
    }


    dl->AddRectFilled(
        ImVec2(ctr.x - half.x, ctr.y - half.y),
        ImVec2(ctr.x + half.x, ctr.y + half.y),
        ImGui::ColorConvertFloat4ToU32(col), 5.0f);


    const ImVec2 ts = ImGui::CalcTextSize(label);
    const ImU32 text_col = primary ? IM_COL32(20, 22, 28, 255)
                                   : IM_COL32(220, 225, 235, 255);
    dl->AddText(ImVec2(ctr.x - ts.x * 0.5f, ctr.y - ts.y * 0.5f),
                text_col, label);

    return clicked;
}

bool EditorUI::AnimatedIconButton(const char* icon, const char* tooltip,
                                  bool active_state, uint32_t iconTexture)
{
    const float dt = ImGui::GetIO().DeltaTime;
    const ImGuiID id = ImHashStr(icon);
    const ImVec2 size(32.0f, 28.0f);

    ImGui::InvisibleButton(icon, size);
    const bool hovered = ImGui::IsItemHovered();
    const bool active  = ImGui::IsItemActive();
    const bool clicked = ImGui::IsItemClicked();

    if (hovered && tooltip && *tooltip)
        ImGui::SetTooltip("%s", tooltip);

    const auto ez = iam_ease_preset(iam_ease_out_cubic);


    const float target_scale = active ? 0.9f : (hovered ? 1.12f : 1.0f);
    const float scale = iam_tween_float(id, ImHashStr("scl"),
        target_scale, 0.15f, iam_ease_preset(iam_ease_out_back),
        iam_policy_crossfade, dt);

    const ImVec4 base = active_state ? ImVec4(0.92f, 0.93f, 0.95f, 1.0f)
                                     : ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
    const ImVec4 hover_c = active_state ? ImVec4(1.00f, 1.00f, 1.00f, 1.0f)
                                        : ImVec4(0.13f, 0.15f, 0.19f, 1.0f);
    const ImVec4 col = iam_tween_color(id, ImHashStr("bg"),
        hovered ? hover_c : base, 0.15f, ez, iam_policy_crossfade, iam_col_oklab, dt);

    const ImVec2 p = ImGui::GetItemRectMin();
    const ImVec2 c(p.x + size.x * 0.5f, p.y + size.y * 0.5f);
    const float  r = size.y * 0.5f * scale;

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(ImVec2(c.x - r, c.y - r), ImVec2(c.x + r, c.y + r),
                      ImGui::ColorConvertFloat4ToU32(col), 4.0f);

    if (iconTexture != 0)
    {
        const float iconHalf = size.y * 0.38f * scale;
        dl->AddImage(reinterpret_cast<ImTextureID>((intptr_t)iconTexture),
                     ImVec2(c.x - iconHalf, c.y - iconHalf),
                     ImVec2(c.x + iconHalf, c.y + iconHalf),
                     ImVec2(0, 0), ImVec2(1, 1),
                     active_state ? IM_COL32(20, 22, 28, 255)
                                  : IM_COL32(230, 235, 245, 255));
    }
    else
    {
        const ImVec2 ts = ImGui::CalcTextSize(icon);
        dl->AddText(ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f),
                    active_state ? IM_COL32(20, 22, 28, 255) : IM_COL32(220, 225, 235, 255), icon);
    }

    return clicked;
}

void EditorUI::ViewportFocusGlow()
{
    if (!m_ViewportHovered)
        return;


    const float pulse = 1.0f + 0.6f *
        (0.5f + 0.5f * ImSin((float)ImGui::GetTime() * 2.5f));

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetItemRectMin();
    const ImVec2 s = ImGui::GetItemRectSize();

    dl->AddRect(p, ImVec2(p.x + s.x, p.y + s.y),
                IM_COL32(235, 237, 242, (int)(60.0f * pulse)),
                4.0f, 0, 2.0f);

    dl->AddRect(p, ImVec2(p.x + s.x, p.y + s.y),
                IM_COL32(235, 237, 242, 30),
                4.0f, 0, 1.0f);
}

void EditorUI::DrawAnimatedHeader(const char* label, bool* open)
{
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8, 6));
    ImGui::CollapsingHeader(label, open);
    ImGui::PopStyleVar();
}





std::string EditorUI::CaptureScene() const
{
    return SceneSerializer::SerializeToString(
        const_cast<entt::registry&>(m_Registry));
}

EditorUI::UndoSnapshot EditorUI::CaptureSnapshot() const
{
    UndoSnapshot snapshot;
    snapshot.SceneData = CaptureScene();
    if (m_SelectedEntity != entt::null && m_Registry.valid(m_SelectedEntity))
        snapshot.SelectedName = GetEntityName(m_SelectedEntity);
    snapshot.SelectionNames.reserve(m_SelectedEntities.size());
    for (auto e : m_SelectedEntities)
    {
        if (m_Registry.valid(e))
            snapshot.SelectionNames.push_back(GetEntityName(e));
    }
    return snapshot;
}
void EditorUI::ResetUndo()
{
    m_UndoStates.clear();
    m_UndoStates.push_back(CaptureSnapshot());
    m_UndoCursor = 0;
    m_HasUnsavedChanges = false;
}
void EditorUI::RecordUndo()
{
    if (m_UndoSuppress || m_EditGestureActive)
        return;
    m_HasUnsavedChanges = true;
    UndoSnapshot snapshot = CaptureSnapshot();
    if (m_UndoCursor >= 0 && m_UndoCursor < (int)m_UndoStates.size())
    {
        if (m_UndoStates[m_UndoCursor].SceneData == snapshot.SceneData)
        {
            m_UndoStates[m_UndoCursor] = std::move(snapshot);
            return;
        }
    }
    if (m_UndoCursor >= 0 && m_UndoCursor + 1 < (int)m_UndoStates.size())
        m_UndoStates.erase(m_UndoStates.begin() + m_UndoCursor + 1,
                           m_UndoStates.end());
    m_UndoStates.push_back(std::move(snapshot));
    m_UndoCursor = (int)m_UndoStates.size() - 1;
    constexpr size_t kMaxUndoStates = 30;
    if (m_UndoStates.size() > kMaxUndoStates)
    {
        m_UndoStates.erase(m_UndoStates.begin());
        --m_UndoCursor;
    }
}

void EditorUI::RestoreSelectionFromNames(const std::string &primary,
                                         const std::vector<std::string> &names)
{
    m_SelectedEntities.clear();
    m_SelectedEntity = entt::null;
    if (names.empty() && primary.empty())
        return;
    auto view = m_Registry.view<NameComponent>();
    for (const std::string &name : names)
    {
        if (name.empty())
            continue;
        for (auto e : view)
        {
            if (view.get<NameComponent>(e).Name != name)
                continue;
            if (m_Registry.valid(e))
                m_SelectedEntities.insert(e);
            break;
        }
    }
    if (!primary.empty())
    {
        for (auto e : view)
        {
            if (view.get<NameComponent>(e).Name == primary && m_Registry.valid(e))
            {
                m_SelectedEntity = e;
                m_SelectedEntities.insert(e);
                break;
            }
        }
    }
    if (m_SelectedEntity == entt::null && !m_SelectedEntities.empty())
        m_SelectedEntity = *m_SelectedEntities.begin();
}
void EditorUI::RestoreScene(const UndoSnapshot &snapshot)
{
    m_UndoSuppress = true;
    ScriptSystem::Reset(m_Registry);
    m_ScriptLastPath.clear();
    m_SelectedEntity = entt::null;
    m_SelectedEntities.clear();
    m_ForceOpenNodes.clear();
    m_PendingDelete = entt::null;
    m_PendingDuplicate = entt::null;
    m_GizmoWasUsing = false;
    m_InspectorPendingRec = false;
    m_EditGestureActive = false;
    if (!SceneSerializer::DeserializeFromString(m_Registry, snapshot.SceneData))
    {
        BINAX_LOG_ERROR("Undo/Redo: failed to restore scene state");
    }

    {
        auto v = m_Registry.view<SkyboxComponent>();
        if (v.begin() == v.end())
        {
            auto e = m_Registry.create();
            m_Registry.emplace<NameComponent>(e, "Skybox");
            m_Registry.emplace<SkyboxComponent>(e);
        }
    }
    {
        auto v = m_Registry.view<PostProcessComponent>();
        if (v.begin() == v.end())
        {
            auto e = m_Registry.create();
            m_Registry.emplace<NameComponent>(e, "PostProcessingCfg");
            m_Registry.emplace<Transform>(e);
            m_Registry.emplace<PostProcessComponent>(e);
            m_Registry.emplace<SystemEntityTag>(e);
        }
    }

    if (!MaterialLibrary::Get().IsValid(m_EditingMaterial))
    {
        m_EditingMaterial = kInvalidMaterial;
        m_ShowMaterialEditor = false;
    }
    RebuildReflectionProbeLibrary();
    RestoreSelectionFromNames(snapshot.SelectedName, snapshot.SelectionNames);
    MarkCameraTeleported();
    InvalidateHierarchyCache();
    m_UndoSuppress = false;
}

void EditorUI::DrawDiscardConfirmDialog()
{
    
    
    
    if (m_RequestDiscardConfirm)
    {
        ImGui::OpenPopup("Discard Changes##confirm");
        m_RequestDiscardConfirm = false;
    }

    if (ImGui::BeginPopupModal("Discard Changes##confirm", nullptr,
                               ImGuiWindowFlags_AlwaysAutoResize |
                               ImGuiWindowFlags_NoSavedSettings))
    {
        ImGui::TextUnformatted("You have unsaved changes.");
        ImGui::TextDisabled("Loading another scene will discard them.");
        ImGui::Separator();

        if (ImGui::Button("Discard & Load", ImVec2(150, 0)))
        {
            ImGui::CloseCurrentPopup();
            LoadScene();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(100, 0)))
        {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

void EditorUI::SelectOnly(entt::entity e)
{
    m_AssetBrowser.ClearSelection();
    m_SelectedEntities.clear();
    if (e != entt::null && m_Registry.valid(e))
        m_SelectedEntities.insert(e);
    m_SelectedEntity = (m_SelectedEntities.empty()) ? entt::null : e;
    m_UIEditorEntity = entt::null;
    if (m_SelectedEntity != entt::null)
    {
        if (const auto* uiScreen =
                m_Registry.try_get<UI::UIScreenRefComponent>(m_SelectedEntity))
            SetUIEditingDocument(uiScreen->ConfigPath);
    }
}

void EditorUI::ApplyMeshTransformInPlace(bool includePosition)
{
    const entt::entity entity = m_SelectedEntity;
    if (entity == entt::null || !m_Registry.valid(entity) ||
        !m_Registry.any_of<Transform>(entity) ||
        !m_Registry.any_of<MeshComponent>(entity))
        return;

    auto& lib = MeshLibrary::Get();
    auto& mc = m_Registry.get<MeshComponent>(entity);
    if (!lib.IsValid(mc.MeshId))
    {
        Notify(ImGuiToastType_Warning, 2500, "Mesh is missing");
        return;
    }
    if (const MeshSkinData* skin = lib.GetSkin(mc.MeshId);
        skin && skin->HasSkin)
    {
        Notify(ImGuiToastType_Warning, 3000,
               "Apply Transform is not available for skinned meshes");
        return;
    }

    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    if (!lib.GetGeometry(mc.MeshId, vertices, indices) || vertices.empty())
    {
        Notify(ImGuiToastType_Error, 2500, "Cannot read mesh geometry");
        return;
    }

    Transform& tr = m_Registry.get<Transform>(entity);
    const glm::mat4 rotationScale = glm::mat4_cast(tr.Rotation) *
        glm::scale(glm::mat4(1.0f), tr.Scale);
    const glm::mat4 bake = includePosition
        ? glm::translate(glm::mat4(1.0f), tr.Position) * rotationScale
        : rotationScale;
    const glm::mat3 bake3 = glm::mat3(bake);
    const glm::mat3 normalMatrix = glm::inverseTranspose(bake3);
    const bool reflected = glm::determinant(bake3) < 0.0f;

    for (Vertex& v : vertices)
    {
        v.Position = glm::vec3(bake * glm::vec4(v.Position, 1.0f));
        const glm::vec3 n = normalMatrix * v.Normal;
        const float len2 = glm::dot(n, n);
        v.Normal = (len2 > 1e-16f) ? (n / std::sqrt(len2)) : glm::vec3(0.0f, 1.0f, 0.0f);
    }
    if (reflected)
    {
        for (size_t i = 0; i + 2 < indices.size(); i += 3)
            std::swap(indices[i + 1], indices[i + 2]);
    }

    const std::string baseName = SanitizeFileName(lib.GetName(mc.MeshId)) + "_Applied";
    std::string newName = baseName;
    for (int suffix = 2; lib.Find(newName) != kInvalidMesh; ++suffix)
        newName = baseName + "_" + std::to_string(suffix);

    const std::string meshDir = Paths::Resolve(AssetFiles::kImportedCacheDir);
    std::error_code ec;
    std::filesystem::create_directories(Paths::FromUtf8(meshDir), ec);
    const std::filesystem::path savePath =
        Paths::FromUtf8(meshDir) / (SanitizeFileName(newName) + ".bxmesh");
    const bool saved = MeshCache::Save(Paths::ToUtf8(savePath), vertices, indices);

    const MeshHandle newHandle = lib.Add(newName, vertices, indices);
    if (newHandle == kInvalidMesh)
    {
        Notify(ImGuiToastType_Error, 2500, "Could not create applied mesh");
        return;
    }
    lib.Flush();

    std::string storedPath;
    if (saved)
    {
        const std::filesystem::path cwd = std::filesystem::current_path(ec);
        const std::filesystem::path relative = std::filesystem::relative(savePath, cwd, ec);
        storedPath = ec || relative.empty() ||
                             relative.native().rfind(std::filesystem::path("..").native(), 0) == 0
                         ? Paths::ToUtf8(savePath)
                         : Paths::ToUtf8(relative);
        std::replace(storedPath.begin(), storedPath.end(), '\\', '/');
    }

    // Preserve the world transform of direct children since the parent's local
    // rotation/scale (and optionally position) is about to be reset.
    std::vector<std::pair<entt::entity, glm::mat4>> children;
    auto childView = m_Registry.view<ParentComponent>();
    for (auto child : childView)
    {
        if (childView.get<ParentComponent>(child).Parent == entity &&
            m_Registry.any_of<Transform>(child))
            children.push_back({ child, TransformSystem::GetWorldMatrix(m_Registry, child) });
    }

    mc.MeshId = newHandle;
    mc.SourcePath = storedPath;
    tr.Rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    tr.Scale = glm::vec3(1.0f);
    if (includePosition)
        tr.Position = glm::vec3(0.0f);

    const glm::mat4 newParentWorld = TransformSystem::GetWorldMatrix(m_Registry, entity);
    for (auto& [child, oldWorld] : children)
    {
        Transform& ct = m_Registry.get<Transform>(child);
        const glm::mat4 local = glm::inverse(newParentWorld) * oldWorld;
        glm::vec3 t, s;
        glm::quat r;
        DecomposeGizmoMatrix(local, ct, t, r, s);
        ct.Position = t;
        ct.Rotation = r;
        ct.Scale = s;
    }

    InvalidateHierarchyCache();
    RecordUndo();
    BINAX_LOG_INFO("Applied {} transform to a new mesh '{}' for entity {}",
                   includePosition ? "all" : "rotation/scale", newName, (uint32_t)entity);
    Notify(ImGuiToastType_Success, 2500, "Transform applied to mesh");
}

void EditorUI::ResetSelectedTransform()
{
    const entt::entity entity = m_SelectedEntity;
    if (entity == entt::null || !m_Registry.valid(entity) ||
        !m_Registry.any_of<Transform>(entity))
        return;

    std::vector<std::pair<entt::entity, glm::mat4>> children;
    auto childView = m_Registry.view<ParentComponent>();
    for (auto child : childView)
    {
        if (childView.get<ParentComponent>(child).Parent == entity &&
            m_Registry.any_of<Transform>(child))
            children.push_back({ child, TransformSystem::GetWorldMatrix(m_Registry, child) });
    }

    Transform& tr = m_Registry.get<Transform>(entity);
    tr.Position = glm::vec3(0.0f);
    tr.Rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    tr.Scale = glm::vec3(1.0f);

    const glm::mat4 newParentWorld = TransformSystem::GetWorldMatrix(m_Registry, entity);
    for (auto& [child, oldWorld] : children)
    {
        Transform& ct = m_Registry.get<Transform>(child);
        glm::vec3 t, s;
        glm::quat r;
        DecomposeGizmoMatrix(glm::inverse(newParentWorld) * oldWorld, ct, t, r, s);
        ct.Position = t;
        ct.Rotation = r;
        ct.Scale = s;
    }

    InvalidateHierarchyCache();
    RecordUndo();
    Notify(ImGuiToastType_Info, 2000, "Transform reset");
}

void EditorUI::ToggleSelect(entt::entity e)
{
    if (e == entt::null || !m_Registry.valid(e))
        return;

    m_AssetBrowser.ClearSelection();
    auto it = m_SelectedEntities.find(e);
    if (it != m_SelectedEntities.end())
    {
        m_SelectedEntities.erase(it);
        if (m_SelectedEntity == e)
            m_SelectedEntity = m_SelectedEntities.empty()
                                   ? entt::null
                                   : *m_SelectedEntities.begin();
    }
    else
    {
        m_SelectedEntities.insert(e);
        m_SelectedEntity = e;
    }
    m_UIEditorEntity = entt::null;
}

void EditorUI::ClearSelection()
{
    m_AssetBrowser.ClearSelection();
    m_SelectedEntities.clear();
    m_SelectedEntity = entt::null;
    m_UIEditorEntity = entt::null;
}

void EditorUI::RefreshBuildScenes()
{
    m_BuildScenes.clear();
    const std::filesystem::path root = Paths::GetProjectRoot();
    if (root.empty())
        return;
    std::error_code ec;
    const std::filesystem::path scenesDir = root / "Assets" / "Scenes";
    if (!std::filesystem::is_directory(scenesDir, ec) || ec)
        return;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(
             scenesDir, std::filesystem::directory_options::skip_permission_denied, ec))
    {
        if (ec)
            break;
        std::error_code entryEc;
        if (!entry.is_regular_file(entryEc) || entryEc)
            continue;
        if (ToLowerAscii(entry.path().extension().string()) != ".bxlvl")
            continue;
        const std::filesystem::path relative = entry.path().lexically_relative(root);
        m_BuildScenes.push_back(relative.generic_string());
    }
    std::sort(m_BuildScenes.begin(), m_BuildScenes.end());
}

void EditorUI::OpenBuildSettings()
{
    m_ShowBuildSettings = true;
    const std::filesystem::path root = Paths::GetProjectRoot();
    if (root.empty())
    {
        m_BuildSettingsLoaded = false;
        m_BuildNotice = "Open a project before configuring a build";
        m_BuildNoticeIsError = true;
        return;
    }
    RefreshBuildScenes();
    if (m_BuildSettingsLoaded)
        return;

    BuildSettings loaded;
    std::string error;
    if (!BuildSystem::LoadSettings(root, loaded, error, true))
    {
        m_BuildNotice = error;
        m_BuildNoticeIsError = true;
        loaded = BuildSystem::DefaultSettings(root);
    }
    else
    {
        m_BuildNotice.clear();
        m_BuildNoticeIsError = false;
    }
    m_BuildSettings = loaded;
    m_BuildHasLastResult = false;
    m_BuildLaunchAfterBuild = false;
    m_BuildSettingsLoaded = true;
}

bool EditorUI::SaveAndStartBuild(bool run)
{
    const std::filesystem::path root = Paths::GetProjectRoot();
    if (root.empty() || !m_BuildSettingsLoaded)
    {
        m_BuildNotice = "Open a project before building";
        m_BuildNoticeIsError = true;
        return false;
    }
    BuildSystem& builder = BuildSystem::Get();
    if (builder.IsBuilding())
    {
        m_BuildNotice = "A build is already running";
        m_BuildNoticeIsError = true;
        return false;
    }
    std::string error;
    if (!BuildSystem::ValidateSettings(root, m_BuildSettings, error))
    {
        m_BuildNotice = error;
        m_BuildNoticeIsError = true;
        return false;
    }
    if (!BuildSystem::SaveSettings(root, m_BuildSettings, error))
    {
        m_BuildNotice = error;
        m_BuildNoticeIsError = true;
        return false;
    }
    m_BuildLaunchSettings = m_BuildSettings;
    m_BuildLaunchAfterBuild = run;
    m_BuildHasLastResult = false;
    m_BuildNotice = "Build started";
    m_BuildNoticeIsError = false;
    builder.StartBuild(root, m_BuildSettings);
    return true;
}

void EditorUI::DrawBuildSettingsWindow()
{
    BuildSystem& builder = BuildSystem::Get();
    BuildResult completed;
    if (builder.TakeCompletedResult(completed))
    {
        m_BuildHasLastResult = true;
        m_BuildLastResult = completed;
        if (completed.Success)
        {
            m_BuildNotice = "Build succeeded";
            m_BuildNoticeIsError = false;
            if (m_BuildLaunchAfterBuild)
            {
                std::string launchError;
                if (BuildSystem::LaunchBuilt(Paths::GetProjectRoot(),
                                             m_BuildLaunchSettings, launchError))
                    m_BuildNotice += " - launched";
                else
                {
                    m_BuildNotice += " - launch failed: " + launchError;
                    m_BuildNoticeIsError = true;
                }
            }
        }
        else
        {
            m_BuildNotice = completed.Error.empty() ? "Build failed" : completed.Error;
            m_BuildNoticeIsError = true;
        }
        m_BuildLaunchAfterBuild = false;
    }
    if (!m_ShowBuildSettings)
        return;
    if (!m_BuildSettingsLoaded)
        OpenBuildSettings();

    ImGui::SetNextWindowSize(ImVec2(780.0f, 720.0f), ImGuiCond_FirstUseEver);
    bool open = true;
    if (!ImGui::Begin("Build Settings", &open,
                      ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings))
    {
        ImGui::End();
        m_ShowBuildSettings = open;
        return;
    }

    const std::filesystem::path root = Paths::GetProjectRoot();
    const bool building = builder.IsBuilding();
    auto bytesText = [](uint64_t bytes) {
        char buffer[64];
        if (bytes >= 1024ull * 1024ull)
            std::snprintf(buffer, sizeof(buffer), "%.2f MiB",
                          static_cast<double>(bytes) / (1024.0 * 1024.0));
        else if (bytes >= 1024ull)
            std::snprintf(buffer, sizeof(buffer), "%.2f KiB",
                          static_cast<double>(bytes) / 1024.0);
        else
            std::snprintf(buffer, sizeof(buffer), "%llu B",
                          static_cast<unsigned long long>(bytes));
        return std::string(buffer);
    };

    ImGui::TextColored(ImVec4(0.94f, 0.94f, 0.96f, 1.0f), "STANDALONE BUILD");
    ImGui::TextDisabled("A runtime-only player with packed project content");
    ImGui::Separator();

    ImGui::TextDisabled("TARGET");
    char targetName[128]{};
    char outputDirectory[260]{};
    char windowTitle[260]{};
    std::snprintf(targetName, sizeof(targetName), "%s",
                  m_BuildSettings.TargetName.c_str());
    std::snprintf(outputDirectory, sizeof(outputDirectory), "%s",
                  m_BuildSettings.OutputDirectory.c_str());
    std::snprintf(windowTitle, sizeof(windowTitle), "%s",
                  m_BuildSettings.WindowTitle.c_str());
    if (ImGui::InputText("Target name", targetName, sizeof(targetName)))
        m_BuildSettings.TargetName = targetName;
    if (ImGui::InputText("Output directory", outputDirectory, sizeof(outputDirectory)))
        m_BuildSettings.OutputDirectory = outputDirectory;
    ImGui::SameLine();
    ImGui::TextDisabled("(project-relative)");
    ImGui::TextWrapped("Output: %s",
                       Paths::ToUtf8(BuildSystem::GetTargetDirectory(
                                         root, m_BuildSettings)).c_str());
    ImGui::Separator();

    ImGui::TextDisabled("WINDOWS ICON & METADATA");
    auto editMetadata = [](const char* label, std::string& value) {
        char buffer[513]{};
        std::snprintf(buffer, sizeof(buffer), "%s", value.c_str());
        if (ImGui::InputText(label, buffer, sizeof(buffer)))
            value = buffer;
    };
    editMetadata("Icon path (.ico)", m_BuildSettings.IconPath);
    ImGui::SameLine();
    if (ImGui::SmallButton("Browse...##BuildIcon"))
    {
        std::filesystem::path start = root;
        if (!m_BuildSettings.IconPath.empty())
        {
            std::filesystem::path current =
                Paths::FromUtf8(m_BuildSettings.IconPath);
            if (current.is_relative())
                current = root / current;
            if (!current.parent_path().empty())
                start = current.parent_path();
        }
        std::filesystem::path picked;
        if (Platform::SelectIconFile("Select application icon (.ico)", start, picked))
        {
            std::string stored = Paths::ToUtf8(picked);
            std::error_code relEc;
            const std::filesystem::path relative =
                std::filesystem::relative(picked, root, relEc);
            if (!relEc && !relative.empty())
            {
                const std::string rel = relative.generic_string();
                if (rel.rfind("..", 0) != 0)
                    stored = rel;
            }
            m_BuildSettings.IconPath = stored;
        }
    }
    ImGui::SameLine();
    ImGui::TextDisabled("(empty = Binax icon; .ico)");
    editMetadata("Product name", m_BuildSettings.ProductName);
    editMetadata("File description", m_BuildSettings.FileDescription);
    editMetadata("Company name", m_BuildSettings.CompanyName);
    editMetadata("Legal copyright", m_BuildSettings.LegalCopyright);
    editMetadata("Internal name", m_BuildSettings.InternalName);
    editMetadata("Original filename", m_BuildSettings.OriginalFilename);
    editMetadata("File version", m_BuildSettings.FileVersion);
    editMetadata("Product version", m_BuildSettings.ProductVersion);
    ImGui::TextWrapped("The icon and VERSIONINFO are written into the copied "
                       "thin launcher <GameName>.exe; BinaxRuntime.dll is never "
                       "modified.");
    ImGui::Separator();

    ImGui::TextDisabled("STARTUP SCENE");
    if (ImGui::BeginCombo("Startup scene", m_BuildSettings.StartupScene.empty()
                                                ? "(choose a scene)"
                                                : m_BuildSettings.StartupScene.c_str()))
    {
        for (const std::string& scene : m_BuildScenes)
        {
            const bool selected = scene == m_BuildSettings.StartupScene;
            if (ImGui::Selectable(scene.c_str(), selected))
                m_BuildSettings.StartupScene = scene;
            if (selected)
                ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    if (ImGui::Button("Refresh##BuildScenes"))
        RefreshBuildScenes();
    if (m_BuildScenes.empty())
        ImGui::TextColored(ImVec4(1.0f, 0.62f, 0.38f, 1.0f),
                           "No .bxlvl scenes were found in Assets/Scenes");
    ImGui::Separator();

    ImGui::TextDisabled("RUNTIME WINDOW");
    if (ImGui::InputText("Window title", windowTitle, sizeof(windowTitle)))
        m_BuildSettings.WindowTitle = windowTitle;
    int width = static_cast<int>(m_BuildSettings.WindowWidth);
    int height = static_cast<int>(m_BuildSettings.WindowHeight);
    ImGui::SetNextItemWidth(150.0f);
    if (ImGui::InputInt("Width", &width, 0, 0))
        m_BuildSettings.WindowWidth =
            static_cast<uint32_t>(std::clamp(width, 320, 7680));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(150.0f);
    if (ImGui::InputInt("Height", &height, 0, 0))
        m_BuildSettings.WindowHeight =
            static_cast<uint32_t>(std::clamp(height, 240, 4320));
    ImGui::Checkbox("Fullscreen", &m_BuildSettings.Fullscreen);
    ImGui::SameLine();
    ImGui::Checkbox("VSync", &m_BuildSettings.VSync);
    ImGui::SameLine();
    ImGui::Checkbox("Resizable", &m_BuildSettings.Resizable);
    ImGui::Checkbox("Run after build", &m_BuildSettings.RunAfterBuild);
    ImGui::Separator();

    ImGui::TextDisabled("PACKING");
    ImGui::SetNextItemWidth(260.0f);
    ImGui::SliderInt("zlib compression level", &m_BuildSettings.CompressionLevel, 1, 9);
    ImGui::Checkbox("Include Cache/Imported in the pack",
                    &m_BuildSettings.IncludeImportCache);
    ImGui::TextWrapped("Assets/, Config/ and the project manifest are packed into "
                       "%s.bxpack with zlib compression. Editor templates, User/ "
                       "settings and old Build/ output are never packed. The player "
                       "starts directly in the startup scene without the editor UI.",
                       m_BuildSettings.TargetName.c_str());
    ImGui::Separator();

    ImGui::BeginDisabled(building);
    if (ImGui::Button("Build", ImVec2(130.0f, 34.0f)))
        SaveAndStartBuild(m_BuildSettings.RunAfterBuild);
    ImGui::SameLine();
    if (ImGui::Button("Build & Run", ImVec2(150.0f, 34.0f)))
        SaveAndStartBuild(true);
    ImGui::SameLine();
    if (ImGui::Button("Save Settings", ImVec2(140.0f, 34.0f)))
    {
        std::string error;
        if (!BuildSystem::ValidateSettings(root, m_BuildSettings, error) ||
            !BuildSystem::SaveSettings(root, m_BuildSettings, error))
        {
            m_BuildNotice = error;
            m_BuildNoticeIsError = true;
        }
        else
        {
            m_BuildNotice = "Build settings saved";
            m_BuildNoticeIsError = false;
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Open Output Folder", ImVec2(170.0f, 34.0f)))
    {
        std::string error;
        if (!BuildSystem::RevealBuilt(root, m_BuildSettings, error))
        {
            m_BuildNotice = error;
            m_BuildNoticeIsError = true;
        }
    }
    ImGui::EndDisabled();

    if (building)
    {
        const BuildProgress progress = builder.GetProgress();
        ImGui::ProgressBar(progress.Fraction, ImVec2(-1.0f, 0.0f));
        ImGui::TextDisabled("%s", progress.Stage.c_str());
    }
    if (m_BuildHasLastResult)
    {
        const BuildResult& result = m_BuildLastResult;
        if (result.Success)
        {
            ImGui::TextColored(ImVec4(0.48f, 0.86f, 0.56f, 1.0f),
                               "Build succeeded in %.2f s", result.DurationSeconds);
            ImGui::TextWrapped("%zu files | %s -> %s packed | .bxpack %s",
                               result.PackedFiles,
                               bytesText(result.OriginalBytes).c_str(),
                               bytesText(result.PackedBytes).c_str(),
                               bytesText(result.ArchiveBytes).c_str());
            ImGui::TextDisabled("%s", Paths::ToUtf8(result.ExecutablePath).c_str());
        }
        else
        {
            ImGui::TextColored(ImVec4(1.0f, 0.46f, 0.42f, 1.0f), "Build failed");
        }
    }
    if (!m_BuildNotice.empty())
    {
        const ImVec4 color = m_BuildNoticeIsError
            ? ImVec4(1.0f, 0.50f, 0.44f, 1.0f)
            : ImVec4(0.58f, 0.84f, 0.66f, 1.0f);
        ImGui::PushStyleColor(ImGuiCol_Text, color);
        ImGui::TextWrapped("%s", m_BuildNotice.c_str());
        ImGui::PopStyleColor();
    }
    ImGui::End();
    m_ShowBuildSettings = open;
}

void EditorUI::Undo()
{
    if (!CanUndo())
        return;
    if (PhysicsWorld::Get().IsSimulating())
    {
        Notify(ImGuiToastType_Warning, 2500,
               "Stop simulation (F5) before Undo");
        return;
    }
    --m_UndoCursor;
    RestoreScene(m_UndoStates[m_UndoCursor]);
}
void EditorUI::Redo()
{
    if (!CanRedo())
        return;
    if (PhysicsWorld::Get().IsSimulating())
    {
        Notify(ImGuiToastType_Warning, 2500,
               "Stop simulation (F5) before Redo");
        return;
    }
    ++m_UndoCursor;
    RestoreScene(m_UndoStates[m_UndoCursor]);
}
} 
