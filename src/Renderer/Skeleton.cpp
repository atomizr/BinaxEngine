#include "Renderer/Skeleton.h"
#include "Utils/Log.h"
#include "Utils/Paths.h"
#include "Utils/AssetPaths.h"
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtx/matrix_decompose.hpp>
#include <nlohmann/json.hpp>
#include <filesystem>
#include <fstream>

namespace Binax {

using nlohmann::json;

namespace {

json MatToJson(const glm::mat4& m)
{
    json a = json::array();
    const float* v = glm::value_ptr(m);
    for (int i = 0; i < 16; ++i)
        a.push_back(v[i]);
    return a;
}

bool JsonToMat(const json& j, glm::mat4& out)
{
    if (!j.is_array() || j.size() != 16)
        return false;
    float v[16];
    for (int i = 0; i < 16; ++i)
    {
        if (!j[i].is_number())
            return false;
        v[i] = j[i].get<float>();
    }
    out = glm::make_mat4(v);
    return true;
}

}

void SkeletonAsset::Rebuild()
{
    NodeByName.clear();
    for (int i = 0; i < (int)Nodes.size(); ++i)
    {
        NodeByName.emplace(Nodes[i].Name, i);
        SkeletonNode& n = Nodes[i];
        glm::vec3 skew;
        glm::vec4 perspective;
        if (!glm::decompose(n.Local, n.DefaultScale, n.DefaultRotation,
                            n.DefaultPosition, skew, perspective))
        {
            n.DefaultPosition = glm::vec3(0.0f);
            n.DefaultRotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
            n.DefaultScale    = glm::vec3(1.0f);
        }
        n.DefaultRotation = glm::normalize(n.DefaultRotation);
    }

    std::vector<glm::mat4> world(Nodes.size(), glm::mat4(1.0f));
    for (size_t i = 0; i < Nodes.size(); ++i)
    {
        const SkeletonNode& n = Nodes[i];
        world[i] = (n.Parent >= 0 && n.Parent < (int)i)
            ? world[n.Parent] * n.Local
            : n.Local;
    }

    BindPalette.assign(Bones.size(), glm::mat4(1.0f));
    for (size_t b = 0; b < Bones.size(); ++b)
    {
        const SkeletonBone& bone = Bones[b];
        if (bone.Node >= 0 && bone.Node < (int)world.size())
            BindPalette[b] = GlobalInverse * world[bone.Node] * bone.Offset;
    }
}

SkeletonLibrary& SkeletonLibrary::Get()
{
    static SkeletonLibrary instance;
    return instance;
}

SkeletonHandle SkeletonLibrary::Add(const std::string& name, SkeletonAsset asset)
{
    asset.Name = name;
    asset.Rebuild();
    auto it = m_ByName.find(name);
    if (it != m_ByName.end())
    {
        m_Assets[it->second] = std::move(asset);
        return it->second;
    }
    SkeletonHandle h = (SkeletonHandle)m_Assets.size();
    m_Assets.push_back(std::move(asset));
    m_ByName[name] = h;
    return h;
}

SkeletonHandle SkeletonLibrary::Find(const std::string& name) const
{
    auto it = m_ByName.find(name);
    return it == m_ByName.end() ? kInvalidSkeleton : it->second;
}

void SkeletonLibrary::Clear()
{
    m_Assets.clear();
    m_ByName.clear();
}

bool SkeletonLibrary::Save(SkeletonHandle h, const std::string& filepath) const
{
    if (!IsValid(h))
        return false;
    const SkeletonAsset& s = m_Assets[h];

    json j;
    j["version"] = 1;
    j["name"] = s.Name;
    j["globalInverse"] = MatToJson(s.GlobalInverse);
    j["nodes"] = json::array();
    for (const auto& n : s.Nodes)
    {
        json jn;
        jn["name"] = n.Name;
        jn["parent"] = n.Parent;
        jn["local"] = MatToJson(n.Local);
        j["nodes"].push_back(std::move(jn));
    }
    j["bones"] = json::array();
    for (const auto& b : s.Bones)
    {
        json jb;
        jb["name"] = b.Name;
        jb["node"] = b.Node;
        jb["offset"] = MatToJson(b.Offset);
        j["bones"].push_back(std::move(jb));
    }

    const std::filesystem::path path = Paths::FromUtf8(filepath);
    std::error_code ec;
    if (path.has_parent_path())
        std::filesystem::create_directories(path.parent_path(), ec);
    std::ofstream file(path);
    if (!file.is_open())
    {
        BINAX_LOG_ERROR("Skeleton: cannot write '{}'", filepath);
        return false;
    }
    file << j.dump(2);
    file.flush();
    return file.good();
}

bool SkeletonLibrary::Load(const std::string& filepath)
{
    std::ifstream file(Paths::FromUtf8(filepath));
    if (!file.is_open())
        return false;
    json j;
    try { file >> j; }
    catch (const std::exception& e)
    {
        BINAX_LOG_ERROR("Skeleton '{}': parse error: {}", filepath, e.what());
        return false;
    }
    if (!j.is_object() || !j.contains("nodes") || !j["nodes"].is_array() ||
        !j.contains("bones") || !j["bones"].is_array())
    {
        BINAX_LOG_ERROR("Skeleton '{}': invalid structure", filepath);
        return false;
    }

    SkeletonAsset s;
    s.Name = j.value("name", std::string{});
    if (s.Name.empty())
        s.Name = Paths::ToUtf8(Paths::FromUtf8(filepath).stem());
    if (!JsonToMat(j["globalInverse"], s.GlobalInverse))
        s.GlobalInverse = glm::mat4(1.0f);

    for (const auto& jn : j["nodes"])
    {
        SkeletonNode n;
        n.Name = jn.value("name", std::string{});
        n.Parent = jn.value("parent", -1);
        if (!JsonToMat(jn["local"], n.Local))
            n.Local = glm::mat4(1.0f);
        s.Nodes.push_back(std::move(n));
    }
    for (const auto& jb : j["bones"])
    {
        SkeletonBone b;
        b.Name = jb.value("name", std::string{});
        b.Node = jb.value("node", -1);
        if (!JsonToMat(jb["offset"], b.Offset))
            b.Offset = glm::mat4(1.0f);
        s.Bones.push_back(std::move(b));
    }

    const std::string name = s.Name;
    const SkeletonHandle h = Add(name, std::move(s));
    BINAX_LOG_INFO("Skeleton loaded: '{}' ({} bones, {} nodes)",
                   name, m_Assets[h].Bones.size(), m_Assets[h].Nodes.size());
    return true;
}

uint32_t SkeletonLibrary::LoadAll(const std::string& directory)
{
    uint32_t loaded = 0;
    std::error_code ec;
    const std::filesystem::path dir = Paths::FromUtf8(directory);
    if (!std::filesystem::exists(dir, ec) || ec ||
        !std::filesystem::is_directory(dir, ec))
        return 0;
    for (const auto& entry : std::filesystem::directory_iterator(dir, ec))
    {
        if (ec) break;
        std::error_code fec;
        if (!entry.is_regular_file(fec) || fec) continue;
        if (entry.path().extension() != AssetFiles::kSkeletonExt) continue;
        if (Load(Paths::ToUtf8(entry.path()))) ++loaded;
    }
    BINAX_LOG_INFO("Skeletons loaded from {}: {}", directory, loaded);
    return loaded;
}

uint32_t SkeletonLibrary::SaveAll(const std::string& directory) const
{
    uint32_t saved = 0;
    for (uint32_t i = 0; i < GetCount(); ++i)
    {
        const std::string path = directory + "/" + m_Assets[i].Name +
                                 AssetFiles::kSkeletonExt;
        if (Save(i, path)) ++saved;
    }
    return saved;
}

}