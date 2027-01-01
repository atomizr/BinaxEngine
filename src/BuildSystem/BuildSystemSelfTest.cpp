#include "BuildSystem/BuildSystem.h"

#include "Project/ProjectMigration.h"
#include "Utils/Log.h"
#include "Utils/Paths.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <random>
#include <set>
#include <system_error>

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#  include <winver.h>
#endif

namespace Binax
{
namespace
{
namespace fs = std::filesystem;

bool Check(bool condition, const std::string& message)
{
    if (!condition)
        BINAX_LOG_ERROR("Build self-test: {}", message);
    return condition;
}

bool WriteTestFile(const fs::path& path, const std::string& content)
{
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(content.data(), static_cast<std::streamsize>(content.size()));
    return static_cast<bool>(file);
}

std::vector<uint8_t> ReadBytes(const fs::path& path)
{
    std::ifstream file(path, std::ios::binary);
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(file),
                                std::istreambuf_iterator<char>());
}

#ifdef _WIN32
std::wstring Utf8ToWide(const std::string& text);

bool CheckVersionInfo(const fs::path& executable, const BuildSettings& settings)
{
    DWORD handle = 0;
    const DWORD size = GetFileVersionInfoSizeW(executable.c_str(), &handle);
    if (!Check(size > 0, "VERSIONINFO is missing from the final player exe"))
        return false;
    std::vector<uint8_t> data(size);
    if (!Check(GetFileVersionInfoW(executable.c_str(), 0, size, data.data()) != FALSE,
               "GetFileVersionInfoW failed"))
        return false;
    VS_FIXEDFILEINFO* fixed = nullptr;
    UINT length = 0;
    if (!Check(VerQueryValueW(data.data(), L"\\",
                              reinterpret_cast<void**>(&fixed), &length) != FALSE &&
                   fixed && length >= sizeof(VS_FIXEDFILEINFO),
               "VERSIONINFO root block is missing"))
        return false;
    std::array<uint16_t, 4> expectedFile{}, expectedProduct{};
    // The test settings use these fixed four-component versions.
    expectedFile = {2, 3, 4, 5};
    expectedProduct = {6, 7, 8, 9};
    const std::array<uint16_t, 4> actualFile{
        static_cast<uint16_t>(HIWORD(fixed->dwFileVersionMS)),
        static_cast<uint16_t>(LOWORD(fixed->dwFileVersionMS)),
        static_cast<uint16_t>(HIWORD(fixed->dwFileVersionLS)),
        static_cast<uint16_t>(LOWORD(fixed->dwFileVersionLS))};
    const std::array<uint16_t, 4> actualProduct{
        static_cast<uint16_t>(HIWORD(fixed->dwProductVersionMS)),
        static_cast<uint16_t>(LOWORD(fixed->dwProductVersionMS)),
        static_cast<uint16_t>(HIWORD(fixed->dwProductVersionLS)),
        static_cast<uint16_t>(LOWORD(fixed->dwProductVersionLS))};
    if (!Check(actualFile == expectedFile && actualProduct == expectedProduct,
               "VS_FIXEDFILEINFO versions do not match the build settings"))
        return false;

    const wchar_t* productQuery = L"\\StringFileInfo\\040904b0\\ProductName";
    wchar_t* productValue = nullptr;
    UINT productLength = 0;
    if (!Check(VerQueryValueW(data.data(), productQuery,
                              reinterpret_cast<void**>(&productValue),
                              &productLength) != FALSE &&
                   productValue &&
                   std::wstring(productValue) == Utf8ToWide(settings.ProductName),
               "VERSIONINFO ProductName does not match the build settings"))
        return false;
    const wchar_t* versionQuery = L"\\StringFileInfo\\040904b0\\FileVersion";
    wchar_t* versionValue = nullptr;
    UINT versionLength = 0;
    if (!Check(VerQueryValueW(data.data(), versionQuery,
                              reinterpret_cast<void**>(&versionValue),
                              &versionLength) != FALSE &&
                   versionValue &&
                   std::wstring(versionValue) == Utf8ToWide(settings.FileVersion),
               "VERSIONINFO FileVersion string does not match the build settings"))
        return false;

    HMODULE loaded = LoadLibraryExW(executable.c_str(), nullptr,
                                    LOAD_LIBRARY_AS_DATAFILE |
                                    LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if (!Check(loaded != nullptr, "cannot open the final player exe for icon checks"))
        return false;
    const bool hasGroup =
        FindResourceW(loaded, MAKEINTRESOURCEW(1),
                      reinterpret_cast<LPCWSTR>(MAKEINTRESOURCEW(14))) != nullptr;
    const bool hasImage =
        FindResourceW(loaded, MAKEINTRESOURCEW(1),
                      reinterpret_cast<LPCWSTR>(MAKEINTRESOURCEW(3))) != nullptr;
    FreeLibrary(loaded);
    return Check(hasGroup && hasImage,
                 "RT_GROUP_ICON / RT_ICON is missing from the final player exe");
}

std::wstring Utf8ToWide(const std::string& text)
{
    if (text.empty())
        return {};
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.c_str(),
                                         static_cast<int>(text.size()), nullptr, 0);
    std::wstring result(static_cast<size_t>(std::max(size, 0)), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()),
                        result.data(), size);
    return result;
}
#endif
} // namespace

