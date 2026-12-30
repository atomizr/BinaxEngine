#pragma once
#include <entt/entt.hpp>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <vector>
#include <cmath>
#include "ECS/Components/Transform.h"
#include "ECS/Components/MeshComponent.h"
#include "ECS/Components/ParentComponent.h"
#include "ECS/Components/EntityFlags.h"
#include "ECS/Components/AnimatorComponent.h"
#include "ECS/Components/SkinnedBoneOffset.h"
#include "Renderer/MeshLibrary.h"
#include "Renderer/BonePaletteBuffer.h"
#include "Animation/AnimatorController.h"
#include "Core/JobSystem.h"
#include <algorithm>

namespace Binax {

class AnimationSystem
{
public:
    static constexpr int kMaxParentDepth = 64;

    // allowRootMotion is false in edit mode: the controller still samples the
    // graph and reports the delta on AnimatorRuntime, but does not move the
    // entity Transform.  Callers that simulate gameplay pass true (default).
    static void Update(entt::registry& registry, float delta, bool allowRootMotion = true)
    {
        auto& skelLib = SkeletonLibrary::Get();
        auto& animLib = AnimationLibrary::Get();

        static std::vector<AnimatorComponent *> animators;
        animators.clear();
        auto animView = registry.view<AnimatorComponent>();
        animators.reserve(static_cast<size_t>(registry.storage<AnimatorComponent>().size()));
        for (auto e : animView)
            animators.push_back(&animView.get<AnimatorComponent>(e));

        const uint32_t count = (uint32_t)animators.size();
        if (count > 0)
        {
            auto &jobs = JobSystem::Get();
            const uint32_t workers = jobs.GetWorkerCount();
            const uint32_t grain = (workers > 0)
                                       ? std::max(1u, count / ((workers + 1u) * 4u))
                                       : count;
            jobs.ParallelFor(count, grain,
                             [&](uint32_t begin, uint32_t end)
                             {
                                 for (uint32_t i = begin; i < end; ++i)
                                     UpdateAnimator(*animators[i], delta, skelLib, animLib);
                             });
        }
        if (allowRootMotion)
            ApplyRootMotion(registry);
        UploadPalettes(registry);
    }

