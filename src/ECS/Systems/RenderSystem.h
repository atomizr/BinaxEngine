#pragma once

#include <entt/entt.hpp>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>
#include <limits>

#include <glad/glad.h>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_inverse.hpp>

#include "Renderer/DeferredRenderer.h"
#include "Renderer/DrawCommand.h"
#include "Renderer/GPULight.h"
#include "Renderer/InstanceBuffer.h"
#include "Renderer/LodGPU.h"
#include "Renderer/MaterialLibrary.h"
#include "Renderer/MeshLibrary.h"
#include "LOD/LodLibrary.h"
#include "LOD/LodSettings.h"
#include "ECS/Components/Transform.h"
#include "ECS/Components/PrevTransform.h"
#include "ECS/Components/WorldTransform.h"
#include "ECS/Components/MeshComponent.h"
#include "ECS/Components/MaterialComponent.h"
#include "ECS/Components/LightComponent.h"
#include "ECS/Components/LensFlareComponent.h"
#include "ECS/Components/EntityFlags.h"
#include "ECS/Components/ReflectionProbeComponent.h"
#include "ECS/Components/SkinnedBoneOffset.h"
#include "ECS/Components/LodComponent.h"
#include "ECS/Components/DecalComponent.h"
#include "Physics/PhysicsLayers.h"

