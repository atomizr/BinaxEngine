#pragma once

#include <glm/glm.hpp>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "Renderer/Vertex.h"
#include "Renderer/Skeleton.h"

namespace Binax {

using MeshHandle = uint32_t;
constexpr MeshHandle kInvalidMesh = 0xFFFFFFFFu;

struct MeshSkinData
{
    bool HasSkin = false;
    std::string SkeletonName;
    SkeletonHandle Skeleton = kInvalidSkeleton;
    std::vector<uint32_t> BoneRemap;
};

struct MeshGPU
{
    uint32_t  BaseVertex  = 0;
    uint32_t  VertexCount = 0;
    uint32_t  BaseIndex   = 0;
    uint32_t  IndexCount  = 0;
    glm::vec3 AABBMin     = glm::vec3(0.0f);
    float     _pad0       = 0.0f;
    glm::vec3 AABBMax     = glm::vec3(0.0f);
    float     _pad1       = 0.0f;
};
static_assert(sizeof(MeshGPU) == 48, "MeshGPU layout");

class MeshLibrary
{
public:
    static MeshLibrary& Get();

    MeshHandle Add(const std::string &name,
                   const std::vector<Vertex> &vertices,
                   const std::vector<uint32_t> &indices,
                   const MeshSkinData &skin = {});
    // Asset hot-reload entry point: updates the existing handle in place by
    // appending new geometry and repointing MeshGPU.  Existing draw commands
    // keep their handle, so a reimport does not invalidate scene references.
    MeshHandle AddOrReplace(const std::string &name,
                            const std::vector<Vertex> &vertices,
                            const std::vector<uint32_t> &indices,
                            const MeshSkinData &skin = {});
    MeshHandle Find(const std::string& name) const;

    bool IsValid(MeshHandle h) const { return h < m_Meshes.size(); }

    const MeshGPU&     Get(MeshHandle h) const     { return m_Meshes[h]; }
    const std::string& GetName(MeshHandle h) const { return m_Names[h]; }
    uint32_t           GetMeshCount() const        { return (uint32_t)m_Meshes.size(); }
    bool GetGeometry(MeshHandle h, std::vector<Vertex>& outVertices,
                     std::vector<uint32_t>& outIndices) const;

    void BindVAO() const;
    void Flush();
    void Clear();

    uint32_t GetMeshSSBO() const { return m_MeshSSBO; }
    const MeshSkinData *GetSkin(MeshHandle h) const
    {
        auto it = m_Skin.find(h);
        return it == m_Skin.end() ? nullptr : &it->second;
    }

private:
    MeshLibrary() = default;

    std::vector<Vertex>         m_CPUVertices;
    std::vector<uint32_t>       m_CPUIndices;
    std::vector<MeshGPU>        m_Meshes;
    std::vector<std::string>    m_Names;
    std::unordered_map<std::string, MeshHandle> m_ByName;
    std::unordered_map<MeshHandle, MeshSkinData> m_Skin;

    uint32_t m_VAO = 0;
    uint32_t m_VBO = 0;
    uint32_t m_IBO = 0;
    uint32_t m_MeshSSBO = 0;
    bool     m_Dirty = false;
    bool     m_VAOReady = false;
};

} 