    // Applies AnimatorRuntime::RootMotionDelta* to the owning entity's local
    // Transform. The model-space translation is scaled and rotated by the
    // entity, then the yaw delta is composed into its rotation.
    static void ApplyRootMotion(entt::registry& registry)
    {
        auto view = registry.view<AnimatorComponent, Transform>();
        for (auto e : view)
        {
            auto& ac = view.get<AnimatorComponent>(e);
            AnimatorRuntime& rt = ac.Runtime;
            if (!rt.RootMotionActive)
                continue;
            auto& tr = registry.get<Transform>(e);
            const glm::vec3 delta = rt.RootMotionDeltaPosition * tr.Scale;
            if (glm::dot(delta, delta) > 1e-12f)
                tr.Position += tr.Rotation * delta;
            const glm::quat rotation = tr.Rotation * rt.RootMotionDeltaRotation;
            const float lengthSq = glm::dot(rotation, rotation);
            if (lengthSq > 1e-10f)
                tr.Rotation = glm::normalize(rotation);
        }
    }
    static void UploadPalettes(entt::registry &registry)
    {
        auto &skelLib = SkeletonLibrary::Get();
        static std::vector<glm::mat4> staging;
        staging.clear();
        auto meshView = registry.view<Transform, MeshComponent>();
        for (auto e : meshView)
        {
            if (registry.any_of<EntityFlags>(e) &&
                !registry.get<EntityFlags>(e).Enabled)
            {
                if (registry.any_of<SkinnedBoneOffset>(e))
                    registry.remove<SkinnedBoneOffset>(e);
                continue;
            }

            const auto& mc = meshView.get<MeshComponent>(e);
            const MeshSkinData* skin = MeshLibrary::Get().GetSkin(mc.MeshId);
            if (!skin || !skin->HasSkin || skin->BoneRemap.empty())
            {
                if (registry.any_of<SkinnedBoneOffset>(e))
                    registry.remove<SkinnedBoneOffset>(e);
                continue;
            }

            const std::vector<glm::mat4>* palette = nullptr;
            const entt::entity animator = FindAnimator(registry, e);
            if (animator != entt::null)
            {
                const auto& ac = registry.get<AnimatorComponent>(animator);
                if (!ac.Palette.empty())
                    palette = &ac.Palette;
            }
            if (!palette)
            {
                SkeletonHandle sh = skin->Skeleton;
                if (!skelLib.IsValid(sh))
                    sh = skelLib.Find(skin->SkeletonName);
                if (skelLib.IsValid(sh))
                    palette = &skelLib.Get(sh).BindPalette;
            }
            if (!palette)
            {
                if (registry.any_of<SkinnedBoneOffset>(e))
                    registry.remove<SkinnedBoneOffset>(e);
                continue;
            }

            const uint32_t offset = (uint32_t)staging.size();
            for (uint32_t bi : skin->BoneRemap)
                staging.push_back(bi < palette->size()
                    ? (*palette)[bi]
                    : glm::mat4(1.0f));
            registry.get_or_emplace<SkinnedBoneOffset>(e).Offset = offset;
        }

        BonePaletteBuffer::Get().Upload(staging);
    }

private:
    static void UpdateAnimator(AnimatorComponent &ac, float delta,
                               SkeletonLibrary &skelLib, AnimationLibrary &animLib)
    {
        if (!skelLib.IsValid(ac.Skeleton))
            ac.Skeleton = skelLib.Find(ac.SkeletonName);

        if (ac.Clips.size() != ac.ClipNames.size())
        {
            ac.Clips.assign(ac.ClipNames.size(), kInvalidAnimation);
            ac.Time = 0.0f;
        }
        for (size_t i = 0; i < ac.ClipNames.size(); ++i)
            if (!animLib.IsValid(ac.Clips[i]))
                ac.Clips[i] = animLib.Find(ac.ClipNames[i]);

        if (!skelLib.IsValid(ac.Skeleton))
        {
            ac.Palette.clear();
            return;
        }
        const SkeletonAsset &skel = skelLib.Get(ac.Skeleton);

        // AnimatorController path. Legacy single-clip playback below remains
        // the fallback when no controller is assigned.
        if (!ac.ControllerName.empty())
        {
            auto &ctrlLib = AnimatorControllerLibrary::Get();
            const AnimatorControllerHandle ch = ctrlLib.Find(ac.ControllerName);
            if (ctrlLib.IsValid(ch))
            {
                const AnimatorController& controller = ctrlLib.Get(ch);
                ac.Runtime.Update(controller, skel, animLib, delta,
                                  ac.Playing, ac.Speed);
                BuildPaletteFromPose(skel, ac.Runtime.Pose, ac.Palette);
                return;
            }
        }

        const AnimationClip *clip = nullptr;
        if (ac.CurrentClip >= 0 && ac.CurrentClip < (int)ac.Clips.size() &&
            animLib.IsValid(ac.Clips[ac.CurrentClip]))
            clip = &animLib.Get(ac.Clips[ac.CurrentClip]);

        if (clip && ac.Playing && clip->Duration > 1e-6f)
        {
            ac.Time += delta * ac.Speed;
            if (ac.Looping)
            {
                ac.Time = std::fmod(ac.Time, clip->Duration);
                if (ac.Time < 0.0f)
                    ac.Time += clip->Duration;
            }
            else if (ac.Time >= clip->Duration)
            {
                ac.Time = clip->Duration;
                ac.Playing = false;
            }
            else if (ac.Time < 0.0f)
            {
                ac.Time = 0.0f;
                ac.Playing = false;
            }
        }

        const bool needsEval =
            ac.Palette.size() != skel.Bones.size() ||
            ac.Time != ac.LastEvalTime ||
            ac.CurrentClip != ac.LastEvalClip ||
            ac.Skeleton != ac.LastEvalSkeleton;
        if (!needsEval)
            return;

        Evaluate(skel, clip, ac.Time, ac.Palette);
        ac.LastEvalTime = ac.Time;
        ac.LastEvalClip = ac.CurrentClip;
        ac.LastEvalSkeleton = ac.Skeleton;
    }
    static entt::entity FindAnimator(entt::registry& reg, entt::entity e)
    {
        entt::entity cur = e;
        int guard = 0;
        while (cur != entt::null && reg.valid(cur) && guard++ < kMaxParentDepth)
        {
            if (reg.any_of<AnimatorComponent>(cur))
                return cur;
            const auto* pc = reg.try_get<ParentComponent>(cur);
            if (!pc || pc->Parent == entt::null)
                break;
            cur = pc->Parent;
        }
        return entt::null;
    }

