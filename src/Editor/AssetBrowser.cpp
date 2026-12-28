#include <glad/glad.h>
#include "Editor/AssetBrowser.h"
#include "Editor/EditorUI.h"
#include "ECS/Components/Transform.h"
#include "ECS/Components/MeshComponent.h"
#include "ECS/Components/MaterialComponent.h"
#include "ECS/Components/NameComponent.h"
#include "ECS/Components/EntityFlags.h"
#include "ECS/Components/ScriptComponent.h"
#include "ECS/Components/AudioSourceComponent.h"
#include "ECS/Components/AnimatorComponent.h"
#include "ECS/Components/ParentComponent.h"
#include "Renderer/MaterialLibrary.h"
#include "Renderer/MeshLibrary.h"
#include "Renderer/AnimationClip.h"
#include "Renderer/Skeleton.h"
#include "Serialization/MaterialSerializer.h"
#include "Serialization/MeshCache.h"
#include "Utils/AssetPaths.h"
#include "Utils/FileIO.h"
#include "Utils/Log.h"
#include "Utils/Paths.h"

#include <imgui.h>
#include <imgui_internal.h>
#include "imgui_notify.h"
#include <glm/gtc/matrix_transform.hpp>
#include <nlohmann/json.hpp>
#include <stb/stb_image.h>

#include <algorithm>
#include <cmath>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace Binax {
namespace {

namespace fs = std::filesystem;

constexpr const char* kAssetPayload = "BINAX_ASSET";

enum class AssetKind : int
{
    Unknown = 0,
    Folder,
    Mesh,
    Model,
    Material,
    Texture,
    Script,
    Audio,
    Animation,
    Skeleton,
    Prefab,
    LodAsset,
    InputMap,
    Other
};

enum AssetCategory : int
{
    CatAll = 0,
    CatModels,
    CatMaterials,
    CatTextures,
    CatScripts,
    CatAudio,
    CatAnimations,
    CatPrefabs,
    CatLods,
    CatInputMaps,
    CatOther,
    CatCount
};

const char* const kCategoryNames[CatCount] = {
    "All assets", "Models", "Materials", "Textures",
    "Scripts", "Audio", "Animations", "Prefabs", "LODs", "Input Maps", "Other"
};

struct AssetEntry
{
    std::string Name;
    std::string FullPath;
    std::string RelPath;
    std::string Extension;
    AssetKind    Kind  = AssetKind::Unknown;
    bool         Folder = false;
    std::uintmax_t Size = 0;
};

struct AssetDragPayload
{
    int  Kind = 0;
    char Path[520] = {};
    char Name[160] = {};
};

struct PreviewTriangle
{
    float X1 = 0.0f, Y1 = 0.0f;
    float X2 = 0.0f, Y2 = 0.0f;
    float X3 = 0.0f, Y3 = 0.0f;
    float Depth = 0.0f;
    float Shade = 1.0f;
};

struct ThumbData
{
    bool   Attempted = false;
    bool   Ok        = false;
    GLuint Texture   = 0;
    int    Width     = 0;
    int    Height    = 0;
    std::vector<PreviewTriangle> Triangles;
    std::vector<float> Waveform;
    std::string Meta;
};

std::string ToLower(std::string s)
{
    for (char& c : s)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string ExtensionLower(const fs::path& p)
{
    return ToLower(Paths::ToUtf8(p.extension()));
}

AssetKind KindFromExtension(const std::string& ext)
{
    if (ext == ".bxmesh") return AssetKind::Mesh;
    if (ext == ".fbx" || ext == ".obj" || ext == ".gltf" || ext == ".glb" ||
        ext == ".dae" || ext == ".3ds" || ext == ".stl" || ext == ".ply" ||
        ext == ".blend" || ext == ".x")
        return AssetKind::Model;
    if (ext == ".bxmat") return AssetKind::Material;
    if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".tga" ||
        ext == ".bmp" || ext == ".psd" || ext == ".gif" || ext == ".hdr" ||
        ext == ".pic" || ext == ".pnm")
        return AssetKind::Texture;
    if (ext == ".lua") return AssetKind::Script;
    if (ext == ".wav" || ext == ".ogg" || ext == ".mp3" || ext == ".flac")
        return AssetKind::Audio;
    if (ext == ".bxanim") return AssetKind::Animation;
    if (ext == ".bxskel") return AssetKind::Skeleton;
    if (ext == ".bxprefab") return AssetKind::Prefab;
    if (ext == ".bxlod") return AssetKind::LodAsset;
    if (ext == ".bxinput") return AssetKind::InputMap;
    if (ext == ".bxlvl" || ext == ".bxdata" || ext == ".vert" ||
        ext == ".frag" || ext == ".comp" || ext == ".geom" || ext == ".glsl")
        return AssetKind::Other;
    return AssetKind::Unknown;
}

int CategoryForKind(AssetKind kind)
{
    switch (kind)
    {
    case AssetKind::Mesh:
    case AssetKind::Model:     return CatModels;
    case AssetKind::Material:  return CatMaterials;
    case AssetKind::Texture:   return CatTextures;
    case AssetKind::Script:    return CatScripts;
    case AssetKind::Audio:     return CatAudio;
    case AssetKind::Animation: return CatAnimations;
    case AssetKind::Prefab:    return CatPrefabs;
    case AssetKind::LodAsset:  return CatLods;
    case AssetKind::InputMap:  return CatInputMaps;
    default:                   return CatOther;
    }
}

const char* KindLabel(AssetKind kind)
{
    switch (kind)
    {
    case AssetKind::Folder:    return "FOLDER";
    case AssetKind::Mesh:      return "MESH";
    case AssetKind::Model:     return "MODEL";
    case AssetKind::Material:  return "MATERIAL";
    case AssetKind::Texture:   return "TEXTURE";
    case AssetKind::Script:    return "LUA";
    case AssetKind::Audio:     return "AUDIO";
    case AssetKind::Animation: return "ANIMATION";
    case AssetKind::Skeleton:  return "SKELETON";
    case AssetKind::Prefab:    return "PREFAB";
    case AssetKind::LodAsset:  return "LOD";
    case AssetKind::InputMap:  return "INPUT";
    case AssetKind::Other:     return "FILE";
    default:                   return "FILE";
    }
}

const char* KindLongName(AssetKind kind)
{
    switch (kind)
    {
    case AssetKind::Folder:    return "Folder";
    case AssetKind::Mesh:      return "Mesh (bxmesh)";
    case AssetKind::Model:     return "Model source";
    case AssetKind::Material:  return "Material";
    case AssetKind::Texture:   return "Texture";
    case AssetKind::Script:    return "Lua script";
    case AssetKind::Audio:     return "Audio clip";
    case AssetKind::Animation: return "Animation clip";
    case AssetKind::Skeleton:  return "Skeleton";
    case AssetKind::Prefab:    return "Prefab (.bxprefab)";
    case AssetKind::LodAsset:  return "LOD chain (.bxlod)";
    case AssetKind::InputMap:  return "Input map (.bxinput)";
    case AssetKind::Other:     return "Other asset";
    default:                   return "File";
    }
}

std::string FileSizeLabel(std::uintmax_t bytes)
{
    char buf[64] = {};
    if (bytes < 1024)
        std::snprintf(buf, sizeof(buf), "%llu B",
                      static_cast<unsigned long long>(bytes));
    else if (bytes < 1024ull * 1024ull)
        std::snprintf(buf, sizeof(buf), "%.1f KB", (double)bytes / 1024.0);
    else
        std::snprintf(buf, sizeof(buf), "%.1f MB",
                      (double)bytes / (1024.0 * 1024.0));
    return buf;
}

std::string Ellipsize(const std::string& text, float maxWidth)
{
    if (maxWidth <= 0.0f || ImGui::CalcTextSize(text.c_str()).x <= maxWidth)
        return text;

    std::string out = text;
    while (!out.empty() &&
           ImGui::CalcTextSize((out + "...").c_str()).x > maxWidth)
    {
        out.pop_back();
        while (!out.empty() &&
               (static_cast<unsigned char>(out.back()) & 0xC0) == 0x80)
            out.pop_back();
    }
    return out + "...";
}

bool IsHiddenName(const fs::path& p)
{
    const std::string name = Paths::ToUtf8(p.filename());
    return !name.empty() && name.front() == '.';
}

std::string PathKey(const fs::path& p)
{
    return Paths::ToUtf8(p.lexically_normal());
}

std::string RelativeToRoot(const fs::path& p, const fs::path& root)
{
    std::error_code ec;
    const fs::path rel = fs::relative(p, root, ec);
    if (ec || rel.empty())
        return Paths::ToUtf8(p.filename());

    for (const fs::path& part : rel)
        if (part == "..")
            return Paths::ToUtf8(p.filename());

    std::string s = Paths::ToUtf8(rel);
    std::replace(s.begin(), s.end(), '\\', '/');
    return s;
}

// Path stored in components/materials. Prefer a path relative to the game's
// working directory so the scene stays portable, just like the existing
// resource paths. Fall back to the absolute UTF-8 path when outside.
std::string StoredPathFor(const std::string& fullUtf8)
{
    const fs::path full = Paths::FromUtf8(fullUtf8);
    std::error_code ec;

    std::vector<fs::path> bases;
    const fs::path cwd = fs::current_path(ec);
    if (!ec) bases.push_back(cwd);
    const fs::path exe = Paths::GetExecutableDir();
    if (!exe.empty()) bases.push_back(exe);

    for (const fs::path& base : bases)
    {
        const fs::path rel = fs::relative(full, base, ec);
        if (ec || rel.empty())
            continue;
        bool hasParent = false;
        for (const fs::path& part : rel)
            if (part == "..") { hasParent = true; break; }
        if (hasParent)
            continue;

        std::string s = Paths::ToUtf8(rel);
        std::replace(s.begin(), s.end(), '\\', '/');
        return s;
    }
    return fullUtf8;
}

void CollectDirect(const fs::path& dir, const fs::path& root,
                   std::vector<AssetEntry>& out)
{
    std::error_code ec;
    fs::directory_iterator it(dir, ec), end;
    for (; !ec && it != end; it.increment(ec))
    {
        const fs::directory_entry& de = *it;
        const fs::path p = de.path();
        if (IsHiddenName(p))
            continue;

        std::error_code e2;
        if (de.is_directory(e2) && !e2)
        {
            AssetEntry e;
            e.Name = Paths::ToUtf8(p.filename());
            e.FullPath = PathKey(p);
            e.RelPath = RelativeToRoot(p, root);
            e.Kind = AssetKind::Folder;
            e.Folder = true;
            out.push_back(std::move(e));
            continue;
        }
        if (!de.is_regular_file(e2) || e2)
            continue;

        const std::string ext = ExtensionLower(p);
        const AssetKind kind = KindFromExtension(ext);
        if (kind == AssetKind::Unknown)
            continue;

        AssetEntry e;
        e.Name = Paths::ToUtf8(p.filename());
        e.FullPath = PathKey(p);
        e.RelPath = RelativeToRoot(p, root);
        e.Extension = ext;
        e.Kind = kind;
        e.Size = de.file_size(e2);
        if (e2) e.Size = 0;
        out.push_back(std::move(e));
    }
}

void CollectRecursive(const fs::path& dir, const fs::path& root,
                      std::vector<AssetEntry>& out)
{
    std::error_code ec;
    fs::recursive_directory_iterator it(
        dir, fs::directory_options::skip_permission_denied, ec), end;
    for (; !ec && it != end; it.increment(ec))
    {
        const fs::directory_entry& de = *it;
        const fs::path p = de.path();
        if (IsHiddenName(p))
        {
            std::error_code e2;
            if (de.is_directory(e2) && !e2)
                it.disable_recursion_pending();
            continue;
        }

        std::error_code e2;
        if (!de.is_regular_file(e2) || e2)
            continue;

        const std::string ext = ExtensionLower(p);
        const AssetKind kind = KindFromExtension(ext);
        if (kind == AssetKind::Unknown)
            continue;

        AssetEntry e;
        e.Name = Paths::ToUtf8(p.filename());
        e.FullPath = PathKey(p);
        e.RelPath = RelativeToRoot(p, root);
        e.Extension = ext;
        e.Kind = kind;
        e.Size = de.file_size(e2);
        if (e2) e.Size = 0;
        out.push_back(std::move(e));
    }
}

void SortEntries(std::vector<AssetEntry>& entries)
{
    std::sort(entries.begin(), entries.end(),
              [](const AssetEntry& a, const AssetEntry& b)
    {
        if (a.Folder != b.Folder)
            return a.Folder;
        const std::string an = ToLower(a.Name);
        const std::string bn = ToLower(b.Name);
        if (an != bn) return an < bn;
        return a.FullPath < b.FullPath;
    });
}

} // namespace