bool RunBuildSystemSelfTest()
{
    namespace fs = std::filesystem;
    const fs::path base = fs::temp_directory_path() /
        ("binax_build_selftest_" +
         std::to_string(std::chrono::high_resolution_clock::now()
                            .time_since_epoch().count()));
    const fs::path project = base / "Demo";
    const fs::path cache = base / "cache";
    const std::string unicodeLeaf = "unicode_\xD1\x82\xD0\xB5\xD1\x81\xD1\x82.txt";
    const fs::path unicodeFile = project / "Assets" / Paths::FromUtf8(unicodeLeaf);
    struct Cleanup
    {
        fs::path path;
        ~Cleanup()
        {
            std::error_code ec;
            fs::remove_all(path, ec);
        }
    } cleanup{base};

    std::error_code ec;
    fs::create_directories(project, ec);
    if (!Check(!ec, "could not create the test project directory"))
        return false;
    if (!Check(WriteTestFile(project / "Demo.bxproj",
                             "{\"format\":\"bxproj\",\"version\":1,\"assets\":{},\"project\":{\"name\":\"Demo\"},\"engine\":{\"name\":\"BinaxEngine\",\"version\":\"1.0.0\"}}\n"),
               "could not write the test manifest") ||
        !Check(WriteTestFile(project / "Assets" / "Scenes" / "Main.bxlvl",
                             "{\"version\":4,\"entities\":[]}\n"),
               "could not write the test scene") ||
        !Check(WriteTestFile(project / "Config" / "value.bxcfg",
                             "{\"format\":\"bxcfg\",\"value\":42}\n"),
               "could not write the test config") ||
        !Check(WriteTestFile(project / "Assets" / "Audio" / ".keep", ""),
               "could not write the release-filter placeholder fixture") ||
        !Check(WriteTestFile(project / "Assets" / "empty.txt", ""),
               "could not write the empty test file") ||
        !Check(WriteTestFile(unicodeFile, "unicode payload\n"),
               "could not write the unicode test file") ||
        !Check(WriteTestFile(project / "Assets" / "Scripts" / "Test.bxlua",
                             "local total = 0\nfor i = 1, 42 do total = total + i end\nreturn total\n"),
               "could not write the Lua test script") ||
        !Check(WriteTestFile(project / "User" / "layout.ini", "editor-only\n"),
               "could not write the editor-only test file") ||
        !Check(WriteTestFile(project / "templates" / "ignored.txt", "editor-only\n"),
               "could not write the template test file"))
        return false;

    std::string payload(256 * 1024, '\0');
    std::mt19937 rng(1337);
    for (char& c : payload)
        c = static_cast<char>(rng() & 0xFF);
    if (!Check(WriteTestFile(project / "Assets" / "payload.bin", payload),
               "could not write the binary test file"))
        return false;

    const fs::path engineIcon =
        Paths::GetExecutableDir() / "resources" / "icons" / "binax.ico";
    if (!Check(fs::is_regular_file(engineIcon, ec),
               "engine icon is missing beside the editor (resources/icons/binax.ico)"))
        return false;

    BuildSettings defaults = BuildSystem::DefaultSettings(project);
    if (!Check(defaults.TargetName == "Demo" &&
                   defaults.StartupScene == "Assets/Scenes/Main.bxlvl",
               "default settings did not discover the project and startup scene"))
        return false;
    defaults.TargetName = "Demo Target";
    defaults.WindowTitle = "Demo Runtime";
    defaults.WindowWidth = 1024;
    defaults.WindowHeight = 576;
    defaults.CompressionLevel = 9;
    defaults.VSync = false;
    defaults.Fullscreen = false;
    defaults.IconPath = Paths::ToUtf8(engineIcon);
    defaults.ProductName = "Demo Product";
    defaults.FileDescription = "Demo runtime test";
    defaults.CompanyName = "Binax QA";
    defaults.LegalCopyright = "Copyright (c) Binax";
    defaults.InternalName = "DemoInternal";
    defaults.OriginalFilename = "Demo Target.exe";
    defaults.FileVersion = "2.3.4.5";
    defaults.ProductVersion = "6.7.8.9";
    std::string error;
    if (!Check(BuildSystem::SaveSettings(project, defaults, error),
               "save settings failed: " + error))
        return false;
    BuildSettings loaded;
    if (!Check(BuildSystem::LoadSettings(project, loaded, error, false),
               "load settings failed: " + error))
        return false;
    if (!Check(loaded.TargetName == defaults.TargetName &&
                   loaded.WindowTitle == defaults.WindowTitle &&
                   loaded.WindowWidth == 1024 && loaded.WindowHeight == 576 &&
                   loaded.CompressionLevel == 9 && !loaded.VSync,
               "settings did not round-trip"))
        return false;
    if (!Check(loaded.IconPath == defaults.IconPath &&
                   loaded.ProductName == defaults.ProductName &&
                   loaded.FileDescription == defaults.FileDescription &&
                   loaded.CompanyName == defaults.CompanyName &&
                   loaded.LegalCopyright == defaults.LegalCopyright &&
                   loaded.InternalName == defaults.InternalName &&
                   loaded.OriginalFilename == defaults.OriginalFilename &&
                   loaded.FileVersion == defaults.FileVersion &&
                   loaded.ProductVersion == defaults.ProductVersion,
               "icon / VERSIONINFO settings did not round-trip"))
        return false;
    BuildSettings invalid = loaded;
    invalid.StartupScene = "Assets/Scenes/Missing.bxlvl";
    if (!Check(!BuildSystem::ValidateSettings(project, invalid, error),
               "a missing startup scene was accepted"))
        return false;
    invalid = loaded;
    invalid.OutputDirectory = "Assets/evil";
    if (!Check(!BuildSystem::ValidateSettings(project, invalid, error),
               "an output directory inside Assets was accepted"))
        return false;
    invalid = loaded;
    invalid.FileVersion = "not-a-version";
    if (!Check(!BuildSystem::ValidateSettings(project, invalid, error),
               "a malformed file version was accepted"))
        return false;
    invalid = loaded;
    invalid.IconPath = "Assets/missing.ico";
    if (!Check(!BuildSystem::ValidateSettings(project, invalid, error),
               "a missing icon was accepted"))
        return false;

    BuildResult result;
    if (!Check(BuildSystem::BuildGame(project, loaded, result),
               "build failed: " + result.Error))
        return false;
    if (!Check(result.Success && fs::is_regular_file(result.ExecutablePath) &&
                   fs::is_regular_file(result.PackPath) &&
                   result.CompiledScripts >= 1,
               "build output is incomplete (success=" +
                   std::to_string(result.Success ? 1 : 0) + ", exe=" +
                   std::to_string(fs::is_regular_file(result.ExecutablePath) ? 1 : 0) +
                   ", pack=" +
                   std::to_string(fs::is_regular_file(result.PackPath) ? 1 : 0) +
                   ", scripts=" + std::to_string(result.CompiledScripts) + ")"))
        return false;
    if (!Check(result.PackedFiles >= 9 && result.OriginalBytes > payload.size(),
               "build statistics are unexpected"))
        return false;

    // A published build is exactly: thin game exe, BinaxRuntime.dll, its
    // whitelisted runtime DLLs and the .bxpack.  No editor exe, Assimp, loose
    // shaders/resources, source Lua or external manifest.
    {
        std::set<std::string> actual;
        for (const auto& entry : fs::directory_iterator(result.OutputDirectory))
        {
            if (entry.is_regular_file())
                actual.insert(Paths::ToUtf8(entry.path().filename()));
            else
                actual.insert("<dir>:" + Paths::ToUtf8(entry.path().filename()));
        }
#ifdef _WIN32
        const std::set<std::string> expected = {
            "Demo Target.exe", "Demo Target.bxpack", "BinaxRuntime.dll",
            "Jolt.dll"};
#else
        const std::set<std::string> expected = {
            "Demo Target", "Demo Target.bxpack", "libBinaxRuntime.so",
            "libJolt.so"};
#endif
        if (!Check(actual == expected,
                   "published folder contains unexpected files (only the thin "
                   "exe, runtime DLL whitelist and .bxpack are allowed)"))
        {
            for (const auto& name : actual)
                BINAX_LOG_ERROR("Build self-test: unexpected output '{}'", name);
            return false;
        }
    }
    if (!Check(!fs::exists(result.OutputDirectory / "shaders") &&
                   !fs::exists(result.OutputDirectory / "resources") &&
                   !fs::exists(result.OutputDirectory / "build-manifest.json"),
               "loose shader/resource directory or editor manifest leaked into the build"))
        return false;

    Pack::Archive archive;
    if (!Check(archive.Open(result.PackPath, error), "open pack failed: " + error))
        return false;
    if (!Check(archive.Find("Demo.bxproj") && archive.Find("BuildInfo.json") &&
                   archive.Find("Assets/Scenes/Main.bxlvl") &&
                   archive.Find("Assets/" + unicodeLeaf) &&
                   archive.Find("Config/build.bxcfg") &&
                   archive.Find("Assets/empty.txt") &&
                   archive.Find("assets/Scripts/Test.bxlua") == nullptr &&
                   archive.Find("Assets/Scripts/Test.bxlua") != nullptr &&
                   archive.Find("shaders/forward.vert") != nullptr &&
                   archive.Find("shaders/procedural_sky.glsl") != nullptr &&
                   archive.Find("resources/fonts/EditorFont.ttf") == nullptr &&
                   archive.Find("resources/icons/binax.ico") == nullptr,
               "the archive is missing runtime entries or leaked editor resources"))
        return false;
    if (!Check(!archive.Find("User/layout.ini") &&
                   !archive.Find("templates/ignored.txt") &&
                   !archive.Find("build-manifest.json"),
               "editor-only files leaked into the archive"))
        return false;
    bool leakedPlaceholder = false;
    bool leakedEditorIcon = false;
    for (const auto& entry : archive.GetEntries())
    {
        if (entry.path == "Assets/Audio/.keep" ||
            (entry.path.size() >= 5 &&
            entry.path.compare(entry.path.size() - 5, 5, ".keep") == 0)
            )
            leakedPlaceholder = true;
        if (entry.path.rfind("resources/icons/", 0) == 0)
            leakedEditorIcon = true;
    }
    if (!Check(!leakedPlaceholder && !leakedEditorIcon,
               "release filter leaked a .keep placeholder or an editor icon"))
        return false;
    if (!Check(result.ExcludedFiles >= 1,
               "the build did not report excluded editor resources"))
        return false;
    std::vector<uint8_t> bytes;
    if (!Check(archive.ReadFile("Assets/Scripts/Test.bxlua", bytes, error) &&
                   bytes.size() >= 4 && bytes[0] == 0x1B && bytes[1] == 'L' &&
                   bytes[2] == 'u' && bytes[3] == 'a',
               "Lua script is not stored as Lua 5.4 bytecode in the archive"))
        return false;
    const uint8_t* sourceText = reinterpret_cast<const uint8_t*>(
        "local total = 0");
    if (!Check(std::search(bytes.begin(), bytes.end(), sourceText,
                           sourceText + 15) == bytes.end(),
               "Lua source text leaked into the bytecode entry"))
        return false;
    if (!Check(archive.ReadFile("Assets/payload.bin", bytes, error),
               "read packed file failed: " + error) ||
        !Check(bytes.size() == payload.size() &&
                   std::equal(bytes.begin(), bytes.end(), payload.begin(),
                              [](uint8_t a, char b) {
                                  return a == static_cast<uint8_t>(b);
                              }),
               "packed payload differs from its source"))
        return false;
    if (!Check(archive.ReadFile("Assets/empty.txt", bytes, error) && bytes.empty(),
               "empty file did not survive compression: " + error))
        return false;
    if (!Check(archive.Verify(error), "fresh archive failed verification: " + error))
        return false;

#ifdef _WIN32
    if (!CheckVersionInfo(result.ExecutablePath, loaded))
        return false;
    // The runtime DLL must not receive the game's icon/VERSIONINFO.
    DWORD runtimeVersionHandle = 0;
    if (!Check(GetFileVersionInfoSizeW(
                   (result.OutputDirectory / "BinaxRuntime.dll").c_str(),
                   &runtimeVersionHandle) == 0,
               "BinaxRuntime.dll unexpectedly received the player VERSIONINFO"))
        return false;
#endif

    // A Lua syntax error must fail with a useful location and must not publish
    // a broken archive.
    BuildSettings badLua = loaded;
    badLua.OutputDirectory = "DistBadLua";
    if (!Check(WriteTestFile(project / "Assets" / "Scripts" / "Broken.bxlua",
                             "local x = \nthis is not lua\n"),
               "could not write the broken Lua fixture"))
        return false;
    BuildResult failedBuild;
    const bool brokenAccepted =
        BuildSystem::BuildGame(project, badLua, failedBuild);
    if (!Check(!brokenAccepted && failedBuild.Error.find("Broken.bxlua") !=
                                         std::string::npos &&
                   failedBuild.Error.find(":") != std::string::npos,
               "Lua syntax error did not name the file and line"))
        return false;
    if (!Check(!fs::exists(BuildSystem::GetTargetDirectory(project, badLua) /
                           "Broken.bxpack") &&
                   !fs::exists(BuildSystem::GetTargetDirectory(project, badLua)),
               "a failed Lua compile still published a build directory"))
        return false;
    fs::remove(project / "Assets" / "Scripts" / "Broken.bxlua", ec);
    if (!Check(BuildSystem::SaveSettings(project, loaded, error),
               "could not restore valid settings: " + error))
        return false;

    // Build output must never be treated as legacy source by the project
    // scanner.  The old engine resources shipped colliding .bxdata/.bxmeta
    // names in runtime resources; scanning them broke reopening the project.
    if (!Check(WriteTestFile(project / "Build" / "Windows" / "Demo Target" /
                                 "resources" / "legacy.bxdata", "{}\n") &&
                   WriteTestFile(project / "Build" / "Windows" / "Demo Target" /
                                     "resources" / "legacy.bxcfg", "{}\n"),
               "could not write the build-output migration fixture"))
        return false;
    LegacyMigrationReport migrationScan;
    if (!Check(ScanLegacyProject(project / "Demo.bxproj", migrationScan, error),
               "project scan after build failed: " + error) ||
        !Check(!migrationScan.HasWork(),
               "generated build output was mistaken for legacy project content"))
        return false;

    // Custom output directories are excluded too when they carry a .bxpack.
    if (!Check(WriteTestFile(project / "Dist" / "Windows" / "Demo Target" /
                                 "Demo Target.bxpack", "BXPK\r\n\x1A\n") &&
                   WriteTestFile(project / "Dist" / "Windows" / "Demo Target" /
                                     "legacy.bxdata", "{}\n"),
               "could not write the custom-output migration fixture"))
        return false;
    migrationScan = {};
    if (!Check(ScanLegacyProject(project / "Demo.bxproj", migrationScan, error),
               "project scan with custom build output failed: " + error) ||
        !Check(!migrationScan.HasWork(),
               "a custom build output directory was mistaken for legacy content"))
        return false;

    // Malformed field types must produce a clean error, not an exception.
    if (!Check(WriteTestFile(project / "Config" / "build.bxcfg",
                             "{\"format\":\"bxbuild\",\"version\":1,"
                             "\"target\":{\"name\":42}}\n"),
               "could not write the malformed settings fixture"))
        return false;
    BuildSettings malformed;
    if (!Check(!BuildSystem::LoadSettings(project, malformed, error, false),
               "malformed build settings were accepted"))
        return false;
    if (!Check(BuildSystem::SaveSettings(project, loaded, error),
               "could not restore valid settings: " + error))
        return false;

    const fs::path extracted = base / "extracted";
    if (!Check(archive.ExtractAll(extracted, error),
               "extract failed: " + error))
        return false;
    std::vector<uint8_t> extractedBytes = ReadBytes(extracted / "Assets" / "payload.bin");
    if (!Check(extractedBytes.size() == payload.size() &&
                   std::equal(extractedBytes.begin(), extractedBytes.end(),
                              payload.begin(), [](uint8_t a, char b) {
                                  return a == static_cast<uint8_t>(b);
                              }),
               "extracted payload differs from its source"))
        return false;

    // Flipping a payload byte must be detected while inflating/verifying.
    std::vector<uint8_t> corrupted = ReadBytes(result.PackPath);
    const Pack::Entry* payloadEntry = archive.Find("Assets/payload.bin");
    if (!Check(payloadEntry != nullptr &&
                   payloadEntry->offset + 4 < corrupted.size(),
               "payload entry is missing from the archive"))
        return false;
    corrupted[static_cast<size_t>(payloadEntry->offset) + 4] ^= 0x40;
    const fs::path corruptPath = base / "corrupt.bxpack";
    {
        std::ofstream out(corruptPath, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(corrupted.data()),
                  static_cast<std::streamsize>(corrupted.size()));
    }
    Pack::Archive corruptArchive;
    const bool opened = corruptArchive.Open(corruptPath, error);
    if (!Check(!opened || !corruptArchive.Verify(error),
               "a corrupted archive passed verification"))
        return false;

    // Mount into an isolated cache and verify reuse of the same extraction.
#ifdef _WIN32
    _putenv_s("BINAX_GAME_CACHE", Paths::ToUtf8(cache).c_str());
#else
    setenv("BINAX_GAME_CACHE", Paths::ToUtf8(cache).c_str(), 1);
#endif
    fs::path mounted;
    if (!Check(Pack::MountForRuntime(result.PackPath, mounted, error),
               "mount failed: " + error))
        return false;
    if (!Check(fs::is_regular_file(mounted / "Assets" / "payload.bin") &&
                   fs::is_regular_file(mounted / ".bxpack-complete"),
               "mounted runtime content is incomplete"))
        return false;
    fs::path mountedAgain;
    if (!Check(Pack::MountForRuntime(result.PackPath, mountedAgain, error) &&
                   mountedAgain == mounted,
               "mount did not reuse the content-addressed cache"))
        return false;
    BuildSettings runtimeSettings;
    if (!Check(BuildSystem::LoadSettings(mounted, runtimeSettings, error, false) &&
                   runtimeSettings.TargetName == loaded.TargetName &&
                   runtimeSettings.StartupScene == loaded.StartupScene,
               "packed build settings could not be loaded for the runtime"))
        return false;

    // Shader sources and #includes must be served by the PackArchive VFS.
    fs::path previousRoot = Paths::GetProjectRoot();
    Paths::SetProjectRoot(mounted);
    if (!Check(Pack::SetRuntimeArchive(result.PackPath, error),
               "runtime archive VFS could not be opened: " + error))
        return false;
    std::string archivePath;
    std::vector<uint8_t> shaderBytes;
    if (!Check(Pack::TryMapRuntimeFile("shaders/procedural_sky.glsl", archivePath) &&
                   archivePath == "shaders/procedural_sky.glsl" &&
                   Pack::ReadRuntimeFile(archivePath, shaderBytes, error) &&
                   !shaderBytes.empty(),
               "shader include is not readable through the PackArchive VFS"))
        return false;
    const fs::path absoluteShader = mounted / "shaders" / "forward.vert";
#ifdef _WIN32
    const fs::path absoluteShaderWide = absoluteShader; // filesystem::path is wide-aware
#else
    const fs::path absoluteShaderWide = absoluteShader;
#endif
    if (!Check(Pack::TryMapRuntimeFile(Paths::ToUtf8(absoluteShaderWide), archivePath) &&
                   archivePath == "shaders/forward.vert",
               "absolute runtime shader path did not map back into the pack"))
        return false;
    Pack::ClearRuntimeArchive();
    Paths::SetProjectRoot(previousRoot);

    BINAX_LOG_INFO("Build self-test passed: {} files, {} -> {} (.bxpack {}), "
                   "{} Lua bytecode script(s), shaders in pack, icon/version and "
                   "zlib verify/mount OK",
                   result.PackedFiles, result.OriginalBytes, result.PackedBytes,
                   result.ArchiveBytes, result.CompiledScripts);
    return true;
}
} // namespace Binax
