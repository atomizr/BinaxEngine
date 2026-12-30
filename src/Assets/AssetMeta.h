#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

namespace Binax {

// Stable, human-readable 128-bit identifier.  Asset references in projects,
// metadata and runtime APIs use this value; paths are only used to locate the
// source file named by a metadata sidecar.
using AssetGuid = std::string;
inline constexpr const char* kAssetMetaExtension = ".bxmeta";
inline constexpr const char* kAssetProjectExtension = ".bxproj";
inline constexpr int kAssetMetaVersion = 1;

bool IsValidAssetGuid(std::string_view guid);
AssetGuid GenerateAssetGuid();
uint64_t HashBytes64(const void* data, size_t size, uint64_t seed = 1469598103934665603ull);

enum class AssetType
{
    Unknown = 0,
    Texture,
    Model,
    Audio,
    Material,
    Scene,
    Shader,
    Script,
    Prefab,
    Lod,
    InputMap,
    Other
};

const char* AssetTypeName(AssetType type);
AssetType AssetTypeFromName(std::string_view name);
AssetType AssetTypeFromExtension(std::string_view extension);
bool IsImportableAssetType(AssetType type);

enum class TextureWrap { Repeat = 0, Clamp, Mirror };
enum class TextureFilter { Linear = 0, Nearest };

// Import settings live in <source>.bxmeta.  The cache key includes this whole
// structure, so changing a setting never reuses an artifact produced with a
// different configuration.
struct TextureImportSettings
{
    bool sRGB = true;
    bool flipY = true;
    bool generateMipmaps = true;
    int maxSize = 0;                    // 0 = keep source dimensions
    TextureWrap wrapU = TextureWrap::Repeat;
    TextureWrap wrapV = TextureWrap::Repeat;
    TextureFilter filter = TextureFilter::Linear;
};

struct ModelImportSettings
{
    float scale = 1.0f;
    bool triangulate = true;
    bool generateNormals = true;
    bool generateTangents = false;
    bool joinIdenticalVertices = true;
    bool limitBoneWeights = true;
    bool importAnimations = true;
    bool importSkeleton = true;
};

struct AudioImportSettings
{
    float gain = 1.0f;
    float pitch = 1.0f;
    bool loop = false;
    bool stream = false;
};

struct AssetMeta
{
    std::string format = "bxmeta";
    int version = kAssetMetaVersion;
    AssetGuid guid;
    AssetType type = AssetType::Unknown;
    std::string importer;
    int importerVersion = 1;
    std::string source;                 // project-relative, forward slashes
    TextureImportSettings texture;
    ModelImportSettings model;
    AudioImportSettings audio;
    std::vector<AssetGuid> dependencies;

    // Sidecar location is derived rather than stored, so moving a source and
    // its sidecar together cannot leave a stale absolute path behind.
    static std::filesystem::path MetaPathFor(const std::filesystem::path& sourcePath);

    nlohmann::json SettingsToJson() const;
    nlohmann::json ToJson() const;
    static bool FromJson(const nlohmann::json& json, AssetMeta& out, std::string& error);
    static bool Load(const std::filesystem::path& path, AssetMeta& out, std::string& error);
    bool Save(const std::filesystem::path& path, std::string& error) const;

    // Hash of importer identity/version and settings only (not source text).
    std::string SettingsHash() const;
    std::string CacheKey(uint64_t sourceHash) const;
};

} // namespace Binax
