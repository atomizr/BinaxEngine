#include "Assets/AssetProject.h"

#include "Utils/Paths.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <set>

namespace Binax {

namespace {

namespace fs = std::filesystem;

bool IsSafeRelativeSource(const std::string& source)
{
    if (source.empty() || source.find('\\') != std::string::npos)
        return false;
    const fs::path p = Paths::FromUtf8(source);
    if (p.is_absolute() || p.has_root_name() || p.has_root_directory())
        return false;
    for (const auto& part : p)
        if (part == "..")
            return false;
    return true;
}

bool IsScannedSourceExtension(std::string_view extension)
{
    static const std::set<std::string> extensions = {
        ".png", ".jpg", ".jpeg", ".tga", ".bmp", ".psd", ".gif", ".hdr",
        ".pic", ".pnm", ".webp", ".tif", ".tiff", ".exr",
        ".fbx", ".obj", ".gltf", ".glb", ".dae", ".3ds", ".stl", ".ply",
        ".blend", ".x",
        ".wav", ".ogg", ".mp3", ".flac", ".aiff",
        ".bxmat", ".bxlvl", ".bxp", ".bxlod", ".bxinput",
        ".bxcfg", ".bxlua"
    };
    std::string ext(extension);
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return extensions.count(ext) != 0;
}

} // namespace

std::string AssetProject::SourceKey(const std::string& source)
{
    std::string key = source;
    std::replace(key.begin(), key.end(), '\\', '/');
    while (key.rfind("./", 0) == 0)
        key.erase(0, 2);
    key = Paths::FromUtf8(key).lexically_normal().generic_string();
    std::transform(key.begin(), key.end(), key.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return key;
}

bool AssetProject::Create(const fs::path& projectFile, const std::string& name,
                          std::string& error, const std::string& description)
{
    AssetProject project;
    project.m_Open = true;
    project.m_FilePath = fs::absolute(projectFile).lexically_normal();
    project.m_RootDir = project.m_FilePath.parent_path();
    project.m_Name = name.empty() ? project.m_RootDir.filename().string() : name;
    project.m_Description = description;
    project.m_Guid = GenerateAssetGuid();
    std::error_code ec;
    fs::create_directories(project.m_RootDir, ec);
    if (ec)
    {
        error = "cannot create project directory '" +
                Paths::ToUtf8(project.m_RootDir) + "': " + ec.message();
        return false;
    }
    return project.Save(error);
}

bool AssetProject::Load(const fs::path& projectFile, std::string& error)
{
    m_Open = false;
    m_Assets.clear();
    m_BySource.clear();

    std::ifstream file(Paths::FromUtf8(Paths::ToUtf8(projectFile)));
    if (!file.is_open())
    {
        error = "cannot open project file '" + Paths::ToUtf8(projectFile) + "'";
        return false;
    }
    nlohmann::json json;
    try
    {
        file >> json;
    }
    catch (const std::exception& e)
    {
        error = std::string("project JSON parse error: ") + e.what();
        return false;
    }
    if (!json.is_object() || json.value("format", std::string{}) != "bxproj")
    {
        error = "not a .bxproj document (format must be 'bxproj')";
        return false;
    }
    const int version = json.value("version", 0);
    if (version != 1)
    {
        error = "unsupported .bxproj version " + std::to_string(version) +
                " (this build supports version 1)";
        return false;
    }
    if (!json.contains("assets") || !json["assets"].is_object())
    {
        error = "project is missing the 'assets' GUID table";
        return false;
    }
    if (!json.contains("project") || !json["project"].is_object())
    {
        error = "project is missing the 'project' section";
        return false;
    }

    AssetProject parsed;
    const fs::path absolute = fs::absolute(projectFile).lexically_normal();
    parsed.m_FilePath = absolute;
    parsed.m_RootDir = absolute.parent_path();
    parsed.m_Name = json["project"].value("name", std::string("Untitled Project"));
    parsed.m_Description = json["project"].value("description", std::string{});
    parsed.m_Guid = json["project"].value("guid", std::string{});
    if (!IsValidAssetGuid(parsed.m_Guid))
        parsed.m_Guid = GenerateAssetGuid();

    auto safePath = [](const nlohmann::json& object, const char* key,
                       const std::string& fallback) {
        std::string value = object.value(key, fallback);
        std::replace(value.begin(), value.end(), '\\', '/');
        const fs::path check = Paths::FromUtf8(value);
        if (value.empty() || check.is_absolute() || check.has_root_name() ||
            check.has_root_directory())
            return fallback;
        for (const auto& part : check)
            if (part == "..")
                return fallback;
        return value;
    };
    if (json.contains("paths") && json["paths"].is_object())
    {
        const auto& paths = json["paths"];
        parsed.m_ImportCacheRelative =
            safePath(paths, "importCache", "Cache/Imported");
        parsed.m_AssetsRelative = safePath(paths, "assets", "Assets");
        parsed.m_ConfigRelative = safePath(paths, "config", "Config");
        parsed.m_CacheRelative = safePath(paths, "cache", "Cache");
        parsed.m_UserRelative = safePath(paths, "user", "User");
        parsed.m_BuildRelative = safePath(paths, "build", "Build");
        parsed.m_LayoutRelative =
            safePath(paths, "layout", parsed.m_UserRelative + "/layout.ini");
        parsed.m_LogRelative =
            safePath(paths, "log", parsed.m_UserRelative + "/editor.log");
    }
    if (json.contains("settings") && json["settings"].is_object())
    {
        parsed.m_HotReloadEnabled = json["settings"].value("hotReloadEnabled", true);
        parsed.m_HotReloadInterval =
            std::clamp(json["settings"].value("hotReloadIntervalSeconds", 1.0f),
                       0.1f, 60.0f);
    }
    if (parsed.m_AssetsRelative == "resources" ||
        parsed.m_ImportCacheRelative.rfind(".binax", 0) == 0)
    {
        error = "legacy project layout (resources/ / .binax/) is not loaded by "
                "the runtime; import the project through Binax Project Browser "
                "so ProjectMigration can convert it";
        return false;
    }
    {
        std::error_code layoutEc;
        if (!fs::is_directory(parsed.m_RootDir / Paths::FromUtf8(parsed.m_AssetsRelative),
                              layoutEc) &&
            fs::is_directory(parsed.m_RootDir / "resources", layoutEc))
        {
            error = "legacy project layout (resources/) is not loaded by the "
                    "runtime; import the project through Binax Project Browser";
            return false;
        }
    }

    for (const auto& [guid, assetJson] : json["assets"].items())
    {
        ProjectAsset asset;
        if (!parsed.ParseAsset(guid, assetJson, asset, error))
            return false;
        const std::string key = SourceKey(asset.source);
        if (parsed.m_BySource.count(key))
        {
            error = "duplicate project source '" + asset.source +
                    "' (GUIDs " + parsed.m_BySource[key] + " and " + guid + ")";
            return false;
        }
        parsed.m_BySource[key] = asset.guid;
        parsed.m_Assets[asset.guid] = std::move(asset);
    }
    parsed.m_Open = true;
    *this = std::move(parsed);
    return true;
}

bool AssetProject::ParseAsset(const AssetGuid& guid, const nlohmann::json& json,
                              ProjectAsset& out, std::string& error) const
{
    if (!IsValidAssetGuid(guid))
    {
        error = "project asset table contains invalid GUID '" + guid + "'";
        return false;
    }
    if (!json.is_object())
    {
        error = "project asset '" + guid + "' must be an object";
        return false;
    }
    const std::string source = json.value("source", std::string{});
    if (!IsSafeRelativeSource(source))
    {
        error = "asset '" + guid + "' has unsafe source path '" + source +
                "' (expected a project-relative path without '..' or backslashes)";
        return false;
    }
    const AssetType declared = AssetTypeFromName(json.value("type", std::string{}));
    const AssetType inferred = AssetTypeFromExtension(Paths::FromUtf8(source).extension().string());
    if (declared == AssetType::Unknown && inferred == AssetType::Unknown)
    {
        error = "asset '" + guid + "' has unknown type";
        return false;
    }
    out.guid = guid;
    out.source = Paths::FromUtf8(source).lexically_normal().generic_string();
    out.type = declared == AssetType::Unknown ? inferred : declared;
    return true;
}

bool AssetProject::Save(std::string& error) const
{
    if (!m_Open)
    {
        error = "no project is open";
        return false;
    }
    nlohmann::json assets = nlohmann::json::object();
    auto sorted = GetAssetsSortedBySource();
    for (const ProjectAsset& asset : sorted)
    {
        assets[asset.guid] = {
            {"type", AssetTypeName(asset.type)},
            {"source", asset.source}
        };
    }
    nlohmann::json json = {
        {"format", "bxproj"},
        {"version", 1},
        {"project", {
            {"name", m_Name},
            {"description", m_Description},
            {"guid", m_Guid}
        }},
        {"engine", {
            {"name", "BinaxEngine"},
            {"version", "1.0.0"}
        }},
        {"paths", {
            {"assets", m_AssetsRelative},
            {"config", m_ConfigRelative},
            {"cache", m_CacheRelative},
            {"user", m_UserRelative},
            {"build", m_BuildRelative},
            {"importCache", m_ImportCacheRelative},
            {"layout", m_LayoutRelative},
            {"log", m_LogRelative}
        }},
        {"settings", {
            {"hotReloadEnabled", m_HotReloadEnabled},
            {"hotReloadIntervalSeconds", m_HotReloadInterval}
        }},
        {"assets", std::move(assets)}
    };

    std::error_code ec;
    if (m_FilePath.has_parent_path())
        fs::create_directories(m_FilePath.parent_path(), ec);
    const fs::path temp = m_FilePath.string() + ".tmp";
    {
        std::ofstream file(temp, std::ios::trunc);
        if (!file.is_open())
        {
            error = "cannot write project file '" + Paths::ToUtf8(m_FilePath) + "'";
            return false;
        }
        file << json.dump(2) << '\n';
        file.flush();
        if (!file.good())
        {
            error = "failed while writing project file";
            return false;
        }
    }
    fs::remove(m_FilePath, ec);
    ec.clear();
    fs::rename(temp, m_FilePath, ec);
    if (ec)
    {
        fs::remove(temp, ec);
        error = "cannot publish project file: " + ec.message();
        return false;
    }
    return true;
}

fs::path AssetProject::GetCacheDir() const
{
    return (m_RootDir / Paths::FromUtf8(m_ImportCacheRelative)).lexically_normal();
}

fs::path AssetProject::GetAssetsDir() const
{
    return (m_RootDir / Paths::FromUtf8(m_AssetsRelative)).lexically_normal();
}

fs::path AssetProject::GetConfigDir() const
{
    return (m_RootDir / Paths::FromUtf8(m_ConfigRelative)).lexically_normal();
}

fs::path AssetProject::GetUserDir() const
{
    return (m_RootDir / Paths::FromUtf8(m_UserRelative)).lexically_normal();
}

fs::path AssetProject::GetBuildDir() const
{
    return (m_RootDir / Paths::FromUtf8(m_BuildRelative)).lexically_normal();
}

fs::path AssetProject::GetImportedCacheDir() const
{
    return GetCacheDir();
}

fs::path AssetProject::GetLayoutFile() const
{
    return (m_RootDir / Paths::FromUtf8(m_LayoutRelative)).lexically_normal();
}

fs::path AssetProject::GetLogFile() const
{
    return (m_RootDir / Paths::FromUtf8(m_LogRelative)).lexically_normal();
}

void AssetProject::SetHotReload(bool enabled, float intervalSeconds)
{
    m_HotReloadEnabled = enabled;
    m_HotReloadInterval = std::clamp(intervalSeconds, 0.1f, 60.0f);
}

std::vector<ProjectAsset> AssetProject::GetAssetsSortedBySource() const
{
    std::vector<ProjectAsset> result;
    result.reserve(m_Assets.size());
    for (const auto& [guid, asset] : m_Assets)
        result.push_back(asset);
    std::sort(result.begin(), result.end(), [](const ProjectAsset& a, const ProjectAsset& b) {
        if (a.source != b.source) return a.source < b.source;
        return a.guid < b.guid;
    });
    return result;
}

const ProjectAsset* AssetProject::FindAsset(const AssetGuid& guid) const
{
    auto it = m_Assets.find(guid);
    return it == m_Assets.end() ? nullptr : &it->second;
}

const ProjectAsset* AssetProject::FindBySource(const std::string& pathOrSource) const
{
    if (!m_Open || pathOrSource.empty())
        return nullptr;
    std::string source = pathOrSource;
    const fs::path asPath = Paths::FromUtf8(pathOrSource);
    if (asPath.is_absolute())
    {
        std::error_code ec;
        const fs::path rootCanon = fs::weakly_canonical(m_RootDir, ec);
        std::error_code ec2;
        const fs::path pathCanon = fs::weakly_canonical(asPath, ec2);
        if (!ec && !ec2)
        {
            const fs::path relative = pathCanon.lexically_relative(rootCanon);
            if (!relative.empty() && relative.native().rfind(fs::path("..").native(), 0) != 0)
                source = Paths::ToUtf8(relative);
        }
    }
    auto it = m_BySource.find(SourceKey(source));
    if (it == m_BySource.end())
        return nullptr;
    return FindAsset(it->second);
}

bool AssetProject::ResolveSourcePath(const AssetGuid& guid, fs::path& out) const
{
    const ProjectAsset* asset = FindAsset(guid);
    if (!asset)
        return false;
    out = (m_RootDir / Paths::FromUtf8(asset->source)).lexically_normal();
    return true;
}

std::string AssetProject::MakeRelativeSource(const fs::path& sourcePath) const
{
    std::error_code ec;
    fs::path absolute = sourcePath.is_absolute() ? sourcePath : m_RootDir / sourcePath;
    const fs::path rootCanon = fs::weakly_canonical(m_RootDir, ec);
    std::error_code ec2;
    const fs::path pathCanon = fs::weakly_canonical(absolute, ec2);
    if (!ec && !ec2)
    {
        fs::path relative = pathCanon.lexically_relative(rootCanon);
        if (!relative.empty() && relative.native().rfind(fs::path("..").native(), 0) != 0)
            return relative.lexically_normal().generic_string();
    }
    return absolute.lexically_normal().generic_string();
}

void AssetProject::RebuildSourceIndex()
{
    m_BySource.clear();
    for (const auto& [guid, asset] : m_Assets)
        m_BySource[SourceKey(asset.source)] = guid;
}

AssetGuid AssetProject::RegisterSource(const fs::path& sourcePath, AssetType type,
                                       std::string& error,
                                       bool* alreadyRegistered)
{
    if (alreadyRegistered) *alreadyRegistered = false;
    if (!m_Open)
    {
        error = "no project is open";
        return {};
    }
    const fs::path absolute = (sourcePath.is_absolute() ? sourcePath : m_RootDir / sourcePath)
                                  .lexically_normal();
    const std::string relative = MakeRelativeSource(absolute);
    if (!IsSafeRelativeSource(relative))
    {
        error = "asset source must be inside the project directory '" +
                Paths::ToUtf8(m_RootDir) + "'";
        return {};
    }
    if (type == AssetType::Unknown)
        type = AssetTypeFromExtension(Paths::FromUtf8(relative).extension().string());
    if (type == AssetType::Unknown)
    {
        error = "cannot infer asset type for '" + relative + "'";
        return {};
    }

    std::error_code ec;
    const fs::path metaPath = AssetMeta::MetaPathFor(absolute);
    const bool hasMeta = fs::exists(metaPath, ec) && !ec;
    AssetGuid guid;
    if (hasMeta)
    {
        AssetMeta meta;
        if (!AssetMeta::Load(metaPath, meta, error))
        {
            error = "invalid sidecar for '" + relative + "': " + error;
            return {};
        }
        if (meta.type != type)
        {
            error = "sidecar for '" + relative + "' declares type '" +
                    AssetTypeName(meta.type) + "', expected '" +
                    AssetTypeName(type) + "'";
            return {};
        }
        guid = meta.guid;
        if (const ProjectAsset* existing = FindAsset(guid))
        {
            if (SourceKey(existing->source) == SourceKey(relative))
            {
                if (alreadyRegistered) *alreadyRegistered = true;
                return guid;
            }
            error = "GUID " + guid + " from '" + relative +
                    "' is already assigned to '" + existing->source + "'";
            return {};
        }
        if (const ProjectAsset* bySource = FindBySource(relative))
        {
            if (bySource->guid != guid)
            {
                error = "source '" + relative + "' is already registered under a different GUID";
                return {};
            }
            if (alreadyRegistered) *alreadyRegistered = true;
            return guid;
        }
        m_Assets[guid] = ProjectAsset{guid, relative, type};
        m_BySource[SourceKey(relative)] = guid;
        return guid;
    }

    if (const ProjectAsset* existing = FindBySource(relative))
    {
        // The manifest owns the GUID.  If a previous sidecar was deleted (or a
        // new checkout has not produced it yet), restore the sidecar with the
        // same identity instead of silently changing references.
        guid = existing->guid;
        AssetMeta meta;
        meta.guid = guid;
        meta.type = type;
        meta.importer = "binax." + std::string(AssetTypeName(type));
        meta.source = relative;
        if (!meta.Save(metaPath, error))
            return {};
        if (alreadyRegistered) *alreadyRegistered = true;
        return guid;
    }

    guid = GenerateAssetGuid();
    AssetMeta meta;
    meta.guid = guid;
    meta.type = type;
    meta.importer = std::string("binax.") + AssetTypeName(type);
    meta.source = relative;
    if (!meta.Save(metaPath, error))
        return {};
    m_Assets[guid] = ProjectAsset{guid, relative, type};
    m_BySource[SourceKey(relative)] = guid;
    return guid;
}

bool AssetProject::Refresh(std::string& error, std::vector<AssetGuid>* added)
{
    if (!m_Open)
    {
        error = "no project is open";
        return false;
    }
    if (added) added->clear();
    const fs::path resources = GetAssetsDir();
    std::error_code ec;
    if (!fs::is_directory(resources, ec) || ec)
        return true;

    fs::recursive_directory_iterator it(
        resources, fs::directory_options::skip_permission_denied, ec);
    const fs::recursive_directory_iterator end;
    bool ok = true;
    for (; it != end && !ec; it.increment(ec))
    {
        if (ec)
        {
            error = "project scan stopped at '" + Paths::ToUtf8(it->path()) +
                    "': " + ec.message();
            ok = false;
            break;
        }
        std::error_code fec;
        if (!it->is_regular_file(fec) || fec)
            continue;
        const std::string ext = it->path().extension().string();
        if (!IsScannedSourceExtension(ext))
            continue;
        const std::string filename = it->path().filename().string();
        if (!filename.empty() && filename.front() == '.')
            continue;
        const AssetType type = AssetTypeFromExtension(ext);
        bool existed = false;
        std::string registerError;
        const AssetGuid guid = RegisterSource(it->path(), type, registerError, &existed);
        if (guid.empty())
        {
            error = registerError;
            ok = false;
            continue;
        }
        if (!existed && added)
            added->push_back(guid);
    }
    if (ec && ok)
    {
        error = "project scan failed: " + ec.message();
        ok = false;
    }
    return ok;
}

bool AssetProject::RemoveAsset(const AssetGuid& guid, std::string& error)
{
    auto it = m_Assets.find(guid);
    if (it == m_Assets.end())
    {
        error = "unknown asset GUID " + guid;
        return false;
    }
    m_BySource.erase(SourceKey(it->second.source));
    m_Assets.erase(it);
    return true;
}

} // namespace Binax
