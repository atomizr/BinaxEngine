#include "Animation/AnimatorControllerSelfTest.h"

#include "Animation/AnimatorController.h"
#include "Animation/AnimatorRuntime.h"
#include "ECS/Components/AnimatorComponent.h"
#include "ECS/Components/Transform.h"
#include "ECS/Systems/AnimationSystem.h"
#include "Renderer/AnimationClip.h"
#include "Renderer/Skeleton.h"

#include <entt/entt.hpp>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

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

bool NearVec(const glm::vec3& a, const glm::vec3& b, float eps = 1e-3f)
{
    return glm::dot(a - b, a - b) <= eps * eps;
}

SkeletonAsset MakeSkeleton()
{
    SkeletonAsset s;
    s.Name = "AnimatorProbeRig";
    SkeletonNode root;
    root.Name = "Root";
    root.Parent = -1;
    root.Local = glm::mat4(1.0f);
    SkeletonNode hips;
    hips.Name = "Hips";
    hips.Parent = 0;
    hips.Local = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 1.0f, 0.0f));
    SkeletonNode spine;
    spine.Name = "Spine";
    spine.Parent = 1;
    spine.Local = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.5f, 0.0f));
    s.Nodes.push_back(root);
    s.Nodes.push_back(hips);
    s.Nodes.push_back(spine);
    s.Rebuild();
    return s;
}

AnimationClip MakeStaticClip(const std::string& name, float duration, float rootX)
{
    AnimationClip c;
    c.Name = name;
    c.Duration = duration;
    AnimationChannel root;
    root.NodeName = "Root";
    root.Positions.push_back({ 0.0f, glm::vec3(rootX, 0.0f, 0.0f) });
    root.Positions.push_back({ duration, glm::vec3(rootX, 0.0f, 0.0f) });
    root.Rotations.push_back({ 0.0f, glm::quat(1.0f, 0.0f, 0.0f, 0.0f) });
    root.Rotations.push_back({ duration, glm::quat(1.0f, 0.0f, 0.0f, 0.0f) });
    root.Scales.push_back({ 0.0f, glm::vec3(1.0f) });
    root.Scales.push_back({ duration, glm::vec3(1.0f) });
    c.Channels.push_back(root);
    c.Rebuild();
    return c;
}

AnimationClip MakeLinearRootClip(const std::string& name, float duration,
                                 float startX, float endX,
                                 float startYawDeg, float endYawDeg)
{
    AnimationClip c;
    c.Name = name;
    c.Duration = duration;
    AnimationChannel root;
    root.NodeName = "Root";
    root.Positions.push_back({ 0.0f, glm::vec3(startX, 0.0f, 0.0f) });
    root.Positions.push_back({ duration, glm::vec3(endX, 0.0f, 0.0f) });
    root.Rotations.push_back({ 0.0f, glm::angleAxis(glm::radians(startYawDeg), glm::vec3(0.0f, 1.0f, 0.0f)) });
    root.Rotations.push_back({ duration, glm::angleAxis(glm::radians(endYawDeg), glm::vec3(0.0f, 1.0f, 0.0f)) });
    root.Scales.push_back({ 0.0f, glm::vec3(1.0f) });
    root.Scales.push_back({ duration, glm::vec3(1.0f) });
    c.Channels.push_back(root);

    AnimationChannel hips;
    hips.NodeName = "Hips";
    hips.Positions.push_back({ 0.0f, glm::vec3(0.0f, 1.0f, 0.0f) });
    hips.Positions.push_back({ duration, glm::vec3(0.0f, 1.0f, 0.0f) });
    hips.Rotations.push_back({ 0.0f, glm::quat(1.0f, 0.0f, 0.0f, 0.0f) });
    hips.Rotations.push_back({ duration, glm::quat(1.0f, 0.0f, 0.0f, 0.0f) });
    hips.Scales.push_back({ 0.0f, glm::vec3(1.0f) });
    hips.Scales.push_back({ duration, glm::vec3(1.0f) });
    c.Channels.push_back(hips);
    c.Rebuild();
    return c;
}

AnimatorParameter FloatParam(const std::string& name, float def = 0.0f)
{
    AnimatorParameter p;
    p.Name = name;
    p.Type = AnimatorParameterType::Float;
    p.DefaultFloat = def;
    return p;
}

