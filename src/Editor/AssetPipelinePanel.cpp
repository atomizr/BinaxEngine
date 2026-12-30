#include "Editor/AssetPipelinePanel.h"

#include "Assets/AssetSystem.h"
#include "Utils/Log.h"
#include "Utils/Paths.h"

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <string>
#include <vector>

namespace Binax {

namespace {

const char* StateName(AssetState state)
{
    switch (state)
    {
    case AssetState::Unloaded: return "Unloaded";
    case AssetState::Queued: return "Queued";
    case AssetState::Loading: return "Loading";
    case AssetState::WaitingDependencies: return "Waiting deps";
    case AssetState::Ready: return "Ready";
    case AssetState::Failed: return "Failed";
    default: return "?";
    }
}

ImVec4 StateColor(AssetState state)
{
    switch (state)
    {
    case AssetState::Ready: return ImVec4(0.50f, 0.86f, 0.60f, 1.0f);
    case AssetState::Failed: return ImVec4(1.00f, 0.46f, 0.42f, 1.0f);
    case AssetState::Queued:
    case AssetState::Loading:
    case AssetState::WaitingDependencies: return ImVec4(0.96f, 0.76f, 0.40f, 1.0f);
    default: return ImVec4(0.62f, 0.66f, 0.73f, 1.0f);
    }
}

const char* WrapLabel(TextureWrap wrap)
{
    switch (wrap)
    {
    case TextureWrap::Clamp: return "Clamp";
    case TextureWrap::Mirror: return "Mirror";
    default: return "Repeat";
    }
}

bool WrapCombo(const char* label, TextureWrap& value)
{
    int current = static_cast<int>(value);
    const char* items[] = {"Repeat", "Clamp", "Mirror"};
    if (!ImGui::Combo(label, &current, items, 3))
        return false;
    value = static_cast<TextureWrap>(current);
    return true;
}

void ErrorBlock(const AssetError& error)
{
    if (!error.IsValid())
        return;
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.50f, 0.46f, 1.0f));
    ImGui::TextWrapped("[%s] %s: %s", error.code.c_str(), error.stage.c_str(),
                       error.message.c_str());
    ImGui::PopStyleColor();
    if (!error.hint.empty())
    {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.93f, 0.78f, 0.50f, 1.0f));
        ImGui::TextWrapped("Hint: %s", error.hint.c_str());
        ImGui::PopStyleColor();
    }
}

} // namespace

