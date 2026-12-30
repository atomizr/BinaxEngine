#include "Animation/AnimatorRuntime.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace Binax {

namespace {

struct BlendLeaf
{
    AnimationHandle Clip = kInvalidAnimation;
    float Weight = 0.0f;
};

float StateDuration(const AnimatorState& state, const AnimationLibrary& clips)
{
    float duration = 0.0f;
    if (state.Blend.Enabled)
    {
        for (const auto& child : state.Blend.Children)
        {
            const AnimationHandle h = clips.Find(child.Clip);
            if (clips.IsValid(h))
                duration = std::max(duration, clips.Get(h).Duration);
        }
    }
    else
    {
        const AnimationHandle h = clips.Find(state.Clip);
        if (clips.IsValid(h))
            duration = clips.Get(h).Duration;
    }
    return duration > 1e-5f ? duration : 1.0f;
}

void AddLeaf(std::vector<BlendLeaf>& out, const AnimationLibrary& clips,
             const std::string& clipName, float weight)
{
    if (weight <= 1e-5f || clipName.empty())
        return;
    const AnimationHandle h = clips.Find(clipName);
    if (clips.IsValid(h))
        out.push_back({ h, weight });
}

// Converts controller parameters into a list of weighted clips.  Invalid clip
// names and unbound parameters simply produce no leaves, in which case the
// state evaluates to the skeleton's default pose.
void CollectLeaves(const AnimatorRuntime& rt, const AnimatorController& controller,
                   const AnimatorState& state, const AnimationLibrary& clips,
                   std::vector<BlendLeaf>& out)
{
    out.clear();
    if (!state.Blend.Enabled)
    {
        AddLeaf(out, clips, state.Clip, 1.0f);
        return;
    }

    const AnimatorBlendTree& blend = state.Blend;
    const size_t childCount = blend.Children.size();
    if (childCount == 0)
        return;

    switch (blend.Type)
    {
    case AnimatorBlendType::Simple1D:
    {
        const int index = controller.FindParameter(blend.Parameter);
        if (index < 0 || controller.Parameters[static_cast<size_t>(index)].Type != AnimatorParameterType::Float)
            return;
        const float value = rt.FloatValues[static_cast<size_t>(index)];

        std::vector<size_t> order(childCount);
        std::iota(order.begin(), order.end(), size_t{ 0 });
        std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b)
        {
            return blend.Children[a].Threshold < blend.Children[b].Threshold;
        });

        const float first = blend.Children[order.front()].Threshold;
        const float last = blend.Children[order.back()].Threshold;
        if (value <= first)
        {
            AddLeaf(out, clips, blend.Children[order.front()].Clip, 1.0f);
            return;
        }
        if (value >= last)
        {
            AddLeaf(out, clips, blend.Children[order.back()].Clip, 1.0f);
            return;
        }
        for (size_t k = 0; k + 1 < childCount; ++k)
        {
            const size_t a = order[k];
            const size_t b = order[k + 1];
            const float ta = blend.Children[a].Threshold;
            const float tb = blend.Children[b].Threshold;
            if (value < ta || value > tb)
                continue;
            const float span = tb - ta;
            if (span <= 1e-6f)
            {
                AddLeaf(out, clips, blend.Children[b].Clip, 1.0f);
            }
            else
            {
                const float f = (value - ta) / span;
                AddLeaf(out, clips, blend.Children[a].Clip, 1.0f - f);
                AddLeaf(out, clips, blend.Children[b].Clip, f);
            }
            return;
        }
        return;
    }
    case AnimatorBlendType::Simple2D:
    {
        const int xi = controller.FindParameter(blend.ParameterX);
        const int yi = controller.FindParameter(blend.ParameterY);
        if (xi < 0 || yi < 0 ||
            controller.Parameters[static_cast<size_t>(xi)].Type != AnimatorParameterType::Float ||
            controller.Parameters[static_cast<size_t>(yi)].Type != AnimatorParameterType::Float)
            return;
        const float x = rt.FloatValues[static_cast<size_t>(xi)];
        const float y = rt.FloatValues[static_cast<size_t>(yi)];

        std::vector<float> weights(childCount, 0.0f);
        float sum = 0.0f;
        for (size_t i = 0; i < childCount; ++i)
        {
            const float dx = x - blend.Children[i].X;
            const float dy = y - blend.Children[i].Y;
            const float d2 = dx * dx + dy * dy;
            if (d2 < 1e-10f)
            {
                AddLeaf(out, clips, blend.Children[i].Clip, 1.0f);
                return;
            }
            weights[i] = 1.0f / (d2 + 1e-4f);
            sum += weights[i];
        }
        if (sum <= 0.0f)
            return;
        for (size_t i = 0; i < childCount; ++i)
            AddLeaf(out, clips, blend.Children[i].Clip, weights[i] / sum);
        return;
    }
    case AnimatorBlendType::Direct:
    {
        const int index = controller.FindParameter(blend.Parameter);
        if (index < 0 || controller.Parameters[static_cast<size_t>(index)].Type != AnimatorParameterType::Int)
            return;
        const int value = std::clamp(rt.IntValues[static_cast<size_t>(index)], 0, static_cast<int>(childCount) - 1);
        AddLeaf(out, clips, blend.Children[static_cast<size_t>(value)].Clip, 1.0f);
        return;
    }
    }
}

