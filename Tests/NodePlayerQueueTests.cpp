// Tracktion's lock-free graph player queues, at the start of every block, the nodes that are ready. A pool thread
// that checked the queue during the previous block can dequeue a leaf while that loop is still running; the
// player must not then queue a node downstream of that leaf a second time (cmake/TracktionMidiSafety.cmake).
// Blocks run back to back, with more pool threads than cores, on a graph of many leaf -> pass-through chains;
// every node must be processed exactly once per block and the sum must stay exact.
#include <tracktion_graph/tracktion_graph.h>
#include <atomic>
#include <chrono>
#include <cmath>
#include <iostream>
#include <thread>

namespace tg = tracktion::graph;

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

int main()
{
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
