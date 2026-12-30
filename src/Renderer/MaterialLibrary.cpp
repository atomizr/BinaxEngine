#include "Renderer/MaterialLibrary.h"
#include "Renderer/AssetRegistry.h"
#include "Utils/Log.h"

#include <glad/glad.h>

namespace Binax {

const char* MaterialShaderTypeName(MaterialShaderType t)
{
    switch (t)
    {
        case MaterialShaderType::Lit:       return "Lit";
        case MaterialShaderType::SimpleLit: return "Simple Lit";
        case MaterialShaderType::Unlit:     return "Unlit";
    }
    return "Unknown";
}

MaterialShaderType MaterialShaderTypeFromInt(int v)
{
    switch (v)
    {
        case 1:  return MaterialShaderType::SimpleLit;
        case 2:  return MaterialShaderType::Unlit;
        default: return MaterialShaderType::Lit;
    }
}

MaterialLibrary& MaterialLibrary::Get()
{
    static MaterialLibrary instance;
    return instance;
}

MaterialHandle MaterialLibrary::Add(const std::string& name, const MaterialGPU& matIn)
{
    MaterialGPU mat = matIn;

    auto it = m_ByName.find(name);
    if (it != m_ByName.end())
    {
        Update(it->second, mat);
        return it->second;
    }

    MaterialHandle h = (MaterialHandle)m_CPU.size();
    m_CPU.push_back(mat);
    MaterialEditData ed;
    ed.Name            = name;
    ed.ShaderType      = MaterialShaderTypeFromInt((int)mat.SkyReflParams.z);
    ed.BlendMode       = MaterialBlendModeFromInt((int)(mat.StrengthB.w + 0.5f));
    ed.AlphaCutoff     = (mat.StrengthB.z > 0.0f) ? mat.StrengthB.z : 0.5f;
    ed.AlphaMultiplier = (mat.SkyReflParams.w > 0.0f) ? mat.SkyReflParams.w : 1.0f;
    m_Edit.push_back(std::move(ed));
    m_ByName[name] = h;
    m_Dirty = true;
    return h;
}

MaterialHandle MaterialLibrary::GetOrCreateDefault()
{
    constexpr const char* kName = "__Default";

    auto it = m_ByName.find(kName);
    if (it != m_ByName.end())
        return it->second;

    MaterialGPU def{};
    def.AlbedoRoughness = glm::vec4(0.8f, 0.8f, 0.8f, 0.5f);
    def.MetallicAOEms   = glm::vec4(0.0f, 1.0f, 0.0f, 1.0f);
    def.SkyReflParams   = glm::vec4(1.0f, 1.0f, 0.0f, 1.0f);
    def.StrengthA       = glm::vec4(1.0f);
    def.StrengthB       = glm::vec4(1.0f, 1.0f, 0.5f, 0.0f);
    return Add(kName, def);
}

MaterialHandle MaterialLibrary::Copy(const std::string& newName, MaterialHandle src)
{
    if (src >= m_CPU.size())
        return kInvalidMaterial;

    MaterialHandle h = Add(newName, m_CPU[src]);

    MaterialEditData ed = m_Edit[src];
    ed.Name = newName;
    
    m_Edit[h] = std::move(ed);
    m_Dirty = true;
    return h;
}

MaterialHandle MaterialLibrary::Find(const std::string& name) const
{
    auto it = m_ByName.find(name);
    return it == m_ByName.end() ? kInvalidMaterial : it->second;
}

void MaterialLibrary::Update(MaterialHandle h, const MaterialGPU& mat)
{
    if (h >= m_CPU.size()) return;
    m_CPU[h] = mat;
    m_Dirty = true;
}

void MaterialLibrary::SetAlbedoMap(MaterialHandle h, const std::string& path)
{
    if (h >= m_CPU.size()) return;
    m_Edit[h].AlbedoMapPath = path;
    m_CPU[h].AlbedoHandle = AssetRegistry::Get().GetTextureHandle(path,  true);
    m_Dirty = true;
}

void MaterialLibrary::SetNormalMap(MaterialHandle h, const std::string& path)
{
    if (h >= m_CPU.size()) return;
    m_Edit[h].NormalMapPath = path;
    m_CPU[h].NormalHandle = AssetRegistry::Get().GetTextureHandle(path,  false);
    m_Dirty = true;
}

void MaterialLibrary::SetMetallicMap(MaterialHandle h, const std::string& path)
{
    if (h >= m_CPU.size()) return;
    m_Edit[h].MetallicMapPath = path;
    m_CPU[h].MetallicHandle = AssetRegistry::Get().GetTextureHandle(path, false);
    m_Dirty = true;
}

void MaterialLibrary::SetRoughnessMap(MaterialHandle h, const std::string& path)
{
    if (h >= m_CPU.size()) return;
    m_Edit[h].RoughnessMapPath = path;
    m_CPU[h].RoughnessHandle = AssetRegistry::Get().GetTextureHandle(path, false);
    m_Dirty = true;
}

void MaterialLibrary::SetAOMap(MaterialHandle h, const std::string& path)
{
    if (h >= m_CPU.size()) return;
    m_Edit[h].AOMapPath = path;
    m_CPU[h].AOHandle = AssetRegistry::Get().GetTextureHandle(path, false);
    m_Dirty = true;
}

void MaterialLibrary::SetEmissiveMap(MaterialHandle h, const std::string& path)
{
    if (h >= m_CPU.size()) return;
    m_Edit[h].EmissiveMapPath = path;
    m_CPU[h].EmissiveHandle = AssetRegistry::Get().GetTextureHandle(path,  true);
    m_Dirty = true;
}

void MaterialLibrary::Flush()
{
    if (!m_Dirty && m_SSBO != 0) return;

    if (m_CPU.empty())
    {
        if (m_SSBO == 0) glGenBuffers(1, &m_SSBO);
        MaterialGPU dummy{};
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, m_SSBO);
        glBufferData(GL_SHADER_STORAGE_BUFFER, sizeof(MaterialGPU), &dummy, GL_DYNAMIC_DRAW);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
        m_Dirty = false;
        return;
    }