void AddScaledQuat(glm::quat& acc, const glm::quat& q, float w)
{
    acc.w += q.w * w;
    acc.x += q.x * w;
    acc.y += q.y * w;
    acc.z += q.z * w;
}

void SampleChannel(const AnimationClip& clip, const SkeletonNode& node, float time,
                   glm::vec3& position, glm::quat& rotation, glm::vec3& scale)
{
    position = node.DefaultPosition;
    rotation = node.DefaultRotation;
    scale = node.DefaultScale;
    if (const AnimationChannel* ch = clip.FindChannel(node.Name))
    {
        position = SampleVec3Keys(ch->Positions, time, position);
        rotation = SampleQuatKeys(ch->Rotations, time, rotation);
        scale = SampleVec3Keys(ch->Scales, time, scale);
    }
}

void EvaluateStatePose(const AnimatorRuntime& rt, const AnimatorController& controller,
                       const AnimatorState& state, const SkeletonAsset& skeleton,
                       const AnimationLibrary& clips, float normalizedTime,
                       AnimatorPose& out)
{
    const size_t nodeCount = skeleton.Nodes.size();
    out.Positions.assign(nodeCount, glm::vec3(0.0f));
    out.Rotations.assign(nodeCount, glm::quat(0.0f, 0.0f, 0.0f, 0.0f));
    out.Scales.assign(nodeCount, glm::vec3(0.0f));
    if (nodeCount == 0)
        return;

    std::vector<BlendLeaf> leaves;
    CollectLeaves(rt, controller, state, clips, leaves);

    std::vector<glm::quat> reference(nodeCount, glm::quat(1.0f, 0.0f, 0.0f, 0.0f));
    std::vector<uint8_t> hasReference(nodeCount, 0);
    float totalWeight = 0.0f;

    for (const BlendLeaf& leaf : leaves)
    {
        if (!clips.IsValid(leaf.Clip))
            continue;
        const AnimationClip& clip = clips.Get(leaf.Clip);
        const float time = normalizedTime * clip.Duration;
        for (size_t i = 0; i < nodeCount; ++i)
        {
            glm::vec3 position, scale;
            glm::quat rotation;
            SampleChannel(clip, skeleton.Nodes[i], time, position, rotation, scale);

            if (!hasReference[i])
            {
                reference[i] = rotation;
                hasReference[i] = 1;
            }
            else if (glm::dot(rotation, reference[i]) < 0.0f)
            {
                rotation = -rotation;
            }

            out.Positions[i] += position * leaf.Weight;
            out.Scales[i] += scale * leaf.Weight;
            AddScaledQuat(out.Rotations[i], rotation, leaf.Weight);
        }
        totalWeight += leaf.Weight;
    }

    if (totalWeight <= 1e-6f)
    {
        out.AssignDefaults(skeleton);
        return;
    }
    for (size_t i = 0; i < nodeCount; ++i)
    {
        out.Positions[i] /= totalWeight;
        out.Scales[i] /= totalWeight;
        const float lengthSq = glm::dot(out.Rotations[i], out.Rotations[i]);
        out.Rotations[i] = lengthSq > 1e-10f
            ? glm::normalize(out.Rotations[i])
            : skeleton.Nodes[i].DefaultRotation;
    }
}

