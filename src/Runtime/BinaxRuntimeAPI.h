#pragma once

// Stable, C-compatible boundary between the game launcher (.exe) and the
// engine implementation (BinaxRuntime.dll / libBinaxRuntime.so).
//
// Only POD values and UTF-8 C strings cross this boundary.  Do not add STL
// types, exceptions or allocator-owned buffers to this header: the launcher is
// deliberately built without the engine, ImGui, Assimp or the C++ runtime of
// the runtime library.

#if defined(_WIN32) && defined(BINAX_RUNTIME_EXPORTS)
#  define BINAX_API __declspec(dllexport)
#elif defined(_WIN32) && defined(BINAX_RUNTIME_IMPORTS)
#  define BINAX_API __declspec(dllimport)
#elif defined(__GNUC__) && defined(BINAX_RUNTIME_EXPORTS)
#  define BINAX_API __attribute__((visibility("default")))
#else
#  define BINAX_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

// Caller owns every pointer.  The pointers only have to stay valid for the
// duration of BinaxRunPlayer.
typedef struct BinaxPlayerLaunchArgs
{
    // Absolute path to the .bxpack, UTF-8.  If null the runtime looks for
    // <executable-stem>.bxpack and then for a single .bxpack beside the exe.
    const char* packPathUtf8;
    // Absolute path to the launched <GameName>.exe, UTF-8.  Optional; when
    // null the runtime uses its own module path.
    const char* executablePathUtf8;
    // Reserved for future ABI additions.  Must be zero.
    int reserved;
} BinaxPlayerLaunchArgs;

// Runs the game until the player window is closed.  Returns 0 on success.
// This is the only symbol exported by BinaxRuntime.
BINAX_API int BinaxRunPlayer(const BinaxPlayerLaunchArgs* args);

#ifdef __cplusplus
}
#endif
