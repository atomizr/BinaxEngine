#include "Scripting/ScriptBindings.h"
#include <sol/sol.hpp>
#include "Core/Input.h"
#include "Input/InputActions.h"
#include "Utils/Log.h"
#include "ECS/Components/Transform.h"
#include "ECS/Components/NameComponent.h"
#include "ECS/Components/EntityFlags.h"
#include "ECS/Components/SystemEntityTag.h"
#include "ECS/Components/EditorCameraComponent.h"
#include "ECS/Components/SkyboxComponent.h"
#include "ECS/Components/PostProcessComponent.h"
#include "ECS/Components/RigidbodyComponent.h"
#include "ECS/Components/AudioSourceComponent.h"
#include "ECS/Components/AnimatorComponent.h"
#include "ECS/Components/RagdollComponent.h"
#include "ECS/Components/LightComponent.h"
#include "Physics/PhysicsWorld.h"
#include "Physics/PhysicsLayerSettings.h"
#include "Physics/RagdollSystem.h"
#include "ECS/Components/CameraComponent.h"
#include "ECS/Components/PlayerCameraComponent.h"
#include "Core/GameMode.h"
#include "ECS/Components/ParentComponent.h"
#include "ECS/Components/WorldTransform.h"
#include "ECS/Components/BoxColliderComponent.h"
#include "ECS/Components/SphereColliderComponent.h"
#include "ECS/Components/CapsuleColliderComponent.h"
#include "ECS/Components/CharacterControllerComponent.h"
#include "ECS/Systems/TransformSystem.h"
#include "Prefab/PrefabSystem.h"
#include <glm/gtx/matrix_decompose.hpp>
#include <cstdint>
#include <random>
#include "Audio/AudioEngine.h"
#include "Animation/CameraCinematics.h"
#include "Utils/AssetPaths.h"
#include "Utils/Paths.h"
#include "UI/UISystem.h"
#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtx/quaternion.hpp>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <string>
#include <tuple>

namespace Binax
{
namespace
{
    entt::registry *g_Registry = nullptr;
    float g_Delta = 0.0f;
    float g_Elapsed = 0.0f;
    glm::vec2 g_MousePrev{0.0f};
    glm::vec2 g_MouseDelta{0.0f};
    bool g_HasMousePrev = false;
    int64_t g_FrameCount = 0;

    bool EntityValid(const ScriptEntity &e)
    {
        return e.Registry != nullptr &&
               e.Handle != entt::null &&
               e.Registry->valid(e.Handle);
    }

Transform *GetTransform(const ScriptEntity &e)
{
return EntityValid(e)
? e.Registry->try_get<Transform>(e.Handle)
: nullptr;
}

glm::vec3 SafeNormalize(const glm::vec3 &v)
{
const float len = glm::length(v);
return (len > 1e-8f) ? (v / len) : glm::vec3(0.0f);
}

std::string Vec3ToString(const glm::vec3 &v)
{
char buf[96];
std::snprintf(buf, sizeof(buf), "Vec3(%.4f, %.4f, %.4f)", v.x, v.y, v.z);
return std::string(buf);
}

std::string QuatToString(const glm::quat &q)
{
char buf[128];
std::snprintf(buf, sizeof(buf), "Quat(w=%.4f, x=%.4f, y=%.4f, z=%.4f)",
q.w, q.x, q.y, q.z);
return std::string(buf);
}

bool StartAnimationClip(AnimatorComponent &ac, int index)
{
if (index < 0 || index >= static_cast<int>(ac.ClipNames.size()))
return false;
ac.CurrentClip = index;
ac.Time = 0.0f;
ac.Playing = true;
return true;
}

struct AnimatorControllerAccess
{
AnimatorComponent* Component = nullptr;
const AnimatorController* Controller = nullptr;
};

AnimatorControllerAccess AccessAnimatorController(const ScriptEntity& e)
{
AnimatorControllerAccess access;
if (!EntityValid(e))
return access;
access.Component = e.Registry->try_get<AnimatorComponent>(e.Handle);
if (!access.Component || access.Component->ControllerName.empty())
return access;
auto& lib = AnimatorControllerLibrary::Get();
const AnimatorControllerHandle h = lib.Find(access.Component->ControllerName);
if (lib.IsValid(h))
access.Controller = &lib.Get(h);
return access;
}

std::mt19937 &Rng()
{
    static std::mt19937 rng(0x42494E41u);
    return rng;
}

float Random01()
{
    return std::uniform_real_distribution<float>(0.0f, 1.0f)(Rng());
}

glm::mat4 WorldMatrixOf(const ScriptEntity &e)
{
    if (!EntityValid(e))
        return glm::mat4(1.0f);
    return TransformSystem::GetWorldMatrix(*e.Registry, e.Handle);
}

bool DecomposeMatrix(const glm::mat4 &m,
                     glm::vec3 &pos, glm::quat &rot, glm::vec3 &scale)
{
    glm::vec3 skew;
    glm::vec4 perspective;
    if (!glm::decompose(m, scale, rot, pos, skew, perspective))
        return false;
    const float qlen2 = rot.w * rot.w + rot.x * rot.x + rot.y * rot.y + rot.z * rot.z;
    rot = (qlen2 > 1e-12f) ? glm::normalize(rot) : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    return true;
}

glm::quat ParentWorldRotation(const ScriptEntity &e)
{
    if (!EntityValid(e))
        return glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    const auto *pc = e.Registry->try_get<ParentComponent>(e.Handle);
    if (!pc || pc->Parent == entt::null || !e.Registry->valid(pc->Parent))
        return glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    glm::vec3 p, s;
    glm::quat r;
    if (!DecomposeMatrix(TransformSystem::GetWorldMatrix(*e.Registry, pc->Parent), p, r, s))
        return glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    return r;
}

glm::quat QuatFromDirection(const glm::vec3 &dir)
{
    const float len2 = glm::dot(dir, dir);
    if (len2 < 1e-10f)
        return glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    const glm::vec3 d = dir / std::sqrt(len2);
    const glm::vec3 fwd(0.0f, 0.0f, -1.0f);
    if (glm::dot(d, fwd) < -0.999999f)
        return glm::angleAxis(glm::radians(180.0f), glm::vec3(0.0f, 1.0f, 0.0f));
    return glm::normalize(glm::rotation(fwd, d));
}

glm::vec3 EntityWorldAxis(const ScriptEntity &e, const glm::vec3 &localAxis)
{
    glm::vec3 p, s;
    glm::quat r;
    if (!DecomposeMatrix(WorldMatrixOf(e), p, r, s))
        return localAxis;
    return glm::normalize(r * localAxis);
}




float QuatAngleDegrees(const glm::quat &aIn, const glm::quat &bIn)
{
    const glm::quat a = glm::normalize(aIn);
    glm::quat b = glm::normalize(bIn);
    const float d = a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z;
    if (d < 0.0f)
        b = glm::quat(-b.w, -b.x, -b.y, -b.z);
    const float dw = a.w - b.w, dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    const float sw = a.w + b.w, sx = a.x + b.x, sy = a.y + b.y, sz = a.z + b.z;
    const float num = std::sqrt(dw * dw + dx * dx + dy * dy + dz * dz);
    const float den = std::sqrt(sw * sw + sx * sx + sy * sy + sz * sz);
    if (den <= 1e-12f)
        return 180.0f;
    return glm::degrees(2.0f * std::atan2(num, den));
}





glm::vec3 QuatToEulerDegrees(const glm::quat &qIn)
{
    const glm::quat q = glm::normalize(qIn);
    const float sinYaw = 2.0f * (q.w * q.y - q.x * q.z);
    constexpr float kPoleDeficit = 1e-7f;
    if (1.0f - std::abs(sinYaw) <= kPoleDeficit)
    {
        const float yaw = (sinYaw > 0.0f) ? 90.0f : -90.0f;
        const float pitch = glm::degrees(2.0f * std::atan2(q.x, q.w));
        return glm::vec3(pitch, yaw, 0.0f);
    }
    const float yaw = glm::degrees(std::asin(sinYaw));
    const float pitch = glm::degrees(std::atan2(
        2.0f * (q.y * q.z + q.w * q.x),
        q.w * q.w - q.x * q.x - q.y * q.y + q.z * q.z));
    const float roll = glm::degrees(std::atan2(
        2.0f * (q.x * q.y + q.w * q.z),
        q.w * q.w + q.x * q.x - q.y * q.y - q.z * q.z));
    return glm::vec3(pitch, yaw, roll);
}

entt::entity ActiveCameraEntity()
{
    return g_Registry ? GameMode::FindCameraEntity(*g_Registry) : entt::null;
}

bool CaptureCinematicCameraPose(CameraPose &outPose)
{
    if (!g_Registry)
        return false;

    entt::entity cameraEntity = ActiveCameraEntity();
    if (cameraEntity == entt::null)
    {
        auto view = g_Registry->view<Transform, EditorCameraComponent,
                                     CameraComponent>();
        for (auto entity : view)
        {
            if (const auto *flags = g_Registry->try_get<EntityFlags>(entity))
            {
                if (!flags->Enabled)
                    continue;
            }
            cameraEntity = entity;
            break;
        }
    }
    if (cameraEntity == entt::null || !g_Registry->valid(cameraEntity) ||
        !g_Registry->all_of<Transform, CameraComponent>(cameraEntity))
        return false;

    const Transform &transform = g_Registry->get<Transform>(cameraEntity);
    const CameraComponent &camera = g_Registry->get<CameraComponent>(cameraEntity);
    glm::vec3 position = transform.Position;
    glm::quat rotation = glm::normalize(transform.Rotation);

    const glm::mat4 world =
        TransformSystem::GetWorldMatrix(*g_Registry, cameraEntity);
    glm::vec3 scale(1.0f), translation(0.0f), skew(0.0f);
    glm::vec4 perspective(0.0f);
    glm::quat worldRotation(1.0f, 0.0f, 0.0f, 0.0f);
    if (glm::decompose(world, scale, worldRotation, translation,
                       skew, perspective))
    {
        position = translation;
        const float lengthSquared = glm::dot(worldRotation, worldRotation);
        if (lengthSquared > 1e-12f)
            rotation = glm::normalize(worldRotation);
    }

    const float rotationLengthSquared = glm::dot(rotation, rotation);
    if (rotationLengthSquared > 1e-12f)
        rotation = glm::normalize(rotation);
    else
        rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);