void DrawAssetImportSettingsControls(const AssetInfo& info, AssetMeta& meta,
                                     std::string& message, bool& failed)
{
    AssetSystem& system = AssetSystem::Get();

    if (info.asset.type == AssetType::Texture)
    {
        TextureImportSettings settings = meta.texture;
        bool changed = false;
        changed |= ImGui::Checkbox("sRGB colour space", &settings.sRGB);
        changed |= ImGui::Checkbox("Flip Y on import", &settings.flipY);
        changed |= ImGui::Checkbox("Generate mipmaps", &settings.generateMipmaps);
        ImGui::SetNextItemWidth(140.0f);
        changed |= ImGui::InputInt("Max size (0 = source)", &settings.maxSize, 256, 1024);
        settings.maxSize = std::clamp(settings.maxSize, 0, 32768);
        changed |= WrapCombo("Wrap U", settings.wrapU);
        changed |= WrapCombo("Wrap V", settings.wrapV);
        int filter = settings.filter == TextureFilter::Nearest ? 1 : 0;
        if (ImGui::Combo("Filter", &filter, "Linear\0Nearest\0"))
        {
            settings.filter = filter == 0 ? TextureFilter::Linear : TextureFilter::Nearest;
            changed = true;
        }
        ImGui::TextDisabled("Settings are stored in %s", AssetMeta::MetaPathFor(
            Paths::FromUtf8(info.asset.source)).filename().string().c_str());
        if (ImGui::Button("Apply settings and reimport"))
        {
            std::string error;
            failed = !system.SetTextureSettings(info.asset.guid, settings, error);
            message = failed ? error : "Texture settings saved; reimport queued.";
        }
        (void)changed;
    }
    else if (info.asset.type == AssetType::Model)
    {
        ModelImportSettings settings = meta.model;
        bool changed = false;
        ImGui::SetNextItemWidth(140.0f);
        changed |= ImGui::DragFloat("Uniform scale", &settings.scale, 0.01f, 0.001f, 100000.0f, "%.4f");
        changed |= ImGui::Checkbox("Triangulate", &settings.triangulate);
        changed |= ImGui::Checkbox("Generate smooth normals", &settings.generateNormals);
        changed |= ImGui::Checkbox("Calculate tangents", &settings.generateTangents);
        changed |= ImGui::Checkbox("Join identical vertices", &settings.joinIdenticalVertices);
        changed |= ImGui::Checkbox("Limit bone weights (4/vertex)", &settings.limitBoneWeights);
        changed |= ImGui::Checkbox("Import animations", &settings.importAnimations);
        changed |= ImGui::Checkbox("Import skeleton / skin", &settings.importSkeleton);
        if (ImGui::Button("Apply settings and reimport"))
        {
            std::string error;
            failed = !system.SetModelSettings(info.asset.guid, settings, error);
            message = failed ? error : "Model settings saved; reimport queued.";
        }
        (void)changed;
    }
    else if (info.asset.type == AssetType::Audio)
    {
        AudioImportSettings settings = meta.audio;
        bool changed = false;
        ImGui::SetNextItemWidth(140.0f);
        changed |= ImGui::DragFloat("Gain", &settings.gain, 0.02f, 0.0f, 16.0f, "%.2f");
        ImGui::SetNextItemWidth(140.0f);
        changed |= ImGui::DragFloat("Pitch", &settings.pitch, 0.01f, 0.05f, 8.0f, "%.2f");
        changed |= ImGui::Checkbox("Loop", &settings.loop);
        changed |= ImGui::Checkbox("Stream instead of decode", &settings.stream);
        if (ImGui::Button("Apply settings and reimport"))
        {
            std::string error;
            failed = !system.SetAudioSettings(info.asset.guid, settings, error);
            message = failed ? error : "Audio settings saved; reimport queued.";
        }
        ImGui::TextDisabled("Gain/pitch/loop/stream are exposed on AudioAsset::settings.");
        (void)changed;
    }
    else
    {
        ImGui::TextDisabled("This asset type has no import settings; it is cached as raw data.");
    }
}

