#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>
#include <atomic>
#include <cstdint>
#include <vector>

// D106: audio recording separates capture from disk writing. Tracktion's recording contexts hand each
// recorded block to this queue from the audio callback (see the D106 replacements in
// cmake/TracktionMidiSafety.cmake); a writer thread appends the blocks to the files.
//
// The audio threads only copy samples into blocks of a pool allocated on the message thread before the
// take, a lock-free multi-producer/single-consumer ring (D127: track inputs are captured by the graph's
// threads in parallel): they never allocate, never lock and never wait for the writer. When the pool runs out (the disk cannot keep up), when a write fails or when the
// disk fills, the queue raises its stop reason once and queues nothing more for the take, so every file
// ends at its last queued block with no gap inside it. The message thread polls the reason and stops.
namespace composer::recording
{
// True from beginTake to endTake. The device callback reads it (a plain atomic, so it never creates the queue):
// while it is set Tracktion does not skip a block for overload, which would lose that block's input.
inline std::atomic<bool> takeActive { false };

enum class Stop : int { none = 0, overflow, diskFull, writeFailed, deviceChanged };

// JUCE's reader uses the WAV header length. Also bound it by bytes actually present so a short
// write can never turn into zero-filled frames. Tracktion flushes header lengths on its writer thread.
inline juce::int64 recoverableFrames(const juce::File& file, int bytesPerFrame)
{
    juce::FileInputStream stream(file);
    const auto four = [&] { char id[4] {}; return stream.read(id, 4) == 4 ? juce::String::fromUTF8(id, 4) : juce::String(); };
    const auto riff = four();
    if (riff != "RIFF" && riff != "RF64") return 0;
    stream.readInt();
    if (four() != "WAVE") return 0;
    const auto size = stream.getTotalLength();
    juce::int64 rf64Size = 0;
    while (stream.getPosition() <= size - 8)
    {
        const auto name = four();
        const juce::int64 length = static_cast<juce::uint32>(stream.readInt());
        const auto pos = stream.getPosition();
        if (name == "data")
            return std::max<juce::int64>(0, std::min(size - pos, riff == "RF64" ? rf64Size : length)) / bytesPerFrame;
        if (length > size - pos) break;
        if (name == "ds64" && length >= 16) { stream.readInt64(); rf64Size = stream.readInt64(); }
        if (!stream.setPosition(pos + length + (length & 1))) break;
    }
    return 0;
}

// One per Tracktion recording context. Only the consumer writes these fields. The message
// thread reads them after detaching this writer and draining all its published tickets.
struct WriterState
{
    juce::int64 frames = 0;
    bool failed = false;
};

// Writer thread: appends one block to `writer` (and its live waveform); false when the write failed.
using WriteFunction = bool (*)(void* writer, void* thumbnail, juce::AudioBuffer<float>& block);

class Queue final : private juce::Thread
{
public:
    // Tracktion prepares each writer on the message thread before the first audio block.
    std::function<void(const juce::String&, const juce::File&, double, double, int)> recoveryInput;

    static constexpr int maxChannels = 2;
    static constexpr double defaultSeconds = 6.0;

    static Queue& instance()
    {
        static Queue queue;
        return queue;
    }

    // Message thread, between takes (no recording context exists): room for `seconds` of `streams`
    // recorded inputs at `sampleRate`, in blocks of the device's buffer size (one callback fills one block).
    // The writer is stopped (after writing what is queued) while the pool is rebuilt; beginTake starts it again.
    void reserve(int streams, double sampleRate, int bufferSize, double seconds = defaultSeconds)
    {
        const auto frames = juce::jlimit(16, 8192, bufferSize);
        const auto perStream = static_cast<int>(std::ceil(std::max(1.0, seconds) * std::max(8000.0, sampleRate) / frames)) + 4;
        const auto wanted = std::max(1, streams) * perStream;
        if (wanted == capacity && frames == blockFrames) return;
        waitWhilePushing();
        stallWriter.store(false);
        stopThread(10000);
        while (writeOne()) {}
        pool.clear();
        pool.reserve(static_cast<size_t>(wanted));
        blockFrames = frames;
        for (int i = 0; i < wanted; ++i) pool.emplace_back(maxChannels, blockFrames);
        slots = std::vector<Slot>(static_cast<size_t>(wanted));
        for (int i = 0; i < wanted; ++i) slots[static_cast<size_t>(i)].turn.store(static_cast<std::uint64_t>(i), std::memory_order_relaxed);
        pushed.store(0);
        written.store(0);
        capacity = wanted;
    }
    int capacityBlocks() const noexcept { return capacity; }

    // Message thread: a take starts. Clears the stop reason and runs the writer.
    void beginTake()
    {
        if (capacity == 0) reserve(2, 48000.0, 512);
        reason.store(static_cast<int>(Stop::none), std::memory_order_release);
        takeActive.store(true, std::memory_order_release);
        if (!isThreadRunning() && !startThread(juce::Thread::Priority::high)) raise(Stop::writeFailed);
    }
    // Message thread: the take has stopped and its files are closed; the writer idles.
    Stop endTake() noexcept
    {
        takeActive.store(false, std::memory_order_release);
        return stopReason();
    }
    void setWriteFunction(WriteFunction function) noexcept { write.store(function, std::memory_order_release); }
    WriteFunction writeFunction() const noexcept { return write.load(std::memory_order_acquire); }