struct AssetBrowserState
{
    bool Inited = false;
    bool Visible = true;

    fs::path Root;
    fs::path CurrentDir;
    std::vector<fs::path> BackStack;
    std::vector<fs::path> ForwardStack;

    std::vector<AssetEntry> Entries;
    std::string ViewKey;

    char SearchBuf[128] = {};
    std::string SearchLower;
    std::string SelectedPath;
    int   Category = CatAll;
    float ThumbSize = 108.0f;
    float ScrollToTop = 0.0f;
    bool  RequestScrollToTop = false;

    std::unordered_map<std::string, ThumbData> Thumbs;
    int LoadsThisFrame = 0;
};

namespace {

GLuint UploadThumbnailTexture(const unsigned char* rgba, int w, int h)
{
    if (!rgba || w <= 0 || h <= 0)
        return 0;

    GLint prevActive = GL_TEXTURE0;
    glGetIntegerv(GL_ACTIVE_TEXTURE, &prevActive);
    glActiveTexture(GL_TEXTURE0);
    GLint prevTex = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &prevTex);

    GLuint id = 0;
    glGenTextures(1, &id);
    glBindTexture(GL_TEXTURE_2D, id);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, rgba);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glBindTexture(GL_TEXTURE_2D, (GLuint)prevTex);
    glActiveTexture((GLenum)prevActive);
    return id;
}

bool LoadTexturePreview(const std::string& fullPath, int maxSize,
                        std::vector<unsigned char>& out, int& outW, int& outH,
                        int& origW, int& origH)
{
    std::FILE* f = OpenFileUtf8(Paths::Resolve(fullPath));
    if (!f)
        return false;

    stbi_set_flip_vertically_on_load(0);
    int sw = 0, sh = 0, comp = 0;
    unsigned char* data = stbi_load_from_file(f, &sw, &sh, &comp, 4);
    std::fclose(f);
    if (!data || sw <= 0 || sh <= 0)
    {
        if (data) stbi_image_free(data);
        return false;
    }

    origW = sw;
    origH = sh;
    const int scale = std::max(sw, sh);
    if (scale <= maxSize)
    {
        outW = sw;
        outH = sh;
        out.assign(data, data + (size_t)sw * (size_t)sh * 4u);
        stbi_image_free(data);
        return true;
    }

    outW = std::max(1, (int)std::lround((double)sw * (double)maxSize / scale));
    outH = std::max(1, (int)std::lround((double)sh * (double)maxSize / scale));
    out.assign((size_t)outW * (size_t)outH * 4u, 0);

    // Box-filter downscale. This keeps big (2K-8K) source textures cheap to
    // decode/upload for the browser and gives clean thumbnails.
    for (int ty = 0; ty < outH; ++ty)
    {
        const int sy0 = (int)((long long)ty * sh / outH);
        const int sy1 = std::max(sy0 + 1, (int)((long long)(ty + 1) * sh / outH));
        for (int tx = 0; tx < outW; ++tx)
        {
            const int sx0 = (int)((long long)tx * sw / outW);
            const int sx1 = std::max(sx0 + 1, (int)((long long)(tx + 1) * sw / outW));
            std::uint64_t sum[4] = { 0, 0, 0, 0 };
            for (int sy = sy0; sy < sy1 && sy < sh; ++sy)
            {
                const unsigned char* row = data + ((size_t)sy * sw + sx0) * 4u;
                for (int sx = sx0; sx < sx1 && sx < sw; ++sx, row += 4)
                {
                    sum[0] += row[0]; sum[1] += row[1];
                    sum[2] += row[2]; sum[3] += row[3];
                }
            }
            const std::uint64_t count =
                (std::uint64_t)std::max(1, sx1 - sx0) *
                (std::uint64_t)std::max(1, sy1 - sy0);
            unsigned char* dst = out.data() + ((size_t)ty * outW + tx) * 4u;
            for (int c = 0; c < 4; ++c)
                dst[c] = (unsigned char)(sum[c] / std::max<std::uint64_t>(1, count));
        }
    }
    stbi_image_free(data);
    return true;
}

float JsonNumber(const nlohmann::json& j, const char* key, float def)
{
    if (!j.is_object() || !j.contains(key))
        return def;
    const auto& v = j.at(key);
    return v.is_number() ? v.get<float>() : def;
}

bool BuildMaterialPreview(const std::string& fullPath,
                          std::vector<unsigned char>& rgba,
                          std::string& meta)
{
    std::ifstream file(Paths::FromUtf8(fullPath));
    if (!file.is_open())
        return false;
    nlohmann::json j;
    try { file >> j; }
    catch (...) { return false; }
    if (!j.is_object())
        return false;

    glm::vec3 albedo(0.8f, 0.8f, 0.8f);
    if (j.contains("albedo") && j["albedo"].is_array() && j["albedo"].size() >= 3)
    {
        albedo.x = j["albedo"][0].get<float>();
        albedo.y = j["albedo"][1].get<float>();
        albedo.z = j["albedo"][2].get<float>();
    }
    albedo = glm::clamp(albedo, glm::vec3(0.0f), glm::vec3(1.0f));
    const float roughness = glm::clamp(JsonNumber(j, "roughness", 0.5f), 0.04f, 1.0f);
    const float metallic  = glm::clamp(JsonNumber(j, "metallic", 0.0f), 0.0f, 1.0f);
    const float emissive  = glm::clamp(JsonNumber(j, "emissive", 0.0f), 0.0f, 10.0f);

    constexpr int kSize = 128;
    rgba.assign((size_t)kSize * kSize * 4u, 0);
    const glm::vec3 light = glm::normalize(glm::vec3(-0.42f, 0.58f, 0.70f));
    const glm::vec3 view(0.0f, 0.0f, 1.0f);
    const glm::vec3 half = glm::normalize(light + view);
    const float specExp = 4.0f + 180.0f * std::pow(1.0f - roughness, 3.0f);

    for (int y = 0; y < kSize; ++y)
    {
        for (int x = 0; x < kSize; ++x)
        {
            const float nx = 2.0f * ((x + 0.5f) / kSize) - 1.0f;
            const float ny = 1.0f - 2.0f * ((y + 0.5f) / kSize);
            const float r2 = nx * nx + ny * ny;
            if (r2 >= 1.0f)
                continue;

            const float nz = std::sqrt(std::max(0.0f, 1.0f - r2));
            const glm::vec3 n(nx, ny, nz);
            const float ndl = std::max(glm::dot(n, light), 0.0f);
            const float fresnel = std::pow(1.0f - nz, 3.0f);

            glm::vec3 col = albedo * (0.20f + 0.80f * ndl);
            col *= (1.0f - metallic * 0.55f);
            col += glm::mix(glm::vec3(0.12f, 0.16f, 0.24f), albedo, metallic) *
                   (0.25f + 0.5f * metallic) * (1.0f - roughness * 0.75f) *
                   fresnel;
            const float spec = std::pow(std::max(glm::dot(n, half), 0.0f), specExp) *
                               (0.10f + 0.95f * (1.0f - roughness));
            col += glm::mix(glm::vec3(1.0f), albedo, metallic) * spec;
            col += albedo * emissive * 0.35f;
            col = glm::clamp(col, glm::vec3(0.0f), glm::vec3(1.0f));
            col = glm::pow(col, glm::vec3(1.0f / 2.2f));

            const float aa = glm::clamp((1.0f - std::sqrt(r2)) * (kSize * 0.5f),
                                        0.0f, 1.0f);
            unsigned char* px = &rgba[((size_t)y * kSize + x) * 4u];
            px[0] = (unsigned char)(col.x * 255.0f);
            px[1] = (unsigned char)(col.y * 255.0f);
            px[2] = (unsigned char)(col.z * 255.0f);
            px[3] = (unsigned char)(aa * 255.0f);
        }
    }

    char metaBuf[160] = {};
    std::snprintf(metaBuf, sizeof(metaBuf), "roughness %.2f  metallic %.2f",
                  roughness, metallic);
    meta = metaBuf;
    return true;
}

