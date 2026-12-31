#include "Assets/AssetSystem.h"

#include "Assets/ImportCache.h"
#include "Renderer/Texture.h"
#include "Utils/Log.h"
#include "Utils/Paths.h"

#include <glad/glad.h>
#include <stb/stb_image.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <fstream>
#include <limits>
#include <mutex>
#include <set>
#include <thread>
#include <unordered_map>

namespace Binax {

namespace {

namespace fs = std::filesystem;

struct Fingerprint
{
    bool exists = false;
    uint64_t size = 0;
    int64_t mtimeTicks = 0;

    bool operator==(const Fingerprint& other) const
    {
        return exists == other.exists && size == other.size &&
               mtimeTicks == other.mtimeTicks;
    }
    bool operator!=(const Fingerprint& other) const { return !(*this == other); }
};

Fingerprint StatFile(const fs::path& path)
{
    Fingerprint fp;
    std::error_code ec;
    if (!fs::is_regular_file(path, ec) || ec)
        return fp;
    fp.exists = true;
    fp.size = static_cast<uint64_t>(fs::file_size(path, ec));
    if (ec) return {};
    const auto mtime = fs::last_write_time(path, ec);
    if (ec) return {};
    fp.mtimeTicks = std::chrono::duration_cast<std::chrono::nanoseconds>(
                        mtime.time_since_epoch()).count();
    return fp;
}

AssetError MakeError(const AssetGuid& guid, const std::string& source,
                     const std::string& code, const std::string& stage,
                     const std::string& message, const std::string& hint,
                     uint64_t revision = 0)
{
    AssetError error;
    error.guid = guid;
    error.source = source;
    error.code = code;
    error.stage = stage;
    error.message = message;
    error.hint = hint;
    error.revision = revision;
    return error;
}

bool ReadWholeFile(const fs::path& path, std::vector<uint8_t>& out, std::string& error)
{
    std::error_code ec;
    const uint64_t size = static_cast<uint64_t>(fs::file_size(path, ec));
    if (ec)
    {
        error = "cannot determine source size: " + ec.message();
        return false;
    }
    if (size > 1024ull * 1024ull * 1024ull || size > static_cast<uint64_t>(
            std::numeric_limits<std::streamsize>::max()))
    {
        error = "source file is too large (limit 1 GiB)";
        return false;
    }
    std::ifstream file(path, std::ios::binary);
    if (!file.is_open())
    {
        error = "cannot open source file";
        return false;
    }
    out.resize(static_cast<size_t>(size));
    if (size > 0)
        file.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(size));
    if (!file)
    {
        error = "short read while loading source file";
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// Import cache payload codecs
// ---------------------------------------------------------------------------

class BinWriter
{
public:
    std::vector<uint8_t> data;

    void U8(uint8_t v) { data.push_back(v); }
    void Bool(bool v) { U8(v ? 1 : 0); }
    void U32(uint32_t v) { data.insert(data.end(), reinterpret_cast<uint8_t*>(&v), reinterpret_cast<uint8_t*>(&v) + 4); }
    void I32(int32_t v) { data.insert(data.end(), reinterpret_cast<uint8_t*>(&v), reinterpret_cast<uint8_t*>(&v) + 4); }
    void F32(float v) { data.insert(data.end(), reinterpret_cast<uint8_t*>(&v), reinterpret_cast<uint8_t*>(&v) + 4); }
    void Str(const std::string& v)
    {
        U32(static_cast<uint32_t>(v.size()));
        data.insert(data.end(), v.begin(), v.end());
    }
    void Vec3(const glm::vec3& v) { F32(v.x); F32(v.y); F32(v.z); }
    void Quat(const glm::quat& q) { F32(q.w); F32(q.x); F32(q.y); F32(q.z); }
    void Mat4(const glm::mat4& m)
    {
        for (int c = 0; c < 4; ++c)
            for (int r = 0; r < 4; ++r)
                F32(m[c][r]);
    }
    void Bytes(const void* ptr, size_t size)
    {
        const auto* p = static_cast<const uint8_t*>(ptr);
        data.insert(data.end(), p, p + size);
    }
};

class BinReader
{
public:
    BinReader(const std::vector<uint8_t>& bytes, size_t start = 0)
        : bytes(bytes), offset(start) {}

    const std::vector<uint8_t>& bytes;
    size_t offset = 0;
    bool ok = true;

    template <typename T>
    T Pod()
    {
        T value{};
        if (offset + sizeof(T) > bytes.size())
        {
            ok = false;
            return value;
        }
        std::memcpy(&value, bytes.data() + offset, sizeof(T));
        offset += sizeof(T);
        return value;
    }
    uint32_t U32() { return Pod<uint32_t>(); }
    int32_t I32() { return Pod<int32_t>(); }
    float F32() { return Pod<float>(); }
    bool Bool() { return Pod<uint8_t>() != 0; }
    uint32_t Count(uint32_t limit)
    {
        const uint32_t value = U32();
        if (value > limit)
        {
            ok = false;
            return 0;
        }
        return value;
    }
    std::string Str()
    {
        const uint32_t size = Count(1024u * 1024u);
        if (!ok || offset + size > bytes.size())
        {
            ok = false;
            return {};
        }
        std::string value(reinterpret_cast<const char*>(bytes.data() + offset), size);
        offset += size;
        return value;
    }
    glm::vec3 Vec3() { glm::vec3 v; v.x = F32(); v.y = F32(); v.z = F32(); return v; }
    glm::quat Quat() { glm::quat q; q.w = F32(); q.x = F32(); q.y = F32(); q.z = F32(); return q; }
    glm::mat4 Mat4()
    {
        glm::mat4 m(1.0f);
        for (int c = 0; c < 4; ++c)
            for (int r = 0; r < 4; ++r)
                m[c][r] = F32();
        return m;
    }
    bool Bytes(void* out, size_t size)
    {
        if (!ok || offset + size > bytes.size())
        {
            ok = false;
            return false;
        }
        std::memcpy(out, bytes.data() + offset, size);
        offset += size;
        return true;
    }
};

void WriteSkeleton(BinWriter& w, const SkeletonAsset& s)
{
    w.Str(s.Name);
    w.Mat4(s.GlobalInverse);
    w.U32(static_cast<uint32_t>(s.Nodes.size()));
    for (const auto& n : s.Nodes)
    {
        w.Str(n.Name);
        w.I32(n.Parent);
        w.Mat4(n.Local);
    }
    w.U32(static_cast<uint32_t>(s.Bones.size()));
    for (const auto& b : s.Bones)
    {
        w.Str(b.Name);
        w.I32(b.Node);
        w.Mat4(b.Offset);
    }
}

bool ReadSkeleton(BinReader& r, SkeletonAsset& s)
{
    s = {};
    s.Name = r.Str();
    s.GlobalInverse = r.Mat4();
    const uint32_t nodeCount = r.Count(1000000u);
    s.Nodes.resize(nodeCount);
    for (auto& n : s.Nodes)
    {
        n.Name = r.Str();
        n.Parent = r.I32();
        n.Local = r.Mat4();
    }
    const uint32_t boneCount = r.Count(1000000u);
    s.Bones.resize(boneCount);
    for (auto& b : s.Bones)
    {
        b.Name = r.Str();
        b.Node = r.I32();
        b.Offset = r.Mat4();
    }
    if (!r.ok) return false;
    s.Rebuild();
    return true;
}

std::vector<uint8_t> EncodeModel(const ImportedModel& model)
{
    BinWriter w;
    const char magic[4] = {'B', 'M', 'D', '2'};
    w.Bytes(magic, 4);
    w.Str(model.Name);
    w.Vec3(model.BoundsMin);
    w.Vec3(model.BoundsMax);
    w.Vec3(model.BoundsCenter);
    w.Vec3(model.BoundsSize);
    w.F32(model.MaxDimension);
    w.Bool(model.HasSkeleton);
    WriteSkeleton(w, model.Skeleton);

    w.U32(static_cast<uint32_t>(model.Materials.size()));
    for (const auto& m : model.Materials)
    {
        w.Str(m.Name);
        w.Str(m.AlbedoPath); w.Str(m.NormalPath); w.Str(m.MetallicPath);
        w.Str(m.RoughnessPath); w.Str(m.AOPath); w.Str(m.EmissivePath);
        w.F32(m.Albedo[0]); w.F32(m.Albedo[1]); w.F32(m.Albedo[2]);
        w.F32(m.Roughness); w.F32(m.Metallic); w.F32(m.Emissive);
    }

    w.U32(static_cast<uint32_t>(model.Meshes.size()));
    for (const auto& m : model.Meshes)
    {
        w.Str(m.Name);
        w.U32(m.MaterialIndex);
        w.U32(static_cast<uint32_t>(m.Data.Vertices.size()));
        if (!m.Data.Vertices.empty())
            w.Bytes(m.Data.Vertices.data(), m.Data.Vertices.size() * sizeof(Vertex));
        w.U32(static_cast<uint32_t>(m.Data.Indices.size()));
        if (!m.Data.Indices.empty())
            w.Bytes(m.Data.Indices.data(), m.Data.Indices.size() * sizeof(uint32_t));
        w.Bool(m.HasSkin);
        w.U32(static_cast<uint32_t>(m.BoneRemap.size()));
        if (!m.BoneRemap.empty())
            w.Bytes(m.BoneRemap.data(), m.BoneRemap.size() * sizeof(uint32_t));
    }

    w.U32(static_cast<uint32_t>(model.Animations.size()));
    for (const auto& clip : model.Animations)
    {
        w.Str(clip.Name);
        w.F32(clip.Duration);
        w.F32(clip.TicksPerSecond);
        w.U32(static_cast<uint32_t>(clip.Channels.size()));
        for (const auto& ch : clip.Channels)
        {
            w.Str(ch.NodeName);
            w.U32(static_cast<uint32_t>(ch.Positions.size()));
            for (const auto& k : ch.Positions) { w.F32(k.Time); w.Vec3(k.Value); }
            w.U32(static_cast<uint32_t>(ch.Rotations.size()));
            for (const auto& k : ch.Rotations) { w.F32(k.Time); w.Quat(k.Value); }
            w.U32(static_cast<uint32_t>(ch.Scales.size()));
            for (const auto& k : ch.Scales) { w.F32(k.Time); w.Vec3(k.Value); }
        }
    }
    return w.data;
}

bool DecodeModel(const std::vector<uint8_t>& bytes, ImportedModel& model)
{
    BinReader r(bytes);
    char magic[4] = {};
    if (!r.Bytes(magic, 4) || std::memcmp(magic, "BMD2", 4) != 0)
        return false;
    model = {};
    model.Name = r.Str();
    model.BoundsMin = r.Vec3();
    model.BoundsMax = r.Vec3();
    model.BoundsCenter = r.Vec3();
    model.BoundsSize = r.Vec3();
    model.MaxDimension = r.F32();
    model.HasSkeleton = r.Bool();
    if (!ReadSkeleton(r, model.Skeleton)) return false;

    const uint32_t materialCount = r.Count(100000u);
    model.Materials.resize(materialCount);
    for (auto& m : model.Materials)
    {
        m.Name = r.Str();
        m.AlbedoPath = r.Str(); m.NormalPath = r.Str(); m.MetallicPath = r.Str();
        m.RoughnessPath = r.Str(); m.AOPath = r.Str(); m.EmissivePath = r.Str();
        m.Albedo[0] = r.F32(); m.Albedo[1] = r.F32(); m.Albedo[2] = r.F32();
        m.Roughness = r.F32(); m.Metallic = r.F32(); m.Emissive = r.F32();
    }

    const uint32_t meshCount = r.Count(1000000u);
    model.Meshes.resize(meshCount);
    for (auto& m : model.Meshes)
    {
        m.Name = r.Str();
        m.MaterialIndex = r.U32();
        const uint32_t vertexCount = r.Count(50000000u);
        m.Data.Vertices.resize(vertexCount);
        if (vertexCount > 0 && !r.Bytes(m.Data.Vertices.data(), vertexCount * sizeof(Vertex)))
            return false;
        const uint32_t indexCount = r.Count(150000000u);
        m.Data.Indices.resize(indexCount);
        if (indexCount > 0 && !r.Bytes(m.Data.Indices.data(), indexCount * sizeof(uint32_t)))
            return false;
        m.HasSkin = r.Bool();
        const uint32_t remapCount = r.Count(1000000u);
        m.BoneRemap.resize(remapCount);
        if (remapCount > 0 && !r.Bytes(m.BoneRemap.data(), remapCount * sizeof(uint32_t)))
            return false;
        if (!r.ok) return false;
    }

    const uint32_t animationCount = r.Count(100000u);
    model.Animations.resize(animationCount);
    for (auto& clip : model.Animations)
    {
        clip.Name = r.Str();
        clip.Duration = r.F32();
        clip.TicksPerSecond = r.F32();
        const uint32_t channelCount = r.Count(1000000u);
        clip.Channels.resize(channelCount);
        for (auto& ch : clip.Channels)
        {
            ch.NodeName = r.Str();
            const uint32_t pc = r.Count(10000000u);
            ch.Positions.resize(pc);
            for (auto& k : ch.Positions) { k.Time = r.F32(); k.Value = r.Vec3(); }
            const uint32_t rc = r.Count(10000000u);
            ch.Rotations.resize(rc);
            for (auto& k : ch.Rotations) { k.Time = r.F32(); k.Value = r.Quat(); }
            const uint32_t sc = r.Count(10000000u);
            ch.Scales.resize(sc);
            for (auto& k : ch.Scales) { k.Time = r.F32(); k.Value = r.Vec3(); }
        }
        if (!r.ok) return false;
        clip.Rebuild();
    }
    return r.ok && r.offset == bytes.size();
}

std::vector<uint8_t> EncodeTexture(const TextureAsset& texture)
{
    BinWriter w;
    w.U32(static_cast<uint32_t>(texture.sourceWidth));
    w.U32(static_cast<uint32_t>(texture.sourceHeight));
    w.U32(static_cast<uint32_t>(texture.width));
    w.U32(static_cast<uint32_t>(texture.height));
    w.U32(static_cast<uint32_t>(texture.channels));
    w.Bytes(texture.pixels.data(), texture.pixels.size());
    return w.data;
}

bool DecodeTextureArtifact(const std::vector<uint8_t>& bytes, TextureAsset& texture)
{
    BinReader r(bytes);
    const int sw = static_cast<int>(r.U32());
    const int sh = static_cast<int>(r.U32());
    const int w = static_cast<int>(r.U32());
    const int h = static_cast<int>(r.U32());
    const int channels = static_cast<int>(r.U32());
    if (!r.ok || sw <= 0 || sh <= 0 || w <= 0 || h <= 0 ||
        channels < 1 || channels > 4 || w > 32768 || h > 32768)
        return false;
    const uint64_t expected = static_cast<uint64_t>(w) * static_cast<uint64_t>(h) *
                              static_cast<uint64_t>(channels);
    if (expected != bytes.size() - r.offset)
        return false;
    texture.sourceWidth = sw;
    texture.sourceHeight = sh;
    texture.width = w;
    texture.height = h;
    texture.channels = channels;
    texture.pixels.assign(bytes.begin() + static_cast<std::ptrdiff_t>(r.offset), bytes.end());
    return true;
}

std::vector<uint8_t> EncodeAudio(const AudioAsset& audio)
{
    nlohmann::json j = {
        {"format", audio.format},
        {"channels", audio.channels},
        {"sampleRate", audio.sampleRate},
        {"frameCount", audio.frameCount},
        {"durationSeconds", audio.durationSeconds}
    };
    const std::string text = j.dump();
    return std::vector<uint8_t>(text.begin(), text.end());
}

bool DecodeAudioArtifact(const std::vector<uint8_t>& bytes, AudioAsset& audio)
{
    try
    {
        const nlohmann::json j = nlohmann::json::parse(bytes.begin(), bytes.end());
        audio.format = j.value("format", std::string{});
        audio.channels = j.value("channels", 0);
        audio.sampleRate = j.value("sampleRate", 0);
        audio.frameCount = j.value("frameCount", int64_t{0});
        audio.durationSeconds = j.value("durationSeconds", 0.0f);
        return !audio.format.empty() && audio.channels >= 0 && audio.sampleRate >= 0 &&
               audio.frameCount >= 0;
    }
    catch (...)
    {
        return false;
    }
}

// stb_image decodes to tightly packed rows.  This box filter works for any
// channel count and is deterministic, so cached pixels are platform-stable.
void ResizePixelsBox(const std::vector<uint8_t>& src, int sw, int sh, int channels,
                     int dw, int dh, std::vector<uint8_t>& dst)
{
    dst.assign(static_cast<size_t>(dw) * static_cast<size_t>(dh) *
               static_cast<size_t>(channels), 0);
    for (int y = 0; y < dh; ++y)
    {
        const int sy0 = static_cast<int>((static_cast<long long>(y) * sh) / dh);
        const int sy1 = std::max(sy0 + 1,
            static_cast<int>((static_cast<long long>(y + 1) * sh) / dh));
        for (int x = 0; x < dw; ++x)
        {
            const int sx0 = static_cast<int>((static_cast<long long>(x) * sw) / dw);
            const int sx1 = std::max(sx0 + 1,
                static_cast<int>((static_cast<long long>(x + 1) * sw) / dw));
            uint64_t sum[4] = {0, 0, 0, 0};
            for (int sy = sy0; sy < sy1 && sy < sh; ++sy)
                for (int sx = sx0; sx < sx1 && sx < sw; ++sx)
                    for (int c = 0; c < channels; ++c)
                        sum[c] += src[(static_cast<size_t>(sy) * sw + sx) * channels + c];
            const uint64_t count = static_cast<uint64_t>(std::max(1, sx1 - sx0)) *
                                   static_cast<uint64_t>(std::max(1, sy1 - sy0));
            for (int c = 0; c < channels; ++c)
                dst[(static_cast<size_t>(y) * dw + x) * channels + c] =
                    static_cast<uint8_t>(sum[c] / std::max<uint64_t>(1, count));
        }
    }
}

} // namespace

namespace {

struct ImportJob
{
    AssetGuid guid;
    uint64_t generation = 0;
    AssetMeta meta;
    fs::path sourcePath;
    fs::path cacheRoot;
    bool bypassCache = false;
    bool reload = false;
    bool hotReload = false;
};

struct ImportResult
{
    AssetGuid guid;
    uint64_t generation = 0;
    bool ok = false;
    bool reload = false;
    bool hotReload = false;
    std::shared_ptr<IAssetResource> resource;
    AssetError error;
    Fingerprint source;
    Fingerprint meta;
    uint64_t contentHash = 0;
    bool fromCache = false;
    bool cacheWritten = false;
    uint64_t cacheBytes = 0;
    float milliseconds = 0.0f;
};

void FailImport(ImportResult& result, const ImportJob& job,
                const std::string& code, const std::string& stage,
                const std::string& message, const std::string& hint)
{
    result.ok = false;
    result.resource.reset();
    result.error = MakeError(job.guid, job.meta.source, code, stage, message, hint,
                             job.generation);
}

std::shared_ptr<TextureAsset> ImportTexture(const ImportJob& job,
                                             const std::vector<uint8_t>& bytes,
                                             std::string& error, std::string& hint)
{
    if (bytes.size() > static_cast<size_t>(std::numeric_limits<int>::max()))
    {
        error = "texture is too large for the decoder";
        hint = "Downscale the source to 16384 px or less before importing.";
        return nullptr;
    }
    int w = 0, h = 0, channels = 0;
    stbi_uc* decoded = stbi_load_from_memory(
        bytes.data(), static_cast<int>(bytes.size()), &w, &h, &channels, 0);
    if (!decoded)
    {
        const char* reason = stbi_failure_reason();
        error = std::string("image decoder rejected the file") +
                (reason && *reason ? std::string(": ") + reason : "");
        hint = "Check that the file is a complete PNG/JPEG/TGA/BMP/HDR image and is not corrupted.";
        return nullptr;
    }
    if (w <= 0 || h <= 0 || channels < 1 || channels > 4)
    {
        stbi_image_free(decoded);
        error = "image decoder returned invalid dimensions or channel count";
        hint = "Re-export the texture from its authoring tool.";
        return nullptr;
    }

    auto asset = std::make_shared<TextureAsset>();
    asset->type = AssetType::Texture;
    asset->sRGB = job.meta.texture.sRGB;
    asset->sourceWidth = w;
    asset->sourceHeight = h;
    asset->channels = channels;

    const size_t rowSize = static_cast<size_t>(w) * static_cast<size_t>(channels);
    std::vector<uint8_t> pixels(rowSize * static_cast<size_t>(h));
    if (job.meta.texture.flipY)
    {
        for (int y = 0; y < h; ++y)
        {
            std::memcpy(pixels.data() + static_cast<size_t>(y) * rowSize,
                        decoded + static_cast<size_t>(h - 1 - y) * rowSize, rowSize);
        }
    }
    else
    {
        std::memcpy(pixels.data(), decoded, pixels.size());
    }
    stbi_image_free(decoded);

    int outW = w, outH = h;
    const int maxSize = job.meta.texture.maxSize;
    if (maxSize > 0 && std::max(w, h) > maxSize)
    {
        const double scale = static_cast<double>(maxSize) / static_cast<double>(std::max(w, h));
        outW = std::max(1, static_cast<int>(w * scale + 0.5));
        outH = std::max(1, static_cast<int>(h * scale + 0.5));
        std::vector<uint8_t> resized;
        ResizePixelsBox(pixels, w, h, channels, outW, outH, resized);
        pixels.swap(resized);
    }
    asset->width = outW;
    asset->height = outH;
    asset->pixels = std::move(pixels);
    return asset;
}

std::shared_ptr<MeshAsset> ImportModel(const ImportJob& job, std::string& error,
                                       std::string& hint)
{
    ModelImportOptions options;
    options.Scale = job.meta.model.scale;
    options.Triangulate = job.meta.model.triangulate;
    options.GenerateNormals = job.meta.model.generateNormals;
    options.GenerateTangents = job.meta.model.generateTangents;
    options.JoinIdenticalVertices = job.meta.model.joinIdenticalVertices;
    options.LimitBoneWeights = job.meta.model.limitBoneWeights;
    options.ImportAnimations = job.meta.model.importAnimations;
    options.ImportSkeleton = job.meta.model.importSkeleton;

    auto asset = std::make_shared<MeshAsset>();
    asset->type = AssetType::Model;
    if (!MeshImporter::LoadFromFile(Paths::ToUtf8(job.sourcePath), asset->model, options))
    {
        error = "Assimp could not import the model (malformed scene, missing external resource, or a disabled import feature)";
        hint = "Open the model in its authoring tool, check the Assimp log, and re-export as FBX/OBJ/glTF with triangulated meshes.";
        return nullptr;
    }
    if (asset->model.Meshes.empty())
    {
        error = "imported scene contains no renderable meshes";
        hint = "Make sure the export includes at least one mesh, not only cameras, lights or animation.";
        return nullptr;
    }
    for (size_t i = 0; i < asset->model.Meshes.size(); ++i)
    {
        const auto& mesh = asset->model.Meshes[i];
        if (mesh.Data.Vertices.empty() || mesh.Data.Indices.empty() ||
            mesh.Data.Indices.size() % 3 != 0)
        {
            error = "mesh " + std::to_string(i) + " ('" + mesh.Name +
                    "') has empty or non-triangle geometry";
            hint = "Enable triangulation or repair the mesh before importing.";
            return nullptr;
        }
    }
    return asset;
}

uint16_t ReadLE16(const std::vector<uint8_t>& bytes, size_t offset)
{
    return static_cast<uint16_t>(bytes[offset] | (bytes[offset + 1] << 8));
}

uint32_t ReadLE32(const std::vector<uint8_t>& bytes, size_t offset)
{
    return static_cast<uint32_t>(bytes[offset]) |
           (static_cast<uint32_t>(bytes[offset + 1]) << 8) |
           (static_cast<uint32_t>(bytes[offset + 2]) << 16) |
           (static_cast<uint32_t>(bytes[offset + 3]) << 24);
}

std::shared_ptr<AudioAsset> ImportAudio(const ImportJob& job,
                                        const std::vector<uint8_t>& bytes,
                                        std::string& error, std::string& hint)
{
    auto asset = std::make_shared<AudioAsset>();
    asset->type = AssetType::Audio;
    asset->settings = job.meta.audio;

    if (bytes.size() >= 12 && std::memcmp(bytes.data(), "RIFF", 4) == 0 &&
        std::memcmp(bytes.data() + 8, "WAVE", 4) == 0)
    {
        uint16_t formatTag = 0, channels = 0, blockAlign = 0, bits = 0;
        uint32_t sampleRate = 0, dataSize = 0;
        bool haveFmt = false, haveData = false;
        size_t offset = 12;
        while (offset + 8 <= bytes.size())
        {
            const uint32_t chunkSize = ReadLE32(bytes, offset + 4);
            const size_t payload = offset + 8;
            if (payload + chunkSize > bytes.size())
            {
                error = "WAV chunk is truncated";
                hint = "Re-export the sound as uncompressed PCM WAV or OGG.";
                return nullptr;
            }
            if (std::memcmp(bytes.data() + offset, "fmt ", 4) == 0 && chunkSize >= 16)
            {
                formatTag = ReadLE16(bytes, payload);
                channels = ReadLE16(bytes, payload + 2);
                sampleRate = ReadLE32(bytes, payload + 4);
                blockAlign = ReadLE16(bytes, payload + 12);
                bits = ReadLE16(bytes, payload + 14);
                haveFmt = true;
            }
            else if (std::memcmp(bytes.data() + offset, "data", 4) == 0)
            {
                dataSize = chunkSize;
                haveData = true;
            }
            offset = payload + chunkSize + (chunkSize & 1u);
        }
        const bool pcm = formatTag == 1 || formatTag == 3 || formatTag == 0xFFFE;
        if (!haveFmt || !haveData || !pcm || channels == 0 || sampleRate == 0 ||
            blockAlign == 0 || !(bits == 8 || bits == 16 || bits == 24 || bits == 32))
        {
            error = "WAV is missing a valid fmt/data chunk or uses an unsupported encoding";
            hint = "Use PCM 8/16/24/32-bit or IEEE float WAV; compressed sources should be OGG or MP3.";
            return nullptr;
        }
        asset->format = formatTag == 3 ? "WAV float" : "WAV PCM";
        asset->channels = channels;
        asset->sampleRate = static_cast<int>(sampleRate);
        asset->frameCount = dataSize / blockAlign;
        asset->durationSeconds = static_cast<float>(asset->frameCount) /
                                 static_cast<float>(sampleRate);
        return asset;
    }

    if (bytes.size() >= 4 && std::memcmp(bytes.data(), "OggS", 4) == 0)
        asset->format = "Ogg";
    else if (bytes.size() >= 4 && std::memcmp(bytes.data(), "fLaC", 4) == 0)
        asset->format = "FLAC";
    else if ((bytes.size() >= 3 && std::memcmp(bytes.data(), "ID3", 3) == 0) ||
             (bytes.size() >= 2 && bytes[0] == 0xFF && (bytes[1] & 0xE0) == 0xE0))
        asset->format = "MP3";
    else
    {
        error = "unrecognized audio container";
        hint = "Use RIFF WAVE, OGG Vorbis, FLAC or MP3.";
        return nullptr;
    }
    // Compressed formats are streamed by miniaudio in the engine.  The import
    // artifact stores the validated container kind plus the import settings.
    return asset;
}

std::shared_ptr<IAssetResource> DecodeArtifact(
    AssetType type, const AssetGuid& guid, const ImportJob& job,
    const std::vector<uint8_t>& payload, std::string& error)
{
    if (type == AssetType::Texture)
    {
        auto asset = std::make_shared<TextureAsset>();
        asset->type = type;
        asset->guid = guid;
        asset->sRGB = job.meta.texture.sRGB;
        if (!DecodeTextureArtifact(payload, *asset))
        {
            error = "texture artifact payload is malformed";
            return nullptr;
        }
        return asset;
    }
    if (type == AssetType::Model)
    {
        auto asset = std::make_shared<MeshAsset>();
        asset->type = type;
        asset->guid = guid;
        if (!DecodeModel(payload, asset->model) || asset->model.Meshes.empty())
        {
            error = "model artifact payload is malformed";
            return nullptr;
        }
        return asset;
    }
    if (type == AssetType::Audio)
    {
        auto asset = std::make_shared<AudioAsset>();
        asset->type = type;
        asset->guid = guid;
        asset->settings = job.meta.audio;
        if (!DecodeAudioArtifact(payload, *asset))
        {
            error = "audio artifact payload is malformed";
            return nullptr;
        }
        return asset;
    }
    auto asset = std::make_shared<RawAsset>();
    asset->type = type;
    asset->guid = guid;
    asset->bytes = payload;
    return asset;
}

ImportResult RunImportJob(const ImportJob& job)
{
    const auto start = std::chrono::steady_clock::now();
    ImportResult result;
    result.guid = job.guid;
    result.generation = job.generation;
    result.reload = job.reload;
    result.hotReload = job.hotReload;
    result.source = StatFile(job.sourcePath);
    result.meta = StatFile(AssetMeta::MetaPathFor(job.sourcePath));

    if (!result.source.exists)
    {
        FailImport(result, job, "AIE_SOURCE_MISSING", "read",
                   "source file does not exist", "Restore the file or remove the asset from the project.");
        return result;
    }
    std::vector<uint8_t> sourceBytes;
    std::string readError;
    if (!ReadWholeFile(job.sourcePath, sourceBytes, readError))
    {
        FailImport(result, job, "AIE_SOURCE_READ", "read", readError,
                   "Check file permissions and that no other program holds an exclusive lock.");
        return result;
    }
    const Fingerprint afterRead = StatFile(job.sourcePath);
    if (!afterRead.exists || afterRead.size != result.source.size ||
        afterRead.mtimeTicks != result.source.mtimeTicks)
    {
        result.source = afterRead;
        FailImport(result, job, "AIE_SOURCE_CHANGED", "read",
                   "source changed while it was being read",
                   "Save/export the file again; the next reimport will use the stable version.");
        return result;
    }

    result.contentHash = HashBytes64(sourceBytes.data(), sourceBytes.size());
    const std::string cacheKey = job.meta.CacheKey(result.contentHash);
    const AssetType type = job.meta.type;

    if (!job.bypassCache)
    {
        std::vector<uint8_t> payload;
        std::string cacheError;
        const ImportCache::ReadResult cache =
            ImportCache::Read(job.cacheRoot, job.guid, type, cacheKey, payload, cacheError);
        if (cache == ImportCache::ReadResult::Hit)
        {
            std::string decodeError;
            result.resource = DecodeArtifact(type, job.guid, job, payload, decodeError);
            if (result.resource)
            {
                result.ok = true;
                result.fromCache = true;
                result.resource->fromCache = true;
            }
            else
            {
                BINAX_LOG_WARN("AssetSystem: cache artifact for {} is unusable ({}); reimporting",
                               job.guid, decodeError);
                result.cacheWritten = true; // triggers a clean overwrite below
            }
        }
        else if (cache == ImportCache::ReadResult::Corrupt)
        {
            BINAX_LOG_WARN("AssetSystem: ignoring corrupt import cache entry: {}", cacheError);
            result.cacheWritten = true;
        }
    }

    if (!result.ok)
    {
        std::string error, hint;
        std::shared_ptr<IAssetResource> imported;
        if (type == AssetType::Texture)
        {
            imported = ImportTexture(job, sourceBytes, error, hint);
            if (!imported)
                FailImport(result, job, "AIE_TEXTURE_DECODE", "import.texture", error, hint);
        }
        else if (type == AssetType::Model)
        {
            imported = ImportModel(job, error, hint);
            if (!imported)
                FailImport(result, job, "AIE_MODEL_IMPORT", "import.model", error, hint);
        }
        else if (type == AssetType::Audio)
        {
            imported = ImportAudio(job, sourceBytes, error, hint);
            if (!imported)
                FailImport(result, job, "AIE_AUDIO_IMPORT", "import.audio", error, hint);
        }
        else
        {
            auto raw = std::make_shared<RawAsset>();
            raw->type = type;
            raw->guid = job.guid;
            raw->bytes = sourceBytes;
            imported = raw;
        }

        if (imported)
        {
            imported->guid = job.guid;
            imported->type = type;
            imported->contentHash = result.contentHash;
            imported->fromCache = false;
            result.resource = imported;
            result.ok = true;

            std::vector<uint8_t> payload;
            if (type == AssetType::Texture)
                payload = EncodeTexture(*static_cast<TextureAsset*>(imported.get()));
            else if (type == AssetType::Model)
                payload = EncodeModel(static_cast<MeshAsset*>(imported.get())->model);
            else if (type == AssetType::Audio)
                payload = EncodeAudio(*static_cast<AudioAsset*>(imported.get()));
            else
                payload = sourceBytes;

            std::string cacheError;
            if (ImportCache::Write(job.cacheRoot, job.guid, type, cacheKey, payload, cacheError))
            {
                result.cacheWritten = true;
                result.cacheBytes = payload.size();
            }
            else
            {
                BINAX_LOG_WARN("AssetSystem: could not persist import cache for {}: {}",
                               job.guid, cacheError);
            }
        }
    }

    result.milliseconds = std::chrono::duration<float, std::milli>(
        std::chrono::steady_clock::now() - start).count();
    if (result.resource)
    {
        result.resource->guid = job.guid;
        result.resource->type = type;
        result.resource->contentHash = result.contentHash;
        result.resource->fromCache = result.fromCache;
        result.resource->importMilliseconds = result.milliseconds;
    }
    return result;
}

} // namespace

struct AssetSystem::Impl
{
    struct Record
    {
        ProjectAsset asset;
        AssetMeta meta;
        fs::path sourcePath;
        fs::path metaPath;
        AssetState state = AssetState::Unloaded;
        std::shared_ptr<IAssetResource> resource;
        AssetError error;
        bool hasError = false;
        bool metaValid = false;
        std::string metaError;
        Fingerprint loadedSource;
        Fingerprint loadedMeta;
        uint64_t contentHash = 0;
        uint64_t revision = 0;
        float lastImportMilliseconds = 0.0f;
        bool fromCache = false;
        uint64_t generation = 0;
        bool pendingReload = false;
        bool pendingBypass = false;
        bool pendingHot = false;
    };

