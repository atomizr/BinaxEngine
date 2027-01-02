#pragma once

#include <filesystem>
#include <string>

namespace Binax::Platform
{
// Native OS dialogs.  They return false when the user cancels or when no
// supported dialog backend is available on the current Linux desktop.
bool SelectProjectFile(const std::string& title,
                       const std::filesystem::path& startDirectory,
                       std::filesystem::path& out);

bool SelectIconFile(const std::string& title,
                    const std::filesystem::path& startDirectory,
                    std::filesystem::path& out);

bool SelectDirectory(const std::string& title,
                     const std::filesystem::path& startDirectory,
                     std::filesystem::path& out);

void RevealInFileManager(const std::filesystem::path& path);
}
