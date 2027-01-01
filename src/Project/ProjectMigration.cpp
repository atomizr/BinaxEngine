#include "Project/ProjectMigration.h"

#include "Project/ProjectLayout.h"
#include "Utils/Paths.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <set>
#include <sstream>

namespace Binax
{
namespace
{
namespace fs = std::filesystem;
using nlohmann::json;

struct ExtensionRename
{
    const char* oldExtension;
    const char* newExtension;
};

constexpr ExtensionRename kExtensionRenames[] = {
    {".bximport", ".bxc"},
    {".bxprefab", ".bxp"},
    {".bxdata", ".bxcfg"},
    {".bxmeta", ".bxspec"},
    {".lua", ".bxlua"},
};

std::string LowerAscii(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return value;
}

bool EndsWithNoCase(std::string_view text, std::string_view suffix)
{
    if (text.size() < suffix.size())
        return false;
    return LowerAscii(std::string(text.substr(text.size() - suffix.size()))) ==
           LowerAscii(std::string(suffix));
}

const char* NewExtensionFor(const std::string& extension)
{
    const std::string lower = LowerAscii(extension);
    for (const auto& item : kExtensionRenames)
        if (lower == item.oldExtension)
            return item.newExtension;
    return nullptr;
}

const char* NewFormatForExtension(const std::string& extension)
{
    const std::string lower = LowerAscii(extension);
    if (lower == ".bxspec") return "bxspec";
    if (lower == ".bxp") return "bxp";
    if (lower == ".bxcfg") return "bxcfg";
    return nullptr;
}

bool OldFormat(const std::string& format, std::string& replacement)
{
    if (format == "bxmeta") { replacement = "bxspec"; return true; }
    if (format == "bxprefab") { replacement = "bxp"; return true; }
    if (format == "bxdata") { replacement = "bxcfg"; return true; }
    return false;
}

bool IsRewriteCandidate(const fs::path& path)
{
    const std::string ext = LowerAscii(Paths::ToUtf8(path.extension()));
    static const std::set<std::string> candidates = {
        ".bxproj", ".bxspec", ".bxp", ".bxcfg", ".bxinput", ".bxlvl",
        ".bxmat", ".bxcontroller", ".bxlua", ".json"
    };
    return candidates.count(ext) != 0;
}

std::string ReadFile(const fs::path& path, bool& ok)
{
    std::ifstream in(path, std::ios::binary);
    ok = in.is_open();
    if (!ok)
        return {};
    std::ostringstream buffer;
    buffer << in.rdbuf();
    if (in.bad())
    {
        ok = false;
        return {};
    }
    return buffer.str();
}

bool WriteFileAtomic(const fs::path& path, std::string_view data, std::string& error)
{
    std::error_code ec;
    if (path.has_parent_path())
        fs::create_directories(path.parent_path(), ec);
    fs::path temp = path;
    temp += ".bxmigrate.tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out.is_open())
        {
            error = "cannot write migrated file '" + Paths::ToUtf8(path) + "'";
            return false;
        }
        out.write(data.data(), static_cast<std::streamsize>(data.size()));
        out.flush();
        if (!out.good())
        {
            error = "failed while writing migrated file '" + Paths::ToUtf8(path) + "'";
            return false;
        }
    }
    fs::remove(path, ec);
    ec.clear();
    fs::rename(temp, path, ec);
    if (ec)
    {
        fs::remove(temp, ec);
        error = "cannot publish migrated file '" + Paths::ToUtf8(path) + "': " +
                ec.message();
        return false;
    }
    return true;
}

struct StringReplacements
{
    std::vector<std::pair<std::string, std::string>> items;
    bool rewriteJson = false;
    bool addCfgFormat = false;
};

std::string ReplaceAll(std::string value, const std::string& from,
                       const std::string& to)
{
    if (from.empty())
        return value;
    size_t pos = 0;
    while ((pos = value.find(from, pos)) != std::string::npos)
    {
        value.replace(pos, from.size(), to);
        pos += to.size();
    }
    return value;
}

std::string RewriteReference(std::string value, const StringReplacements& rep)
{
    for (const auto& [from, to] : rep.items)
        value = ReplaceAll(std::move(value), from, to);
    return value;
}

void RewriteJsonNode(json& node, const StringReplacements& rep,
                     bool isCfg, const std::string& key = {}, int depth = 0)
{
    if (node.is_object())
    {
        for (auto it = node.begin(); it != node.end(); ++it)
        {
            if (it.key() == "format" && it.value().is_string())
            {
                std::string replacement;
                if (OldFormat(it.value().get<std::string>(), replacement))
                    it.value() = replacement;
            }
            RewriteJsonNode(it.value(), rep, isCfg, it.key(), depth + 1);
        }
        if (isCfg && depth == 0 && !node.contains("format"))
            node["format"] = "bxcfg";
        return;
    }
    if (node.is_array())
    {
        for (json& child : node)
            RewriteJsonNode(child, rep, isCfg, key, depth);
        return;
    }
    if (node.is_string() && key != "format")
        node = RewriteReference(node.get<std::string>(), rep);
}

bool CollectFiles(const fs::path& root, std::vector<fs::path>& files,
                  std::string& error)
{
    std::error_code ec;
    fs::recursive_directory_iterator it(
        root, fs::directory_options::skip_permission_denied, ec), end;
    for (; it != end; it.increment(ec))
    {
        if (ec)
        {
            error = "cannot scan project: " + ec.message();
            return false;
        }
        std::error_code fec;
        // Build output is generated from the current project and contains
        // copies of engine resources (including old .bxdata/.bxmeta names).
        // Migrating those copies is both unnecessary and dangerous: their
        // canonical counterparts already exist, so the first rename would
        // abort opening the editor project after a successful build.  The
        // default Build tree is always skipped, as is any custom output
        // directory containing a build manifest.
        if (it->is_directory(fec) && !fec)
        {
            const fs::path relative = it->path().lexically_relative(root);
            const std::string first = relative.empty()
                ? std::string()
                : LowerAscii(Paths::ToUtf8(*relative.begin()));
            bool hasBuildMarker = fs::is_regular_file(
                it->path() / "build-manifest.json", fec) && !fec;
            if (!hasBuildMarker)
            {
                std::error_code markerEc;
                for (const auto& entry : fs::directory_iterator(
                         it->path(),
                         fs::directory_options::skip_permission_denied, markerEc))
                {
                    if (entry.is_regular_file(markerEc) && !markerEc &&
                        LowerAscii(Paths::ToUtf8(entry.path().extension())) == ".bxpack")
                    {
                        hasBuildMarker = true;
                        break;
                    }
                }
            }
            if (first == "build" || hasBuildMarker)
            {
                it.disable_recursion_pending();
                continue;
            }
        }
        if (!it->is_regular_file(fec) || fec)
            continue;
        files.push_back(it->path());
    }
    if (ec)
    {
        error = "cannot scan project: " + ec.message();
        return false;
    }
    return true;
}

std::string ReadManifest(const fs::path& file, json& root, std::string& error)
{
    bool ok = false;
    const std::string text = ReadFile(file, ok);
    if (!ok)
    {
        error = "cannot open project file '" + Paths::ToUtf8(file) + "'";
        return {};
    }
    root = json::parse(text, nullptr, false);
    if (root.is_discarded() || !root.is_object())
    {
        error = "project file is not valid JSON: '" + Paths::ToUtf8(file) + "'";
        return {};
    }
    return text;
}

bool ValidateManifestShape(const json& root, std::string& error)
{
    if (root.value("format", std::string{}) != "bxproj")
    {
        error = "not a .bxproj document (format must be 'bxproj')";
        return false;
    }
    if (root.value("version", 0) != 1)
    {
        error = "unsupported .bxproj version " + std::to_string(root.value("version", 0)) +
                " (this build supports version 1)";
        return false;
    }
    if (!root.contains("project") || !root["project"].is_object() ||
        !root.contains("assets") || !root["assets"].is_object())
    {
        error = "project file is missing the 'project' or 'assets' section";
        return false;
    }
    return true;
}

void CollectStringReplacements(const fs::path& root, bool movedAssets,
                               bool movedLowerDirs, bool movedImportCache,
                               bool movedLayout, const fs::path& manifest,
                               StringReplacements& rep)
{
    auto add = [&](std::string from, std::string to) {
        rep.items.emplace_back(std::move(from), std::move(to));
    };
    if (movedAssets)
        add("resources/", "Assets/");
    if (movedLowerDirs)
    {
        add("Assets/prefabs/", "Assets/Prefabs/");
        add("Assets/materials/", "Assets/Materials/");
        add("Assets/scenes/", "Assets/Scenes/");
        add("Assets/textures/", "Assets/Textures/");
        add("Assets/audio/", "Assets/Audio/");
        add("Assets/scripts/", "Assets/Scripts/");
        add("Assets/shaders/", "Assets/Shaders/");
        add("Assets/models/", "Assets/Models/");
    }

    // Config files that used to live in the content folder.
    for (const char* base : {"postprocessing", "lighting", "shadows",
                             "physics_layers"})
        add(std::string("Assets/") + base + ".bxcfg",
            std::string("Config/") + base + ".bxcfg");
    add("Assets/input.bxinput", "Config/input.bxinput");
    add("Assets/skybox.bxcfg", "Config/skybox.bxcfg");
    if (movedImportCache)
    {
        add(".binax/cache/import", "Cache/Imported");
        add(".binax\\cache\\import", "Cache/Imported");
    }
    if (movedLayout)
    {
        add("binax_layout.ini", "User/layout.ini");
    }

    add(".bxmeta", ".bxspec");
    add(".bxprefab", ".bxp");
    add(".bxdata", ".bxcfg");
    // Keep .bxlua intact.  The literal ".lua" does not occur inside ".bxlua".
    add(".lua", ".bxlua");
    rep.rewriteJson = true;
}

bool MoveDirectoryIfPossible(const fs::path& from, const fs::path& to,
                             std::string& error)
{
    std::error_code ec;
    if (!fs::exists(from, ec) || ec)
        return false;
    if (fs::exists(to, ec) && !ec)
        return false;
    if (to.has_parent_path())
        fs::create_directories(to.parent_path(), ec);
    if (ec)
    {
        error = "cannot create directory '" + Paths::ToUtf8(to.parent_path()) +
                "': " + ec.message();
        return false;
    }
    fs::rename(from, to, ec);
    if (ec)
    {
        error = "cannot move '" + Paths::ToUtf8(from) + "' to '" +
                Paths::ToUtf8(to) + "': " + ec.message();
        return false;
    }
    return true;
}
} // namespace