bool BuildMeshPreview(const std::string& fullPath,
                      std::vector<PreviewTriangle>& out, std::string& meta)
{
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    if (!MeshCache::Load(Paths::Resolve(fullPath), vertices, indices) ||
        vertices.empty() || indices.size() < 3)
        return false;

    const size_t triCount = indices.size() / 3;
    const size_t maxTris = 420;
    const size_t step = std::max<size_t>(1, triCount / maxTris);

    const glm::mat4 rotM = glm::rotate(glm::mat4(1.0f), glm::radians(22.0f),
                                       glm::vec3(1.0f, 0.0f, 0.0f)) *
                           glm::rotate(glm::mat4(1.0f), glm::radians(-38.0f),
                                       glm::vec3(0.0f, 1.0f, 0.0f));
    const glm::mat3 rot(rotM);
    const glm::vec3 light = glm::normalize(glm::vec3(0.35f, 0.75f, 0.55f));

    struct RawTri { float x[3], y[3], z; float shade; };
    std::vector<RawTri> raw;
    raw.reserve(std::min(maxTris + 1, triCount));
    float minX = 1e30f, maxX = -1e30f, minY = 1e30f, maxY = -1e30f;

    for (size_t t = 0; t < triCount; t += step)
    {
        const uint32_t i0 = indices[t * 3 + 0];
        const uint32_t i1 = indices[t * 3 + 1];
        const uint32_t i2 = indices[t * 3 + 2];
        if (i0 >= vertices.size() || i1 >= vertices.size() || i2 >= vertices.size())
            continue;
        const glm::vec3 p0 = vertices[i0].Position;
        const glm::vec3 p1 = vertices[i1].Position;
        const glm::vec3 p2 = vertices[i2].Position;
        const glm::vec3 nrm = glm::normalize(glm::cross(p1 - p0, p2 - p0) +
                                             glm::vec3(1e-9f));
        RawTri rt{};
        const glm::vec3 q[3] = { rot * p0, rot * p1, rot * p2 };
        for (int k = 0; k < 3; ++k)
        {
            rt.x[k] = q[k].x;
            rt.y[k] = -q[k].y;
            minX = std::min(minX, rt.x[k]);
            maxX = std::max(maxX, rt.x[k]);
            minY = std::min(minY, rt.y[k]);
            maxY = std::max(maxY, rt.y[k]);
        }
        rt.z = (q[0].z + q[1].z + q[2].z) / 3.0f;
        const float ndl = std::abs(glm::dot(nrm, light));
        rt.shade = 0.28f + 0.72f * ndl;
        raw.push_back(rt);
    }

    if (raw.empty())
        return false;

    const float cx = (minX + maxX) * 0.5f;
    const float cy = (minY + maxY) * 0.5f;
    const float extent = std::max(maxX - minX, maxY - minY);
    const float sc = (extent > 1e-7f) ? (1.72f / extent) : 1.0f;

    out.clear();
    out.reserve(raw.size());
    for (const RawTri& rt : raw)
    {
        PreviewTriangle pt;
        pt.X1 = (rt.x[0] - cx) * sc; pt.Y1 = (rt.y[0] - cy) * sc;
        pt.X2 = (rt.x[1] - cx) * sc; pt.Y2 = (rt.y[1] - cy) * sc;
        pt.X3 = (rt.x[2] - cx) * sc; pt.Y3 = (rt.y[2] - cy) * sc;
        pt.Depth = rt.z;
        pt.Shade = rt.shade;
        out.push_back(pt);
    }
    std::sort(out.begin(), out.end(),
              [](const PreviewTriangle& a, const PreviewTriangle& b)
    {
        return a.Depth < b.Depth;
    });

    char metaBuf[160] = {};
    std::snprintf(metaBuf, sizeof(metaBuf), "%zu verts, %zu tris",
                  vertices.size(), triCount);
    meta = metaBuf;
    return true;
}

std::uint16_t ReadU16(const unsigned char* p)
{
    return (std::uint16_t)(p[0] | (p[1] << 8));
}

std::uint32_t ReadU32(const unsigned char* p)
{
    return (std::uint32_t)p[0] | ((std::uint32_t)p[1] << 8) |
           ((std::uint32_t)p[2] << 16) | ((std::uint32_t)p[3] << 24);
}

bool BuildWavWaveform(const std::string& fullPath, std::vector<float>& out,
                      std::string& meta)
{
    if (ToLower(Paths::ToUtf8(Paths::FromUtf8(fullPath).extension())) != ".wav")
        return false;

    std::FILE* f = OpenFileUtf8(Paths::Resolve(fullPath));
    if (!f)
        return false;

    auto closeFail = [&]() { std::fclose(f); return false; };

    unsigned char hdr[12] = {};
    if (std::fread(hdr, 1, 12, f) != 12 ||
        std::memcmp(hdr, "RIFF", 4) != 0 || std::memcmp(hdr + 8, "WAVE", 4) != 0)
        return closeFail();

    std::uint16_t format = 0, channels = 0, bits = 0;
    std::uint32_t sampleRate = 0, dataSize = 0;
    long dataPos = 0;
    bool gotFmt = false;

    unsigned char ch[8] = {};
    while (std::fread(ch, 1, 8, f) == 8)
    {
        const std::uint32_t size = ReadU32(ch + 4);
        if (std::memcmp(ch, "fmt ", 4) == 0)
        {
            unsigned char fmt[40] = {};
            const std::uint32_t toRead = std::min<std::uint32_t>(size, sizeof(fmt));
            if (std::fread(fmt, 1, toRead, f) != toRead) return closeFail();
            format = ReadU16(fmt);
            channels = ReadU16(fmt + 2);
            sampleRate = ReadU32(fmt + 4);
            bits = ReadU16(fmt + 14);
            gotFmt = true;
            const long skip = (long)size - (long)toRead + (size & 1u);
            if (skip > 0) std::fseek(f, skip, SEEK_CUR);
        }
        else if (std::memcmp(ch, "data", 4) == 0)
        {
            dataPos = std::ftell(f);
            dataSize = size;
            break;
        }
        else
        {
            if (std::fseek(f, (long)(size + (size & 1u)), SEEK_CUR) != 0)
                break;
        }
    }

    if (!gotFmt || dataPos <= 0 || dataSize == 0 || channels == 0 ||
        !((format == 1 && (bits == 8 || bits == 16))))
        return closeFail();

    const int bytesPerSample = bits / 8;
    const int bytesPerFrame = bytesPerSample * channels;
    const std::uint64_t frames = dataSize / (std::uint32_t)bytesPerFrame;
    if (frames == 0)
        return closeFail();

    constexpr int kBins = 56;
    out.assign(kBins, 0.0f);
    std::uint32_t peakOverall = 1;
    for (int b = 0; b < kBins; ++b)
    {
        const std::uint64_t f0 = frames * (std::uint64_t)b / kBins;
        const std::uint64_t f1 = std::max(f0 + 1, frames * (std::uint64_t)(b + 1) / kBins);
        const std::uint64_t stride = std::max<std::uint64_t>(1, (f1 - f0) / 512);
        std::uint32_t peak = 0;
        for (std::uint64_t fr = f0; fr < f1; fr += stride)
        {
            const long pos = dataPos + (long)(fr * bytesPerFrame);
            if (std::fseek(f, pos, SEEK_SET) != 0) break;
            unsigned char s[8] = {};
            if (std::fread(s, 1, bytesPerFrame, f) != (size_t)bytesPerFrame) break;
            for (int c = 0; c < channels; ++c)
            {
                std::int32_t v = 0;
                if (bits == 16)
                    v = (std::int16_t)ReadU16(s + c * 2);
                else
                    v = (int)s[c] - 128;
                peak = std::max(peak, (std::uint32_t)std::abs(v));
            }
        }
        out[b] = (float)peak;
        peakOverall = std::max(peakOverall, peak);
    }

    const float inv = 1.0f / (float)peakOverall;
    for (float& v : out) v *= inv;

    char metaBuf[160] = {};
    const double seconds = (double)frames / (double)sampleRate;
    std::snprintf(metaBuf, sizeof(metaBuf), "%.2f s  %u Hz  %u ch",
                  seconds, sampleRate, (unsigned)channels);
    meta = metaBuf;
    std::fclose(f);
    return true;
}

void EnsureThumbnail(AssetBrowserState& s, const AssetEntry& e)
{
    if (e.Kind == AssetKind::Folder)
        return;

    ThumbData& td = s.Thumbs[e.FullPath];
    if (td.Attempted)
        return;

    const bool heavy = (e.Kind == AssetKind::Texture || e.Kind == AssetKind::Material ||
                        e.Kind == AssetKind::Mesh || e.Kind == AssetKind::Audio);
    if (heavy)
    {
        if (s.LoadsThisFrame >= 1)
            return;
        ++s.LoadsThisFrame;
    }

    td.Attempted = true;
    td.Ok = true;
    switch (e.Kind)
    {
    case AssetKind::Texture:
    {
        std::vector<unsigned char> rgba;
        int w = 0, h = 0, ow = 0, oh = 0;
        if (LoadTexturePreview(e.FullPath, 160, rgba, w, h, ow, oh))
        {
            td.Texture = UploadThumbnailTexture(rgba.data(), w, h);
            td.Width = w; td.Height = h;
            char metaBuf[96] = {};
            std::snprintf(metaBuf, sizeof(metaBuf), "%d x %d", ow, oh);
            td.Meta = metaBuf;
            td.Ok = (td.Texture != 0);
        }
        else
        {
            td.Ok = false;
        }
        break;
    }
    case AssetKind::Material:
    {
        std::vector<unsigned char> rgba;
        std::string meta;
        if (BuildMaterialPreview(e.FullPath, rgba, meta))
        {
            td.Texture = UploadThumbnailTexture(rgba.data(), 128, 128);
            td.Width = 128; td.Height = 128;
            td.Meta = std::move(meta);
            td.Ok = (td.Texture != 0);
        }
        else
        {
            td.Ok = false;
        }
        break;
    }
    case AssetKind::Mesh:
    {
        std::string meta;
        td.Ok = BuildMeshPreview(e.FullPath, td.Triangles, meta);
        td.Meta = std::move(meta);
        break;
    }
    case AssetKind::Audio:
    {
        std::string meta;
        td.Ok = BuildWavWaveform(e.FullPath, td.Waveform, meta);
        td.Meta = std::move(meta);
        if (!td.Ok)
            td.Waveform.clear();
        break;
    }
    default:
        break;
    }
}

void ClearThumbnails(AssetBrowserState& s)
{
    for (auto& kv : s.Thumbs)
    {
        if (kv.second.Texture != 0)
        {
            GLuint tex = kv.second.Texture;
            glDeleteTextures(1, &tex);
        }
    }
    s.Thumbs.clear();
}

} // namespace

AssetBrowser::AssetBrowser()
    : m_State(std::make_unique<AssetBrowserState>())
{
}

AssetBrowser::~AssetBrowser()
{
    if (m_State)
        ClearThumbnails(*m_State);
}

void AssetBrowser::SetVisible(bool visible)
{
    if (m_State) m_State->Visible = visible;
}

bool AssetBrowser::IsVisible() const
{
    return m_State && m_State->Visible;
}

void AssetBrowser::Refresh()
{
    if (!m_State) return;
    m_State->ViewKey.clear();
    ClearThumbnails(*m_State);
}

