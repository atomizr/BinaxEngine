#pragma once

#include "Animation/AnimatorController.h"
#include "Renderer/AnimationClip.h"
#include "Renderer/Skeleton.h"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace Binax {

// A local-space pose for every skeleton node.  AnimatorRuntime produces this
// pose (after state blending / cross-fade); AnimationSystem turns it into the
// skinning palette.
struct AnimatorPose
{
    std::vector<glm::vec3> Positions;
    std::vector<glm::quat> Rotations;
    std::vector<glm::vec3> Scales;

    void AssignDefaults(const SkeletonAsset& skeleton);
    void Clear() { Positions.clear(); Rotations.clear(); Scales.clear(); }
    bool IsEmpty() const { return Positions.empty(); }
};

// Runtime state of one AnimatorComponent that is driven by an
// AnimatorController.  This class is deliberately free of ECS / OpenGL
// dependencies so it can be unit-tested headlessly.
//
// Parameter values are kept in parallel arrays ordered like
// AnimatorController::Parameters.  StateTime is normalised (0..1): clips of
// different lengths stay in sync inside a blend tree and exit-time
// transitions use the same timeline.  Fades advance in unscaled seconds.
class AnimatorRuntime
{
public:
    // --- parameters -----------------------------------------------------
    std::vector<float>   FloatValues;
    std::vector<int>     IntValues;
    std::vector<uint8_t> BoolValues;
    std::vector<uint8_t> TriggerValues;

    // --- state machine --------------------------------------------------
    int   CurrentState = -1;
    int   PreviousState = -1;
    float StateTime = 0.0f;        // normalised current state time
    float PreviousTime = 0.0f;     // normalised fading-out state time
    float FadeDuration = 0.0f;     // seconds; 0 = no fade
    float FadeElapsed = 0.0f;
    bool  Bound = false;
    uint64_t BoundRevision = 0;

    // --- results of the last Update --------------------------------------
    AnimatorPose Pose;
    // Root motion is sampled from the current state only.  The deltas are in
    // skeleton/model space; AnimationSystem rotates them into the entity's
    // world space before applying them to Transform.
    glm::vec3 RootMotionDeltaPosition{ 0.0f };
    glm::quat RootMotionDeltaRotation{ 1.0f, 0.0f, 0.0f, 0.0f }; // yaw only
    bool RootMotionActive = false;

    // Binds (or re-binds) to the controller, resetting parameters to their
    // defaults and entering the default state.  Re-binding happens
    // automatically whenever controller.Revision changes.
    void Bind(const AnimatorController& controller, bool force = false);
    void EnsureBound(const AnimatorController& controller);
    void ResetToDefault(const AnimatorController& controller) { Bind(controller, true); }

    bool SetFloat(const AnimatorController& controller, const std::string& name, float value);
    bool SetInt(const AnimatorController& controller, const std::string& name, int value);
    bool SetBool(const AnimatorController& controller, const std::string& name, bool value);
    bool SetTrigger(const AnimatorController& controller, const std::string& name);
    bool ResetTrigger(const AnimatorController& controller, const std::string& name);

    float GetFloat(const AnimatorController& controller, const std::string& name, float fallback = 0.0f);
    int   GetInt(const AnimatorController& controller, const std::string& name, int fallback = 0);
    bool  GetBool(const AnimatorController& controller, const std::string& name, bool fallback = false);
    bool  GetTrigger(const AnimatorController& controller, const std::string& name);

    // Starts a cross-fade to a state (used by the scripting API).  A duration
    // <= 0 snaps to the new state's first frame.  Returns false if the state
    // does not exist.
    bool PlayState(const AnimatorController& controller, const std::string& stateName,
                   float fadeDuration = 0.2f);

    // Advances the state machine, evaluates transitions, samples the pose
    // and computes root motion for this frame.
    //   playing    - false freezes time, transitions and fades.
    //   speedScale - overall playback speed (AnimatorComponent::Speed).
    void Update(const AnimatorController& controller, const SkeletonAsset& skeleton,
                const AnimationLibrary& clips, float delta, bool playing,
                float speedScale = 1.0f);

    bool IsInTransition() const { return PreviousState >= 0 && FadeDuration > 1e-6f; }
    // 0 = fully previous state, 1 = fully current state.
    float GetFadeAlpha() const;
    // Name of the current state, or an empty string.
    const std::string& GetCurrentStateName(const AnimatorController& controller) const;
};

}