    AssetProject project;
    std::unordered_map<AssetGuid, Record> records;
    std::unordered_map<AssetGuid, std::vector<AssetGuid>> dependents;
    std::unordered_map<AssetGuid, std::vector<std::function<void(const AssetCompletion&)>>> callbacks;
    std::vector<AssetError> recentErrors;
    std::deque<ImportJob> jobs;
    std::mutex jobMutex;
    std::condition_variable jobCv;
    std::deque<ImportResult> results;
    std::mutex resultMutex;
    std::condition_variable resultCv;
    std::vector<std::thread> workers;
    bool stopWorkers = false;
    std::atomic<uint64_t> nextGeneration{1};
    float hotReloadElapsed = 0.0f;
    std::function<void(const AssetGuid&, AssetType)> resourceChanged;
    std::function<void(const AssetError&, bool)> logCallback;

    uint64_t cacheHits = 0;
    uint64_t cacheMisses = 0;
    uint64_t cacheBytesWritten = 0;
    uint64_t reimports = 0;
    uint64_t hotReloads = 0;
    uint64_t resourceReuses = 0;

    Impl()
    {
        StartWorkers();
    }

    ~Impl()
    {
        StopWorkers();
    }

    void StartWorkers()
    {
        if (!workers.empty())
            return;
        stopWorkers = false;
        // One worker is enough for small projects; a second lets a model and a
        // texture import concurrently without starving the main/render thread.
        for (int i = 0; i < 2; ++i)
            workers.emplace_back([this]() { WorkerLoop(); });
    }

