// Tracktion's lock-free graph player queues, at the start of every block, the nodes that are ready. A pool thread
// that checked the queue during the previous block can dequeue a leaf while that loop is still running; the
// player must not then queue a node downstream of that leaf a second time (cmake/TracktionMidiSafety.cmake).
// Blocks run back to back, with more pool threads than cores, on a graph of many leaf -> pass-through chains;
// every node must be processed exactly once per block and the sum must stay exact.
// The pool's threads carry the audio deadline: in live playback each worker runs at real-time priority for the
// current block length, in a render none does, and the thread that creates the pool never changes priority.
// Live workers also belong to the workgroup the pool is given, and to the new one when the device changes. Playback gives
// it the workers' own (Source/WorkerInterval.h): macOS accepts its deadline for every block, and none before it is used.
#include <tracktion_graph/tracktion_graph.h>
#include "../Source/WorkerInterval.h"
#include <atomic>
#include <chrono>
#include <cmath>
#include <iostream>
#include <thread>
#if JUCE_MAC
 #include <mach/mach.h>
 #include <mach/mach_time.h>
 #include <pthread.h>
 #include <AudioToolbox/AudioWorkInterval.h>
 #include <juce_audio_basics/native/juce_AudioWorkgroup_mac.h>
 #include <map>
 #include <mutex>
#endif

namespace tg = tracktion::graph;

namespace tracktion::inline graph { LockFreeMultiThreadedNodePlayer::ThreadPoolCreator getLivePoolCreatorFunction (std::function<juce::AudioWorkgroup()>); }

namespace
{
std::atomic<int> processedThisBlock { 0 };

void require(bool ok, const std::string& what)
{
    if (ok) return;
    std::cerr << "FAIL: " << what << std::endl;
    std::exit(1);
}

struct Leaf final : tg::Node
{
    tg::NodeProperties getNodeProperties() override
    {
        tg::NodeProperties props;
        props.hasAudio = true;
        props.numberOfChannels = 1;
        return props;
    }
    bool isReadyToProcess() override { return true; }
    void process(ProcessContext& pc) override
    {
        ++processedThisBlock;
        pc.buffers.audio.getChannel(0).data.data[0] = 1.0f;
    }
};

struct PassThrough final : tg::Node
{
    explicit PassThrough(std::unique_ptr<tg::Node> in) : input(std::move(in)) {}
    tg::NodeProperties getNodeProperties() override { return input->getNodeProperties(); }
    std::vector<tg::Node*> getDirectInputNodes() override { return { input.get() }; }
    bool isReadyToProcess() override { return input->hasProcessed(); }
    void process(ProcessContext& pc) override
    {
        ++processedThisBlock;
        copy(pc.buffers.audio, input->getProcessedOutput().audio);
    }
    std::unique_ptr<tg::Node> input;
};

struct Sum final : tg::Node
{
    explicit Sum(std::vector<std::unique_ptr<tg::Node>> in) : inputs(std::move(in)) {}
    tg::NodeProperties getNodeProperties() override
    {
        tg::NodeProperties props;
        props.hasAudio = true;
        props.numberOfChannels = 1;
        return props;
    }
    std::vector<tg::Node*> getDirectInputNodes() override
    {
        std::vector<tg::Node*> nodes;
        for (auto& n : inputs) nodes.push_back(n.get());
        return nodes;
    }
    bool isReadyToProcess() override
    {
        for (auto& n : inputs)
            if (!n->hasProcessed()) return false;
        return true;
    }
    void process(ProcessContext& pc) override
    {
        ++processedThisBlock;
        for (auto& n : inputs) add(pc.buffers.audio, n->getProcessedOutput().audio);
    }
    std::vector<std::unique_ptr<tg::Node>> inputs;
};
}

#if JUCE_MAC
// The deadline of the calling thread in milliseconds, or 0 when it is not real-time.
double realtimeDeadlineMs()
{
    thread_time_constraint_policy_data_t policy {};
    mach_msg_type_number_t count = THREAD_TIME_CONSTRAINT_POLICY_COUNT;
    boolean_t isDefault = false;
    if (thread_policy_get(pthread_mach_thread_np(pthread_self()), THREAD_TIME_CONSTRAINT_POLICY,
                          (thread_policy_t) &policy, &count, &isDefault) != KERN_SUCCESS || isDefault) return 0;
    mach_timebase_info_data_t base {};
    mach_timebase_info(&base);
    return policy.constraint * (double) base.numer / base.denom / 1.0e6;
}

std::mutex deadlinesMutex;
std::map<std::thread::id, double> deadlines;

