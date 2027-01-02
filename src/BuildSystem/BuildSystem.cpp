#include "BuildSystem/BuildSystem.h"

#include "Utils/Paths.h"
#include "Utils/Log.h"

#include <nlohmann/json.hpp>
extern "C" {
#include <lua.h>
#include <lauxlib.h>
}

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <set>
#include <sstream>
#include <unordered_map>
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
#  include <shellapi.h>
#endif

namespace Binax
{
namespace fs = std::filesystem;
namespace
{
std::atomic<uint64_t> g_StagingCounter{0};

std::string NormalizeSlashes(std::string value)
{
    std::replace(value.begin(), value.end(), '\\', '/');
    return value;
}

std::string LowerAscii(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return value;
}

std::string TrimCopy(const std::string& value)
{
    size_t begin = 0;
    size_t end = value.size();
    while (begin < end &&
           std::isspace(static_cast<unsigned char>(value[begin])))
        ++begin;
    while (end > begin &&
           std::isspace(static_cast<unsigned char>(value[end - 1])))
        --end;
    return value.substr(begin, end - begin);
}

bool IsSafeRelativeDirectory(const std::string& value)
{
    if (value.empty() || value.front() == '/' || value.back() == '/' ||
        value.find('\\') != std::string::npos ||
        value.find(':') != std::string::npos)
        return false;
    size_t begin = 0;
    while (begin <= value.size())
    {
        const size_t slash = value.find('/', begin);
        const size_t end = slash == std::string::npos ? value.size() : slash;
        const std::string_view part(value.data() + begin, end - begin);
        if (part.empty() || part == "." || part == "..")
            return false;
        if (slash == std::string::npos)
            break;
        begin = slash + 1;
    }
    return true;
}

bool IsProtectedTopLevel(const std::string& normalized)
{
    const size_t slash = normalized.find('/');
    const std::string first =
        LowerAscii(normalized.substr(0, slash == std::string::npos
                                          ? normalized.size()
                                          : slash));
    static const std::set<std::string> protectedNames = {
        "assets", "config", "cache", "user", ".git", ".binax", "src",
        "thirdparty", "resources", "shaders", "templates"};
    return protectedNames.count(first) != 0;
}

bool IsWindowsReservedName(const std::string& stem)
{
    const std::string upper = [&]() {
        std::string s = stem;
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
            return static_cast<char>(std::toupper(c));
        });
        return s;
    }();
    if (upper == "CON" || upper == "PRN" || upper == "AUX" || upper == "NUL")
        return true;
    if (upper.size() == 4 && (upper.rfind("COM", 0) == 0 ||
                              upper.rfind("LPT", 0) == 0) &&
        upper[3] >= '1' && upper[3] <= '9')
        return true;
    return false;
}

enum class PackExclusion
{
    None,
    KeepPlaceholder,
    EditorFont,
    EditorIcon
};

// Release packs contain only what the runtime can load.  The editor itself
// keeps reading these files from the engine directory; the player icon and
// VERSIONINFO are embedded into the launcher executable before packing.
PackExclusion ClassifyPackExclusion(const std::string& relativePath)
{
    const std::string lower = LowerAscii(NormalizeSlashes(relativePath));
    const size_t slash = lower.find_last_of('/');
    const std::string leaf = slash == std::string::npos
        ? lower : lower.substr(slash + 1);
    if (leaf == ".keep")
        return PackExclusion::KeepPlaceholder;
    if (lower == "resources/fonts/editorfont.ttf")
        return PackExclusion::EditorFont;
    if (lower.rfind("resources/icons/", 0) == 0)
        return PackExclusion::EditorIcon;
    return PackExclusion::None;
}

bool WriteTextFile(const fs::path& path, const std::string& text,
                   std::string& error)
{
    std::error_code ec;
    if (path.has_parent_path())
        fs::create_directories(path.parent_path(), ec);
    if (ec)
    {
        error = "cannot create directory '" + Paths::ToUtf8(path.parent_path()) +
                "': " + ec.message();
        return false;
    }
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file.is_open())
    {
        error = "cannot write '" + Paths::ToUtf8(path) + "'";
        return false;
    }
    file.write(text.data(), static_cast<std::streamsize>(text.size()));
    file.flush();
    if (!file)
    {
        error = "cannot write '" + Paths::ToUtf8(path) + "'";
        return false;
    }
    return true;
}

bool WriteTextFileAtomic(const fs::path& path, const std::string& text,
                         std::string& error)
{
    const fs::path temp = path.string() + ".tmp-" +
                          std::to_string(g_StagingCounter.fetch_add(1));
    if (!WriteTextFile(temp, text, error))
        return false;
    std::error_code ec;
    fs::remove(path, ec);
    ec.clear();
    fs::rename(temp, path, ec);
    if (ec)
    {
        error = "cannot replace '" + Paths::ToUtf8(path) + "': " + ec.message();
        fs::remove(temp, ec);
        return false;
    }
    return true;
}

std::string MakeIsoTime()
{
    const std::time_t now = std::time(nullptr);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &now);
#else
    localtime_r(&now, &tm);
#endif
    char buffer[32]{};
    std::strftime(buffer, sizeof(buffer), "%Y-%m-%dT%H:%M:%S", &tm);
    return buffer;
}

fs::path FindEngineDirectory(const char* name)
{
    std::error_code ec;
    const fs::path exeDir = Paths::GetExecutableDir();
    const fs::path besideExe = exeDir / name;
    if (fs::is_directory(besideExe, ec) && !ec)
        return besideExe;
    const fs::path besideCwd = fs::current_path(ec) / name;
    if (fs::is_directory(besideCwd, ec) && !ec)
        return besideCwd;
    return {};
}

std::string SanitizeTargetName(const std::string& input)
{
    std::string out;
    out.reserve(input.size());
    for (unsigned char c : input)
    {
        if (std::isalnum(c) || c == ' ' || c == '_' || c == '-' || c == '.')
            out.push_back(static_cast<char>(c));
        else
            out.push_back('_');
    }
    out = TrimCopy(out);
    while (!out.empty() && (out.back() == '.' || out.back() == ' '))
        out.pop_back();
    if (out.empty() || out == "." || out == "..")
        out = "Game";
    return out;
}

bool CopyDirectory(const fs::path& from, const fs::path& to,
                   std::string& error)
{
    std::error_code ec;
    fs::copy(from, to, fs::copy_options::recursive |
                           fs::copy_options::overwrite_existing, ec);
    if (ec)
    {
        error = "cannot copy '" + Paths::ToUtf8(from) + "' to '" +
                Paths::ToUtf8(to) + "': " + ec.message();
        return false;
    }
    return true;
}