AnimatorParameter IntParam(const std::string& name, int def = 0)
{
    AnimatorParameter p;
    p.Name = name;
    p.Type = AnimatorParameterType::Int;
    p.DefaultInt = def;
    return p;
}

AnimatorParameter BoolParam(const std::string& name, bool def)
{
    AnimatorParameter p;
    p.Name = name;
    p.Type = AnimatorParameterType::Bool;
    p.DefaultBool = def;
    return p;
}

AnimatorParameter TriggerParam(const std::string& name)
{
    AnimatorParameter p;
    p.Name = name;
    p.Type = AnimatorParameterType::Trigger;
    return p;
}

AnimatorCondition Cond(const std::string& name, AnimatorConditionMode mode, float threshold = 0.0f)
{
    AnimatorCondition c;
    c.Parameter = name;
    c.Mode = mode;
    c.Threshold = threshold;
    return c;
}

AnimatorController MakeBasicController()
{
    AnimatorController c;
    c.Name = "Basic";
    c.DefaultState = "Idle";
    c.Parameters = {
        FloatParam("Speed"),
        BoolParam("Grounded", true),
        TriggerParam("Jump"),
    };

    AnimatorState idle;
    idle.Name = "Idle";
    idle.Clip = "Idle";
    {
        AnimatorTransition t;
        t.Destination = "Run";
        t.Duration = 0.5f;
        t.Conditions.push_back(Cond("Speed", AnimatorConditionMode::Greater, 0.5f));
        idle.Transitions.push_back(t);

        AnimatorTransition jump;
        jump.Destination = "Jump";
        jump.Duration = 0.0f;
        jump.Conditions.push_back(Cond("Grounded", AnimatorConditionMode::If));
        jump.Conditions.push_back(Cond("Jump", AnimatorConditionMode::If));
        idle.Transitions.push_back(jump);
    }

    AnimatorState run;
    run.Name = "Run";
    run.Clip = "Run";
    {
        AnimatorTransition t;
        t.Destination = "Idle";
        t.Duration = 0.0f;
        t.Conditions.push_back(Cond("Speed", AnimatorConditionMode::Less, 0.5f));
        run.Transitions.push_back(t);
    }

    AnimatorState jump;
    jump.Name = "Jump";
    jump.Clip = "Jump";
    jump.Loop = false;

    c.States = { idle, run, jump };
    return c;
}

AnimatorController MakeBlendController()
{
    AnimatorController c;
    c.Name = "Blends";
    c.DefaultState = "Blend1D";
    c.Parameters = {
        FloatParam("Blend"),
        FloatParam("BX"),
        FloatParam("BY"),
        IntParam("Mode"),
    };

    AnimatorState one;
    one.Name = "Blend1D";
    one.Blend.Enabled = true;
    one.Blend.Type = AnimatorBlendType::Simple1D;
    one.Blend.Parameter = "Blend";
    one.Blend.Children = { { "Idle", 0.0f, 0.0f, 0.0f }, { "Run", 10.0f, 0.0f, 0.0f } };

    AnimatorState two;
    two.Name = "Blend2D";
    two.Blend.Enabled = true;
    two.Blend.Type = AnimatorBlendType::Simple2D;
    two.Blend.ParameterX = "BX";
    two.Blend.ParameterY = "BY";
    two.Blend.Children = {
        { "Idle", 0.0f, 0.0f, 0.0f },
        { "Run", 0.0f, 1.0f, 0.0f },
        { "Clip20", 0.0f, 0.0f, 1.0f },
    };

    AnimatorState direct;
    direct.Name = "Direct";
    direct.Blend.Enabled = true;
    direct.Blend.Type = AnimatorBlendType::Direct;
    direct.Blend.Parameter = "Mode";
    direct.Blend.Children = { { "Idle", 0.0f, 0.0f, 0.0f }, { "Run", 0.0f, 0.0f, 0.0f } };

    c.States = { one, two, direct };
    return c;
}

AnimatorController MakeExitController(bool loop, float exitTime)
{
    AnimatorController c;
    c.Name = "Exit";
    c.DefaultState = "A";
    AnimatorState a;
    a.Name = "A";
    a.Clip = "Idle";
    a.Loop = loop;
    AnimatorTransition t;
    t.Destination = "B";
    t.Duration = 0.0f;
    t.HasExitTime = true;
    t.ExitTime = exitTime;
    a.Transitions.push_back(t);
    AnimatorState b;
    b.Name = "B";
    b.Clip = "Jump";
    c.States = { a, b };
    return c;
}