void BlendPoses(AnimatorPose& current, const AnimatorPose& other, float otherWeight)
{
    if (otherWeight <= 1e-5f || current.Positions.size() != other.Positions.size())
        return;
    const float currentWeight = 1.0f - otherWeight;
    for (size_t i = 0; i < current.Positions.size(); ++i)
    {
        current.Positions[i] = current.Positions[i] * currentWeight + other.Positions[i] * otherWeight;
        current.Scales[i] = current.Scales[i] * currentWeight + other.Scales[i] * otherWeight;
        glm::quat a = current.Rotations[i];
        glm::quat b = other.Rotations[i];
        if (glm::dot(a, b) < 0.0f)
            b = -b;
        current.Rotations[i] = glm::normalize(a * currentWeight + b * otherWeight);
    }
}

bool ConditionBool(bool value, AnimatorConditionMode mode, float threshold)
{
    switch (mode)
    {
    case AnimatorConditionMode::If:       return value;
    case AnimatorConditionMode::IfNot:    return !value;
    case AnimatorConditionMode::Greater:  return (value ? 1.0f : 0.0f) > threshold;
    case AnimatorConditionMode::Less:     return (value ? 1.0f : 0.0f) < threshold;
    case AnimatorConditionMode::Equals:   return value == (threshold >= 0.5f);
    case AnimatorConditionMode::NotEqual: return value != (threshold >= 0.5f);
    }
    return false;
}

bool CheckCondition(const AnimatorRuntime& rt, const AnimatorController& controller,
                    const AnimatorCondition& condition)
{
    const int index = controller.FindParameter(condition.Parameter);
    if (index < 0)
        return false;
    const AnimatorParameterType type = controller.Parameters[static_cast<size_t>(index)].Type;
    switch (type)
    {
    case AnimatorParameterType::Float:
    {
        const float value = rt.FloatValues[static_cast<size_t>(index)];
        switch (condition.Mode)
        {
        case AnimatorConditionMode::If:       return value != 0.0f;
        case AnimatorConditionMode::IfNot:    return value == 0.0f;
        case AnimatorConditionMode::Greater:  return value > condition.Threshold;
        case AnimatorConditionMode::Less:     return value < condition.Threshold;
        case AnimatorConditionMode::Equals:   return std::abs(value - condition.Threshold) <= 1e-4f;
        case AnimatorConditionMode::NotEqual: return std::abs(value - condition.Threshold) > 1e-4f;
        }
        break;
    }
    case AnimatorParameterType::Int:
    {
        const int value = rt.IntValues[static_cast<size_t>(index)];
        const int threshold = static_cast<int>(std::lround(condition.Threshold));
        switch (condition.Mode)
        {
        case AnimatorConditionMode::If:       return value != 0;
        case AnimatorConditionMode::IfNot:    return value == 0;
        case AnimatorConditionMode::Greater:  return value > threshold;
        case AnimatorConditionMode::Less:     return value < threshold;
        case AnimatorConditionMode::Equals:   return value == threshold;
        case AnimatorConditionMode::NotEqual: return value != threshold;
        }
        break;
    }
    case AnimatorParameterType::Bool:
        return ConditionBool(rt.BoolValues[static_cast<size_t>(index)] != 0, condition.Mode, condition.Threshold);
    case AnimatorParameterType::Trigger:
        return ConditionBool(rt.TriggerValues[static_cast<size_t>(index)] != 0, condition.Mode, condition.Threshold);
    }
    return false;
}