bool CopyFile(const fs::path& from, const fs::path& to, std::string& error)
{
    std::error_code ec;
    fs::copy_file(from, to, fs::copy_options::overwrite_existing, ec);
    if (ec)
    {
        error = "cannot copy '" + Paths::ToUtf8(from) + "' to '" +
                Paths::ToUtf8(to) + "': " + ec.message();
        return false;
    }
    return true;
}

struct SourceFile
{
    fs::path absolute;
    std::string relative;
};

bool ParseVersion4(const std::string& text, std::array<uint16_t, 4>& out)
{
    out = {0, 0, 0, 0};
    if (text.empty() || text.size() > 80)
        return false;
    size_t part = 0;
    size_t begin = 0;
    for (;;)
    {
        if (part >= 4)
            return false;
        const size_t dot = text.find('.', begin);
        const size_t end = dot == std::string::npos ? text.size() : dot;
        if (end == begin || end - begin > 5)
            return false;
        unsigned value = 0;
        for (size_t i = begin; i < end; ++i)
        {
            if (!std::isdigit(static_cast<unsigned char>(text[i])))
                return false;
            value = value * 10u + static_cast<unsigned>(text[i] - '0');
        }
        if (value > 65535u)
            return false;
        out[part++] = static_cast<uint16_t>(value);
        if (dot == std::string::npos)
            break;
        begin = dot + 1;
    }
    return part >= 1 && part <= 4;
}

std::vector<std::string> RuntimeDllWhitelist()
{
#ifdef _WIN32
    return {"BinaxRuntime.dll", "Jolt.dll"};
#else
    return {"libBinaxRuntime.so", "libJolt.so"};
#endif
}

std::string RuntimeLibraryName()
{
#ifdef _WIN32
    return "BinaxRuntime.dll";
#elif defined(__APPLE__)
    return "libBinaxRuntime.dylib";
#else
    return "libBinaxRuntime.so";
#endif
}

std::string LauncherTemplateName()
{
#ifdef _WIN32
    return "BinaxLauncher.exe";
#else
    return "BinaxLauncher";
#endif
}

fs::path ResolveIconPath(const fs::path& projectRoot, const std::string& iconPath)
{
    if (iconPath.empty())
        return {};
    const fs::path candidate = Paths::FromUtf8(NormalizeSlashes(iconPath));
    if (candidate.is_absolute())
        return candidate.lexically_normal();
    return (projectRoot / candidate).lexically_normal();
}

bool IsValidLuaExtension(const fs::path& path)
{
    const std::string ext = LowerAscii(Paths::ToUtf8(path.extension()));
    return ext == ".lua" || ext == ".bxlua";
}

int LuaBytecodeWriter(lua_State*, const void* data, size_t size, void* userData)
{
    auto* out = static_cast<std::vector<uint8_t>*>(userData);
    if (size > 0)
    {
        const auto* bytes = static_cast<const uint8_t*>(data);
        out->insert(out->end(), bytes, bytes + size);
    }
    return 0;
}

// Compile a script with Lua 5.4 and dump stripped bytecode.  Any error is
// reported with the archive-relative file name and the Lua line number; the
// caller has not opened the .bxpack writer yet, so a failed build never
// publishes a partial archive.
bool CompileLuaToBytecode(const SourceFile& file, std::vector<uint8_t>& out,
                          std::string& error)
{
    std::vector<uint8_t> source;
    {
        std::ifstream in(file.absolute, std::ios::binary);
        if (!in.is_open())
        {
            error = "Lua compile error: cannot open '" + file.relative + "'";
            return false;
        }
        source.assign(std::istreambuf_iterator<char>(in),
                      std::istreambuf_iterator<char>());
    }
    lua_State* lua = luaL_newstate();
    if (!lua)
    {
        error = "Lua compile error: cannot create a Lua state";
        return false;
    }
    const std::string chunkName = "@" + file.relative;
    const int loaded = luaL_loadbufferx(
        lua, reinterpret_cast<const char*>(source.data()), source.size(),
        chunkName.c_str(), "t");
    if (loaded != LUA_OK)
    {
        const char* message = lua_tostring(lua, -1);
        error = "Lua compile failed in '" + file.relative + "': " +
                (message ? message : "unknown Lua error");
        lua_close(lua);
        return false;
    }
    out.clear();
    const int dumped = lua_dump(lua, &LuaBytecodeWriter, &out, 1);
    lua_close(lua);
    if (dumped != 0 || out.size() < 4 || out[0] != 0x1B ||
        std::memcmp(out.data(), "\x1bLua", 4) != 0)
    {
        error = "Lua compile failed in '" + file.relative +
                "': bytecode could not be dumped";
        return false;
    }
    return true;
}

#ifdef _WIN32
void AppendU16(std::vector<uint8_t>& out, uint16_t value)
{
    out.push_back(static_cast<uint8_t>(value & 0xFF));
    out.push_back(static_cast<uint8_t>((value >> 8) & 0xFF));
}

void AppendU32(std::vector<uint8_t>& out, uint32_t value)
{
    for (int i = 0; i < 4; ++i)
        out.push_back(static_cast<uint8_t>((value >> (i * 8)) & 0xFF));
}

void AppendWide(std::vector<uint8_t>& out, const std::wstring& text)
{
    for (wchar_t c : text)
        AppendU16(out, static_cast<uint16_t>(c));
}

void AlignDword(std::vector<uint8_t>& out)
{
    while (out.size() % 4 != 0)
        out.push_back(0);
}

std::wstring Utf8ToWide(const std::string& text)
{
    if (text.empty())
        return {};
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.c_str(),
                                         static_cast<int>(text.size()), nullptr, 0);
    if (size <= 0)
        return {};
    std::wstring wide(static_cast<size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()),
                        wide.data(), size);
    return wide;
}

struct VersionBlock
{
    size_t start = 0;
    uint16_t valueBytes = 0;
};

VersionBlock BeginVersionBlock(std::vector<uint8_t>& out,
                               const wchar_t* key, uint16_t type,
                               uint16_t valueBytes)
{
    VersionBlock block;
    block.start = out.size();
    block.valueBytes = valueBytes;
    AppendU16(out, 0);
    AppendU16(out, valueBytes);
    AppendU16(out, type);
    AppendWide(out, key);
    AppendU16(out, 0);
    AlignDword(out);
    return block;
}

void EndVersionBlock(std::vector<uint8_t>& out, const VersionBlock& block)
{
    const size_t size = out.size() - block.start;
    out[block.start] = static_cast<uint8_t>(size & 0xFF);
    out[block.start + 1] = static_cast<uint8_t>((size >> 8) & 0xFF);
}

