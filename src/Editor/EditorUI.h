#pragma once

#include <entt/entt.hpp>
#include <string>
#include <glm/glm.hpp>
#include <functional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <imgui.h>
#include "Editor/ShaderEditor.h"
#include "Editor/Console.h"
#include "Editor/AssetBrowser.h"

#include "Renderer/MaterialLibrary.h"
#include "Renderer/MeshLibrary.h"
#include "Renderer/MeshImporter.h"
#include "Renderer/LightingSettings.h"
#include "Input/InputActionMap.h"
#include "Animation/AnimatorController.h"
#include "BuildSystem/BuildSystem.h"
#include "ECS/Components/EntityFlags.h"
#include "ECS/Components/LightComponent.h"
#include "ECS/Components/ReflectionProbeComponent.h"
#include "UI/UISystem.h"

struct GLFWwindow;

namespace Binax {

class Viewport;

struct AudioReverbZoneComponent;
struct AudioSourceComponent;

class EditorUI
{
public:
    EditorUI(GLFWwindow* window, entt::registry& registry);
    ~EditorUI();
    void Draw();
    void SaveLayout();
    bool ConsumeReturnToProjectBrowser()
    {
        const bool value = m_ReturnToProjectBrowserRequested;
        m_ReturnToProjectBrowserRequested = false;
        return value;
    }
    void AddPanelDrawer(std::function<void()> cb);
    void SetViewport(Viewport* viewport)   { m_Viewport  = viewport;  }
    bool IsViewportHovered() const         { return m_ViewportHovered; }
    void SyncViewportSize();
    void SetCameraMatrices(const glm::mat4& view, const glm::mat4& projection)
    {
        m_ViewMatrix = view;
        m_ProjectionMatrix = projection;
    }
    void HandleShortcuts();
    bool IsGizmoUsing() const;
    bool IsGizmoHovered() const;
    void Notify(int type, int dismissMs, const char* format = nullptr, ...);
    Console& GetConsole() { return m_Console; }
    ShaderEditor& GetShaderEditor() { return m_ShaderEditor; }
    bool IsViewportStatsVisible() const { return m_ShowViewportStats; }
    bool IsCinematicsWindowOpen() const { return m_ShowCinematics; }
    void SetCinematicsWindowOpen(bool open) { m_ShowCinematics = open; }
    
    enum class ViewMode : int
    {
        Base = 0,
        Wireframe = 1
    };

    ViewMode GetViewMode() const { return m_ViewMode; }
    bool IsWireframeMode() const { return m_ViewMode == ViewMode::Wireframe; }
    void SetViewMode(ViewMode mode) { m_ViewMode = mode; }

