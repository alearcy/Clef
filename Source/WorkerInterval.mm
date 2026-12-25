#include "WorkerInterval.h"
#if JUCE_MAC
 #include <AudioToolbox/AudioWorkInterval.h>
 #include <juce_audio_basics/native/juce_AudioWorkgroup_mac.h>
 #include <mach/mach.h>
 #include <mach/mach_time.h>
 #include <mach/semaphore.h>
 #include <pthread.h>
 #include <thread>
#endif

namespace composer
{
#if JUCE_MAC
struct WorkerInterval::Pacer
{
    Pacer() : group(AudioWorkIntervalCreate("Clef plugin workers", OS_CLOCK_MACH_ABSOLUTE_TIME, nullptr))
    {
        if (group == nullptr) return;
        if (semaphore_create(mach_task_self(), &begun, SYNC_POLICY_FIFO, 0) != KERN_SUCCESS) return;
        if (semaphore_create(mach_task_self(), &ended, SYNC_POLICY_FIFO, 0) != KERN_SUCCESS) return;
        thread = std::thread([this] { run(); });
    }
    ~Pacer()
    {
        if (thread.joinable())
        {
            quit = true;
            semaphore_signal(begun);
            thread.join();
        }
        if (begun != SEMAPHORE_NULL) semaphore_destroy(mach_task_self(), begun);
        if (ended != SEMAPHORE_NULL) semaphore_destroy(mach_task_self(), ended);
        if (group != nullptr) os_release(group);
    }
    static std::uint64_t ticks(double ms) { return static_cast<std::uint64_t>(juce::Time::secondsToHighResolutionTicks(ms / 1000.0)); }
    void run()
    {
        pthread_setname_np("Clef plugin deadline");
        os_workgroup_join_token_s token {};
        const bool joined = os_workgroup_join(group, &token) == 0;
        double appliedMs = 0;
        for (;;)
        {
            semaphore_wait(begun);
            if (quit) break;
            const auto ms = blockMs.load(std::memory_order_relaxed);
            if (ms != appliedMs)
            {
                appliedMs = ms;
                // Woken twice a block for a few microseconds; macOS refuses a computation below 50 us or above 50 ms.
                thread_time_constraint_policy_data_t policy { static_cast<std::uint32_t>(ticks(ms)), static_cast<std::uint32_t>(ticks(0.05)) + 1,
                                                              static_cast<std::uint32_t>(ticks(std::max(0.1, ms * blockShare))), true };
                thread_policy_set(pthread_mach_thread_np(pthread_self()), THREAD_TIME_CONSTRAINT_POLICY,
                                  reinterpret_cast<thread_policy_t>(&policy), THREAD_TIME_CONSTRAINT_POLICY_COUNT);
            }
            const auto now = mach_absolute_time();
            const bool started = os_workgroup_interval_start(group, now, now + std::max<std::uint64_t>(1, ticks(ms * blockShare)), nullptr) == 0;
            semaphore_wait(ended);
            if (started && os_workgroup_interval_finish(group, nullptr) == 0) finished.fetch_add(1, std::memory_order_relaxed);
        }
        if (joined) os_workgroup_leave(group, &token);
    }

    const os_workgroup_interval_t group;
    semaphore_t begun = SEMAPHORE_NULL, ended = SEMAPHORE_NULL;
    std::atomic<double> blockMs { 0 };
    std::atomic<bool> quit { false };
    std::atomic<int> finished { 0 };
    std::thread thread;
};

juce::AudioWorkgroup WorkerInterval::workgroup()
{
    if (pacer == nullptr) pacer = std::make_unique<Pacer>();
    if (!pacer->thread.joinable()) return {};
    running.store(pacer.get(), std::memory_order_release);
    return juce::makeRealAudioWorkgroup(pacer->group);
}

bool WorkerInterval::begin(double blockMs) noexcept
{
    auto* p = running.load(std::memory_order_acquire);
    if (p == nullptr || !(blockMs > 0)) return false;
    p->blockMs.store(blockMs, std::memory_order_relaxed);
    semaphore_signal(p->begun);
    return true;
}

void WorkerInterval::end() noexcept { semaphore_signal(running.load(std::memory_order_acquire)->ended); }
int WorkerInterval::finishedBlocks() const noexcept
{
    auto* p = running.load();
    return p != nullptr ? p->finished.load() : 0;
}
#else
struct WorkerInterval::Pacer {};
juce::AudioWorkgroup WorkerInterval::workgroup() { return {}; }
bool WorkerInterval::begin(double) noexcept { return false; }
void WorkerInterval::end() noexcept {}
int WorkerInterval::finishedBlocks() const noexcept { return 0; }
#endif

WorkerInterval::WorkerInterval() = default;
WorkerInterval::~WorkerInterval() { running = nullptr; }
}