    void WorkerLoop()
    {
        for (;;)
        {
            ImportJob job;
            {
                std::unique_lock<std::mutex> lock(jobMutex);
                jobCv.wait(lock, [this]() { return stopWorkers || !jobs.empty(); });
                if (stopWorkers)
                    return;
                job = std::move(jobs.front());
                jobs.pop_front();
            }
            ImportResult result = RunImportJob(job);
            {
                std::lock_guard<std::mutex> lock(resultMutex);
                results.push_back(std::move(result));
            }
            resultCv.notify_all();
        }
    }

    void StopWorkers()
    {
        {
            std::lock_guard<std::mutex> lock(jobMutex);
            if (stopWorkers)
                return;
            stopWorkers = true;
            jobs.clear();
        }
        jobCv.notify_all();
        for (auto& worker : workers)
            if (worker.joinable())
                worker.join();
        workers.clear();
        std::lock_guard<std::mutex> lock(resultMutex);
        results.clear();
    }

    void ClearRuntimeState()
    {
        records.clear();
        callbacks.clear();
        dependents.clear();
        recentErrors.clear();
        hotReloadElapsed = 0.0f;
        {
            std::lock_guard<std::mutex> lock(jobMutex);
            jobs.clear();
        }
        {
            std::lock_guard<std::mutex> lock(resultMutex);
            results.clear();
        }
        cacheHits = cacheMisses = cacheBytesWritten = 0;
        reimports = hotReloads = resourceReuses = 0;
    }