namespace Binax {

// One box-projected decal resolved from the ECS for the renderer.
struct DecalInstance
{
    glm::mat4   Model{ 1.0f };
    glm::mat4   InvModel{ 1.0f };
    glm::vec4   Color{ 1.0f };        // rgb tint, a opacity
    glm::vec4   Params{ 0.6f, 0.0f, 1.0f, 0.08f }; // roughness, metallic, normal scale, edge fade
    std::string AlbedoTexture;
    std::string NormalTexture;
};

struct FrameRenderData
{
    std::vector<InstanceGPU>          Instances;
    std::vector<entt::entity>         InstanceEntities;
    std::vector<DrawElementsIndirect> Draws;
    std::vector<uint32_t>             DrawVertexCounts;
    std::vector<LodChainGPU>          LodChains;
    std::vector<InstanceLodGPU>       InstanceLods;
        struct ReflectionProbeEntry
    {
        glm::vec3 Position;
        glm::vec3 Extents;
        uint32_t  ProbeIndex;
        bool      BoxProjection;
    };
    std::vector<ReflectionProbeEntry> ReflectionProbes;
    std::vector<DecalInstance>        Decals;
    struct TransparentInstance
    {
        entt::entity Entity = entt::null;
        InstanceGPU  GPU{};
        
        
    };
    std::vector<TransparentInstance> TransparentInstances;
};

class RenderSystem
{
public:
    static void BuildFrameData(entt::registry& registry, FrameRenderData& out)
    {
        out.Instances.clear();
        out.InstanceEntities.clear();
        out.Draws.clear();
        out.DrawVertexCounts.clear();
        out.LodChains.clear();
        out.InstanceLods.clear();
        out.ReflectionProbes.clear();
        out.Decals.clear();
        out.TransparentInstances.clear();

        struct Candidate
        {
            entt::entity   Entity;
            MeshHandle     Mesh;
            MaterialHandle Material;
            glm::mat4      Model;
            glm::mat4      PrevModel;
            uint32_t       LodChain = 0xFFFFFFFFu;
            float          LodBias = 1.0f;
            int            ForcedLevel = -1;
        };

        std::vector<Candidate> cands;
        auto view = registry.view<Transform, MeshComponent>();
        cands.reserve(view.size_hint());
        out.Instances.reserve(view.size_hint());

        const MaterialHandle fallbackMat =
            MaterialLibrary::Get().GetOrCreateDefault();

                
        struct ProbeLookup {
            glm::vec3 Position;
            glm::vec3 Extents;
            uint32_t  ProbeIndex;
            bool      BoxProjection;
        };
        std::vector<ProbeLookup> probes;
        {
            auto pv = registry.view<Transform, ReflectionProbeComponent>();
            probes.reserve(pv.size_hint());
            for (auto pe : pv)
            {
                const auto& pc = pv.get<ReflectionProbeComponent>(pe);
                const auto& pt = pv.get<Transform>(pe);
                if (pc.ProbeIndex == 0) continue;

                probes.push_back({ pt.Position, pc.BoxExtents,
                                   pc.ProbeIndex, pc.BoxProjection });

                out.ReflectionProbes.push_back({
                    pt.Position, pc.BoxExtents, pc.ProbeIndex, pc.BoxProjection
                });
            }
        }

        auto findProbeFor = [&](const glm::vec3& worldPos) -> uint32_t
        {
            uint32_t best = 0;
            float    bestDist = std::numeric_limits<float>::max();
            for (const auto& p : probes)
            {
                glm::vec3 d = worldPos - p.Position;
                if (std::abs(d.x) <= p.Extents.x &&
                    std::abs(d.y) <= p.Extents.y &&
                    std::abs(d.z) <= p.Extents.z)
                {
                    float dist = glm::length(d);
                    if (dist < bestDist)
                    {
                        bestDist = dist;
                        best = p.ProbeIndex;
                    }
                }
            }
            return best;
        };

        // ---- Deferred decals ----
        {
            auto decalView = registry.view<Transform, DecalComponent>();
            out.Decals.reserve(decalView.size_hint());
            for (auto de : decalView)
            {
                const auto& dc = decalView.get<DecalComponent>(de);
                if (!dc.Enabled)
                    continue;
                if (registry.any_of<EntityFlags>(de) &&
                    !registry.get<EntityFlags>(de).Enabled)
                    continue;

                glm::mat4 model = [&]() -> glm::mat4
                {
                    if (const auto* wt = registry.try_get<WorldTransform>(de))
                        return wt->Matrix;
                    return decalView.get<Transform>(de).GetModelMatrix();
                }();

                DecalInstance di;
                di.Model    = model;
                di.InvModel = glm::inverse(model);
                di.Color    = glm::vec4(dc.Color, dc.Opacity);
                di.Params   = glm::vec4(dc.Roughness, dc.Metallic,
                                        dc.NormalStrength, dc.EdgeFade);
                di.AlbedoTexture = dc.AlbedoTexture;
                di.NormalTexture = dc.NormalTexture;
                out.Decals.push_back(std::move(di));
            }
        }

        for (auto e : view)
        {
            if (registry.any_of<EntityFlags>(e) &&
                !registry.get<EntityFlags>(e).Enabled)
                continue;

            const auto& mc = view.get<MeshComponent>(e);
            if (mc.MeshId == kInvalidMesh || !MeshLibrary::Get().IsValid(mc.MeshId))
                continue;

            const auto& tr = view.get<Transform>(e);

            MaterialHandle mat = kInvalidMaterial;
            if (registry.any_of<MaterialComponent>(e))
                mat = registry.get<MaterialComponent>(e).MaterialId;
            if (mat == kInvalidMaterial)
                mat = fallbackMat;

            const glm::mat4 model =
                [&]() -> glm::mat4
                {
                    if (const auto* wt = registry.try_get<WorldTransform>(e))
                        return wt->Matrix;
                    return tr.GetModelMatrix();
                }();

            auto& history = registry.get_or_emplace<PrevTransform>(e);
            const glm::mat4 prevModel = history.Valid ? history.PrevModel : model;
            history.PrevModel = model;
            history.Valid     = true;

            
            const MaterialBlendMode bm =
                MaterialLibrary::Get().GetBlendMode(mat);
            const MaterialRenderSide renderSide =
                MaterialLibrary::Get().GetRenderSide(mat);
            if (bm == MaterialBlendMode::Transparent)
            {
                const uint32_t probeId = findProbeFor(glm::vec3(model[3]));

                InstanceGPU g{};
                g.Model        = model;
                g.PrevModel    = prevModel;
                g.NormalMatrix = glm::inverseTranspose(model);
                g.MaterialId   = mat;
                g.MeshId = mc.MeshId;
                uint32_t boneOffset = 0;
                uint32_t skinFlag = InstanceFlags::None;
                if (const auto *skin = MeshLibrary::Get().GetSkin(mc.MeshId);
                    skin && skin->HasSkin)
                {
                    if (const auto *bo = registry.try_get<SkinnedBoneOffset>(e))
                    {
                        boneOffset = bo->Offset;
                        skinFlag = InstanceFlags::Skinned;
                    }
                }
                g.BoneOffset = boneOffset;
                g.Flags = skinFlag |
                          (static_cast<uint32_t>(renderSide) << 1) |
                          (static_cast<uint32_t>(
                               PhysicsLayers::GetEntityLayer(registry, e)) << 3) |
                          (probeId << 16);

                FrameRenderData::TransparentInstance ti;
                ti.Entity = e;
                ti.GPU    = g;
                out.TransparentInstances.push_back(ti);
                continue;
            }

            uint32_t lodChain = 0xFFFFFFFFu;
            float lodBias = 1.0f;
            int forcedLevel = -1;
            if (const LodComponent* lc = registry.try_get<LodComponent>(e);
                lc && lc->Enabled && !lc->LodAssetPath.empty())
            {
                const MeshSkinData* skin = MeshLibrary::Get().GetSkin(mc.MeshId);
                const bool skinned = skin && skin->HasSkin;
                if (!skinned)
                {
                    const LodAssetRuntime* lod =
                        LodLibrary::Get().Load(lc->LodAssetPath);
                    // The asset must have been generated from this exact mesh.
                    if (lod && lod->SourceMeshName ==
                                   MeshLibrary::Get().GetName(mc.MeshId))
                    {
                        const int levelCount = LodSettings::ResolveLevelCount(
                            *lc, static_cast<int>(lod->MeshIds.size()));
                        if (levelCount >= 2)
                        {
                            LodChainGPU chain{};
                            chain.LevelCount = static_cast<uint32_t>(levelCount);
                            bool valid = true;
                            for (int level = 0; level < levelCount; ++level)
                            {
                                const MeshHandle levelMesh =
                                    level == 0 ? mc.MeshId : lod->MeshIds[level - 1];
                                if (!MeshLibrary::Get().IsValid(levelMesh))
                                {
                                    valid = false;
                                    break;
                                }
                                chain.Levels[level].MeshId = levelMesh;
                                chain.Levels[level].MaxDistance =
                                    LodSettings::LevelMaxDistance(*lc, level, levelCount);
                            }
                            if (valid)
                            {
                                int chainIndex = -1;
                                for (int ci = 0;
                                     ci < static_cast<int>(out.LodChains.size()); ++ci)
                                {
                                    const LodChainGPU& candidate = out.LodChains[ci];
                                    if (candidate.LevelCount != chain.LevelCount)
                                        continue;
                                    bool same = true;
                                    for (int level = 0; level < levelCount; ++level)
                                    {
                                        if (candidate.Levels[level].MeshId !=
                                                chain.Levels[level].MeshId ||
                                            candidate.Levels[level].MaxDistance !=
                                                chain.Levels[level].MaxDistance)
                                        {
                                            same = false;
                                            break;
                                        }
                                    }
                                    if (same)
                                    {
                                        chainIndex = ci;
                                        break;
                                    }
                                }
                                if (chainIndex < 0)
                                {
                                    chainIndex = static_cast<int>(out.LodChains.size());
                                    out.LodChains.push_back(chain);
                                }
                                lodChain = static_cast<uint32_t>(chainIndex);
                                lodBias = std::clamp(lc->LodBias, 0.05f, 8.0f);
                                forcedLevel = std::clamp(lc->ForcedLevel, -1,
                                                         kMaxLodLevels - 1);
                            }
                        }
                    }
                }
            }

            cands.push_back({ e, mc.MeshId, mat, model, prevModel,
                              lodChain, lodBias, forcedLevel });
        }

        std::sort(cands.begin(), cands.end(),
            [](const Candidate& a, const Candidate& b)
            {
                if (a.Mesh != b.Mesh)
                    return a.Mesh < b.Mesh;
                return a.LodChain < b.LodChain;
            });

        uint32_t instanceCursor = 0;
        size_t i = 0;

        while (i < cands.size())
        {
            const MeshHandle meshId = cands[i].Mesh;
            const uint32_t lodChain = cands[i].LodChain;
            size_t j = i;
            while (j < cands.size() && cands[j].Mesh == meshId &&
                   cands[j].LodChain == lodChain)
                ++j;

            const uint32_t baseInstance = instanceCursor;
            const uint32_t instCount    = (uint32_t)(j - i);

            for (size_t k = i; k < j; ++k)
            {
                const uint32_t probeId = findProbeFor(glm::vec3(cands[k].Model[3]));

                InstanceGPU g{};
                g.Model        = cands[k].Model;
                g.PrevModel    = cands[k].PrevModel;
                g.NormalMatrix = glm::inverseTranspose(cands[k].Model);
                g.MaterialId   = cands[k].Material;
                g.MeshId = meshId;
                uint32_t boneOffset = 0;
                uint32_t skinFlag = InstanceFlags::None;
                if (const auto *skin = MeshLibrary::Get().GetSkin(meshId);
                    skin && skin->HasSkin)
                {
                    if (const auto *bo = registry.try_get<SkinnedBoneOffset>(cands[k].Entity))
                    {
                        boneOffset = bo->Offset;
                        skinFlag = InstanceFlags::Skinned;
                    }
                }
                g.BoneOffset = boneOffset;
                g.Flags = skinFlag |
                          (static_cast<uint32_t>(
                               MaterialLibrary::Get().GetRenderSide(cands[k].Material)) << 1) |
                          (static_cast<uint32_t>(
                               PhysicsLayers::GetEntityLayer(registry, cands[k].Entity)) << 3) |
                          (probeId << 16);
                out.Instances.push_back(g);
                out.InstanceEntities.push_back(cands[k].Entity);
                InstanceLodGPU lodGpu;
                lodGpu.ChainIndex = lodChain;
                lodGpu.ForcedLevel = static_cast<int32_t>(cands[k].ForcedLevel);
                lodGpu.DistanceBias = cands[k].LodBias;
                out.InstanceLods.push_back(lodGpu);
            }

            instanceCursor += instCount;

            const MeshGPU& mesh = MeshLibrary::Get().Get(meshId);

            DrawElementsIndirect cmd{};
            cmd.Count         = mesh.IndexCount;
            cmd.InstanceCount = instCount;
            cmd.FirstIndex    = mesh.BaseIndex;
            cmd.BaseVertex    = mesh.BaseVertex;
            cmd.BaseInstance  = baseInstance;

            out.Draws.push_back(cmd);
            out.DrawVertexCounts.push_back(mesh.VertexCount);

            i = j;
        }
    }

static void CollectLights(entt::registry& registry, std::vector<GPULight>& out)
{
    out.clear();
    out.reserve(kMaxLights);

    auto view = registry.view<Transform, LightComponent>();
    for (auto entity : view)
    {
        if (registry.any_of<EntityFlags>(entity) &&
            !registry.get<EntityFlags>(entity).Enabled)
            continue;

        if ((int)out.size() >= kMaxLights) break;

        const auto& tr = view.get<Transform>(entity);
        const auto& lc = view.get<LightComponent>(entity);

        
        
        
        const glm::mat4 world = [&]() -> glm::mat4
        {
            if (const auto* wt = registry.try_get<WorldTransform>(entity))
                return wt->Matrix;
            return tr.GetModelMatrix();
        }();

        const glm::vec3 worldPos(world[3]);

        
        
        glm::vec3 worldDir = glm::vec3(world * glm::vec4(0.0f, 0.0f, -1.0f, 0.0f));
        const float dirLen2 = glm::dot(worldDir, worldDir);
        if (dirLen2 > 1e-8f)
            worldDir = glm::normalize(worldDir);
        else
            worldDir = glm::vec3(0.0f, 0.0f, -1.0f);

        GPULight gpu;
        gpu.Position    = worldPos;
        gpu.Range       = lc.Range;
        gpu.Color       = lc.Color;
        gpu.Intensity   = lc.Intensity;
        gpu.InnerCutoff = lc.InnerCutoff;
        gpu.OuterCutoff = lc.OuterCutoff;
        gpu.Direction   = worldDir;
        gpu.ShadowMode     = static_cast<int>(lc.Mode);
        gpu.ShadowStrength = lc.ShadowStrength;
        gpu.BiasMultiplier = lc.BiasMultiplier;
        gpu.EntityId       = static_cast<uint32_t>(entity);

        if (const auto* flare = registry.try_get<LensFlareComponent>(entity);
            flare && flare->Enabled)
        {
            gpu.FlareEnabled        = 1;
            gpu.FlareIntensity      = std::max(flare->Intensity, 0.0f);
            gpu.FlareSize           = std::clamp(flare->Size, 0.1f, 8.0f);
            gpu.FlareOcclusion      = std::clamp(flare->Occlusion, 0.0f, 1.0f);
            gpu.FlareGhostIntensity = std::max(flare->GhostIntensity, 0.0f);
            gpu.FlareHaloIntensity  = std::max(flare->HaloIntensity, 0.0f);
            gpu.FlareGhostCount     = std::clamp(flare->GhostCount, 0, 8);
            gpu.FlareTint           = glm::max(flare->Tint, glm::vec3(0.0f));
        }

        switch (lc.Type)
        {
            case LightType::Directional: gpu.LightType = GPULight::Directional; break;
            case LightType::Point:       gpu.LightType = GPULight::Point;       break;
            case LightType::Spot:        gpu.LightType = GPULight::Spot;        break;
        }

        out.push_back(gpu);
    }
}