namespace {

bool IsPlaceableKind(AssetKind kind)
{
    return kind == AssetKind::Mesh || kind == AssetKind::Model ||
           kind == AssetKind::Material || kind == AssetKind::Texture ||
           kind == AssetKind::Script || kind == AssetKind::Audio ||
           kind == AssetKind::Animation || kind == AssetKind::Skeleton ||
           kind == AssetKind::Prefab;
}

void DrawDocumentIcon(ImDrawList* dl, const ImVec2& a, const ImVec2& b,
                      ImU32 paper, ImU32 line)
{
    const float w = b.x - a.x;
    const float h = b.y - a.y;
    const ImVec2 p0(a.x + w * 0.27f, a.y + h * 0.17f);
    const ImVec2 p1(a.x + w * 0.73f, a.y + h * 0.83f);
    const float fold = w * 0.13f;

    dl->AddRectFilled(p0, p1, paper, 4.0f);
    dl->AddTriangleFilled(ImVec2(p1.x - fold, p0.y), ImVec2(p1.x, p0.y),
                          ImVec2(p1.x, p0.y + fold), line);
    for (int i = 0; i < 3; ++i)
    {
        const float y = p0.y + h * (0.36f + i * 0.13f);
        dl->AddLine(ImVec2(p0.x + w * 0.08f, y), ImVec2(p1.x - w * 0.09f, y),
                    line, 1.6f);
    }
}

void DrawAssetIcon(ImDrawList* dl, AssetKind kind, const ImVec2& a,
                   const ImVec2& b)
{
    const float w = b.x - a.x;
    const float h = b.y - a.y;
    const ImVec2 c((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);

    switch (kind)
    {
    case AssetKind::Folder:
    {
        const ImU32 back = IM_COL32(196, 147, 57, 255);
        const ImU32 front = IM_COL32(237, 188, 86, 255);
        const float x0 = a.x + w * 0.17f;
        const float x1 = b.x - w * 0.16f;
        const float y0 = a.y + h * 0.36f;
        const float y1 = b.y - h * 0.23f;
        dl->AddRectFilled(ImVec2(x0, y0 - h * 0.11f),
                          ImVec2(x0 + w * 0.36f, y0 + 4.0f), back, 3.0f);
        dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), back, 5.0f);
        dl->AddRectFilled(ImVec2(x0, y0 + h * 0.075f),
                          ImVec2(x1, y1 + h * 0.075f), front, 5.0f);
        break;
    }
    case AssetKind::Prefab:
    {
        DrawDocumentIcon(dl, a, b, IM_COL32(31, 46, 76, 255),
                         IM_COL32(104, 153, 245, 255));
        const char* txt = "PF";
        const ImVec2 ts = ImGui::CalcTextSize(txt);
        dl->AddText(ImVec2(c.x - ts.x * 0.5f, b.y - h * 0.34f),
                    IM_COL32(153, 196, 255, 255), txt);
        break;
    }
    case AssetKind::InputMap:
    {
        DrawDocumentIcon(dl, a, b, IM_COL32(31, 49, 63, 255),
                         IM_COL32(88, 166, 203, 255));
        const char* txt = "IN";
        const ImVec2 ts = ImGui::CalcTextSize(txt);
        dl->AddText(ImVec2(c.x - ts.x * 0.5f, b.y - h * 0.34f),
                    IM_COL32(126, 222, 255, 255), txt);
        break;
    }
    case AssetKind::LodAsset:
    {
        DrawDocumentIcon(dl, a, b, IM_COL32(42, 34, 66, 255),
                         IM_COL32(143, 121, 224, 255));
        const char* txt = "LD";
        const ImVec2 ts = ImGui::CalcTextSize(txt);
        dl->AddText(ImVec2(c.x - ts.x * 0.5f, b.y - h * 0.34f),
                    IM_COL32(201, 184, 255, 255), txt);
        break;
    }
    case AssetKind::Model:
    {
        const float s = w * 0.26f;
        const ImVec2 top(c.x, c.y - s);
        const ImVec2 rt(c.x + s * 0.92f, c.y - s * 0.5f);
        const ImVec2 rb(c.x + s * 0.92f, c.y + s * 0.5f);
        const ImVec2 bot(c.x, c.y + s);
        const ImVec2 lb(c.x - s * 0.92f, c.y + s * 0.5f);
        const ImVec2 lt(c.x - s * 0.92f, c.y - s * 0.5f);
        const ImVec2 mid(c.x, c.y);
        const ImU32 col = IM_COL32(255, 174, 98, 255);
        dl->AddLine(top, rt, col, 2.0f);
        dl->AddLine(top, lt, col, 2.0f);
        dl->AddLine(top, mid, col, 2.0f);
        dl->AddLine(mid, lt, col, 2.0f);
        dl->AddLine(mid, rt, col, 2.0f);
        dl->AddLine(lt, lb, col, 2.0f);
        dl->AddLine(rt, rb, col, 2.0f);
        dl->AddLine(lb, bot, col, 2.0f);
        dl->AddLine(bot, rb, col, 2.0f);
        dl->AddLine(mid, bot, col, 2.0f);
        break;
    }
    case AssetKind::Script:
    {
        DrawDocumentIcon(dl, a, b, IM_COL32(33, 57, 69, 255),
                         IM_COL32(96, 157, 172, 255));
        const char* txt = "LUA";
        const ImVec2 ts = ImGui::CalcTextSize(txt);
        dl->AddText(ImVec2(c.x - ts.x * 0.5f, b.y - h * 0.34f),
                    IM_COL32(135, 232, 170, 255), txt);
        break;
    }
    case AssetKind::Animation:
    {
        const ImU32 col = IM_COL32(255, 179, 102, 255);
        ImVec2 prev;
        const int N = 36;
        for (int i = 0; i <= N; ++i)
        {
            const float t = (float)i / N;
            const ImVec2 p(a.x + w * (0.16f + 0.68f * t),
                           c.y - std::sin(t * 6.28318f * 1.45f) * h * 0.19f);
            if (i > 0) dl->AddLine(prev, p, col, 2.2f);
            prev = p;
        }
        dl->AddRectFilled(ImVec2(a.x + w * 0.22f, b.y - h * 0.29f),
                          ImVec2(b.x - w * 0.22f, b.y - h * 0.24f),
                          IM_COL32(95, 106, 126, 180), 2.0f);
        break;
    }
    case AssetKind::Skeleton:
    {
        const ImU32 col = IM_COL32(195, 150, 255, 255);
        const ImVec2 p0(c.x - w * 0.21f, c.y + h * 0.22f);
        const ImVec2 p1(c.x + w * 0.21f, c.y - h * 0.22f);
        dl->AddLine(p0, p1, col, 3.5f);
        const float r = w * 0.075f;
        dl->AddCircleFilled(p0, r, col);
        dl->AddCircleFilled(p1, r, col);
        dl->AddCircleFilled(ImVec2(c.x - w * 0.02f, c.y + h * 0.02f),
                            r * 0.7f, col);
        break;
    }
    default:
    {
        DrawDocumentIcon(dl, a, b, IM_COL32(48, 55, 68, 255),
                         IM_COL32(120, 138, 160, 255));
        const char* txt = "?";
        const ImVec2 ts = ImGui::CalcTextSize(txt);
        dl->AddText(ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f),
                    IM_COL32(170, 184, 205, 255), txt);
        break;
    }
    }
}

void DrawAssetThumbnail(ImDrawList* dl, const AssetEntry& e,
                        const ThumbData* td, const ImVec2& tmin,
                        const ImVec2& tmax)
{
    const float w = tmax.x - tmin.x;
    const float h = tmax.y - tmin.y;
    const ImVec2 c((tmin.x + tmax.x) * 0.5f, (tmin.y + tmax.y) * 0.5f);

    if (e.Kind == AssetKind::Folder)
    {
        DrawAssetIcon(dl, e.Kind, tmin, tmax);
        return;
    }

    const bool thumbKind = e.Kind == AssetKind::Texture ||
                           e.Kind == AssetKind::Material ||
                           e.Kind == AssetKind::Mesh ||
                           e.Kind == AssetKind::Audio;
    if (thumbKind && td && !td->Attempted)
    {
        const char* txt = "...";
        const ImVec2 ts = ImGui::CalcTextSize(txt);
        dl->AddText(ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f),
                    IM_COL32(112, 124, 145, 255), txt);
        return;
    }

    if (e.Kind == AssetKind::Texture && td && td->Ok && td->Texture != 0)
    {
        const float maxW = w - 10.0f, maxH = h - 10.0f;
        const float aspect = (td->Height > 0)
            ? (float)td->Width / (float)td->Height : 1.0f;
        float dw = maxW, dh = dw / aspect;
        if (dh > maxH) { dh = maxH; dw = dh * aspect; }
        const ImVec2 p0(c.x - dw * 0.5f, c.y - dh * 0.5f);
        const ImVec2 p1(p0.x + dw, p0.y + dh);
        dl->AddImage(reinterpret_cast<ImTextureID>((intptr_t)td->Texture),
                     p0, p1);
        return;
    }

    if (e.Kind == AssetKind::Material && td && td->Ok && td->Texture != 0)
    {
        const float m = 4.0f;
        dl->AddImage(reinterpret_cast<ImTextureID>((intptr_t)td->Texture),
                     ImVec2(tmin.x + m, tmin.y + m),
                     ImVec2(tmax.x - m, tmax.y - m));
        return;
    }

    if (e.Kind == AssetKind::Mesh && td && td->Ok && !td->Triangles.empty())
    {
        dl->PushClipRect(ImVec2(tmin.x + 2.0f, tmin.y + 2.0f),
                         ImVec2(tmax.x - 2.0f, tmax.y - 2.0f), true);
        const float sc = std::min(w, h) * 0.43f;
        for (const PreviewTriangle& t : td->Triangles)
        {
            const float s = glm::clamp(t.Shade, 0.0f, 1.0f);
            const int r = (int)(47.0f + 93.0f * s);
            const int g = (int)(88.0f + 104.0f * s);
            const int b = (int)(130.0f + 105.0f * s);
            const ImU32 col = IM_COL32(r, g, b, 255);
            dl->AddTriangleFilled(
                ImVec2(c.x + t.X1 * sc, c.y + t.Y1 * sc),
                ImVec2(c.x + t.X2 * sc, c.y + t.Y2 * sc),
                ImVec2(c.x + t.X3 * sc, c.y + t.Y3 * sc), col);
        }
        dl->PopClipRect();
        return;
    }

    if (e.Kind == AssetKind::Audio && td && td->Ok && !td->Waveform.empty())
    {
        dl->PushClipRect(ImVec2(tmin.x + 2.0f, tmin.y + 2.0f),
                         ImVec2(tmax.x - 2.0f, tmax.y - 2.0f), true);
        const int n = (int)td->Waveform.size();
        const float left = tmin.x + 10.0f;
        const float width = w - 20.0f;
        const float barW = std::max(1.0f, width / (float)n - 1.0f);
        dl->AddLine(ImVec2(left, c.y), ImVec2(left + width, c.y),
                    IM_COL32(64, 104, 124, 180), 1.0f);
        for (int i = 0; i < n; ++i)
        {
            const float amp = glm::clamp(td->Waveform[i], 0.0f, 1.0f) *
                              h * 0.36f;
            const float x = left + width * (float)i / (float)n;
            dl->AddRectFilled(ImVec2(x, c.y - std::max(1.5f, amp)),
                              ImVec2(x + barW, c.y + std::max(1.5f, amp)),
                              IM_COL32(85, 195, 205, 255));
        }
        dl->PopClipRect();
        return;
    }

    DrawAssetIcon(dl, e.Kind, tmin, tmax);
}

} // namespace

