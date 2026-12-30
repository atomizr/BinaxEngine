#pragma once

#include <string>

namespace Binax {

struct AssetInfo;
struct AssetMeta;

// Draws the project asset pipeline window: asset list, GUID/source details,
// import settings, dependency editor, reimport actions and diagnostic history.
void DrawAssetPipelinePanel(bool* open);

// Import-settings editor shared by the Asset Pipeline window and the
// Inspector when an importable asset is selected in the Asset Browser.
void DrawAssetImportSettingsControls(const AssetInfo& info, AssetMeta& meta,
                                     std::string& message, bool& failed);

} // namespace Binax
