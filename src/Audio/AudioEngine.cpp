#include "Audio/AudioEngine.h"
#include "Audio/AudioReverbDsp.h"
#include "Utils/Log.h"
#include "Utils/Paths.h"
#include "Utils/FileIO.h"
#include <miniaudio/miniaudio.h>
#include <atomic>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <unordered_map>
#include <vector>
#include <string>
#ifdef _WIN32
#include <float.h>
#endif

namespace Binax
{

    namespace
    {

        constexpr int kBusGroupCount = 4;

        int BusGroupIndex(AudioBus bus)
        {
            switch (bus)
            {
            case AudioBus::Music:
                return 0;
            case AudioBus::SFX:
                return 1;
            case AudioBus::Ambience:
                return 2;
            case AudioBus::UI:
                return 3;
            default:
                return -1;
            }
        }

#ifdef _WIN32
        struct FpGuard
        {
            unsigned int prev = 0;
            FpGuard()
            {
                _controlfp_s(&prev, 0, 0);
                unsigned int cur = 0;
                _controlfp_s(&cur, _MCW_EM, _MCW_EM);
            }
            ~FpGuard()
            {
                unsigned int cur = 0;
                _controlfp_s(&cur, prev, _MCW_EM);
            }
        };
#else
        struct FpGuard
        {
        };
#endif

        const char *BackendName(ma_backend backend)
        {
            switch (backend)
            {
            case ma_backend_wasapi:
                return "WASAPI";
            case ma_backend_dsound:
                return "DirectSound";
            case ma_backend_winmm:
                return "WinMM";
            default:
                return "other";
            }
        }

        // --- Custom VFS callbacks (first param is ma_vfs*, per miniaudio 0.11.x API) ---

        static ma_result VfsOpen(ma_vfs *pVFS, const char *pFilePath,
                                 ma_uint32 openMode, ma_vfs_file *pFile)
        {
            (void)pVFS;
            if (!pFile)
                return MA_INVALID_ARGS;
            if ((openMode & MA_OPEN_MODE_WRITE) != 0)
                return MA_INVALID_OPERATION;
            std::FILE *f = OpenFileUtf8(pFilePath ? pFilePath : "");
            if (!f)
                return MA_DOES_NOT_EXIST;
            *pFile = reinterpret_cast<ma_vfs_file>(f);
            return MA_SUCCESS;
        }

        static ma_result VfsOpenW(ma_vfs *pVFS, const wchar_t *pFilePath,
                                  ma_uint32 openMode, ma_vfs_file *pFile)
        {
            (void)pVFS;
            if (!pFile)
                return MA_INVALID_ARGS;
            if ((openMode & MA_OPEN_MODE_WRITE) != 0)
                return MA_INVALID_OPERATION;
#ifdef _WIN32
            std::FILE *f = _wfopen(pFilePath ? pFilePath : L"", L"rb");
            if (!f)
                return MA_DOES_NOT_EXIST;
            *pFile = reinterpret_cast<ma_vfs_file>(f);
            return MA_SUCCESS;
#else
            (void)pFilePath;
            return MA_NOT_IMPLEMENTED;
#endif
        }

        static ma_result VfsClose(ma_vfs *pVFS, ma_vfs_file file)
        {
            (void)pVFS;
            if (!file)
                return MA_INVALID_ARGS;
            std::fclose(reinterpret_cast<std::FILE *>(file));
            return MA_SUCCESS;
        }

        static ma_result VfsRead(ma_vfs *pVFS, ma_vfs_file file,
                                 void *pDst, size_t sizeInBytes, size_t *pBytesRead)
        {
            (void)pVFS;
            if (!file || !pDst)
                return MA_INVALID_ARGS;
            const size_t n = std::fread(pDst, 1, sizeInBytes,
                                        reinterpret_cast<std::FILE *>(file));
            if (pBytesRead)
                *pBytesRead = n;
            return MA_SUCCESS;
        }

        static ma_result VfsWrite(ma_vfs *pVFS, ma_vfs_file file,
                                  const void *pSrc, size_t sizeInBytes,
                                  size_t *pBytesWritten)
        {
            (void)pVFS;
            (void)file;
            (void)pSrc;
            (void)sizeInBytes;
            if (pBytesWritten)
                *pBytesWritten = 0;
            return MA_NOT_IMPLEMENTED;
        }