std::string LegacyMigrationReport::Summary() const
{
    std::ostringstream out;
    out << "renamed " << renamedFiles << " file(s), rewrote "
        << rewrittenFiles << " JSON file(s)";
    if (movedAssets)
        out << ", converted resources/ to Assets/Config/Cache";
    if (!warnings.empty())
        out << ", " << warnings.size() << " warning(s)";
    return out.str();
}

bool ScanLegacyProject(const fs::path& projectFile,
                       LegacyMigrationReport& report, std::string& error)
{
    report = {};
    std::error_code ec;
    const fs::path manifest = fs::absolute(projectFile, ec).lexically_normal();
    if (ec || !fs::is_regular_file(manifest, ec))
    {
        error = "project file not found: '" + Paths::ToUtf8(projectFile) + "'";
        return false;
    }
    const fs::path root = manifest.parent_path();
    std::vector<fs::path> files;
    if (!CollectFiles(root, files, error))
        return false;
    for (const fs::path& file : files)
    {
        if (NewExtensionFor(Paths::ToUtf8(file.extension())))
            ++report.renamedFiles;
    }
    if (fs::is_directory(root / "resources", ec) && !ec &&
        !fs::exists(root / "Assets", ec))
        report.movedAssets = true;

    // Inspect JSON format fields and references in candidates.  A missing
    // format on a .bxdata/.bxcfg file is legacy as well.
    for (const fs::path& file : files)
    {
        if (!IsRewriteCandidate(file))
            continue;
        bool ok = false;
        const std::string text = ReadFile(file, ok);
        if (!ok)
            continue;
        json doc = json::parse(text, nullptr, false);
        if (doc.is_discarded())
            continue;
        const std::string ext = LowerAscii(Paths::ToUtf8(file.extension()));
        bool legacy = false;
        if ((ext == ".bxcfg" || ext == ".bxdata") &&
            doc.is_object() && !doc.contains("format"))
            legacy = true;
        if (doc.is_object() && doc.contains("format") &&
            doc["format"].is_string())
        {
            std::string replacement;
            if (OldFormat(doc["format"].get<std::string>(), replacement))
                legacy = true;
        }
        const std::string dumped = doc.dump();
        for (const auto& rename : kExtensionRenames)
        {
            if (dumped.find(rename.oldExtension) != std::string::npos)
            {
                // .bxproj and .bxinput legitimately use these names; only a
                // string ending in an old file extension counts as a reference.
                legacy = true;
                break;
            }
        }
        if (legacy)
            ++report.rewrittenFiles;
    }
    if (report.movedAssets)
    {
        for (const char* name : {"prefabs", "materials", "scenes", "textures",
                                 "audio", "scripts", "shaders", "models"})
        {
            const fs::path lower = root / "resources" / name;
            const fs::path upper = root / "resources" /
                (std::string(1, static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])))) +
                 (name + 1));
            if (fs::is_directory(lower, ec) && !ec)
            {
                report.warnings.push_back("legacy content folder resources/" +
                                          std::string(name) + " will be normalized");
            }
            (void)upper;
        }
    }
    return true;
}