    // Audio thread. `channels` null queues silence. False when the block was not queued.
    bool push(WriterState& state, void* writer, void* thumbnail, const float* const* channels, int numChannels, int start, int numSamples) noexcept
    {
        if (numSamples <= 0) return true;
        if (stopReason() != Stop::none) return false;
        Pushing pushing(pushers);
        if (capacity == 0 || numChannels < 1 || numChannels > maxChannels) { raise(Stop::overflow); return false; }
        while (numSamples > 0)
        {
            // Claim the next block: its turn equals the ticket once the writer has released it.
            auto ticket = pushed.load(std::memory_order_relaxed);
            size_t index = 0;
            for (;;)
            {
                index = static_cast<size_t>(ticket % static_cast<std::uint64_t>(capacity));
                const auto turn = slots[index].turn.load(std::memory_order_acquire);
                if (turn == ticket)
                {
                    if (pushed.compare_exchange_weak(ticket, ticket + 1, std::memory_order_acq_rel)) break;
                    continue; // another producer claimed it: `ticket` now holds the next one
                }
                if (turn < ticket) { raise(Stop::overflow); return false; } // still queued: the pool is full
                if (turn > ticket) ticket = pushed.load(std::memory_order_relaxed);
            }
            const auto frames = std::min(numSamples, blockFrames);
            auto& block = pool[index];
            for (int c = 0; c < numChannels; ++c)
            {
                if (channels != nullptr) juce::FloatVectorOperations::copy(block.getWritePointer(c), channels[c] + start, frames);
                else juce::FloatVectorOperations::clear(block.getWritePointer(c), frames);
            }
            auto& slot = slots[index];
            slot.state = &state;
            slot.writer = writer;
            slot.thumbnail = thumbnail;
            slot.channels = numChannels;
            slot.frames = frames;
            slot.turn.store(ticket + 1, std::memory_order_release);
            start += frames;
            numSamples -= frames;
        }
        return true;
    }

    // Any thread. The first reason of a take wins; nothing is queued after it.
    void raise(Stop why) noexcept
    {
        auto expected = static_cast<int>(Stop::none);
        reason.compare_exchange_strong(expected, static_cast<int>(why), std::memory_order_acq_rel);
    }
    Stop stopReason() const noexcept { return static_cast<Stop>(reason.load(std::memory_order_acquire)); }

    // Message thread: returns once every block queued so far has been written.
    void drain()
    {
        stallWriter.store(false, std::memory_order_release); // held test blocks now run inside drain
        const auto target = pushed.load(std::memory_order_acquire);
        while (written.load(std::memory_order_acquire) < target && isThreadRunning()) juce::Thread::sleep(1);
    }

    // Tests: holds the writer so the pool fills as on a disk that cannot keep up.
    std::atomic<bool> stallWriter { false };

    ~Queue() override { stopThread(2000); }

private:
    Queue() : juce::Thread("Composer audio recording") {}

    struct Slot
    {
        std::atomic<std::uint64_t> turn { 0 }; // ticket: free for it; ticket + 1: filled
        WriterState* state = nullptr;
        void* writer = nullptr; void* thumbnail = nullptr; int channels = 0, frames = 0;
    };
    struct Pushing
    {
        explicit Pushing(std::atomic<int>& c) : count(c) { count.fetch_add(1, std::memory_order_acq_rel); }
        ~Pushing() { count.fetch_sub(1, std::memory_order_acq_rel); }
        std::atomic<int>& count;
    };

    void run() override
    {
        juce::FloatVectorOperations::disableDenormalisedNumberSupport();
        while (!threadShouldExit())
        {
            if (stallWriter.load(std::memory_order_acquire) || !writeOne()) wait(takeActive.load(std::memory_order_acquire) ? 2 : 100);
        }
        while (writeOne()) {}
    }
    bool writeOne()
    {
        if (capacity == 0) return false;
        const auto ticket = written.load(std::memory_order_relaxed);
        const auto index = static_cast<size_t>(ticket % static_cast<std::uint64_t>(capacity));
        auto& slot = slots[index];
        if (slot.turn.load(std::memory_order_acquire) != ticket + 1) return false;
        auto& block = pool[index];
        juce::AudioBuffer<float> view(block.getArrayOfWritePointers(), slot.channels, slot.frames);
        // Retire later tickets for a failed file without appending across a gap. Other
        // inputs still get every block accepted before capture stopped.
        if (slot.writer != nullptr && !slot.state->failed)
        {
            auto* function = write.load(std::memory_order_acquire);
            if (function && function(slot.writer, slot.thumbnail, view)) slot.state->frames += slot.frames;
            else { slot.state->failed = true; raise(Stop::writeFailed); }
        }
        slot.turn.store(ticket + static_cast<std::uint64_t>(capacity), std::memory_order_release);
        written.fetch_add(1, std::memory_order_release);
        return true;
    }
    void waitWhilePushing() const
    {
        while (pushers.load(std::memory_order_acquire) > 0) juce::Thread::yield();
    }
    std::vector<juce::AudioBuffer<float>> pool;
    std::vector<Slot> slots;
    int capacity = 0, blockFrames = 512;
    std::atomic<WriteFunction> write { nullptr };
    std::atomic<int> reason { static_cast<int>(Stop::none) }, pushers { 0 };
    std::atomic<std::uint64_t> pushed { 0 }, written { 0 };
};
}