namespace {

std::string ReadJsonStringField(const std::string& fullPath, const char* key)
{
    try
    {
        std::ifstream file(Paths::FromUtf8(fullPath));
        if (!file.is_open())
            return {};
        nlohmann::json j;
        file >> j;
        if (!j.is_object() || !j.contains(key) || !j.at(key).is_string())
            return {};
        return j.at(key).get<std::string>();
    }
    catch (...)
    {
        return {};
    }
}

std::string MakeUniqueMaterialName(const std::string& base)
{
    auto& lib = MaterialLibrary::Get();
    const std::string stem = base.empty() ? std::string("Material") : base;
    if (lib.Find(stem) == kInvalidMaterial)
        return stem;
    for (int i = 1; i < 100000; ++i)
    {
        const std::string candidate = stem + "_" + std::to_string(i);
        if (lib.Find(candidate) == kInvalidMaterial)
            return candidate;
    }
    return stem;
}

MaterialHandle EnsureMaterialLoaded(const std::string& fullPath,
                                    std::string* outName)
{
    auto& lib = MaterialLibrary::Get();
    std::string name = ReadJsonStringField(fullPath, "name");
    if (!name.empty())
    {
        const MaterialHandle existing = lib.Find(name);
        if (existing != kInvalidMaterial)
        {
            if (outName) *outName = name;
            return existing;
        }
    }

    if (!MaterialSerializer::Load(lib, fullPath))
        return kInvalidMaterial;

    if (name.empty())
        name = ReadJsonStringField(fullPath, "name");
    if (outName) *outName = name;
    return name.empty() ? kInvalidMaterial : lib.Find(name);
}

AnimationHandle EnsureAnimationLoaded(const std::string& fullPath,
                                      std::string& outName)
{
    auto& lib = AnimationLibrary::Get();
    outName = ReadJsonStringField(fullPath, "name");
    if (outName.empty())
        outName = Paths::ToUtf8(Paths::FromUtf8(fullPath).stem());

    AnimationHandle h = lib.Find(outName);
    if (h != kInvalidAnimation)
        return h;
    if (!lib.Load(fullPath))
        return kInvalidAnimation;
    return lib.Find(outName);
}

SkeletonHandle EnsureSkeletonLoaded(const std::string& fullPath,
                                    std::string& outName)
{
    auto& lib = SkeletonLibrary::Get();
    outName = ReadJsonStringField(fullPath, "name");
    if (outName.empty())
        outName = Paths::ToUtf8(Paths::FromUtf8(fullPath).stem());

    SkeletonHandle h = lib.Find(outName);
    if (h != kInvalidSkeleton)
        return h;
    if (!lib.Load(fullPath))
        return kInvalidSkeleton;
    return lib.Find(outName);
}

} // namespace

void AssetBrowser::AssignTextureToMaterial(EditorUI& owner,
                                           const std::string& texturePath,
                                           const std::string& materialPath)
{
    std::string matName;
    MaterialHandle h = EnsureMaterialLoaded(materialPath, &matName);
    if (h == kInvalidMaterial)
    {
        owner.Notify(ImGuiToastType_Error, 3000,
                     "Failed to load material '%s'",
                     Paths::ToUtf8(Paths::FromUtf8(materialPath).filename()).c_str());
        return;
    }

    auto& lib = MaterialLibrary::Get();
    lib.SetAlbedoMap(h, StoredPathFor(texturePath));
    lib.Flush();
    if (!MaterialSerializer::Save(lib, h, materialPath))
    {
        owner.Notify(ImGuiToastType_Error, 3000,
                     "Could not save material '%s'", matName.c_str());
        return;
    }

    const std::string texName =
        Paths::ToUtf8(Paths::FromUtf8(texturePath).filename());
    BINAX_LOG_INFO("AssetBrowser: albedo '{}' -> material '{}'",
                   texName, matName);
    owner.Notify(ImGuiToastType_Success, 2500,
                 "Albedo set: '%s' -> '%s'",
                 texName.c_str(), matName.c_str());
}

void AssetBrowser::ActivateAsset(EditorUI& owner, int kindInt,
                                 const std::string& path)
{
    const AssetKind kind = static_cast<AssetKind>(kindInt);
    if (kind == AssetKind::InputMap)
    {
        owner.OpenInputMapAsset(path);
        return;
    }
    if (kind == AssetKind::Material)
    {
        std::string matName;
        const MaterialHandle h = EnsureMaterialLoaded(path, &matName);
        if (h == kInvalidMaterial)
        {
            owner.Notify(ImGuiToastType_Error, 3000,
                         "Failed to load material '%s'",
                         Paths::ToUtf8(Paths::FromUtf8(path).filename()).c_str());
            return;
        }
        owner.m_EditingMaterial = h;
        owner.m_ShowMaterialEditor = true;
        return;
    }

    if (!IsPlaceableKind(kind))
        return;

    // Double-click of a non-material: place it a little in front of the
    // editor camera. The viewport drop path uses the mouse ray instead.
    glm::vec3 pos(0.0f);
    const glm::mat4 invView = glm::inverse(owner.m_ViewMatrix);
    const glm::vec3 camPos = glm::vec3(invView[3]);
    const glm::vec3 forward = -glm::normalize(glm::vec3(
        owner.m_ViewMatrix[0][2],
        owner.m_ViewMatrix[1][2],
        owner.m_ViewMatrix[2][2]));
    pos = camPos + forward * 6.0f;

    ProcessDrop(owner, kindInt, path,
                Paths::ToUtf8(Paths::FromUtf8(path).filename()),
                entt::null, pos, false);
}

