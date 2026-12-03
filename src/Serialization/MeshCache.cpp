#include "Serialization/MeshCache.h"
#include "Utils/Log.h"
#include "Utils/Paths.h"
#include <filesystem>
#include <fstream>

namespace Binax
{

    namespace
    {
        constexpr uint32_t kMagic = 0x4D584842u;
        constexpr uint32_t kVersion = 2u;
        constexpr uint32_t kMaxVerts = 200'000'000u;
        constexpr uint32_t kMaxIdx = 600'000'000u;
        constexpr uint32_t kMaxBones = 65'536u;
        constexpr uint32_t kMaxName = 1024u;
        constexpr uint32_t kFlagSkin = 1u;
    }

    bool MeshCache::Save(const std::string &filepath,
                         const std::vector<Vertex> &vertices,
                         const std::vector<uint32_t> &indices,
                         const MeshSkinData *skin)
    {
        const std::filesystem::path path = Paths::FromUtf8(filepath);
        std::error_code ec;
        if (path.has_parent_path())
            std::filesystem::create_directories(path.parent_path(), ec);
        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        if (!file.is_open())
        {
            BINAX_LOG_ERROR("MeshCache: cannot write '{}'", filepath);
            return false;
        }

        const uint32_t vcount = (uint32_t)vertices.size();
        const uint32_t icount = (uint32_t)indices.size();
        const bool hasSkin = skin && skin->HasSkin && !skin->BoneRemap.empty();
        const uint32_t flags = hasSkin ? kFlagSkin : 0u;

        file.write((const char *)&kMagic, 4);
        file.write((const char *)&kVersion, 4);
        file.write((const char *)&vcount, 4);
        file.write((const char *)&icount, 4);
        file.write((const char *)&flags, 4);
        if (vcount > 0)
            file.write((const char *)vertices.data(), vcount * sizeof(Vertex));
        if (icount > 0)
            file.write((const char *)indices.data(), icount * sizeof(uint32_t));

        if (hasSkin)
        {
            const uint32_t nameLen = (uint32_t)skin->SkeletonName.size();
            const uint32_t boneCount = (uint32_t)skin->BoneRemap.size();
            file.write((const char *)&nameLen, 4);
            if (nameLen > 0)
                file.write(skin->SkeletonName.data(), nameLen);
            file.write((const char *)&boneCount, 4);
            file.write((const char *)skin->BoneRemap.data(), boneCount * sizeof(uint32_t));
        }

        file.flush();
        const bool ok = file.good();
        if (!ok)
            BINAX_LOG_ERROR("MeshCache: write failed for '{}'", filepath);
        return ok;
    }

    bool MeshCache::Load(const std::string &filepath,
                         std::vector<Vertex> &outVertices,
                         std::vector<uint32_t> &outIndices,
                         MeshSkinData *outSkin)
    {
        if (outSkin)
            *outSkin = {};

        std::ifstream file(Paths::FromUtf8(filepath), std::ios::binary);
        if (!file.is_open())
        {
            BINAX_LOG_ERROR("MeshCache: cannot open '{}'", filepath);
            return false;
        }

        uint32_t magic = 0, version = 0, vcount = 0, icount = 0;
        file.read((char *)&magic, 4);
        file.read((char *)&version, 4);
        file.read((char *)&vcount, 4);
        file.read((char *)&icount, 4);
        if (magic != kMagic || (version != 1 && version != kVersion))
        {
            BINAX_LOG_ERROR("MeshCache: '{}' bad magic/version", filepath);
            return false;
        }
        if (vcount > kMaxVerts || icount > kMaxIdx)
        {
            BINAX_LOG_ERROR("MeshCache: '{}' insane counts ({} verts, {} idx)",
                            filepath, vcount, icount);
            return false;
        }

        uint32_t flags = 0;
        if (version >= 2)
            file.read((char *)&flags, 4);

        outVertices.resize(vcount);
        outIndices.resize(icount);
        if (vcount > 0)
            file.read((char *)outVertices.data(), vcount * sizeof(Vertex));
        if (icount > 0)
            file.read((char *)outIndices.data(), icount * sizeof(uint32_t));

        if ((flags & kFlagSkin) != 0)
        {
            uint32_t nameLen = 0, boneCount = 0;
            file.read((char *)&nameLen, 4);
            if (nameLen > kMaxName)
            {
                BINAX_LOG_ERROR("MeshCache: '{}' skeleton name too long", filepath);
                return false;
            }
            std::string skeletonName(nameLen, '\0');
            if (nameLen > 0)
                file.read(skeletonName.data(), nameLen);
            file.read((char *)&boneCount, 4);
            if (boneCount > kMaxBones)
            {
                BINAX_LOG_ERROR("MeshCache: '{}' insane bone count {}", filepath, boneCount);
                return false;
            }
            MeshSkinData skin;
            skin.HasSkin = true;
            skin.SkeletonName = std::move(skeletonName);
            skin.BoneRemap.resize(boneCount);
            if (boneCount > 0)
                file.read((char *)skin.BoneRemap.data(), boneCount * sizeof(uint32_t));
            if (outSkin)
                *outSkin = std::move(skin);
        }

        if (!file.good())
        {
            BINAX_LOG_ERROR("MeshCache: short read on '{}'", filepath);
            return false;
        }
        return true;
    }

}