#include "Utils/PlatformDialogs.h"

#include "Utils/Paths.h"

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#  include <commdlg.h>
#  include <shlobj.h>
#  include <shellapi.h>
#else
#  include <cstdio>
#  include <cstdlib>
#  include <string>
#endif

namespace Binax::Platform
{
#ifdef _WIN32
namespace
{
std::wstring DirOf(const std::filesystem::path& path)
{
    std::error_code ec;
    if (path.empty())
        return {};
    if (std::filesystem::is_directory(path, ec) && !ec)
        return path.wstring();
    return path.parent_path().wstring();
}
} // namespace

bool SelectProjectFile(const std::string& title,
                       const std::filesystem::path& startDirectory,
                       std::filesystem::path& out)
{
    wchar_t buffer[32768] = {};
    const std::wstring initial = DirOf(startDirectory);
    const std::wstring windowTitle = Paths::FromUtf8(title).wstring();
    OPENFILENAMEW dialog = {};
    dialog.lStructSize = sizeof(dialog);
    dialog.lpstrFilter =
        L"Binax Project (*.bxproj)\0*.bxproj\0All Files (*.*)\0*.*\0";
    dialog.lpstrFile = buffer;
    dialog.nMaxFile = static_cast<DWORD>(std::size(buffer));
    dialog.lpstrTitle = windowTitle.c_str();
    dialog.lpstrInitialDir = initial.empty() ? nullptr : initial.c_str();
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR |
                   OFN_HIDEREADONLY;
    if (!GetOpenFileNameW(&dialog))
        return false;
    out = std::filesystem::path(buffer);
    return !out.empty();
}

bool SelectIconFile(const std::string& title,
                    const std::filesystem::path& startDirectory,
                    std::filesystem::path& out)
{
    wchar_t buffer[32768] = {};
    const std::wstring initial = DirOf(startDirectory);
    const std::wstring windowTitle = Paths::FromUtf8(title).wstring();
    OPENFILENAMEW dialog = {};
    dialog.lStructSize = sizeof(dialog);
    dialog.lpstrFilter =
        L"Icon (*.ico)\0*.ico\0All Files (*.*)\0*.*\0";
    dialog.lpstrFile = buffer;
    dialog.nMaxFile = static_cast<DWORD>(std::size(buffer));
    dialog.lpstrTitle = windowTitle.c_str();
    dialog.lpstrInitialDir = initial.empty() ? nullptr : initial.c_str();
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR |
                   OFN_HIDEREADONLY;
    if (!GetOpenFileNameW(&dialog))
        return false;
    out = std::filesystem::path(buffer);
    return !out.empty();
}

bool SelectDirectory(const std::string& title,
                     const std::filesystem::path& startDirectory,
                     std::filesystem::path& out)
{
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool comOwned = SUCCEEDED(com);
    const std::wstring initial = DirOf(startDirectory);
    const std::wstring windowTitle = Paths::FromUtf8(title).wstring();
    BROWSEINFOW browse = {};
    browse.hwndOwner = nullptr;
    browse.lpszTitle = windowTitle.c_str();
    browse.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE | BIF_EDITBOX;
    browse.lpfn = nullptr;
    browse.lParam = 0;
    browse.iImage = 0;
    PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&browse);
    if (!pidl)
    {
        if (comOwned)
            CoUninitialize();
        return false;
    }
    wchar_t buffer[32768] = {};
    const bool ok = SHGetPathFromIDListW(pidl, buffer) != FALSE;
    CoTaskMemFree(pidl);
    if (comOwned)
        CoUninitialize();
    if (!ok)
        return false;
    out = std::filesystem::path(buffer);
    return !out.empty();
}

void RevealInFileManager(const std::filesystem::path& path)
{
    std::error_code ec;
    const std::filesystem::path target =
        std::filesystem::is_directory(path, ec) && !ec ? path : path.parent_path();
    if (target.empty())
        return;
    ShellExecuteW(nullptr, L"open", target.wstring().c_str(), nullptr,
                  nullptr, SW_SHOWNORMAL);
}

#else
namespace
{
std::string Quote(const std::string& value)
{
    std::string out = "'";
    for (char c : value)
    {
        if (c == '\'')
            out += "'\\''";
        else
            out += c;
    }
    out += "'";
    return out;
}

bool RunPicker(const std::string& command, std::filesystem::path& out)
{
    FILE* pipe = popen((command + " 2>/dev/null").c_str(), "r");
    if (!pipe)
        return false;
    char buffer[4096] = {};
    std::string text;
    while (std::fgets(buffer, sizeof(buffer), pipe))
        text += buffer;
    const int status = pclose(pipe);
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r'))
        text.pop_back();
    if (status != 0 || text.empty())
        return false;
    out = Paths::FromUtf8(text);
    return true;
}

bool HasCommand(const char* command)
{
    const std::string probe = std::string("command -v ") + command +
                              " >/dev/null 2>&1";
    return std::system(probe.c_str()) == 0;
}
} // namespace

bool SelectProjectFile(const std::string& title,
                       const std::filesystem::path& startDirectory,
                       std::filesystem::path& out)
{
    const std::string start = Paths::ToUtf8(startDirectory);
    if (HasCommand("zenity"))
    {
        return RunPicker("zenity --file-selection --title=" + Quote(title) +
                             " --filename=" + Quote(start + "/") +
                             " --file-filter=" + Quote("Binax Project (*.bxproj) | *.bxproj"),
                         out);
    }
    if (HasCommand("kdialog"))
    {
        return RunPicker("kdialog --title " + Quote(title) +
                             " --getopenfilename " + Quote(start) +
                             " '*.bxproj|Binax Project (*.bxproj)'",
                         out);
    }
    return false;
}

bool SelectIconFile(const std::string& title,
                    const std::filesystem::path& startDirectory,
                    std::filesystem::path& out)
{
    const std::string start = Paths::ToUtf8(startDirectory);
    if (HasCommand("zenity"))
    {
        return RunPicker("zenity --file-selection --title=" + Quote(title) +
                             " --filename=" + Quote(start + "/") +
                             " --file-filter=" + Quote("Icon (*.ico) | *.ico"),
                         out);
    }
    if (HasCommand("kdialog"))
    {
        return RunPicker("kdialog --title " + Quote(title) +
                             " --getopenfilename " + Quote(start) +
                             " '*.ico|Icon (*.ico)'",
                         out);
    }
    return false;
}

bool SelectDirectory(const std::string& title,
                     const std::filesystem::path& startDirectory,
                     std::filesystem::path& out)
{
    const std::string start = Paths::ToUtf8(startDirectory);
    if (HasCommand("zenity"))
    {
        return RunPicker("zenity --file-selection --directory --title=" +
                             Quote(title) + " --filename=" + Quote(start + "/"),
                         out);
    }
    if (HasCommand("kdialog"))
    {
        return RunPicker("kdialog --title " + Quote(title) +
                             " --getexistingdirectory " + Quote(start),
                         out);
    }
    return false;
}

void RevealInFileManager(const std::filesystem::path& path)
{
    const std::filesystem::path target = std::filesystem::is_directory(path)
                                             ? path
                                             : path.parent_path();
    if (target.empty())
        return;
    const std::string command = "xdg-open " + Quote(Paths::ToUtf8(target)) +
                                " >/dev/null 2>&1 &";
    (void)std::system(command.c_str());
}
#endif
} // namespace Binax::Platform