    static void BuildPaletteFromPose(const SkeletonAsset& skel,
                                     const AnimatorPose& pose,
                                     std::vector<glm::mat4>& out)
    {
        const size_t n = skel.Nodes.size();
        if (pose.Positions.size() != n || pose.Rotations.size() != n ||
            pose.Scales.size() != n)
        {
            out.assign(skel.Bones.size(), glm::mat4(1.0f));
            return;
        }
        static thread_local std::vector<glm::mat4> world;
        world.assign(n, glm::mat4(1.0f));
        for (size_t i = 0; i < n; ++i)
        {
            const SkeletonNode& node = skel.Nodes[i];
            const glm::mat4 local =
                glm::translate(glm::mat4(1.0f), pose.Positions[i]) *
                glm::mat4_cast(pose.Rotations[i]) *
                glm::scale(glm::mat4(1.0f), pose.Scales[i]);
            world[i] = (node.Parent >= 0 && node.Parent < (int)i)
                ? world[node.Parent] * local
                : local;
        }
        out.resize(skel.Bones.size());
        for (size_t b = 0; b < skel.Bones.size(); ++b)
        {
            const SkeletonBone& bone = skel.Bones[b];
            out[b] = (bone.Node >= 0 && bone.Node < (int)n)
                ? skel.GlobalInverse * world[bone.Node] * bone.Offset
                : glm::mat4(1.0f);
        }
    }

    static void Evaluate(const SkeletonAsset& skel,
                         const AnimationClip* clip,
                         float time,
                         std::vector<glm::mat4>& out)
    {
        const size_t n = skel.Nodes.size();
        static thread_local std::vector<glm::mat4> world;
        world.assign(n, glm::mat4(1.0f));

        for (size_t i = 0; i < n; ++i)
        {
            const SkeletonNode& node = skel.Nodes[i];
            glm::vec3 pos = node.DefaultPosition;
            glm::quat rot = node.DefaultRotation;
            glm::vec3 scl = node.DefaultScale;

            if (clip)
            {
                if (const AnimationChannel* ch = clip->FindChannel(node.Name))
                {
                    pos = SampleVec3Keys(ch->Positions, time, pos);
                    rot = SampleQuatKeys(ch->Rotations, time, rot);
                    scl = SampleVec3Keys(ch->Scales, time, scl);
                }
            }

            const glm::mat4 local =
                glm::translate(glm::mat4(1.0f), pos) *
                glm::mat4_cast(rot) *
                glm::scale(glm::mat4(1.0f), scl);

            world[i] = (node.Parent >= 0 && node.Parent < (int)i)
                ? world[node.Parent] * local
                : local;
        }

        out.resize(skel.Bones.size());
        for (size_t b = 0; b < skel.Bones.size(); ++b)
        {
            const SkeletonBone& bone = skel.Bones[b];
            out[b] = (bone.Node >= 0 && bone.Node < (int)n)
                ? skel.GlobalInverse * world[bone.Node] * bone.Offset
                : glm::mat4(1.0f);
        }
    }
};

}
