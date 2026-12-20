#pragma once
#include <entt/entt.hpp>
#include <string>

namespace Binax {

class ScriptSystem
{
public:
static void Update(entt::registry& registry, float delta);

static bool RefreshProperties(entt::registry& registry, entt::entity entity);

static int ReloadAll(entt::registry& registry);

static void Reset(entt::registry& registry);

static void Shutdown();

static bool IsRunning(entt::entity entity);
static std::string GetLastError(entt::entity entity);

static void SetAutoReload(bool enabled);
static bool IsAutoReloadEnabled();

static double GetLastUpdateMs();
static uint32_t GetRunningCount();
static uint32_t GetFailedCount();
static double GetUpdateMs(entt::entity entity);
};
}