        static ma_result VfsSeek(ma_vfs *pVFS, ma_vfs_file file,
                                 ma_int64 offset, ma_seek_origin origin)
        {
            (void)pVFS;
            if (!file)
                return MA_INVALID_ARGS;
            int whence = SEEK_SET;
            if (origin == ma_seek_origin_current)
                whence = SEEK_CUR;
            else if (origin == ma_seek_origin_end)
                whence = SEEK_END;
#ifdef _WIN32
            if (_fseeki64(reinterpret_cast<std::FILE *>(file),
                          static_cast<long long>(offset), whence) != 0)
                return MA_ERROR;
#else
            if (std::fseek(reinterpret_cast<std::FILE *>(file),
                           static_cast<long>(offset), whence) != 0)
                return MA_ERROR;
#endif
            return MA_SUCCESS;
        }

        static ma_result VfsTell(ma_vfs *pVFS, ma_vfs_file file, ma_int64 *pCursor)
        {
            (void)pVFS;
            if (!file || !pCursor)
                return MA_INVALID_ARGS;
#ifdef _WIN32
            *pCursor = static_cast<ma_int64>(
                _ftelli64(reinterpret_cast<std::FILE *>(file)));
#else
            *pCursor = static_cast<ma_int64>(
                std::ftell(reinterpret_cast<std::FILE *>(file)));
#endif
            return MA_SUCCESS;
        }

        static ma_result VfsInfo(ma_vfs *pVFS, ma_vfs_file file, ma_file_info *pInfo)
        {
            (void)pVFS;
            if (!file || !pInfo)
                return MA_INVALID_ARGS;
            std::FILE *f = reinterpret_cast<std::FILE *>(file);
#ifdef _WIN32
            const long long cur = _ftelli64(f);
            _fseeki64(f, 0, SEEK_END);
            const long long size = _ftelli64(f);
            _fseeki64(f, cur, SEEK_SET);
#else
            const long cur = std::ftell(f);
            std::fseek(f, 0, SEEK_END);
            const long size = std::ftell(f);
            std::fseek(f, cur, SEEK_SET);
#endif
            pInfo->sizeInBytes = static_cast<ma_uint64>(size < 0 ? 0 : size);
            return MA_SUCCESS;
        }

        // BinaxVfs: first field MUST be ma_vfs_callbacks (miniaudio casts ma_vfs* to it)
        struct BinaxVfs
        {
            ma_vfs_callbacks Callbacks;
        };

        static const ma_vfs_callbacks kBinaxVfsCallbacks = {
            VfsOpen, VfsOpenW, VfsClose, VfsRead,
            VfsWrite, VfsSeek, VfsTell, VfsInfo};
        struct BinaxReverbNode
        {
            ma_node_base Base;
            AudioReverbDsp *Dsp = nullptr;
            ma_uint32 Channels = 2;
        };
        static void ReverbOnProcess(ma_node *pNode,
                                    const float **ppFramesIn, ma_uint32 *pFrameCountIn,
                                    float **ppFramesOut, ma_uint32 *pFrameCountOut)
        {
            BinaxReverbNode *node = static_cast<BinaxReverbNode *>(pNode);
            if (!node || !ppFramesOut || !pFrameCountOut)
                return;
            float *out = ppFramesOut[0];
            if (!out)
                return;
            const ma_uint32 outFrames = *pFrameCountOut;
            if (outFrames == 0)
            {
                if (pFrameCountIn)
                    *pFrameCountIn = 0;
                return;
            }
            const ma_uint32 ch = (node->Channels > 0) ? node->Channels : 1u;
            ma_uint32 inFrames = pFrameCountIn ? *pFrameCountIn : 0u;
            if (inFrames > outFrames)
                inFrames = outFrames;
            const float *in = (ppFramesIn && inFrames > 0) ? ppFramesIn[0] : nullptr;
            if (inFrames > 0)
            {
                const size_t inBytes = sizeof(float) * static_cast<size_t>(inFrames) * ch;
                if (in && in != out)
                    std::memcpy(out, in, inBytes);
                else if (!in)
                    std::memset(out, 0, inBytes);
            }
            if (outFrames > inFrames)
            {
                std::memset(out + static_cast<size_t>(inFrames) * ch, 0,
                            sizeof(float) * static_cast<size_t>(outFrames - inFrames) * ch);
            }
            if (node->Dsp)
                node->Dsp->Process(out, outFrames, ch);
            else
                std::memset(out, 0, sizeof(float) * static_cast<size_t>(outFrames) * ch);
            if (pFrameCountIn)
                *pFrameCountIn = inFrames;
            *pFrameCountOut = outFrames;
        }
        static ma_result ReverbOnGetRequiredInputFrameCount(ma_node *pNode,
                                                            ma_uint32 outputFrameCount,
                                                            ma_uint32 *pInputFrameCount)
        {
            (void)pNode;
            if (!pInputFrameCount)
                return MA_INVALID_ARGS;
            *pInputFrameCount = outputFrameCount;
            return MA_SUCCESS;
        }
        static const ma_node_vtable kReverbVtable = {
            ReverbOnProcess,
            ReverbOnGetRequiredInputFrameCount,
            1,
            1,
            MA_NODE_FLAG_CONTINUOUS_PROCESSING | MA_NODE_FLAG_ALLOW_NULL_INPUT};
    }