void AddVersionString(std::vector<uint8_t>& out, const wchar_t* key,
                      const std::wstring& value)
{
    VersionBlock block = BeginVersionBlock(
        out, key, 1, static_cast<uint16_t>((value.size() + 1) * sizeof(wchar_t)));
    AppendWide(out, value);
    AppendU16(out, 0);
    AlignDword(out);
    EndVersionBlock(out, block);
}

std::vector<uint8_t> BuildVersionResource(const BuildSettings& settings)
{
    std::array<uint16_t, 4> fileVersion{}, productVersion{};
    ParseVersion4(settings.FileVersion, fileVersion);
    ParseVersion4(settings.ProductVersion, productVersion);

    std::vector<uint8_t> out;
    VersionBlock root =
        BeginVersionBlock(out, L"VS_VERSION_INFO", 0,
                          static_cast<uint16_t>(sizeof(VS_FIXEDFILEINFO)));
    VS_FIXEDFILEINFO fixed{};
    fixed.dwSignature = 0xFEEF04BDu;
    fixed.dwStrucVersion = 0x00010000u;
    fixed.dwFileVersionMS =
        (static_cast<uint32_t>(fileVersion[0]) << 16) | fileVersion[1];
    fixed.dwFileVersionLS =
        (static_cast<uint32_t>(fileVersion[2]) << 16) | fileVersion[3];
    fixed.dwProductVersionMS =
        (static_cast<uint32_t>(productVersion[0]) << 16) | productVersion[1];
    fixed.dwProductVersionLS =
        (static_cast<uint32_t>(productVersion[2]) << 16) | productVersion[3];
    fixed.dwFileFlagsMask = 0x3Fu;
    fixed.dwFileFlags = 0u;
    fixed.dwFileOS = 0x00040004u; // VOS_NT_WINDOWS32
    fixed.dwFileType = 1u;        // VFT_APP
    fixed.dwFileSubtype = 0u;
    const auto* fixedBytes =
        reinterpret_cast<const uint8_t*>(&fixed);
    out.insert(out.end(), fixedBytes, fixedBytes + sizeof(fixed));
    AlignDword(out);

    VersionBlock stringInfo =
        BeginVersionBlock(out, L"StringFileInfo", 1, 0);
    VersionBlock table =
        BeginVersionBlock(out, L"040904b0", 1, 0);
    AddVersionString(out, L"CompanyName", Utf8ToWide(settings.CompanyName));
    AddVersionString(out, L"FileDescription",
                     Utf8ToWide(settings.FileDescription));
    AddVersionString(out, L"FileVersion", Utf8ToWide(settings.FileVersion));
    AddVersionString(out, L"InternalName", Utf8ToWide(settings.InternalName));
    AddVersionString(out, L"LegalCopyright",
                     Utf8ToWide(settings.LegalCopyright));
    AddVersionString(out, L"OriginalFilename",
                     Utf8ToWide(settings.OriginalFilename));
    AddVersionString(out, L"ProductName", Utf8ToWide(settings.ProductName));
    AddVersionString(out, L"ProductVersion",
                     Utf8ToWide(settings.ProductVersion));
    EndVersionBlock(out, table);
    EndVersionBlock(out, stringInfo);

    VersionBlock varInfo = BeginVersionBlock(out, L"VarFileInfo", 1, 0);
    VersionBlock translation = BeginVersionBlock(out, L"Translation", 0, 4);
    AppendU16(out, 0x0409);
    AppendU16(out, 0x04b0);
    EndVersionBlock(out, translation);
    EndVersionBlock(out, varInfo);
    AlignDword(out);
    EndVersionBlock(out, root);
    return out;
}

struct IconImage
{
    uint8_t width = 0;
    uint8_t height = 0;
    uint8_t colorCount = 0;
    uint16_t planes = 1;
    uint16_t bitCount = 32;
    std::vector<uint8_t> bytes;
};

bool ParseIco(const fs::path& path, std::vector<IconImage>& images,
              std::string& error)
{
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open())
    {
        error = "cannot open icon '" + Paths::ToUtf8(path) + "'";
        return false;
    }
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)),
                               std::istreambuf_iterator<char>());
    if (bytes.size() < 6 || bytes[0] || bytes[1] ||
        bytes[2] != 1 || bytes[3] != 0)
    {
        error = "not a valid .ico file: '" + Paths::ToUtf8(path) + "'";
        return false;
    }
    const uint16_t count = static_cast<uint16_t>(bytes[4] | (bytes[5] << 8));
    if (count == 0 || count > 64 || bytes.size() < 6u + 16u * count)
    {
        error = "invalid icon directory: '" + Paths::ToUtf8(path) + "'";
        return false;
    }
    for (uint16_t i = 0; i < count; ++i)
    {
        const uint8_t* entry = bytes.data() + 6 + static_cast<size_t>(i) * 16;
        IconImage image;
        image.width = entry[0];
        image.height = entry[1];
        image.colorCount = entry[2];
        image.planes = static_cast<uint16_t>(entry[4] | (entry[5] << 8));
        image.bitCount = static_cast<uint16_t>(entry[6] | (entry[7] << 8));
        const uint32_t size = static_cast<uint32_t>(entry[8]) |
            (static_cast<uint32_t>(entry[9]) << 8) |
            (static_cast<uint32_t>(entry[10]) << 16) |
            (static_cast<uint32_t>(entry[11]) << 24);
        const uint32_t offset = static_cast<uint32_t>(entry[12]) |
            (static_cast<uint32_t>(entry[13]) << 8) |
            (static_cast<uint32_t>(entry[14]) << 16) |
            (static_cast<uint32_t>(entry[15]) << 24);
        if (size == 0 || offset > bytes.size() || size > bytes.size() - offset)
        {
            error = "truncated icon image: '" + Paths::ToUtf8(path) + "'";
            return false;
        }
        image.bytes.assign(bytes.begin() + offset, bytes.begin() + offset + size);
        images.push_back(std::move(image));
    }
    return true;
}