    // Resolves VolumetricLightShaftComponent entities into renderer instances.
    // LinkToLight: follows the Spot Light on the same entity (position/direction,
    // colour/intensity, cone bounds and shadow slot).
    static void CollectVolumetricLightShafts(entt::registry& registry,
                                             const std::vector<GPULight>& lights,
                                             std::vector<VolumetricLightShaftInstance>& out)
    {
        out.clear();

        auto view = registry.view<Transform, VolumetricLightShaftComponent>();
        for (auto entity : view)
        {
            const auto& comp = view.get<VolumetricLightShaftComponent>(entity);
            if (!comp.Enabled)
                continue;
            if (registry.any_of<EntityFlags>(entity) &&
                !registry.get<EntityFlags>(entity).Enabled)
                continue;

            const glm::mat4 world = [&]() -> glm::mat4
            {
                if (const auto* wt = registry.try_get<WorldTransform>(entity))
                    return wt->Matrix;
                return view.get<Transform>(entity).GetModelMatrix();
            }();

            VolumetricLightShaftInstance inst;
            inst.Params = comp;

            glm::vec3 pos = glm::vec3(world[3]);
            glm::vec3 dir = glm::vec3(world * glm::vec4(0.0f, 0.0f, -1.0f, 0.0f));
            const float dirLen2 = glm::dot(dir, dir);
            dir = (dirLen2 > 1e-8f) ? (dir * (1.0f / std::sqrt(dirLen2)))
                                    : glm::vec3(0.0f, 0.0f, -1.0f);

            if (comp.LinkToLight)
            {
                const auto* lc = registry.try_get<LightComponent>(entity);
                if (!lc || lc->Type != LightType::Spot)
                    continue;

                const GPULight* gpu = nullptr;
                for (const auto& L : lights)
                {
                    if (L.EntityId == static_cast<uint32_t>(entity))
                    {
                        gpu = &L;
                        break;
                    }
                }
                if (!gpu || gpu->LightType != GPULight::Spot)
                    continue;

                pos = gpu->Position;
                dir = gpu->Direction;
                inst.LightColor         = gpu->Color;
                inst.LightIntensity     = gpu->Intensity;
                inst.SpotShadowSlot     = gpu->ShadowSlot;
                inst.SpotShadowMode     = gpu->ShadowMode;
                inst.SpotShadowStrength = gpu->ShadowStrength;
                inst.SpotBiasMultiplier = gpu->BiasMultiplier;

                // Keep the shaft inside the actual spot cone of the linked light.
                const float outerDeg = glm::degrees(std::acos(
                    glm::clamp(gpu->OuterCutoff, -0.9999f, 0.9999f)));
                if (outerDeg > 0.1f)
                    inst.Params.ConeOuterAngle = std::min(inst.Params.ConeOuterAngle, outerDeg);
                const float innerDeg = glm::degrees(std::acos(
                    glm::clamp(gpu->InnerCutoff, -0.9999f, 0.9999f)));
                if (innerDeg > 0.1f)
                    inst.Params.ConeInnerAngle = std::min(inst.Params.ConeInnerAngle, innerDeg);
                if (inst.Params.ConeInnerAngle > inst.Params.ConeOuterAngle)
                    inst.Params.ConeInnerAngle = inst.Params.ConeOuterAngle;
            }

            inst.Position  = pos;
            inst.Direction = dir;
            out.push_back(inst);
        }
    }