    bool LoadMetaForRecord(Record& record, bool createIfMissing, std::string& error)
    {
        record.metaPath = AssetMeta::MetaPathFor(record.sourcePath);
        std::error_code ec;
        if (!fs::exists(record.metaPath, ec) || ec)
        {
            if (!createIfMissing)
            {
                error = "metadata sidecar is missing: " + Paths::ToUtf8(record.metaPath);
                record.metaValid = false;
                record.metaError = error;
                return false;
            }
            AssetMeta meta;
            meta.guid = record.asset.guid;
            meta.type = record.asset.type;
            meta.importer = std::string("binax.") + AssetTypeName(record.asset.type);
            meta.source = record.asset.source;
            if (!meta.Save(record.metaPath, error))
            {
                record.metaValid = false;
                record.metaError = error;
                return false;
            }
            BINAX_LOG_WARN("AssetSystem: recreated missing sidecar for {} ({})",
                           record.asset.guid, record.asset.source);
        }

        AssetMeta meta;
        if (!AssetMeta::Load(record.metaPath, meta, error))
        {
            record.metaValid = false;
            record.metaError = error;
            // Keep the identity needed to display the broken record in UI.
            record.meta = {};
            record.meta.guid = record.asset.guid;
            record.meta.type = record.asset.type;
            record.meta.source = record.asset.source;
            record.loadedMeta = StatFile(record.metaPath);
            return false;
        }
        if (meta.guid != record.asset.guid)
        {
            error = "sidecar GUID " + meta.guid +
                    " does not match project GUID " + record.asset.guid;
            record.metaValid = false;
            record.metaError = error;
            record.loadedMeta = StatFile(record.metaPath);
            return false;
        }
        if (meta.type != record.asset.type)
        {
            error = "sidecar type '" + std::string(AssetTypeName(meta.type)) +
                    "' does not match project type '" +
                    AssetTypeName(record.asset.type) + "'";
            record.metaValid = false;
            record.metaError = error;
            record.loadedMeta = StatFile(record.metaPath);
            return false;
        }
        record.meta = std::move(meta);
        record.metaValid = true;
        record.metaError.clear();
        record.loadedMeta = StatFile(record.metaPath);
        return true;
    }

