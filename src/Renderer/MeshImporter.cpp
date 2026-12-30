#include "Renderer/MeshImporter.h"
#include "Utils/Log.h"
#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <assimp/postprocess.h>
#include <assimp/material.h>
#include <filesystem>
#include <algorithm>
#include <cmath>
#include <limits>

namespace Binax
{

    namespace
    {

        glm::mat4 ToGlm(const aiMatrix4x4 &m)
        {
            glm::mat4 r(1.0f);
            for (int c = 0; c < 4; ++c)
                for (int w = 0; w < 4; ++w)
                    r[c][w] = m[w][c];
            return r;
        }

        glm::quat ToGlm(const aiQuaternion &q) { return glm::quat(q.w, q.x, q.y, q.z); }
        glm::vec3 ToGlm(const aiVector3D &v) { return glm::vec3(v.x, v.y, v.z); }

        void FlattenNodes(const aiNode *node, int parent, SkeletonAsset &skel)
        {
            const int idx = (int)skel.Nodes.size();
            SkeletonNode n;
            n.Name = node->mName.C_Str();
            n.Parent = parent;
            n.Local = ToGlm(node->mTransformation);
            skel.Nodes.push_back(std::move(n));
            for (unsigned i = 0; i < node->mNumChildren; ++i)
                FlattenNodes(node->mChildren[i], idx, skel);
        }

        void ExtractMeshData(const aiMesh *src, MeshData &dst)
        {
            dst.Vertices.resize(src->mNumVertices);
            for (unsigned i = 0; i < src->mNumVertices; ++i)
            {
                Vertex &v = dst.Vertices[i];
                const aiVector3D &p = src->mVertices[i];
                v.Position = glm::vec3(p.x, p.y, p.z);
                if (src->HasNormals())
                {
                    const aiVector3D &n = src->mNormals[i];
                    v.Normal = glm::vec3(n.x, n.y, n.z);
                }
                else
                {
                    v.Normal = glm::vec3(0.0f, 1.0f, 0.0f);
                }
                if (src->HasTextureCoords(0))
                {
                    const aiVector3D &t = src->mTextureCoords[0][i];
                    v.UV = glm::vec2(t.x, t.y);
                }
                else
                {
                    v.UV = glm::vec2(0.0f);
                }
                v.BoneIndices = glm::u8vec4(0);
                v.BoneWeights = glm::u8vec4(0);
            }
            dst.Indices.reserve(src->mNumFaces * 3);
            auto isFinite3 = [](const glm::vec3 &v)
            {
                return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
            };
            auto isFinite2 = [](const glm::vec2 &v)
            {
                return std::isfinite(v.x) && std::isfinite(v.y);
            };
            uint32_t droppedTris = 0;
            for (unsigned f = 0; f < src->mNumFaces; ++f)
            {
                const aiFace &face = src->mFaces[f];
                if (face.mNumIndices != 3)
                    continue;
                const Vertex &v0 = dst.Vertices[face.mIndices[0]];
                const Vertex &v1 = dst.Vertices[face.mIndices[1]];
                const Vertex &v2 = dst.Vertices[face.mIndices[2]];
                const bool valid =
                    isFinite3(v0.Position) && isFinite3(v0.Normal) && isFinite2(v0.UV) &&
                    isFinite3(v1.Position) && isFinite3(v1.Normal) && isFinite2(v1.UV) &&
                    isFinite3(v2.Position) && isFinite3(v2.Normal) && isFinite2(v2.UV);
                if (!valid)
                {
                    ++droppedTris;
                    continue;
                }
                dst.Indices.push_back(face.mIndices[0]);
                dst.Indices.push_back(face.mIndices[1]);
                dst.Indices.push_back(face.mIndices[2]);
            }
            if (droppedTris > 0)
            {
                BINAX_LOG_WARN("MeshImporter: dropped {} triangle(s) with non-finite vertex data",
                               droppedTris);
            }
        }

        std::string GetTexturePath(const aiMaterial *mat, aiTextureType type)
        {
            aiString texPath;
            if (mat->GetTexture(type, 0, &texPath) != AI_SUCCESS)
                return {};
            const std::string p = texPath.C_Str();
            if (p.empty() || p[0] == '*')
                return {};
            return p;
        }

        int GetOrAddBone(SkeletonAsset &skel, const std::string &name, const glm::mat4 &offset)
        {
            for (size_t i = 0; i < skel.Bones.size(); ++i)
                if (skel.Bones[i].Name == name)
                    return (int)i;
            SkeletonBone b;
            b.Name = name;
            b.Offset = offset;
            auto it = skel.NodeByName.find(name);
            b.Node = (it != skel.NodeByName.end()) ? it->second : -1;
            if (b.Node < 0)
                BINAX_LOG_WARN("MeshImporter: bone '{}' has no node in hierarchy", name);
            skel.Bones.push_back(std::move(b));
            return (int)skel.Bones.size() - 1;
        }

