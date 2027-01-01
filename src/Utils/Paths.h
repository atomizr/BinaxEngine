#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#else
#  include <limits.h>
#  include <unistd.h>
#endif

namespace Binax::Paths {

inline std::string ToUtf8(const std::filesystem::path& p)
{
    const auto u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

inline std::filesystem::path FromUtf8(const std::string& s)
{
    return std::filesystem::path(
        std::u8string(reinterpret_cast<const char8_t*>(s.data()), s.size()));
}

inline std::filesystem::path GetExecutablePath()
{
#ifdef _WIN32
    wchar_t buf[32768];
    const DWORD n = GetModuleFileNameW(nullptr, buf,
                                       static_cast<DWORD>(sizeof(buf) / sizeof(buf[0])));
    if (n == 0 || n >= sizeof(buf) / sizeof(buf[0]))
        return {};
    return std::filesystem::path(std::wstring(buf, n));
#else
    char buf[PATH_MAX];
    const ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (n <= 0)
        return {};
    buf[n] = '\0';
    return std::filesystem::path(std::string(buf));
#endif
}

inline std::filesystem::path GetExecutableDir()
{
    return GetExecutablePath().parent_path();
}

// The editor has exactly one active project at a time.  All project-relative
// paths are rooted here; engine resources (resources/, shaders/, templates/)
// stay beside the executable and are never written by the editor.
inline std::filesystem::path& ActiveProjectRootStorage()
{
    static std::filesystem::path root;
    return root;
}

inline void SetProjectRoot(const std::filesystem::path& root)
{
    if (root.empty())
    {
        ActiveProjectRootStorage().clear();
        return;
    }
    std::error_code ec;
    const auto absolute = std::filesystem::absolute(root, ec);
    ActiveProjectRootStorage() = (ec ? root : absolute).lexically_normal();
}

inline void ClearProjectRoot() { ActiveProjectRootStorage().clear(); }

inline const std::filesystem::path& GetProjectRoot() { return ActiveProjectRootStorage(); }

inline bool HasProjectRoot() { return !ActiveProjectRootStorage().empty(); }

inline bool IsEngineRelative(std::string_view relative)
{
    return relative.rfind("resources/", 0) == 0 ||
           relative.rfind("shaders/", 0) == 0 ||
           relative.rfind("templates/", 0) == 0;
}

inline bool IsProjectRelative(std::string_view relative)
{
    for (const char* prefix : {"Assets/", "Config/", "Cache/", "User/", "Build/"})
        if (relative.rfind(prefix, 0) == 0)
            return true;
    return false;
}

inline std::string Resolve(const std::string& relativeOrAbsolute)
{
    if (relativeOrAbsolute.empty())
        return relativeOrAbsolute;

    std::error_code ec;
    const auto asGiven = FromUtf8(relativeOrAbsolute);
    if (asGiven.is_absolute())
        return relativeOrAbsolute;

    // Project-relative paths (including files that do not exist yet and are
    // about to be generated) must never fall back to the editor directory.
    if (HasProjectRoot() && !IsEngineRelative(relativeOrAbsolute))
        return ToUtf8((GetProjectRoot() / asGiven).lexically_normal());

    if (std::filesystem::exists(asGiven, ec) && !ec)
        return relativeOrAbsolute;

    const auto exeDir = GetExecutableDir();
    if (!exeDir.empty())
    {
        const auto candidate = exeDir / asGiven;
        if (std::filesystem::exists(candidate, ec) && !ec)
            return ToUtf8(candidate);
    }

    if (!exeDir.empty() && !asGiven.has_parent_path())
        return ToUtf8((exeDir / asGiven).lexically_normal());

    return relativeOrAbsolute;
}

inline std::filesystem::path GetTemplatesDir()
{
    std::error_code ec;
    const auto exeTemplates = GetExecutableDir() / "templates";
    if (!exeTemplates.empty() && std::filesystem::is_directory(exeTemplates, ec) && !ec)
        return exeTemplates;
    const auto cwdTemplates = std::filesystem::current_path(ec) / "templates";
    if (std::filesystem::is_directory(cwdTemplates, ec) && !ec)
        return cwdTemplates;
    return exeTemplates;
}

inline std::filesystem::path GetEngineResourcesDir()
{
    std::error_code ec;
    const auto exeResources = GetExecutableDir() / "resources";
    if (!exeResources.empty() && std::filesystem::is_directory(exeResources, ec) && !ec)
        return exeResources;
    const auto cwdResources = std::filesystem::current_path(ec) / "resources";
    if (std::filesystem::is_directory(cwdResources, ec) && !ec)
        return cwdResources;
    return exeResources;
}

} // namespace Binax::Paths
