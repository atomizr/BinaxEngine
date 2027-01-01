#pragma once

namespace Binax::AssetFiles
{
// Project-relative authoring paths (resolved against the directory containing
// the active .bxproj).  Engine-owned resources remain under resources/ beside
// the editor and are addressed separately.
inline constexpr const char* kLevelFile       = "Assets/Scenes/Main.bxlvl";
inline constexpr const char* kPostProcessFile = "Config/postprocessing.bxcfg";
inline constexpr const char* kMaterialsDir    = "Assets/Materials";
inline constexpr const char* kMaterialExt     = ".bxmat";
inline constexpr const char* kLightingFile    = "Config/lighting.bxcfg";
inline constexpr const char* kLegacyShadowsFile = "Config/shadows.bxcfg";
inline constexpr const char* kSkyboxFile      = "Config/skybox.bxcfg";
inline constexpr const char* kPhysicsLayersFile = "Config/physics_layers.bxcfg";
inline constexpr const char* kDefaultMaterialName = "__Default";
inline constexpr const char* kSkeletonsDir   = "Assets/Models";
inline constexpr const char* kSkeletonExt    = ".bxskel";
inline constexpr const char* kAnimationsDir  = "Assets/Models/Animations";
inline constexpr const char* kAnimationExt   = ".bxanim";
inline constexpr const char* kControllersDir = "Assets/Models/Controllers";
inline constexpr const char* kControllerExt  = ".bxcontroller";
inline constexpr const char* kCinematicsDir  = "Assets/Cinematics";
inline constexpr const char* kCinematicExt   = ".bxcine";
inline constexpr const char* kAudioReverbDir = "Assets/Audio";
inline constexpr const char* kAudioReverbPrefix = "audioreverbzone_";
inline constexpr const char* kAudioReverbExt = ".bxcfg";
inline constexpr const char* kLodsDir        = "Assets/Models/LODs";
inline constexpr const char* kLodExt         = ".bxlod";
inline constexpr const char* kPrefabsDir     = "Assets/Prefabs";
inline constexpr const char* kScriptsDir     = "Assets/Scripts";
inline constexpr const char* kInputMapFile   = "Config/input.bxinput";
inline constexpr const char* kImportedCacheDir = "Cache/Imported";
inline constexpr const char* kReflectionBakesFile = "Cache/Baked/reflection_bakes.bxbake";
}