bool TryTakeTransition(AnimatorRuntime& rt, const AnimatorController& controller,
                       float oldTime, bool wrapped, float signedStep)
{
    if (rt.CurrentState < 0 || rt.CurrentState >= static_cast<int>(controller.States.size()))
        return false;
    const AnimatorState& state = controller.States[static_cast<size_t>(rt.CurrentState)];

    for (const AnimatorTransition& transition : state.Transitions)
    {
        if (transition.HasExitTime)
        {
            const float exitTime = std::clamp(transition.ExitTime, 0.0f, 1.0f);
            bool passed = false;
            if (!wrapped)
            {
                if (signedStep >= 0.0f)
                    passed = oldTime <= exitTime && exitTime <= rt.StateTime;
                else
                    passed = rt.StateTime <= exitTime && exitTime <= oldTime;
            }
            else
            {
                if (signedStep >= 0.0f)
                    passed = exitTime >= oldTime || exitTime <= rt.StateTime;
                else
                    passed = exitTime <= oldTime || exitTime >= rt.StateTime;
            }
            if (!passed)
                continue;
        }

        bool all = true;
        for (const AnimatorCondition& condition : transition.Conditions)
        {
            if (!CheckCondition(rt, controller, condition))
            {
                all = false;
                break;
            }
        }
        if (!all)
            continue;

        const int destination = controller.FindState(transition.Destination);
        if (destination < 0)
            continue;

        // A trigger is consumed only by the transition that actually uses it.
        for (const AnimatorCondition& condition : transition.Conditions)
        {
            const int index = controller.FindParameter(condition.Parameter);
            if (index >= 0 &&
                controller.Parameters[static_cast<size_t>(index)].Type == AnimatorParameterType::Trigger)
                rt.TriggerValues[static_cast<size_t>(index)] = 0;
        }

        rt.PreviousState = rt.CurrentState;
        rt.PreviousTime = rt.StateTime;
        rt.CurrentState = destination;
        rt.StateTime = 0.0f;
        rt.FadeDuration = std::max(transition.Duration, 0.0f);
        rt.FadeElapsed = 0.0f;
        if (rt.FadeDuration <= 1e-6f)
        {
            rt.PreviousState = -1;
            rt.PreviousTime = 0.0f;
            rt.FadeDuration = 0.0f;
        }
        return true;
    }
    return false;
}

void AdvanceStateTime(const AnimatorState& state, float duration, float delta,
                      float speedScale, float& time, bool& wrapped, float& signedStep)
{
    wrapped = false;
    signedStep = 0.0f;
    if (delta <= 0.0f || speedScale == 0.0f || state.Speed == 0.0f || duration <= 1e-6f)
        return;
    const float step = delta * speedScale * state.Speed / duration;
    if (!std::isfinite(step) || step == 0.0f)
        return;
    signedStep = step;
    const float raw = time + step;
    if (state.Loop)
    {
        if (raw >= 1.0f || raw < 0.0f)
        {
            wrapped = true;
            time = raw - std::floor(raw);
            if (time >= 1.0f)
                time = 0.0f;
        }
        else
        {
            time = raw;
        }
    }
    else
    {
        time = std::clamp(raw, 0.0f, 1.0f);
    }
}

