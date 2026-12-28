#include "LOD/LodAsset.h"

#include "Utils/Paths.h"
#include "Renderer/LodGPU.h"

#include <filesystem>
#include <fstream>

namespace Binax
{
namespace
{

constexpr uint32_t kMagic = 0x304C5842u; // "BXL0"
constexpr uint32_t kVersion = 1u;
constexpr uint32_t kMaxNameBytes = 1024u;
constexpr uint32_t kMaxVerts = 50'000'000u;
constexpr uint32_t kMaxIndices = 150'000'000u;
constexpr uint32_t kMaxLevels = kMaxLodLevels - 1;

bool Fail(std::string* error, const std::string& message)
{
    if (error)
        *error = message;
    return false;
}

} // namespace

bool LodAsset::SaveToFile(const std::string& path, const LodAssetData& data,
                          std::string* error)
{
    if (data.Levels.empty())
        return Fail(error, "LOD asset has no generated levels");
    if (data.Levels.size() > kMaxLevels)
        return Fail(error, "too many LOD levels");
    if (data.Name.size() > kMaxNameBytes || data.SourceMeshName.size() > kMaxNameBytes)
        return Fail(error, "LOD asset name is too long");

    for (const LodLevelData& level : data.Levels)
    {
        if (level.Vertices.empty() || level.Indices.empty())
            return Fail(error, "a LOD level has empty geometry");
        if (level.Vertices.size() > kMaxVerts || level.Indices.size() > kMaxIndices)
            return Fail(error, "a LOD level is too large");
    }

    const std::filesystem::path filePath = Paths::FromUtf8(path);
    std::error_code ec;
    if (filePath.has_parent_path())
        std::filesystem::create_directories(filePath.parent_path(), ec);
    std::ofstream file(filePath, std::ios::binary | std::ios::trunc);
    if (!file.is_open())
        return Fail(error, "cannot open '" + path + "' for writing");

    const uint32_t levelCount = static_cast<uint32_t>(data.Levels.size());
    const uint32_t nameLen = static_cast<uint32_t>(data.Name.size());
    const uint32_t sourceLen = static_cast<uint32_t>(data.SourceMeshName.size());
    file.write(reinterpret_cast<const char*>(&kMagic), 4);
    file.write(reinterpret_cast<const char*>(&kVersion), 4);
    file.write(reinterpret_cast<const char*>(&levelCount), 4);
    file.write(reinterpret_cast<const char*>(&nameLen), 4);
    file.write(reinterpret_cast<const char*>(&sourceLen), 4);
    if (nameLen > 0)
        file.write(data.Name.data(), nameLen);
    if (sourceLen > 0)
        file.write(data.SourceMeshName.data(), sourceLen);

    for (const LodLevelData& level : data.Levels)
    {
        const uint32_t vertexCount = static_cast<uint32_t>(level.Vertices.size());
        const uint32_t indexCount = static_cast<uint32_t>(level.Indices.size());
        file.write(reinterpret_cast<const char*>(&level.Quality), 4);
        file.write(reinterpret_cast<const char*>(&level.MaxDistance), 4);
        file.write(reinterpret_cast<const char*>(&vertexCount), 4);
        file.write(reinterpret_cast<const char*>(&indexCount), 4);
        file.write(reinterpret_cast<const char*>(level.Vertices.data()),
                   static_cast<std::streamsize>(vertexCount * sizeof(Vertex)));
        file.write(reinterpret_cast<const char*>(level.Indices.data()),
                   static_cast<std::streamsize>(indexCount * sizeof(uint32_t)));
    }

    file.flush();
    if (!file.good())
        return Fail(error, "write failed for '" + path + "'");
    return true;
}

bool LodAsset::LoadFromFile(const std::string& path, LodAssetData& out,
                            std::string* error)
{
    std::ifstream file(Paths::FromUtf8(path), std::ios::binary);
    if (!file.is_open())
        return Fail(error, "cannot open '" + path + "'");

    uint32_t magic = 0, version = 0, levelCount = 0, nameLen = 0, sourceLen = 0;
    file.read(reinterpret_cast<char*>(&magic), 4);
    file.read(reinterpret_cast<char*>(&version), 4);
    file.read(reinterpret_cast<char*>(&levelCount), 4);
    file.read(reinterpret_cast<char*>(&nameLen), 4);
    file.read(reinterpret_cast<char*>(&sourceLen), 4);
    if (!file.good() || magic != kMagic)
        return Fail(error, "not a .bxlod file");
    if (version != kVersion)
        return Fail(error, "unsupported .bxlod version " + std::to_string(version));
    if (levelCount == 0 || levelCount > kMaxLevels)
        return Fail(error, "invalid LOD level count");
    if (nameLen > kMaxNameBytes || sourceLen > kMaxNameBytes)
        return Fail(error, "LOD asset name is too long");

    LodAssetData parsed;
    parsed.Name.resize(nameLen);
    parsed.SourceMeshName.resize(sourceLen);
    if (nameLen > 0)
        file.read(parsed.Name.data(), nameLen);
    if (sourceLen > 0)
        file.read(parsed.SourceMeshName.data(), sourceLen);
    if (!file.good())
        return Fail(error, "short read in .bxlod header");

    parsed.Levels.resize(levelCount);
    for (LodLevelData& level : parsed.Levels)
    {
        uint32_t vertexCount = 0, indexCount = 0;
        file.read(reinterpret_cast<char*>(&level.Quality), 4);
        file.read(reinterpret_cast<char*>(&level.MaxDistance), 4);
        file.read(reinterpret_cast<char*>(&vertexCount), 4);
        file.read(reinterpret_cast<char*>(&indexCount), 4);
        if (!file.good())
            return Fail(error, "short read in .bxlod level header");
        if (vertexCount == 0 || indexCount == 0 ||
            vertexCount > kMaxVerts || indexCount > kMaxIndices)
            return Fail(error, "invalid .bxlod level geometry size");
        level.Vertices.resize(vertexCount);
        level.Indices.resize(indexCount);
        file.read(reinterpret_cast<char*>(level.Vertices.data()),
                  static_cast<std::streamsize>(vertexCount * sizeof(Vertex)));
        file.read(reinterpret_cast<char*>(level.Indices.data()),
                  static_cast<std::streamsize>(indexCount * sizeof(uint32_t)));
        if (!file.good())
            return Fail(error, "short read in .bxlod geometry");
    }

    out = std::move(parsed);
    return true;
}

} // namespace Binax