void AssetBrowser::Draw(EditorUI& owner)
{
    if (!m_State || !m_State->Visible)
        return;

    if (owner.m_ViewportScreenW > 100.0f && owner.m_ViewportScreenH > 100.0f)
    {
        const float winW = std::clamp(owner.m_ViewportScreenW, 640.0f, 1100.0f);
        const float winH = 360.0f;
        ImGui::SetNextWindowPos(
            ImVec2(owner.m_ViewportScreenX + 8.0f,
                   owner.m_ViewportScreenY + owner.m_ViewportScreenH - winH - 8.0f),
            ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSize(ImVec2(winW, winH), ImGuiCond_FirstUseEver);
    }
    else
    {
        ImGui::SetNextWindowSize(ImVec2(820.0f, 360.0f), ImGuiCond_FirstUseEver);
    }

    if (ImGui::Begin("Asset Browser", &m_State->Visible,
                     ImGuiWindowFlags_NoCollapse))
    {
        DrawBrowser(owner);
    }
    ImGui::End();
}

void AssetBrowser::DrawBrowser(EditorUI& owner)
{
    AssetBrowserState& s = *m_State;
    s.LoadsThisFrame = 0;

    std::error_code ec;
    if (!s.Inited)
    {
        fs::path root = Paths::FromUtf8(Paths::Resolve("resources"));
        if (!fs::is_directory(root, ec))
        {
            const fs::path exeRoot = Paths::GetExecutableDir() / "resources";
            if (fs::is_directory(exeRoot, ec))
                root = exeRoot;
            else
                root = fs::current_path(ec);
        }
        const fs::path canonical = fs::weakly_canonical(root, ec);
        s.Root = ec ? fs::absolute(root, ec) : canonical;
        if (s.Root.empty())
            s.Root = root;
        s.CurrentDir = s.Root;
        s.Inited = true;
    }

    if (!fs::is_directory(s.CurrentDir, ec))
    {
        s.CurrentDir = s.Root;
        s.BackStack.clear();
        s.ForwardStack.clear();
    }

    auto navigateTo = [&](const fs::path& target)
    {
        std::error_code ne;
        if (target.empty() || !fs::is_directory(target, ne) ||
            PathKey(target) == PathKey(s.CurrentDir))
            return;
        s.BackStack.push_back(s.CurrentDir);
        s.ForwardStack.clear();
        s.CurrentDir = target;
        s.SelectedPath.clear();
        s.SearchBuf[0] = '\0';
        s.SearchLower.clear();
        s.RequestScrollToTop = true;
    };

    // ---- toolbar ---------------------------------------------------------
    ImGui::BeginDisabled(s.BackStack.empty());
    if (ImGui::Button("Back"))
    {
        s.ForwardStack.push_back(s.CurrentDir);
        s.CurrentDir = s.BackStack.back();
        s.BackStack.pop_back();
        s.SelectedPath.clear();
        s.SearchBuf[0] = '\0';
        s.SearchLower.clear();
        s.RequestScrollToTop = true;
    }
    ImGui::EndDisabled();

    ImGui::SameLine();
    ImGui::BeginDisabled(s.ForwardStack.empty());
    if (ImGui::Button("Fwd"))
    {
        s.BackStack.push_back(s.CurrentDir);
        s.CurrentDir = s.ForwardStack.back();
        s.ForwardStack.pop_back();
        s.SelectedPath.clear();
        s.SearchBuf[0] = '\0';
        s.SearchLower.clear();
        s.RequestScrollToTop = true;
    }
    ImGui::EndDisabled();

    ImGui::SameLine();
    ImGui::BeginDisabled(PathKey(s.CurrentDir) == PathKey(s.Root));
    if (ImGui::Button("Up"))
        navigateTo(s.CurrentDir.parent_path());
    ImGui::EndDisabled();

    ImGui::SameLine();
    if (ImGui::Button("Refresh"))
    {
        Refresh();
        s.RequestScrollToTop = true;
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Rescan the current folder and rebuild all previews");

    ImGui::SameLine();
    ImGui::TextDisabled("|");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(180.0f);
    if (ImGui::InputTextWithHint("##AssetSearch", "Search assets...",
                                 s.SearchBuf, IM_ARRAYSIZE(s.SearchBuf)))
    {
        s.SearchLower = ToLower(s.SearchBuf);
        s.RequestScrollToTop = true;
    }
    if (s.SearchBuf[0] != '\0')
    {
        ImGui::SameLine();
        if (ImGui::SmallButton("X##AssetSearchClear"))
        {
            s.SearchBuf[0] = '\0';
            s.SearchLower.clear();
            s.RequestScrollToTop = true;
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Clear search");
    }

    ImGui::SameLine();
    ImGui::TextDisabled("|");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(120.0f);
    ImGui::SliderFloat("##AssetCardSize", &s.ThumbSize, 72.0f, 168.0f,
                       "size %.0f");
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Thumbnail size");

    ImGui::Separator();

    // ---- breadcrumb ------------------------------------------------------
    {
        std::error_code rec;
        const fs::path rel = fs::relative(s.CurrentDir, s.Root, rec);
        std::string rootLabel = Paths::ToUtf8(s.Root.filename());
        if (rootLabel.empty()) rootLabel = "resources";

        ImGui::PushID("AssetRootCrumb");
        if (ImGui::SmallButton(rootLabel.c_str()))
            navigateTo(s.Root);
        ImGui::PopID();

        if (!rec && !rel.empty())
        {
            fs::path acc = s.Root;
            for (const fs::path& part : rel)
            {
                acc /= part;
                ImGui::SameLine();
                ImGui::TextDisabled("/");
                ImGui::SameLine();
                const std::string partName = Paths::ToUtf8(part);
                ImGui::PushID(partName.c_str());
                const bool go = ImGui::SmallButton(partName.c_str());
                ImGui::PopID();
                if (go)
                {
                    navigateTo(acc);
                    break;
                }
            }
        }
        else if (PathKey(s.CurrentDir) != PathKey(s.Root))
        {
            ImGui::SameLine();
            ImGui::TextDisabled("%s", Paths::ToUtf8(s.CurrentDir).c_str());
        }
    }

    const float footerH = ImGui::GetTextLineHeightWithSpacing() + 4.0f;
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float contentH = std::max(60.0f, avail.y - footerH);

    // ---- sidebar: categories + folder tree ------------------------------
    ImGui::BeginChild("##AssetSidebar", ImVec2(156.0f, contentH), false);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(10.0f, 2.0f));
    for (int c = 0; c < CatCount; ++c)
    {
        if (ImGui::Selectable(kCategoryNames[c], s.Category == c))
        {
            s.Category = c;
            s.RequestScrollToTop = true;
        }
    }
    ImGui::PopStyleVar();
    ImGui::Separator();
    ImGui::TextDisabled("FOLDERS");

    auto drawFolderTree = [&](auto&& self, const fs::path& dir) -> void
    {
        std::vector<fs::path> subdirs;
        std::error_code de;
        fs::directory_iterator it(dir, de), end;
        for (; !de && it != end; it.increment(de))
        {
            const fs::path p = it->path();
            if (IsHiddenName(p))
                continue;
            std::error_code e2;
            if (it->is_directory(e2) && !e2)
                subdirs.push_back(p);
        }
        std::sort(subdirs.begin(), subdirs.end(),
                  [](const fs::path& a, const fs::path& b)
        {
            return ToLower(Paths::ToUtf8(a.filename())) <
                   ToLower(Paths::ToUtf8(b.filename()));
        });

        ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow |
                                   ImGuiTreeNodeFlags_SpanAvailWidth;
        if (dir == s.Root)
            flags |= ImGuiTreeNodeFlags_DefaultOpen;
        if (PathKey(dir) == PathKey(s.CurrentDir))
            flags |= ImGuiTreeNodeFlags_Selected;

        std::string label = Paths::ToUtf8(dir.filename());
        if (label.empty()) label = Paths::ToUtf8(dir);
        ImGui::PushID(PathKey(dir).c_str());
        const bool open = ImGui::TreeNodeEx("##FolderNode", flags, "%s",
                                            label.c_str());
        const bool clicked = ImGui::IsItemClicked() &&
                             !ImGui::IsItemToggledOpen();
        ImGui::PopID();
        if (clicked)
            navigateTo(dir);

        if (open)
        {
            for (const fs::path& sub : subdirs)
                self(self, sub);
            ImGui::TreePop();
        }
    };
    drawFolderTree(drawFolderTree, s.Root);
    ImGui::EndChild();

    ImGui::SameLine();
    ImGui::BeginChild("##AssetGrid", ImVec2(0.0f, contentH), false);
    if (s.RequestScrollToTop)
    {
        ImGui::SetScrollY(0.0f);
        s.RequestScrollToTop = false;
    }

    // Rebuild the visible asset list lazily when folder/filter/search changes.
    const std::string viewKey = PathKey(s.CurrentDir) + "|" +
                                std::to_string(s.Category) + "|" + s.SearchLower;
    if (viewKey != s.ViewKey)
    {
        s.ViewKey = viewKey;
        s.Entries.clear();
        if (s.Category == CatAll && s.SearchLower.empty())
        {
            CollectDirect(s.CurrentDir, s.Root, s.Entries);
        }
        else
        {
            std::vector<AssetEntry> all;
            CollectRecursive(s.CurrentDir, s.Root, all);
            for (AssetEntry& e : all)
            {
                if (s.Category != CatAll &&
                    CategoryForKind(e.Kind) != s.Category)
                    continue;
                if (!s.SearchLower.empty())
                {
                    const std::string hay =
                        ToLower(e.Name + " " + e.RelPath);
                    if (hay.find(s.SearchLower) == std::string::npos)
                        continue;
                }
                s.Entries.push_back(std::move(e));
            }
        }
        SortEntries(s.Entries);
    }

    if (s.Entries.empty())
    {
        ImGui::TextDisabled(s.SearchLower.empty()
            ? "No assets in this folder."
            : "No assets match the search.");
    }

    const float thumb = std::floor(s.ThumbSize);
    const float pad = 8.0f;
    const float cardW = thumb + pad * 2.0f;
    const float lineH = ImGui::GetTextLineHeight();
    const float cardH = thumb + pad * 2.0f + lineH * 2.0f + 4.0f;
    const float spacing = 10.0f;
    const float availW = ImGui::GetContentRegionAvail().x;
    const int cols = std::max(1, (int)((availW + spacing) /
                                       (cardW + spacing)));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImU32 accent = IM_COL32(92, 165, 255, 255);

    for (size_t i = 0; i < s.Entries.size(); ++i)
    {
        // Copy: navigation/double-click may rebuild s.Entries below.
        const AssetEntry e = s.Entries[i];

        ImGui::PushID((int)i);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const ImVec2 cardMax(p.x + cardW, p.y + cardH);
        ImGui::InvisibleButton("##AssetCard", ImVec2(cardW, cardH));
        const bool hovered = ImGui::IsItemHovered();
        const bool hoveredDelay = ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort);
        const bool clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);
        const bool doubleClicked =
            hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
        const bool selected = (s.SelectedPath == e.FullPath);
        if (clicked)
            s.SelectedPath = e.FullPath;

        if (ImGui::IsRectVisible(p, cardMax) && e.Kind != AssetKind::Folder)
            EnsureThumbnail(s, e);
        const ThumbData* td = nullptr;
        {
            auto it = s.Thumbs.find(e.FullPath);
            if (it != s.Thumbs.end())
                td = &it->second;
        }

        if (selected)
            dl->AddRectFilled(p, cardMax, IM_COL32(42, 69, 108, 255), 8.0f);
        else if (hovered)
            dl->AddRectFilled(p, cardMax, IM_COL32(39, 44, 55, 225), 8.0f);
        if (selected)
            dl->AddRect(p, cardMax, accent, 8.0f, 0, 1.5f);
        else if (hovered)
            dl->AddRect(p, cardMax, IM_COL32(82, 96, 118, 230), 8.0f, 0, 1.0f);

        const ImVec2 tmin(p.x + pad, p.y + pad);
        const ImVec2 tmax(tmin.x + thumb, tmin.y + thumb);
        dl->AddRectFilled(tmin, tmax, IM_COL32(22, 25, 32, 235), 6.0f);
        DrawAssetThumbnail(dl, e, td, tmin, tmax);

        std::string primary = e.Folder
            ? e.Name
            : Paths::ToUtf8(Paths::FromUtf8(e.FullPath).stem());
        if (primary.empty()) primary = e.Name;

        const float textMaxW = cardW - 10.0f;
        const ImVec2 textPos(p.x + 5.0f, tmax.y + 4.0f);
        dl->AddText(textPos,
                    selected ? IM_COL32(255, 255, 255, 255)
                             : IM_COL32(226, 232, 242, 255),
                    Ellipsize(primary, textMaxW).c_str());
        const std::string secondary = e.Folder
            ? std::string("Folder")
            : std::string(KindLabel(e.Kind)) + "  " + FileSizeLabel(e.Size);
        dl->AddText(ImVec2(textPos.x, textPos.y + lineH),
                    IM_COL32(125, 140, 163, 255),
                    Ellipsize(secondary, textMaxW).c_str());

        // Drag source: the payload is copied by ImGui, so the local struct is
        // safe to pass here.
        if (IsPlaceableKind(e.Kind) && ImGui::BeginDragDropSource())
        {
            AssetDragPayload payload{};
            payload.Kind = (int)e.Kind;
            std::snprintf(payload.Path, sizeof(payload.Path), "%s",
                          e.FullPath.c_str());
            std::snprintf(payload.Name, sizeof(payload.Name), "%s",
                          e.Name.c_str());
            ImGui::SetDragDropPayload(kAssetPayload, &payload, sizeof(payload));
            ImGui::Text("%s", e.Name.c_str());
            ImGui::EndDragDropSource();
        }

        // Texture -> material assignment, directly in the browser.
        if (e.Kind == AssetKind::Material && ImGui::BeginDragDropTarget())
        {
            if (const ImGuiPayload* incoming =
                    ImGui::AcceptDragDropPayload(kAssetPayload))
            {
                if (incoming->DataSize == (int)sizeof(AssetDragPayload))
                {
                    AssetDragPayload pl{};
                    std::memcpy(&pl, incoming->Data, sizeof(pl));
                    if ((AssetKind)pl.Kind == AssetKind::Texture)
                        AssignTextureToMaterial(owner, pl.Path, e.FullPath);
                }
            }
            ImGui::EndDragDropTarget();
        }

        if (hoveredDelay && ImGui::GetDragDropPayload() == nullptr)
        {
            ImGui::BeginTooltip();
            ImGui::TextUnformatted(e.Name.c_str());
            ImGui::TextDisabled("%s", KindLongName(e.Kind));
            if (e.Folder)
                ImGui::TextDisabled("%s", e.RelPath.c_str());
            else
                ImGui::TextDisabled("%s  |  %s", FileSizeLabel(e.Size).c_str(),
                                    e.RelPath.c_str());
            if (td && !td->Meta.empty())
                ImGui::TextDisabled("%s", td->Meta.c_str());
            if (e.Kind == AssetKind::Material)
                ImGui::TextDisabled("Double-click to edit material");
            if (e.Kind == AssetKind::Prefab)
                ImGui::TextDisabled("Drag into the viewport or double-click to instantiate");
            if (e.Kind == AssetKind::InputMap)
                ImGui::TextDisabled("Double-click to edit and activate input bindings");
            if (e.Kind == AssetKind::LodAsset)
                ImGui::TextDisabled("Created by a LOD Component; assign it as the LOD Asset");
            if (IsPlaceableKind(e.Kind))
                ImGui::TextDisabled("Drag into the viewport to place or assign");
            ImGui::EndTooltip();
        }

        bool navigated = false;
        if (doubleClicked)
        {
            if (e.Folder)
            {
                navigateTo(Paths::FromUtf8(e.FullPath));
                navigated = true;
            }
            else if (e.Kind == AssetKind::InputMap)
            {
                ActivateAsset(owner, (int)e.Kind, e.FullPath);
                navigated = true;
            }
            else if (IsPlaceableKind(e.Kind))
            {
                ActivateAsset(owner, (int)e.Kind, e.FullPath);
            }
        }

        ImGui::PopID();
        if (navigated)
            break;
        if ((i + 1) % (size_t)cols != 0)
            ImGui::SameLine(0.0f, spacing);
    }

    ImGui::EndChild();
    ImGui::TextDisabled("Drag assets into the viewport to place them. Drop a material or texture on an object to assign it.");
}