bool MigrateLegacyProject(const fs::path& projectFile,
                          LegacyMigrationReport& report, std::string& error)
{
    report = {};
    error.clear();
    std::error_code ec;
    const fs::path manifest = fs::absolute(projectFile, ec).lexically_normal();
    if (ec || !fs::is_regular_file(manifest, ec))
    {
        error = "project file not found: '" + Paths::ToUtf8(projectFile) + "'";
        return false;
    }
    const fs::path root = manifest.parent_path();
    json manifestJson;
    const std::string manifestText = ReadManifest(manifest, manifestJson, error);
    if (!error.empty())
        return false;
    if (!ValidateManifestShape(manifestJson, error))
        return false;
    std::vector<fs::path> files;
    if (!CollectFiles(root, files, error))
        return false;

    // 1. Rename files with legacy extensions.  Never overwrite a destination.
    for (const fs::path& file : files)
    {
        const std::string ext = Paths::ToUtf8(file.extension());
        const char* newExt = NewExtensionFor(ext);
        if (!newExt)
            continue;
        fs::path destination = file;
        destination.replace_extension(newExt);
        if (fs::exists(destination, ec) && !ec)
        {
            error = "cannot migrate '" + Paths::ToUtf8(file) +
                    "': destination already exists '" +
                    Paths::ToUtf8(destination) + "'";
            return false;
        }
        fs::rename(file, destination, ec);
        if (ec)
        {
            error = "cannot rename '" + Paths::ToUtf8(file) + "' to '" +
                    Paths::ToUtf8(destination) + "': " + ec.message();
            return false;
        }
        report.renames.emplace_back(file, destination);
        ++report.renamedFiles;
    }

    // 2. Convert the older content-root layout when it is unambiguous.
    bool movedAssets = false;
    bool movedLowerDirs = false;
    bool movedImportCache = false;
    bool movedLayout = false;
    if (fs::is_directory(root / "resources", ec) && !ec &&
        !fs::exists(root / "Assets", ec))
    {
        if (!MoveDirectoryIfPossible(root / "resources", root / "Assets", error))
        {
            if (!error.empty())
                return false;
        }
        else
        {
            movedAssets = true;
            report.movedAssets = true;
        }
    }
    if (movedAssets)
    {
        for (const auto& [lower, upper] : std::vector<std::pair<const char*, const char*>>{
                 {"prefabs", "Prefabs"}, {"materials", "Materials"},
                 {"scenes", "Scenes"}, {"textures", "Textures"},
                 {"audio", "Audio"}, {"scripts", "Scripts"},
                 {"shaders", "Shaders"}, {"models", "Models"}})
        {
            const fs::path contentRoot = root / "Assets";
            const fs::path lowerDir = contentRoot / lower;
            if (!fs::is_directory(lowerDir, ec) || ec)
                continue;
            // On Windows the filesystem is case-insensitive, so exists(upper)
            // is true even when the directory is still named "prefabs".  Find
            // an exact entry name instead of treating that as a collision.
            bool exactUpperEntry = false;
            std::error_code iterEc;
            for (const auto& entry : fs::directory_iterator(contentRoot, iterEc))
            {
                if (iterEc)
                    break;
                if (Paths::ToUtf8(entry.path().filename()) == upper)
                {
                    exactUpperEntry = true;
                    break;
                }
            }
            if (exactUpperEntry)
            {
                report.warnings.push_back(
                    std::string("Assets/") + lower +
                    " was left in place because Assets/" + upper + " already exists");
                continue;
            }
            // A two-step rename also changes letter case on Windows, where a
            // direct rename to a case-only-different destination is a no-op
            // or fails with "already exists".
            fs::path temporary = contentRoot / (std::string(".bxmigrate_") + lower);
            std::error_code renameEc;
            fs::rename(lowerDir, temporary, renameEc);
            if (!renameEc)
                fs::rename(temporary, contentRoot / upper, renameEc);
            if (renameEc)
            {
                error = "cannot normalize content folder '" +
                        Paths::ToUtf8(root / "Assets" / lower) + "': " +
                        renameEc.message();
                return false;
            }
            movedLowerDirs = true;
        }
    }

    auto moveConfig = [&](const std::string& name, bool& any) {
        const fs::path from = root / "Assets" / name;
        const fs::path to = root / "Config" / name;
        std::error_code cec;
        if (!fs::is_regular_file(from, cec) || cec)
            return true;
        if (fs::exists(to, cec) && !cec)
        {
            report.warnings.push_back(
                "Config/" + name + " already exists; Assets/" + name +
                " was left in place");
            return true;
        }
        if (to.has_parent_path())
            fs::create_directories(to.parent_path(), cec);
        fs::rename(from, to, cec);
        if (cec)
        {
            error = "cannot move config '" + Paths::ToUtf8(from) + "' to '" +
                    Paths::ToUtf8(to) + "': " + cec.message();
            return false;
        }
        any = true;
        return true;
    };
    {
        bool anyConfig = false;
        for (const char* name : {"postprocessing.bxcfg", "lighting.bxcfg",
                                 "shadows.bxcfg", "physics_layers.bxcfg",
                                 "input.bxinput", "skybox.bxcfg"})
            if (!moveConfig(name, anyConfig))
                return false;
        (void)anyConfig;
    }

    const fs::path oldImport = root / ".binax" / "cache" / "import";
    const fs::path newImport = root / "Cache" / "Imported";
    if (fs::is_directory(oldImport, ec) && !ec &&
        !fs::exists(newImport, ec))
    {
        if (!MoveDirectoryIfPossible(oldImport, newImport, error))
        {
            if (!error.empty())
                return false;
        }
        else
        {
            movedImportCache = true;
            fs::remove_all(root / ".binax", ec);
        }
    }
    if (fs::is_regular_file(root / "binax_layout.ini", ec) && !ec &&
        !fs::exists(root / "User" / "layout.ini", ec))
    {
        fs::create_directories(root / "User", ec);
        fs::rename(root / "binax_layout.ini", root / "User" / "layout.ini", ec);
        if (!ec)
            movedLayout = true;
    }

    // 3. Update manifest paths/version metadata and all JSON references.
    manifestJson["paths"] = manifestJson.value("paths", json::object());
    if (!manifestJson["paths"].is_object())
        manifestJson["paths"] = json::object();
    json& paths = manifestJson["paths"];
    const bool haveResources = fs::is_directory(root / "resources", ec) && !ec;
    paths["assets"] = (movedAssets || !haveResources) ? "Assets" : "resources";
    paths["config"] = "Config";
    paths["cache"] = "Cache";
    paths["user"] = "User";
    paths["build"] = "Build";
    paths["importCache"] = "Cache/Imported";
    if (!manifestJson.contains("engine") || !manifestJson["engine"].is_object())
        manifestJson["engine"] = json::object();
    if (!manifestJson["engine"].contains("name"))
        manifestJson["engine"]["name"] = "BinaxEngine";
    if (!manifestJson["engine"].contains("version"))
        manifestJson["engine"]["version"] = "1.0.0";
    if (!manifestJson["project"].contains("description"))
        manifestJson["project"]["description"] = "";

    StringReplacements rep;
    CollectStringReplacements(root, movedAssets, movedLowerDirs,
                              movedImportCache, movedLayout, manifest, rep);
    // Asset source entries in the manifest still use the old names at this
    // point.  Rewrite them together with every other JSON reference; the
    // explicit paths set above already use the canonical layout and are not
    // affected by the replacement table.
    RewriteJsonNode(manifestJson, rep, false);

    std::vector<fs::path> after;
    if (!CollectFiles(root, after, error))
        return false;
    std::error_code wec;
    if (!WriteFileAtomic(manifest, manifestJson.dump(4) + "\n", error))
        return false;
    ++report.rewrittenFiles;

    for (const fs::path& file : after)
    {
        if (file == manifest || !IsRewriteCandidate(file))
            continue;
        bool ok = false;
        const std::string text = ReadFile(file, ok);
        if (!ok)
        {
            report.warnings.push_back("cannot read '" + Paths::ToUtf8(file) + "'");
            continue;
        }
        const std::string ext = LowerAscii(Paths::ToUtf8(file.extension()));
        if (ext == ".bxlua")
        {
            // User scripts are plain Lua, not JSON.  Migrate path references
            // with the same replacement table and leave the rest byte-for-byte.
            std::string rewritten = text;
            for (const auto& [from, to] : rep.items)
                rewritten = ReplaceAll(std::move(rewritten), from, to);
            if (rewritten != text)
            {
                if (!WriteFileAtomic(file, rewritten, error))
                    return false;
                ++report.rewrittenFiles;
            }
            continue;
        }
        json doc = json::parse(text, nullptr, false);
        if (doc.is_discarded())
        {
            report.warnings.push_back(
                "invalid JSON left untouched: '" + Paths::ToUtf8(file) + "'");
            continue;
        }
        const bool isCfg = ext == ".bxcfg";
        json before = doc;
        RewriteJsonNode(doc, rep, isCfg);
        if (doc != before)
        {
            if (!WriteFileAtomic(file, doc.dump(4) + "\n", error))
                return false;
            ++report.rewrittenFiles;
        }
    }

    // 4. Create a usable canonical tree; never touch existing files.
    fs::create_directories(root / "Assets" / "Scenes", ec);
    fs::create_directories(root / "Assets" / "Prefabs", ec);
    fs::create_directories(root / "Assets" / "Materials", ec);
    fs::create_directories(root / "Assets" / "Textures", ec);
    fs::create_directories(root / "Assets" / "Models", ec);
    fs::create_directories(root / "Assets" / "Audio", ec);
    fs::create_directories(root / "Assets" / "Scripts", ec);
    fs::create_directories(root / "Assets" / "Shaders", ec);
    fs::create_directories(root / "Assets" / "Cinematics", ec);
    fs::create_directories(root / "Config", ec);
    fs::create_directories(root / "Cache" / "Imported", ec);
    fs::create_directories(root / "Cache" / "Shaders", ec);
    fs::create_directories(root / "Cache" / "Baked", ec);
    fs::create_directories(root / "Cache" / "Thumbnails", ec);
    fs::create_directories(root / "Cache" / "Temp", ec);
    fs::create_directories(root / "User", ec);
    fs::create_directories(root / "Build", ec);
    std::string writeError;
    if (!fs::exists(root / "Cache" / "version", ec))
        WriteFileAtomic(root / "Cache" / "version", "1.0.0\n", writeError);
    if (fs::path layout = root / "User" / "layout.ini";
        !fs::exists(layout, ec))
    {
        WriteFileAtomic(layout, ProjectLayout::DefaultIni(), writeError);
    }
    else
    {
        std::string layoutError;
        if (!ProjectLayout::PrepareFile(layout, layoutError))
            report.warnings.push_back(layoutError);
    }
    return true;
}
} // namespace Binax
