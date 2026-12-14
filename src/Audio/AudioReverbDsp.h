#pragma once
#include "Audio/AudioReverbSettings.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace Binax {

// Schroeder / Freeverb: predelay -> one-pole LPF -> 4 parallel combs -> 2 series allpasses.
// Все аллокации только в Init() (main thread). Process() не аллоцирует, не бросает
// исключений и не использует RTTI. Выход — WET ONLY (dry идёт отдельной веткой графа).
// Уровни Room / RoomHF / Reflections / Reverb хранятся в миллибелях (100 = 1 дБ).
class AudioReverbDsp
{
public:
    void Init(uint32_t sampleRate)
    {
        m_SampleRate = std::clamp<uint32_t>(sampleRate, 8000u, 192000u);
        const float rate = static_cast<float>(m_SampleRate);
        const float scale = rate / 44100.0f;

        static const uint32_t kCombTuning[4] = { 1116u, 1188u, 1277u, 1356u };
        static const uint32_t kApTuning[2]   = { 556u, 441u };

        for (int i = 0; i < 4; ++i)
        {
            m_Comb[i].Size = std::max(16u, static_cast<uint32_t>(kCombTuning[i] * scale));
            m_Comb[i].Buffer.assign(m_Comb[i].Size, 0.0f);
            m_Comb[i].Index = 0;
            m_Comb[i].FilterStore = 0.0f;
        }
        for (int i = 0; i < 2; ++i)
        {
            m_Allpass[i].Size = std::max(16u, static_cast<uint32_t>(kApTuning[i] * scale));
            m_Allpass[i].Buffer.assign(m_Allpass[i].Size, 0.0f);
            m_Allpass[i].Index = 0;
        }

        m_PreDelaySize = std::max(64u, static_cast<uint32_t>(0.35f * rate));
        m_PreDelay.assign(m_PreDelaySize, 0.0f);
        m_PreIndex = 0;

        m_SmoothAlpha = 1.0f - std::exp(-1.0f / (0.020f * rate));
        m_LpState = 0.0f;
        m_WetSmoothed = 0.0f;
        m_RoomSmoothed = 0.0f;
        m_Idle = false;
        m_HasSettings = false;

        SetSettings(AudioReverbSettings{});
        SetWet(0.0f);
    }

    void Reset()
    {
        for (int i = 0; i < 4; ++i)
        {
            std::fill(m_Comb[i].Buffer.begin(), m_Comb[i].Buffer.end(), 0.0f);
            m_Comb[i].Index = 0;
            m_Comb[i].FilterStore = 0.0f;
        }
        for (int i = 0; i < 2; ++i)
        {
            std::fill(m_Allpass[i].Buffer.begin(), m_Allpass[i].Buffer.end(), 0.0f);
            m_Allpass[i].Index = 0;
        }
        std::fill(m_PreDelay.begin(), m_PreDelay.end(), 0.0f);
        m_PreIndex = 0;
        m_LpState = 0.0f;
        m_WetSmoothed = 0.0f;
        m_RoomSmoothed = 0.0f;
    }