bool ApplyWindowsResources(const fs::path& executable,
                           const BuildSettings& settings,
                           const fs::path& iconFile, std::string& error)
{
    std::vector<IconImage> icons;
    if (!iconFile.empty() && !ParseIco(iconFile, icons, error))
        return false;
    std::vector<uint8_t> version = BuildVersionResource(settings);

    HANDLE update = BeginUpdateResourceW(executable.c_str(), FALSE);
    if (!update)
    {
        error = "cannot open player executable for resource update: '" +
                Paths::ToUtf8(executable) + "'";
        return false;
    }
    bool ok = true;
    for (size_t i = 0; i < icons.size() && ok; ++i)
    {
        ok = UpdateResourceW(update,
                             reinterpret_cast<LPCWSTR>(MAKEINTRESOURCEW(3)),
                             reinterpret_cast<LPCWSTR>(
                                 MAKEINTRESOURCEW(static_cast<WORD>(i + 1))),
                             MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL),
                             icons[i].bytes.data(),
                             static_cast<DWORD>(icons[i].bytes.size())) != FALSE;
    }
    if (ok && !icons.empty())
    {
        std::vector<uint8_t> group;
        AppendU16(group, 0);
        AppendU16(group, 1);
        AppendU16(group, static_cast<uint16_t>(icons.size()));
        for (size_t i = 0; i < icons.size(); ++i)
        {
            group.push_back(icons[i].width);
            group.push_back(icons[i].height);
            group.push_back(icons[i].colorCount);
            group.push_back(0);
            AppendU16(group, icons[i].planes);
            AppendU16(group, icons[i].bitCount);
            AppendU32(group, static_cast<uint32_t>(icons[i].bytes.size()));
            AppendU16(group, static_cast<uint16_t>(i + 1));
        }
        ok = UpdateResourceW(update,
                             reinterpret_cast<LPCWSTR>(MAKEINTRESOURCEW(14)),
                             MAKEINTRESOURCEW(1),
                             MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL),
                             group.data(),
                             static_cast<DWORD>(group.size())) != FALSE;
        // The CMake-built editor/launcher embeds its default icon under this
        // named group.  Rewrite it too so Explorer can never keep showing the
        // default while the custom group 1 is used by the window.
        if (ok)
        {
            ok = UpdateResourceW(update,
                                 reinterpret_cast<LPCWSTR>(MAKEINTRESOURCEW(14)),
                                 L"IDI_ICON1",
                                 MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL),
                                 group.data(),
                                 static_cast<DWORD>(group.size())) != FALSE;
        }
    }
    if (ok)
    {
        ok = UpdateResourceW(update,
                             reinterpret_cast<LPCWSTR>(MAKEINTRESOURCEW(16)),
                             MAKEINTRESOURCEW(1),
                             MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL),
                             version.data(),
                             static_cast<DWORD>(version.size())) != FALSE;
    }
    if (!ok)
        error = "Win32 UpdateResourceW failed for '" + Paths::ToUtf8(executable) + "'";
    if (!EndUpdateResourceW(update, ok ? FALSE : TRUE) && ok)
    {
        error = "EndUpdateResourceW failed for '" + Paths::ToUtf8(executable) + "'";
        ok = false;
    }
    return ok;
}
#endif

void CollectDirectory(const fs::path& projectRoot, const std::string& relative,
                      std::vector<SourceFile>& files)
{
    std::error_code ec;
    const fs::path root = projectRoot / Paths::FromUtf8(relative);
    if (!fs::is_directory(root, ec) || ec)
        return;
    fs::recursive_directory_iterator it(
        root, fs::directory_options::skip_permission_denied, ec);
    const fs::recursive_directory_iterator end;
    while (!ec && it != end)
    {
        std::error_code entryEc;
        if (it->is_regular_file(entryEc) && !entryEc)
        {
            const fs::path rel = it->path().lexically_relative(projectRoot);
            const std::string normalized = NormalizeSlashes(Paths::ToUtf8(rel));
            if (Pack::Archive::IsSafeEntryPath(normalized))
                files.push_back({it->path(), normalized});
        }
        it.increment(ec);
    }
}

bool PublishStagingDirectory(const fs::path& staging, const fs::path& output,
                             std::string& error)
{
    std::error_code ec;
    const fs::path backup = output.parent_path() /
        (output.filename().string() + ".binax-old-" +
         std::to_string(g_StagingCounter.fetch_add(1)));
    const bool hadOld = fs::exists(output, ec);
    if (hadOld)
    {
        ec.clear();
        fs::rename(output, backup, ec);
        if (ec)
        {
            error = "cannot replace old build '" + Paths::ToUtf8(output) +
                    "': " + ec.message();
            return false;
        }
    }
    ec.clear();
    fs::rename(staging, output, ec);
    if (ec)
    {
        error = "cannot publish build to '" + Paths::ToUtf8(output) +
                "': " + ec.message();
        if (hadOld)
        {
            std::error_code restoreEc;
            fs::rename(backup, output, restoreEc);
        }
        return false;
    }
    ec.clear();
    if (hadOld)
        fs::remove_all(backup, ec);
    return true;
}

struct StagingGuard
{
    fs::path path;
    ~StagingGuard()
    {
        if (!path.empty())
        {
            std::error_code ec;
            fs::remove_all(path, ec);
        }
    }
};

nlohmann::json SettingsToJson(const BuildSettings& settings)
{
    return nlohmann::json{
        {"format", "bxbuild"},
        {"version", 1},
        {"iconPath", settings.IconPath},
        {"productName", settings.ProductName},
        {"fileDescription", settings.FileDescription},
        {"companyName", settings.CompanyName},
        {"legalCopyright", settings.LegalCopyright},
        {"internalName", settings.InternalName},
        {"originalFilename", settings.OriginalFilename},
        {"fileVersion", settings.FileVersion},
        {"productVersion", settings.ProductVersion},
        {"target",
         {{"name", settings.TargetName},
          {"outputDirectory", settings.OutputDirectory},
          {"windowTitle", settings.WindowTitle}}},
        {"runtime",
         {{"startupScene", settings.StartupScene},
          {"width", settings.WindowWidth},
          {"height", settings.WindowHeight},
          {"fullscreen", settings.Fullscreen},
          {"vsync", settings.VSync},
          {"resizable", settings.Resizable},
          {"runAfterBuild", settings.RunAfterBuild}}},
        {"packing",
         {{"compression", "zlib"},
          {"compressionLevel", settings.CompressionLevel},
          {"includeImportCache", settings.IncludeImportCache}}}};
}
} // namespace

BuildSystem& BuildSystem::Get()
{
    static BuildSystem instance;
    return instance;
}

BuildSystem::~BuildSystem()
{
    JoinWorker();
}

void BuildSystem::JoinWorker()
{
    if (m_Worker.joinable())
        m_Worker.join();
}

fs::path BuildSystem::GetSettingsPath(const fs::path& projectRoot)
{
    return fs::absolute(projectRoot).lexically_normal() / "Config" /
           "build.bxcfg";
}

