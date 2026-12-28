#include "LOD/LodSelfTest.h"

#include "ECS/Components/LodComponent.h"
#include "ECS/Components/MeshComponent.h"
#include "ECS/Systems/RenderSystem.h"
#include "LOD/LodAsset.h"
#include "LOD/LodGenerator.h"
#include "LOD/LodLibrary.h"
#include "LOD/LodSettings.h"
#include "Renderer/MeshLibrary.h"

#include <glm/glm.hpp>

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>

namespace Binax
{
namespace
{

int g_Failures = 0;

void Check(bool condition, const char* label)
{
    std::printf("[%s] %s\n", condition ? "PASS" : "FAIL", label);
    if (!condition)
        ++g_Failures;
}

bool Near(float a, float b, float eps = 1e-3f)
{
    return std::abs(a - b) <= eps;
}

} // namespace

bool RunLodSelfTest()
{
    g_Failures = 0;
    std::setvbuf(stdout, nullptr, _IONBF, 0);

    std::vector<Vertex> sourceVertices;
    std::vector<uint32_t> sourceIndices;
    const int rings = 24;
    const int segments = 32;
    for (int ring = 0; ring <= rings; ++ring)
    {
        const float phi = 3.14159265f * static_cast<float>(ring) / rings;
        for (int segment = 0; segment <= segments; ++segment)
        {
            const float theta = 6.2831853f * static_cast<float>(segment) / segments;
            const float sy = std::cos(phi);
            const float sr = std::sin(phi);
            Vertex vertex{};
            vertex.Position = glm::vec3(sr * std::cos(theta), sy, sr * std::sin(theta));
            vertex.Normal = glm::normalize(vertex.Position);
            vertex.UV = glm::vec2(static_cast<float>(segment) / segments,
                                  static_cast<float>(ring) / rings);
            sourceVertices.push_back(vertex);
        }
    }
    for (int ring = 0; ring < rings; ++ring)
    {
        for (int segment = 0; segment < segments; ++segment)
        {
            const uint32_t a = static_cast<uint32_t>(ring * (segments + 1) + segment);
            const uint32_t b = a + 1;
            const uint32_t c = a + static_cast<uint32_t>(segments + 1);
            const uint32_t d = c + 1;
            sourceIndices.insert(sourceIndices.end(), { a, c, b, b, c, d });
        }
    }

    LodComponent settings;
    const int generated = 3;
    std::vector<LodLevelData> levels;
    std::string error;
    Check(LodGenerator::Generate(sourceVertices, sourceIndices, generated,
                                 settings.SimplifyRatio, settings.SimplifyStep,
                                 levels, &error),
          "meshoptimizer generates three LOD levels");
    Check(levels.size() == 3 && levels[0].Indices.size() < sourceIndices.size() &&
              levels[2].Indices.size() < levels[0].Indices.size(),
          "LOD geometry shrinks at each level");
    Check(!levels.empty() && levels[0].Indices.size() % 3 == 0 &&
              !levels[0].Vertices.empty(),
          "generated index buffer is triangle-aligned and compact");
    bool indicesInRange = true;
    for (const LodLevelData& level : levels)
    {
        for (uint32_t index : level.Indices)
            if (index >= level.Vertices.size())
                indicesInRange = false;
    }
    Check(indicesInRange, "generated indices stay within each compact vertex buffer");

    const int levelCount = 4;
    Check(Near(LodSettings::LevelMaxDistance(settings, 0, levelCount), 25.0f) &&
              Near(LodSettings::LevelMaxDistance(settings, 1, levelCount), 45.0f) &&
              Near(LodSettings::LevelMaxDistance(settings, 2, levelCount), 81.0f) &&
              Near(LodSettings::LevelMaxDistance(settings, 3, levelCount), 150.0f),
          "distance thresholds are 25 / 45 / 81 / 150 m");
    Check(LodSettings::QualityForLevel(settings, 1) > LodSettings::QualityForLevel(settings, 2) &&
              LodSettings::QualityForLevel(settings, 2) > LodSettings::QualityForLevel(settings, 3),
          "quality ratios descend per generated level");

    LodAssetData asset;
    asset.Name = "Probe LODs";
    asset.SourceMeshName = "ProbeMesh";
    asset.Levels = levels;
    for (int i = 0; i < generated; ++i)
        asset.Levels[i].MaxDistance = LodSettings::LevelMaxDistance(settings, i + 1, levelCount);

    const std::string tempPath =
        (std::filesystem::temp_directory_path() / "binax_lod_selftest.bxlod").string();
    Check(LodAsset::SaveToFile(tempPath, asset, &error), "LOD asset saves to .bxlod");
    LodAssetData loadedAsset;
    Check(LodAsset::LoadFromFile(tempPath, loadedAsset, &error),
          "saved .bxlod loads back");
    Check(loadedAsset.Levels.size() == asset.Levels.size() &&
              loadedAsset.SourceMeshName == "ProbeMesh" &&
              loadedAsset.Levels[0].Vertices.size() == asset.Levels[0].Vertices.size() &&
              loadedAsset.Levels[0].Indices.size() == asset.Levels[0].Indices.size(),
          ".bxlod round-trips name, level metadata and geometry");

    const MeshHandle baseMesh = MeshLibrary::Get().Add("ProbeMesh", sourceVertices, sourceIndices);
    Check(baseMesh != kInvalidMesh, "probe mesh registers in MeshLibrary");

    entt::registry registry;
    const entt::entity entity = registry.create();
    registry.emplace<Transform>(entity, Transform{});
    MeshComponent meshComponent;
    meshComponent.MeshId = baseMesh;
    registry.emplace<MeshComponent>(entity, meshComponent);
    LodComponent lodComponent;
    lodComponent.LodAssetPath = tempPath;
    registry.emplace<LodComponent>(entity, lodComponent);

    FrameRenderData frame;
    RenderSystem::BuildFrameData(registry, frame);
    Check(frame.Instances.size() == 1 && frame.InstanceLods.size() == 1,
          "frame data has one instance and one parallel LOD record");
    Check(frame.LodChains.size() == 1 && frame.LodChains[0].LevelCount == 4 &&
              frame.InstanceLods[0].ChainIndex == 0,
          "LOD component builds a four-level GPU chain");
    Check(frame.LodChains[0].Levels[0].MeshId == baseMesh &&
              frame.LodChains[0].Levels[1].MeshId ==
                  LodLibrary::Get().Find(tempPath)->MeshIds[0],
          "GPU chain level 0 is the source mesh and later levels are generated meshes");
    Check(frame.Draws.size() == 1 && frame.Draws[0].InstanceCount == 1,
          "LOD group produces one draw template");

    const entt::entity second = registry.create();
    registry.emplace<MeshComponent>(second, meshComponent);
    registry.emplace<LodComponent>(second, lodComponent);
    registry.emplace<Transform>(second, Transform{});
    RenderSystem::BuildFrameData(registry, frame);
    Check(frame.Instances.size() == 2 && frame.LodChains.size() == 1 &&
              frame.InstanceLods.size() == 2 && frame.InstanceLods[1].ChainIndex == 0 &&
              frame.Draws.size() == 1 && frame.Draws[0].InstanceCount == 2,
          "identical LOD groups share one chain and one draw template");

    registry.get<LodComponent>(entity).ForcedLevel = 2;
    registry.get<LodComponent>(entity).LodBias = 2.0f;
    RenderSystem::BuildFrameData(registry, frame);
    Check(frame.InstanceLods.size() == 2 && frame.InstanceLods[0].ForcedLevel == 2 &&
              Near(frame.InstanceLods[0].DistanceBias, 2.0f),
          "forced level and bias are uploaded per instance");

    registry.get<LodComponent>(entity).Enabled = false;
    RenderSystem::BuildFrameData(registry, frame);
    Check(frame.LodChains.size() == 1 && frame.Instances.size() == 2 &&
              frame.Draws.size() == 2 && frame.InstanceLods[0].ChainIndex == 0xFFFFFFFFu,
          "disabled LOD component falls back to the ordinary mesh group");

    std::filesystem::remove(tempPath);
    LodLibrary::Get().Clear();
    MeshLibrary::Get().Clear();

    std::printf("LOD self-test: %s (%d failure%s)\n",
                g_Failures == 0 ? "PASSED" : "FAILED", g_Failures,
                g_Failures == 1 ? "" : "s");
    return g_Failures == 0;
}

} // namespace Binax