    if (m_SSBO == 0) glGenBuffers(1, &m_SSBO);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, m_SSBO);
    glBufferData(GL_SHADER_STORAGE_BUFFER,
                 (GLsizeiptr)(m_CPU.size() * sizeof(MaterialGPU)),
                 m_CPU.data(), GL_DYNAMIC_DRAW);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
    m_Dirty = false;
}

void MaterialLibrary::RefreshTextureHandles()
{
    for (uint32_t h = 0; h < (uint32_t)m_CPU.size(); ++h)
    {
        const MaterialEditData& e = m_Edit[h];
        MaterialGPU& g = m_CPU[h];
        g.AlbedoHandle = e.AlbedoMapPath.empty()
            ? kInvalidTextureHandle : AssetRegistry::Get().GetTextureHandle(e.AlbedoMapPath, true);
        g.NormalHandle = e.NormalMapPath.empty()
            ? kInvalidTextureHandle : AssetRegistry::Get().GetTextureHandle(e.NormalMapPath, false);
        g.MetallicHandle = e.MetallicMapPath.empty()
            ? kInvalidTextureHandle : AssetRegistry::Get().GetTextureHandle(e.MetallicMapPath, false);
        g.RoughnessHandle = e.RoughnessMapPath.empty()
            ? kInvalidTextureHandle : AssetRegistry::Get().GetTextureHandle(e.RoughnessMapPath, false);
        g.AOHandle = e.AOMapPath.empty()
            ? kInvalidTextureHandle : AssetRegistry::Get().GetTextureHandle(e.AOMapPath, false);
        g.EmissiveHandle = e.EmissiveMapPath.empty()
            ? kInvalidTextureHandle : AssetRegistry::Get().GetTextureHandle(e.EmissiveMapPath, true);
    }
    m_Dirty = true;
}

const char* MaterialBlendModeName(MaterialBlendMode m)
{
    switch (m)
    {
        case MaterialBlendMode::Opaque:      return "Opaque";
        case MaterialBlendMode::AlphaTest:   return "Alpha Test";
        case MaterialBlendMode::Transparent: return "Transparent";
    }
    return "Opaque";
}

MaterialBlendMode MaterialBlendModeFromInt(int v)
{
    switch (v)
    {
        case 1:  return MaterialBlendMode::AlphaTest;
        case 2:  return MaterialBlendMode::Transparent;
        default: return MaterialBlendMode::Opaque;
    }
}

const char* MaterialRenderSideName(MaterialRenderSide s)
{
    switch (s)
    {
        case MaterialRenderSide::Front: return "Front";
        case MaterialRenderSide::Back:  return "Back";
        case MaterialRenderSide::Both:  return "Both";
    }
    return "Front";
}

MaterialRenderSide MaterialRenderSideFromInt(int v)
{
    switch (v)
    {
        case 1:  return MaterialRenderSide::Back;
        case 2:  return MaterialRenderSide::Both;
        default: return MaterialRenderSide::Front;
    }
}

void MaterialLibrary::Clear()
{
    m_CPU.clear();
    m_Edit.clear();
    m_ByName.clear();
    m_Dirty = true;
    if (m_SSBO) { glDeleteBuffers(1, &m_SSBO); m_SSBO = 0; }
}

MaterialLibrary::Snapshot MaterialLibrary::TakeSnapshot() const
{
    Snapshot s;
    s.CPU    = m_CPU;
    s.Edit   = m_Edit;
    s.ByName = m_ByName;
    return s;
}

void MaterialLibrary::RestoreSnapshot(Snapshot&& s)
{
    m_CPU    = std::move(s.CPU);
    m_Edit   = std::move(s.Edit);
    m_ByName = std::move(s.ByName);
    m_Dirty  = true;
    
}

} 
