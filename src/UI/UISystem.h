#pragma once

#include "UI/UIComponents.h"

#include <entt/entt.hpp>
#include <glm/glm.hpp>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

struct ImDrawList;

namespace Binax::UI
{

struct UILayout
{
    glm::vec2 Pos{0.0f, 0.0f};      // virtual canvas pixels, top-left origin
    glm::vec2 Size{0.0f, 0.0f};
    float EffectiveAlpha = 1.0f;
    bool  Visible = false;
    bool  Interactable = false;
};

struct UIAnimationState
{
    bool  Initialized = false;
    bool  Playing = false;
    float Time = 0.0f;
    float Duration = 0.25f;
    int   Ease = 5;
    float AlphaFrom = 1.0f;
    float AlphaTo = 1.0f;
    float Alpha = 1.0f;
    float ScaleFrom = 1.0f;
    float ScaleTo = 1.0f;
    float Scale = 1.0f;
    glm::vec2 OffsetFrom{0.0f, 0.0f};
    glm::vec2 OffsetTo{0.0f, 0.0f};
    glm::vec2 Offset{0.0f, 0.0f};
    bool  UsesGroupAlpha = false;
    bool  Loop = false;
};

struct UIWidgetState
{
    float Hover = 0.0f;
    float Press = 0.0f;
    float Dropdown = 0.0f;
    bool  DropdownOpen = false;
    bool  PressedInside = false;
    bool  DraggingSlider = false;
    bool  Hovered = false;
    bool  Pressed = false;
};

struct UIDocument
{
    std::string Path;
    int   CanvasWidth = 1920;
    int   CanvasHeight = 1080;
    bool  Active = true;
    bool  ActiveInPause = true;
    int   SortOrder = 0;
    bool  Dirty = false;
    bool  EditorPinned = false;
    // Set only by the editor's 2D grid view: draws authored values without
    // hover/press/animation transforms so geometry overlays stay aligned.
    bool  EditorNeutral = false;

    entt::registry Registry;
    std::unordered_map<entt::entity, UILayout> Layout;
    std::unordered_map<entt::entity, UIAnimationState> Animations;
    std::unordered_map<entt::entity, UIWidgetState> Widgets;
    std::vector<entt::entity> DrawOrder;
    bool LayoutDirty = true;
};

struct UIElementHandle
{
    std::string DocumentPath;
    entt::entity Entity = entt::null;

    bool Valid() const;
};

// Shared runtime / editor implementation.  Editor-only overlays (grid,
// selection boxes, handles) live in EditorUI and never enter BinaxRuntime.
class UISystem
{
public:
    struct Impl;

    static UISystem& Get();

    // Document lifetime -----------------------------------------------------
    UIDocument* LoadDocument(const std::string& path, bool createIfMissing = false);
    UIDocument* FindDocument(const std::string& path) const;
    void UnloadDocument(const std::string& path);
    void Clear();
    void SyncScene(entt::registry& sceneRegistry);
    bool SaveDocument(const std::string& path);
    int  SaveAllDirty();
    void MarkDirty(const std::string& path, bool dirty = true);
    void SetEditorPinned(const std::string& path, bool pinned);
    std::vector<std::string> ActiveDocumentPaths() const;
    std::vector<std::string> AllDocumentPaths() const;
    static std::string NormalizePath(const std::string& path);
    static std::string MakeDefaultPath(entt::registry& sceneRegistry);

    // Element helpers -------------------------------------------------------
    UIElementHandle Find(const std::string& nameOrPath) const;
    UIElementHandle FindInDocument(const std::string& path,
                                   const std::string& nameOrPath) const;
    std::string ElementName(const UIDocument& doc, entt::entity entity) const;
    std::string ElementPath(const UIDocument& doc, entt::entity entity) const;
    std::string UniqueElementName(const UIDocument& doc,
                                  const std::string& base) const;
    entt::entity AddElement(UIDocument& doc, const std::string& typeName,
                            entt::entity parent, const std::string& name);
    bool RemoveElement(UIDocument& doc, entt::entity entity);
    bool ReparentElement(UIDocument& doc, entt::entity child, entt::entity parent);
    void EnsureAnimationComponent(UIDocument& doc, entt::entity entity);

    // Layout / hit testing --------------------------------------------------
    void RebuildLayout(UIDocument& doc);
    const UILayout* GetLayout(const UIDocument& doc, entt::entity entity) const;
    entt::entity HitTest(const UIDocument& doc, glm::vec2 canvasPoint,
                         bool requireInteractable = true) const;
    void UpdateAnimations(UIDocument& doc, float delta);
    void PlayAnimation(UIDocument& doc, entt::entity entity,
                       int preset, float durationOverride = -1.0f);
    bool PlayAnimationByName(UIDocument& doc, entt::entity entity,
                             const std::string& presetOrName,
                             float durationOverride = -1.0f);

    // Rendering -------------------------------------------------------------
    // Call once per frame before ImGui::NewFrame if possible.  It rebuilds the
    // font atlas when a new (font asset, size) pair was requested.
    void PrepareFonts();
    // Fit-to-viewport render of every active screen.
    // While paused, screens with ActiveInPause == false are skipped.
    void SetPaused(bool paused);
    bool IsPaused() const;
    void RenderAll(ImDrawList* drawList, glm::vec2 viewportPos,
                   glm::vec2 viewportSize, float delta, bool interactive);
    // Render one document with an explicit canvas transform.  Used by the
    // editor's 2D viewport (pan/zoom) and by preview code.
    void RenderDocument(const std::string& path, ImDrawList* drawList,
                        glm::vec2 clipMin, glm::vec2 clipMax,
                        glm::vec2 canvasOrigin, float canvasScale,
                        float delta, bool interactive);
    // Runs callbacks queued by input handling.  Rendering never invokes Lua
    // while a document reference is being held.
    void FlushCallbacks();
    void QueueCallback(std::function<void()> callback);

    // Lua-facing mutations --------------------------------------------------
    void SetVisible(UIDocument& doc, entt::entity entity, bool visible);
    bool IsVisible(const UIDocument& doc, entt::entity entity) const;
    void SetAlpha(UIDocument& doc, entt::entity entity, float alpha);
    void SetText(UIDocument& doc, entt::entity entity, const std::string& text);
    std::string GetText(const UIDocument& doc, entt::entity entity) const;
    void SetValue(UIDocument& doc, entt::entity entity, float value);
    float GetValue(const UIDocument& doc, entt::entity entity) const;
    void SetSelectedIndex(UIDocument& doc, entt::entity entity, int index);
    int GetSelectedIndex(const UIDocument& doc, entt::entity entity) const;
    void SetImage(UIDocument& doc, entt::entity entity, const std::string& assetPath);
    void SetPosition(UIDocument& doc, entt::entity entity, glm::vec2 position);
    void SetSize(UIDocument& doc, entt::entity entity, glm::vec2 size);

    // Shared geometry helper (also used by editor resize handles).
    static glm::vec2 ComputePositionForRect(const UIDocument& doc,
                                            entt::entity entity,
                                            glm::vec2 newTopLeft);

private:
    UISystem();
    ~UISystem();
    UISystem(const UISystem&) = delete;
    UISystem& operator=(const UISystem&) = delete;

    std::unique_ptr<Impl> m_Impl;
};

} // namespace Binax::UI