fs::path BuildSystem::FindProjectFile(const fs::path& projectRoot)
{
    std::error_code ec;
    std::vector<fs::path> candidates;
    for (const auto& entry :
         fs::directory_iterator(projectRoot, fs::directory_options::skip_permission_denied,
                                ec))
    {
        if (ec)
            break;
        if (!entry.is_regular_file(ec) || ec)
            continue;
        if (LowerAscii(Paths::ToUtf8(entry.path().extension())) != ".bxproj")
            continue;
        candidates.push_back(entry.path());
    }
    if (candidates.empty())
        return {};
    std::sort(candidates.begin(), candidates.end());
    for (const fs::path& candidate : candidates)
    {
        if (candidate.stem() == fs::absolute(projectRoot).lexically_normal().filename())
            return candidate;
    }
    return candidates.front();
}

BuildSettings BuildSystem::DefaultSettings(const fs::path& projectRoot)
{
    const fs::path root = fs::absolute(projectRoot).lexically_normal();
    BuildSettings settings;
    std::string projectName = Paths::ToUtf8(root.filename());
    const fs::path projectFile = FindProjectFile(root);
    if (!projectFile.empty())
        projectName = Paths::ToUtf8(projectFile.stem());
    settings.TargetName = SanitizeTargetName(projectName);
    settings.WindowTitle = projectName.empty() ? settings.TargetName : projectName;
    settings.ProductName = settings.WindowTitle;
    settings.FileDescription = settings.WindowTitle;
    settings.InternalName = settings.TargetName;
    settings.OriginalFilename = settings.TargetName + ".exe";
    settings.CompanyName.clear();
    settings.LegalCopyright.clear();
    settings.IconPath.clear();
    settings.FileVersion = "1.0.0.0";
    settings.ProductVersion = "1.0.0.0";
    settings.StartupScene.clear();

    std::error_code ec;
    const fs::path scenesDir = root / "Assets" / "Scenes";
    std::vector<std::string> scenes;
    if (fs::is_directory(scenesDir, ec) && !ec)
    {
        for (const auto& entry :
             fs::directory_iterator(scenesDir, fs::directory_options::skip_permission_denied,
                                    ec))
        {
            if (ec)
                break;
            if (entry.is_regular_file(ec) && !ec &&
                LowerAscii(Paths::ToUtf8(entry.path().extension())) == ".bxlvl")
                scenes.push_back("Assets/Scenes/" +
                                 Paths::ToUtf8(entry.path().filename()));
        }
    }
    std::sort(scenes.begin(), scenes.end());
    const std::string mainScene = "Assets/Scenes/Main.bxlvl";
    if (std::find(scenes.begin(), scenes.end(), mainScene) != scenes.end())
        settings.StartupScene = mainScene;
    else if (!scenes.empty())
        settings.StartupScene = scenes.front();
    return settings;
}

bool BuildSystem::LoadSettings(const fs::path& projectRoot, BuildSettings& out,
                               std::string& error, bool createIfMissing)
{
    error.clear();
    out = DefaultSettings(projectRoot);
    const fs::path path = GetSettingsPath(projectRoot);
    std::error_code ec;
    if (!fs::exists(path, ec) || ec)
    {
        if (createIfMissing)
            return SaveSettings(projectRoot, out, error);
        return true;
    }
    std::ifstream file(path, std::ios::binary);
    if (!file.is_open())
    {
        error = "cannot open build settings '" + Paths::ToUtf8(path) + "'";
        return false;
    }
    nlohmann::json json;
    try
    {
        file >> json;
    }
    catch (const std::exception& e)
    {
        error = "cannot parse build settings: " + std::string(e.what());
        return false;
    }
    // A hand-edited or damaged config must be reported as an error instead of
    // throwing out of the editor's Open Build Settings action.
    try
    {
        if (!json.is_object() || json.value("format", std::string{}) != "bxbuild")
        {
            error = "not a bxbuild document";
            return false;
        }
        if (json.value("version", 0) != 1)
        {
            error = "unsupported bxbuild version " +
                    std::to_string(json.value("version", 0));
            return false;
        }

        out.IconPath = json.value("iconPath", out.IconPath);
        out.ProductName = json.value("productName", out.ProductName);
        out.FileDescription = json.value("fileDescription", out.FileDescription);
        out.CompanyName = json.value("companyName", out.CompanyName);
        out.LegalCopyright = json.value("legalCopyright", out.LegalCopyright);
        out.InternalName = json.value("internalName", out.InternalName);
        out.OriginalFilename = json.value("originalFilename", out.OriginalFilename);
        out.FileVersion = json.value("fileVersion", out.FileVersion);
        out.ProductVersion = json.value("productVersion", out.ProductVersion);

        const auto target = json.value("target", nlohmann::json::object());
        if (target.is_object())
        {
            out.TargetName = target.value("name", out.TargetName);
            out.OutputDirectory =
                NormalizeSlashes(target.value("outputDirectory", out.OutputDirectory));
            out.WindowTitle = target.value("windowTitle", out.WindowTitle);
        }
        const auto runtime = json.value("runtime", nlohmann::json::object());
        if (runtime.is_object())
        {
            out.StartupScene =
                NormalizeSlashes(runtime.value("startupScene", out.StartupScene));
            out.WindowWidth = std::clamp(runtime.value("width", out.WindowWidth),
                                         320u, 7680u);
            out.WindowHeight = std::clamp(runtime.value("height", out.WindowHeight),
                                          240u, 4320u);
            out.Fullscreen = runtime.value("fullscreen", out.Fullscreen);
            out.VSync = runtime.value("vsync", out.VSync);
            out.Resizable = runtime.value("resizable", out.Resizable);
            out.RunAfterBuild = runtime.value("runAfterBuild", out.RunAfterBuild);
        }
        const auto packing = json.value("packing", nlohmann::json::object());
        if (packing.is_object())
        {
            out.CompressionLevel =
                std::clamp(packing.value("compressionLevel", out.CompressionLevel), 1, 9);
            out.IncludeImportCache =
                packing.value("includeImportCache", out.IncludeImportCache);
        }
        return true;
    }
    catch (const nlohmann::json::exception& e)
    {
        error = "invalid bxbuild settings: " + std::string(e.what());
        return false;
    }
}

bool BuildSystem::SaveSettings(const fs::path& projectRoot,
                               const BuildSettings& settings, std::string& error)
{
    error.clear();
    const std::string text = SettingsToJson(settings).dump(2) + "\n";
    return WriteTextFileAtomic(GetSettingsPath(projectRoot), text, error);
}

