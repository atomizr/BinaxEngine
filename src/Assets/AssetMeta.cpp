#include "Assets/AssetMeta.h"

#include "Utils/Paths.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <iomanip>
#include <random>
#include <sstream>

namespace Binax {

namespace {

std::string Lower(std::string_view value)
{
    std::string out(value);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return out;
}

std::string Hex64(uint64_t value)
{
    std::ostringstream out;
    out << std::hex << std::setfill('0') << std::setw(16) << value;
    return out.str();
}

const TextureImportSettings* TextureSettingsOrNull(const AssetMeta& meta)
{
    return meta.type == AssetType::Texture ? &meta.texture : nullptr;
}

const ModelImportSettings* ModelSettingsOrNull(const AssetMeta& meta)
{
    return meta.type == AssetType::Model ? &meta.model : nullptr;
}

const AudioImportSettings* AudioSettingsOrNull(const AssetMeta& meta)
{
    return meta.type == AssetType::Audio ? &meta.audio : nullptr;
}

const char* WrapName(TextureWrap wrap)
{
    switch (wrap)
    {
    case TextureWrap::Clamp: return "clamp";
    case TextureWrap::Mirror: return "mirror";
    default: return "repeat";
    }
}

TextureWrap WrapFromName(const std::string& value)
{
    if (value == "clamp") return TextureWrap::Clamp;
    if (value == "mirror") return TextureWrap::Mirror;
    return TextureWrap::Repeat;
}

const char* FilterName(TextureFilter filter)
{
    return filter == TextureFilter::Nearest ? "nearest" : "linear";
}

const char* DefaultImporter(AssetType type)
{
    switch (type)
    {
    case AssetType::Texture: return "binax.texture.stb";
    case AssetType::Model: return "binax.model.assimp";
    case AssetType::Audio: return "binax.audio.wav";
    case AssetType::Material: return "binax.material.json";
    case AssetType::Scene: return "binax.scene.json";
    case AssetType::Prefab: return "binax.prefab.json";
    case AssetType::Lod: return "binax.lod.binary";
    case AssetType::InputMap: return "binax.input.json";
    case AssetType::Shader: return "binax.shader.glsl";
    case AssetType::Script: return "binax.script.lua";
    default: return "binax.raw";
    }
}

} // namespace

bool IsValidAssetGuid(std::string_view guid)
{
    if (guid.size() != 32)
        return false;
    return std::all_of(guid.begin(), guid.end(), [](unsigned char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    });
}

AssetGuid GenerateAssetGuid()
{
    std::random_device rd;
    std::array<uint32_t, 4> words{};
    for (uint32_t& word : words)
        word = static_cast<uint32_t>(rd());

    // RFC 4122 variant/version bits make the id easy to recognize in logs and
    // avoid collision with UUID-shaped values from external tools.
    words[1] = (words[1] & 0xFFFF0FFFu) | 0x00004000u;
    words[2] = (words[2] & 0x3FFFFFFFu) | 0x80000000u;

    std::ostringstream out;
    out << std::hex << std::nouppercase << std::setfill('0')
        << std::setw(8) << words[0]
        << std::setw(8) << words[1]
        << std::setw(8) << words[2]
        << std::setw(8) << words[3];
    return out.str();
}

uint64_t HashBytes64(const void* data, size_t size, uint64_t seed)
{
    const auto* bytes = static_cast<const unsigned char*>(data);
    uint64_t hash = seed;
    for (size_t i = 0; i < size; ++i)
    {
        hash ^= bytes[i];
        hash *= 1099511628211ull;
    }
    return hash;
}

const char* AssetTypeName(AssetType type)
{
    switch (type)
    {
    case AssetType::Texture:  return "texture";
    case AssetType::Model:    return "model";
    case AssetType::Audio:    return "audio";
    case AssetType::Material: return "material";
    case AssetType::Scene:    return "scene";
    case AssetType::Shader:   return "shader";
    case AssetType::Script:   return "script";
    case AssetType::Prefab:   return "prefab";
    case AssetType::Lod:      return "lod";
    case AssetType::InputMap: return "inputmap";
    case AssetType::Other:    return "other";
    default:                  return "unknown";
    }
}

AssetType AssetTypeFromName(std::string_view name)
{
    const std::string value = Lower(name);
    if (value == "texture" || value == "image") return AssetType::Texture;
    if (value == "model" || value == "mesh") return AssetType::Model;
    if (value == "audio" || value == "sound") return AssetType::Audio;
    if (value == "material") return AssetType::Material;
    if (value == "scene" || value == "level") return AssetType::Scene;
    if (value == "shader") return AssetType::Shader;
    if (value == "script") return AssetType::Script;
    if (value == "prefab") return AssetType::Prefab;
    if (value == "lod") return AssetType::Lod;
    if (value == "inputmap" || value == "input") return AssetType::InputMap;
    if (value == "other" || value == "raw" || value == "file") return AssetType::Other;
    return AssetType::Unknown;
}

AssetType AssetTypeFromExtension(std::string_view extension)
{
    std::string ext = Lower(extension);
    if (!ext.empty() && ext.front() != '.')
        ext.insert(ext.begin(), '.');

    static const std::array<const char*, 14> textures = {
        ".png", ".jpg", ".jpeg", ".tga", ".bmp", ".psd", ".gif",
        ".hdr", ".pic", ".pnm", ".webp", ".tif", ".tiff", ".exr"};
    static const std::array<const char*, 10> models = {
        ".fbx", ".obj", ".gltf", ".glb", ".dae", ".3ds", ".stl",
        ".ply", ".blend", ".x"};
    static const std::array<const char*, 5> audio = {
        ".wav", ".ogg", ".mp3", ".flac", ".aiff"};

    for (const char* item : textures) if (ext == item) return AssetType::Texture;
    for (const char* item : models) if (ext == item) return AssetType::Model;
    for (const char* item : audio) if (ext == item) return AssetType::Audio;

    if (ext == ".bxmat") return AssetType::Material;
    if (ext == ".bxlvl") return AssetType::Scene;
    if (ext == ".bxprefab") return AssetType::Prefab;
    if (ext == ".bxlod") return AssetType::Lod;
    if (ext == ".bxinput") return AssetType::InputMap;
    if (ext == ".lua") return AssetType::Script;
    if (ext == ".vert" || ext == ".frag" || ext == ".comp" ||
        ext == ".geom" || ext == ".glsl") return AssetType::Shader;
    return AssetType::Other;
}

bool IsImportableAssetType(AssetType type)
{
    return type == AssetType::Texture || type == AssetType::Model ||
           type == AssetType::Audio || type == AssetType::Other;
}

std::filesystem::path AssetMeta::MetaPathFor(const std::filesystem::path& sourcePath)
{
    std::filesystem::path path = sourcePath;
    path += kAssetMetaExtension;
    return path;
}

nlohmann::json AssetMeta::SettingsToJson() const
{
    nlohmann::json j;
    if (const auto* s = TextureSettingsOrNull(*this))
    {
        j = {
            {"sRGB", s->sRGB},
            {"flipY", s->flipY},
            {"generateMipmaps", s->generateMipmaps},
            {"maxSize", s->maxSize},
            {"wrapU", WrapName(s->wrapU)},
            {"wrapV", WrapName(s->wrapV)},
            {"filter", FilterName(s->filter)}
        };
    }
    else if (const auto* s = ModelSettingsOrNull(*this))
    {
        j = {
            {"scale", s->scale},
            {"triangulate", s->triangulate},
            {"generateNormals", s->generateNormals},
            {"generateTangents", s->generateTangents},
            {"joinIdenticalVertices", s->joinIdenticalVertices},
            {"limitBoneWeights", s->limitBoneWeights},
            {"importAnimations", s->importAnimations},
            {"importSkeleton", s->importSkeleton}
        };
    }
    else if (const auto* s = AudioSettingsOrNull(*this))
    {
        j = {
            {"gain", s->gain},
            {"pitch", s->pitch},
            {"loop", s->loop},
            {"stream", s->stream}
        };
    }
    else
    {
        j = nlohmann::json::object();
    }
    return j;
}

nlohmann::json AssetMeta::ToJson() const
{
    nlohmann::json j;
    j["format"] = format;
    j["version"] = version;
    j["guid"] = guid;
    j["type"] = AssetTypeName(type);
    j["importer"] = importer;
    j["importerVersion"] = importerVersion;
    j["source"] = source;
    j["importSettings"] = SettingsToJson();
    j["dependencies"] = dependencies;
    return j;
}

bool AssetMeta::FromJson(const nlohmann::json& json, AssetMeta& out, std::string& error)
{
    auto fail = [&](const std::string& message) {
        error = message;
        return false;
    };

    if (!json.is_object())
        return fail("metadata root must be a JSON object");
    if (json.value("format", std::string{}) != "bxmeta")
        return fail("not a .bxmeta document (format must be 'bxmeta')");
    const int version = json.value("version", 0);
    if (version != kAssetMetaVersion)
        return fail("unsupported .bxmeta version " + std::to_string(version) +
                    " (expected " + std::to_string(kAssetMetaVersion) + ")");

    AssetMeta parsed;
    parsed.version = version;
    parsed.guid = json.value("guid", std::string{});
    if (!IsValidAssetGuid(parsed.guid))
        return fail("invalid GUID '" + parsed.guid + "' (expected 32 lowercase hex digits)");
    parsed.type = AssetTypeFromName(json.value("type", std::string{}));
    if (parsed.type == AssetType::Unknown)
        return fail("unknown asset type '" + json.value("type", std::string{}) + "'");
    parsed.source = json.value("source", std::string{});
    if (parsed.source.empty())
        return fail("asset source path is empty");
    parsed.importer = json.value("importer", std::string{DefaultImporter(parsed.type)});
    parsed.importerVersion = std::max(1, json.value("importerVersion", 1));

    if (json.contains("dependencies"))
    {
        if (!json["dependencies"].is_array())
            return fail("'dependencies' must be an array of GUIDs");
        for (const auto& dep : json["dependencies"])
        {
            if (!dep.is_string() || !IsValidAssetGuid(dep.get<std::string>()))
                return fail("dependency entry is not a valid asset GUID");
            const AssetGuid id = dep.get<AssetGuid>();
            if (std::find(parsed.dependencies.begin(), parsed.dependencies.end(), id) ==
                parsed.dependencies.end())
                parsed.dependencies.push_back(id);
        }
    }

    const nlohmann::json s = json.value("importSettings", nlohmann::json::object());
    if (!s.is_object())
        return fail("'importSettings' must be an object");

    if (parsed.type == AssetType::Texture)
    {
        parsed.texture.sRGB = s.value("sRGB", true);
        parsed.texture.flipY = s.value("flipY", true);
        parsed.texture.generateMipmaps = s.value("generateMipmaps", true);
        parsed.texture.maxSize = s.value("maxSize", 0);
        if (parsed.texture.maxSize < 0 || parsed.texture.maxSize > 32768)
            return fail("texture importSettings.maxSize must be in [0, 32768]");
        parsed.texture.wrapU = WrapFromName(s.value("wrapU", std::string("repeat")));
        parsed.texture.wrapV = WrapFromName(s.value("wrapV", std::string("repeat")));
        parsed.texture.filter = s.value("filter", std::string("linear")) == "nearest"
                                    ? TextureFilter::Nearest
                                    : TextureFilter::Linear;
    }
    else if (parsed.type == AssetType::Model)
    {
        parsed.model.scale = s.value("scale", 1.0f);
        if (!(parsed.model.scale > 0.0f) || parsed.model.scale > 100000.0f)
            return fail("model importSettings.scale must be in (0, 100000]");
        parsed.model.triangulate = s.value("triangulate", true);
        parsed.model.generateNormals = s.value("generateNormals", true);
        parsed.model.generateTangents = s.value("generateTangents", false);
        parsed.model.joinIdenticalVertices = s.value("joinIdenticalVertices", true);
        parsed.model.limitBoneWeights = s.value("limitBoneWeights", true);
        parsed.model.importAnimations = s.value("importAnimations", true);
        parsed.model.importSkeleton = s.value("importSkeleton", true);
    }
    else if (parsed.type == AssetType::Audio)
    {
        parsed.audio.gain = s.value("gain", 1.0f);
        parsed.audio.pitch = s.value("pitch", 1.0f);
        if (parsed.audio.gain < 0.0f || parsed.audio.gain > 16.0f ||
            parsed.audio.pitch < 0.05f || parsed.audio.pitch > 8.0f)
            return fail("audio importSettings gain/pitch are out of range");
        parsed.audio.loop = s.value("loop", false);
        parsed.audio.stream = s.value("stream", false);
    }

    out = std::move(parsed);
    return true;
}

bool AssetMeta::Load(const std::filesystem::path& path, AssetMeta& out, std::string& error)
{
    std::ifstream file(Paths::FromUtf8(Paths::ToUtf8(path)));
    if (!file.is_open())
    {
        error = "cannot open metadata file '" + Paths::ToUtf8(path) + "'";
        return false;
    }
    try
    {
        nlohmann::json json;
        file >> json;
        return FromJson(json, out, error);
    }
    catch (const std::exception& e)
    {
        error = std::string("metadata JSON parse error: ") + e.what();
        return false;
    }
}

bool AssetMeta::Save(const std::filesystem::path& path, std::string& error) const
{
    std::error_code ec;
    if (path.has_parent_path())
        std::filesystem::create_directories(path.parent_path(), ec);
    std::ofstream file(Paths::FromUtf8(Paths::ToUtf8(path)), std::ios::trunc);
    if (!file.is_open())
    {
        error = "cannot write metadata file '" + Paths::ToUtf8(path) + "'";
        return false;
    }
    try
    {
        file << ToJson().dump(2) << '\n';
    }
    catch (const std::exception& e)
    {
        error = std::string("cannot serialize metadata: ") + e.what();
        return false;
    }
    file.flush();
    if (!file.good())
    {
        error = "failed while writing metadata file '" + Paths::ToUtf8(path) + "'";
        return false;
    }
    return true;
}

std::string AssetMeta::SettingsHash() const
{
    nlohmann::json j = {
        {"type", AssetTypeName(type)},
        {"importer", importer},
        {"importerVersion", importerVersion},
        {"settings", SettingsToJson()}
    };
    const std::string text = j.dump();
    return Hex64(HashBytes64(text.data(), text.size()));
}

std::string AssetMeta::CacheKey(uint64_t sourceHash) const
{
    return Hex64(sourceHash) + "-" + SettingsHash();
}

} // namespace Binax
