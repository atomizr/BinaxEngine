#pragma once
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace Binax {

class JobSystem
{
public:
    static constexpr uint32_t kAutoWorkers      = 0xFFFFFFFFu;
    static constexpr uint32_t kMaxWorkersLimit  = 63u;

    static JobSystem& Get();

    void Init(uint32_t workerCount = kAutoWorkers);
    void Shutdown();
    void SetWorkerCount(uint32_t workerCount);

    uint32_t GetWorkerCount() const { return (uint32_t)m_Workers.size(); }
    uint32_t GetMaxWorkers() const;

    // Вызывать ТОЛЬКО с main-потока, не изнутри job'ы.
    // fn(begin, end) — полуинтервал [begin, end), без исключений.
    void ParallelFor(uint32_t count, uint32_t grainSize,
                     const std::function<void(uint32_t begin, uint32_t end)>& fn);

private:
    JobSystem() = default;
    ~JobSystem();
    JobSystem(const JobSystem&) = delete;
    JobSystem& operator=(const JobSystem&) = delete;

    struct Job
    {
        const std::function<void(uint32_t, uint32_t)>* Fn = nullptr;
        uint32_t Count       = 0;
        uint32_t Grain       = 1;
        uint32_t TotalChunks = 0;
        std::atomic<uint32_t> NextChunk{ 0 };
    };

    void WorkerLoop();
    static void ExecuteChunks(Job& job);

    std::vector<std::thread> m_Workers;
    std::mutex               m_Mutex;
    std::condition_variable  m_WorkCv;
    std::mutex               m_DoneMutex;
    std::condition_variable  m_DoneCv;
    Job*                     m_CurrentJob = nullptr;
    uint64_t                 m_Generation = 0;
    std::atomic<uint32_t>    m_FinishedCount{ 0 };
    bool                     m_Shutdown   = false;
    uint32_t                 m_MaxWorkers = 0;
};

}