#pragma once
#include <entt/entt.hpp>

namespace sol { class state; }

namespace Binax {




struct ScriptEntity
{
entt::entity    Handle   = entt::null;
entt::registry* Registry = nullptr;
};

class ScriptBindings
{
public:


static void Register(sol::state& lua);


static void SetRegistry(entt::registry* registry);


static void SetFrameTime(float delta, float elapsed);
};

}