    struct AudioEngine::Impl
    {
        BinaxVfs Vfs{};
        ma_resource_manager ResourceManager{};
        bool ResourceManagerReady = false;
        ma_engine Engine{};
        ma_sound_group Groups[kBusGroupCount]{};
        bool GroupValid[kBusGroupCount]{};
        bool Initialized = false;
        std::string DeviceInfo;
        ma_uint32 Channels = 2;
        glm::vec3 ListenerPos{0.0f};
        struct Record
        {
            ma_sound Sound{};
            ma_splitter_node Splitter{};
            BinaxReverbNode Reverb{};
            AudioReverbDsp Dsp;
            bool Valid = false;
            bool FxValid = false;
            void Teardown()
            {
                if (Valid)
                {
                    ma_sound_uninit(&Sound);
                    Valid = false;
                }
                if (FxValid)
                {
                    ma_node_uninit(&Reverb, nullptr);
                    ma_splitter_node_uninit(&Splitter, nullptr);
                    Reverb.Dsp = nullptr;
                    FxValid = false;
                }
            }
        };
        std::unordered_map<entt::entity, Record> Sounds;

        std::vector<float> TestPcm;
        ma_audio_buffer TestBuffer{};
        ma_sound TestSound{};
        bool TestReady = false;

        Record *Find(entt::entity e)
        {
            auto it = Sounds.find(e);
            return (it != Sounds.end() && it->second.Valid) ? &it->second : nullptr;
        }
        bool InitFx(Record &rec, ma_node *target, ma_uint32 channels, ma_uint32 rate,
                    const AudioReverbSettings &settings, float weight)
        {
            ma_node_graph *graph = ma_engine_get_node_graph(&Engine);
            if (!graph || !target || channels == 0 || rate == 0)
                return false;
            ma_splitter_node_config sc = ma_splitter_node_config_init(channels);
            sc.outputBusCount = 2;
            if (ma_splitter_node_init(graph, &sc, nullptr, &rec.Splitter) != MA_SUCCESS)
                return false;
            rec.Dsp.Init(rate);
            rec.Dsp.SetSettings(settings);
            rec.Dsp.SetWet(weight);
            rec.Reverb.Dsp = &rec.Dsp;
            rec.Reverb.Channels = channels;
            ma_uint32 chans[1] = {channels};
            ma_node_config nc = ma_node_config_init();
            nc.vtable = &kReverbVtable;
            nc.inputBusCount = 1;
            nc.outputBusCount = 1;
            nc.pInputChannels = chans;
            nc.pOutputChannels = chans;
            if (ma_node_init(graph, &nc, nullptr, &rec.Reverb) != MA_SUCCESS)
            {
                ma_splitter_node_uninit(&rec.Splitter, nullptr);
                rec.Reverb.Dsp = nullptr;
                return false;
            }
            ma_node_attach_output_bus(&rec.Splitter, 0, target, 0);
            ma_node_attach_output_bus(&rec.Splitter, 1, &rec.Reverb, 0);
            ma_node_attach_output_bus(&rec.Reverb, 0, target, 0);
            ma_node_set_output_bus_volume(&rec.Splitter, 0, 1.0f);
            ma_node_set_output_bus_volume(&rec.Splitter, 1, 1.0f);
            rec.FxValid = true;
            return true;
        }
    };

    AudioEngine &AudioEngine::Get()
    {
        static AudioEngine instance;
        return instance;
    }

    AudioEngine::AudioEngine() = default;

    AudioEngine::~AudioEngine()
    {
        Shutdown();
    }

