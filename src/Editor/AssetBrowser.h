#pragma once

#include <memory>
#include <string>

#include <glm/glm.hpp>
#include <entt/entt.hpp>

namespace Binax {

class EditorUI;
struct AssetBrowserState;

// Project asset browser: folder navigation, thumbnail previews and
// drag-and-drop of assets into the scene viewport.
class AssetBrowser
{
public:
    AssetBrowser();
    ~AssetBrowser();

    void Draw(EditorUI& owner);
    // Draws the browser contents inside the owner's shared bottom panel.
    void DrawPanel(EditorUI& owner);
    void HandleViewportDrop(EditorUI& owner);
    void Refresh();
    void SetVisible(bool visible);
    bool IsVisible() const;
    std::string GetSelectedAssetPath() const;
    void ClearSelection();

private:
    void DrawBrowser(EditorUI& owner);
    void ProcessDrop(EditorUI& owner, int kind, const std::string& path,
                     const std::string& name, entt::entity hovered,
                     const glm::vec3& dropPos, bool hasDropPos);
    void ActivateAsset(EditorUI& owner, int kind, const std::string& path);
    void AssignTextureToMaterial(EditorUI& owner, const std::string& texturePath,
                                 const std::string& materialPath);

    std::unique_ptr<AssetBrowserState> m_State;
};

}
