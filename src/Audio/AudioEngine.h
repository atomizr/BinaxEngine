#pragma once
#include <entt/entt.hpp>
#include <glm/glm.hpp>
#include <cstdint>
#include <memory>
#include <string>
#include "Audio/AudioReverbSettings.h"

namespace Binax {

enum class AudioBus : int
{
    Master   = 0,
    Music    = 1,
    SFX      = 2,
    Ambience = 3,
    UI       = 4
};

struct AudioSoundDesc
{
    std::string Path;
    bool      Stream        = false;
    bool      Loop          = false;
    float     Volume        = 1.0f;
    float     Pitch         = 1.0f;
    AudioBus  Bus           = AudioBus::SFX;
    bool      Spatial3D     = true;
    float     MinDistance   = 1.0f;
    float     MaxDistance   = 25.0f;
    float     Rolloff       = 1.0f;
    float DopplerFactor = 1.0f;
    glm::vec3 Position{0.0f};
    AudioReverbSettings Reverb;
    float ReverbWeight = 0.0f;
};

class AudioEngine
{
public:
    static AudioEngine& Get();

    bool Init();
    void Shutdown();
    bool IsInitialized() const;
    std::string GetDeviceInfo() const;

    bool CreateSound(entt::entity entity, const AudioSoundDesc& desc);
    void DestroySound(entt::entity entity);
    bool HasSound(entt::entity entity) const;

    bool  Play(entt::entity entity);
    void  Stop(entt::entity entity);
    bool  IsPlaying(entt::entity entity) const;
    float GetCursorSeconds(entt::entity entity) const;

    void SetVolume(entt::entity entity, float volume);
    void SetPitch(entt::entity entity, float pitch);
    void SetLoop(entt::entity entity, bool loop);
    void SetSpatialParams(entt::entity entity, bool spatial3D,
                          float minDistance, float maxDistance,
                          float rolloff, float dopplerFactor);
    void SetPosition(entt::entity entity, const glm::vec3& position);
    void SetVelocity(entt::entity entity, const glm::vec3& velocity);

    void UpdateListener(const glm::vec3& position,
                        const glm::vec3& forward,
                        const glm::vec3& up,
                        const glm::vec3& velocity);

    void SetMasterVolume(float volume);
    void SetBusVolume(AudioBus bus, float volume);

    bool PlayTestTone(float frequency = 440.0f, float seconds = 1.0f);
    void SetReverb(entt::entity entity, const AudioReverbSettings &settings, float weight);
    glm::vec3 GetListenerPosition() const;

    uint32_t GetSoundCount() const;

    ~AudioEngine();

private:
    AudioEngine();
    AudioEngine(const AudioEngine&) = delete;
    AudioEngine& operator=(const AudioEngine&) = delete;
    void StopTestTone();

    struct Impl;
    std::unique_ptr<Impl> m_Impl;
};
}