    bool AudioEngine::IsInitialized() const
    {
        return m_Impl && m_Impl->Initialized;
    }

    std::string AudioEngine::GetDeviceInfo() const
    {
        return (m_Impl && m_Impl->Initialized)
                   ? m_Impl->DeviceInfo
                   : std::string("not initialized");
    }

    bool AudioEngine::Init()
    {
        if (m_Impl && m_Impl->Initialized)
            return true;

        FpGuard fp;
        m_Impl = std::make_unique<Impl>();
        m_Impl->Vfs.Callbacks = kBinaxVfsCallbacks;

        // 1. Init resource manager with custom VFS
        ma_resource_manager_config rmCfg = ma_resource_manager_config_init();
        rmCfg.pVFS = static_cast<ma_vfs *>(&m_Impl->Vfs);
        if (ma_resource_manager_init(&rmCfg, &m_Impl->ResourceManager) != MA_SUCCESS)
        {
            BINAX_LOG_ERROR("AudioEngine: resource manager init failed");
            m_Impl.reset();
            return false;
        }
        m_Impl->ResourceManagerReady = true;

        // 2. Init engine with external resource manager
        ma_engine_config cfg = ma_engine_config_init();
        cfg.listenerCount = 1;
        cfg.pResourceManager = &m_Impl->ResourceManager;

        const ma_result res = ma_engine_init(&cfg, &m_Impl->Engine);
        if (res != MA_SUCCESS)
        {
            BINAX_LOG_ERROR("AudioEngine: ma_engine_init failed ({})",
                            ma_result_description(res));
            ma_resource_manager_uninit(&m_Impl->ResourceManager);
            m_Impl->ResourceManagerReady = false;
            m_Impl.reset();
            return false;
        }

        for (int i = 0; i < kBusGroupCount; ++i)
        {
            const ma_result gres = ma_sound_group_init(
                &m_Impl->Engine, 0, nullptr, &m_Impl->Groups[i]);
            m_Impl->GroupValid[i] = (gres == MA_SUCCESS);
            if (!m_Impl->GroupValid[i])
                BINAX_LOG_WARN("AudioEngine: bus group {} init failed ({})",
                               i, ma_result_description(gres));
        }

        // Device info: backend via pContext, channels via playback, rate via engine
        ma_device *dev = ma_engine_get_device(&m_Impl->Engine);
        const ma_uint32 rate = ma_engine_get_sample_rate(&m_Impl->Engine);
        const ma_uint32 ch = dev ? dev->playback.channels : 2u;
        const ma_backend backend =
            (dev && dev->pContext) ? dev->pContext->backend : ma_backend_null;
        m_Impl->Channels = (ch > 0) ? ch : 2u;
        m_Impl->DeviceInfo = std::to_string(rate) + " Hz / " +
                             std::to_string(ch) + " ch / " +
                             BackendName(backend);

        m_Impl->Initialized = true;
        BINAX_LOG_INFO("AudioEngine: miniaudio initialized ({})",
                       m_Impl->DeviceInfo);
        return true;
    }

    void AudioEngine::StopTestTone()
    {
        if (!m_Impl || !m_Impl->TestReady)
            return;
        ma_sound_uninit(&m_Impl->TestSound);
        ma_audio_buffer_uninit(&m_Impl->TestBuffer);
        m_Impl->TestPcm.clear();
        m_Impl->TestReady = false;
    }

    void AudioEngine::Shutdown()
    {
        if (!m_Impl)
            return;

        StopTestTone();

        for (auto &entry : m_Impl->Sounds)
            entry.second.Teardown();
        m_Impl->Sounds.clear();

        if (m_Impl->Initialized)
        {
            for (int i = 0; i < kBusGroupCount; ++i)
                if (m_Impl->GroupValid[i])
                    ma_sound_group_uninit(&m_Impl->Groups[i]);
            // Engine first, then resource manager
            ma_engine_uninit(&m_Impl->Engine);
        }
        if (m_Impl->ResourceManagerReady)
            ma_resource_manager_uninit(&m_Impl->ResourceManager);

        m_Impl.reset();
        BINAX_LOG_INFO("AudioEngine: shutdown");
    }

