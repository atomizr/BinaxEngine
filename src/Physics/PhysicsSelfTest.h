#pragma once

namespace Binax
{

// Headless check used by `BinaxEngine --selftest-physics`. It covers Jolt
// ContactListener delivery, Lua collision/trigger hooks and Lua raycasts
// without creating a window or an OpenGL context.
bool RunPhysicsSelfTest();

}