        void ExtractSkin(const aiMesh *mesh, SkeletonAsset &skel, ImportedMesh &out)
        {
            out.HasSkin = mesh->mNumBones > 0;
            if (!out.HasSkin)
                return;

            out.BoneRemap.resize(mesh->mNumBones);
            const size_t vc = out.Data.Vertices.size();
            std::vector<std::vector<std::pair<uint32_t, float>>> influences(vc);
            bool overflowWarned = false;

            for (unsigned b = 0; b < mesh->mNumBones; ++b)
            {
                const aiBone *bone = mesh->mBones[b];
                const std::string name = bone->mName.C_Str();
                out.BoneRemap[b] = (uint32_t)GetOrAddBone(skel, name, ToGlm(bone->mOffsetMatrix));
                if (b >= 256)
                {
                    if (!overflowWarned)
                    {
                        BINAX_LOG_WARN("MeshImporter: mesh '{}' has {} bones (>256); "
                                       "extra bone weights dropped",
                                       mesh->mName.C_Str(), mesh->mNumBones);
                        overflowWarned = true;
                    }
                    continue;
                }
                for (unsigned w = 0; w < bone->mNumWeights; ++w)
                {
                    const aiVertexWeight &vw = bone->mWeights[w];
                    if (vw.mVertexId < vc && vw.mWeight > 0.0f)
                        influences[vw.mVertexId].push_back({b, vw.mWeight});
                }
            }

            for (size_t v = 0; v < vc; ++v)
            {
                auto &inf = influences[v];
                Vertex &vert = out.Data.Vertices[v];
                vert.BoneIndices = glm::u8vec4(0);
                vert.BoneWeights = glm::u8vec4(0);
                if (inf.empty())
                    continue;
                std::sort(inf.begin(), inf.end(),
                          [](const auto &a, const auto &b)
                          { return a.second > b.second; });
                if (inf.size() > 4)
                    inf.resize(4);
                float sum = 0.0f;
                for (const auto &p : inf)
                    sum += p.second;
                if (sum <= 1e-8f)
                    continue;

                int encoded[4] = {0, 0, 0, 0};
                int total = 0;
                int best = 0;
                for (int j = 0; j < (int)inf.size(); ++j)
                {
                    encoded[j] = (int)std::lround(inf[j].second / sum * 255.0f);
                    encoded[j] = std::clamp(encoded[j], 0, 255);
                    total += encoded[j];
                    if (inf[j].second > inf[best].second)
                        best = j;
                }
                encoded[best] = std::clamp(encoded[best] + (255 - total), 0, 255);

                for (int j = 0; j < (int)inf.size(); ++j)
                {
                    vert.BoneIndices[j] = (uint8_t)inf[j].first;
                    vert.BoneWeights[j] = (uint8_t)encoded[j];
                }
            }
        }

        void ExtractAnimations(const aiScene *scene, ImportedModel &out)
        {
            for (unsigned a = 0; a < scene->mNumAnimations; ++a)
            {
                const aiAnimation *anim = scene->mAnimations[a];
                AnimationClip clip;
                clip.Name = anim->mName.C_Str();
                clip.TicksPerSecond = (anim->mTicksPerSecond > 1e-6)
                                          ? (float)anim->mTicksPerSecond
                                          : 25.0f;
                const float tps = clip.TicksPerSecond;
                clip.Duration = (float)(anim->mDuration / tps);

                for (unsigned c = 0; c < anim->mNumChannels; ++c)
                {
                    const aiNodeAnim *ch = anim->mChannels[c];
                    AnimationChannel channel;
                    channel.NodeName = ch->mNodeName.C_Str();
                    channel.Positions.reserve(ch->mNumPositionKeys);
                    for (unsigned k = 0; k < ch->mNumPositionKeys; ++k)
                        channel.Positions.push_back({(float)(ch->mPositionKeys[k].mTime / tps),
                                                     ToGlm(ch->mPositionKeys[k].mValue)});
                    channel.Rotations.reserve(ch->mNumRotationKeys);
                    for (unsigned k = 0; k < ch->mNumRotationKeys; ++k)
                        channel.Rotations.push_back({(float)(ch->mRotationKeys[k].mTime / tps),
                                                     ToGlm(ch->mRotationKeys[k].mValue)});
                    channel.Scales.reserve(ch->mNumScalingKeys);
                    for (unsigned k = 0; k < ch->mNumScalingKeys; ++k)
                        channel.Scales.push_back({(float)(ch->mScalingKeys[k].mTime / tps),
                                                  ToGlm(ch->mScalingKeys[k].mValue)});
                    clip.Channels.push_back(std::move(channel));
                }
                if (clip.Name.empty())
                    clip.Name = "Anim_" + std::to_string(a);
                clip.Rebuild();
                out.Animations.push_back(std::move(clip));
            }
        }

    }