    bool AudioEngine::CreateSound(entt::entity entity, const AudioSoundDesc &desc)
    {
        if (!IsInitialized())
        {
            BINAX_LOG_WARN("AudioEngine: CreateSound failed — engine not initialized");
            return false;
        }

        FpGuard fp;
        DestroySound(entity);

        if (desc.Path.empty())
        {
            BINAX_LOG_WARN("AudioEngine: CreateSound failed — empty path for entity {}",
                           static_cast<uint32_t>(entity));
            return false;
        }

        const std::string resolved = Paths::Resolve(desc.Path);
        BINAX_LOG_INFO("AudioEngine: resolving '{}' -> '{}'", desc.Path, resolved);

        ma_node_graph *graph = ma_engine_get_node_graph(&m_Impl->Engine);
        const int gi = BusGroupIndex(desc.Bus);
        const bool useBus = (gi >= 0 && m_Impl->GroupValid[gi]);
        ma_node *target = useBus
                              ? static_cast<ma_node *>(&m_Impl->Groups[gi])
                              : (graph ? ma_node_graph_get_endpoint(graph) : nullptr);
        Impl::Record &rec = m_Impl->Sounds[entity];
        const ma_sound_flags flags = desc.Stream
                                         ? MA_SOUND_FLAG_STREAM
                                         : MA_SOUND_FLAG_DECODE;
        const bool fxOk = m_Impl->InitFx(rec, target, m_Impl->Channels,
                                         ma_engine_get_sample_rate(&m_Impl->Engine),
                                         desc.Reverb, desc.ReverbWeight);
        if (!fxOk)
            BINAX_LOG_WARN("AudioEngine: reverb chain unavailable for '{}' - dry only", resolved);
        BINAX_LOG_INFO("AudioEngine: init_ex '{}' (flags=0x{}, target={}, reverb={})",
                       resolved,
                       static_cast<uint32_t>(flags),
                       useBus ? "bus" : "master",
                       fxOk);
        ma_sound_config scfg = ma_sound_config_init_2(&m_Impl->Engine);
        scfg.pFilePath = resolved.c_str();
        scfg.flags = flags;
        scfg.pInitialAttachment = fxOk
                                      ? static_cast<ma_node *>(&rec.Splitter)
                                      : target;
        scfg.initialAttachmentInputBusIndex = 0;
        const ma_result res = ma_sound_init_ex(&m_Impl->Engine, &scfg, &rec.Sound);
        if (res != MA_SUCCESS)
        {
            rec.Teardown();
            m_Impl->Sounds.erase(entity);
            BINAX_LOG_ERROR("AudioEngine: FAILED to load '{}' — {} (code {})",
                            resolved, ma_result_description(res), static_cast<int>(res));
            return false;
        }
        rec.Valid = true;

        ma_sound *s = &rec.Sound;
        const float vol = std::max(desc.Volume, 0.0f);
        const float pit = std::clamp(desc.Pitch, 0.05f, 8.0f);
        ma_sound_set_volume(s, vol);
        ma_sound_set_pitch(s, pit);
        ma_sound_set_looping(s, desc.Loop ? MA_TRUE : MA_FALSE);
        ma_sound_set_spatialization_enabled(s, desc.Spatial3D ? MA_TRUE : MA_FALSE);
        ma_sound_set_attenuation_model(s, ma_attenuation_model_inverse);

        const float minD = std::max(desc.MinDistance, 0.01f);
        const float maxD = std::max(desc.MaxDistance, minD + 0.01f);
        ma_sound_set_min_distance(s, minD);
        ma_sound_set_max_distance(s, maxD);
        ma_sound_set_rolloff(s, std::max(desc.Rolloff, 0.0f));
        ma_sound_set_doppler_factor(s, std::max(desc.DopplerFactor, 0.0f));
        ma_sound_set_position(s, desc.Position.x, desc.Position.y, desc.Position.z);
        ma_sound_set_velocity(s, 0.0f, 0.0f, 0.0f);

        BINAX_LOG_INFO("AudioEngine: OK loaded '{}' | vol={:.2f} pitch={:.2f} loop={} "
                       "spatial3D={} minD={:.1f} maxD={:.1f} rolloff={:.2f} doppler={:.2f} "
                       "pos=({:.1f},{:.1f},{:.1f}) bus={}",
                       resolved, vol, pit, desc.Loop, desc.Spatial3D,
                       minD, maxD, desc.Rolloff, desc.DopplerFactor,
                       desc.Position.x, desc.Position.y, desc.Position.z,
                       static_cast<int>(desc.Bus));
        return true;
    }