bool BuildSystem::ValidateSettings(const fs::path& projectRoot,
                                   const BuildSettings& settings,
                                   std::string& error)
{
    error.clear();
    const fs::path root = fs::absolute(projectRoot).lexically_normal();
    if (!fs::is_directory(root))
    {
        error = "Project directory does not exist: '" + Paths::ToUtf8(root) + "'";
        return false;
    }
    if (FindProjectFile(root).empty())
    {
        error = "No .bxproj manifest was found in the project directory";
        return false;
    }
    if (settings.TargetName.empty() || settings.TargetName.size() > 64)
    {
        error = "Target name must contain 1 to 64 characters";
        return false;
    }
    if (settings.TargetName == "." || settings.TargetName == ".." ||
        settings.TargetName.back() == '.' || settings.TargetName.back() == ' ' ||
        IsWindowsReservedName(settings.TargetName.substr(
            0, settings.TargetName.find('.'))))
    {
        error = "Target name is not a valid file name";
        return false;
    }
    for (unsigned char c : settings.TargetName)
    {
        if (c < 32 || std::string("<>:\"/\\|?*").find(static_cast<char>(c)) !=
                          std::string::npos)
        {
            error = "Target name cannot contain path separators or <>:\"|?*";
            return false;
        }
    }

    const std::string outputDirectory = NormalizeSlashes(settings.OutputDirectory);
    if (!IsSafeRelativeDirectory(outputDirectory) ||
        IsProtectedTopLevel(outputDirectory))
    {
        error = "Output directory must be a safe project-relative path outside "
                "Assets, Config, Cache, User, src and thirdparty";
        return false;
    }
    const fs::path normalizedOutput =
        (root / Paths::FromUtf8(outputDirectory) / Paths::FromUtf8(settings.TargetName))
            .lexically_normal();
    const fs::path relative =
        normalizedOutput.lexically_relative(root);
    if (relative.empty() || relative.begin()->string() == "..")
    {
        error = "The build output resolves outside the project directory";
        return false;
    }

    if (settings.WindowWidth < 320 || settings.WindowWidth > 7680 ||
        settings.WindowHeight < 240 || settings.WindowHeight > 4320)
    {
        error = "Window size must be between 320x240 and 7680x4320";
        return false;
    }
    if (settings.WindowTitle.empty() || settings.WindowTitle.size() > 200)
    {
        error = "Window title must contain 1 to 200 characters";
        return false;
    }
    if (settings.CompressionLevel < 1 || settings.CompressionLevel > 9)
    {
        error = "zlib compression level must be between 1 and 9";
        return false;
    }
    std::array<uint16_t, 4> parsedVersion{};
    if (!ParseVersion4(settings.FileVersion, parsedVersion) ||
        !ParseVersion4(settings.ProductVersion, parsedVersion))
    {
        error = "fileVersion and productVersion must use 1 to 4 numeric "
                "components (for example 1.0.0.0)";
        return false;
    }
    for (const std::string* field :
         {&settings.ProductName, &settings.FileDescription, &settings.CompanyName,
          &settings.LegalCopyright, &settings.InternalName,
          &settings.OriginalFilename})
    {
        if (field->size() > 512)
        {
            error = "Windows metadata strings must be at most 512 characters";
            return false;
        }
    }
    std::error_code ec;
    if (!settings.IconPath.empty())
    {
        const fs::path icon = ResolveIconPath(root, settings.IconPath);
        if (LowerAscii(Paths::ToUtf8(icon.extension())) != ".ico")
        {
            error = "iconPath must point to a .ico file";
            return false;
        }
        if (!fs::is_regular_file(icon, ec) || ec)
        {
            error = "iconPath does not exist: '" + settings.IconPath + "'";
            return false;
        }
    }
    const std::string scene = NormalizeSlashes(settings.StartupScene);
    if (!IsSafeRelativeDirectory(scene) ||
        LowerAscii(fs::path(scene).extension().string()) != ".bxlvl")
    {
        error = "Choose a startup scene from Assets/Scenes (*.bxlvl)";
        return false;
    }
    if (!fs::is_regular_file(root / Paths::FromUtf8(scene), ec) || ec)
    {
        error = "Startup scene does not exist: '" + scene + "'";
        return false;
    }
    return true;
}

fs::path BuildSystem::GetTargetDirectory(const fs::path& projectRoot,
                                         const BuildSettings& settings)
{
    return (fs::absolute(projectRoot).lexically_normal() /
            Paths::FromUtf8(NormalizeSlashes(settings.OutputDirectory)) /
            Paths::FromUtf8(settings.TargetName))
        .lexically_normal();
}

