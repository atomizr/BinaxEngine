#pragma once

#include "Texture.h"
#include "Cubemap.h"
#include "Renderer/TextureHandle.h"
#include <array>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace Binax {

struct IAssetResource;

class AssetRegistry
{
public:
    static AssetRegistry& Get();

    
    const Texture* GetTexture(const std::string& path, bool srgb = true);

    
    TextureHandle GetTextureHandle(const std::string& path, bool srgb = true);

    void ReloadTexture(const std::string& path);
    // Drops cached project textures/bindless handles after AssetSystem replaces
    // a resource.  Returns true when anything was cached for this GUID.
    bool InvalidateAsset(const std::string& guid);

    
    const Cubemap* GetCubemap(const std::array<std::string, 6>& paths, bool srgb = true);
    void ReloadCubemap(const std::array<std::string, 6>& paths);

    void Clear();

private:
    AssetRegistry() = default;

    
    
    
    
    static std::string MakeTextureKey(const std::string& path, bool srgb);

    static std::string MakeCubemapKey(const std::array<std::string, 6>& paths);

    std::unordered_map<std::string, std::unique_ptr<Texture>> m_Textures;
    std::unordered_set<std::string> m_Failed;

    std::unordered_map<std::string, TextureHandle> m_Handles;

    std::unordered_map<std::string, std::unique_ptr<Cubemap>> m_Cubemaps;
    std::unordered_set<std::string> m_FailedCubemaps;

    // Keeps shared project resources alive for raw Texture* consumers.  These
    // entries are also invalidated through InvalidateAsset on hot reload.
    std::unordered_map<std::string, std::shared_ptr<const IAssetResource>> m_ProjectTextures;
};

} 
