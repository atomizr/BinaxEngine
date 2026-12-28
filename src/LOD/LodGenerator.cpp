#include "LOD/LodGenerator.h"

#include <meshoptimizer.h>

#include <algorithm>
#include <cmath>

namespace Binax
{
namespace
{

bool Fail(std::string* error, const std::string& message)
{
    if (error)
        *error = message;
    return false;
}

} // namespace

bool LodGenerator::Generate(const std::vector<Vertex>& sourceVertices,
                            const std::vector<uint32_t>& sourceIndices,
                            int generatedLevels,
                            float firstRatio,
                            float ratioStep,
                            std::vector<LodLevelData>& out,
                            std::string* error)
{
    out.clear();
    if (generatedLevels < 1)
        return Fail(error, "at least one generated LOD level is required");
    if (generatedLevels > 7)
        return Fail(error, "at most 7 generated LOD levels are supported");
    if (sourceVertices.empty() || sourceIndices.size() < 3)
        return Fail(error, "source mesh has no triangles");

    const size_t triangleCount = sourceIndices.size() / 3;
    if (triangleCount == 0)
        return Fail(error, "source mesh has no triangles");
    // Ignore a trailing incomplete triangle rather than feeding malformed
    // index data to the simplifier.
    const size_t baseIndexCount = triangleCount * 3;
    std::vector<uint32_t> baseIndices(sourceIndices.begin(),
                                      sourceIndices.begin() + baseIndexCount);

    float ratio = std::clamp(firstRatio, 0.01f, 1.0f);
    const float step = std::clamp(ratioStep, 0.05f, 1.0f);
    out.reserve(generatedLevels);

    for (int level = 1; level <= generatedLevels; ++level)
    {
        if (level > 1)
            ratio = std::clamp(ratio * step, 0.01f, ratio);

        size_t targetTriangles = static_cast<size_t>(
            std::floor(static_cast<double>(triangleCount) * ratio));
        targetTriangles = std::max<size_t>(1, std::min(targetTriangles, triangleCount));
        const size_t targetIndexCount = targetTriangles * 3;

        std::vector<uint32_t> simplified = baseIndices;
        size_t resultIndexCount = baseIndices.size();
        if (targetIndexCount < baseIndices.size())
        {
            std::vector<uint32_t> scratch(baseIndices.size());
            float resultError = 0.0f;
            resultIndexCount = meshopt_simplify(
                scratch.data(), baseIndices.data(), baseIndices.size(),
                reinterpret_cast<const float*>(sourceVertices.data()),
                sourceVertices.size(), sizeof(Vertex),
                targetIndexCount, 1.0f, 0u, &resultError);
            resultIndexCount -= resultIndexCount % 3;
            if (resultIndexCount == 0)
            {
                // Topology may prevent simplification of tiny/rigid meshes.
                // Keep the source geometry so the chain remains complete.
                resultIndexCount = baseIndices.size();
            }
            else
            {
                simplified.swap(scratch);
            }
        }
        simplified.resize(resultIndexCount);

        std::vector<uint32_t> optimized(simplified.size());
        meshopt_optimizeVertexCache(optimized.data(), simplified.data(),
                                    simplified.size(), sourceVertices.size());
        simplified.swap(optimized);

        std::vector<Vertex> compactVertices(sourceVertices.size());
        const size_t uniqueVertices = meshopt_optimizeVertexFetch(
            compactVertices.data(), simplified.data(), simplified.size(),
            sourceVertices.data(), sourceVertices.size(), sizeof(Vertex));
        if (uniqueVertices == 0)
            return Fail(error, "simplifier produced an empty vertex buffer");
        compactVertices.resize(uniqueVertices);

        LodLevelData levelData;
        levelData.Quality = ratio;
        levelData.Vertices = std::move(compactVertices);
        levelData.Indices = std::move(simplified);
        out.push_back(std::move(levelData));
    }

    return true;
}

} // namespace Binax