void AssetBrowser::HandleViewportDrop(EditorUI& owner)
{
    const float vx0 = owner.m_ViewportScreenX;
    const float vy0 = owner.m_ViewportScreenY;
    const float vw0 = owner.m_ViewportScreenW;
    const float vh0 = owner.m_ViewportScreenH;
    if (vw0 <= 1.0f || vh0 <= 1.0f)
        return;

    // Dummy() does not give an item the HoveredRect flag that BeginDragDropTarget
    // requires, so register the viewport rectangle directly as a drop target.
    const ImRect viewportRect(ImVec2(vx0, vy0),
                              ImVec2(vx0 + vw0, vy0 + vh0));
    if (!ImGui::BeginDragDropTargetCustom(
            viewportRect, ImGui::GetID("##ViewportAssetDropTarget")))
        return;

    const ImGuiPayload* active = ImGui::GetDragDropPayload();
    if (active && active->IsDataType(kAssetPayload) &&
        active->DataSize == (int)sizeof(AssetDragPayload))
    {
        AssetDragPayload payload{};
        std::memcpy(&payload, active->Data, sizeof(payload));
        const AssetKind kind = static_cast<AssetKind>(payload.Kind);

        const float vx = owner.m_ViewportScreenX;
        const float vy = owner.m_ViewportScreenY;
        const float vw = owner.m_ViewportScreenW;
        const float vh = owner.m_ViewportScreenH;
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        const float u = (vw > 1.0f) ? (mouse.x - vx) / vw : 0.5f;
        const float v = (vh > 1.0f) ? 1.0f - (mouse.y - vy) / vh : 0.5f;
        const bool inside = (u >= 0.0f && u <= 1.0f &&
                             v >= 0.0f && v <= 1.0f);

        entt::entity hovered = entt::null;
        if (inside && owner.m_PickCallback)
            hovered = owner.m_PickCallback(ImVec2(u, v));
        if (hovered != entt::null && !owner.m_Registry.valid(hovered))
            hovered = entt::null;

        const bool ordinaryTarget = hovered != entt::null &&
            owner.m_Registry.valid(hovered) &&
            !owner.IsProtectedEntity(hovered) &&
            owner.m_Registry.any_of<Transform>(hovered);
        const bool meshTarget = ordinaryTarget &&
            owner.m_Registry.any_of<MeshComponent>(hovered);
        const bool animatorTarget = hovered != entt::null &&
            owner.m_Registry.valid(hovered) &&
            owner.m_Registry.any_of<AnimatorComponent>(hovered);

        const std::string nm = payload.Name;
        const std::string targetName = (hovered != entt::null && owner.m_Registry.valid(hovered))
            ? owner.GetEntityName(hovered) : std::string();

        std::string caption;
        switch (kind)
        {
        case AssetKind::Mesh:
        case AssetKind::Model:
            caption = "Place '" + nm + "' at cursor";
            break;
        case AssetKind::Material:
            caption = meshTarget
                ? ("Assign material '" + nm + "' to '" + targetName + "'")
                : ("Place a cube with material '" + nm + "'");
            break;
        case AssetKind::Texture:
            caption = meshTarget
                ? ("Apply texture '" + nm + "' to '" + targetName + "'")
                : ("Place a cube textured with '" + nm + "'");
            break;
        case AssetKind::Script:
            caption = ordinaryTarget
                ? ("Attach script '" + nm + "' to '" + targetName + "'")
                : ("Create script entity '" + nm + "' at cursor");
            break;
        case AssetKind::Audio:
            caption = ordinaryTarget
                ? ("Add audio '" + nm + "' to '" + targetName + "'")
                : ("Place audio source '" + nm + "' at cursor");
            break;
        case AssetKind::Animation:
            caption = animatorTarget
                ? ("Add animation '" + nm + "' to '" + targetName + "'")
                : ("Drop animation on an entity with Animator");
            break;
        case AssetKind::Skeleton:
            caption = animatorTarget
                ? ("Apply skeleton '" + nm + "' to '" + targetName + "'")
                : ("Drop skeleton on an entity with Animator");
            break;
        case AssetKind::Prefab:
            caption = "Instantiate prefab '" + nm + "' at cursor";
            break;
        default:
            caption = "Drop '" + nm + "'";
            break;
        }

        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRect(ImVec2(vx, vy), ImVec2(vx + vw, vy + vh),
                    IM_COL32(92, 165, 255, 235), 0.0f, 0, 2.5f);
        const std::string shown = Ellipsize(caption, std::max(80.0f, vw - 30.0f));
        const ImVec2 ts = ImGui::CalcTextSize(shown.c_str());
        const ImVec2 cp(vx + (vw - ts.x) * 0.5f, vy + 14.0f);
        dl->AddRectFilled(ImVec2(cp.x - 10.0f, cp.y - 6.0f),
                          ImVec2(cp.x + ts.x + 10.0f, cp.y + ts.y + 6.0f),
                          IM_COL32(16, 20, 28, 240), 6.0f);
        dl->AddText(cp, IM_COL32(235, 242, 255, 255), shown.c_str());

        const ImGuiPayload* accepted = ImGui::AcceptDragDropPayload(
            kAssetPayload, ImGuiDragDropFlags_AcceptNoPreviewTooltip);
        if (accepted && accepted->DataSize == (int)sizeof(AssetDragPayload) && inside)
        {
            AssetDragPayload pl{};
            std::memcpy(&pl, accepted->Data, sizeof(pl));

            glm::vec3 pos(0.0f);
            bool hasPos = false;

            // Preferred: exact world position under the cursor from the
            // G-buffer (the callback is installed by main.cpp).
            if (owner.m_SurfacePointCallback)
                hasPos = owner.m_SurfacePointCallback(ImVec2(u, v), pos);

            // Fallback: intersect the view ray with the Y=0 ground plane,
            // otherwise place a few units in front of the camera.
            if (!hasPos)
            {
                const glm::mat4 invVP =
                    glm::inverse(owner.m_ProjectionMatrix * owner.m_ViewMatrix);
                const glm::vec4 nearH = invVP *
                    glm::vec4(u * 2.0f - 1.0f, v * 2.0f - 1.0f, -1.0f, 1.0f);
                const glm::vec4 farH = invVP *
                    glm::vec4(u * 2.0f - 1.0f, v * 2.0f - 1.0f, 1.0f, 1.0f);
                if (std::abs(nearH.w) > 1e-6f && std::abs(farH.w) > 1e-6f)
                {
                    const glm::vec3 a = glm::vec3(nearH) / nearH.w;
                    const glm::vec3 b = glm::vec3(farH) / farH.w;
                    const glm::vec3 dir = glm::normalize(b - a);
                    if (dir.y < -1e-4f)
                    {
                        const float t = -a.y / dir.y;
                        if (t > 0.01f && t < 2000.0f)
                        {
                            pos = a + dir * t;
                            hasPos = true;
                        }
                    }
                    if (!hasPos)
                    {
                        pos = a + dir * 6.0f;
                        hasPos = true;
                    }
                }
            }

            ProcessDrop(owner, pl.Kind, pl.Path, pl.Name, hovered,
                        pos, hasPos);
        }
    }

    ImGui::EndDragDropTarget();
}