    void AudioEngine::DestroySound(entt::entity entity)
    {
        if (!m_Impl)
            return;
        auto it = m_Impl->Sounds.find(entity);
        if (it == m_Impl->Sounds.end())
            return;
        it->second.Teardown();
        m_Impl->Sounds.erase(it);
    }

    bool AudioEngine::HasSound(entt::entity entity) const
    {
        return m_Impl && m_Impl->Find(entity) != nullptr;
    }

    bool AudioEngine::Play(entt::entity entity)
    {
        if (!IsInitialized())
        {
            BINAX_LOG_WARN("AudioEngine: Play failed — engine not initialized");
            return false;
        }
        auto *rec = m_Impl->Find(entity);
        if (!rec)
        {
            BINAX_LOG_WARN("AudioEngine: Play failed — no sound for entity {}",
                           static_cast<uint32_t>(entity));
            return false;
        }
        ma_sound_seek_to_pcm_frame(&rec->Sound, 0);
        const ma_result r = ma_sound_start(&rec->Sound);
        if (r != MA_SUCCESS)
        {
            BINAX_LOG_ERROR("AudioEngine: ma_sound_start FAILED for entity {} ({})",
                            static_cast<uint32_t>(entity), ma_result_description(r));
            return false;
        }
        BINAX_LOG_INFO("AudioEngine: PLAY entity {} (cursor reset to 0)",
                       static_cast<uint32_t>(entity));
        return true;
    }

    void AudioEngine::Stop(entt::entity entity)
    {
        if (!IsInitialized())
            return;
        if (auto *rec = m_Impl->Find(entity))
            ma_sound_stop(&rec->Sound);
    }

    bool AudioEngine::IsPlaying(entt::entity entity) const
    {
        if (!IsInitialized())
            return false;
        auto *rec = m_Impl->Find(entity);
        if (!rec)
            return false;
        return ma_sound_is_playing(&rec->Sound) == MA_TRUE &&
               ma_sound_at_end(&rec->Sound) == MA_FALSE;
    }

    float AudioEngine::GetCursorSeconds(entt::entity entity) const
    {
        if (!IsInitialized())
            return 0.0f;
        auto *rec = m_Impl->Find(entity);
        if (!rec)
            return 0.0f;
        float cursor = 0.0f;
        ma_sound_get_cursor_in_seconds(&rec->Sound, &cursor);
        return cursor;
    }

    void AudioEngine::SetVolume(entt::entity entity, float volume)
    {
        if (!IsInitialized())
            return;
        if (auto *rec = m_Impl->Find(entity))
            ma_sound_set_volume(&rec->Sound, std::max(volume, 0.0f));
    }

    void AudioEngine::SetPitch(entt::entity entity, float pitch)
    {
        if (!IsInitialized())
            return;
        if (auto *rec = m_Impl->Find(entity))
            ma_sound_set_pitch(&rec->Sound, std::clamp(pitch, 0.05f, 8.0f));
    }

    void AudioEngine::SetLoop(entt::entity entity, bool loop)
    {
        if (!IsInitialized())
            return;
        if (auto *rec = m_Impl->Find(entity))
            ma_sound_set_looping(&rec->Sound, loop ? MA_TRUE : MA_FALSE);
    }

    void AudioEngine::SetSpatialParams(entt::entity entity, bool spatial3D,
                                       float minDistance, float maxDistance,
                                       float rolloff, float dopplerFactor)
    {
        if (!IsInitialized())
            return;
        auto *rec = m_Impl->Find(entity);
        if (!rec)
            return;
        ma_sound *s = &rec->Sound;
        ma_sound_set_spatialization_enabled(s, spatial3D ? MA_TRUE : MA_FALSE);
        const float minD = std::max(minDistance, 0.01f);
        const float maxD = std::max(maxDistance, minD + 0.01f);
        ma_sound_set_min_distance(s, minD);
        ma_sound_set_max_distance(s, maxD);
        ma_sound_set_rolloff(s, std::max(rolloff, 0.0f));
        ma_sound_set_doppler_factor(s, std::max(dopplerFactor, 0.0f));
    }

    void AudioEngine::SetPosition(entt::entity entity, const glm::vec3 &position)
    {
        if (!IsInitialized())
            return;
        if (auto *rec = m_Impl->Find(entity))
            ma_sound_set_position(&rec->Sound,
                                  position.x, position.y, position.z);
    }

