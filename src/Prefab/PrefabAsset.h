#pragma once

#include <nlohmann/json.hpp>

#include <string>
#include <vector>

namespace Binax
{

struct PrefabEntityData
{
    int Id = -1;
    int Parent = -1;
    nlohmann::json Components = nlohmann::json::object();
};

// In-memory representation of a .bxprefab file.
//
// .bxprefab is a small versioned JSON document:
//   {
//     "format": "bxprefab", "version": 1, "name": "Crate", "root": 0,
//     "entities": [
//       { "id": 0, "parent": -1, "components": { "Transform": { ... } } }
//     ]
//   }
// Entity ids are local to the file. The root is always id 0 and every entity
// must belong to its hierarchy.
struct PrefabAsset
{
    static constexpr int kVersion = 1;
    static constexpr int kRootId = 0;

    std::string Name;
    std::string SourcePath;
    std::vector<PrefabEntityData> Entities;

    bool ParseFromJson(const nlohmann::json& root, std::string* error = nullptr);
    nlohmann::json ToJson() const;

    static bool LoadFromFile(const std::string& filepath, PrefabAsset& out,
                             std::string* error = nullptr);
    static bool WriteToFile(const PrefabAsset& asset,
                            const std::string& filepath,
                            std::string* error = nullptr);

    const PrefabEntityData* FindEntity(int id) const;
};

// Converts an absolute/relative filesystem path into the portable asset path
// stored in prefab instances and scenes. Paths outside the working directory
// (and executable directory) stay absolute.
std::string NormalizePrefabAssetPath(const std::string& filepath);

}
