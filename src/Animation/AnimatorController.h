#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace Binax {

// AnimatorController asset (.bxcontroller)
//
// A controller is a small state machine over AnimationClip names.  Runtime
// values (parameter values, the active state, cross-fade state, ...) live in
// AnimatorRuntime (see Animation/AnimatorRuntime.h), never in the asset.
// Parameters are addressed by name.  Transitions, blend-tree parameters and
// conditions all reference parameters by name so controllers stay readable
// and hand-editable in JSON.

enum class AnimatorParameterType { Float, Int, Bool, Trigger };

struct AnimatorParameter
{
    std::string Name;
    AnimatorParameterType Type = AnimatorParameterType::Float;
    float DefaultFloat = 0.0f;
    int   DefaultInt = 0;
    bool  DefaultBool = false;
};

enum class AnimatorConditionMode { If, IfNot, Greater, Less, Equals, NotEqual };

struct AnimatorCondition
{
    std::string Parameter;
    AnimatorConditionMode Mode = AnimatorConditionMode::If;
    float Threshold = 0.0f;
};

struct AnimatorTransition
{
    std::string Destination;
    // Cross-fade duration in seconds. 0 = instant.
    float Duration = 0.2f;
    // Exit time is normalised state time (0..1). When enabled it must pass
    // in addition to all conditions.
    bool  HasExitTime = false;
    float ExitTime = 0.9f;
    std::vector<AnimatorCondition> Conditions;
};

enum class AnimatorBlendType { Simple1D, Simple2D, Direct };

struct AnimatorBlendChild
{
    std::string Clip;
    // Simple1D: Threshold. Simple2D: X/Y. Direct: unused.
    float Threshold = 0.0f;
    float X = 0.0f;
    float Y = 0.0f;
};

struct AnimatorBlendTree
{
    bool Enabled = false;
    AnimatorBlendType Type = AnimatorBlendType::Simple1D;
    std::string Parameter;   // Simple1D and Direct (int parameter)
    std::string ParameterX;  // Simple2D
    std::string ParameterY;  // Simple2D
    std::vector<AnimatorBlendChild> Children;
};

struct AnimatorState
{
    std::string Name;
    // Used when Blend.Enabled is false.  When a blend tree is enabled its
    // children supply the clips instead.
    std::string Clip;
    float Speed = 1.0f;
    bool  Loop = true;
    // Extract the root-node delta from this state and feed it to the entity
    // Transform.  See AnimatorRuntime for the motion space.
    bool  RootMotion = false;
    AnimatorBlendTree Blend;
    std::vector<AnimatorTransition> Transitions;

    int FindTransition(const std::string& destination) const;
};

struct AnimatorController
{
    std::string Name;
    std::string DefaultState;
    // Skeleton node used as the root-motion source. Empty = skeleton node 0.
    std::string RootMotionNode;
    std::vector<AnimatorParameter> Parameters;
    std::vector<AnimatorState> States;

    // Runtime-only asset revision, assigned by AnimatorControllerLibrary on
    // Add/Load. Not serialised. AnimatorRuntime re-binds when it changes.
    uint64_t Revision = 0;

    int FindState(const std::string& name) const;
    int FindParameter(const std::string& name) const;
    int FindDefaultState() const;
    // Human-readable checks: duplicate/missing names, unresolved transition
    // destinations, unknown condition/blend parameters. Returns false and
    // fills outError on the first problem.
    bool Validate(std::string* outError = nullptr) const;
};

using AnimatorControllerHandle = uint32_t;
constexpr AnimatorControllerHandle kInvalidAnimatorController = 0xFFFFFFFFu;

class AnimatorControllerLibrary
{
public:
    static AnimatorControllerLibrary& Get();

    // Replaces an existing controller with the same name. Assigns a fresh
    // Revision so live animator runtimes re-bind and reset their parameters.
    AnimatorControllerHandle Add(const std::string& name, AnimatorController controller);
    AnimatorControllerHandle Find(const std::string& name) const;
    bool IsValid(AnimatorControllerHandle h) const { return h < m_Controllers.size(); }
    const AnimatorController& Get(AnimatorControllerHandle h) const { return m_Controllers[h]; }
    const std::string& GetName(AnimatorControllerHandle h) const { return m_Controllers[h].Name; }
    uint32_t GetCount() const { return static_cast<uint32_t>(m_Controllers.size()); }
    void Clear();

    bool Save(AnimatorControllerHandle h, const std::string& filepath) const;
    bool Load(const std::string& filepath);
    uint32_t LoadAll(const std::string& directory);

private:
    AnimatorControllerLibrary() = default;
    std::vector<AnimatorController> m_Controllers;
    std::unordered_map<std::string, AnimatorControllerHandle> m_ByName;
    uint64_t m_Revision = 0;
};

}