    void AudioEngine::SetVelocity(entt::entity entity, const glm::vec3 &velocity)
    {
        if (!IsInitialized())
            return;
        if (auto *rec = m_Impl->Find(entity))
            ma_sound_set_velocity(&rec->Sound,
                                  velocity.x, velocity.y, velocity.z);
    }

    void AudioEngine::UpdateListener(const glm::vec3 &position,
                                     const glm::vec3 &forward,
                                     const glm::vec3 &up,
                                     const glm::vec3 &velocity)
    {
        if (!IsInitialized())
            return;
        ma_engine_listener_set_position(&m_Impl->Engine, 0,
                                        position.x, position.y, position.z);
        m_Impl->ListenerPos = position;
        ma_engine_listener_set_direction(&m_Impl->Engine, 0,
                                         forward.x, forward.y, forward.z);
        ma_engine_listener_set_world_up(&m_Impl->Engine, 0,
                                        up.x, up.y, up.z);
        ma_engine_listener_set_velocity(&m_Impl->Engine, 0,
                                        velocity.x, velocity.y, velocity.z);
    }

    void AudioEngine::SetMasterVolume(float volume)
    {
        if (!IsInitialized())
            return;
        ma_engine_set_volume(&m_Impl->Engine, std::max(volume, 0.0f));
    }

    void AudioEngine::SetBusVolume(AudioBus bus, float volume)
    {
        if (!IsInitialized())
            return;
        if (bus == AudioBus::Master)
        {
            SetMasterVolume(volume);
            return;
        }
        const int gi = BusGroupIndex(bus);
        if (gi >= 0 && m_Impl->GroupValid[gi])
            ma_sound_group_set_volume(&m_Impl->Groups[gi],
                                      std::max(volume, 0.0f));
    }

    void AudioEngine::SetReverb(entt::entity entity,
                                const AudioReverbSettings &settings, float weight)
    {
        if (!IsInitialized())
            return;
        auto *rec = m_Impl->Find(entity);
        if (!rec || !rec->FxValid)
            return;
        rec->Dsp.SetSettings(settings);
        rec->Dsp.SetWet(weight);
    }
    glm::vec3 AudioEngine::GetListenerPosition() const
    {
        return m_Impl ? m_Impl->ListenerPos : glm::vec3(0.0f);
    }

    bool AudioEngine::PlayTestTone(float frequency, float seconds)
    {
        if (!IsInitialized())
            return false;

        FpGuard fp;
        StopTestTone();

        const ma_uint32 rate = ma_engine_get_sample_rate(&m_Impl->Engine);
        const float freq = std::clamp(frequency, 20.0f, 8000.0f);
        const float dur = std::clamp(seconds, 0.1f, 5.0f);
        const ma_uint64 frames =
            static_cast<ma_uint64>(static_cast<float>(rate) * dur);
        if (frames == 0 || rate == 0)
            return false;

        m_Impl->TestPcm.resize(static_cast<size_t>(frames));
        const float twoPi = 6.28318530718f;
        for (ma_uint64 i = 0; i < frames; ++i)
            m_Impl->TestPcm[static_cast<size_t>(i)] =
                0.25f * std::sin(twoPi * freq *
                                 static_cast<float>(i) /
                                 static_cast<float>(rate));

        ma_audio_buffer_config bufCfg = ma_audio_buffer_config_init(
            ma_format_f32, 1, frames, m_Impl->TestPcm.data(), nullptr);
        if (ma_audio_buffer_init(&bufCfg, &m_Impl->TestBuffer) != MA_SUCCESS)
            return false;

        // ma_audio_buffer implements ma_data_source as first field
        if (ma_sound_init_from_data_source(
                &m_Impl->Engine,
                static_cast<ma_data_source *>(&m_Impl->TestBuffer),
                MA_SOUND_FLAG_NO_SPATIALIZATION,
                nullptr,
                &m_Impl->TestSound) != MA_SUCCESS)
        {
            ma_audio_buffer_uninit(&m_Impl->TestBuffer);
            return false;
        }

        m_Impl->TestReady = true;
        ma_sound_set_volume(&m_Impl->TestSound, 0.5f);
        ma_sound_start(&m_Impl->TestSound);
        BINAX_LOG_INFO("AudioEngine: test tone {} Hz / {:.2f}s", freq, dur);
        return true;
    }

    uint32_t AudioEngine::GetSoundCount() const
    {
        return m_Impl ? static_cast<uint32_t>(m_Impl->Sounds.size()) : 0u;
    }
}