#include "Editor/MaterialPreview.h"

#include "Utils/FileIO.h"
#include "Utils/Paths.h"

#include <stb/stb_image.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <unordered_map>

namespace Binax {

namespace {

struct CachedPreviewTexture
{
    int Width = 0;
    int Height = 0;
    std::vector<unsigned char> Rgba;
    std::filesystem::file_time_type MTime{};
    bool Valid = false;
};

std::unordered_map<std::string, CachedPreviewTexture> g_TextureCache;

std::filesystem::file_time_type FileStamp(const std::filesystem::path& path)
{
    std::error_code ec;
    const auto stamp = std::filesystem::last_write_time(path, ec);
    return ec ? std::filesystem::file_time_type{} : stamp;
}

const CachedPreviewTexture* GetPreviewTexture(const std::string& storedPath)
{
    if (storedPath.empty())
        return nullptr;

    const std::filesystem::path resolved =
        Paths::FromUtf8(Paths::Resolve(storedPath));
    const auto stamp = FileStamp(resolved);
    auto it = g_TextureCache.find(storedPath);
    if (it != g_TextureCache.end() && it->second.Valid &&
        it->second.MTime == stamp)
        return &it->second;

    CachedPreviewTexture entry;
    entry.MTime = stamp;

    std::FILE* file = OpenFileUtf8(Paths::ToUtf8(resolved));
    if (!file)
        return nullptr;

    stbi_set_flip_vertically_on_load(0);
    int width = 0, height = 0, channels = 0;
    unsigned char* pixels =
        stbi_load_from_file(file, &width, &height, &channels, 4);
    std::fclose(file);
    if (!pixels || width <= 0 || height <= 0)
    {
        if (pixels) stbi_image_free(pixels);
        return nullptr;
    }

    // Keep previews cheap even when the source is a 4K/8K texture.  The full
    // resolution asset is still used by the renderer.
    constexpr int kMaxPreviewSize = 256;
    const int scale = std::max(width, height);
    if (scale <= kMaxPreviewSize)
    {
        entry.Width = width;
        entry.Height = height;
        entry.Rgba.assign(pixels, pixels + (size_t)width * height * 4u);
    }
    else
    {
        const double ratio = (double)kMaxPreviewSize / (double)scale;
        entry.Width = std::max(1, (int)std::lround(width * ratio));
        entry.Height = std::max(1, (int)std::lround(height * ratio));
        entry.Rgba.assign((size_t)entry.Width * entry.Height * 4u, 0);
        for (int y = 0; y < entry.Height; ++y)
        {
            const int sy0 = (int)((long long)y * height / entry.Height);
            const int sy1 = std::max(sy0 + 1,
                                     (int)((long long)(y + 1) * height / entry.Height));
            for (int x = 0; x < entry.Width; ++x)
            {
                const int sx0 = (int)((long long)x * width / entry.Width);
                const int sx1 = std::max(sx0 + 1,
                                         (int)((long long)(x + 1) * width / entry.Width));
                std::uint64_t sum[4] = { 0, 0, 0, 0 };
                std::uint64_t count = 0;
                for (int sy = sy0; sy < sy1 && sy < height; ++sy)
                {
                    for (int sx = sx0; sx < sx1 && sx < width; ++sx)
                    {
                        const unsigned char* src =
                            pixels + ((size_t)sy * width + sx) * 4u;
                        sum[0] += src[0]; sum[1] += src[1];
                        sum[2] += src[2]; sum[3] += src[3];
                        ++count;
                    }
                }
                unsigned char* dst =
                    entry.Rgba.data() + ((size_t)y * entry.Width + x) * 4u;
                const std::uint64_t inv = count ? count : 1;
                for (int c = 0; c < 4; ++c)
                    dst[c] = (unsigned char)(sum[c] / inv);
            }
        }
    }
    stbi_image_free(pixels);
    entry.Valid = true;
    auto& dst = g_TextureCache[storedPath];
    dst = std::move(entry);
    return &dst;
}

glm::vec4 SampleTexture(const CachedPreviewTexture* tex, float u, float v)
{
    if (!tex || !tex->Valid || tex->Width <= 0 || tex->Height <= 0)
        return glm::vec4(0.0f);

    u -= std::floor(u);
    v = glm::clamp(v, 0.0001f, 0.9999f);
    const float fx = u * tex->Width - 0.5f;
    const float fy = v * tex->Height - 0.5f;
    const int x0 = (int)std::floor(fx);
    const int y0 = (int)std::floor(fy);
    const float tx = fx - (float)x0;
    const float ty = fy - (float)y0;
    auto at = [&](int x, int y) -> glm::vec4
    {
        x = ((x % tex->Width) + tex->Width) % tex->Width;
        y = glm::clamp(y, 0, tex->Height - 1);
        const unsigned char* p =
            tex->Rgba.data() + ((size_t)y * tex->Width + x) * 4u;
        return glm::vec4(p[0], p[1], p[2], p[3]) / 255.0f;
    };
    const glm::vec4 a = at(x0, y0);
    const glm::vec4 b = at(x0 + 1, y0);
    const glm::vec4 c = at(x0, y0 + 1);
    const glm::vec4 d = at(x0 + 1, y0 + 1);
    return glm::mix(glm::mix(a, b, tx), glm::mix(c, d, tx), ty);
}

glm::vec3 SRGBToLinear(glm::vec3 c)
{
    return glm::pow(glm::max(c, glm::vec3(0.0f)), glm::vec3(2.2f));
}

glm::vec3 LinearToSRGB(glm::vec3 c)
{
    return glm::pow(glm::clamp(c, glm::vec3(0.0f), glm::vec3(1.0f)),
                    glm::vec3(1.0f / 2.2f));
}

} // namespace

MaterialPreviewSettings MakeMaterialPreviewSettings(
    const MaterialGPU& gpu, const MaterialEditData& edit)
{
    MaterialPreviewSettings s;
    s.Albedo = glm::clamp(
        glm::vec3(gpu.AlbedoRoughness), glm::vec3(0.0f), glm::vec3(1.0f));
    s.Roughness = glm::clamp(gpu.AlbedoRoughness.w, 0.04f, 1.0f);
    s.Metallic = glm::clamp(gpu.MetallicAOEms.x, 0.0f, 1.0f);
    s.Emissive = glm::clamp(gpu.MetallicAOEms.z, 0.0f, 10.0f);
    s.Tiling = glm::clamp(gpu.MetallicAOEms.w, 0.01f, 32.0f);
    s.AlbedoStrength = glm::clamp(gpu.StrengthB.x, 0.0f, 10.0f);
    s.NormalStrength = glm::clamp(gpu.StrengthB.y, 0.0f, 10.0f);
    s.ShaderType = static_cast<int>(edit.ShaderType);
    s.AlbedoMap = edit.AlbedoMapPath;
    s.NormalMap = edit.NormalMapPath;
    return s;
}

std::string MaterialPreviewSignature(const MaterialPreviewSettings& s)
{
    const auto stampString = [](const std::string& path)
    {
        if (path.empty())
            return std::string("-");
        std::error_code ec;
        const auto stamp = std::filesystem::last_write_time(
            Paths::FromUtf8(Paths::Resolve(path)), ec);
        return ec ? std::string("missing")
                  : std::to_string(stamp.time_since_epoch().count());
    };

    char buf[512] = {};
    std::snprintf(buf, sizeof(buf),
                  "%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%d|%s|%s|%s|%s",
                  s.Albedo.x, s.Albedo.y, s.Albedo.z, s.Roughness, s.Metallic,
                  s.Emissive, s.Tiling, s.ShaderType,
                  s.AlbedoMap.c_str(), s.NormalMap.c_str(),
                  stampString(s.AlbedoMap).c_str(),
                  stampString(s.NormalMap).c_str());
    return std::string(buf) + "|" + std::to_string(s.AlbedoStrength) + "|" +
           std::to_string(s.NormalStrength);
}

void RenderMaterialPreview(const MaterialPreviewSettings& s, int size,
                           MaterialPreviewMode mode,
                           std::vector<unsigned char>& outRgba)
{
    size = glm::clamp(size, 32, 1024);
    outRgba.assign((size_t)size * size * 4u, 0);

    const CachedPreviewTexture* albedoMap = GetPreviewTexture(s.AlbedoMap);
    const CachedPreviewTexture* normalMap = GetPreviewTexture(s.NormalMap);
    const glm::vec3 albedo = glm::clamp(s.Albedo, glm::vec3(0.0f), glm::vec3(1.0f));
    const glm::vec3 light = glm::normalize(glm::vec3(-0.42f, 0.58f, 0.70f));
    const glm::vec3 view(0.0f, 0.0f, 1.0f);
    const glm::vec3 half = glm::normalize(light + view);
    const float roughness = glm::clamp(s.Roughness, 0.04f, 1.0f);
    const float specExp = 4.0f + 180.0f * std::pow(1.0f - roughness, 3.0f);

    for (int y = 0; y < size; ++y)
    {
        for (int x = 0; x < size; ++x)
        {
            const float nx = 2.0f * ((x + 0.5f) / (float)size) - 1.0f;
            const float ny = 1.0f - 2.0f * ((y + 0.5f) / (float)size);
            const float r2 = nx * nx + ny * ny;
            if (r2 >= 1.0f)
                continue;

            const float nz = std::sqrt(std::max(0.0f, 1.0f - r2));
            const glm::vec3 baseN(nx, ny, nz);
            const float u = std::atan2(nx, nz) / 6.28318530718f + 0.5f;
            const float v = std::acos(glm::clamp(ny, -1.0f, 1.0f)) / 3.14159265359f;
            const float tu = u * s.Tiling;
            const float tv = v * s.Tiling;

            // Tangent frame for a UV sphere.
            glm::vec3 T = glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), baseN);
            const float tLen = glm::length(T);
            T = (tLen > 1e-4f) ? (T / tLen) : glm::vec3(1.0f, 0.0f, 0.0f);
            const glm::vec3 B = glm::normalize(glm::cross(baseN, T));

            glm::vec3 N = baseN;
            glm::vec3 albedoBase = albedo;
            if (const CachedPreviewTexture* tex = albedoMap)
            {
                const glm::vec4 t = SampleTexture(tex, tu, tv);
                albedoBase *= SRGBToLinear(glm::vec3(t));
            }
            albedoBase *= s.AlbedoStrength;

            glm::vec3 mappedNormal = glm::vec3(0.0f, 0.0f, 1.0f);
            if (normalMap)
            {
                const glm::vec4 t = SampleTexture(normalMap, tu, tv);
                mappedNormal = glm::vec3(t) * 2.0f - 1.0f;
                mappedNormal.x *= s.NormalStrength;
                mappedNormal.y *= s.NormalStrength;
                N = glm::normalize(T * mappedNormal.x +
                                   B * mappedNormal.y +
                                   baseN * mappedNormal.z);
            }

            const float ndl = std::max(glm::dot(N, light), 0.0f);
            const float baseNdl = std::max(glm::dot(baseN, light), 0.0f);
            glm::vec3 col;

            if (mode == MaterialPreviewMode::Normal)
            {
                const glm::vec3 encoded = mappedNormal * 0.5f + 0.5f;
                col = encoded * (0.35f + 0.65f * ndl);
            }
            else if (mode == MaterialPreviewMode::Diffuse || s.ShaderType == 2)
            {
                col = albedoBase * (0.20f + 0.80f * ndl);
                if (s.ShaderType == 2)
                    col = albedoBase * (0.55f + 0.45f * ndl);
            }
            else
            {
                const float metallic = glm::clamp(s.Metallic, 0.0f, 1.0f);
                const float fresnel = std::pow(1.0f - std::max(baseN.z, 0.0f), 3.0f);
                col = albedoBase * (0.20f + 0.80f * ndl) * (1.0f - metallic * 0.55f);
                col += glm::mix(glm::vec3(0.12f, 0.16f, 0.24f), albedoBase, metallic) *
                       (0.25f + 0.5f * metallic) * (1.0f - roughness * 0.75f) *
                       fresnel;
                const float spec = std::pow(
                    std::max(glm::dot(N, half), 0.0f), specExp) *
                    (0.10f + 0.95f * (1.0f - roughness));
                col += glm::mix(glm::vec3(1.0f), albedoBase, metallic) * spec;
                col += albedoBase * s.Emissive * 0.35f;
            }

            col = LinearToSRGB(col);
            const float aa = glm::clamp((1.0f - std::sqrt(r2)) * (size * 0.5f),
                                        0.0f, 1.0f);
            unsigned char* px = &outRgba[((size_t)y * size + x) * 4u];
            px[0] = (unsigned char)(glm::clamp(col.x, 0.0f, 1.0f) * 255.0f);
            px[1] = (unsigned char)(glm::clamp(col.y, 0.0f, 1.0f) * 255.0f);
            px[2] = (unsigned char)(glm::clamp(col.z, 0.0f, 1.0f) * 255.0f);
            px[3] = (unsigned char)(aa * 255.0f);
        }
    }
}

} // namespace Binax