// Long enough for the pool's threads to take part in a block.
struct Probe final : tg::Node
{
    tg::NodeProperties getNodeProperties() override
    {
        tg::NodeProperties props;
        props.hasAudio = true;
        props.numberOfChannels = 1;
        return props;
    }
    bool isReadyToProcess() override { return true; }
    void process(ProcessContext&) override
    {
        {
            const std::scoped_lock lock(deadlinesMutex);
            deadlines[std::this_thread::get_id()] = realtimeDeadlineMs();
        }
        std::this_thread::sleep_for(std::chrono::microseconds(300));
    }
};

void checkPriority(bool live)
{
    const std::string pool = live ? "live pool: " : "render pool: ";
    std::thread([&]
    {
        tg::LockFreeMultiThreadedNodePlayer player { live ? tg::getLivePoolCreatorFunction([] { return juce::AudioWorkgroup {}; })
                                                          : tg::getPoolCreatorFunction(tg::ThreadPoolStrategy::lightweightSemHybrid) };
        player.setNumThreads(4); // before the device is known, as Tracktion's playback context does
        for (const int blockSize : { 256, 1024 })
        {
            std::vector<std::unique_ptr<tg::Node>> probes;
            for (int i = 0; i < 16; ++i) probes.push_back(std::make_unique<Probe>());
            player.setNode(std::make_unique<Sum>(std::move(probes)), 48000.0, blockSize);
            choc::buffer::ChannelArrayBuffer<float> audio(1, (choc::buffer::FrameCount) blockSize);
            tracktion_engine::MidiMessageArray midi;
            for (int block = 0; block < 60; ++block)
            {
                if (block == 20) { const std::scoped_lock lock(deadlinesMutex); deadlines.clear(); } // settled by now
                audio.clear();
                player.process({ (choc::buffer::FrameCount) blockSize, juce::Range<int64_t>::withStartAndLength(block * (int64_t) blockSize, blockSize),
                                 { audio.getView(), midi } });
            }
            const std::scoped_lock lock(deadlinesMutex);
            int workers = 0;
            for (const auto& [thread, deadline] : deadlines)
            {
                if (thread == std::this_thread::get_id()) continue;
                ++workers;
                const auto expected = live ? blockSize / 48.0 : 0.0;
                require(std::abs(deadline - expected) < 0.01, pool + "a worker's deadline is " + std::to_string(deadline)
                                                                  + " ms, expected " + std::to_string(expected));
            }
            require(workers > 0, pool + "no worker took part");
            deadlines.clear();
        }
        require(realtimeDeadlineMs() == 0, pool + "the thread that creates the pool became real-time");
        player.clearNode();
    }).join();
}

// A thread that belongs to a workgroup cannot join an unrelated one.
struct GroupProbe final : tg::Node
{
    GroupProbe(os_workgroup_t other, std::atomic<int>& in, std::atomic<int>& out) : unrelated(other), members(in), others(out) {}
    tg::NodeProperties getNodeProperties() override
    {
        tg::NodeProperties props;
        props.hasAudio = true;
        props.numberOfChannels = 1;
        return props;
    }
    bool isReadyToProcess() override { return true; }
    void process(ProcessContext&) override
    {
        if (std::this_thread::get_id() != audioThread)
        {
            os_workgroup_join_token_s token {};
            const bool joined = os_workgroup_join(unrelated, &token) == 0;
            if (joined) os_workgroup_leave(unrelated, &token);
            ++(joined ? others : members);
        }
        std::this_thread::sleep_for(std::chrono::microseconds(300));
    }
    os_workgroup_t unrelated;
    std::atomic<int>&members, &others;
    const std::thread::id audioThread { std::this_thread::get_id() };
};