void DrawAssetPipelinePanel(bool* open)
{
    if (!open || !*open)
        return;
    AssetSystem& system = AssetSystem::Get();
    if (!ImGui::Begin("Asset Pipeline", open, ImGuiWindowFlags_NoCollapse))
    {
        ImGui::End();
        return;
    }
    if (!system.HasProject())
    {
        ImGui::TextWrapped("No .bxproj project is open. The engine creates or opens "
                           "binax.bxproj in the executable/workspace directory at startup.");
        ImGui::End();
        return;
    }

    static std::string selectedGuid;
    static char filter[96] = {};
    static std::string actionMessage;
    static bool actionFailed = false;

    const AssetProject& project = system.GetProject();
    const AssetStats stats = system.GetStats();
    ImGui::Text("Project: %s", project.GetName().c_str());
    ImGui::TextDisabled("%s", Paths::ToUtf8(project.GetFilePath()).c_str());
    ImGui::Text("Assets %u  |  Ready %u  |  In flight %u  |  Failed %u  |  Cache hit/miss %llu/%llu",
                stats.known, stats.loaded, stats.queued + stats.loading + stats.waiting,
                stats.failed, static_cast<unsigned long long>(stats.cacheHits),
                static_cast<unsigned long long>(stats.cacheMisses));
    ImGui::TextDisabled("Reimports %llu  |  Hot reloads %llu  |  Resource reuses %llu  |  Cache written %.1f KiB",
                        static_cast<unsigned long long>(stats.reimports),
                        static_cast<unsigned long long>(stats.hotReloads),
                        static_cast<unsigned long long>(stats.resourceReuses),
                        static_cast<double>(stats.cacheBytesWritten) / 1024.0);

    if (ImGui::Button("Rescan resources"))
    {
        std::string error;
        actionFailed = !system.RefreshProject(error);
        actionMessage = actionFailed ? error : "Project scan complete.";
    }
    ImGui::SameLine();
    if (ImGui::Button("Save .bxproj"))
    {
        std::string error;
        actionFailed = !system.SaveProject(error);
        actionMessage = actionFailed ? error : "Project saved.";
    }
    ImGui::SameLine();
    if (ImGui::Button("Reimport all"))
    {
        const uint32_t count = system.ReimportAll(true);
        actionFailed = count == 0;
        actionMessage = count == 0 ? "Nothing was scheduled for reimport."
                                   : "Scheduled " + std::to_string(count) + " asset(s) for reimport.";
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(220.0f);
    ImGui::InputTextWithHint("##AssetPipelineFilter", "Filter by source or GUID...",
                             filter, IM_ARRAYSIZE(filter));
    if (!actionMessage.empty())
    {
        ImGui::PushStyleColor(ImGuiCol_Text, actionFailed
            ? ImVec4(1.0f, 0.46f, 0.42f, 1.0f) : ImVec4(0.55f, 0.84f, 0.64f, 1.0f));
        ImGui::TextWrapped("%s", actionMessage.c_str());
        ImGui::PopStyleColor();
    }
    ImGui::Separator();

    const std::vector<AssetInfo> infos = system.GetAssetInfos();
    std::string filterLower = filter;
    std::transform(filterLower.begin(), filterLower.end(), filterLower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    auto matches = [&](const AssetInfo& info) {
        if (filterLower.empty())
            return true;
        std::string haystack = info.asset.source + " " + info.asset.guid +
                               " " + AssetTypeName(info.asset.type);
        std::transform(haystack.begin(), haystack.end(), haystack.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return haystack.find(filterLower) != std::string::npos;
    };

    const float leftWidth = 430.0f;
    ImGui::BeginChild("##AssetPipelineList", ImVec2(leftWidth, 0.0f), true);
    if (ImGui::BeginTable("##AssetPipelineTable", 3,
                          ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_RowBg |
                          ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp))
    {
        ImGui::TableSetupColumn("Source", ImGuiTableColumnFlags_WidthStretch, 3.4f);
        ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthFixed, 68.0f);
        ImGui::TableSetupColumn("State", ImGuiTableColumnFlags_WidthFixed, 88.0f);
        ImGui::TableHeadersRow();
        for (const AssetInfo& info : infos)
        {
            if (!matches(info))
                continue;
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            const bool selected = info.asset.guid == selectedGuid;
            ImGui::PushID(info.asset.guid.c_str());
            if (ImGui::Selectable(info.asset.source.c_str(), selected,
                                  ImGuiSelectableFlags_SpanAllColumns |
                                  ImGuiSelectableFlags_AllowItemOverlap))
                selectedGuid = info.asset.guid;
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s\n%s", info.asset.guid.c_str(), info.asset.source.c_str());
            ImGui::PopID();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(AssetTypeName(info.asset.type));
            ImGui::TableNextColumn();
            ImGui::PushStyleColor(ImGuiCol_Text, StateColor(info.state));
            ImGui::TextUnformatted(StateName(info.state));
            ImGui::PopStyleColor();
        }
        ImGui::EndTable();
    }
    ImGui::EndChild();

    ImGui::SameLine();
    ImGui::BeginChild("##AssetPipelineDetails", ImVec2(0.0f, 0.0f), true);
    auto selectedIt = std::find_if(infos.begin(), infos.end(), [&](const AssetInfo& info) {
        return info.asset.guid == selectedGuid;
    });
    if (selectedIt == infos.end())
    {
        ImGui::TextDisabled("Select an asset on the left to inspect its metadata.");
    }
    else
    {
        const AssetInfo info = *selectedIt;
        ImGui::TextWrapped("%s", info.asset.source.c_str());
        ImGui::TextDisabled("GUID  %s", info.asset.guid.c_str());
        ImGui::SameLine();
        if (ImGui::SmallButton("Copy GUID"))
            ImGui::SetClipboardText(info.asset.guid.c_str());
        ImGui::PushStyleColor(ImGuiCol_Text, StateColor(info.state));
        ImGui::Text("State: %s", StateName(info.state));
        ImGui::PopStyleColor();
        if (info.hasResource)
        {
            ImGui::Text("Revision %llu  |  %s  |  %.2f ms",
                        static_cast<unsigned long long>(info.revision),
                        info.fromCache ? "import cache" : "worker import",
                        info.lastImportMilliseconds);
            ImGui::TextDisabled("Content hash  %016llx",
                                static_cast<unsigned long long>(info.contentHash));
            if (info.asset.type == AssetType::Texture)
                ImGui::Text("Decoded  %d x %d", info.width, info.height);
            else if (info.asset.type == AssetType::Model)
                ImGui::Text("Model  %u mesh(es), %u vertices, %u indices",
                            info.meshCount, info.vertexCount, info.indexCount);
        }
        if (info.lastError.IsValid())
            ErrorBlock(info.lastError);

        if (ImGui::Button("Load async"))
        {
            system.RequestLoad(info.asset.guid);
            actionMessage = "Queued asynchronous load for " + info.asset.source;
            actionFailed = false;
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Returns immediately. Completion is finalized on the next AssetSystem::Tick.");
        ImGui::SameLine();
        if (ImGui::Button("Reimport"))
        {
            actionFailed = !system.Reimport(info.asset.guid, true);
            actionMessage = actionFailed ? "Reimport could not be scheduled (already in flight?)."
                                         : "Reimport queued; disk cache bypassed.";
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Bypasses the import cache and reimports this asset and its dependents.");

        AssetMeta meta;
        if (ImGui::BeginTabBar("##AssetPipelineTabs"))
        {
            if (ImGui::BeginTabItem("Import settings"))
            {
                if (!info.metaValid || !system.GetMeta(info.asset.guid, meta))
                {
                    ImGui::TextWrapped("Metadata is unavailable. Fix the .bxmeta sidecar first.");
                }
                else
                {
                    DrawAssetImportSettingsControls(info, meta, actionMessage,
                                                   actionFailed);
                }
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Dependencies"))
            {
                ImGui::TextDisabled("Resources are loaded before this asset. Changes are saved to .bxmeta.");
                std::vector<AssetGuid> dependencies = info.dependencies;
                bool remove = false;
                AssetGuid removeGuid;
                for (size_t i = 0; i < dependencies.size(); ++i)
                {
                    const AssetGuid& dependency = dependencies[i];
                    const ProjectAsset* depAsset = project.FindAsset(dependency);
                    ImGui::PushID(static_cast<int>(i));
                    ImGui::TextWrapped("%s", depAsset ? depAsset->source.c_str() : "<missing asset>");
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Remove"))
                    {
                        remove = true;
                        removeGuid = dependency;
                    }
                    ImGui::PopID();
                }
                if (dependencies.empty())
                    ImGui::TextDisabled("No explicit dependencies.");
                if (remove)
                {
                    dependencies.erase(std::remove(dependencies.begin(), dependencies.end(), removeGuid),
                                       dependencies.end());
                    std::string error;
                    actionFailed = !system.SetDependencies(info.asset.guid, dependencies, error);
                    actionMessage = actionFailed ? error : "Dependency removed.";
                }

                ImGui::SetNextItemWidth(260.0f);
                if (ImGui::BeginCombo("##AddAssetDependency", "Add dependency..."))
                {
                    for (const AssetInfo& candidate : infos)
                    {
                        if (candidate.asset.guid == info.asset.guid ||
                            std::find(dependencies.begin(), dependencies.end(),
                                      candidate.asset.guid) != dependencies.end())
                            continue;
                        ImGui::PushID(candidate.asset.guid.c_str());
                        if (ImGui::Selectable(candidate.asset.source.c_str()))
                        {
                            dependencies.push_back(candidate.asset.guid);
                            std::string error;
                            actionFailed = !system.SetDependencies(info.asset.guid, dependencies, error);
                            actionMessage = actionFailed ? error : "Dependency added.";
                        }
                        ImGui::PopID();
                    }
                    ImGui::EndCombo();
                }
                const std::vector<AssetGuid> knownDependents = system.GetDependents(info.asset.guid);
                if (!knownDependents.empty())
                {
                    ImGui::Separator();
                    ImGui::TextDisabled("Reimported after this asset:");
                    for (const AssetGuid& dependent : knownDependents)
                    {
                        const ProjectAsset* depAsset = project.FindAsset(dependent);
                        ImGui::BulletText("%s", depAsset ? depAsset->source.c_str() : dependent.c_str());
                    }
                }
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
    }
    ImGui::EndChild();

    const std::vector<AssetError> errors = system.GetRecentErrors();
    if (!errors.empty() && ImGui::CollapsingHeader("Recent asset errors", ImGuiTreeNodeFlags_DefaultOpen))
    {
        const size_t shown = std::min<size_t>(errors.size(), 8);
        for (size_t i = 0; i < shown; ++i)
        {
            const AssetError& error = errors[i];
            ImGui::PushID(static_cast<int>(i));
            ImGui::TextDisabled("%s", error.source.empty() ? error.guid.c_str() : error.source.c_str());
            ErrorBlock(error);
            ImGui::PopID();
        }
    }
    ImGui::End();
}

} // namespace Binax
