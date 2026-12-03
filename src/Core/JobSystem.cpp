#include "Core/JobSystem.h"
#include "Utils/Log.h"
#include <algorithm>

namespace Binax {

JobSystem& JobSystem::Get()
{
    static JobSystem instance;
    return instance;
}

JobSystem::~JobSystem()
{
    Shutdown();
}

uint32_t JobSystem::GetMaxWorkers() const
{
    if (m_MaxWorkers > 0)
        return m_MaxWorkers;
    const uint32_t hw = std::thread::hardware_concurrency();
    return (hw > 0) ? hw : 1u;
}

void JobSystem::Init(uint32_t workerCount)
{
    if (!m_Workers.empty())
        Shutdown();

    const uint32_t hw = std::thread::hardware_concurrency();
    m_MaxWorkers = (hw > 0) ? hw : 1u;

    if (workerCount == kAutoWorkers)
        workerCount = (m_MaxWorkers > 1) ? (m_MaxWorkers - 1) : 0u;
    workerCount = std::min(workerCount, kMaxWorkersLimit);

    m_Shutdown   = false;
    m_Generation = 0;
    m_CurrentJob = nullptr;
    m_FinishedCount.store(0, std::memory_order_relaxed);

    m_Workers.reserve(workerCount);
    for (uint32_t i = 0; i < workerCount; ++i)
        m_Workers.emplace_back([this]() { WorkerLoop(); });

    BINAX_LOG_INFO("JobSystem: {} worker thread(s), {} logical core(s)",
        workerCount, m_MaxWorkers);
}

void JobSystem::Shutdown()
{
    if (m_Workers.empty())
        return;
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        m_Shutdown = true;
        ++m_Generation;
    }
    m_WorkCv.notify_all();
    for (auto& t : m_Workers)
        if (t.joinable())
            t.join();
    m_Workers.clear();
    m_CurrentJob = nullptr;
}

void JobSystem::SetWorkerCount(uint32_t workerCount)
{
    workerCount = std::min(workerCount, kMaxWorkersLimit);
    if (workerCount == (uint32_t)m_Workers.size())
        return;
    Shutdown();
    Init(workerCount);
}

void JobSystem::ExecuteChunks(Job& job)
{
    for (;;)
    {
        const uint32_t chunk =
            job.NextChunk.fetch_add(1, std::memory_order_relaxed);
        if (chunk >= job.TotalChunks)
            break;
        const uint32_t begin = chunk * job.Grain;
        const uint32_t end   = std::min(begin + job.Grain, job.Count);
        (*job.Fn)(begin, end);
    }
}

void JobSystem::WorkerLoop()
{
    uint64_t seenGeneration = 0;
    for (;;)
    {
        Job* job = nullptr;
        {
            std::unique_lock<std::mutex> lock(m_Mutex);
            m_WorkCv.wait(lock, [&]()
            {
                return m_Shutdown || m_Generation != seenGeneration;
            });
            if (m_Shutdown)
                return;
            seenGeneration = m_Generation;
            job = m_CurrentJob;
        }
        if (job)
            ExecuteChunks(*job);

        m_FinishedCount.fetch_add(1, std::memory_order_release);
        {
            std::lock_guard<std::mutex> lock(m_DoneMutex);
        }
        m_DoneCv.notify_one();
    }
}

void JobSystem::ParallelFor(uint32_t count, uint32_t grainSize,
                            const std::function<void(uint32_t, uint32_t)>& fn)
{
    if (count == 0)
        return;
    grainSize = std::max(1u, grainSize);

    if (m_Workers.empty() || count <= grainSize)
    {
        fn(0, count);
        return;
    }

    Job job;
    job.Fn          = &fn;
    job.Count       = count;
    job.Grain       = grainSize;
    job.TotalChunks = (count + grainSize - 1) / grainSize;

    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        m_CurrentJob = &job;
        m_FinishedCount.store(0, std::memory_order_relaxed);
        ++m_Generation;
    }
    m_WorkCv.notify_all();

    ExecuteChunks(job);

    {
        std::unique_lock<std::mutex> lock(m_DoneMutex);
        const uint32_t expected = (uint32_t)m_Workers.size();
        m_DoneCv.wait(lock, [&]()
        {
            return m_FinishedCount.load(std::memory_order_acquire) >= expected;
        });
    }

    std::lock_guard<std::mutex> lock(m_Mutex);
    m_CurrentJob = nullptr;
}

}