void AssetBrowser::ProcessDrop(EditorUI& owner, int kindInt,
                               const std::string& path, const std::string& name,
                               entt::entity hovered, const glm::vec3& dropPos,
                               bool hasDropPos)
{
    auto& reg = owner.m_Registry;
    auto& meshLib = MeshLibrary::Get();
    auto& matLib = MaterialLibrary::Get();
    const AssetKind kind = static_cast<AssetKind>(kindInt);
    const std::string stem =
        Paths::ToUtf8(Paths::FromUtf8(path).stem());
    const std::string displayName = stem.empty() ? name : stem;
    const std::string storedPath = StoredPathFor(path);

    const bool ordinaryTarget = hovered != entt::null &&
        reg.valid(hovered) && !owner.IsProtectedEntity(hovered) &&
        reg.any_of<Transform>(hovered);
    const bool meshTarget = ordinaryTarget &&
        reg.any_of<MeshComponent>(hovered);

    auto selectAndRecord = [&](entt::entity e)
    {
        owner.SelectOnly(e);
        owner.InvalidateHierarchyCache();
        owner.RecordUndo();
    };

    auto spawnMeshEntity = [&](MeshHandle h, MaterialHandle mat,
                               const std::string& entityBase,
                               const std::string& sourcePath) -> entt::entity
    {
        if (!meshLib.IsValid(h))
            return entt::null;
        // Put the bottom of the mesh on the surface point under the cursor.
        const MeshGPU& mesh = meshLib.Get(h);
        glm::vec3 pos = dropPos;
        pos.y += std::max(0.0f, -mesh.AABBMin.y);

        const entt::entity e = reg.create();
        reg.emplace<Transform>(e, pos, glm::quat(1.0f, 0.0f, 0.0f, 0.0f),
                               glm::vec3(1.0f));
        reg.emplace<EntityFlags>(e);
        MeshComponent mc;
        mc.MeshId = h;
        mc.SourcePath = sourcePath;
        reg.emplace<MeshComponent>(e, std::move(mc));
        reg.emplace<MaterialComponent>(e, MaterialComponent{ mat });
        reg.emplace<NameComponent>(e,
                                   owner.MakeUniqueName(
                                       entityBase.empty() ? std::string("Asset")
                                                          : entityBase));
        return e;
    };

    switch (kind)
    {
    case AssetKind::Mesh:
    {
        MeshHandle h = meshLib.Find(stem);
        if (h == kInvalidMesh)
        {
            std::vector<Vertex> verts;
            std::vector<uint32_t> indices;
            MeshSkinData skin;
            if (!MeshCache::Load(Paths::Resolve(path), verts, indices, &skin) ||
                verts.empty() || indices.empty())
            {
                owner.Notify(ImGuiToastType_Error, 3500,
                             "Failed to load mesh '%s'", name.c_str());
                BINAX_LOG_WARN("AssetBrowser: MeshCache load failed '{}'", path);
                return;
            }
            h = meshLib.Add(stem, verts, indices, skin);
            meshLib.Flush();
        }
        if (h == kInvalidMesh)
        {
            owner.Notify(ImGuiToastType_Error, 3500,
                         "Could not register mesh '%s'", name.c_str());
            return;
        }
        const entt::entity e = spawnMeshEntity(
            h, matLib.GetOrCreateDefault(), displayName, storedPath);
        if (e == entt::null)
            return;
        selectAndRecord(e);
        BINAX_LOG_INFO("AssetBrowser: placed mesh '{}' at ({:.2f}, {:.2f}, {:.2f})",
                       path, dropPos.x, dropPos.y, dropPos.z);
        owner.Notify(ImGuiToastType_Success, 2500,
                     "Mesh '%s' placed", displayName.c_str());
        break;
    }
    case AssetKind::Model:
    {
        // Source models use the existing importer dialog (scale, UV flips,
        // etc.). Preserve the viewport point as the spawn position.
        owner.ImportMeshFromFile(path);
        if (hasDropPos && owner.m_PendingImport.Active)
        {
            owner.m_PendingImport.HasDropPosition = true;
            owner.m_PendingImport.DropPosition = dropPos;
        }
        break;
    }
    case AssetKind::Material:
    {
        std::string matName;
        const MaterialHandle h = EnsureMaterialLoaded(path, &matName);
        if (h == kInvalidMaterial)
        {
            owner.Notify(ImGuiToastType_Error, 3500,
                         "Failed to load material '%s'", name.c_str());
            return;
        }
        matLib.Flush();

        if (meshTarget)
        {
            reg.get_or_emplace<MaterialComponent>(hovered).MaterialId = h;
            owner.SelectOnly(hovered);
            owner.InvalidateHierarchyCache();
            owner.RecordUndo();
            owner.Notify(ImGuiToastType_Success, 2500,
                         "Assigned material '%s' to '%s'",
                         matName.c_str(),
                         owner.GetEntityName(hovered).c_str());
        }
        else
        {
            const MeshHandle cube = meshLib.Find("Cube");
            const entt::entity e = spawnMeshEntity(
                cube, h, matName.empty() ? displayName : matName, "");
            if (e == entt::null)
                return;
            selectAndRecord(e);
            owner.Notify(ImGuiToastType_Success, 2500,
                         "Placed a cube with material '%s'", matName.c_str());
        }
        break;
    }
    case AssetKind::Texture:
    {
        const auto createMaterialFromTexture = [&]() -> MaterialHandle
        {
            const std::string matName =
                MakeUniqueMaterialName(displayName + "_Mat");
            MaterialGPU gpu{};
            gpu.AlbedoRoughness = glm::vec4(1.0f, 1.0f, 1.0f, 0.75f);
            gpu.MetallicAOEms   = glm::vec4(0.0f, 1.0f, 0.0f, 1.0f);
            gpu.SkyReflParams   = glm::vec4(1.0f, 1.0f, 0.0f, 0.0f);
            gpu.StrengthA       = glm::vec4(1.0f);
            gpu.StrengthB       = glm::vec4(1.0f);
            const MaterialHandle h = matLib.Add(matName, gpu);
            matLib.SetAlbedoMap(h, storedPath);
            matLib.Flush();
            return h;
        };

        if (meshTarget)
        {
            // Clone the entity's material so unrelated objects sharing the
            // same material are not changed as a side effect.
            MaterialHandle src = reg.any_of<MaterialComponent>(hovered)
                ? reg.get<MaterialComponent>(hovered).MaterialId
                : kInvalidMaterial;
            if (!matLib.IsValid(src))
                src = matLib.GetOrCreateDefault();

            const std::string newName =
                MakeUniqueMaterialName(displayName + "_Mat");
            const MaterialHandle h = matLib.Copy(newName, src);
            matLib.SetAlbedoMap(h, storedPath);
            matLib.Flush();
            reg.get_or_emplace<MaterialComponent>(hovered).MaterialId = h;
            owner.SelectOnly(hovered);
            owner.RecordUndo();
            owner.Notify(ImGuiToastType_Success, 2500,
                         "Texture '%s' applied to '%s'",
                         name.c_str(), owner.GetEntityName(hovered).c_str());
        }
        else
        {
            const MaterialHandle h = createMaterialFromTexture();
            if (h == kInvalidMaterial)
                return;
            const MeshHandle cube = meshLib.Find("Cube");
            const entt::entity e = spawnMeshEntity(
                cube, h, displayName + "_Textured", "");
            if (e == entt::null)
                return;
            selectAndRecord(e);
            owner.Notify(ImGuiToastType_Success, 2500,
                         "Placed a textured cube with '%s'", name.c_str());
        }
        break;
    }
    case AssetKind::Script:
    {
        entt::entity target = hovered;
        if (!ordinaryTarget)
        {
            target = reg.create();
            reg.emplace<Transform>(target, dropPos,
                                   glm::quat(1.0f, 0.0f, 0.0f, 0.0f),
                                   glm::vec3(1.0f));
            reg.emplace<EntityFlags>(target);
            reg.emplace<NameComponent>(
                target, owner.MakeUniqueName(
                            displayName.empty() ? std::string("Script")
                                                : displayName));
        }
        auto& sc = reg.get_or_emplace<ScriptComponent>(target);
        sc.ScriptPath = storedPath;
        sc.Properties.clear();
        sc.RuntimeActive = false;
        sc.RuntimeFailed = false;
        sc.RuntimeError.clear();
        owner.SelectOnly(target);
        owner.InvalidateHierarchyCache();
        owner.RecordUndo();
        if (ordinaryTarget)
            owner.Notify(ImGuiToastType_Success, 2500,
                         "Attached script '%s' to '%s'",
                         name.c_str(), owner.GetEntityName(target).c_str());
        else
            owner.Notify(ImGuiToastType_Success, 2500,
                         "Script entity '%s' created", name.c_str());
        BINAX_LOG_INFO("AssetBrowser: script '{}' -> entity {}",
                       path, (uint32_t)target);
        break;
    }
    case AssetKind::Audio:
    {
        entt::entity target = hovered;
        if (!ordinaryTarget)
        {
            target = reg.create();
            reg.emplace<Transform>(target, dropPos,
                                   glm::quat(1.0f, 0.0f, 0.0f, 0.0f),
                                   glm::vec3(1.0f));
            reg.emplace<EntityFlags>(target);
            reg.emplace<NameComponent>(
                target, owner.MakeUniqueName(
                            displayName.empty() ? std::string("Audio")
                                                : displayName));
        }
        auto& ac = reg.get_or_emplace<AudioSourceComponent>(target);
        ac.ClipPath = storedPath;
        owner.SelectOnly(target);
        owner.InvalidateHierarchyCache();
        owner.RecordUndo();
        if (ordinaryTarget)
            owner.Notify(ImGuiToastType_Success, 2500,
                         "Audio '%s' attached to '%s'",
                         name.c_str(), owner.GetEntityName(target).c_str());
        else
            owner.Notify(ImGuiToastType_Success, 2500,
                         "Audio source '%s' placed", name.c_str());
        break;
    }
    case AssetKind::Animation:
    {
        std::string clipName;
        const AnimationHandle ah = EnsureAnimationLoaded(path, clipName);
        if (ah == kInvalidAnimation)
        {
            owner.Notify(ImGuiToastType_Error, 3500,
                         "Failed to load animation '%s'", name.c_str());
            return;
        }
        if (hovered == entt::null || !reg.valid(hovered) ||
            !reg.any_of<AnimatorComponent>(hovered))
        {
            owner.Notify(ImGuiToastType_Warning, 3500,
                         "Drop an animation on an entity with an Animator");
            return;
        }
        auto& ac = reg.get<AnimatorComponent>(hovered);
        const bool exists = std::find(ac.ClipNames.begin(), ac.ClipNames.end(),
                                      clipName) != ac.ClipNames.end();
        if (!exists)
        {
            ac.ClipNames.push_back(clipName);
            ac.Clips.push_back(ah);
        }
        if (ac.CurrentClip < 0 || ac.CurrentClip >= (int)ac.ClipNames.size())
            ac.CurrentClip = 0;
        ac.Playing = true;
        owner.SelectOnly(hovered);
        owner.RecordUndo();
        owner.Notify(ImGuiToastType_Success, 2500,
                     exists ? "Animation '%s' is already on '%s'"
                            : "Added animation '%s' to '%s'",
                     clipName.c_str(),
                     owner.GetEntityName(hovered).c_str());
        break;
    }
    case AssetKind::Skeleton:
    {
        std::string skelName;
        const SkeletonHandle sh = EnsureSkeletonLoaded(path, skelName);
        if (sh == kInvalidSkeleton)
        {
            owner.Notify(ImGuiToastType_Error, 3500,
                         "Failed to load skeleton '%s'", name.c_str());
            return;
        }
        if (hovered == entt::null || !reg.valid(hovered) ||
            !reg.any_of<AnimatorComponent>(hovered))
        {
            owner.Notify(ImGuiToastType_Warning, 3500,
                         "Drop a skeleton on an entity with an Animator");
            return;
        }
        auto& ac = reg.get<AnimatorComponent>(hovered);
        ac.SkeletonName = skelName;
        ac.Skeleton = sh;
        ac.Palette.clear();
        ac.LastEvalTime = -1e30f;
        ac.LastEvalClip = -1;
        ac.LastEvalSkeleton = kInvalidSkeleton;
        owner.SelectOnly(hovered);
        owner.RecordUndo();
        owner.Notify(ImGuiToastType_Success, 2500,
                     "Skeleton '%s' applied to '%s'",
                     skelName.c_str(),
                     owner.GetEntityName(hovered).c_str());
        break;
    }
    case AssetKind::Prefab:
    {
        owner.InstantiatePrefabAt(path, dropPos);
        break;
    }
    default:
        owner.Notify(ImGuiToastType_Warning, 2500,
                     "'%s' cannot be placed in the scene", name.c_str());
        break;
    }
}

} // namespace Binax