    outPose.Position = position;
    outPose.Rotation = rotation;
    outPose.FOV = camera.FOV;
    outPose.NearPlane = camera.NearPlane;
    outPose.FarPlane = camera.FarPlane;
    return true;
}

bool SaveCinematicDraftFromLua(const std::string &requestedName,
                               std::string &outError)
{
    CameraDirector &director = CameraDirector::Get();
    const CameraTake &draft = director.GetDraftRecording();
    std::string validationError;
    if (!draft.Validate(&validationError))
    {
        outError = validationError;
        return false;
    }

    const std::string stem = SanitizeCameraTakeName(requestedName);
    CameraTake saved = draft;
    saved.Name = stem;
    const std::string path = Paths::Resolve(
        std::string(AssetFiles::kCinematicsDir) + "/" + stem +
        AssetFiles::kCinematicExt);
    return saved.SaveToFile(path, &outError);
}

const char *CameraPlaybackStateName(CameraDirector::PlaybackState state)
{
    switch (state)
    {
    case CameraDirector::PlaybackState::Idle:     return "idle";
    case CameraDirector::PlaybackState::Playing:  return "playing";
    case CameraDirector::PlaybackState::Paused:   return "paused";
    case CameraDirector::PlaybackState::Finished: return "finished";
    }
    return "idle";
}

ScriptEntity SpawnPrefabFromLua(const std::string &path,
                                const glm::vec3 &position,
                                const glm::quat &rotation)
{
    ScriptEntity out;
    out.Registry = g_Registry;
    if (!g_Registry)
    {
        BINAX_LOG_WARN("Lua Prefab.Instantiate: registry not bound");
        return out;
    }
    std::string error;
    out.Handle = PrefabSystem::Instantiate(
        *g_Registry, path, position, rotation, glm::vec3(1.0f), entt::null,
        &error);
    if (out.Handle == entt::null && !error.empty())
        BINAX_LOG_WARN("Lua Prefab.Instantiate('{}'): {}", path, error);
    return out;
}

void RegisterVec3(sol::state &lua)
{
    lua.new_usertype<glm::vec3>("Vec3", sol::call_constructor, sol::factories([]()
                                                                              { return glm::vec3(0.0f); }, [](float s)
                                                                              { return glm::vec3(s); }, [](float x, float y, float z)
                                                                              { return glm::vec3(x, y, z); }),
                                "x", &glm::vec3::x, "y", &glm::vec3::y, "z", &glm::vec3::z, "Length", [](const glm::vec3 &v)
                                { return glm::length(v); }, "Normalize", [](const glm::vec3 &v)
                                { return SafeNormalize(v); }, "Dot", [](const glm::vec3 &a, const glm::vec3 &b)
                                { return glm::dot(a, b); }, "Cross", [](const glm::vec3 &a, const glm::vec3 &b)
                                { return glm::cross(a, b); }, "Lerp", [](const glm::vec3 &a, const glm::vec3 &b, float t)
                                { return glm::mix(a, b, t); }, sol::meta_function::addition, [](const glm::vec3 &a, const glm::vec3 &b)
                                { return a + b; }, sol::meta_function::subtraction, [](const glm::vec3 &a, const glm::vec3 &b)
                                { return a - b; }, sol::meta_function::unary_minus, [](const glm::vec3 &v)
                                { return -v; }, sol::meta_function::multiplication, sol::overload([](const glm::vec3 &a, const glm::vec3 &b)
                                                                                                  { return a * b; }, [](const glm::vec3 &a, float s)
                                                                                                  { return a * s; }, [](float s, const glm::vec3 &a)
                                                                                                  { return s * a; }),
                                sol::meta_function::division, sol::overload([](const glm::vec3 &a, const glm::vec3 &b)
                                                                            { return a / b; }, [](const glm::vec3 &a, float s)
                                                                            { return (std::abs(s) > 1e-8f) ? (a / s) : glm::vec3(0.0f); }),
                                sol::meta_function::equal_to, [](const glm::vec3 &a, const glm::vec3 &b)
                                { return a == b; }, sol::meta_function::to_string, [](const glm::vec3 &v)
                                { return Vec3ToString(v); }, "SqrLength", [](const glm::vec3 &v)
                                { return glm::dot(v, v); }, "Distance", [](const glm::vec3 &a, const glm::vec3 &b)
                                { return glm::length(b - a); }, "SqrDistance", [](const glm::vec3 &a, const glm::vec3 &b)
                                { const glm::vec3 d = b - a; return glm::dot(d, d); }, "Angle", [](const glm::vec3 &a, const glm::vec3 &b)
                                {
const float la = glm::length(a);
const float lb = glm::length(b);
if (la < 1e-6f || lb < 1e-6f)
return 0.0f;
const float c = glm::clamp(glm::dot(a, b) / (la * lb), -1.0f, 1.0f);
return glm::degrees(std::acos(c)); }, "MoveTowards", [](const glm::vec3 &a, const glm::vec3 &b, float maxDelta)
                                {
const glm::vec3 d = b - a;
const float len = glm::length(d);
if (len <= maxDelta || len < 1e-6f)
return b;
return a + (d / len) * maxDelta; }, "Zero", []()
                                { return glm::vec3(0.0f); }, "One", []()
                                { return glm::vec3(1.0f); }, "Up", []()
                                { return glm::vec3(0.0f, 1.0f, 0.0f); }, "Down", []()
                                { return glm::vec3(0.0f, -1.0f, 0.0f); }, "Forward", []()
                                { return glm::vec3(0.0f, 0.0f, -1.0f); }, "Back", []()
                                { return glm::vec3(0.0f, 0.0f, 1.0f); }, "Right", []()
                                { return glm::vec3(1.0f, 0.0f, 0.0f); }, "Left", []()
                                { return glm::vec3(-1.0f, 0.0f, 0.0f); });
}

void RegisterQuat(sol::state &lua)
{
    lua.new_usertype<glm::quat>(
        "Quat",
        sol::call_constructor,
        sol::factories(
            []()
            { return glm::quat(1.0f, 0.0f, 0.0f, 0.0f); },
            [](float w, float x, float y, float z)
            { return glm::normalize(glm::quat(w, x, y, z)); }),
        "x", &glm::quat::x,
        "y", &glm::quat::y,
        "z", &glm::quat::z,
        "w", &glm::quat::w,
        "FromEuler", [](float degX, float degY, float degZ)
        { return glm::quat(glm::radians(glm::vec3(degX, degY, degZ))); },
        "ToEuler", [](const glm::quat &q)
        { return QuatToEulerDegrees(q); },
        "Normalize", [](const glm::quat &q)
        { return glm::normalize(q); },
        "Inverse", [](const glm::quat &q)
        { return glm::inverse(q); }, "Slerp", [](const glm::quat &a, const glm::quat &b, float t)
        { return glm::slerp(a, b, t); }, sol::meta_function::multiplication, sol::overload([](const glm::quat &a, const glm::quat &b)
                                                                                           { return a * b; }, [](const glm::quat &q, const glm::vec3 &v)
                                                                                           { return q * v; }),
        sol::meta_function::equal_to, [](const glm::quat &a, const glm::quat &b)
        { return a.x == b.x && a.y == b.y && a.z == b.z && a.w == b.w; }, sol::meta_function::to_string, [](const glm::quat &q)
        { return QuatToString(q); }, "Identity", []()
        { return glm::quat(1.0f, 0.0f, 0.0f, 0.0f); }, "AngleAxis", [](float degrees, const glm::vec3 &axis)
        {
const float len = glm::length(axis);
if (len < 1e-6f)
return glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
return glm::angleAxis(glm::radians(degrees), axis / len); }, "LookRotation", [](const glm::vec3 &forward)
        { return QuatFromDirection(forward); }, "Angle", [](const glm::quat &a, const glm::quat &b)
        { return QuatAngleDegrees(a, b); },
        "RotateTowards", [](const glm::quat &a, const glm::quat &b, float maxDegrees)
        {
const float angle = QuatAngleDegrees(a, b);
if (angle < 1e-5f || maxDegrees >= angle)
return b;
if (maxDegrees <= 0.0f)
return a;
return glm::normalize(glm::slerp(a, b, maxDegrees / angle)); });
}
void RegisterEntity(sol::state &lua)
{
    lua.new_usertype<ScriptEntity>("Entity", sol::call_constructor, sol::constructors<ScriptEntity()>(), "GetID", [](const ScriptEntity &e) -> uint32_t
                                   { return (e.Handle == entt::null)
                                                ? 0xFFFFFFFFu
                                                : static_cast<uint32_t>(e.Handle); }, "IsValid", [](const ScriptEntity &e)
                                   { return EntityValid(e); },

                                   "GetName", [](const ScriptEntity &e) -> std::string
                                   {
if (!EntityValid(e))
return {};
if (const auto *nc = e.Registry->try_get<NameComponent>(e.Handle))
return nc->Name;
return "Entity " + std::to_string(static_cast<uint32_t>(e.Handle)); }, "SetName", [](ScriptEntity &e, const std::string &name)
                                   {
if (!EntityValid(e))
return;
e.Registry->get_or_emplace<NameComponent>(e.Handle).Name = name; },

                                   "GetEnabled", [](const ScriptEntity &e) -> bool
                                   {
if (!EntityValid(e))
return false;
const auto *flags = e.Registry->try_get<EntityFlags>(e.Handle);
return !flags || flags->Enabled; }, "SetEnabled", [](ScriptEntity &e, bool enabled)
                                   {
if (!EntityValid(e))
return;
e.Registry->get_or_emplace<EntityFlags>(e.Handle).Enabled = enabled; },

                                   "GetLayer", [](const ScriptEntity &e) -> int
                                   {
if (!EntityValid(e))
return 0;
const auto *flags = e.Registry->try_get<EntityFlags>(e.Handle);
return PhysicsLayerSettings::ClampLayer(flags ? flags->Layer : 0); },
                                   "GetLayerName", [](const ScriptEntity &e) -> std::string
                                   {
if (!EntityValid(e))
return {};
const auto *flags = e.Registry->try_get<EntityFlags>(e.Handle);
return PhysicsLayerSettings::Active().GetLayerName(flags ? flags->Layer : 0); },

                                   
                                   
                                   "GetPosition", [](const ScriptEntity &e) -> glm::vec3
                                   {
const Transform *tr = GetTransform(e);
return tr ? tr->Position : glm::vec3(0.0f); }, "SetPosition", [](ScriptEntity &e, const glm::vec3 &p)
                                   {
if (!EntityValid(e))
return;
e.Registry->get_or_emplace<Transform>(e.Handle).Position = p; }, "GetRotation", [](const ScriptEntity &e) -> glm::quat
                                   {
const Transform *tr = GetTransform(e);
return tr ? tr->Rotation : glm::quat(1.0f, 0.0f, 0.0f, 0.0f); }, "SetRotation", [](ScriptEntity &e, const glm::quat &q)
                                   {
if (!EntityValid(e))
return;
e.Registry->get_or_emplace<Transform>(e.Handle).Rotation =
glm::normalize(q); }, "GetScale", [](const ScriptEntity &e) -> glm::vec3
                                   {
const Transform *tr = GetTransform(e);
return tr ? tr->Scale : glm::vec3(1.0f); }, "SetScale", [](ScriptEntity &e, const glm::vec3 &s)
                                   {
if (!EntityValid(e))
return;
e.Registry->get_or_emplace<Transform>(e.Handle).Scale = s; }, "Translate", [](ScriptEntity &e, const glm::vec3 &delta)
                                   {
if (!EntityValid(e))
return;
e.Registry->get_or_emplace<Transform>(e.Handle).Position += delta; }, "Rotate", sol::overload([](ScriptEntity &e, const glm::vec3 &eulerDeg)
                                                                {
if (!EntityValid(e))
return;
auto &tr = e.Registry->get_or_emplace<Transform>(e.Handle);
tr.Rotation = glm::normalize(
glm::quat(glm::radians(eulerDeg)) * tr.Rotation); }, [](ScriptEntity &e, const glm::quat &delta)
                                                                {
if (!EntityValid(e))
return;
auto &tr = e.Registry->get_or_emplace<Transform>(e.Handle);
tr.Rotation = glm::normalize(delta * tr.Rotation); }),

                                   
                                   "FindByName", [](const std::string &name) -> ScriptEntity
                                   {
ScriptEntity out;
out.Registry = g_Registry;
if (!g_Registry)
{
BINAX_LOG_WARN("Lua Entity.FindByName: registry not bound "
"(call ScriptBindings::SetRegistry)");
return out;
}
auto view = g_Registry->view<NameComponent>();
for (auto e : view)
{
if (view.get<NameComponent>(e).Name == name)
{
out.Handle = e;
break;
}
}
return out; },

                                   "Destroy", [](ScriptEntity &e) -> bool
                                   {
if (!EntityValid(e))
return false;
entt::registry &r = *e.Registry;
const entt::entity h = e.Handle;
if (r.any_of<SystemEntityTag>(h) ||
r.any_of<EditorCameraComponent>(h) ||
r.any_of<SkyboxComponent>(h) ||
r.any_of<PostProcessComponent>(h))
{
BINAX_LOG_WARN("Lua Entity:Destroy: entity {} is protected (system)",
static_cast<uint32_t>(h));
return false;
}
r.destroy(h);
e.Handle = entt::null;
return true; },

                                   
                                   "AddImpulse", [](const ScriptEntity &e, const glm::vec3 &impulse) -> bool
                                   {
if (!EntityValid(e))
return false;
return PhysicsWorld::Get().AddImpulse(e.Handle, impulse); }, "SetVelocity", [](const ScriptEntity &e, const glm::vec3 &velocity) -> bool
                                   {
if (!EntityValid(e))
return false;
return PhysicsWorld::Get().SetBodyVelocity(e.Handle, velocity); }, "GetVelocity", [](const ScriptEntity &e) -> glm::vec3
                                   {
glm::vec3 v(0.0f);
if (EntityValid(e))
PhysicsWorld::Get().GetBodyVelocity(e.Handle, v);
return v; }, "IsAwake", [](const ScriptEntity &e) -> bool
                                   { return EntityValid(e) && PhysicsWorld::Get().IsBodyAwake(e.Handle); },

                                   
                                   "PlayAudio", [](const ScriptEntity &e) -> bool
                                   {
if (!EntityValid(e))
return false;
if (!AudioEngine::Get().HasSound(e.Handle))
{
BINAX_LOG_WARN("Lua Entity:PlayAudio: sound for entity {} not loaded yet "
"(AudioSystem creates it during the frame)",
static_cast<uint32_t>(e.Handle));
return false;
}
return AudioEngine::Get().Play(e.Handle); }, "StopAudio", [](const ScriptEntity &e)
                                   {
if (EntityValid(e))
AudioEngine::Get().Stop(e.Handle); }, "IsAudioPlaying", [](const ScriptEntity &e) -> bool
                                   { return EntityValid(e) && AudioEngine::Get().IsPlaying(e.Handle); }, "SetAudioVolume", [](ScriptEntity &e, float volume)
                                   {
if (!EntityValid(e))
return;
const float vol = std::max(volume, 0.0f);


if (auto *ac = e.Registry->try_get<AudioSourceComponent>(e.Handle))
ac->Volume = vol;
AudioEngine::Get().SetVolume(e.Handle, vol); },

                                   
                                   "PlayAnimation", sol::overload([](ScriptEntity &e, int clipIndex) -> bool
                                                                  {
if (!EntityValid(e))
return false;
auto *ac = e.Registry->try_get<AnimatorComponent>(e.Handle);
if (!ac)
{
BINAX_LOG_WARN("Lua Entity:PlayAnimation: entity {} has no Animator",
static_cast<uint32_t>(e.Handle));
return false;
}
if (!StartAnimationClip(*ac, clipIndex))
{
BINAX_LOG_WARN("Lua Entity:PlayAnimation: clip index {} out of range "
"(0..{})", clipIndex,
static_cast<int>(ac->ClipNames.size()) - 1);
return false;
}
return true; }, [](ScriptEntity &e, const std::string &clipName) -> bool
                                                                  {
if (!EntityValid(e))
return false;
auto *ac = e.Registry->try_get<AnimatorComponent>(e.Handle);
if (!ac)
{
BINAX_LOG_WARN("Lua Entity:PlayAnimation: entity {} has no Animator",
static_cast<uint32_t>(e.Handle));
return false;
}
for (int i = 0; i < static_cast<int>(ac->ClipNames.size()); ++i)
{
if (ac->ClipNames[static_cast<size_t>(i)] == clipName)
return StartAnimationClip(*ac, i);
}
BINAX_LOG_WARN("Lua Entity:PlayAnimation: clip '{}' not found on entity {}",
clipName, static_cast<uint32_t>(e.Handle));
return false; }),
                                   "SetAnimationSpeed", [](ScriptEntity &e, float speed)
                                   {
if (!EntityValid(e))
return;
auto *ac = e.Registry->try_get<AnimatorComponent>(e.Handle);
if (!ac)
{
BINAX_LOG_WARN("Lua Entity:SetAnimationSpeed: entity {} has no Animator",
static_cast<uint32_t>(e.Handle));
return;
}
if (std::isfinite(speed))
ac->Speed = speed; }, "ActivateRagdoll", [](ScriptEntity &e, bool active)
                                   {
if (!EntityValid(e))
return;
auto *rc = e.Registry->try_get<RagdollComponent>(e.Handle);
if (!rc)
{
BINAX_LOG_WARN("Lua Entity:ActivateRagdoll: entity {} has no Ragdoll",
static_cast<uint32_t>(e.Handle));
return;
}
rc->Active = active; }, "ApplyRagdollImpulse", [](const ScriptEntity &e, const std::string &boneName, const glm::vec3 &impulse) -> bool
                                   {
if (!EntityValid(e))
return false;
return RagdollSystem::ApplyImpulseToBone(e.Handle, boneName, impulse); },

                                   
                                   "SetLightColor", [](ScriptEntity &e, const glm::vec3 &color)
                                   {
if (!EntityValid(e))
return;
auto *lc = e.Registry->try_get<LightComponent>(e.Handle);
if (!lc)
{
BINAX_LOG_WARN("Lua Entity:SetLightColor: entity {} has no Light",
static_cast<uint32_t>(e.Handle));
return;
}
lc->Color = glm::max(color, glm::vec3(0.0f)); }, "SetLightIntensity", [](ScriptEntity &e, float intensity)
                                   {
if (!EntityValid(e))
return;
auto *lc = e.Registry->try_get<LightComponent>(e.Handle);
if (!lc)
{
BINAX_LOG_WARN("Lua Entity:SetLightIntensity: entity {} has no Light",
static_cast<uint32_t>(e.Handle));
return;
}
lc->Intensity = std::max(intensity, 0.0f); },

                                   "GetWorldPosition", [](const ScriptEntity &e) -> glm::vec3
                                   { return glm::vec3(WorldMatrixOf(e)[3]); }, "SetWorldPosition", [](ScriptEntity &e, const glm::vec3 &worldPos)
                                   {
if (!EntityValid(e))
return;
glm::mat4 parentWorld(1.0f);
if (const auto *pc = e.Registry->try_get<ParentComponent>(e.Handle))
{
if (pc->Parent != entt::null && e.Registry->valid(pc->Parent))
parentWorld = TransformSystem::GetWorldMatrix(*e.Registry, pc->Parent);
}
e.Registry->get_or_emplace<Transform>(e.Handle).Position =
glm::vec3(glm::inverse(parentWorld) * glm::vec4(worldPos, 1.0f)); }, "GetWorldRotation", [](const ScriptEntity &e) -> glm::quat
                                   {
glm::vec3 p, s;
glm::quat r;
if (!DecomposeMatrix(WorldMatrixOf(e), p, r, s))
return glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
return r; }, "GetWorldScale", [](const ScriptEntity &e) -> glm::vec3
                                   {
glm::vec3 p, s;
glm::quat r;
if (!DecomposeMatrix(WorldMatrixOf(e), p, r, s))
return glm::vec3(1.0f);
return s; }, "GetForward", [](const ScriptEntity &e) -> glm::vec3
                                   { return EntityWorldAxis(e, glm::vec3(0.0f, 0.0f, -1.0f)); }, "GetRight", [](const ScriptEntity &e) -> glm::vec3
                                   { return EntityWorldAxis(e, glm::vec3(1.0f, 0.0f, 0.0f)); }, "GetUp", [](const ScriptEntity &e) -> glm::vec3
                                   { return EntityWorldAxis(e, glm::vec3(0.0f, 1.0f, 0.0f)); }, "LookAt", [](ScriptEntity &e, const glm::vec3 &worldTarget)
                                   {
if (!EntityValid(e))
return;
const glm::vec3 self = glm::vec3(WorldMatrixOf(e)[3]);
const glm::quat worldRot = QuatFromDirection(worldTarget - self);
const glm::quat parentRot = ParentWorldRotation(e);
e.Registry->get_or_emplace<Transform>(e.Handle).Rotation =
glm::normalize(glm::conjugate(parentRot) * worldRot); },

                                   "GetParent", [](const ScriptEntity &e) -> ScriptEntity
                                   {
ScriptEntity out;
out.Registry = e.Registry;
if (!EntityValid(e))
return out;
if (const auto *pc = e.Registry->try_get<ParentComponent>(e.Handle))
{
if (pc->Parent != entt::null && e.Registry->valid(pc->Parent))
out.Handle = pc->Parent;
}
return out; }, "SetParent", [](ScriptEntity &e, const ScriptEntity &parent) -> bool
                                   {
if (!EntityValid(e))
return false;
entt::registry &r = *e.Registry;
entt::entity newParent = entt::null;
if (parent.Handle != entt::null)
{
if (!EntityValid(parent) || parent.Registry != e.Registry)
return false;
newParent = parent.Handle;
if (newParent == e.Handle || !r.any_of<Transform>(newParent))
return false;
entt::entity cur = newParent;
int guard = 0;
while (cur != entt::null && r.valid(cur) && guard++ < 64)
{
if (cur == e.Handle)
return false;
const auto *pc = r.try_get<ParentComponent>(cur);
if (!pc)
break;
cur = pc->Parent;
}
}
const glm::mat4 worldBefore = TransformSystem::GetWorldMatrix(r, e.Handle);
if (newParent == entt::null)
{
if (r.any_of<ParentComponent>(e.Handle))
r.remove<ParentComponent>(e.Handle);
}
else
{
r.get_or_emplace<ParentComponent>(e.Handle).Parent = newParent;
}
const glm::mat4 parentWorld = (newParent == entt::null)
? glm::mat4(1.0f)
: TransformSystem::GetWorldMatrix(r, newParent);
glm::vec3 p, s;
glm::quat q;
if (!DecomposeMatrix(glm::inverse(parentWorld) * worldBefore, p, q, s))
return false;
auto &tr = r.get_or_emplace<Transform>(e.Handle);
tr.Position = p;
tr.Rotation = q;
tr.Scale    = s;
return true; }, "GetChildren", [](const ScriptEntity &e, sol::this_state ts) -> sol::table
                                   {
sol::state_view view(ts);
sol::table out = view.create_table();
if (!EntityValid(e))
return out;
int index = 1;
auto pv = e.Registry->view<ParentComponent>();
for (auto child : pv)
{
if (pv.get<ParentComponent>(child).Parent == e.Handle)
out[index++] = ScriptEntity{child, e.Registry};
}
return out; }, "GetChildCount", [](const ScriptEntity &e) -> int
                                   {
if (!EntityValid(e))
return 0;
int count = 0;
auto pv = e.Registry->view<ParentComponent>();
for (auto child : pv)
{
if (pv.get<ParentComponent>(child).Parent == e.Handle)
++count;
}
return count; },

                                   "HasRigidbody", [](const ScriptEntity &e) -> bool
                                   { return EntityValid(e) && e.Registry->any_of<RigidbodyComponent>(e.Handle); }, "HasAnimator", [](const ScriptEntity &e) -> bool
                                   { return EntityValid(e) && e.Registry->any_of<AnimatorComponent>(e.Handle); }, "HasLight", [](const ScriptEntity &e) -> bool
                                   { return EntityValid(e) && e.Registry->any_of<LightComponent>(e.Handle); }, "HasAudio", [](const ScriptEntity &e) -> bool
                                   { return EntityValid(e) && e.Registry->any_of<AudioSourceComponent>(e.Handle); }, "HasCollider", [](const ScriptEntity &e) -> bool
                                   { return EntityValid(e) &&
                                            (e.Registry->any_of<BoxColliderComponent>(e.Handle) ||
                                             e.Registry->any_of<SphereColliderComponent>(e.Handle) ||
                                             e.Registry->any_of<CapsuleColliderComponent>(e.Handle)); },

                                   "Create", [](const std::string &name) -> ScriptEntity
                                   {
ScriptEntity out;
out.Registry = g_Registry;
if (!g_Registry)
{
BINAX_LOG_WARN("Lua Entity.Create: registry not bound");
return out;
}
const entt::entity e = g_Registry->create();
g_Registry->emplace<Transform>(e);
g_Registry->emplace<EntityFlags>(e);
g_Registry->emplace<NameComponent>(e,
name.empty() ? ("Entity " + std::to_string(static_cast<uint32_t>(e))) : name);
out.Handle = e;
return out; }, "FindAllByName", [](const std::string &name, sol::this_state ts) -> sol::table
                                   {
sol::state_view view(ts);
sol::table out = view.create_table();
if (!g_Registry)
return out;
int index = 1;
auto nv = g_Registry->view<NameComponent>();
for (auto e : nv)
{
if (nv.get<NameComponent>(e).Name == name)
out[index++] = ScriptEntity{e, g_Registry};
}
return out; },

                                   "AddForce", [](const ScriptEntity &e, const glm::vec3 &force) -> bool
                                   { return EntityValid(e) && PhysicsWorld::Get().AddForce(e.Handle, force); }, "AddTorque", [](const ScriptEntity &e, const glm::vec3 &torque) -> bool
                                   { return EntityValid(e) && PhysicsWorld::Get().AddTorque(e.Handle, torque); }, "GetAngularVelocity", [](const ScriptEntity &e) -> glm::vec3
                                   {
glm::vec3 v(0.0f);
if (EntityValid(e))
PhysicsWorld::Get().GetAngularVelocity(e.Handle, v);
return v; }, "SetAngularVelocity", [](const ScriptEntity &e, const glm::vec3 &v) -> bool
                                   { return EntityValid(e) && PhysicsWorld::Get().SetAngularVelocity(e.Handle, v); },

                                   "IsAnimationPlaying", [](const ScriptEntity &e) -> bool
                                   {
if (!EntityValid(e))
return false;
const auto *ac = e.Registry->try_get<AnimatorComponent>(e.Handle);
return ac && ac->Playing; }, "GetAnimationTime", [](const ScriptEntity &e) -> float
                                   {
if (!EntityValid(e))
return 0.0f;
const auto *ac = e.Registry->try_get<AnimatorComponent>(e.Handle);
return ac ? ac->Time : 0.0f; }, "SetAnimationTime", [](ScriptEntity &e, float time)
                                   {
if (!EntityValid(e))
return;
auto *ac = e.Registry->try_get<AnimatorComponent>(e.Handle);
if (ac && std::isfinite(time))
ac->Time = std::max(time, 0.0f); }, "SetAnimationLooping", [](ScriptEntity &e, bool looping)
                                   {
if (!EntityValid(e))
return;
auto *ac = e.Registry->try_get<AnimatorComponent>(e.Handle);
if (ac)
ac->Looping = looping; }, "GetClipCount", [](const ScriptEntity &e) -> int
                                   {
if (!EntityValid(e))
return 0;
const auto *ac = e.Registry->try_get<AnimatorComponent>(e.Handle);
return ac ? static_cast<int>(ac->ClipNames.size()) : 0; }, "GetClipName", [](const ScriptEntity &e, int index) -> std::string
                                   {
if (!EntityValid(e))
return {};
const auto *ac = e.Registry->try_get<AnimatorComponent>(e.Handle);
if (!ac || index < 0 || index >= static_cast<int>(ac->ClipNames.size()))
return {};
return ac->ClipNames[static_cast<size_t>(index)]; },

                                   "SetAnimatorController", [](ScriptEntity &e, const std::string &name) -> bool
                                   {
if (!EntityValid(e))
return false;
auto *ac = e.Registry->try_get<AnimatorComponent>(e.Handle);
if (!ac)
return false;
if (name.empty())
{
ac->ControllerName.clear();
ac->Runtime = AnimatorRuntime{};
return true;
}
if (!AnimatorControllerLibrary::Get().IsValid(AnimatorControllerLibrary::Get().Find(name)))
{
BINAX_LOG_WARN("Lua Entity:SetAnimatorController: controller '{}' not found", name);
return false;
}
ac->ControllerName = name;
ac->Runtime = AnimatorRuntime{};
return true; }, "GetAnimatorController", [](const ScriptEntity &e) -> std::string
                                   {
if (!EntityValid(e))
return {};
const auto *ac = e.Registry->try_get<AnimatorComponent>(e.Handle);
return ac ? ac->ControllerName : std::string{}; }, "SetAnimatorFloat", [](ScriptEntity &e, const std::string &name, float value) -> bool
                                   {
auto access = AccessAnimatorController(e);
return access.Controller && access.Component->Runtime.SetFloat(*access.Controller, name, value); },
                                   "SetAnimatorInt", [](ScriptEntity &e, const std::string &name, int value) -> bool
                                   {
auto access = AccessAnimatorController(e);
return access.Controller && access.Component->Runtime.SetInt(*access.Controller, name, value); },
                                   "SetAnimatorBool", [](ScriptEntity &e, const std::string &name, bool value) -> bool
                                   {
auto access = AccessAnimatorController(e);
return access.Controller && access.Component->Runtime.SetBool(*access.Controller, name, value); },
                                   "SetAnimatorTrigger", [](ScriptEntity &e, const std::string &name) -> bool
                                   {
auto access = AccessAnimatorController(e);
return access.Controller && access.Component->Runtime.SetTrigger(*access.Controller, name); },
                                   "ResetAnimatorTrigger", [](ScriptEntity &e, const std::string &name) -> bool
                                   {
auto access = AccessAnimatorController(e);
return access.Controller && access.Component->Runtime.ResetTrigger(*access.Controller, name); },
                                   "GetAnimatorFloat", [](ScriptEntity &e, const std::string &name) -> float
                                   {
auto access = AccessAnimatorController(e);
return access.Controller ? access.Component->Runtime.GetFloat(*access.Controller, name) : 0.0f; },
                                   "GetAnimatorInt", [](ScriptEntity &e, const std::string &name) -> int
                                   {
auto access = AccessAnimatorController(e);
return access.Controller ? access.Component->Runtime.GetInt(*access.Controller, name) : 0; },
                                   "GetAnimatorBool", [](ScriptEntity &e, const std::string &name) -> bool
                                   {
auto access = AccessAnimatorController(e);
return access.Controller && access.Component->Runtime.GetBool(*access.Controller, name); },
                                   "GetAnimatorTrigger", [](ScriptEntity &e, const std::string &name) -> bool
                                   {
auto access = AccessAnimatorController(e);
return access.Controller && access.Component->Runtime.GetTrigger(*access.Controller, name); },
                                   "PlayAnimatorState", sol::overload([](ScriptEntity &e, const std::string &name) -> bool
                                   {
auto access = AccessAnimatorController(e);
return access.Controller && access.Component->Runtime.PlayState(*access.Controller, name); },
                                   [](ScriptEntity &e, const std::string &name, float fade) -> bool
                                   {
auto access = AccessAnimatorController(e);
return access.Controller && access.Component->Runtime.PlayState(*access.Controller, name, fade); }),
                                   "GetAnimatorState", [](ScriptEntity &e) -> std::string
                                   {
auto access = AccessAnimatorController(e);
if (!access.Controller)
return {};
access.Component->Runtime.EnsureBound(*access.Controller);
return access.Component->Runtime.GetCurrentStateName(*access.Controller); },
                                   "GetAnimatorStateTime", [](ScriptEntity &e) -> float
                                   {
auto access = AccessAnimatorController(e);
if (!access.Controller)
return 0.0f;
access.Component->Runtime.EnsureBound(*access.Controller);
return access.Component->Runtime.StateTime; }, "IsAnimatorInTransition", [](ScriptEntity &e) -> bool
                                   {
const auto access = AccessAnimatorController(e);
return access.Controller && access.Component->Runtime.IsInTransition(); },
                                   "GetAnimatorRootMotion", [](ScriptEntity &e) -> glm::vec3
                                   {
const auto access = AccessAnimatorController(e);
return access.Controller ? access.Component->Runtime.RootMotionDeltaPosition : glm::vec3(0.0f); },

                                   "SetAudioPitch", [](ScriptEntity &e, float pitch)
                                   {
if (!EntityValid(e))
return;
const float p = std::clamp(pitch, 0.05f, 8.0f);
if (auto *ac = e.Registry->try_get<AudioSourceComponent>(e.Handle))
ac->Pitch = p;
AudioEngine::Get().SetPitch(e.Handle, p); }, "SetAudioLoop", [](ScriptEntity &e, bool loop)
                                   {
if (!EntityValid(e))
return;
if (auto *ac = e.Registry->try_get<AudioSourceComponent>(e.Handle))
ac->Loop = loop;
AudioEngine::Get().SetLoop(e.Handle, loop); }, "GetAudioTime", [](const ScriptEntity &e) -> float
                                   { return EntityValid(e) ? AudioEngine::Get().GetCursorSeconds(e.Handle) : 0.0f; },

                                   "GetLightColor", [](const ScriptEntity &e) -> glm::vec3
                                   {
if (!EntityValid(e))
return glm::vec3(1.0f);
const auto *lc = e.Registry->try_get<LightComponent>(e.Handle);
return lc ? lc->Color : glm::vec3(1.0f); }, "GetLightIntensity", [](const ScriptEntity &e) -> float
                                   {
if (!EntityValid(e))
return 0.0f;
const auto *lc = e.Registry->try_get<LightComponent>(e.Handle);
return lc ? lc->Intensity : 0.0f; }, "SetLightRange", [](ScriptEntity &e, float range)
                                   {
if (!EntityValid(e))
return;
auto *lc = e.Registry->try_get<LightComponent>(e.Handle);
if (lc)
lc->Range = std::max(range, 0.01f); }, "HasCharacter", [](const ScriptEntity &e) -> bool
                                   { return EntityValid(e) && e.Registry->any_of<CharacterControllerComponent>(e.Handle); }, "Move", sol::overload([](ScriptEntity &e, const glm::vec3 &worldDir)
                                                                                                                                                   {
if (!EntityValid(e))
return;
auto *cc = e.Registry->try_get<CharacterControllerComponent>(e.Handle);
if (!cc)
return;
cc->UseBuiltInInput = false;
cc->WishDir = worldDir;
cc->WishSpeed = cc->MoveSpeed; }, [](ScriptEntity &e, const glm::vec3 &worldDir, float speed)
                                                                                                                                                   {
if (!EntityValid(e))
return;
auto *cc = e.Registry->try_get<CharacterControllerComponent>(e.Handle);
if (!cc)
return;
cc->UseBuiltInInput = false;
cc->WishDir = worldDir;
cc->WishSpeed = std::max(speed, 0.0f); }),
                                   "MoveLocal", [](ScriptEntity &e, float x, float z)
                                   {
if (!EntityValid(e))
return;
auto *cc = e.Registry->try_get<CharacterControllerComponent>(e.Handle);
if (!cc)
return;
const glm::quat rot = e.Registry->get_or_emplace<Transform>(e.Handle).Rotation;
glm::vec3 fwd = rot * glm::vec3(0.0f, 0.0f, -1.0f);
glm::vec3 right = rot * glm::vec3(1.0f, 0.0f, 0.0f);
fwd.y = 0.0f;
right.y = 0.0f;
const float fl = glm::length(fwd);
const float rl = glm::length(right);
fwd = (fl > 1e-5f) ? (fwd / fl) : glm::vec3(0.0f, 0.0f, -1.0f);
right = (rl > 1e-5f) ? (right / rl) : glm::vec3(1.0f, 0.0f, 0.0f);
cc->UseBuiltInInput = false;
cc->WishDir = right * x + fwd * z;
cc->WishSpeed = (std::abs(x) + std::abs(z) > 1e-4f) ? cc->MoveSpeed : 0.0f; }, "StopMoving", [](ScriptEntity &e)
                                   {
if (!EntityValid(e))
return;
auto *cc = e.Registry->try_get<CharacterControllerComponent>(e.Handle);
if (!cc)
return;
cc->UseBuiltInInput = false;
cc->WishDir = glm::vec3(0.0f);
cc->WishSpeed = 0.0f; }, "Jump", [](ScriptEntity &e)
                                   {
if (!EntityValid(e))
return;
auto *cc = e.Registry->try_get<CharacterControllerComponent>(e.Handle);
if (cc)
cc->JumpQueued = true; }, "IsGrounded", [](const ScriptEntity &e) -> bool
                                   {
if (!EntityValid(e))
return false;
const auto *cc = e.Registry->try_get<CharacterControllerComponent>(e.Handle);
return cc && cc->Grounded; }, "GetGroundNormal", [](const ScriptEntity &e) -> glm::vec3
                                   {
if (!EntityValid(e))
return glm::vec3(0.0f, 1.0f, 0.0f);
const auto *cc = e.Registry->try_get<CharacterControllerComponent>(e.Handle);
return cc ? cc->GroundNormal : glm::vec3(0.0f, 1.0f, 0.0f); }, "GetGroundEntity", [](const ScriptEntity &e) -> ScriptEntity
                                   {
ScriptEntity out;
out.Registry = e.Registry;
if (!EntityValid(e))
return out;
const auto *cc = e.Registry->try_get<CharacterControllerComponent>(e.Handle);
if (cc && cc->GroundEntity != entt::null && e.Registry->valid(cc->GroundEntity))
out.Handle = cc->GroundEntity;
return out; }, "GetCharacterVelocity", [](const ScriptEntity &e) -> glm::vec3
                                   {
if (!EntityValid(e))
return glm::vec3(0.0f);
const auto *cc = e.Registry->try_get<CharacterControllerComponent>(e.Handle);
return cc ? cc->Velocity : glm::vec3(0.0f); }, "SetCharacterSpeed", [](ScriptEntity &e, float speed)
                                   {
if (!EntityValid(e))
return;
auto *cc = e.Registry->try_get<CharacterControllerComponent>(e.Handle);
if (cc)
cc->MoveSpeed = std::max(speed, 0.0f); }, "SetCharacterSprint", [](ScriptEntity &e, bool sprint)
                                   {
if (!EntityValid(e))
return;
auto *cc = e.Registry->try_get<CharacterControllerComponent>(e.Handle);
if (cc)
cc->Sprint = sprint; }, "SetCharacterEnabled", [](ScriptEntity &e, bool enabled)
                                   {
if (!EntityValid(e))
return;
auto *cc = e.Registry->try_get<CharacterControllerComponent>(e.Handle);
if (cc)
cc->Enabled = enabled; }, "GetCharacterHeight", [](const ScriptEntity &e) -> float
                                   {
if (!EntityValid(e))
return 0.0f;
const auto *cc = e.Registry->try_get<CharacterControllerComponent>(e.Handle);
return cc ? 2.0f * (cc->HalfHeight + cc->Radius) : 0.0f; }, "SetCharacterHeight", [](ScriptEntity &e, float totalHeight)
                                   {
if (!EntityValid(e))
return;
auto *cc = e.Registry->try_get<CharacterControllerComponent>(e.Handle);
if (!cc)
return;
const float radius = std::max(cc->Radius, 0.02f);
const float newHalf = std::max(totalHeight * 0.5f - radius, 0.0f);
const float oldFeet = cc->HalfHeight + radius;
const float newFeet = newHalf + radius;
cc->HalfHeight = newHalf;
auto &tr = e.Registry->get_or_emplace<Transform>(e.Handle);
tr.Position.y += oldFeet - newFeet;
if (auto *cap = e.Registry->try_get<CapsuleColliderComponent>(e.Handle))
cap->HalfHeight = newHalf; }, "TeleportCharacter", [](ScriptEntity &e, const glm::vec3 &worldPos)
                                   {
if (!EntityValid(e))
return;
auto *cc = e.Registry->try_get<CharacterControllerComponent>(e.Handle);
if (!cc)
return;
cc->TeleportQueued = true;
cc->TeleportTarget = worldPos; });
}

void RegisterGlobals(sol::state &lua)
{
lua["Input"] = lua.create_table_with(
"IsKeyPressed",
[](int key) { return Input::IsKeyPressed(key); },
"IsKeyJustPressed",
[](int key) { return Input::IsKeyJustPressed(key); },
"IsKeyJustReleased",
[](int key) { return Input::IsKeyJustReleased(key); },
"IsMouseButtonPressed",
[](int button) { return Input::IsMouseButtonPressed(button); },
"IsMouseButtonJustPressed",
[](int button) { return Input::IsMouseButtonJustPressed(button); },
"IsMouseButtonJustReleased",
[](int button) { return Input::IsMouseButtonJustReleased(button); },
"GetMousePosition", []()
{
const glm::vec2 p = Input::GetMousePosition();
return std::make_tuple(p.x, p.y);
},
"GetScrollOffset", []()
{
const glm::vec2 s = Input::GetScrollOffset();
return std::make_tuple(s.x, s.y);
},
"IsActionPressed", [](const std::string &action)
{
return InputActions::Get().IsPressed(action);
},
"IsActionJustPressed", [](const std::string &action)
{
return InputActions::Get().IsJustPressed(action);
},
"IsActionJustReleased", [](const std::string &action)
{
return InputActions::Get().IsJustReleased(action);
},
"GetActionAxis", [](const std::string &action)
{
return InputActions::Get().GetAxis(action);
},
"GetActionValue", [](const std::string &action)
{
return InputActions::Get().GetValue(action);
},
"HasAction", [](const std::string &action)
{
return InputActions::Get().HasAction(action);
},
"GetActiveInputMap", []()
{
return InputActions::Get().GetSourcePath();
});

lua["Time"] = lua.create_table_with(
"GetDelta",   []() { return g_Delta; },
"GetElapsed", []() { return g_Elapsed; });

lua["Log"] = lua.create_table_with(
"Info",  [](const std::string &msg) { BINAX_LOG_INFO("Lua: {}", msg); },
"Warn",  [](const std::string &msg) { BINAX_LOG_WARN("Lua: {}", msg); },
"Error", [](const std::string &msg) { BINAX_LOG_ERROR("Lua: {}", msg); });

lua["Key"] = lua.create_table_with(
"W", GLFW_KEY_W,
"A", GLFW_KEY_A,
"S", GLFW_KEY_S,
"D", GLFW_KEY_D,
"Q", GLFW_KEY_Q,
"E", GLFW_KEY_E,
"Space",        GLFW_KEY_SPACE,
"LeftShift",    GLFW_KEY_LEFT_SHIFT,
"LeftControl",  GLFW_KEY_LEFT_CONTROL,
"Escape",       GLFW_KEY_ESCAPE,
"Enter",        GLFW_KEY_ENTER,
"Tab",          GLFW_KEY_TAB,
"Up",           GLFW_KEY_UP,
"Down",         GLFW_KEY_DOWN,
"Left",         GLFW_KEY_LEFT,
"Right",        GLFW_KEY_RIGHT,
"F5",           GLFW_KEY_F5);

lua["Mouse"] = lua.create_table_with(
    "Left", GLFW_MOUSE_BUTTON_LEFT,
    "Right", GLFW_MOUSE_BUTTON_RIGHT,
    "Middle", GLFW_MOUSE_BUTTON_MIDDLE);

lua["Math"] = lua.create_table_with(
    "Clamp", [](float v, float mn, float mx)
    { return glm::clamp(v, mn, mx); },
    "Lerp", [](float a, float b, float t)
    { return a + (b - a) * t; },
    "InverseLerp", [](float a, float b, float v)
    { return (std::abs(b - a) > 1e-8f) ? ((v - a) / (b - a)) : 0.0f; },
    "Sign", [](float v)
    { return (v > 0.0f) ? 1.0f : ((v < 0.0f) ? -1.0f : 0.0f); },
    "Abs", [](float v)
    { return std::abs(v); },
    "Min", [](float a, float b)
    { return std::min(a, b); },
    "Max", [](float a, float b)
    { return std::max(a, b); },
    "Floor", [](float v)
    { return std::floor(v); },
    "Ceil", [](float v)
    { return std::ceil(v); },
    "Round", [](float v)
    { return std::floor(v + 0.5f); },
    "Sqrt", [](float v)
    { return (v > 0.0f) ? std::sqrt(v) : 0.0f; },
    "Pow", [](float a, float b)
    { return std::pow(a, b); },
    "Deg2Rad", [](float d)
    { return glm::radians(d); },
    "Rad2Deg", [](float r)
    { return glm::degrees(r); },
    "Approximately", [](float a, float b)
    { return std::abs(a - b) <= 1e-5f; },
    "Random", []()
    { return Random01(); },
    "RandomRange", [](float mn, float mx)
    { return mn + (mx - mn) * Random01(); },
    "RandomInt", [](int mn, int mx)
    {
if (mx < mn)
std::swap(mn, mx);
return std::uniform_int_distribution<int>(mn, mx)(Rng()); });

lua["Physics"] = lua.create_table_with(
    "IsSimulating", []()
    { return PhysicsWorld::Get().IsSimulating(); },
    "GetBodyCount", []()
    { return PhysicsWorld::Get().GetBodyCount(); },
    "Raycast", [](const glm::vec3 &origin, const glm::vec3 &direction,
                  sol::optional<float> maxDistance,
                  sol::optional<ScriptEntity> ignoreEntity,
                  sol::optional<bool> ignoreTriggers,
                  sol::optional<uint32_t> layerMask,
                  sol::this_state ts) -> sol::table
    {
sol::state_view view(ts);
sol::table out = view.create_table();
const float dist = maxDistance.value_or(1000.0f);
PhysicsRayHit hit;
entt::entity ignore = entt::null;
if (ignoreEntity && EntityValid(*ignoreEntity))
ignore = ignoreEntity->Handle;
const bool ok = PhysicsWorld::Get().Raycast(
 origin, direction, dist, hit, ignore, ignoreTriggers.value_or(false),
 layerMask.value_or(0xFFFFFFFFu));
out["hit"]      = ok;
out["point"]    = hit.Point;
out["normal"]   = hit.Normal;
out["distance"] = hit.Distance;
out["trigger"]  = hit.IsTrigger;
out["entity"]   = ScriptEntity{hit.Entity, g_Registry};
return out; },
    "GetLayerMask", [](sol::variadic_args args) -> uint32_t
    {
const PhysicsLayerSettings &settings = PhysicsLayerSettings::Active();
uint32_t mask = 0u;
std::function<void(const sol::object &)> add = [&](const sol::object &obj)
{
    if (!obj.valid())
        return;
    if (obj.is<std::string>())
    {
        const std::string name = obj.as<std::string>();
        int index = settings.FindLayerByName(name);
        if (index < 0)
        {
            // Also accept a numeric index passed as a string.
            try { index = std::stoi(name); } catch (...) { index = -1; }
        }
        if (PhysicsLayerSettings::IsValidLayer(index))
            mask |= (1u << index);
        else
            BINAX_LOG_WARN("Physics.GetLayerMask: unknown layer '{}'", name);
    }
    else if (obj.is<double>())
    {
        const double value = obj.as<double>();
        const int index = static_cast<int>(value);
        if (value == static_cast<double>(index) &&
            PhysicsLayerSettings::IsValidLayer(index))
            mask |= (1u << index);
    }
    else if (obj.is<sol::table>())
    {
        const sol::table table = obj.as<sol::table>();
        for (int i = 1;; ++i)
        {
            const sol::object value = table[i];
            if (value.get_type() == sol::type::nil)
                break;
            add(value);
        }
    }
};
for (const sol::object &arg : args)
    add(arg);
return mask; });

{
    sol::table input = lua["Input"];
    input["GetMouseDelta"] = []()
    { return std::make_tuple(g_MouseDelta.x, g_MouseDelta.y); };
}
{
    sol::table time = lua["Time"];
    time["GetFrameCount"] = []()
    { return g_FrameCount; };
}
{
    sol::table key = lua["Key"];
    key["B"] = GLFW_KEY_B;
    key["C"] = GLFW_KEY_C;
    key["F"] = GLFW_KEY_F;
    key["G"] = GLFW_KEY_G;
    key["H"] = GLFW_KEY_H;
    key["I"] = GLFW_KEY_I;
    key["J"] = GLFW_KEY_J;
    key["K"] = GLFW_KEY_K;
    key["L"] = GLFW_KEY_L;
    key["M"] = GLFW_KEY_M;
    key["N"] = GLFW_KEY_N;
    key["O"] = GLFW_KEY_O;
    key["P"] = GLFW_KEY_P;
    key["R"] = GLFW_KEY_R;
    key["T"] = GLFW_KEY_T;
    key["U"] = GLFW_KEY_U;
    key["V"] = GLFW_KEY_V;
    key["X"] = GLFW_KEY_X;
    key["Y"] = GLFW_KEY_Y;
    key["Z"] = GLFW_KEY_Z;
    key["Num0"] = GLFW_KEY_0;
    key["Num1"] = GLFW_KEY_1;
    key["Num2"] = GLFW_KEY_2;
    key["Num3"] = GLFW_KEY_3;
    key["Num4"] = GLFW_KEY_4;
    key["Num5"] = GLFW_KEY_5;
    key["Num6"] = GLFW_KEY_6;
    key["Num7"] = GLFW_KEY_7;
    key["Num8"] = GLFW_KEY_8;
    key["Num9"] = GLFW_KEY_9;
    key["F1"] = GLFW_KEY_F1;
    key["F2"] = GLFW_KEY_F2;
    key["F3"] = GLFW_KEY_F3;
    key["F4"] = GLFW_KEY_F4;
    key["F6"] = GLFW_KEY_F6;
    key["F7"] = GLFW_KEY_F7;
    key["F8"] = GLFW_KEY_F8;
    key["F9"] = GLFW_KEY_F9;
    key["F10"] = GLFW_KEY_F10;
    key["F11"] = GLFW_KEY_F11;
    key["F12"] = GLFW_KEY_F12;
    key["LeftAlt"] = GLFW_KEY_LEFT_ALT;
    key["RightShift"] = GLFW_KEY_RIGHT_SHIFT;
    key["RightControl"] = GLFW_KEY_RIGHT_CONTROL;
    key["Delete"] = GLFW_KEY_DELETE;
    key["Backspace"] = GLFW_KEY_BACKSPACE;
    key["Insert"] = GLFW_KEY_INSERT;
    key["Home"] = GLFW_KEY_HOME;
    key["End"] = GLFW_KEY_END;
    key["PageUp"] = GLFW_KEY_PAGE_UP;
    key["PageDown"] = GLFW_KEY_PAGE_DOWN;
}
{
    sol::table input = lua["Input"];
    input["SetCursorMode"] = [](int mode)
    { Input::SetCursorMode(mode); };
    input["GetCursorMode"] = []()
    { return Input::GetCursorMode(); };
}
lua["Cursor"] = lua.create_table_with(
    "Normal", GLFW_CURSOR_NORMAL,
    "Hidden", GLFW_CURSOR_HIDDEN,
    "Disabled", GLFW_CURSOR_DISABLED);
lua["Game"] = lua.create_table_with(
    "IsActive", []()
    { return GameMode::IsActive(); },
    "HasCamera", []()
    { return g_Registry && GameMode::HasCamera(*g_Registry); },
    "SetActive", [](bool active)
    {
if (active && (!g_Registry || !GameMode::HasCamera(*g_Registry)))
{
BINAX_LOG_WARN("Lua Game.SetActive: no Player Camera entity in the scene");
return;
}
GameMode::SetActive(active); });
lua["Prefab"] = lua.create_table_with(
    "Instantiate", sol::overload(
        [](const std::string &path)
        {
            return SpawnPrefabFromLua(path, glm::vec3(0.0f),
                                      glm::quat(1.0f, 0.0f, 0.0f, 0.0f));
        },
        [](const std::string &path, const glm::vec3 &position)
        {
            return SpawnPrefabFromLua(path, position,
                                      glm::quat(1.0f, 0.0f, 0.0f, 0.0f));
        },
        [](const std::string &path, const glm::vec3 &position,
           const glm::quat &rotation)
        {
            return SpawnPrefabFromLua(path, position, rotation);
        }),
    "Destroy", [](ScriptEntity &e) -> bool
    {
        if (!EntityValid(e))
            return false;
        entt::registry &registry = *e.Registry;
        const entt::entity entity = e.Handle;
        const bool removed = PrefabSystem::Destroy(registry, entity);
        if (removed)
            e.Handle = entt::null;
        return removed;
    });
lua["Camera"] = lua.create_table_with(
    "GetEntity", []() -> ScriptEntity
    {
ScriptEntity out;
out.Registry = g_Registry;
out.Handle   = ActiveCameraEntity();
return out; },
    "GetFOV", []() -> float
    {
const entt::entity e = ActiveCameraEntity();
if (e == entt::null) return 60.0f;
return g_Registry->get<CameraComponent>(e).FOV; },
    "SetFOV", [](float fov)
    {
const entt::entity e = ActiveCameraEntity();
if (e == entt::null) return;
g_Registry->get<CameraComponent>(e).FOV = glm::clamp(fov, 1.0f, 179.0f); },
    "GetNearFar", []()
    {
const entt::entity e = ActiveCameraEntity();
if (e == entt::null) return std::make_tuple(0.1f, 100.0f);
const auto& cc = g_Registry->get<CameraComponent>(e);
return std::make_tuple(cc.NearPlane, cc.FarPlane); },
    "SetNearFar", [](float nearPlane, float farPlane)
    {
const entt::entity e = ActiveCameraEntity();
if (e == entt::null) return;
auto& cc = g_Registry->get<CameraComponent>(e);
cc.NearPlane = std::max(nearPlane, 0.001f);
cc.FarPlane  = std::max(farPlane, cc.NearPlane + 0.1f); },
    "GetPosition", []() -> glm::vec3
    {
const entt::entity e = ActiveCameraEntity();
if (e == entt::null) return glm::vec3(0.0f);
return g_Registry->get<Transform>(e).Position; },
    "SetPosition", [](const glm::vec3 &p)
    {
const entt::entity e = ActiveCameraEntity();
if (e == entt::null) return;
g_Registry->get<Transform>(e).Position = p; },
    "GetRotation", []() -> glm::quat
    {
const entt::entity e = ActiveCameraEntity();
if (e == entt::null) return glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
return g_Registry->get<Transform>(e).Rotation; },
    "SetRotation", [](const glm::quat &q)
    {
const entt::entity e = ActiveCameraEntity();
if (e == entt::null) return;
g_Registry->get<Transform>(e).Rotation = glm::normalize(q);
auto& pc = g_Registry->get<PlayerCameraComponent>(e);
pc.Initialized = false; },
    "GetForward", []() -> glm::vec3
    {
const entt::entity e = ActiveCameraEntity();
if (e == entt::null) return glm::vec3(0.0f, 0.0f, -1.0f);
return glm::normalize(g_Registry->get<Transform>(e).Rotation *
glm::vec3(0.0f, 0.0f, -1.0f)); },
    "GetRight", []() -> glm::vec3
    {
const entt::entity e = ActiveCameraEntity();
if (e == entt::null) return glm::vec3(1.0f, 0.0f, 0.0f);
return glm::normalize(g_Registry->get<Transform>(e).Rotation *
glm::vec3(1.0f, 0.0f, 0.0f)); },
    "GetUp", []() -> glm::vec3
    {
const entt::entity e = ActiveCameraEntity();
if (e == entt::null) return glm::vec3(0.0f, 1.0f, 0.0f);
return glm::normalize(g_Registry->get<Transform>(e).Rotation *
glm::vec3(0.0f, 1.0f, 0.0f)); },
    "GetSensitivity", []() -> float
    {
const entt::entity e = ActiveCameraEntity();
if (e == entt::null) return 0.1f;
return g_Registry->get<PlayerCameraComponent>(e).MouseSensitivity; },
    "SetSensitivity", [](float sens)
    {
const entt::entity e = ActiveCameraEntity();
if (e == entt::null) return;
g_Registry->get<PlayerCameraComponent>(e).MouseSensitivity =
glm::clamp(sens, 0.001f, 5.0f); },
    "GetFreeFly", []() -> bool
    {
const entt::entity e = ActiveCameraEntity();
if (e == entt::null) return false;
return g_Registry->get<PlayerCameraComponent>(e).FreeFly; },
    "SetFreeFly", [](bool enabled)
    {
const entt::entity e = ActiveCameraEntity();
if (e == entt::null) return;
g_Registry->get<PlayerCameraComponent>(e).FreeFly = enabled; },
    "GetMoveSpeed", []() -> float
    {
const entt::entity e = ActiveCameraEntity();
if (e == entt::null) return 0.0f;
return g_Registry->get<PlayerCameraComponent>(e).MoveSpeed; },
    "SetMoveSpeed", [](float speed)
    {
const entt::entity e = ActiveCameraEntity();
if (e == entt::null) return;
g_Registry->get<PlayerCameraComponent>(e).MoveSpeed = std::max(speed, 0.0f); },
    "SetSprintMultiplier", [](float mul)
    {
const entt::entity e = ActiveCameraEntity();
if (e == entt::null) return;
g_Registry->get<PlayerCameraComponent>(e).SprintMultiplier =
glm::clamp(mul, 1.0f, 10.0f); });
    sol::table cinematics = lua.create_table();
    cinematics["Play"] = [](const std::string &name,
                            sol::optional<bool> loop,
                            sol::optional<bool> restart) -> bool
    {
        std::string error;
        const bool ok = CameraDirector::Get().PlayFile(
            name, loop.value_or(false), restart.value_or(false), &error);
        if (!ok && !error.empty())
            BINAX_LOG_WARN("Lua Cinematics.Play('{}'): {}", name, error);
        return ok;
    };
    cinematics["Stop"] = []()
    { CameraDirector::Get().Stop(); };
    cinematics["Pause"] = []()
    { CameraDirector::Get().Pause(); };
    cinematics["Resume"] = []()
    { CameraDirector::Get().Resume(); };
    cinematics["Seek"] = [](float seconds)
    { CameraDirector::Get().Seek(seconds); };
    cinematics["SetSpeed"] = [](float speed)
    { CameraDirector::Get().SetSpeed(speed); };
    cinematics["GetSpeed"] = []() -> float
    { return CameraDirector::Get().GetSpeed(); };
    cinematics["SetLooping"] = [](bool loop)
    { CameraDirector::Get().SetLooping(loop); };
    cinematics["IsLooping"] = []() -> bool
    { return CameraDirector::Get().IsLooping(); };
    cinematics["IsPlaying"] = []() -> bool
    { return CameraDirector::Get().IsPlaying(); };
    cinematics["IsPaused"] = []() -> bool
    { return CameraDirector::Get().IsPaused(); };
    cinematics["IsFinished"] = []() -> bool
    { return CameraDirector::Get().IsFinished(); };
    cinematics["IsDriving"] = []() -> bool
    { return CameraDirector::Get().IsDriving(); };
    cinematics["IsRecording"] = []() -> bool
    { return CameraDirector::Get().IsRecording(); };
    cinematics["GetState"] = []() -> std::string
    { return CameraPlaybackStateName(CameraDirector::Get().GetState()); };
    cinematics["GetTime"] = []() -> float
    { return CameraDirector::Get().GetTime(); };
    cinematics["GetDuration"] = []() -> float
    { return CameraDirector::Get().GetDuration(); };
    cinematics["GetRecordingTime"] = []() -> float
    { return CameraDirector::Get().GetRecordingTime(); };
    cinematics["GetTakeName"] = []() -> std::string
    { return CameraDirector::Get().GetTakeName(); };
    cinematics["GetSourcePath"] = []() -> std::string
    { return CameraDirector::Get().GetSourcePath(); };
    cinematics["GetKeyCount"] = []() -> uint32_t
    {
        return static_cast<uint32_t>(
            CameraDirector::Get().GetCurrentTake().Keyframes.size());
    };
    cinematics["GetRecordingKeyCount"] = []() -> uint32_t
    { return CameraDirector::Get().GetRecordingKeyCount(); };
    cinematics["GetPose"] = [](sol::this_state ts) -> sol::table
    {
        sol::state_view view(ts);
        sol::table pose = view.create_table();
        const CameraPose &current = CameraDirector::Get().GetCurrentPose();
        pose["position"] = current.Position;
        pose["rotation"] = current.Rotation;
        pose["fov"] = current.FOV;
        pose["near"] = current.NearPlane;
        pose["far"] = current.FarPlane;
        return pose;
    };
    cinematics["Exists"] = [](const std::string &name) -> bool
    {
        std::string resolved;
        return CameraDirector::ResolveTakePath(name, resolved, nullptr);
    };
    cinematics["List"] = [](sol::this_state ts) -> sol::table
    {
        sol::state_view view(ts);
        sol::table names = view.create_table();
        const std::filesystem::path directory =
            Paths::FromUtf8(Paths::Resolve(AssetFiles::kCinematicsDir));
        uint32_t index = 0;
        for (const std::string &file : CameraDirector::ListTakeFiles())
        {
            const std::filesystem::path relative =
                Paths::FromUtf8(file).lexically_relative(directory);
            std::string label = Paths::ToUtf8(relative);
            std::replace(label.begin(), label.end(), '\\', '/');
            if (label.empty() || label.rfind("..", 0) == 0)
                label = file;
            names[++index] = label;
        }
        return names;
    };
    cinematics["StartRecording"] = []() -> bool
    {
        CameraDirector &director = CameraDirector::Get();
        if (director.IsRecording())
            return true;
        CameraPose pose;
        if (!CaptureCinematicCameraPose(pose))
        {
            BINAX_LOG_WARN("Lua Cinematics.StartRecording: no active camera");
            return false;
        }
        director.StartRecording(pose);
        return true;
    };
    cinematics["StopRecording"] = []() -> bool
    {
        CameraDirector &director = CameraDirector::Get();
        if (!director.IsRecording())
            return false;
        CameraPose pose;
        if (!CaptureCinematicCameraPose(pose))
        {
            BINAX_LOG_WARN("Lua Cinematics.StopRecording: no active camera");
            return false;
        }
        const bool ok = director.StopRecording(pose);
        if (!ok)
            BINAX_LOG_WARN(
                "Lua Cinematics.StopRecording: the recording is too short");
        return ok;
    };
    cinematics["CancelRecording"] = []()
    { CameraDirector::Get().CancelRecording(); };
    cinematics["SaveRecording"] = [](const std::string &name) -> bool
    {
        std::string error;
        const bool ok = SaveCinematicDraftFromLua(name, error);
        if (!ok && !error.empty())
            BINAX_LOG_WARN("Lua Cinematics.SaveRecording('{}'): {}",
                           name, error);
        return ok;
    };
    cinematics["Reset"] = []()
    { CameraDirector::Get().Reset(); };
    lua["Cinematics"] = cinematics;
}
}

