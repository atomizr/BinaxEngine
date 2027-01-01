// Thin player template.  This file intentionally contains no engine, ImGui or
// Assimp code: it only locates BinaxRuntime.dll and the adjacent .bxpack, then
// calls the stable C entry point through GetProcAddress.

#include "Runtime/BinaxRuntimeAPI.h"

#include <cstring>
#include <cwctype>
#include <filesystem>
#include <string>
#include <vector>

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#  include <shellapi.h>
#else
#  include <dlfcn.h>
#  include <unistd.h>
#  include <limits.h>
#endif

namespace
{
using RunPlayerFn = int (*)(const BinaxPlayerLaunchArgs*);

std::string ToUtf8(const std::filesystem::path& path)
{
    const auto text = path.u8string();
    return std::string(reinterpret_cast<const char*>(text.data()), text.size());
}

std::filesystem::path ExecutablePath()
{
#ifdef _WIN32
    std::wstring buffer(32768, L'\0');
    const DWORD size = GetModuleFileNameW(nullptr, buffer.data(),
                                          static_cast<DWORD>(buffer.size()));
    if (size == 0 || size >= buffer.size())
        return {};
    buffer.resize(size);
    return std::filesystem::path(buffer);
#else
    char buffer[PATH_MAX]{};
    const ssize_t size = readlink("/proc/self/exe", buffer, sizeof(buffer) - 1);
    if (size <= 0)
        return {};
    return std::filesystem::path(std::string(buffer, static_cast<size_t>(size)));
#endif
}

void ReportError(const std::wstring& message)
{
#ifdef _WIN32
    MessageBoxW(nullptr, message.c_str(), L"Binax", MB_OK | MB_ICONERROR);
#else
    (void)message;
#endif
}

bool HasExtension(const std::filesystem::path& path, const wchar_t* extension)
{
    std::wstring ext = path.extension().wstring();
    for (wchar_t& c : ext)
        c = static_cast<wchar_t>(towlower(c));
    return ext == extension;
}

std::filesystem::path LocatePack(const std::filesystem::path& exeDir,
                                 const std::filesystem::path& exePath,
                                 const std::filesystem::path& requested)
{
    std::error_code ec;
    if (!requested.empty())
    {
        auto absolute = std::filesystem::absolute(requested, ec);
        return (ec ? requested : absolute).lexically_normal();
    }

    const std::filesystem::path named = exeDir / (exePath.stem().wstring() + L".bxpack");
    if (std::filesystem::is_regular_file(named, ec) && !ec)
        return named;

    std::vector<std::filesystem::path> packs;
    ec.clear();
    for (const auto& entry : std::filesystem::directory_iterator(
             exeDir, std::filesystem::directory_options::skip_permission_denied, ec))
    {
        if (ec)
            break;
        if (entry.is_regular_file(ec) && !ec && HasExtension(entry.path(), L".bxpack"))
            packs.push_back(entry.path());
    }
    if (packs.size() == 1)
        return packs.front();
    return {};
}

std::filesystem::path LocateRuntime(const std::filesystem::path& exeDir)
{
#ifdef _WIN32
    return exeDir / L"BinaxRuntime.dll";
#elif defined(__APPLE__)
    return exeDir / L"libBinaxRuntime.dylib";
#else
    return exeDir / L"libBinaxRuntime.so";
#endif
}
} // namespace

int RunLauncher(const std::filesystem::path& exePath,
                const std::vector<std::filesystem::path>& arguments)
{
    std::filesystem::path requestedPack;
    for (size_t i = 0; i < arguments.size(); ++i)
    {
        const std::wstring& arg = arguments[i].wstring();
        if (arg == L"--game" || arg == L"--pack")
        {
            if (i + 1 < arguments.size())
                requestedPack = arguments[++i];
        }
        else if (arg.rfind(L"--game=", 0) == 0)
            requestedPack = std::filesystem::path(arg.substr(7));
        else if (arg.rfind(L"--pack=", 0) == 0)
            requestedPack = std::filesystem::path(arg.substr(7));
    }

    const std::filesystem::path exeDir = exePath.parent_path();
    const std::filesystem::path pack = LocatePack(exeDir, exePath, requestedPack);
    if (pack.empty())
    {
        ReportError(L"Не найден .bxpack рядом с игрой. Укажите его через --game <file.bxpack>.");
        return 2;
    }
    std::error_code ec;
    if (!std::filesystem::is_regular_file(pack, ec) || ec)
    {
        ReportError(L"Файл игры не найден: " + pack.wstring());
        return 2;
    }

    const std::filesystem::path runtimePath = LocateRuntime(exeDir);
#ifdef _WIN32
    HMODULE module = LoadLibraryW(runtimePath.c_str());
    if (!module)
    {
        ReportError(L"Не удалось загрузить " + runtimePath.wstring() +
                    L" (код " + std::to_wstring(GetLastError()) + L").");
        return 3;
    }
    const auto runPlayer =
        reinterpret_cast<RunPlayerFn>(GetProcAddress(module, "BinaxRunPlayer"));
    if (!runPlayer)
    {
        ReportError(L"BinaxRuntime.dll не экспортирует BinaxRunPlayer.");
        FreeLibrary(module);
        return 3;
    }
#else
    void* module = dlopen(runtimePath.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!module)
    {
        ReportError(L"Не удалось загрузить " + runtimePath.wstring());
        return 3;
    }
    const auto runPlayer = reinterpret_cast<RunPlayerFn>(dlsym(module, "BinaxRunPlayer"));
    if (!runPlayer)
    {
        dlclose(module);
        return 3;
    }
#endif

    const std::string packUtf8 = ToUtf8(pack);
    const std::string exeUtf8 = ToUtf8(exePath);
    BinaxPlayerLaunchArgs args{};
    args.packPathUtf8 = packUtf8.c_str();
    args.executablePathUtf8 = exeUtf8.c_str();
    args.reserved = 0;
    const int result = runPlayer(&args);
#ifdef _WIN32
    FreeLibrary(module);
#else
    dlclose(module);
#endif
    return result;
}

#ifdef _WIN32
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv)
        return 2;
    std::vector<std::filesystem::path> arguments;
    arguments.reserve(argc > 1 ? static_cast<size_t>(argc - 1) : 0);
    for (int i = 1; i < argc; ++i)
        arguments.emplace_back(argv[i]);
    LocalFree(argv);
    const std::filesystem::path exePath = ExecutablePath();
    if (exePath.empty())
        return 2;
    return RunLauncher(exePath, arguments);
}
#else
int main(int argc, char** argv)
{
    std::vector<std::filesystem::path> arguments;
    for (int i = 1; i < argc; ++i)
        arguments.emplace_back(std::filesystem::u8path(argv[i]));
    const std::filesystem::path exePath = ExecutablePath();
    if (exePath.empty())
        return 2;
    return RunLauncher(exePath, arguments);
}
#endif
