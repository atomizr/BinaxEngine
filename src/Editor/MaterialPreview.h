#pragma once

#include "Renderer/MaterialLibrary.h"

#include <glm/glm.hpp>
#include <cstdint>
#include <string>
#include <vector>

namespace Binax {

// CPU-side studio preview of a material.  The sphere sampler reads the actual
// diffuse (albedo) and tangent-space normal map files, so editor previews show
// the maps instead of only the scalar material values.
enum class MaterialPreviewMode
{
    Composite,   // lit PBR-ish sphere with diffuse + normal maps
    Diffuse,     // diffuse map / base colour on a shaded sphere
    Normal,      // tangent-space normal map decoded and shaded on a sphere
};

struct MaterialPreviewSettings
{
    glm::vec3 Albedo{ 0.8f, 0.8f, 0.8f };
    float Roughness     = 0.5f;
    float Metallic      = 0.0f;
    float Emissive      = 0.0f;
    float Tiling        = 1.0f;
    float AlbedoStrength = 1.0f;
    float NormalStrength = 1.0f;
    int   ShaderType    = 0;
    std::string AlbedoMap;
    std::string NormalMap;
};

MaterialPreviewSettings MakeMaterialPreviewSettings(
    const MaterialGPU& gpu, const MaterialEditData& edit);

// Includes file timestamps, so a hot-reloaded texture invalidates the preview.
std::string MaterialPreviewSignature(const MaterialPreviewSettings& settings);

// Produces a square RGBA8 image.  The image is transparent outside the sphere.
void RenderMaterialPreview(const MaterialPreviewSettings& settings, int size,
                           MaterialPreviewMode mode,
                           std::vector<unsigned char>& outRgba);

} // namespace Binax