    void SetSettings(const AudioReverbSettings& settings)
    {
        if (m_HasSettings && SameParams(settings))
            return;

        AudioReverbSettings s = settings;
        s.Clamp();
        m_Last = s;
        m_HasSettings = true;

        const float rate = static_cast<float>(m_SampleRate > 0 ? m_SampleRate : 48000u);
        const float decay = std::max(s.DecayTime, 0.1f);
        const float densityScale = 0.60f + 0.40f * (s.Density / 100.0f);

        // Feedback из времени затухания (-60 дБ за DecayTime) + нормировка
        // суммарной мощности 4 гребёнок, чтобы уровень не зависел от DecayTime.
        float powerSum = 0.0f;
        for (int i = 0; i < 4; ++i)
        {
            const float loopSeconds = static_cast<float>(m_Comb[i].Size) / rate;
            float fb = std::pow(10.0f, -3.0f * loopSeconds / decay);
            fb *= densityScale;
            fb = std::clamp(fb, 0.0f, 0.99f);
            m_Comb[i].Feedback = fb;
            m_Comb[i].Damp = std::clamp(1.0f - s.DecayHFRatio, 0.0f, 0.95f);
            powerSum += 1.0f / std::max(1.0f - fb * fb, 1e-4f);
        }
        m_CombNorm = 1.0f / std::sqrt(std::max(powerSum, 1e-4f));

        const float apGain = 0.25f + 0.45f * (s.Diffusion / 100.0f);
        for (int i = 0; i < 2; ++i)
            m_Allpass[i].Feedback = std::clamp(apGain, 0.0f, 0.70f);

        // One-pole LPF: fc подбираем так, чтобы на HFReference усиление == RoomHF.
        const float hfGain = std::clamp(AudioReverbMbToGain(s.RoomHF), 0.0001f, 0.9999f);
        const float denom = std::sqrt(std::max(1.0f - hfGain * hfGain, 1e-6f));
        const float fc = std::clamp(s.HFReference * hfGain / denom, 20.0f, rate * 0.45f);
        m_LpAlpha = 1.0f - std::exp(-6.28318530718f * fc / rate);

        if (m_PreDelaySize > 0)
        {
            const uint32_t maxTap = m_PreDelaySize - 1;
            m_ReflDelay = std::min(static_cast<uint32_t>(s.ReflectionsDelay * rate), maxTap);
            m_LateDelay = std::min(static_cast<uint32_t>(s.ReverbDelay * rate), maxTap);
        }

        m_ReflGain   = std::min(AudioReverbMbToGain(s.Reflections), 4.0f);
        m_LateGain   = std::min(AudioReverbMbToGain(s.Reverb), 8.0f);
        m_RoomTarget = AudioReverbMbToGain(s.Room);
        m_PresetWet  = s.WetMix;
        m_InputGain  = 0.8f;
    }

    void SetWet(float zoneWeight)
    {
        m_ZoneWeight = std::clamp(zoneWeight, 0.0f, 1.0f);
    }

    uint32_t GetSampleRate() const { return m_SampleRate; }

    void Process(float* pFrames, uint32_t frameCount, uint32_t channels)
    {
        if (!pFrames || frameCount == 0 || channels == 0 || m_PreDelaySize == 0)
            return;

        const float wetTarget = m_PresetWet * m_ZoneWeight;
        if (wetTarget <= 1e-4f && m_WetSmoothed <= 1e-4f)
        {
            std::memset(pFrames, 0,
                        sizeof(float) * static_cast<size_t>(frameCount) * channels);
            if (!m_Idle)
            {
                Reset();
                m_Idle = true;
            }
            return;
        }
        m_Idle = false;

        const float invChannels = 1.0f / static_cast<float>(channels);

        for (uint32_t f = 0; f < frameCount; ++f)
        {
            float* frame = pFrames + static_cast<size_t>(f) * channels;

            float in = 0.0f;
            for (uint32_t c = 0; c < channels; ++c)
                in += frame[c];
            in *= invChannels;

            m_PreDelay[m_PreIndex] = in;
            const uint32_t reflIdx =
                (m_PreIndex + m_PreDelaySize - m_ReflDelay) % m_PreDelaySize;
            const uint32_t lateIdx =
                (m_PreIndex + m_PreDelaySize - m_LateDelay) % m_PreDelaySize;
            const float early  = m_PreDelay[reflIdx];
            const float lateIn = m_PreDelay[lateIdx];
            if (++m_PreIndex >= m_PreDelaySize)
                m_PreIndex = 0;

            m_LpState += m_LpAlpha * (lateIn - m_LpState);
            if (std::abs(m_LpState) < 1e-20f)
                m_LpState = 0.0f;
            const float x = m_LpState * m_InputGain;

            float acc = 0.0f;
            for (int i = 0; i < 4; ++i)
                acc += ProcessComb(m_Comb[i], x);
            acc *= m_CombNorm;
            acc = ProcessAllpass(m_Allpass[0], acc);
            acc = ProcessAllpass(m_Allpass[1], acc);

            m_WetSmoothed  += m_SmoothAlpha * (wetTarget    - m_WetSmoothed);
            m_RoomSmoothed += m_SmoothAlpha * (m_RoomTarget - m_RoomSmoothed);

            float wet = (early * m_ReflGain + acc * m_LateGain)
                      * m_RoomSmoothed * m_WetSmoothed;

            // NaN-safe clamp: любое не-число или выход за пределы гасим в ноль.
            if (!(wet > -8.0f && wet < 8.0f))
                wet = 0.0f;

            for (uint32_t c = 0; c < channels; ++c)
                frame[c] = wet;
        }
    }

private:
    struct Comb
    {
        std::vector<float> Buffer;
        uint32_t Size = 0;
        uint32_t Index = 0;
        float FilterStore = 0.0f;
        float Feedback = 0.0f;
        float Damp = 0.0f;
    };