AnimatorController MakeRootMotionController()
{
    AnimatorController c;
    c.Name = "RootMotion";
    c.DefaultState = "Walk";
    c.RootMotionNode = "Root";
    AnimatorState walk;
    walk.Name = "Walk";
    walk.Clip = "WalkLinear";
    walk.Loop = true;
    walk.RootMotion = true;
    c.States = { walk };
    return c;
}

} // namespace

bool RunAnimatorControllerSelfTest()
{
    g_Failures = 0;
    std::setvbuf(stdout, nullptr, _IONBF, 0);

    auto& lib = AnimationLibrary::Get();
    auto& ctrlLib = AnimatorControllerLibrary::Get();
    lib.Clear();
    ctrlLib.Clear();

    lib.Add("Idle", MakeStaticClip("Idle", 1.0f, 0.0f));
    lib.Add("Run", MakeStaticClip("Run", 1.0f, 10.0f));
    lib.Add("Jump", MakeStaticClip("Jump", 1.0f, 20.0f));
    lib.Add("Clip20", MakeStaticClip("Clip20", 1.0f, 20.0f));
    lib.Add("WalkLinear", MakeLinearRootClip("WalkLinear", 1.0f, 0.0f, 2.0f, 0.0f, 90.0f));

    const SkeletonAsset skeleton = MakeSkeleton();

    // --- asset validation + JSON round-trip -----------------------------
    AnimatorController combined = MakeBasicController();
    {
        AnimatorState blend;
        blend.Name = "Blend";
        blend.Blend.Enabled = true;
        blend.Blend.Type = AnimatorBlendType::Simple1D;
        blend.Blend.Parameter = "Speed";
        blend.Blend.Children = { { "Idle", 0.0f, 0.0f, 0.0f }, { "Run", 5.0f, 0.0f, 0.0f } };
        AnimatorTransition t;
        t.Destination = "Idle";
        t.Duration = 0.25f;
        t.HasExitTime = true;
        t.ExitTime = 0.8f;
        t.Conditions.push_back(Cond("Grounded", AnimatorConditionMode::If));
        blend.Transitions.push_back(t);
        combined.States.push_back(blend);
        combined.RootMotionNode = "Hips";
    }
    std::string validationError;
    Check(combined.Validate(&validationError), "controller validates against its state graph");
    Check(combined.FindState("Missing") < 0 && combined.FindDefaultState() == 0,
          "state lookup and default-state fallback work");

    AnimatorController invalid;
    invalid.DefaultState = "A";
    AnimatorState invalidState;
    invalidState.Name = "A";
    invalidState.Clip = "Idle";
    AnimatorTransition invalidTransition;
    invalidTransition.Destination = "Nope";
    invalidState.Transitions.push_back(invalidTransition);
    invalid.States.push_back(invalidState);
    Check(!invalid.Validate(&validationError) && !validationError.empty(),
          "validation rejects a transition to an unknown state");

    const AnimatorControllerHandle savedHandle = ctrlLib.Add("ProbeController", combined);
    const std::string tempPath =
        (std::filesystem::temp_directory_path() / "binax_animator_selftest.bxcontroller").string();
    Check(ctrlLib.Save(savedHandle, tempPath), "controller saves to .bxcontroller");
    ctrlLib.Clear();
    Check(ctrlLib.Load(tempPath), "saved .bxcontroller loads back");
    const AnimatorControllerHandle loadedHandle = ctrlLib.Find("ProbeController");
    Check(ctrlLib.IsValid(loadedHandle), "loaded controller is registered by name");
    if (ctrlLib.IsValid(loadedHandle))
    {
        const AnimatorController& loaded = ctrlLib.Get(loadedHandle);
        Check(loaded.States.size() == combined.States.size() &&
                  loaded.Parameters.size() == combined.Parameters.size() &&
                  loaded.DefaultState == "Idle" && loaded.RootMotionNode == "Hips" &&
                  loaded.FindState("Blend") >= 0,
              ".bxcontroller round-trips states, parameters and default state");
        const int blendIndex = loaded.FindState("Blend");
        Check(blendIndex >= 0 && loaded.States[blendIndex].Blend.Enabled &&
                  loaded.States[blendIndex].Blend.Children.size() == 2 &&
                  loaded.States[blendIndex].Blend.Children[1].Threshold == 5.0f,
              "blend-tree type, parameter and children survive save/load");
        const int idleIndex = loaded.FindState("Idle");
        Check(idleIndex >= 0 && loaded.States[idleIndex].Transitions.size() == 2 &&
                  loaded.States[idleIndex].Transitions[0].Duration == 0.5f &&
                  loaded.States[idleIndex].Transitions[0].Conditions.size() == 1 &&
                  loaded.States[idleIndex].Transitions[0].Conditions[0].Mode ==
                      AnimatorConditionMode::Greater,
              "transitions, cross-fade durations and conditions survive save/load");
        Check(loaded.Revision == ctrlLib.Get(loadedHandle).Revision &&
                  loaded.Revision != combined.Revision,
              "library assigns each loaded controller a fresh runtime revision");
    }
    std::filesystem::remove(tempPath);

    // --- parameters / defaults ------------------------------------------
    AnimatorController basic = MakeBasicController();
    basic.Revision = 101;
    AnimatorRuntime rt;
    rt.Bind(basic);
    Check(rt.CurrentState == 0 && rt.GetCurrentStateName(basic) == "Idle" &&
              rt.GetFloat(basic, "Speed") == 0.0f && rt.GetBool(basic, "Grounded"),
          "Bind enters the default state and initialises parameter defaults");
    Check(rt.SetFloat(basic, "Speed", 1.0f) && rt.GetFloat(basic, "Speed") == 1.0f,
          "float parameter set/get works");
    Check(!rt.SetFloat(basic, "Grounded", 1.0f) && !rt.SetBool(basic, "Speed", true) &&
              !rt.SetTrigger(basic, "Missing") && !rt.SetInt(basic, "Speed", 3),
          "parameter setters reject wrong types and unknown names");

    // --- transition conditions + trigger consumption --------------------
    rt.Bind(basic, true);
    rt.SetBool(basic, "Grounded", false);
    rt.SetTrigger(basic, "Jump");
    rt.Update(basic, skeleton, lib, 0.1f, true);
    Check(rt.CurrentState == 0 && rt.GetTrigger(basic, "Jump"),
          "a blocked trigger transition neither fires nor consumes the trigger");
    rt.SetBool(basic, "Grounded", true);
    rt.Update(basic, skeleton, lib, 0.1f, true);
    Check(rt.CurrentState == basic.FindState("Jump") && !rt.GetTrigger(basic, "Jump"),
          "trigger transition fires on all conditions and consumes the trigger");
    Check(NearVec(rt.Pose.Positions[0], glm::vec3(20.0f, 0.0f, 0.0f)),
          "simple state samples the clip at the state play-head");

    // --- float condition + cross-fade -----------------------------------
    rt.Bind(basic, true);
    rt.Update(basic, skeleton, lib, 0.1f, true);
    rt.SetFloat(basic, "Speed", 1.0f);
    rt.Update(basic, skeleton, lib, 0.1f, true);
    Check(rt.CurrentState == basic.FindState("Run") && rt.PreviousState == 0 &&
              rt.IsInTransition() && Near(rt.GetFadeAlpha(), 0.0f),
          "a float condition starts a cross-fade from the previous state");
    rt.Update(basic, skeleton, lib, 0.25f, true);
    Check(Near(rt.GetFadeAlpha(), 0.5f) && Near(rt.Pose.Positions[0].x, 5.0f, 0.05f),
          "cross-fade blends the poses half-way at half the transition duration");
    rt.Update(basic, skeleton, lib, 0.3f, true);
    Check(rt.PreviousState < 0 && Near(rt.Pose.Positions[0].x, 10.0f, 0.05f),
          "cross-fade completes and drops the outgoing state");
    rt.SetFloat(basic, "Speed", 0.0f);
    rt.Update(basic, skeleton, lib, 0.05f, true);
    Check(rt.CurrentState == 0, "return transition fires when the condition becomes true");
    Check(rt.PlayState(basic, "Jump", 0.0f) && rt.CurrentState == basic.FindState("Jump") &&
              rt.PreviousState < 0,
          "PlayState snaps to the requested state without a fade");
    rt.Update(basic, skeleton, lib, 0.1f, true);
    Check(!rt.PlayState(basic, "DoesNotExist", 0.0f), "PlayState rejects unknown states");

    // --- exit time ------------------------------------------------------
    AnimatorController exitOnce = MakeExitController(false, 0.5f);
    exitOnce.Revision = 102;
    AnimatorRuntime exitRt;
    exitRt.Bind(exitOnce);
    exitRt.Update(exitOnce, skeleton, lib, 0.4f, true);
    Check(exitRt.CurrentState == 0, "exit-time transition waits for the threshold");
    exitRt.Update(exitOnce, skeleton, lib, 0.2f, true);
    Check(exitRt.CurrentState == 1, "non-looping exit-time transition fires when time crosses it");

    AnimatorController exitWrap = MakeExitController(true, 0.95f);
    exitWrap.Revision = 103;
    exitRt.Bind(exitWrap, true);
    exitRt.Update(exitWrap, skeleton, lib, 0.8f, true);
    Check(exitRt.CurrentState == 0, "looping state does not exit before the exit time");
    exitRt.Update(exitWrap, skeleton, lib, 0.3f, true);
    Check(exitRt.CurrentState == 1, "exit time is detected across a loop wrap");

    // --- blend trees ----------------------------------------------------
    AnimatorController blends = MakeBlendController();
    blends.Revision = 104;
    AnimatorRuntime blendRt;
    blendRt.Bind(blends);
    blendRt.SetFloat(blends, "Blend", 5.0f);
    blendRt.Update(blends, skeleton, lib, 0.0f, true);
    Check(Near(blendRt.Pose.Positions[0].x, 5.0f), "1D blend tree interpolates between thresholds");
    blendRt.SetFloat(blends, "Blend", 2.5f);
    blendRt.Update(blends, skeleton, lib, 0.0f, true);
    Check(Near(blendRt.Pose.Positions[0].x, 2.5f), "1D blend tree follows parameter changes");
    blendRt.SetFloat(blends, "Blend", -3.0f);
    blendRt.Update(blends, skeleton, lib, 0.0f, true);
    Check(Near(blendRt.Pose.Positions[0].x, 0.0f), "1D blend clamps below the first threshold");
    blendRt.SetFloat(blends, "Blend", 40.0f);
    blendRt.Update(blends, skeleton, lib, 0.0f, true);
    Check(Near(blendRt.Pose.Positions[0].x, 10.0f), "1D blend clamps above the last threshold");

    blendRt.PlayState(blends, "Blend2D", 0.0f);
    blendRt.SetFloat(blends, "BX", 1.0f);
    blendRt.SetFloat(blends, "BY", 0.0f);
    blendRt.Update(blends, skeleton, lib, 0.0f, true);
    Check(Near(blendRt.Pose.Positions[0].x, 10.0f), "2D blend tree hits an exact child position");
    blendRt.SetFloat(blends, "BX", 0.0f);
    blendRt.SetFloat(blends, "BY", 1.0f);
    blendRt.Update(blends, skeleton, lib, 0.0f, true);
    Check(Near(blendRt.Pose.Positions[0].x, 20.0f), "2D blend tree picks the second exact child");
    blendRt.SetFloat(blends, "BX", 0.5f);
    blendRt.SetFloat(blends, "BY", 0.5f);
    blendRt.Update(blends, skeleton, lib, 0.0f, true);
    Check(Near(blendRt.Pose.Positions[0].x, 10.0f, 0.05f),
          "2D blend tree distributes weights by inverse distance");

    blendRt.PlayState(blends, "Direct", 0.0f);
    blendRt.SetInt(blends, "Mode", 1);
    blendRt.Update(blends, skeleton, lib, 0.0f, true);
    Check(Near(blendRt.Pose.Positions[0].x, 10.0f), "Direct blend tree selects a child by int parameter");
    blendRt.SetInt(blends, "Mode", 99);
    blendRt.Update(blends, skeleton, lib, 0.0f, true);
    Check(Near(blendRt.Pose.Positions[0].x, 10.0f), "Direct blend clamps the child index");

    // --- root motion ----------------------------------------------------
    AnimatorController rootCtrl = MakeRootMotionController();
    rootCtrl.Revision = 105;
    AnimatorRuntime rootRt;
    rootRt.Bind(rootCtrl);
    glm::vec3 rootMotionSum(0.0f);
    glm::quat rootYaw(1.0f, 0.0f, 0.0f, 0.0f);
    bool rootActive = true;
    for (int i = 0; i < 10; ++i)
    {
        rootRt.Update(rootCtrl, skeleton, lib, 0.1f, true);
        rootMotionSum += rootRt.RootMotionDeltaPosition;
        rootYaw = glm::normalize(rootYaw * rootRt.RootMotionDeltaRotation);
        rootActive = rootActive && rootRt.RootMotionActive;
    }
    Check(rootActive, "root motion reports the active state flag");
    Check(NearVec(rootMotionSum, glm::vec3(2.0f, 0.0f, 0.0f), 1e-2f),
          "root translation accumulates over a full looping cycle (wrap-safe)");
    const float yawAngle = 2.0f * std::acos(std::clamp(std::abs(rootYaw.w), 0.0f, 1.0f));
    Check(Near(yawAngle, glm::radians(90.0f), 1e-2f),
          "root rotation delta extracts exactly the yaw over the cycle");
    Check(Near(rootRt.StateTime, 0.0f, 1e-4f), "looping state time wraps to zero");

    rootCtrl.RootMotionNode = "Hips";
    rootCtrl.Revision = 106;
    rootRt.Bind(rootCtrl, true);
    rootRt.Update(rootCtrl, skeleton, lib, 0.1f, true);
    Check(NearVec(rootRt.RootMotionDeltaPosition, glm::vec3(0.0f)),
          "RootMotionNode selects the named skeleton node");
    rootCtrl.States[0].RootMotion = false;
    rootCtrl.Revision = 107;
    rootRt.Bind(rootCtrl, true);
    rootRt.Update(rootCtrl, skeleton, lib, 0.1f, true);
    Check(!rootRt.RootMotionActive && NearVec(rootRt.RootMotionDeltaPosition, glm::vec3(0.0f)),
          "root motion disabled on a state produces no delta");

    // --- paused playback ------------------------------------------------
    rootCtrl.States[0].RootMotion = true;
    rootCtrl.RootMotionNode = "Root";
    rootCtrl.Revision = 108;
    rootRt.Bind(rootCtrl, true);
    rootRt.Update(rootCtrl, skeleton, lib, 0.25f, false);
    Check(Near(rootRt.StateTime, 0.0f) && NearVec(rootRt.RootMotionDeltaPosition, glm::vec3(0.0f)) &&
              NearVec(rootRt.Pose.Positions[0], glm::vec3(0.0f)),
          "paused playback freezes time, pose and root motion");

    // --- ECS root-motion application ------------------------------------
    entt::registry registry;
    const entt::entity entity = registry.create();
    AnimatorComponent ac;
    ac.Runtime.RootMotionActive = true;
    ac.Runtime.RootMotionDeltaPosition = glm::vec3(1.0f, 2.0f, 0.0f);
    ac.Runtime.RootMotionDeltaRotation = glm::angleAxis(glm::radians(90.0f), glm::vec3(0.0f, 1.0f, 0.0f));
    registry.emplace<AnimatorComponent>(entity, std::move(ac));
    registry.emplace<Transform>(entity);
    AnimationSystem::ApplyRootMotion(registry);
    const Transform& moved = registry.get<Transform>(entity);
    Check(NearVec(moved.Position, glm::vec3(1.0f, 2.0f, 0.0f)),
          "AnimationSystem applies root-motion translation to the entity Transform");
    Check(NearVec(moved.Rotation * glm::vec3(0.0f, 0.0f, 1.0f), glm::vec3(1.0f, 0.0f, 0.0f)),
          "AnimationSystem composes root-motion yaw into the entity rotation");

    lib.Clear();
    ctrlLib.Clear();

    std::printf("AnimatorController self-test: %s (%d failure%s)\n",
                g_Failures == 0 ? "PASSED" : "FAILED", g_Failures,
                g_Failures == 1 ? "" : "s");
    return g_Failures == 0;
}

} // namespace Binax