int RootNodeIndex(const AnimatorController& controller, const SkeletonAsset& skeleton)
{
    if (skeleton.Nodes.empty())
        return -1;
    if (!controller.RootMotionNode.empty())
    {
        const auto it = skeleton.NodeByName.find(controller.RootMotionNode);
        if (it != skeleton.NodeByName.end() &&
            it->second >= 0 && it->second < static_cast<int>(skeleton.Nodes.size()))
            return it->second;
    }
    return 0;
}

bool SampleStateRoot(const AnimatorRuntime& rt, const AnimatorController& controller,
                     const AnimatorState& state, const SkeletonAsset& skeleton,
                     const AnimationLibrary& clips, int rootNode, float normalizedTime,
                     glm::vec3& outPosition, glm::quat& outRotation)
{
    const SkeletonNode& node = skeleton.Nodes[static_cast<size_t>(rootNode)];
    outPosition = node.DefaultPosition;
    outRotation = node.DefaultRotation;

    std::vector<BlendLeaf> leaves;
    CollectLeaves(rt, controller, state, clips, leaves);
    glm::vec3 position(0.0f);
    glm::quat rotation(0.0f, 0.0f, 0.0f, 0.0f);
    glm::quat reference = node.DefaultRotation;
    bool hasReference = false;
    float total = 0.0f;
    for (const BlendLeaf& leaf : leaves)
    {
        if (!clips.IsValid(leaf.Clip))
            continue;
        const AnimationClip& clip = clips.Get(leaf.Clip);
        glm::vec3 p, s;
        glm::quat q;
        SampleChannel(clip, node, normalizedTime * clip.Duration, p, q, s);
        if (!hasReference)
        {
            reference = q;
            hasReference = true;
        }
        else if (glm::dot(q, reference) < 0.0f)
        {
            q = -q;
        }
        position += p * leaf.Weight;
        AddScaledQuat(rotation, q, leaf.Weight);
        total += leaf.Weight;
    }
    if (total > 1e-6f)
    {
        outPosition = position / total;
        const float lengthSq = glm::dot(rotation, rotation);
        if (lengthSq > 1e-10f)
            outRotation = glm::normalize(rotation);
    }
    return true;
}

glm::quat YawTwist(const glm::quat& delta)
{
    glm::quat q = glm::normalize(delta);
    glm::quat twist(q.w, 0.0f, q.y, 0.0f);
    const float lengthSq = twist.w * twist.w + twist.y * twist.y;
    if (lengthSq < 1e-10f)
        return glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    return glm::normalize(twist);
}

void ComputeRootMotion(AnimatorRuntime& rt, const AnimatorController& controller,
                       const AnimatorState& state, const SkeletonAsset& skeleton,
                       const AnimationLibrary& clips, float oldTime, float newTime,
                       bool wrapped, float signedStep)
{
    const int rootNode = RootNodeIndex(controller, skeleton);
    if (rootNode < 0)
        return;

    glm::vec3 positionDelta(0.0f);
    glm::quat rotationDelta(1.0f, 0.0f, 0.0f, 0.0f);
    glm::vec3 aPos, bPos, cPos, dPos;
    glm::quat aRot, bRot, cRot, dRot;

    if (!wrapped)
    {
        SampleStateRoot(rt, controller, state, skeleton, clips, rootNode, oldTime, aPos, aRot);
        SampleStateRoot(rt, controller, state, skeleton, clips, rootNode, newTime, bPos, bRot);
        positionDelta = bPos - aPos;
        rotationDelta = bRot * glm::inverse(aRot);
    }
    else
    {
        SampleStateRoot(rt, controller, state, skeleton, clips, rootNode, oldTime, aPos, aRot);
        if (signedStep >= 0.0f)
        {
            SampleStateRoot(rt, controller, state, skeleton, clips, rootNode, 1.0f, bPos, bRot);
            SampleStateRoot(rt, controller, state, skeleton, clips, rootNode, 0.0f, cPos, cRot);
        }
        else
        {
            SampleStateRoot(rt, controller, state, skeleton, clips, rootNode, 0.0f, bPos, bRot);
            SampleStateRoot(rt, controller, state, skeleton, clips, rootNode, 1.0f, cPos, cRot);
        }
        SampleStateRoot(rt, controller, state, skeleton, clips, rootNode, newTime, dPos, dRot);

        // first: oldTime -> cycle end; second: cycle start -> newTime.
        positionDelta = (bPos - aPos) + (dPos - cPos);
        rotationDelta = (dRot * glm::inverse(cRot)) * (bRot * glm::inverse(aRot));
    }

    if (!std::isfinite(positionDelta.x) || !std::isfinite(positionDelta.y) ||
        !std::isfinite(positionDelta.z) || !std::isfinite(rotationDelta.w))
        return;
    rt.RootMotionDeltaPosition = positionDelta;
    rt.RootMotionDeltaRotation = YawTwist(rotationDelta);
}

} // namespace