namespace
{
UI::UIDocument* UIDocumentFor(const UI::UIElementHandle& handle)
{
    UI::UIDocument* doc = UI::UISystem::Get().FindDocument(handle.DocumentPath);
    if (!doc || handle.Entity == entt::null || !doc->Registry.valid(handle.Entity))
        return nullptr;
    return doc;
}

template <typename... Args>
void InvokeUICallback(const sol::protected_function& function,
                      const char* where, Args&&... args)
{
    if (!function.valid())
        return;
    sol::protected_function_result result =
        function(std::forward<Args>(args)...);
    if (!result.valid())
    {
        sol::error error = result;
        BINAX_LOG_ERROR("Lua callback {} failed: {}", where, error.what());
    }
}

void RegisterLuaUI(sol::state& lua)
{
    lua.new_usertype<UI::UIElementHandle>(
        "UIElement",
        sol::no_constructor,
        "__tostring", [](const UI::UIElementHandle& handle) -> std::string
        {
            const UI::UIDocument* doc = UI::UISystem::Get().FindDocument(handle.DocumentPath);
            if (!doc)
                return "UIElement(invalid)";
            return "UIElement(" + UI::UISystem::Get().ElementPath(*doc, handle.Entity) + ")";
        },
        "SetVisible", [](const UI::UIElementHandle& handle, bool visible)
        {
            if (UI::UIDocument* doc = UIDocumentFor(handle))
                UI::UISystem::Get().SetVisible(*doc, handle.Entity, visible);
        },
        "IsVisible", [](const UI::UIElementHandle& handle) -> bool
        {
            UI::UIDocument* doc = UIDocumentFor(handle);
            return doc && UI::UISystem::Get().IsVisible(*doc, handle.Entity);
        },
        "SetAlpha", [](const UI::UIElementHandle& handle, float alpha)
        {
            if (UI::UIDocument* doc = UIDocumentFor(handle))
                UI::UISystem::Get().SetAlpha(*doc, handle.Entity, alpha);
        },
        "SetText", [](const UI::UIElementHandle& handle, const std::string& text)
        {
            if (UI::UIDocument* doc = UIDocumentFor(handle))
                UI::UISystem::Get().SetText(*doc, handle.Entity, text);
        },
        "GetText", [](const UI::UIElementHandle& handle) -> std::string
        {
            UI::UIDocument* doc = UIDocumentFor(handle);
            return doc ? UI::UISystem::Get().GetText(*doc, handle.Entity) : std::string();
        },
        "SetValue", [](const UI::UIElementHandle& handle, float value)
        {
            if (UI::UIDocument* doc = UIDocumentFor(handle))
                UI::UISystem::Get().SetValue(*doc, handle.Entity, value);
        },
        "GetValue", [](const UI::UIElementHandle& handle) -> float
        {
            UI::UIDocument* doc = UIDocumentFor(handle);
            return doc ? UI::UISystem::Get().GetValue(*doc, handle.Entity) : 0.0f;
        },
        "SetSelectedIndex", [](const UI::UIElementHandle& handle, int index)
        {
            if (UI::UIDocument* doc = UIDocumentFor(handle))
                UI::UISystem::Get().SetSelectedIndex(*doc, handle.Entity, index);
        },
        "GetSelectedIndex", [](const UI::UIElementHandle& handle) -> int
        {
            UI::UIDocument* doc = UIDocumentFor(handle);
            return doc ? UI::UISystem::Get().GetSelectedIndex(*doc, handle.Entity) : -1;
        },
        "SetImage", [](const UI::UIElementHandle& handle, const std::string& assetPath)
        {
            if (UI::UIDocument* doc = UIDocumentFor(handle))
                UI::UISystem::Get().SetImage(*doc, handle.Entity, assetPath);
        },
        "SetPosition", [](const UI::UIElementHandle& handle, float x, float y)
        {
            if (UI::UIDocument* doc = UIDocumentFor(handle))
                UI::UISystem::Get().SetPosition(*doc, handle.Entity, glm::vec2(x, y));
        },
        "SetSize", [](const UI::UIElementHandle& handle, float width, float height)
        {
            if (UI::UIDocument* doc = UIDocumentFor(handle))
                UI::UISystem::Get().SetSize(*doc, handle.Entity, glm::vec2(width, height));
        },
        "PlayAnimation", [](const UI::UIElementHandle& handle,
                            const std::string& presetOrName,
                            sol::optional<float> duration)
        {
            if (UI::UIDocument* doc = UIDocumentFor(handle))
                UI::UISystem::Get().PlayAnimationByName(
                    *doc, handle.Entity, presetOrName, duration.value_or(-1.0f));
        },
        "OnClick", [](const UI::UIElementHandle& handle, sol::protected_function function)
        {
            UI::UIDocument* doc = UIDocumentFor(handle);
            if (!doc)
                return;
            if (auto* button = doc->Registry.try_get<UI::UIButtonComponent>(handle.Entity))
            {
                if (!function.valid())
                    button->OnClick = {};
                else
                    button->OnClick = [function]() mutable
                    {
                        InvokeUICallback(function, "UIElement.OnClick");
                    };
            }
        },
        "OnValueChanged", [](const UI::UIElementHandle& handle,
                             sol::protected_function function)
        {
            UI::UIDocument* doc = UIDocumentFor(handle);
            if (!doc)
                return;
            if (auto* slider = doc->Registry.try_get<UI::UISliderComponent>(handle.Entity))
            {
                if (!function.valid())
                    slider->OnValueChanged = {};
                else
                    slider->OnValueChanged = [function](float value) mutable
                    {
                        InvokeUICallback(function, "UIElement.OnValueChanged", value);
                    };
            }
        },
        "OnSelectionChanged", [](const UI::UIElementHandle& handle,
                                 sol::protected_function function)
        {
            UI::UIDocument* doc = UIDocumentFor(handle);
            if (!doc)
                return;
            if (auto* dropdown = doc->Registry.try_get<UI::UIDropdownComponent>(handle.Entity))
            {
                if (!function.valid())
                    dropdown->OnSelectionChanged = {};
                else
                    dropdown->OnSelectionChanged =
                        [function](int index, const std::string& text) mutable
                    {
                        InvokeUICallback(function, "UIElement.OnSelectionChanged", index, text);
                    };
            }
        });

    sol::table ui = lua.create_table();
    ui["Load"] = [](const std::string& path) -> bool
    {
        UI::UISystem& system = UI::UISystem::Get();
        UI::UIDocument* doc = system.LoadDocument(path, false);
        if (!doc)
            return false;
        doc->Active = true;
        doc->LayoutDirty = true;
        return true;
    };
    ui["Unload"] = [](const std::string& path) -> bool
    {
        UI::UISystem& system = UI::UISystem::Get();
        if (!system.FindDocument(path))
            return false;
        system.UnloadDocument(path);
        return true;
    };
    ui["Find"] = [](const std::string& nameOrPath, sol::this_state state) -> sol::object
    {
        UI::UIElementHandle handle = UI::UISystem::Get().Find(nameOrPath);
        if (!handle.Valid())
            return sol::make_object(state, sol::nil);
        return sol::make_object(state, handle);
    };
    ui["IsLoaded"] = [](const std::string& path) -> bool
    {
        return UI::UISystem::Get().FindDocument(path) != nullptr;
    };
    ui["Screens"] = [](sol::this_state state) -> sol::table
    {
        sol::state_view view(state);
        sol::table result = view.create_table();
        int index = 1;
        for (const std::string& path : UI::UISystem::Get().ActiveDocumentPaths())
            result[index++] = path;
        return result;
    };
    lua["UI"] = ui;
}
} // namespace

void ScriptBindings::SetRegistry(entt::registry *registry)
{
g_Registry = registry;
}

void ScriptBindings::SetFrameTime(float delta, float elapsed)
{
    g_Delta = delta;
    g_Elapsed = elapsed;
    ++g_FrameCount;
    const glm::vec2 now = Input::GetMousePosition();
    g_MouseDelta = g_HasMousePrev ? (now - g_MousePrev) : glm::vec2(0.0f);
    g_MousePrev = now;
    g_HasMousePrev = true;
}

void ScriptBindings::Register(sol::state &lua)
{
RegisterVec3(lua);
    RegisterQuat(lua);
    RegisterEntity(lua);
    RegisterGlobals(lua);
    RegisterLuaUI(lua);
    BINAX_LOG_INFO("ScriptBindings: engine API registered "
                   "(Vec3, Quat, Entity, Input, Time, Log, Key, Mouse, UI)");
}
}
