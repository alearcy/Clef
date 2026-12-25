#pragma once
// D135: the plugin workers' own deadline. A light project leaves the processor nearly idle, so macOS keeps the cores
// slow, and one costly moment (a sampler starting a note) then takes twice as long and misses a small block. macOS sizes
// the cores' speed on the deadline of the threads' workgroup; the device's workgroup says "the whole block", so the
// workers join this one, which asks for the first quarter of it.
// macOS accepts a deadline only from a member of the workgroup and the audio callback belongs to the device's, so a
// small real-time thread passes it on. Included in Tracktion's playback TU (cmake/TracktionMidiSafety.cmake).
#include <juce_audio_basics/juce_audio_basics.h>
#include <memory>

namespace composer
{
class WorkerInterval
{
public:
    static constexpr double blockShare = 0.25;

    WorkerInterval();
    ~WorkerInterval(); // after the threads that joined it have stopped and no block runs

    // The workgroup for the workers, created on the first call; empty where macOS offers none. Never on the audio thread.
    juce::AudioWorkgroup workgroup();

    // Audio thread, around the processing of one block: one or two semaphore signals. Nothing before workgroup().
    struct Block
    {
        Block(WorkerInterval& i, double blockMs) noexcept : interval(i), begun(i.begin(blockMs)) {}
        ~Block() { if (begun) interval.end(); }
        Block(const Block&) = delete;
        Block& operator=(const Block&) = delete;
        WorkerInterval& interval;
        const bool begun;
    };

    int finishedBlocks() const noexcept; // blocks macOS accepted from start to finish (tests)

private:
    bool begin(double blockMs) noexcept;
    void end() noexcept;
    struct Pacer;
    std::unique_ptr<Pacer> pacer;
    std::atomic<Pacer*> running { nullptr }; // what the audio thread sees
    JUCE_DECLARE_NON_COPYABLE(WorkerInterval)
};
}
