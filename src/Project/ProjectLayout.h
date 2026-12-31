#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace Binax::ProjectLayout
{
// The clean editor layout written for new projects and whenever User/<layout>.ini
// does not exist yet.
std::string DefaultIni();

// Removes transient ImGui windows from serialized settings.  The filter is
// applied both when an old file is loaded and before every write, so disabling
// ImGuiWindowFlags_NoSavedSettings on a window can never pollute the layout.
std::string FilterIni(std::string_view ini);

// Creates the default file when missing and removes transient sections from an
// existing file.  Returns false only for I/O errors or a missing file that
// could not be created.
bool PrepareFile(const std::filesystem::path& path, std::string& error);

// Filters settings and publishes them atomically.
bool SaveFiltered(const std::filesystem::path& path,
                  std::string_view settings,
                  std::string& error);
}