    bool MeshImporter::LoadFromFile(const std::string &path, ImportedModel &out)
    {
        return LoadFromFile(path, out, ModelImportOptions{});
    }

    bool MeshImporter::LoadFromFile(const std::string &path, ImportedModel &out,
                                    const ModelImportOptions &options)
    {
        Assimp::Importer importer;
        unsigned int flags = aiProcess_SortByPType;
        if (options.Triangulate)          flags |= aiProcess_Triangulate;
        if (options.GenerateNormals)      flags |= aiProcess_GenSmoothNormals;
        if (options.GenerateTangents)     flags |= aiProcess_CalcTangentSpace;
        if (options.JoinIdenticalVertices) flags |= aiProcess_JoinIdenticalVertices;
        if (options.LimitBoneWeights)     flags |= aiProcess_LimitBoneWeights;

        const aiScene *scene = importer.ReadFile(path, flags);
        if (!scene || !scene->mRootNode)
        {
            BINAX_LOG_ERROR("MeshImporter: '{}' failed: {}",
                            path, importer.GetErrorString());
            return false;
        }

        const bool hasMeshes = scene->mNumMeshes > 0;
        const bool hasAnims = scene->mNumAnimations > 0;
        if (!hasMeshes && !hasAnims)
        {
            BINAX_LOG_ERROR("MeshImporter: '{}' contains no meshes and no animations", path);
            return false;
        }
        if ((scene->mFlags & AI_SCENE_FLAGS_INCOMPLETE) && !hasAnims)
        {
            BINAX_LOG_ERROR("MeshImporter: '{}' incomplete scene: {}",
                            path, importer.GetErrorString());
            return false;
        }
        if (!hasMeshes)
        {
            BINAX_LOG_INFO("MeshImporter: '{}' is animation-only ({} clips)",
                           path, scene->mNumAnimations);
        }

        out = {};
        out.Name = std::filesystem::path(path).stem().string();

        size_t totalTris = 0;
        if (hasMeshes)
        {
            bool anyBones = false;
            for (unsigned i = 0; i < scene->mNumMeshes; ++i)
                if (scene->mMeshes[i]->mNumBones > 0)
                    anyBones = true;

            if (anyBones)
            {
                out.HasSkeleton = true;
                out.Skeleton.Name = out.Name;
                FlattenNodes(scene->mRootNode, -1, out.Skeleton);
                out.Skeleton.GlobalInverse =
                    glm::inverse(ToGlm(scene->mRootNode->mTransformation));
                for (int i = 0; i < (int)out.Skeleton.Nodes.size(); ++i)
                    out.Skeleton.NodeByName.emplace(out.Skeleton.Nodes[i].Name, i);
            }

            out.Materials.resize(scene->mNumMaterials);
            for (unsigned i = 0; i < scene->mNumMaterials; ++i)
            {
                const aiMaterial *m = scene->mMaterials[i];
                ImportedMaterial &im = out.Materials[i];
                aiString name;
                if (m->Get(AI_MATKEY_NAME, name) == AI_SUCCESS && name.length > 0)
                    im.Name = name.C_Str();
                else
                    im.Name = out.Name + "_Mat" + std::to_string(i);
                im.AlbedoPath = GetTexturePath(m, aiTextureType_BASE_COLOR);
                if (im.AlbedoPath.empty())
                    im.AlbedoPath = GetTexturePath(m, aiTextureType_DIFFUSE);
                im.NormalPath = GetTexturePath(m, aiTextureType_NORMALS);
                if (im.NormalPath.empty())
                    im.NormalPath = GetTexturePath(m, aiTextureType_HEIGHT);
                im.MetallicPath = GetTexturePath(m, aiTextureType_METALNESS);
                im.RoughnessPath = GetTexturePath(m, aiTextureType_DIFFUSE_ROUGHNESS);
                im.AOPath = GetTexturePath(m, aiTextureType_AMBIENT_OCCLUSION);
                im.EmissivePath = GetTexturePath(m, aiTextureType_EMISSIVE);
                aiColor3D color(1.0f, 1.0f, 1.0f);
                if (m->Get(AI_MATKEY_BASE_COLOR, color) == AI_SUCCESS ||
                    m->Get(AI_MATKEY_COLOR_DIFFUSE, color) == AI_SUCCESS)
                {
                    im.Albedo[0] = color.r;
                    im.Albedo[1] = color.g;
                    im.Albedo[2] = color.b;
                }
                float factor = 0.5f;
                if (m->Get(AI_MATKEY_ROUGHNESS_FACTOR, factor) == AI_SUCCESS)
                    im.Roughness = factor;
                factor = 0.0f;
                if (m->Get(AI_MATKEY_METALLIC_FACTOR, factor) == AI_SUCCESS)
                    im.Metallic = factor;
            }

            out.Meshes.resize(scene->mNumMeshes);
            for (unsigned i = 0; i < scene->mNumMeshes; ++i)
            {
                const aiMesh *mesh = scene->mMeshes[i];
                ImportedMesh &im = out.Meshes[i];
                im.Name = mesh->mName.C_Str();
                if (im.Name.empty())
                    im.Name = "Mesh_" + std::to_string(i);
                im.MaterialIndex = mesh->mMaterialIndex;
                ExtractMeshData(mesh, im.Data);
                if (anyBones)
                    ExtractSkin(mesh, out.Skeleton, im);
                totalTris += im.Data.Indices.size() / 3;
            }

            if (out.HasSkeleton)
                out.Skeleton.Rebuild();

            out.BoundsMin = glm::vec3(std::numeric_limits<float>::max());
            out.BoundsMax = glm::vec3(-std::numeric_limits<float>::max());
            for (const auto &im : out.Meshes)
            {
                for (const auto &v : im.Data.Vertices)
                {
                    if (!std::isfinite(v.Position.x) ||
                        !std::isfinite(v.Position.y) ||
                        !std::isfinite(v.Position.z))
                        continue;
                    out.BoundsMin = glm::min(out.BoundsMin, v.Position);
                    out.BoundsMax = glm::max(out.BoundsMax, v.Position);
                }
            }
            if (out.BoundsMin.x > out.BoundsMax.x)
            {
                out.BoundsMin = glm::vec3(-0.5f);
                out.BoundsMax = glm::vec3(0.5f);
            }
            out.BoundsCenter = (out.BoundsMin + out.BoundsMax) * 0.5f;
            out.BoundsSize = out.BoundsMax - out.BoundsMin;
            out.MaxDimension = glm::max(glm::max(out.BoundsSize.x, out.BoundsSize.y),
                                        out.BoundsSize.z);
            if (!std::isfinite(out.MaxDimension) || out.MaxDimension < 1e-6f)
            {
                BINAX_LOG_WARN("MeshImporter: '{}' has degenerate bounds, "
                               "using 1.0 as max dimension",
                               path);
                out.MaxDimension = 1.0f;
            }
        }

        ExtractAnimations(scene, out);
        if (!options.ImportAnimations)
            out.Animations.clear();
        if (!options.ImportSkeleton)
        {
            out.HasSkeleton = false;
            out.Skeleton = {};
            for (auto &mesh : out.Meshes)
            {
                mesh.HasSkin = false;
                mesh.BoneRemap.clear();
            }
        }
        const float scale = options.Scale;
        if (std::isfinite(scale) && scale > 0.0f && std::abs(scale - 1.0f) > 1e-6f)
        {
            for (auto &mesh : out.Meshes)
                for (auto &vertex : mesh.Data.Vertices)
                    vertex.Position *= scale;
            out.BoundsMin *= scale;
            out.BoundsMax *= scale;
            out.BoundsCenter *= scale;
            out.BoundsSize *= scale;
            out.MaxDimension *= scale;
            if (out.HasSkeleton)
            {
                for (auto &node : out.Skeleton.Nodes)
                {
                    node.Local[3] *= scale;
                    node.DefaultPosition *= scale;
                }
                for (auto &bone : out.Skeleton.Bones)
                    bone.Offset[3] *= scale;
                out.Skeleton.GlobalInverse[3] /= scale;
                out.Skeleton.Rebuild();
            }
            for (auto &clip : out.Animations)
                for (auto &channel : clip.Channels)
                    for (auto &key : channel.Positions)
                        key.Value *= scale;
        }

        BINAX_LOG_INFO("MeshImporter: '{}' loaded — {} meshes, {} materials, {} tris, "
                       "{} bones, {} clips",
                       path, out.Meshes.size(), out.Materials.size(), totalTris,
                       out.Skeleton.Bones.size(), out.Animations.size());
        return true;
    }

    std::vector<std::string> MeshImporter::GetSupportedExtensions()
    {
        return {".obj", ".fbx", ".gltf", ".glb", ".dae",
                ".3ds", ".stl", ".ply", ".blend", ".x"};
    }

}