    void RebuildDependents()
    {
        dependents.clear();
        for (const auto& [guid, record] : records)
        {
            for (const AssetGuid& dep : record.meta.dependencies)
            {
                auto& list = dependents[dep];
                if (std::find(list.begin(), list.end(), guid) == list.end())
                    list.push_back(guid);
            }
        }
        for (auto& [guid, list] : dependents)
            std::sort(list.begin(), list.end());
    }

    Record* FindRecord(const AssetGuid& guid)
    {
        auto it = records.find(guid);
        return it == records.end() ? nullptr : &it->second;
    }

    const Record* FindRecord(const AssetGuid& guid) const
    {
        auto it = records.find(guid);
        return it == records.end() ? nullptr : &it->second;
    }

    void AddToHistory(const AssetError& error)
    {
        recentErrors.insert(recentErrors.begin(), error);
        if (recentErrors.size() > 64)
            recentErrors.resize(64);
    }

    void ReportFailure(AssetError error)
    {
        error.revision = error.revision ? error.revision :
                         (FindRecord(error.guid) ? FindRecord(error.guid)->revision : 0);
        AddToHistory(error);
        BINAX_LOG_ERROR("Asset error [{}] {} ({}): {} Hint: {}",
                        error.code, error.source, error.guid, error.message, error.hint);
        if (logCallback)
            logCallback(error, true);
    }

    AssetCompletion MakeCompletion(const Record& record, bool ok, bool reload)
    {
        AssetCompletion completion;
        completion.guid = record.asset.guid;
        completion.state = record.state;
        completion.ok = ok;
        completion.reload = reload;
        completion.resource = record.resource;
        completion.error = record.error;
        return completion;
    }

    void NotifyCompletion(Record& record, bool ok, bool reload)
    {
        auto callbacksIt = callbacks.find(record.asset.guid);
        if (callbacksIt == callbacks.end())
            return;
        std::vector<std::function<void(const AssetCompletion&)>> pending =
            std::move(callbacksIt->second);
        callbacks.erase(callbacksIt);
        AssetCompletion completion = MakeCompletion(record, ok, reload);
        for (auto& callback : pending)
            if (callback)
                callback(completion);
    }

    void FailRecord(Record& record, const AssetError& error, bool reload)
    {
        record.state = AssetState::Failed;
        record.error = error;
        record.hasError = true;
        record.pendingReload = record.pendingBypass = record.pendingHot = false;
        ReportFailure(error);
        NotifyCompletion(record, false, reload || record.resource != nullptr);
    }

    bool ValidateDependencies(const AssetGuid& guid, std::set<AssetGuid>& visiting,
                              std::set<AssetGuid>& done, std::string& code,
                              std::string& message) const
    {
        if (done.count(guid))
            return true;
        if (!visiting.insert(guid).second)
        {
            code = "AIE_DEPENDENCY_CYCLE";
            message = "dependency cycle involves asset " + guid;
            return false;
        }
        const Record* record = FindRecord(guid);
        if (!record)
        {
            code = "AIE_DEPENDENCY_MISSING";
            message = "asset " + guid + " is not registered in the project";
            return false;
        }
        for (const AssetGuid& dependency : record->meta.dependencies)
        {
            if (!FindRecord(dependency))
            {
                code = "AIE_DEPENDENCY_MISSING";
                message = "asset " + guid + " depends on unknown GUID " + dependency;
                return false;
            }
            if (!ValidateDependencies(dependency, visiting, done, code, message))
            {
                if (code == "AIE_DEPENDENCY_MISSING" && message.find("depends on") ==
                    std::string::npos)
                    message = "asset " + guid + " -> " + message;
                else if (code == "AIE_DEPENDENCY_CYCLE" && message.find(guid) ==
                         std::string::npos)
                    message = "asset " + guid + " -> " + message;
                return false;
            }
        }
        visiting.erase(guid);
        done.insert(guid);
        return true;
    }

    void QueueJob(Record& record, bool reload, bool bypassCache, bool hotReload)
    {
        ImportJob job;
        job.guid = record.asset.guid;
        job.generation = nextGeneration.fetch_add(1, std::memory_order_relaxed);
        job.meta = record.meta;
        job.sourcePath = record.sourcePath;
        job.cacheRoot = project.GetCacheDir();
        job.bypassCache = bypassCache;
        // "reload" in logs/counters means a previously published resource was
        // replaced.  A first import triggered by Set*Settings is still a first
        // import even though its state machine requested a forced import.
        job.reload = record.resource != nullptr;
        job.hotReload = hotReload && job.reload;
        record.generation = job.generation;
        record.state = AssetState::Queued;
        record.pendingReload = record.pendingBypass = record.pendingHot = false;
        {
            std::lock_guard<std::mutex> lock(jobMutex);
            jobs.push_back(std::move(job));
        }
        jobCv.notify_one();
    }

    void EnqueueRecursive(const AssetGuid& guid, bool reload, bool bypassCache,
                          bool hotReload, std::set<AssetGuid>& visiting)
    {
        Record* record = FindRecord(guid);
        if (!record)
            return;
        if (record->state == AssetState::Queued || record->state == AssetState::Loading ||
            record->state == AssetState::WaitingDependencies)
            return;
        if (record->state == AssetState::Ready && !reload)
            return;
        if (!visiting.insert(guid).second)
            return; // protected by ValidateDependencies at the request boundary

        bool allReady = true;
        for (const AssetGuid& dependency : record->meta.dependencies)
        {
            Record* dep = FindRecord(dependency);
            if (!dep)
            {
                allReady = false;
                continue;
            }
            if (dep->state != AssetState::Ready)
                EnqueueRecursive(dependency, reload, false, hotReload, visiting);
            else if (reload)
                EnqueueRecursive(dependency, true, false, hotReload, visiting);
            if (dep->state != AssetState::Ready)
                allReady = false;
        }
        visiting.erase(guid);

        if (!allReady)
        {
            record->state = AssetState::WaitingDependencies;
            record->pendingReload = record->pendingReload || reload;
            record->pendingBypass = record->pendingBypass || bypassCache;
            record->pendingHot = record->pendingHot || hotReload;
            return;
        }
        QueueJob(*record, reload, bypassCache, hotReload);
    }

    bool Request(const AssetGuid& guid, std::function<void(const AssetCompletion&)> callback,
                 bool reload, bool bypassCache, bool hotReload)
    {
        Record* record = FindRecord(guid);
        if (!record)
        {
            AssetError error = MakeError(guid, {}, "AIE_UNKNOWN_ASSET", "project",
                                         "asset GUID is not present in the open project",
                                         "Rescan the project or verify that the GUID is correct.");
            AddToHistory(error);
            if (callback)
            {
                AssetCompletion completion;
                completion.guid = guid;
                completion.state = AssetState::Failed;
                completion.ok = false;
                completion.error = error;
                callback(completion);
            }
            return false;
        }
        if (record->state == AssetState::Ready && !reload)
        {
            ++resourceReuses;
            if (callback)
                callback(MakeCompletion(*record, true, false));
            return true;
        }
        if (callback)
            callbacks[guid].push_back(std::move(callback));
        if (record->state == AssetState::Queued || record->state == AssetState::Loading ||
            record->state == AssetState::WaitingDependencies)
        {
            // A settings/dependency change or explicit reimport arriving while
            // the previous import is in flight must run again once it finishes.
            // Otherwise the old artifact could be finalized with new metadata.
            if (reload || bypassCache)
            {
                record->pendingReload = record->pendingReload || reload;
                record->pendingBypass = record->pendingBypass || bypassCache;
                record->pendingHot = record->pendingHot || hotReload;
            }
            return true;
        }

        if (!record->metaValid)
        {
            std::string metaError;
            if (!LoadMetaForRecord(*record, true, metaError))
            {
                FailRecord(*record, MakeError(guid, record->asset.source, "AIE_META_INVALID",
                                              "metadata", metaError,
                                              "Fix or delete the .bxspec sidecar; a missing sidecar is recreated with the project GUID.",
                                              record->revision),
                           reload);
                return true;
            }
            RebuildDependents();
        }

        std::string code, message;
        std::set<AssetGuid> visiting, done;
        if (!ValidateDependencies(guid, visiting, done, code, message))
        {
            std::string hint = code == "AIE_DEPENDENCY_CYCLE"
                ? "Remove one of the dependency edges in the asset's .bxspec."
                : "Restore the referenced asset or remove the stale dependency GUID.";
            FailRecord(*record, MakeError(guid, record->asset.source, code, "dependencies",
                                          message, hint, record->revision), reload);
            return true;
        }
        visiting.clear();
        EnqueueRecursive(guid, reload, bypassCache, hotReload, visiting);
        return true;
    }