bool BuildSystem::BuildGame(const fs::path& projectRoot,
                            const BuildSettings& requestedSettings,
                            BuildResult& result,
                            const Pack::ProgressCallback& progress,
                            const std::atomic_bool* cancel)
{
    const auto started = std::chrono::steady_clock::now();
    result = BuildResult{};
    auto report = [&](float fraction, const std::string& stage) {
        if (progress)
            progress(std::clamp(fraction, 0.0f, 1.0f), stage);
    };
    auto cancelled = [&]() { return cancel && cancel->load(); };
    auto fail = [&](const std::string& message) {
        result.Success = false;
        result.Error = message;
        return false;
    };

    report(0.0f, "Validating build settings");
    const fs::path root = fs::absolute(projectRoot).lexically_normal();
    BuildSettings settings = requestedSettings;
    settings.OutputDirectory = NormalizeSlashes(settings.OutputDirectory);
    settings.StartupScene = NormalizeSlashes(settings.StartupScene);
    std::string error;
    if (!ValidateSettings(root, settings, error))
        return fail(error);

    if (!SaveSettings(root, settings, error))
        return fail(error);
    const fs::path targetDir = GetTargetDirectory(root, settings);
    const fs::path targetName = Paths::FromUtf8(settings.TargetName);
    std::error_code ec;
    fs::create_directories(targetDir.parent_path(), ec);
    if (ec)
        return fail("Cannot create build directory: " + ec.message());
    const fs::path staging = targetDir.parent_path() /
        (targetName.string() + ".binax-staging-" +
         std::to_string(g_StagingCounter.fetch_add(1)));
    StagingGuard stagingGuard{staging};
    fs::remove_all(staging, ec);
    ec.clear();
    fs::create_directories(staging, ec);
    if (ec)
        return fail("Cannot create staging directory: " + ec.message());

    report(0.03f, "Copying thin player template");
    const fs::path engineDir = Paths::GetExecutableDir();
    fs::path launcherSource = engineDir / Paths::FromUtf8(LauncherTemplateName());
    if (const char* overrideLauncher = std::getenv("BINAX_LAUNCHER"))
    {
        if (overrideLauncher && *overrideLauncher)
            launcherSource = Paths::FromUtf8(overrideLauncher);
    }
    if (launcherSource.empty() || !fs::is_regular_file(launcherSource, ec) || ec)
        return fail("Thin player template '" + LauncherTemplateName() +
                    "' was not found next to BinaxEditor");
#ifdef _WIN32
    const std::string playerName = settings.TargetName + ".exe";
#else
    const std::string playerName = settings.TargetName;
#endif
    const fs::path playerExe = staging / Paths::FromUtf8(playerName);
    // The published executable is the tiny BinaxLauncher template, never a
    // renamed copy of BinaxEditor.exe and never BinaxRuntime itself.
    if (!CopyFile(launcherSource, playerExe, error))
        return fail(error);

    const std::vector<std::string> runtimeDlls = RuntimeDllWhitelist();
    for (const std::string& dll : runtimeDlls)
    {
        const fs::path source = engineDir / Paths::FromUtf8(dll);
        if (!fs::is_regular_file(source, ec) || ec)
            return fail("Required runtime DLL '" + dll +
                        "' was not found next to BinaxEditor");
        if (!CopyFile(source, staging / Paths::FromUtf8(dll), error))
            return fail(error);
    }
    if (RuntimeDllWhitelist().empty())
        return fail("Runtime DLL whitelist is empty");

    const fs::path iconFile = ResolveIconPath(root, settings.IconPath);
#ifdef _WIN32
    report(0.07f, "Applying icon and VERSIONINFO");
    if (!ApplyWindowsResources(playerExe, settings, iconFile, error))
        return fail(error);
#endif
    if (cancelled())
        return fail("Build cancelled");

    report(0.12f, "Collecting project content");
    std::vector<SourceFile> files;
    const fs::path projectFile = FindProjectFile(root);
    files.push_back({projectFile, Paths::ToUtf8(projectFile.filename())});
    CollectDirectory(root, "Assets", files);
    CollectDirectory(root, "Config", files);
    CollectDirectory(root, "Cache/Baked", files);
    if (settings.IncludeImportCache)
        CollectDirectory(root, "Cache/Imported", files);

    // Shaders and engine resources live inside the archive too.  The published
    // folder therefore has no loose shaders/ or resources/ directories, and
    // the runtime shader loader resolves both the entry and every #include
    // through PackArchive.
    const fs::path shadersDir = FindEngineDirectory("shaders");
    if (shadersDir.empty())
        return fail("Engine shaders/ directory was not found next to BinaxEditor");
    CollectDirectory(shadersDir.parent_path(), "shaders", files);
    const fs::path resourcesDir = FindEngineDirectory("resources");
    if (!resourcesDir.empty())
        CollectDirectory(resourcesDir.parent_path(), "resources", files);

    // Explicit release filter.  These files belong to the editor or are VCS
    // placeholders; the player cannot use them (the application icon is
    // applied to the exe above, not read from the pack).  Keep this list in
    // one place so a new editor-only resource cannot silently ship.
    size_t excludedKeep = 0, excludedFonts = 0, excludedIcons = 0;
    {
        std::vector<SourceFile> shipped;
        shipped.reserve(files.size());
        for (SourceFile& file : files)
        {
            switch (ClassifyPackExclusion(file.relative))
            {
            case PackExclusion::KeepPlaceholder: ++excludedKeep;    break;
            case PackExclusion::EditorFont:       ++excludedFonts;   break;
            case PackExclusion::EditorIcon:       ++excludedIcons;   break;
            case PackExclusion::None:             shipped.push_back(std::move(file)); break;
            }
        }
        files.swap(shipped);
    }
    const size_t excludedTotal = excludedKeep + excludedFonts + excludedIcons;
    BINAX_LOG_INFO("Release pack filter: excluded {} editor/service files "
                   "(.keep placeholders: {}, editor fonts: {}, editor icons: {}); "
                   "{} runtime files remain",
                   excludedTotal, excludedKeep, excludedFonts, excludedIcons,
                   files.size());

    std::sort(files.begin(), files.end(), [](const SourceFile& a, const SourceFile& b) {
        return a.relative < b.relative;
    });
    files.erase(std::unique(files.begin(), files.end(),
                            [](const SourceFile& a, const SourceFile& b) {
                                return a.relative == b.relative;
                            }),
                files.end());

    // Lua is shipped only as stripped Lua 5.4 bytecode.  Compile everything
    // before opening the archive writer so a syntax error aborts the build
    // without leaving a partial .bxpack behind.
    std::unordered_map<std::string, std::vector<uint8_t>> compiledScripts;
    size_t scriptCount = 0;
    report(0.13f, "Compiling Lua bytecode");
    for (const SourceFile& file : files)
    {
        if (cancelled())
            return fail("Build cancelled");
        if (!IsValidLuaExtension(file.absolute))
            continue;
        std::vector<uint8_t> bytecode;
        if (!CompileLuaToBytecode(file, bytecode, error))
            return fail(error);
        compiledScripts.emplace(file.relative, std::move(bytecode));
        ++scriptCount;
    }

    const fs::path packPath = staging / (targetName.string() + ".bxpack");
    Pack::Writer writer(packPath);
    if (!writer.IsOpen())
        return fail("Cannot create the .bxpack archive");
    const size_t totalFiles = files.size() + 1;
    for (size_t i = 0; i < files.size(); ++i)
    {
        if (cancelled())
        {
            writer.Abort();
            return fail("Build cancelled");
        }
        report(0.15f + 0.72f * static_cast<float>(i) /
                            static_cast<float>(std::max<size_t>(1, totalFiles)),
               "Packing " + files[i].relative);
        const auto compiled = compiledScripts.find(files[i].relative);
        const bool added = compiled != compiledScripts.end()
            ? writer.AddBytes(files[i].relative, compiled->second.data(),
                              compiled->second.size(), settings.CompressionLevel,
                              error)
            : writer.AddFile(files[i].absolute, files[i].relative,
                             settings.CompressionLevel, error);
        if (!added)
        {
            writer.Abort();
            return fail(error);
        }
    }

    const nlohmann::json buildInfo{
        {"format", "bxbuild-info"},
        {"version", 1},
        {"targetName", settings.TargetName},
        {"projectName", Paths::ToUtf8(projectFile.stem())},
        {"startupScene", settings.StartupScene},
        {"builtAt", MakeIsoTime()},
        {"compression", "zlib"},
        {"compressionLevel", settings.CompressionLevel},
        {"playerOnly", true},
        {"template", "BinaxLauncher"},
        {"runtimeLibrary", RuntimeLibraryName()},
        {"runtimeDllWhitelist", runtimeDlls},
        {"luaBytecode", true},
        {"luaVersion", "5.4"},
        {"compiledLuaScripts", scriptCount},
        {"shadersInPack", true},
        {"excludedEditorResources", {
            {"keepPlaceholders", excludedKeep},
            {"editorFonts", excludedFonts},
            {"editorIcons", excludedIcons}}},
        {"iconPath", settings.IconPath},
        {"productName", settings.ProductName},
        {"fileDescription", settings.FileDescription},
        {"companyName", settings.CompanyName},
        {"legalCopyright", settings.LegalCopyright},
        {"internalName", settings.InternalName},
        {"originalFilename", settings.OriginalFilename},
        {"fileVersion", settings.FileVersion},
        {"productVersion", settings.ProductVersion}};
    const std::string infoText = buildInfo.dump(2) + "\n";
    report(0.89f, "Packing build metadata");
    if (!writer.AddBytes("BuildInfo.json", infoText.data(), infoText.size(),
                         settings.CompressionLevel, error))
    {
        writer.Abort();
        return fail(error);
    }

    Pack::ArchiveStats stats;
    report(0.91f, "Finalizing .bxpack");
    if (!writer.Finish(error, &stats))
        return fail(error);

    if (cancelled())
        return fail("Build cancelled");
    report(0.96f, "Publishing build");
    if (!PublishStagingDirectory(staging, targetDir, error))
        return fail(error);
    stagingGuard.path.clear();

    const auto elapsed = std::chrono::duration<double>(
        std::chrono::steady_clock::now() - started).count();
    result.Success = true;
    result.OutputDirectory = targetDir;
    result.ExecutablePath = targetDir / Paths::FromUtf8(playerName);
    result.PackPath = targetDir / packPath.filename();
    result.PackedFiles = stats.entryCount;
    result.OriginalBytes = stats.originalBytes;
    result.PackedBytes = stats.storedBytes;
    result.ArchiveBytes = stats.archiveBytes;
    result.DurationSeconds = elapsed;
    result.CompiledScripts = scriptCount;
    result.ExcludedFiles = excludedTotal;
    report(1.0f, "Build complete");
    return true;
}