void AnimatorPose::AssignDefaults(const SkeletonAsset& skeleton)
{
    const size_t n = skeleton.Nodes.size();
    Positions.resize(n);
    Rotations.resize(n);
    Scales.resize(n);
    for (size_t i = 0; i < n; ++i)
    {
        Positions[i] = skeleton.Nodes[i].DefaultPosition;
        Rotations[i] = skeleton.Nodes[i].DefaultRotation;
        Scales[i] = skeleton.Nodes[i].DefaultScale;
    }
}

void AnimatorRuntime::Bind(const AnimatorController& controller, bool force)
{
    if (Bound && !force && BoundRevision == controller.Revision)
        return;

    Bound = true;
    BoundRevision = controller.Revision;

    const size_t parameterCount = controller.Parameters.size();
    FloatValues.assign(parameterCount, 0.0f);
    IntValues.assign(parameterCount, 0);
    BoolValues.assign(parameterCount, 0);
    TriggerValues.assign(parameterCount, 0);
    for (size_t i = 0; i < parameterCount; ++i)
    {
        const AnimatorParameter& p = controller.Parameters[i];
        FloatValues[i] = p.DefaultFloat;
        IntValues[i] = p.DefaultInt;
        BoolValues[i] = p.DefaultBool ? 1 : 0;
        // Triggers always start cleared.
    }

    CurrentState = controller.FindDefaultState();
    PreviousState = -1;
    StateTime = 0.0f;
    PreviousTime = 0.0f;
    FadeDuration = 0.0f;
    FadeElapsed = 0.0f;
    RootMotionDeltaPosition = glm::vec3(0.0f);
    RootMotionDeltaRotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    RootMotionActive = false;
    Pose.Clear();
}

void AnimatorRuntime::EnsureBound(const AnimatorController& controller)
{
    if (!Bound || BoundRevision != controller.Revision)
        Bind(controller, true);
}

bool AnimatorRuntime::SetFloat(const AnimatorController& controller, const std::string& name, float value)
{
    EnsureBound(controller);
    const int i = controller.FindParameter(name);
    if (i < 0 || controller.Parameters[static_cast<size_t>(i)].Type != AnimatorParameterType::Float)
        return false;
    if (!std::isfinite(value))
        return false;
    FloatValues[static_cast<size_t>(i)] = value;
    return true;
}

bool AnimatorRuntime::SetInt(const AnimatorController& controller, const std::string& name, int value)
{
    EnsureBound(controller);
    const int i = controller.FindParameter(name);
    if (i < 0 || controller.Parameters[static_cast<size_t>(i)].Type != AnimatorParameterType::Int)
        return false;
    IntValues[static_cast<size_t>(i)] = value;
    return true;
}

bool AnimatorRuntime::SetBool(const AnimatorController& controller, const std::string& name, bool value)
{
    EnsureBound(controller);
    const int i = controller.FindParameter(name);
    if (i < 0 || controller.Parameters[static_cast<size_t>(i)].Type != AnimatorParameterType::Bool)
        return false;
    BoolValues[static_cast<size_t>(i)] = value ? 1 : 0;
    return true;
}

