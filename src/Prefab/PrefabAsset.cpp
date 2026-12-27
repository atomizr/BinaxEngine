#include "Prefab/PrefabAsset.h"

#include "Utils/Paths.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace Binax
{
namespace
{

namespace fs = std::filesystem;

void SetError(std::string* error, const std::string& message)
{
    if (error)
        *error = message;
}

std::string GenericPath(const fs::path& p)
{
    std::string out = Paths::ToUtf8(p.generic_string());
    std::replace(out.begin(), out.end(), '\\', '/');
    return out;
}

} // namespace

std::string NormalizePrefabAssetPath(const std::string& filepath)
{
    if (filepath.empty())
        return {};

    std::string slashed = filepath;
    std::replace(slashed.begin(), slashed.end(), '\\', '/');
    fs::path path = Paths::FromUtf8(slashed);
    const fs::path normalized = path.lexically_normal();
    if (normalized.is_relative())
        return GenericPath(normalized);

    std::error_code ec;
    std::vector<fs::path> bases;
    const fs::path cwd = fs::current_path(ec);
    if (!ec && !cwd.empty())
        bases.push_back(cwd);
    const fs::path exe = Paths::GetExecutableDir();
    if (!exe.empty())
        bases.push_back(exe);

    for (const fs::path& base : bases)
    {
        const fs::path rel = fs::relative(normalized, base, ec);
        if (ec || rel.empty() || rel.is_absolute())
            continue;
        bool hasParent = false;
        for (const fs::path& part : rel)
        {
            if (part == "..")
            {
                hasParent = true;
                break;
            }
        }
        if (!hasParent)
            return GenericPath(rel);
    }
    return GenericPath(normalized);
}

const PrefabEntityData* PrefabAsset::FindEntity(int id) const
{
    for (const PrefabEntityData& entity : Entities)
        if (entity.Id == id)
            return &entity;
    return nullptr;
}

nlohmann::json PrefabAsset::ToJson() const
{
    nlohmann::json root;
    root["format"] = "bxprefab";
    root["version"] = kVersion;
    root["name"] = Name;
    root["root"] = kRootId;
    root["entities"] = nlohmann::json::array();
    for (const PrefabEntityData& entity : Entities)
    {
        nlohmann::json entityJson;
        entityJson["id"] = entity.Id;
        entityJson["parent"] = entity.Parent;
        entityJson["components"] = entity.Components;
        root["entities"].push_back(std::move(entityJson));
    }
    return root;
}

bool PrefabAsset::ParseFromJson(const nlohmann::json& root, std::string* error)
{
    Entities.clear();
    Name.clear();

    if (!root.is_object())
    {
        SetError(error, "prefab root must be a JSON object");
        return false;
    }
    if (root.value("format", std::string{}) != "bxprefab")
    {
        SetError(error, "expected format \"bxprefab\"");
        return false;
    }
    const auto versionIt = root.find("version");
    if (versionIt == root.end() || !versionIt->is_number_integer())
    {
        SetError(error, "missing integer version");
        return false;
    }
    const int version = versionIt->get<int>();
    if (version != kVersion)
    {
        SetError(error, "unsupported prefab version " + std::to_string(version) +
                            " (expected " + std::to_string(kVersion) + ")");
        return false;
    }
    if (root.contains("root") &&
        (!root["root"].is_number_integer() ||
         root["root"].get<int>() != kRootId))
    {
        SetError(error, "prefab root must be entity 0");
        return false;
    }
    if (root.contains("name") && root["name"].is_string())
        Name = root["name"].get<std::string>();

    const auto entitiesIt = root.find("entities");
    if (entitiesIt == root.end() || !entitiesIt->is_array() ||
        entitiesIt->empty())
    {
        SetError(error, "prefab must contain a non-empty entities array");
        return false;
    }

    std::unordered_map<int, size_t> byId;
    byId.reserve(entitiesIt->size());
    std::vector<PrefabEntityData> parsed;
    parsed.reserve(entitiesIt->size());

    for (const nlohmann::json& entityJson : *entitiesIt)
    {
        if (!entityJson.is_object())
        {
            SetError(error, "every prefab entity must be an object");
            return false;
        }
        const auto idIt = entityJson.find("id");
        if (idIt == entityJson.end() || !idIt->is_number_integer())
        {
            SetError(error, "prefab entity is missing an integer id");
            return false;
        }
        PrefabEntityData entity;
        entity.Id = idIt->get<int>();
        if (entity.Id < 0)
        {
            SetError(error, "prefab entity ids must be non-negative");
            return false;
        }
        if (byId.find(entity.Id) != byId.end())
        {
            SetError(error, "duplicate prefab entity id " +
                                std::to_string(entity.Id));
            return false;
        }

        if (entityJson.contains("parent"))
        {
            if (!entityJson["parent"].is_number_integer())
            {
                SetError(error, "prefab entity parent must be an integer");
                return false;
            }
            entity.Parent = entityJson["parent"].get<int>();
        }
        const auto componentsIt = entityJson.find("components");
        if (componentsIt == entityJson.end() || !componentsIt->is_object())
        {
            SetError(error, "prefab entity " + std::to_string(entity.Id) +
                                " is missing its components object");
            return false;
        }
        entity.Components = *componentsIt;
        byId[entity.Id] = parsed.size();
        parsed.push_back(std::move(entity));
    }

    if (byId.find(kRootId) == byId.end())
    {
        SetError(error, "prefab must contain its root entity (id 0)");
        return false;
    }

    for (const PrefabEntityData& entity : parsed)
    {
        if (entity.Parent == -1)
        {
            if (entity.Id != kRootId)
            {
                SetError(error, "entity " + std::to_string(entity.Id) +
                                    " is not attached to the prefab root");
                return false;
            }
            continue;
        }
        if (entity.Parent < 0 || entity.Parent == entity.Id ||
            byId.find(entity.Parent) == byId.end())
        {
            SetError(error, "entity " + std::to_string(entity.Id) +
                                " has an invalid parent");
            return false;
        }
    }

    // Every entity must reach root 0. Walking the parent chain both verifies
    // the single hierarchy and detects cycles (including cycles disconnected
    // from the root).
    for (const PrefabEntityData& entity : parsed)
    {
        int cursor = entity.Id;
        std::unordered_set<int> seen;
        bool reachesRoot = false;
        while (true)
        {
            if (!seen.insert(cursor).second)
                break;
            if (cursor == kRootId)
            {
                reachesRoot = true;
                break;
            }
            const auto it = byId.find(cursor);
            if (it == byId.end())
                break;
            const int parent = parsed[it->second].Parent;
            if (parent == -1)
                break;
            cursor = parent;
        }
        if (!reachesRoot)
        {
            SetError(error, "entity " + std::to_string(entity.Id) +
                                " is not connected to the prefab root or forms a cycle");
            return false;
        }
    }

    Entities = std::move(parsed);
    return true;
}

bool PrefabAsset::LoadFromFile(const std::string& filepath, PrefabAsset& out,
                               std::string* error)
{
    out = {};
    const std::string resolved = Paths::Resolve(filepath);
    std::ifstream file(Paths::FromUtf8(resolved));
    if (!file.is_open())
    {
        SetError(error, "cannot open prefab '" + filepath + "'");
        return false;
    }

    std::stringstream buffer;
    buffer << file.rdbuf();
    if (!file.good() && !file.eof())
    {
        SetError(error, "failed to read prefab '" + filepath + "'");
        return false;
    }

    nlohmann::json root;
    try
    {
        root = nlohmann::json::parse(buffer.str());
    }
    catch (const std::exception& e)
    {
        SetError(error, std::string("invalid prefab JSON: ") + e.what());
        return false;
    }

    PrefabAsset parsed;
    if (!parsed.ParseFromJson(root, error))
        return false;
    parsed.SourcePath = NormalizePrefabAssetPath(filepath);
    out = std::move(parsed);
    return true;
}

bool PrefabAsset::WriteToFile(const PrefabAsset& asset,
                              const std::string& filepath,
                              std::string* error)
{
    if (filepath.empty())
    {
        SetError(error, "prefab destination path is empty");
        return false;
    }

    std::error_code ec;
    const fs::path target = Paths::FromUtf8(Paths::Resolve(filepath));
    const fs::path parent = target.parent_path();
    if (!parent.empty())
    {
        fs::create_directories(parent, ec);
        if (ec)
        {
            SetError(error, "cannot create prefab directory '" +
                                GenericPath(parent) + "': " + ec.message());
            return false;
        }
    }

    const std::string json = asset.ToJson().dump(4);
    std::ofstream file(target, std::ios::binary | std::ios::trunc);
    if (!file.is_open())
    {
        SetError(error, "cannot open prefab for writing '" + filepath + "'");
        return false;
    }
    file.write(json.data(), static_cast<std::streamsize>(json.size()));
    file.flush();
    const bool ok = file.good();
    file.close();
    if (!ok)
    {
        SetError(error, "failed to write prefab '" + filepath + "'");
        return false;
    }
    return true;
}

} // namespace Binax
