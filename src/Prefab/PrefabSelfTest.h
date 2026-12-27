#pragma once

namespace Binax
{

// Headless smoke test used by `BinaxEngine --selftest-prefabs`. It exercises
// authoring, validation, spawning, scene metadata round-tripping and destroy
// without creating a window or an OpenGL context.
bool RunPrefabSelfTest();

}