    static entt::entity PickEntityAtUV(const FrameRenderData& frame,
                                       const GBuffer& gbuffer,
                                       float u, float v)
    {
        if (gbuffer.GetFramebufferID() == 0)
            return entt::null;

        if (frame.Instances.empty() && frame.TransparentInstances.empty())
            return entt::null;

        if (frame.InstanceEntities.empty() && frame.TransparentInstances.empty())
            return entt::null;

        const int w = (int)gbuffer.GetWidth();
        const int h = (int)gbuffer.GetHeight();
        if (w <= 0 || h <= 0)
            return entt::null;

        int px = (int)(u * (float)w);
        int py = (int)(v * (float)h);
        px = std::clamp(px, 0, w - 1);
        py = std::clamp(py, 0, h - 1);

        
        
        
        GLint prevReadFBO = 0;
        GLint prevReadBuf = GL_COLOR_ATTACHMENT0;
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &prevReadFBO);
        glGetIntegerv(GL_READ_BUFFER,              &prevReadBuf);

        float worldPos[4] = { 0.0f, 0.0f, 0.0f, 0.0f };

        glBindFramebuffer(GL_READ_FRAMEBUFFER, gbuffer.GetFramebufferID());
        glReadBuffer(GL_COLOR_ATTACHMENT0);
        glReadPixels(px, py, 1, 1, GL_RGBA, GL_FLOAT, worldPos);

        
        glReadBuffer((GLenum)prevReadBuf);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)prevReadFBO);

        const glm::vec3 p(worldPos[0], worldPos[1], worldPos[2]);

        
        if (p.x == 0.0f && p.y == 0.0f && p.z == 0.0f)
            return entt::null;

        
        
        
        
        
        auto pointInAABB = [&](const InstanceGPU& inst, const glm::vec3& wp) -> bool
        {
            if (!MeshLibrary::Get().IsValid(inst.MeshId))
                return false;

            const MeshGPU& mesh = MeshLibrary::Get().Get(inst.MeshId);
            const glm::mat4 invModel = glm::inverse(inst.Model);
            const glm::vec3 lp = glm::vec3(invModel * glm::vec4(wp, 1.0f));

            
            const glm::vec3 ext = (mesh.AABBMax - mesh.AABBMin) * 0.005f;

            return lp.x >= mesh.AABBMin.x - ext.x && lp.x <= mesh.AABBMax.x + ext.x &&
                   lp.y >= mesh.AABBMin.y - ext.y && lp.y <= mesh.AABBMax.y + ext.y &&
                   lp.z >= mesh.AABBMin.z - ext.z && lp.z <= mesh.AABBMax.z + ext.z;
        };

        const size_t nOpaque = std::min(frame.Instances.size(),
                                        frame.InstanceEntities.size());
        for (size_t i = 0; i < nOpaque; ++i)
        {
            if (pointInAABB(frame.Instances[i], p))
                return frame.InstanceEntities[i];
        }

        
        for (const auto& ti : frame.TransparentInstances)
        {
            if (ti.Entity == entt::null) continue;
            if (pointInAABB(ti.GPU, p))
                return ti.Entity;
        }

        return entt::null;
    }

    // Reads the world-space position stored in the G-buffer at a viewport UV.
    // Used by the asset browser to place dragged assets on the surface under
    // the cursor (works for any rendered geometry, colliders are not needed).
    static bool GetSurfacePointAtUV(const GBuffer& gbuffer, float u, float v,
                                    glm::vec3& out)
    {
        if (gbuffer.GetFramebufferID() == 0)
            return false;

        const int w = (int)gbuffer.GetWidth();
        const int h = (int)gbuffer.GetHeight();
        if (w <= 0 || h <= 0)
            return false;

        int px = (int)(u * (float)w);
        int py = (int)(v * (float)h);
        px = std::clamp(px, 0, w - 1);
        py = std::clamp(py, 0, h - 1);

        GLint prevReadFBO = 0;
        GLint prevReadBuf = GL_COLOR_ATTACHMENT0;
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &prevReadFBO);
        glGetIntegerv(GL_READ_BUFFER, &prevReadBuf);

        float worldPos[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
        glBindFramebuffer(GL_READ_FRAMEBUFFER, gbuffer.GetFramebufferID());
        glReadBuffer(GL_COLOR_ATTACHMENT0);
        glReadPixels(px, py, 1, 1, GL_RGBA, GL_FLOAT, worldPos);
        glReadBuffer((GLenum)prevReadBuf);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)prevReadFBO);

        if (worldPos[0] == 0.0f && worldPos[1] == 0.0f && worldPos[2] == 0.0f)
            return false;
        out = glm::vec3(worldPos[0], worldPos[1], worldPos[2]);
        return true;
    }
};

} 