    struct Allpass
    {
        std::vector<float> Buffer;
        uint32_t Size = 0;
        uint32_t Index = 0;
        float Feedback = 0.5f;
    };

    bool SameParams(const AudioReverbSettings& s) const
    {
        return m_Last.Room             == s.Room
            && m_Last.RoomHF           == s.RoomHF
            && m_Last.DecayTime        == s.DecayTime
            && m_Last.DecayHFRatio     == s.DecayHFRatio
            && m_Last.Reflections      == s.Reflections
            && m_Last.ReflectionsDelay == s.ReflectionsDelay
            && m_Last.Reverb           == s.Reverb
            && m_Last.ReverbDelay      == s.ReverbDelay
            && m_Last.Diffusion        == s.Diffusion
            && m_Last.Density          == s.Density
            && m_Last.HFReference      == s.HFReference
            && m_Last.WetMix           == s.WetMix;
    }

    static inline float ProcessComb(Comb& c, float in)
    {
        if (c.Size == 0)
            return 0.0f;
        const float out = c.Buffer[c.Index];
        float store = out * (1.0f - c.Damp) + c.FilterStore * c.Damp;
        if (std::abs(store) < 1e-20f)
            store = 0.0f;
        c.FilterStore = store;
        c.Buffer[c.Index] = in + store * c.Feedback;
        if (++c.Index >= c.Size)
            c.Index = 0;
        return out;
    }

    static inline float ProcessAllpass(Allpass& a, float in)
    {
        if (a.Size == 0)
            return in;
        const float bufOut = a.Buffer[a.Index];
        const float out = -in + bufOut;
        a.Buffer[a.Index] = in + bufOut * a.Feedback;
        if (++a.Index >= a.Size)
            a.Index = 0;
        return out;
    }

    Comb     m_Comb[4];
    Allpass  m_Allpass[2];
    std::vector<float> m_PreDelay;
    uint32_t m_PreDelaySize = 0;
    uint32_t m_PreIndex = 0;
    uint32_t m_ReflDelay = 0;
    uint32_t m_LateDelay = 0;
    uint32_t m_SampleRate = 0;

    AudioReverbSettings m_Last;
    bool  m_HasSettings = false;
    bool  m_Idle = false;
    float m_CombNorm = 0.25f;
    float m_LpAlpha = 1.0f;
    float m_LpState = 0.0f;
    float m_InputGain = 0.8f;
    float m_ReflGain = 0.0f;
    float m_LateGain = 0.0f;
    float m_RoomTarget = 0.0f;
    float m_RoomSmoothed = 0.0f;
    float m_PresetWet = 0.0f;
    float m_ZoneWeight = 0.0f;
    float m_WetSmoothed = 0.0f;
    float m_SmoothAlpha = 0.001f;
};
}