bool BuildSystem::BuildProject(const fs::path& projectFile, BuildResult& result,
                               const Pack::ProgressCallback& progress)
{
    result = BuildResult{};
    std::error_code ec;
    const fs::path manifest = fs::absolute(projectFile, ec).lexically_normal();
    if (ec || !fs::is_regular_file(manifest, ec) || ec ||
        LowerAscii(Paths::ToUtf8(manifest.extension())) != ".bxproj")
    {
        result.Error = "Choose a valid .bxproj project file";
        return false;
    }
    BuildSettings settings;
    std::string error;
    if (!LoadSettings(manifest.parent_path(), settings, error, true))
    {
        result.Error = error;
        return false;
    }
    return BuildGame(manifest.parent_path(), settings, result, progress);
}

bool BuildSystem::LaunchBuilt(const fs::path& projectRoot,
                              const BuildSettings& settings, std::string& error)
{
    error.clear();
    const fs::path targetDir = GetTargetDirectory(projectRoot, settings);
#ifdef _WIN32
    const fs::path executable = targetDir /
        Paths::FromUtf8(settings.TargetName + ".exe");
#else
    const fs::path executable = targetDir / Paths::FromUtf8(settings.TargetName);
#endif
    const fs::path pack = targetDir /
        Paths::FromUtf8(settings.TargetName + ".bxpack");
    std::error_code ec;
    if (!fs::is_regular_file(executable, ec) || ec ||
        !fs::is_regular_file(pack, ec) || ec)
    {
        error = "Built game was not found in '" + Paths::ToUtf8(targetDir) + "'";
        return false;
    }
#ifdef _WIN32
    const std::wstring args = L"--game \"" + pack.wstring() + L"\"";
    const HINSTANCE launch = ShellExecuteW(nullptr, L"open", executable.c_str(),
                                           args.c_str(), targetDir.c_str(),
                                           SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(launch) <= 32)
    {
        error = "Windows could not start '" + Paths::ToUtf8(executable) + "'";
        return false;
    }
    return true;
#else
    const std::string command = "\"" + Paths::ToUtf8(executable) +
        "\" --game \"" + Paths::ToUtf8(pack) + "\" >/dev/null 2>&1 &";
    return std::system(command.c_str()) == 0;
#endif
}

bool BuildSystem::RevealBuilt(const fs::path& projectRoot,
                              const BuildSettings& settings, std::string& error)
{
    error.clear();
    const fs::path targetDir = GetTargetDirectory(projectRoot, settings);
    std::error_code ec;
    if (!fs::is_directory(targetDir, ec) || ec)
    {
        error = "Build output does not exist yet: '" + Paths::ToUtf8(targetDir) + "'";
        return false;
    }
#ifdef _WIN32
    const std::wstring args = L"/select,\"" + targetDir.wstring() + L"\"";
    const HINSTANCE launch = ShellExecuteW(nullptr, L"open", L"explorer.exe",
                                           args.c_str(), nullptr, SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(launch) <= 32)
    {
        error = "Windows could not open the build output folder";
        return false;
    }
    return true;
#else
    (void)error;
    return true;
#endif
}

void BuildSystem::StartBuild(const fs::path& projectRoot,
                             const BuildSettings& settings)
{
    if (m_Running.load())
        return;
    JoinWorker();
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        m_Result = BuildResult{};
        m_Progress = BuildProgress{};
        m_Progress.Running = true;
        m_Progress.Stage = "Starting build";
    }
    m_Finished = false;
    m_Running = true;
    const fs::path root = fs::absolute(projectRoot).lexically_normal();
    m_Worker = std::thread([this, root, settings]() {
        BuildResult local;
        try
        {
            BuildGame(root, settings, local,
                      [this](float fraction, const std::string& stage) {
                          std::lock_guard<std::mutex> lock(m_Mutex);
                          m_Progress.Fraction = fraction;
                          m_Progress.Stage = stage;
                      });
        }
        catch (const std::exception& e)
        {
            local.Success = false;
            local.Error = std::string("Build worker failed: ") + e.what();
        }
        catch (...)
        {
            local.Success = false;
            local.Error = "Build worker failed with an unknown error";
        }
        {
            std::lock_guard<std::mutex> lock(m_Mutex);
            m_Result = std::move(local);
            m_Progress.Fraction = m_Result.Success ? 1.0f : m_Progress.Fraction;
            m_Progress.Stage = m_Result.Success ? "Build complete" : "Build failed";
            m_Progress.Running = false;
        }
        m_Running = false;
        m_Finished = true;
    });
}

BuildProgress BuildSystem::GetProgress() const
{
    std::lock_guard<std::mutex> lock(m_Mutex);
    return m_Progress;
}

bool BuildSystem::TakeCompletedResult(BuildResult& out)
{
    if (!m_Finished.exchange(false))
        return false;
    JoinWorker();
    std::lock_guard<std::mutex> lock(m_Mutex);
    out = m_Result;
    return true;
}

} // namespace Binax
