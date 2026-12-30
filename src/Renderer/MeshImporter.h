#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "Renderer/Mesh.h"
#include "Renderer/Skeleton.h"
#include "Renderer/AnimationClip.h"

namespace Binax
{

    struct ImportedMesh
    {
        std::string Name;
        uint32_t MaterialIndex = 0;
        MeshData Data;
        bool HasSkin = false;
        std::vector<uint32_t> BoneRemap;
    };

    struct ImportedMaterial
    {
        std::string Name;
        std::string AlbedoPath;
        std::string NormalPath;
        std::string MetallicPath;
        std::string RoughnessPath;
        std::string AOPath;
        std::string EmissivePath;
        float Albedo[3] = {1.0f, 1.0f, 1.0f};
        float Roughness = 0.5f;
        float Metallic = 0.0f;
        float Emissive = 0.0f;
    };

    struct ImportedModel
    {
        std::string Name;
        std::vector<ImportedMesh> Meshes;
        std::vector<ImportedMaterial> Materials;
        glm::vec3 BoundsMin = glm::vec3(0.0f);
        glm::vec3 BoundsMax = glm::vec3(0.0f);
        glm::vec3 BoundsCenter = glm::vec3(0.0f);
        glm::vec3 BoundsSize = glm::vec3(0.0f);
        float MaxDimension = 1.0f;
        bool HasSkeleton = false;
        SkeletonAsset Skeleton;
        std::vector<AnimationClip> Animations;
    };

    struct ModelImportOptions
    {
        float Scale = 1.0f;
        bool Triangulate = true;
        bool GenerateNormals = true;
        bool GenerateTangents = false;
        bool JoinIdenticalVertices = true;
        bool LimitBoneWeights = true;
        bool ImportAnimations = true;
        bool ImportSkeleton = true;
    };

    class MeshImporter
    {
    public:
        static bool LoadFromFile(const std::string &path, ImportedModel &out);
        static bool LoadFromFile(const std::string &path, ImportedModel &out,
                                 const ModelImportOptions &options);
        static std::vector<std::string> GetSupportedExtensions();
    };

}