void checkWorkgroup()
{
    const auto makeGroup = [](const char* name) { return AudioWorkIntervalCreate(name, OS_CLOCK_MACH_ABSOLUTE_TIME, nullptr); };
    const auto first = makeGroup("first device"), second = makeGroup("second device"), unrelated = makeGroup("unrelated");
    require(first != nullptr && second != nullptr && unrelated != nullptr, "workgroup: created");
    os_workgroup_t device = first;
    std::atomic<int> members { 0 }, others { 0 };
    const auto run = [&](tg::LockFreeMultiThreadedNodePlayer& player, bool expected, const std::string& what)
    {
        members = 0;
        others = 0;
        std::vector<std::unique_ptr<tg::Node>> probes;
        for (int i = 0; i < 16; ++i) probes.push_back(std::make_unique<GroupProbe>(unrelated, members, others));
        player.setNode(std::make_unique<Sum>(std::move(probes)), 48000.0, 256);
        choc::buffer::ChannelArrayBuffer<float> audio(1, 256);
        tracktion_engine::MidiMessageArray midi;
        for (int block = 0; block < 40; ++block)
        {
            audio.clear();
            player.process({ 256, juce::Range<int64_t>::withStartAndLength(block * 256, 256), { audio.getView(), midi } });
        }
        require((expected ? members : others) > 0 && (expected ? others : members) == 0,
                "workgroup: " + what + ", members " + std::to_string(members) + ", others " + std::to_string(others));
    };
    {
        tg::LockFreeMultiThreadedNodePlayer player { tg::getLivePoolCreatorFunction([&] { return juce::makeRealAudioWorkgroup(device); }) };
        player.setNumThreads(4);
        run(player, true, "live workers join the device's");
        // Another device: the playback context stops its threads and starts them again; the old workgroup is gone.
        device = second;
        os_workgroup_cancel(first);
        player.setNumThreads(0);
        player.setNumThreads(4);
        run(player, true, "live workers follow the device");
        device = nullptr;
        player.setNumThreads(0);
        player.setNumThreads(4);
        run(player, false, "a device without one");
        player.clearNode();
    }
    device = second;
    tg::LockFreeMultiThreadedNodePlayer render { tg::getPoolCreatorFunction(tg::ThreadPoolStrategy::lightweightSemHybrid) };
    render.setNumThreads(4);
    run(render, false, "render workers join none");
    render.clearNode();

    composer::WorkerInterval interval; // before the player: its threads leave first
    { const composer::WorkerInterval::Block unused(interval, 5.0); }
    require(interval.finishedBlocks() == 0, "worker interval: nothing before the workers join");
    tg::LockFreeMultiThreadedNodePlayer live { tg::getLivePoolCreatorFunction([&] { return interval.workgroup(); }) };
    live.setNumThreads(4);
    run(live, true, "live workers join their own");
    live.setNumThreads(0);
    live.setNumThreads(4);
    run(live, true, "restarted workers join their own again");
    constexpr int blocks = 200;
    for (int block = 0; block < blocks; ++block)
    {
        const composer::WorkerInterval::Block scope(interval, block < blocks / 2 ? 64 / 48.0 : 1024 / 48.0);
        std::this_thread::sleep_for(std::chrono::microseconds(block % 3 * 100)); // also blocks that end before the deadline is set
    }
    for (int i = 0; i < 1000 && interval.finishedBlocks() < blocks; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    require(interval.finishedBlocks() == blocks, "worker interval: macOS accepted " + std::to_string(interval.finishedBlocks())
                                                     + " of " + std::to_string(blocks) + " blocks");
    live.clearNode();
    for (auto group : { first, second, unrelated }) os_release(group);
}
#endif

int main()
{
   #if JUCE_MAC
    checkPriority(true);
    checkPriority(false);
    checkWorkgroup();
   #endif
    constexpr int chains = 48, blockSize = 16;
    constexpr int nodesPerBlock = chains * 2 + 1;
    std::vector<std::unique_ptr<tg::Node>> sources;
    for (int i = 0; i < chains; ++i) sources.push_back(std::make_unique<PassThrough>(std::make_unique<Leaf>()));

    tg::LockFreeMultiThreadedNodePlayer player { tg::getPoolCreatorFunction(tg::ThreadPoolStrategy::lightweightSemHybrid) };
    player.setNumThreads(std::thread::hardware_concurrency() + 2);
    player.setNode(std::make_unique<Sum>(std::move(sources)), 48000.0, blockSize);

    choc::buffer::ChannelArrayBuffer<float> audio(1, blockSize);
    tracktion_engine::MidiMessageArray midi;
    int64_t position = 0, blocks = 0;
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(4);
    while (std::chrono::steady_clock::now() < until)
    {
        audio.clear();
        midi.clear();
        processedThisBlock = 0;
        player.process({ (choc::buffer::FrameCount) blockSize, juce::Range<int64_t>::withStartAndLength(position, blockSize),
                         { audio.getView(), midi } });
        position += blockSize;
        ++blocks;
        const int processed = processedThisBlock.load();
        require(processed == nodesPerBlock, "block " + std::to_string(blocks) + " processed " + std::to_string(processed)
                                                + " nodes, expected " + std::to_string(nodesPerBlock));
        require(std::abs(audio.getSample(0, 0) - (float) chains) < 1.0e-4f, "block " + std::to_string(blocks) + " sums "
                    + std::to_string(audio.getSample(0, 0)));
    }
    player.clearNode();
    std::cout << "NodePlayerQueueTests passed: " << blocks << " blocks" << std::endl;
    return 0;
}