    bool FinalizeResource(Record& record, std::shared_ptr<IAssetResource>& resource,
                          AssetError& error)
    {
        if (resource->type == AssetType::Texture)
        {
            auto texture = std::static_pointer_cast<TextureAsset>(resource);
            if (GLAD_GL_VERSION_3_0)
            {
                auto wrapMode = [](TextureWrap wrap) {
                    switch (wrap)
                    {
                    case TextureWrap::Clamp: return TextureAddressMode::Clamp;
                    case TextureWrap::Mirror: return TextureAddressMode::Mirror;
                    default: return TextureAddressMode::Repeat;
                    }
                };
                texture->gpuTexture = Texture::CreateFromPixels(
                    texture->width, texture->height, texture->channels,
                    texture->pixels.data(), record.meta.texture.sRGB,
                    record.meta.texture.generateMipmaps,
                    wrapMode(record.meta.texture.wrapU),
                    wrapMode(record.meta.texture.wrapV),
                    record.meta.texture.filter == TextureFilter::Nearest);
                if (!texture->gpuTexture)
                {
                    error = MakeError(record.asset.guid, record.asset.source,
                                      "AIE_GPU_UPLOAD", "finalize.texture",
                                      "OpenGL could not create a texture from imported pixels",
                                      "Check the OpenGL context and available texture memory.",
                                      record.revision);
                    return false;
                }
            }
        }
        else if (resource->type == AssetType::Model)
        {
            auto meshAsset = std::static_pointer_cast<MeshAsset>(resource);
            meshAsset->meshHandles.clear();
            meshAsset->meshHandles.reserve(meshAsset->model.Meshes.size());
            for (size_t i = 0; i < meshAsset->model.Meshes.size(); ++i)
            {
                const ImportedMesh& mesh = meshAsset->model.Meshes[i];
                MeshSkinData skin;
                if (mesh.HasSkin && !mesh.BoneRemap.empty())
                {
                    skin.HasSkin = true;
                    skin.BoneRemap = mesh.BoneRemap;
                    skin.SkeletonName = meshAsset->model.Skeleton.Name;
                    skin.Skeleton = SkeletonLibrary::Get().Find(skin.SkeletonName);
                }
                const std::string name = "asset:" + record.asset.guid + ":" +
                                         std::to_string(i) + ":" + mesh.Name;
                const MeshHandle handle = MeshLibrary::Get().AddOrReplace(
                    name, mesh.Data.Vertices, mesh.Data.Indices, skin);
                if (handle == kInvalidMesh)
                {
                    error = MakeError(record.asset.guid, record.asset.source,
                                      "AIE_GPU_UPLOAD", "finalize.model",
                                      "could not register imported mesh " + std::to_string(i),
                                      "Check the mesh geometry and the mesh library state.",
                                      record.revision);
                    return false;
                }
                meshAsset->meshHandles.push_back(handle);
            }
        }
        return true;
    }

    void CollectCompleted()
    {
        std::deque<ImportResult> batch;
        {
            std::lock_guard<std::mutex> lock(resultMutex);
            batch.swap(results);
        }
        for (ImportResult& result : batch)
        {
            Record* record = FindRecord(result.guid);
            if (!record || record->generation != result.generation)
                continue; // stale completion from a cancelled/superseded import
            record->loadedSource = result.source;
            record->loadedMeta = result.meta;
            record->contentHash = result.contentHash;
            record->lastImportMilliseconds = result.milliseconds;
            record->fromCache = result.fromCache;

            if (result.ok && result.resource)
            {
                const uint64_t nextRevision = record->revision + 1;
                result.resource->revision = nextRevision;
                AssetError finalizeError;
                if (!FinalizeResource(*record, result.resource, finalizeError))
                {
                    finalizeError.revision = record->revision;
                    FailRecord(*record, finalizeError, result.reload);
                    AdvanceWaiting();
                    continue;
                }
                record->revision = nextRevision;
                record->resource = std::move(result.resource);
                record->state = AssetState::Ready;
                record->hasError = false;
                record->error = {};
                record->metaValid = true;
                if (result.fromCache) ++cacheHits; else ++cacheMisses;
                if (result.cacheWritten) cacheBytesWritten += result.cacheBytes;
                if (result.reload)
                {
                    ++reimports;
                    if (result.hotReload) ++hotReloads;
                }
                BINAX_LOG_INFO("AssetSystem: {} {} [{}] in {:.2f} ms ({}; rev {})",
                               result.reload ? "reloaded" : "loaded",
                               record->asset.source, result.guid,
                               result.milliseconds,
                               result.fromCache ? "cache hit" : "imported",
                               nextRevision);
                const AssetGuid finishedGuid = record->asset.guid;
                const AssetType finishedType = record->asset.type;
                const bool rerun = record->pendingReload || record->pendingBypass;
                const bool rerunBypass = record->pendingBypass;
                const bool rerunHot = record->pendingHot;
                record->pendingReload = record->pendingBypass =
                    record->pendingHot = false;
                NotifyCompletion(*record, true, result.reload);
                if (resourceChanged)
                    resourceChanged(finishedGuid, finishedType);
                if (rerun)
                {
                    Request(finishedGuid, {}, true, rerunBypass, rerunHot);
                }
                else
                {
                    EnqueueDependents(finishedGuid);
                }
            }
            else
            {
                const bool rerun = record->pendingReload || record->pendingBypass;
                const bool bypass = record->pendingBypass;
                const bool hot = record->pendingHot;
                if (!result.fromCache) ++cacheMisses;
                if (result.cacheWritten) cacheBytesWritten += result.cacheBytes;
                AssetError error = result.error;
                if (!error.IsValid())
                    error = MakeError(result.guid, record->asset.source,
                                      "AIE_IMPORT_FAILED", "import",
                                      "asset import failed without a diagnostic",
                                      "Check the engine log and the source file.",
                                      record->revision);
                error.revision = record->revision;
                FailRecord(*record, error, result.reload);
                if (rerun)
                    Request(record->asset.guid, {}, true, bypass, hot);
            }
            AdvanceWaiting();
        }
    }

    void AdvanceWaiting()
    {
        bool changed = true;
        while (changed)
        {
            changed = false;
            std::vector<AssetGuid> waiting;
            for (const auto& [guid, record] : records)
                if (record.state == AssetState::WaitingDependencies)
                    waiting.push_back(guid);
            for (const AssetGuid& guid : waiting)
            {
                Record* record = FindRecord(guid);
                if (!record || record->state != AssetState::WaitingDependencies)
                    continue;
                bool allReady = true;
                AssetError dependencyError;
                for (const AssetGuid& dependency : record->meta.dependencies)
                {
                    Record* dep = FindRecord(dependency);
                    if (!dep)
                    {
                        dependencyError = MakeError(
                            guid, record->asset.source, "AIE_DEPENDENCY_MISSING",
                            "dependencies", "asset depends on unknown GUID " + dependency,
                            "Restore the referenced asset or remove the stale dependency.",
                            record->revision);
                        break;
                    }
                    if (dep->state == AssetState::Failed)
                    {
                        dependencyError = MakeError(
                            guid, record->asset.source, "AIE_DEPENDENCY_FAILED",
                            "dependencies", "dependency " + dependency + " (" +
                            dep->asset.source + ") failed: " + dep->error.message,
                            "Fix the dependency first, then reimport this asset.",
                            record->revision);
                        break;
                    }
                    if (dep->state != AssetState::Ready)
                        allReady = false;
                }
                if (dependencyError.IsValid())
                {
                    FailRecord(*record, dependencyError, record->pendingReload);
                    changed = true;
                }
                else if (allReady)
                {
                    QueueJob(*record, record->pendingReload, record->pendingBypass,
                             record->pendingHot);
                    changed = true;
                }
            }
        }
    }

    void EnqueueDependents(const AssetGuid& guid)
    {
        auto it = dependents.find(guid);
        if (it == dependents.end())
            return;
        const std::vector<AssetGuid> list = it->second;
        for (const AssetGuid& dependentGuid : list)
        {
            Record* dependent = FindRecord(dependentGuid);
            // WaitingDependencies records are already handled by
            // AdvanceWaiting; only independent ready dependents need a reload.
            if (dependent && dependent->state == AssetState::Ready &&
                dependent->resource)
                QueueJob(*dependent, true, false, false);
        }
    }