bool AnimatorRuntime::SetTrigger(const AnimatorController& controller, const std::string& name)
{
    EnsureBound(controller);
    const int i = controller.FindParameter(name);
    if (i < 0 || controller.Parameters[static_cast<size_t>(i)].Type != AnimatorParameterType::Trigger)
        return false;
    TriggerValues[static_cast<size_t>(i)] = 1;
    return true;
}

bool AnimatorRuntime::ResetTrigger(const AnimatorController& controller, const std::string& name)
{
    EnsureBound(controller);
    const int i = controller.FindParameter(name);
    if (i < 0 || controller.Parameters[static_cast<size_t>(i)].Type != AnimatorParameterType::Trigger)
        return false;
    TriggerValues[static_cast<size_t>(i)] = 0;
    return true;
}

float AnimatorRuntime::GetFloat(const AnimatorController& controller, const std::string& name, float fallback)
{
    EnsureBound(controller);
    const int i = controller.FindParameter(name);
    return (i >= 0 && controller.Parameters[static_cast<size_t>(i)].Type == AnimatorParameterType::Float)
        ? FloatValues[static_cast<size_t>(i)] : fallback;
}

int AnimatorRuntime::GetInt(const AnimatorController& controller, const std::string& name, int fallback)
{
    EnsureBound(controller);
    const int i = controller.FindParameter(name);
    return (i >= 0 && controller.Parameters[static_cast<size_t>(i)].Type == AnimatorParameterType::Int)
        ? IntValues[static_cast<size_t>(i)] : fallback;
}

bool AnimatorRuntime::GetBool(const AnimatorController& controller, const std::string& name, bool fallback)
{
    EnsureBound(controller);
    const int i = controller.FindParameter(name);
    if (i < 0)
        return fallback;
    const AnimatorParameterType type = controller.Parameters[static_cast<size_t>(i)].Type;
    if (type == AnimatorParameterType::Bool)
        return BoolValues[static_cast<size_t>(i)] != 0;
    if (type == AnimatorParameterType::Trigger)
        return TriggerValues[static_cast<size_t>(i)] != 0;
    return fallback;
}

bool AnimatorRuntime::GetTrigger(const AnimatorController& controller, const std::string& name)
{
    EnsureBound(controller);
    const int i = controller.FindParameter(name);
    return i >= 0 && controller.Parameters[static_cast<size_t>(i)].Type == AnimatorParameterType::Trigger &&
           TriggerValues[static_cast<size_t>(i)] != 0;
}

const std::string& AnimatorRuntime::GetCurrentStateName(const AnimatorController& controller) const
{
    static const std::string empty;
    if (CurrentState < 0 || CurrentState >= static_cast<int>(controller.States.size()))
        return empty;
    return controller.States[static_cast<size_t>(CurrentState)].Name;
}

float AnimatorRuntime::GetFadeAlpha() const
{
    if (PreviousState < 0 || FadeDuration <= 1e-6f)
        return 1.0f;
    return std::clamp(FadeElapsed / FadeDuration, 0.0f, 1.0f);
}

bool AnimatorRuntime::PlayState(const AnimatorController& controller, const std::string& stateName,
                                float fadeDuration)
{
    EnsureBound(controller);
    const int destination = controller.FindState(stateName);
    if (destination < 0)
        return false;
    const float duration = std::max(fadeDuration, 0.0f);
    if (CurrentState == destination)
    {
        // Restart with a cross-fade from the current play-head if requested.
        if (duration > 1e-6f)
        {
            PreviousState = CurrentState;
            PreviousTime = StateTime;
            FadeDuration = duration;
            FadeElapsed = 0.0f;
        }
        else
        {
            PreviousState = -1;
            FadeDuration = 0.0f;
            FadeElapsed = 0.0f;
        }
        StateTime = 0.0f;
        return true;
    }

    if (CurrentState >= 0 && duration > 1e-6f)
    {
        PreviousState = CurrentState;
        PreviousTime = StateTime;
    }
    else
    {
        PreviousState = -1;
        PreviousTime = 0.0f;
    }
    CurrentState = destination;
    StateTime = 0.0f;
    FadeDuration = PreviousState >= 0 ? duration : 0.0f;
    FadeElapsed = 0.0f;
    return true;
}