    const glm::vec3 &GetWireframeColor() const { return m_WireframeColor; }
    float GetWireframeOpacity() const { return m_WireframeOpacity; }
    void SetViewportStatsVisible(bool v) { m_ShowViewportStats = v; }
    bool HasViewport() const { return m_Viewport != nullptr; }
    ImVec4 GetViewportScreenRect() const
    {
        return ImVec4(m_ViewportScreenX, m_ViewportScreenY,
                      m_ViewportScreenW, m_ViewportScreenH);
    }
    bool CanUndo() const { return m_UndoCursor > 0; }
    bool CanRedo() const { return m_UndoCursor + 1 < (int)m_UndoStates.size(); }
    void Undo();
    void Redo();
    void SetLightingSettingsPtr(LightingSettings *s) { m_LightingSettings = s; }
    using PickCallback = std::function<entt::entity(ImVec2 uv)>;
    void SetPickCallback(PickCallback cb) { m_PickCallback = std::move(cb); }
    using SurfacePointCallback = std::function<bool(ImVec2 uv, glm::vec3& outPoint)>;
    void SetSurfacePointCallback(SurfacePointCallback cb)
    {
        m_SurfacePointCallback = std::move(cb);
    }
    void RefreshAssetBrowser() { m_AssetBrowser.Refresh(); }
    entt::entity GetSelectedEntity() const { return m_SelectedEntity; }
    bool HasUnsavedChanges() const { return m_HasUnsavedChanges; }
    const std::unordered_set<entt::entity>& GetSelectedEntities() const
    {
        return m_SelectedEntities;
    }
        bool ConsumePendingSaveProbes()
    {
        const bool v = m_PendingSaveProbes;
        m_PendingSaveProbes = false;
        return v;
    }
        bool ConsumeCameraTeleported()
    {
        const bool v = m_CameraTeleported;
        m_CameraTeleported = false;
        return v;
    }

private:
    entt::registry& m_Registry;
    entt::entity                     m_SelectedEntity = entt::null;
    std::unordered_set<entt::entity> m_SelectedEntities;
    entt::entity m_PendingDelete    = entt::null;
    entt::entity m_PendingDuplicate = entt::null;
    std::vector<std::function<void()>> m_ExtraPanelDrawers;
    Viewport* m_Viewport = nullptr;
    bool m_ShowHierarchy  = true;
    bool m_ShowInspector  = true;
    bool m_ViewportHovered = false;
    char m_HierarchySearch[128] = {};
    bool m_HierarchyDirty = true;   
    std::unordered_map<entt::entity, std::vector<entt::entity>> m_HierarchyCache;
    std::vector<entt::entity> m_HierarchyRootsCache;
    std::unordered_map<entt::entity, std::string> m_ScriptLastPath;
    void RebuildHierarchyCache();                 
    void InvalidateHierarchyCache() { m_HierarchyDirty = true; }  
    bool m_FocusSearch = false;
    glm::mat4 m_ViewMatrix       = glm::mat4(1.0f);
    glm::mat4 m_ProjectionMatrix = glm::mat4(1.0f);
    int m_GizmoOperation = 0;
    int m_GizmoMode      = 0;
    bool  m_SnapEnabled   = false;
    bool  m_ShowLightGizmos = true;
    float m_SnapTranslate = 0.5f;
    float m_SnapRotate    = 15.0f;
    float m_SnapScale     = 0.1f;
    float m_ViewportScreenX = 0.0f;
    float m_ViewportScreenY = 0.0f;
    float m_ViewportScreenW = 0.0f;
    float m_ViewportScreenH = 0.0f;
    float m_PendingViewportW = 0.0f;
    float m_PendingViewportH = 0.0f;
    MaterialHandle m_EditingMaterial    = kInvalidMaterial;
    bool           m_ShowMaterialEditor = false;
    ShaderEditor m_ShaderEditor;
    Console      m_Console;
    int          m_BottomPanelTab = 0;   // 0 = Asset Browser, 1 = Console
    int          m_BottomPanelShownTab = 0;
    bool         m_ShowBottomPanel = true;
    bool         m_ShowViewportStats = false;
    bool         m_ShowAssetPipeline = false;
    bool         m_ShowCinematics = false;
    bool         m_ReturnToProjectBrowserRequested = false;
    // ImGui keeps only the const char* pointer passed through io.IniFilename,
    // so the project-local path must live for the whole editor context.
    std::string  m_LayoutFilePath;
    ViewMode m_ViewMode = ViewMode::Base;
    bool m_Viewport2D = false;
    bool m_UIPreview = false;
    bool m_UISnapToGrid = false;
    bool m_UIDragging = false;
    bool m_UIResizing = false;
    int  m_UIResizeHandle = -1;
    float m_UIGridStep = 16.0f;
    float m_UIZoom = 1.0f;
    glm::vec2 m_UIPan{0.0f, 0.0f};
    glm::vec2 m_UIDragStartMouse{0.0f, 0.0f};
    glm::vec2 m_UIDragStartPosition{0.0f, 0.0f};
    glm::vec2 m_UIDragStartTopLeft{0.0f, 0.0f};
    glm::vec2 m_UIDragStartSize{0.0f, 0.0f};
    std::string m_UIEditingPath;
    entt::entity m_UIEditorEntity = entt::null;
    glm::vec3 m_WireframeColor{0.92f, 0.93f, 0.95f};
    float m_WireframeOpacity = 0.55f;
    PickCallback m_PickCallback;
    SurfacePointCallback m_SurfacePointCallback;
    AssetBrowser m_AssetBrowser;
    friend class AssetBrowser;
    struct UndoSnapshot
    {
        std::string SceneData;
        std::string SelectedName;
        std::vector<std::string> SelectionNames;
    };
    std::vector<UndoSnapshot> m_UndoStates;
    int m_UndoCursor = -1;
    bool m_UndoSuppress = false;
    bool m_GizmoWasUsing = false;
    bool m_InspectorPendingRec = false;
    bool m_EditGestureActive = false;
    void DrawHierarchy();
    void DrawInspector();
    void DrawViewport();
    void DrawBottomPanel();
    void DrawGizmo();
    void DrawLightGizmos();
    void DrawComponentIcons();
    void DrawAddComponentMenu();
    void DrawCreateObjectDropdown();
    void DrawUIHierarchy();
    void DrawUIInspector(UI::UIDocument& doc, entt::entity entity);
    void DrawUIViewport(ImDrawList* drawList, ImVec2 vpPos, ImVec2 vpSize, float delta);
    void DrawUIViewportOverlay(ImDrawList* drawList, ImVec2 vpPos, ImVec2 vpSize,
                               UI::UIDocument& doc);
    void EnsureUIEditingDocument();
    void SetUIEditingDocument(const std::string& path);
    void SelectUIEntity(const std::string& path, entt::entity entity);
    void CreateUIScreen();
    void CreateUIWidget(const std::string& typeName);
    void DrawMaterialEditor();
    void DrawEntityRow(entt::entity entity,
                       const std::unordered_map<entt::entity, std::vector<entt::entity>>& children,
                       std::unordered_set<entt::entity>& visited);
    void SelectOnly(entt::entity e);
    void ToggleSelect(entt::entity e);
    void ClearSelection();
    void SetParent(entt::entity child, entt::entity parent);
    bool IsDescendantOf(entt::entity candidate, entt::entity ancestor) const;
    std::vector<entt::entity> CollectSubtree(entt::entity root) const;
    float& SnapStep();
    void FocusOnSelection();
    void ApplyMeshTransformInPlace(bool includePosition);
    void ResetSelectedTransform();
    std::string MakeUniqueName(const std::string& sourceName) const;
    bool IsNameTaken(const std::string& name) const;
    void ImportMeshFromFile(const std::string& path);
    void ImportAnimationFromFile(const std::string &path);
    int AddClipsToAnimator(entt::entity target, ImportedModel &model,
                           const std::string &sourcePath);
    void InitComponentFactory();
    void AddComponentToEntity(entt::entity entity, const std::string& componentName);
    void RemoveComponentFromEntity(entt::entity entity, const std::string& componentName);
    entt::entity DuplicateSingle(entt::entity src);
    void DuplicateEntity(entt::entity entity);
    void DeleteEntity(entt::entity entity);
    void SaveScene();
    void LoadScene();
    entt::entity InstantiatePrefabAt(const std::string& prefabPath,
                                     const glm::vec3& position,
                                     bool select = true);
    void DrawPrefabSaveDialog();
    bool IsEditorCamera(entt::entity entity) const;
    bool IsProtectedEntity(entt::entity entity) const;
    std::string GetEntityName(entt::entity entity) const;
    void ApplyModernDarkStyle();
    void LoadEditorFont();
    bool AnimatedButton(const char* label, const ImVec2& size, bool primary = false);
    bool AnimatedIconButton(const char* icon, const char* tooltip, bool active,
                            uint32_t iconTexture = 0);
    void ViewportFocusGlow();
    void DrawAnimatedHeader(const char* label, bool* open = nullptr);
    void ResetUndo();
    void RecordUndo();
    std::string CaptureScene() const;
    UndoSnapshot CaptureSnapshot() const;
    void RestoreScene(const UndoSnapshot &snapshot);
    void RestoreSelectionFromNames(const std::string &primary,
                                   const std::vector<std::string> &names);
    void AttachNewEntityToSelection(entt::entity child);