    void RescanHotReload()
    {
        if (!project.IsHotReloadEnabled())
            return;
        std::vector<AssetGuid> candidates;
        for (const auto& [guid, record] : records)
        {
            if (record.state == AssetState::Queued || record.state == AssetState::Loading ||
                record.state == AssetState::WaitingDependencies)
                continue;
            if (record.state == AssetState::Unloaded && !record.resource && !record.hasError)
                continue;
            candidates.push_back(guid);
        }
        for (const AssetGuid& guid : candidates)
        {
            Record* record = FindRecord(guid);
            if (!record || record->state == AssetState::Queued ||
                record->state == AssetState::Loading ||
                record->state == AssetState::WaitingDependencies)
                continue;

            const Fingerprint sourceNow = StatFile(record->sourcePath);
            const Fingerprint metaNow = StatFile(record->metaPath);
            const bool sourceChanged = sourceNow != record->loadedSource;
            const bool metaChanged = metaNow != record->loadedMeta;
            if (!sourceChanged && !metaChanged)
                continue;

            bool reload = true;
            if (metaChanged)
            {
                AssetMeta newMeta;
                std::string metaError;
                if (!AssetMeta::Load(record->metaPath, newMeta, metaError) ||
                    newMeta.guid != record->asset.guid || newMeta.type != record->asset.type)
                {
                    if (metaError.empty())
                        metaError = "GUID or type in the edited .bxspec no longer matches the project";
                    record->loadedMeta = metaNow;
                    FailRecord(*record, MakeError(
                        guid, record->asset.source, "AIE_META_INVALID", "metadata.hotreload",
                        metaError, "Keep format/version/GUID/type unchanged; fix the JSON and save again.",
                        record->revision), true);
                    continue;
                }
                record->meta = std::move(newMeta);
                record->metaValid = true;
                record->loadedMeta = metaNow;
                RebuildDependents();
            }
            if (!sourceNow.exists)
            {
                record->loadedSource = sourceNow;
                FailRecord(*record, MakeError(
                    guid, record->asset.source, "AIE_SOURCE_MISSING", "hotreload",
                    "source file disappeared", "Restore the source file; the last imported resource stays available while it is missing.",
                    record->revision), true);
                continue;
            }
            if (reload)
            {
                BINAX_LOG_INFO("AssetSystem: hot-reload detected for {} ({})",
                               record->asset.source, guid);
                Request(guid, {}, true, false, true);
            }
        }
    }
};

AssetSystem& AssetSystem::Get()
{
    static AssetSystem instance;
    return instance;
}

AssetSystem::AssetSystem()
    : m_Impl(std::make_unique<Impl>())
{
}

AssetSystem::~AssetSystem()
{
    Shutdown();
}

bool AssetSystem::OpenProject(const std::filesystem::path& projectFile, std::string& error)
{
    m_Impl->ClearRuntimeState();
    // The editor can return to the Project Browser and open another project.
    // Shutdown() stops the import threads, so recreate them for the new session.
    m_Impl->StartWorkers();
    m_Impl->project = AssetProject{};
    if (!m_Impl->project.Load(projectFile, error))
        return false;

    for (const ProjectAsset& asset : m_Impl->project.GetAssetsSortedBySource())
    {
        Impl::Record record;
        record.asset = asset;
        m_Impl->project.ResolveSourcePath(asset.guid, record.sourcePath);
        record.metaPath = AssetMeta::MetaPathFor(record.sourcePath);
        std::string metaError;
        if (!m_Impl->LoadMetaForRecord(record, true, metaError))
        {
            record.error = MakeError(asset.guid, asset.source, "AIE_META_INVALID",
                                     "metadata", metaError,
                                     "Fix or delete the .bxspec sidecar, then request the asset again.");
            record.hasError = true;
        }
        record.loadedSource = StatFile(record.sourcePath);
        m_Impl->records.emplace(asset.guid, std::move(record));
    }
    m_Impl->RebuildDependents();
    m_Impl->hotReloadElapsed = 0.0f;
    BINAX_LOG_INFO("AssetSystem: opened project '{}' ({} assets, cache '{}')",
                   m_Impl->project.GetName(), m_Impl->records.size(),
                   Paths::ToUtf8(m_Impl->project.GetCacheDir()));
    return true;
}

bool AssetSystem::CreateProject(const std::filesystem::path& projectFile,
                                const std::string& name, std::string& error)
{
    return AssetProject::Create(projectFile, name, error);
}

bool AssetSystem::RefreshProject(std::string& error)
{
    if (!m_Impl->project.IsOpen())
    {
        error = "no project is open";
        return false;
    }
    std::vector<AssetGuid> added;
    const bool scanOk = m_Impl->project.Refresh(error, &added);
    if (!m_Impl->project.Save(error))
        return false;
    if (!scanOk)
        return false;

    std::set<AssetGuid> live;
    for (const ProjectAsset& asset : m_Impl->project.GetAssetsSortedBySource())
    {
        live.insert(asset.guid);
        if (m_Impl->records.count(asset.guid))
            continue;
        Impl::Record record;
        record.asset = asset;
        m_Impl->project.ResolveSourcePath(asset.guid, record.sourcePath);
        record.metaPath = AssetMeta::MetaPathFor(record.sourcePath);
        std::string metaError;
        if (!m_Impl->LoadMetaForRecord(record, true, metaError))
        {
            record.error = MakeError(asset.guid, asset.source, "AIE_META_INVALID",
                                     "metadata", metaError,
                                     "Fix or delete the .bxspec sidecar, then request the asset again.");
            record.hasError = true;
        }
        record.loadedSource = StatFile(record.sourcePath);
        m_Impl->records.emplace(asset.guid, std::move(record));
    }
    for (auto it = m_Impl->records.begin(); it != m_Impl->records.end();)
    {
        if (!live.count(it->first))
            it = m_Impl->records.erase(it);
        else
            ++it;
    }
    m_Impl->RebuildDependents();
    return true;
}

bool AssetSystem::SaveProject(std::string& error)
{
    return m_Impl->project.Save(error);
}

void AssetSystem::CloseProject()
{
    m_Impl->ClearRuntimeState();
    m_Impl->project = AssetProject{};
}

void AssetSystem::Shutdown()
{
    if (!m_Impl)
        return;
    m_Impl->StopWorkers();
    m_Impl->ClearRuntimeState();
    m_Impl->project = AssetProject{};
}

bool AssetSystem::HasProject() const
{
    return m_Impl && m_Impl->project.IsOpen();
}

const AssetProject& AssetSystem::GetProject() const
{
    return m_Impl->project;
}

void AssetSystem::Tick(float deltaSeconds)
{
    if (!HasProject())
        return;
    m_Impl->CollectCompleted();
    if (!m_Impl->project.IsHotReloadEnabled())
    {
        m_Impl->hotReloadElapsed = 0.0f;
        return;
    }
    m_Impl->hotReloadElapsed += std::max(0.0f, deltaSeconds);
    if (m_Impl->hotReloadElapsed >= m_Impl->project.GetHotReloadInterval())
    {
        m_Impl->hotReloadElapsed = 0.0f;
        m_Impl->RescanHotReload();
    }
}

bool AssetSystem::RequestLoad(const AssetGuid& guid,
                              std::function<void(const AssetCompletion&)> callback)
{
    if (!HasProject())
    {
        AssetError error = MakeError(guid, {}, "AIE_NO_PROJECT", "project",
                                     "no .bxproj project is open",
                                     "Open a project before requesting assets.");
        if (callback)
        {
            AssetCompletion completion;
            completion.guid = guid;
            completion.state = AssetState::Failed;
            completion.error = error;
            callback(completion);
        }
        return false;
    }
    return m_Impl->Request(guid, std::move(callback), false, false, false);
}

std::shared_ptr<const IAssetResource> AssetSystem::Load(const AssetGuid& guid,
                                                        AssetError* error)
{
    if (error) *error = {};
    if (!HasProject())
    {
        if (error)
            *error = MakeError(guid, {}, "AIE_NO_PROJECT", "project",
                               "no .bxproj project is open",
                               "Open a project before requesting assets.");
        return nullptr;
    }
    auto* record = m_Impl->FindRecord(guid);
    if (!record)
    {
        if (error)
            *error = MakeError(guid, {}, "AIE_UNKNOWN_ASSET", "project",
                               "asset GUID is not present in the open project",
                               "Rescan the project or verify that the GUID is correct.");
        return nullptr;
    }
    if (record->state == AssetState::Ready)
    {
        ++m_Impl->resourceReuses;
        return record->resource;
    }
    if (!m_Impl->Request(guid, {}, false, false, false))
        return nullptr;
    for (;;)
    {
        m_Impl->CollectCompleted();
        record = m_Impl->FindRecord(guid);
        if (!record)
            return nullptr;
        if (record->state == AssetState::Ready)
            return record->resource;
        if (record->state == AssetState::Failed)
        {
            if (error) *error = record->error;
            return nullptr;
        }
        std::unique_lock<std::mutex> lock(m_Impl->resultMutex);
        m_Impl->resultCv.wait_for(lock, std::chrono::milliseconds(4));
    }
}

std::shared_ptr<const IAssetResource> AssetSystem::Acquire(const AssetGuid& guid) const
{
    const auto* record = m_Impl->FindRecord(guid);
    return record ? record->resource : nullptr;
}

std::shared_ptr<const TextureAsset> AssetSystem::LoadTexture(const AssetGuid& guid,
                                                              AssetError* error)
{
    std::shared_ptr<const IAssetResource> resource = Load(guid, error);
    if (!resource)
        return nullptr;
    if (resource->type != AssetType::Texture)
    {
        if (error)
        {
            const auto* record = m_Impl->FindRecord(guid);
            *error = MakeError(guid, record ? record->asset.source : std::string{},
                               "AIE_TYPE_MISMATCH", "request",
                               "asset is not a texture", "Use the correct typed load API.");
        }
        return nullptr;
    }
    return std::static_pointer_cast<const TextureAsset>(resource);
}

std::shared_ptr<const MeshAsset> AssetSystem::LoadMesh(const AssetGuid& guid,
                                                        AssetError* error)
{
    std::shared_ptr<const IAssetResource> resource = Load(guid, error);
    if (!resource)
        return nullptr;
    if (resource->type != AssetType::Model)
    {
        if (error)
        {
            const auto* record = m_Impl->FindRecord(guid);
            *error = MakeError(guid, record ? record->asset.source : std::string{},
                               "AIE_TYPE_MISMATCH", "request",
                               "asset is not a model", "Use the correct typed load API.");
        }
        return nullptr;
    }
    return std::static_pointer_cast<const MeshAsset>(resource);
}

std::shared_ptr<const AudioAsset> AssetSystem::LoadAudio(const AssetGuid& guid,
                                                          AssetError* error)
{
    std::shared_ptr<const IAssetResource> resource = Load(guid, error);
    if (!resource)
        return nullptr;
    if (resource->type != AssetType::Audio)
    {
        if (error)
        {
            const auto* record = m_Impl->FindRecord(guid);
            *error = MakeError(guid, record ? record->asset.source : std::string{},
                               "AIE_TYPE_MISMATCH", "request",
                               "asset is not an audio clip", "Use the correct typed load API.");
        }
        return nullptr;
    }
    return std::static_pointer_cast<const AudioAsset>(resource);
}

bool AssetSystem::Reimport(const AssetGuid& guid, bool bypassCache)
{
    if (!HasProject() || !m_Impl->FindRecord(guid))
        return false;
    return m_Impl->Request(guid, {}, true, bypassCache, false);
}

uint32_t AssetSystem::ReimportAll(bool bypassCache)
{
    if (!HasProject())
        return 0;
    uint32_t started = 0;
    std::vector<AssetGuid> guids;
    for (const auto& [guid, record] : m_Impl->records)
        guids.push_back(guid);
    std::sort(guids.begin(), guids.end());
    for (const AssetGuid& guid : guids)
        if (Reimport(guid, bypassCache))
            ++started;
    return started;
}

bool AssetSystem::SetTextureSettings(const AssetGuid& guid,
                                     const TextureImportSettings& settings,
                                     std::string& error)
{
    auto* record = m_Impl->FindRecord(guid);
    if (!record || record->asset.type != AssetType::Texture)
    {
        error = "asset is not a texture";
        return false;
    }
    if (settings.maxSize < 0 || settings.maxSize > 32768)
    {
        error = "texture maxSize must be in [0, 32768]";
        return false;
    }
    if (!record->metaValid)
    {
        error = record->metaError;
        return false;
    }
    record->meta.texture = settings;
    if (!record->meta.Save(record->metaPath, error))
        return false;
    record->loadedMeta = StatFile(record->metaPath);
    return m_Impl->Request(guid, {}, true, true, false);
}

bool AssetSystem::SetModelSettings(const AssetGuid& guid,
                                   const ModelImportSettings& settings,
                                   std::string& error)
{
    auto* record = m_Impl->FindRecord(guid);
    if (!record || record->asset.type != AssetType::Model)
    {
        error = "asset is not a model";
        return false;
    }
    if (!(settings.scale > 0.0f) || settings.scale > 100000.0f)
    {
        error = "model scale must be in (0, 100000]";
        return false;
    }
    if (!record->metaValid)
    {
        error = record->metaError;
        return false;
    }
    record->meta.model = settings;
    if (!record->meta.Save(record->metaPath, error))
        return false;
    record->loadedMeta = StatFile(record->metaPath);
    return m_Impl->Request(guid, {}, true, true, false);
}

bool AssetSystem::SetAudioSettings(const AssetGuid& guid,
                                   const AudioImportSettings& settings,
                                   std::string& error)
{
    auto* record = m_Impl->FindRecord(guid);
    if (!record || record->asset.type != AssetType::Audio)
    {
        error = "asset is not audio";
        return false;
    }
    if (settings.gain < 0.0f || settings.gain > 16.0f ||
        settings.pitch < 0.05f || settings.pitch > 8.0f)
    {
        error = "audio gain must be in [0, 16] and pitch in [0.05, 8]";
        return false;
    }
    if (!record->metaValid)
    {
        error = record->metaError;
        return false;
    }
    record->meta.audio = settings;
    if (!record->meta.Save(record->metaPath, error))
        return false;
    record->loadedMeta = StatFile(record->metaPath);
    return m_Impl->Request(guid, {}, true, true, false);
}

bool AssetSystem::SetDependencies(const AssetGuid& guid,
                                  const std::vector<AssetGuid>& dependencies,
                                  std::string& error)
{
    auto* record = m_Impl->FindRecord(guid);
    if (!record)
    {
        error = "unknown asset GUID " + guid;
        return false;
    }
    std::vector<AssetGuid> unique;
    for (const AssetGuid& dependency : dependencies)
    {
        if (dependency == guid)
        {
            error = "an asset cannot depend on itself";
            return false;
        }
        if (!IsValidAssetGuid(dependency) || !m_Impl->FindRecord(dependency))
        {
            error = "dependency GUID is invalid or not in this project: " + dependency;
            return false;
        }
        if (std::find(unique.begin(), unique.end(), dependency) == unique.end())
            unique.push_back(dependency);
    }

    const std::vector<AssetGuid> previous = record->meta.dependencies;
    record->meta.dependencies = unique;
    record->metaValid = true;
    std::string code, message;
    std::set<AssetGuid> visiting, done;
    if (!m_Impl->ValidateDependencies(guid, visiting, done, code, message))
    {
        record->meta.dependencies = previous;
        error = message;
        return false;
    }
    if (!record->meta.Save(record->metaPath, error))
    {
        record->meta.dependencies = previous;
        return false;
    }
    record->loadedMeta = StatFile(record->metaPath);
    m_Impl->RebuildDependents();
    return m_Impl->Request(guid, {}, true, false, false);
}

AssetState AssetSystem::GetState(const AssetGuid& guid) const
{
    const auto* record = m_Impl->FindRecord(guid);
    return record ? record->state : AssetState::Unloaded;
}

bool AssetSystem::GetMeta(const AssetGuid& guid, AssetMeta& out) const
{
    const auto* record = m_Impl->FindRecord(guid);
    if (!record)
        return false;
    out = record->meta;
    return true;
}

bool AssetSystem::GetLastError(const AssetGuid& guid, AssetError& out) const
{
    const auto* record = m_Impl->FindRecord(guid);
    if (!record || !record->hasError)
        return false;
    out = record->error;
    return true;
}

std::vector<AssetError> AssetSystem::GetRecentErrors() const
{
    return m_Impl->recentErrors;
}

std::vector<AssetInfo> AssetSystem::GetAssetInfos() const
{
    std::vector<AssetInfo> infos;
    infos.reserve(m_Impl->records.size());
    for (const auto& [guid, record] : m_Impl->records)
    {
        AssetInfo info;
        info.asset = record.asset;
        info.state = record.state;
        info.hasResource = record.resource != nullptr;
        info.fromCache = record.fromCache;
        info.metaValid = record.metaValid;
        info.contentHash = record.contentHash;
        info.revision = record.revision;
        info.lastImportMilliseconds = record.lastImportMilliseconds;
        info.dependencies = record.meta.dependencies;
        if (record.hasError)
            info.lastError = record.error;
        if (record.resource)
        {
            if (record.resource->type == AssetType::Texture)
            {
                auto texture = std::static_pointer_cast<const TextureAsset>(record.resource);
                info.width = texture->width;
                info.height = texture->height;
            }
            else if (record.resource->type == AssetType::Model)
            {
                auto mesh = std::static_pointer_cast<const MeshAsset>(record.resource);
                info.meshCount = static_cast<uint32_t>(mesh->model.Meshes.size());
                for (const auto& part : mesh->model.Meshes)
                {
                    info.vertexCount += static_cast<uint32_t>(part.Data.Vertices.size());
                    info.indexCount += static_cast<uint32_t>(part.Data.Indices.size());
                }
            }
        }
        infos.push_back(std::move(info));
    }
    std::sort(infos.begin(), infos.end(), [](const AssetInfo& a, const AssetInfo& b) {
        if (a.asset.source != b.asset.source) return a.asset.source < b.asset.source;
        return a.asset.guid < b.asset.guid;
    });
    return infos;
}

AssetStats AssetSystem::GetStats() const
{
    AssetStats stats;
    stats.known = static_cast<uint32_t>(m_Impl->records.size());
    for (const auto& [guid, record] : m_Impl->records)
    {
        switch (record.state)
        {
        case AssetState::Ready: ++stats.loaded; break;
        case AssetState::Queued: ++stats.queued; break;
        case AssetState::Loading: ++stats.loading; break;
        case AssetState::WaitingDependencies: ++stats.waiting; break;
        case AssetState::Failed: ++stats.failed; break;
        default: break;
        }
    }
    {
        std::lock_guard<std::mutex> lock(m_Impl->jobMutex);
        stats.activeJobs = static_cast<uint64_t>(m_Impl->jobs.size());
    }
    stats.cacheHits = m_Impl->cacheHits;
    stats.cacheMisses = m_Impl->cacheMisses;
    stats.cacheBytesWritten = m_Impl->cacheBytesWritten;
    stats.reimports = m_Impl->reimports;
    stats.hotReloads = m_Impl->hotReloads;
    stats.resourceReuses = m_Impl->resourceReuses;
    return stats;
}

bool AssetSystem::FindGuidBySource(const std::string& pathOrSource, AssetGuid& out) const
{
    const ProjectAsset* asset = m_Impl->project.FindBySource(pathOrSource);
    if (!asset)
        return false;
    out = asset->guid;
    return true;
}

bool AssetSystem::ResolveSourcePath(const AssetGuid& guid, std::filesystem::path& out) const
{
    return m_Impl->project.ResolveSourcePath(guid, out);
}

std::vector<AssetGuid> AssetSystem::GetDependents(const AssetGuid& guid) const
{
    auto it = m_Impl->dependents.find(guid);
    return it == m_Impl->dependents.end() ? std::vector<AssetGuid>{} : it->second;
}

void AssetSystem::SetResourceChangedCallback(
    std::function<void(const AssetGuid&, AssetType)> callback)
{
    m_Impl->resourceChanged = std::move(callback);
}

void AssetSystem::SetLogCallback(std::function<void(const AssetError&, bool fatal)> callback)
{
    m_Impl->logCallback = std::move(callback);
}

} // namespace Binax
