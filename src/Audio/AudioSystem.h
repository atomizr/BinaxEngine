#pragma once
#include <entt/entt.hpp>
#include <glm/glm.hpp>
#include <algorithm>
#include <cstdint>
#include <unordered_map>
#include <unordered_set>
#include "Audio/AudioEngine.h"
#if !defined(BINAX_RUNTIME_ONLY)
#include "Assets/AssetSystem.h"
#else
namespace Binax
{
// Runtime audio only needs the import defaults that are already baked into
// component values.  Keeping this POD local avoids dragging the editor asset
// database (and its Assimp-backed model importers) into BinaxRuntime.
struct AudioImportSettings
{
    float gain = 1.0f;
    float pitch = 1.0f;
    bool loop = false;
    bool stream = false;
};
}
#endif
#include "ECS/Components/AudioSourceComponent.h"
#include "ECS/Components/Transform.h"
#include "ECS/Components/WorldTransform.h"
#include "ECS/Components/EntityFlags.h"
#include "Utils/Log.h"
#include "Audio/AudioReverbZoneSolver.h"

namespace Binax
{

    class AudioSystem
    {
    public:
        static void Update(entt::registry &registry, float delta)
        {
            auto &audio = AudioEngine::Get();
            if (!audio.IsInitialized())
                return;

            struct Runtime
            {
                uint64_t Signature = 0;
                glm::vec3 LastPos{0.0f};
                bool HasLastPos = false;
                bool LoadFailed = false;
            };
            static std::unordered_map<entt::entity, Runtime> s_Runtime;
            
            static std::unordered_set<entt::entity> s_LoggedFailures;

            auto isEnabled = [&registry](entt::entity e)
            {
                return !registry.any_of<EntityFlags>(e) ||
                       registry.get<EntityFlags>(e).Enabled;
            };

            
            for (auto it = s_Runtime.begin(); it != s_Runtime.end();)
            {
                const entt::entity e = it->first;
                const bool keep = registry.valid(e) &&
                                  registry.all_of<Transform, AudioSourceComponent>(e) &&
                                  isEnabled(e);
                if (!keep)
                {
                    audio.DestroySound(e);
                    s_LoggedFailures.erase(e);
                    it = s_Runtime.erase(it);
                }
                else
                {
                    ++it;
                }
            }

            const float invDt = 1.0f / std::max(delta, 1e-4f);
            const glm::vec3 listenerPos = audio.GetListenerPosition();
            auto view = registry.view<Transform, AudioSourceComponent>();
            for (auto e : view)
            {
                if (!isEnabled(e))
                    continue;

                const auto &ac = view.get<AudioSourceComponent>(e);
                const glm::vec3 pos = WorldPosition(registry, e);
                const uint64_t sig = ComputeSignature(ac);

                // Project audio assets keep their import defaults in .bxspec.
                // The component values remain the per-instance overrides; the
                // importer gain/pitch/loop/stream settings are layered on top.
                AudioImportSettings importedAudio;
                bool hasImportedAudio = false;
#if !defined(BINAX_RUNTIME_ONLY)
                if (AssetSystem::Get().HasProject())
                {
                    AssetGuid audioGuid;
                    AssetMeta audioMeta;
                    if (AssetSystem::Get().FindGuidBySource(ac.ClipPath, audioGuid) &&
                        AssetSystem::Get().GetMeta(audioGuid, audioMeta) &&
                        audioMeta.type == AssetType::Audio)
                    {
                        importedAudio = audioMeta.audio;
                        hasImportedAudio = true;
                    }
                }
#endif
                const float importedGain = hasImportedAudio ? importedAudio.gain : 1.0f;
                const float importedPitch = hasImportedAudio ? importedAudio.pitch : 1.0f;

                auto it = s_Runtime.find(e);
                if (it == s_Runtime.end() || it->second.Signature != sig)
                {
                    const bool wasPlaying =
                        (it != s_Runtime.end()) && audio.IsPlaying(e);
                    audio.DestroySound(e);
                    s_LoggedFailures.erase(e);

                    Runtime &fresh = s_Runtime[e];
                    fresh.Signature = sig;
                    fresh.HasLastPos = false;
                    fresh.LoadFailed = false;

                    if (ac.ClipPath.empty())
                    {
                        if (s_LoggedFailures.insert(e).second)
                            BINAX_LOG_WARN("AudioSystem: entity {} has empty ClipPath",
                                           static_cast<uint32_t>(e));
                        fresh.LoadFailed = true;
                    }
                    else
                    {
                        AudioSoundDesc desc;
                        desc.Path = ac.ClipPath;
                        desc.Stream = ac.Stream || (hasImportedAudio && importedAudio.stream);
                        desc.Loop = ac.Loop || (hasImportedAudio && importedAudio.loop);
                        desc.Volume = ac.Volume * importedGain;
                        desc.Pitch = ac.Pitch * importedPitch;
                        desc.Bus = ac.Bus;
                        desc.Spatial3D = (ac.Spatial == AudioSpatialMode::Mode3D);
                        desc.MinDistance = ac.MinDistance;
                        desc.MaxDistance = ac.MaxDistance;
                        desc.Rolloff = ac.Rolloff;
                        desc.DopplerFactor = ac.DopplerFactor;
                        desc.Position = pos;
                        const AudioReverbResult rvInit = AudioReverbZoneSolver::Solve(
                            registry, ac, pos, listenerPos);
                        desc.Reverb = rvInit.Settings;
                        desc.ReverbWeight = rvInit.Weight;
                        BINAX_LOG_INFO("AudioSystem: creating sound for entity {} "
                                       "(playOnStart={}, wasPlaying={})",
                                       static_cast<uint32_t>(e),
                                       ac.PlayOnStart, wasPlaying);

                        if (audio.CreateSound(e, desc))
                        {
                            if (ac.PlayOnStart || wasPlaying)
                            {
                                if (audio.Play(e))
                                    BINAX_LOG_INFO("AudioSystem: entity {} PLAYING",
                                                   static_cast<uint32_t>(e));
                                else
                                    BINAX_LOG_ERROR("AudioSystem: entity {} Play() returned false",
                                                    static_cast<uint32_t>(e));
                            }
                            else
                            {
                                BINAX_LOG_INFO("AudioSystem: entity {} created but NOT playing "
                                               "(playOnStart=false, wasPlaying=false)",
                                               static_cast<uint32_t>(e));
                            }
                        }
                        else
                        {
                            fresh.LoadFailed = true;
                            if (s_LoggedFailures.insert(e).second)
                                BINAX_LOG_ERROR("AudioSystem: entity {} CreateSound FAILED "
                                                "(check AudioEngine log above for details)",
                                                static_cast<uint32_t>(e));
                        }
                    }
                }

                Runtime &rt = s_Runtime[e];

                
                if (rt.LoadFailed)
                    continue;

                glm::vec3 vel(0.0f);
                if (rt.HasLastPos)
                {
                    vel = (pos - rt.LastPos) * invDt;
                    const float speed = glm::length(vel);
                    if (speed > 100.0f)
                        vel *= 100.0f / speed;
                }
                rt.LastPos = pos;
                rt.HasLastPos = true;

                audio.SetVolume(e, ac.Volume * importedGain);
                audio.SetPitch(e, ac.Pitch * importedPitch);
                audio.SetLoop(e, ac.Loop || (hasImportedAudio && importedAudio.loop));
                audio.SetSpatialParams(e,
                                       ac.Spatial == AudioSpatialMode::Mode3D,
                                       ac.MinDistance, ac.MaxDistance, ac.Rolloff, ac.DopplerFactor);
                audio.SetPosition(e, pos);
                audio.SetVelocity(e, vel);
                const AudioReverbResult rv = AudioReverbZoneSolver::Solve(
                    registry, ac, pos, listenerPos);
                audio.SetReverb(e, rv.Settings, rv.Weight);
            }
        }

    private:
        static glm::vec3 WorldPosition(entt::registry &registry, entt::entity e)
        {
            if (const auto *wt = registry.try_get<WorldTransform>(e))
                return glm::vec3(wt->Matrix[3]);
            return glm::vec3(registry.get<Transform>(e).GetModelMatrix()[3]);
        }

        static uint64_t ComputeSignature(const AudioSourceComponent &ac)
        {
            uint64_t h = 1469598103934665603ull;
            auto mix = [&h](uint32_t v)
            {
                h ^= v;
                h *= 1099511628211ull;
            };
            for (char c : ac.ClipPath)
                mix(static_cast<uint32_t>(static_cast<unsigned char>(c)));
            mix(ac.Stream ? 1u : 0u);
            mix(static_cast<uint32_t>(ac.Bus));
            mix(static_cast<uint32_t>(ac.Spatial));
            return h;
        }
    };
}