    enum class ImportScaleMode { AutoFit, Original, Custom };
    struct PendingImportState
    {
        bool            Active   = false;
        std::string     Path;
        ImportedModel   Model;
        ImportScaleMode ScaleMode = ImportScaleMode::AutoFit;
        float           TargetSize  = 2.0f;
        float           CustomScale = 1.0f;
        bool            Recenter    = true;
        bool            OpenPopupRequested = false;
        bool            HasDropPosition = false;
        glm::vec3       DropPosition{0.0f};

        bool FlipUV_U    = false;
        bool FlipUV_V    = false;
        bool FlipNormals = false;
    } m_PendingImport;
    void DrawImportDialog();
    void ExecutePendingImport();
    void CreateEmptyEntity();
    void CreateCubeEntity();
    void CreateLightEntity(LightType type);
    void CreateAudioSourceEntity();
    void CreatePlayerCameraEntity();
    void CreatePlayerEntity();
    void CreateScriptEntity();
    LightingSettings *m_LightingSettings = nullptr;
    bool m_ShowLightingSettings = false;
    void DrawLightingSettingsWindow();
    bool m_ShowPhysicsLayers = false;
    void DrawPhysicsLayersWindow();
    bool m_ShowBuildSettings = false;
    bool m_BuildSettingsLoaded = false;
    bool m_BuildLaunchAfterBuild = false;
    bool m_BuildHasLastResult = false;
    bool m_BuildNoticeIsError = false;
    BuildSettings m_BuildSettings;
    BuildSettings m_BuildLaunchSettings;
    BuildResult m_BuildLastResult;
    std::string m_BuildNotice;
    std::vector<std::string> m_BuildScenes;
    void OpenBuildSettings();
    void RefreshBuildScenes();
    bool SaveAndStartBuild(bool run);
    void DrawBuildSettingsWindow();
    InputActionMap m_InputMapEditing;
    std::string m_InputMapPath;
    std::string m_InputMapError;
    bool m_ShowInputActions = false;
    bool m_InputMapLoaded = false;
    bool m_InputMapDirty = false;
    void OpenInputMapEditor();
    void OpenInputMapAsset(const std::string& path);
    void DrawInputActionsWindow();
    AnimatorController m_AnimatorControllerEditing;
    std::string m_AnimatorControllerPath;
    std::string m_AnimatorControllerError;
    bool m_ShowAnimatorControllers = false;
    bool m_AnimatorControllerDirty = false;
    int m_AnimatorControllerState = 0;
    void OpenAnimatorControllerAsset(const std::string& path);
    void OpenAnimatorControllerEditor();
    void DrawAnimatorControllersWindow();
    void CreateReflectionProbeEntity();
    void CreateDecalEntity();
    void DrawReflectionProbeGizmos();
    void DrawColliderGizmos();
    void DrawAudioGizmos();
    bool m_ShowAudioGizmos = true;
    void DrawReverbZoneGizmos();
    bool m_ShowReverbZones = true;
    void DrawCameraGizmos();
    bool m_ShowCameraFrustums = true;
    std::unordered_set<entt::entity> m_ForceOpenNodes;
    void CreateAudioReverbZoneEntity();
    void DrawAudioReverbZoneUI(AudioReverbZoneComponent &zc);
    void DrawAudioSourceReverbUI(AudioSourceComponent &ac);
    void DrawLodComponentUI(entt::entity entity);
    void GenerateLodAsset(entt::entity entity);
    bool m_PendingSaveProbes = false;
    entt::entity m_PendingPrefabSave = entt::null;
    char m_PrefabSaveName[128] = {};
    bool m_HasUnsavedChanges      = false;   
    bool m_RequestDiscardConfirm  = false;   
    bool m_CameraTeleported = false;
    void MarkCameraTeleported() { m_CameraTeleported = true; }
    void RebuildReflectionProbeLibrary();
    void DrawDiscardConfirmDialog();         
};

}
