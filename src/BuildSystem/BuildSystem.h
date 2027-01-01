#pragma once

#include "BuildSystem/PackArchive.h"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>

namespace Binax
{
struct BuildSettings
{
    std::string TargetName;
    std::string OutputDirectory = "Build/Windows";
    std::string StartupScene = "Assets/Scenes/Main.bxlvl";
    std::string WindowTitle;
    uint32_t WindowWidth = 1280;
    uint32_t WindowHeight = 720;
    bool Fullscreen = false;
    bool VSync = true;
    bool Resizable = true;
    int CompressionLevel = 6;
    bool IncludeImportCache = false;
    bool RunAfterBuild = true;

    // Windows player-template metadata (applied to the copied
    // <TargetName>.exe, never to BinaxRuntime.dll).
    std::string IconPath;
    std::string ProductName;
    std::string FileDescription;
    std::string CompanyName;
    std::string LegalCopyright;
    std::string InternalName;
    std::string OriginalFilename;
    std::string FileVersion = "1.0.0.0";
    std::string ProductVersion = "1.0.0.0";
};

struct BuildResult
{
    bool Success = false;
    std::string Error;
    std::filesystem::path OutputDirectory;
    std::filesystem::path ExecutablePath;
    std::filesystem::path PackPath;
    size_t PackedFiles = 0;
    uint64_t OriginalBytes = 0;
    uint64_t PackedBytes = 0;
    uint64_t ArchiveBytes = 0;
    double DurationSeconds = 0.0;
    size_t CompiledScripts = 0;
    size_t ExcludedFiles = 0;
};

struct BuildProgress
{
    bool Running = false;
    float Fraction = 0.0f;
    std::string Stage;
};

// Standalone build pipeline and its project-local settings.
//
// A build produces a whitelist-only player folder containing the renamed thin
// launcher template (<target>.exe), BinaxRuntime.dll, its whitelisted runtime
// DLLs (Jolt.dll) and <target>.bxpack.  Shaders, engine resources and compiled
// Lua bytecode live inside the archive; no editor DLL, Assimp, loose shaders/
// or loose resources/ is published.  The copied launcher receives the icon and
// VERSIONINFO; BinaxRuntime.dll is never modified.
class BuildSystem
{
public:
    static BuildSystem& Get();
    ~BuildSystem();

    static std::filesystem::path GetSettingsPath(
        const std::filesystem::path& projectRoot);
    static BuildSettings DefaultSettings(const std::filesystem::path& projectRoot);
    static bool LoadSettings(const std::filesystem::path& projectRoot,
                             BuildSettings& out, std::string& error,
                             bool createIfMissing = true);
    static bool SaveSettings(const std::filesystem::path& projectRoot,
                             const BuildSettings& settings, std::string& error);
    static bool ValidateSettings(const std::filesystem::path& projectRoot,
                                 const BuildSettings& settings, std::string& error);
    static std::filesystem::path GetTargetDirectory(
        const std::filesystem::path& projectRoot, const BuildSettings& settings);
    static std::filesystem::path FindProjectFile(
        const std::filesystem::path& projectRoot);

    // Blocking build used by the editor worker, CLI and tests.
    static bool BuildGame(const std::filesystem::path& projectRoot,
                          const BuildSettings& settings, BuildResult& result,
                          const Pack::ProgressCallback& progress = {},
                          const std::atomic_bool* cancel = nullptr);
    static bool BuildProject(const std::filesystem::path& projectFile,
                             BuildResult& result,
                             const Pack::ProgressCallback& progress = {});
    static bool LaunchBuilt(const std::filesystem::path& projectRoot,
                            const BuildSettings& settings, std::string& error);
    static bool RevealBuilt(const std::filesystem::path& projectRoot,
                            const BuildSettings& settings, std::string& error);

    // Asynchronous entry points used by the Build Settings window.
    void StartBuild(const std::filesystem::path& projectRoot,
                    const BuildSettings& settings);
    bool IsBuilding() const { return m_Running.load(); }
    BuildProgress GetProgress() const;
    bool TakeCompletedResult(BuildResult& out);

private:
    BuildSystem() = default;
    void JoinWorker();

    std::atomic_bool m_Running{false};
    std::atomic_bool m_Finished{false};
    mutable std::mutex m_Mutex;
    std::thread m_Worker;
    BuildProgress m_Progress;
    BuildResult m_Result;
};

// Headless regression test for the archive, settings and pack validation.
bool RunBuildSystemSelfTest();
} // namespace Binax