void AnimatorRuntime::Update(const AnimatorController& controller, const SkeletonAsset& skeleton,
                             const AnimationLibrary& clips, float delta, bool playing,
                             float speedScale)
{
    EnsureBound(controller);
    RootMotionDeltaPosition = glm::vec3(0.0f);
    RootMotionDeltaRotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    RootMotionActive = false;

    if (controller.States.empty())
    {
        CurrentState = -1;
        Pose.AssignDefaults(skeleton);
        return;
    }
    if (CurrentState < 0 || CurrentState >= static_cast<int>(controller.States.size()))
        ResetToDefault(controller);
    if (!std::isfinite(delta))
        delta = 0.0f;
    delta = std::max(delta, 0.0f);
    if (!std::isfinite(speedScale))
        speedScale = 1.0f;
    const bool advancing = playing && delta > 0.0f;

    // Finish or advance an existing cross-fade in unscaled time.
    if (PreviousState >= 0)
    {
        if (FadeDuration <= 1e-6f)
        {
            PreviousState = -1;
            PreviousTime = 0.0f;
            FadeElapsed = 0.0f;
        }
        else if (advancing)
        {
            FadeElapsed += delta;
            if (FadeElapsed >= FadeDuration)
            {
                PreviousState = -1;
                PreviousTime = 0.0f;
                FadeDuration = 0.0f;
                FadeElapsed = 0.0f;
            }
            else if (PreviousState < static_cast<int>(controller.States.size()))
            {
                const AnimatorState& previous = controller.States[static_cast<size_t>(PreviousState)];
                bool ignoredWrap = false;
                float ignoredStep = 0.0f;
                AdvanceStateTime(previous, StateDuration(previous, clips), delta, speedScale,
                                 PreviousTime, ignoredWrap, ignoredStep);
            }
        }
    }

    const float oldTime = StateTime;
    bool wrapped = false;
    float signedStep = 0.0f;
    if (advancing)
    {
        const AnimatorState& state = controller.States[static_cast<size_t>(CurrentState)];
        AdvanceStateTime(state, StateDuration(state, clips), delta, speedScale,
                         StateTime, wrapped, signedStep);
    }

    bool tookTransition = false;
    if (playing)
        tookTransition = TryTakeTransition(*this, controller, oldTime, wrapped, signedStep);

    // Current state pose.
    EvaluateStatePose(*this, controller, controller.States[static_cast<size_t>(CurrentState)],
                      skeleton, clips, StateTime, Pose);

    // Cross-fade in the outgoing state's pose.
    if (PreviousState >= 0 && FadeDuration > 1e-6f)
    {
        const float previousWeight = 1.0f - GetFadeAlpha();
        if (previousWeight > 1e-5f &&
            PreviousState >= 0 && PreviousState < static_cast<int>(controller.States.size()))
        {
            AnimatorPose previousPose;
            EvaluateStatePose(*this, controller, controller.States[static_cast<size_t>(PreviousState)],
                              skeleton, clips, PreviousTime, previousPose);
            BlendPoses(Pose, previousPose, previousWeight);
        }
    }

    const AnimatorState& current = controller.States[static_cast<size_t>(CurrentState)];
    RootMotionActive = current.RootMotion;
    if (advancing && current.RootMotion && !tookTransition)
    {
        ComputeRootMotion(*this, controller, current, skeleton, clips,
                          oldTime, StateTime, wrapped, signedStep);
    }
}

}
