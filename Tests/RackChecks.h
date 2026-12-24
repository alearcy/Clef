#pragma once
#include "ProjectSession.h"
#include "RackModulatorNodes.h"
#include "MainComponent.h"
#include "PinnedMacros.h"

namespace te = tracktion;

// D59.1: rack model (insert, nodes, cables, undo, persistence), native node DSP and one render
// through Tracktion's rack graph, which proves the editor's pins land on the right channels.
namespace composer
{
struct RackChecks
{
using Cable = ProjectSession::RackCable;

static te::Edit& liveEdit() { return *te::Engine::getEngines()[0]->getActiveEdits().getEdits()[0]; }

static ProjectSession::Rack only(ProjectSession& session, const juce::ValueTree& track)
{
    const auto racks = session.racks(track);
    require(racks.size() == 1, "D59: the track holds one rack");
    return racks.front();
}

static const ProjectSession::RackNode* node(const ProjectSession::Rack& rack, const juce::String& type)
{
    for (auto& n : rack.nodes) if (n.type == type) return &n;
    return nullptr;
}

static int channelConnections(const juce::String& rackID)
{
    auto type = liveEdit().getRackList().getRackTypeForID(te::EditItemID::fromString(rackID));
    return type != nullptr ? type->getConnections().size() : -1;
}

static te::Plugin* plugin(const juce::String& rackID, const juce::String& nodeID)
{
    auto type = liveEdit().getRackList().getRackTypeForID(te::EditItemID::fromString(rackID));
    if (type == nullptr) return nullptr;
    for (auto* p : type->getPlugins()) if (p->itemID.toString() == nodeID) return p;
    return nullptr;
}

static void runModel(const juce::File& directory)
{
    ProjectSession session(directory.getChildFile("Racks"));
    const auto track = session.trackIdentity(0);
    require(session.racks(track).empty(), "D59: a new track has no rack");
    require(session.addRack(track).wasOk(), "D59: add a rack insert");
    auto rack = only(session, track);
    const auto id = rack.id;
    require(rack.nodes.size() == 2 && rack.nodes.front().id == ProjectSession::rackInput && rack.nodes.back().id == ProjectSession::rackOutput,
        "D59: an empty rack shows only its In and Out");
    require(rack.cables.empty() && channelConnections(id) == 0, "D59: a new rack has no cables");
    require(session.connectRack(id, { ProjectSession::rackInput, 0, ProjectSession::rackOutput, 0 }).wasOk()
        && session.connectRack(id, { ProjectSession::rackInput, 1, ProjectSession::rackOutput, 1 }).wasOk()
        && channelConnections(id) == 3, "D59: wire In to Out: one MIDI and one stereo cable (three channel connections)");
    require(session.effectNames(track) == juce::StringArray { "Rack 1" } && session.rackAtSlot(0, track) == id && rack.slotName == "INSERT 1",
        "D59: the rack is the first insert, named by the session");
    require(session.showEffectEditor(0, track).failed(), "D59: a rack has no plugin window; the tab edits it");

    // ---- Nodes -------------------------------------------------------------
    for (const auto* type : { rackNode::crossoverType, rackNode::msEncodeType, rackNode::msDecodeType, rackNode::gainType, rackNode::mixType })
        require(session.addRackNode(id, type, { 0.5f, 0.5f }).wasOk(), "D59: every native node can be added");
    require(session.addRackNode(id, "composerNoSuchNode", {}).failed(), "D59: unknown node types are refused");
    rack = *session.rack(id);
    require(rack.nodes.size() == 7, "D59: five nodes between In and Out");
    const auto* crossover = node(rack, rackNode::crossoverType);
    const auto* encode = node(rack, rackNode::msEncodeType);
    const auto* decode = node(rack, rackNode::msDecodeType);
    const auto* gain = node(rack, rackNode::gainType);
    const auto* mix = node(rack, rackNode::mixType);
    require(crossover && encode && decode && gain && mix, "D59: each node reports its type");
    require(crossover->inputs.size() == 1 && crossover->outputs.size() == 3 && crossover->outputs[0].name == "Low"
        && crossover->outputs[2].name == "High" && crossover->outputs[1].first == 3, "D59: a 3-band crossover has Low, Mid and High stereo pins");
    require(encode->outputs.size() == 2 && encode->outputs[0].name == "Mid" && encode->outputs[1].name == "Side"
        && decode->inputs.size() == 2 && mix->inputs.size() == 2 && mix->inputs[1].name == "Wet", "D59: M/S and Mix pins are named");
    const auto crossoverID = crossover->id, encodeID = encode->id, decodeID = decode->id, gainID = gain->id, mixID = mix->id;

    // ---- Cables ------------------------------------------------------------
    const Cable inToCrossover { ProjectSession::rackInput, 1, crossoverID, 0 };
    const Cable highToGain { crossoverID, 2, gainID, 0 };
    require(session.connectRack(id, inToCrossover).wasOk() && session.connectRack(id, highToGain).wasOk(), "D59: wire In → Crossover → Gain");
    require(channelConnections(id) == 7, "D59: each stereo cable is two channel connections");
    require(!session.canConnectRack(id, { gainID, 0, crossoverID, 0 }), "D59: a cable that closes a loop is refused");
    require(!session.canConnectRack(id, { ProjectSession::rackInput, 0, gainID, 0 }), "D59: MIDI cannot feed an audio pin");
    require(!session.canConnectRack(id, { ProjectSession::rackOutput, 1, gainID, 0 }) && !session.canConnectRack(id, { gainID, 0, gainID, 0 }),
        "D59: Out has no outputs and a node cannot feed itself");
    require(session.connectRack(id, { gainID, 0, crossoverID, 0 }).failed(), "D59: a refused cable reports why");
    rack = *session.rack(id);
    require(std::count(rack.cables.begin(), rack.cables.end(), highToGain) == 1, "D59: the cable reads back as one editor cable");

    // ---- Undo, redo, delete ------------------------------------------------
    require(session.disconnectRack(id, { highToGain }).wasOk() && channelConnections(id) == 5, "D59: delete a cable");
    require(session.undo() && channelConnections(id) == 7, "D59: undo restores the cable");
    require(session.redo() && channelConnections(id) == 5, "D59: redo deletes it again");
    require(session.undo(), "D59: cable back for the next steps");
    require(session.removeRackNodes(id, { crossoverID }).wasOk(), "D59: delete the crossover");
    rack = *session.rack(id);
    require(rack.nodes.size() == 6 && channelConnections(id) == 3, "D59: its cables go with it");
    require(session.undo() && session.rack(id)->nodes.size() == 7 && channelConnections(id) == 7, "D59: undo restores node and cables");
    require(session.removeRackNodes(id, { ProjectSession::rackInput }).failed(), "D59: In and Out cannot be deleted");

    // ---- Crossover bands prune vanished pins ---------------------------------
    require(session.rackNodeValue(id, crossoverID, "bands") == 3, "D59: three bands by default");
    require(session.setRackNodeValue(id, crossoverID, "bands", 2).wasOk() && channelConnections(id) == 5, "D59: two bands drop the High cable");
    require(node(*session.rack(id), rackNode::crossoverType)->outputs.size() == 2, "D59: two bands, two pins");
    require(session.setRackNodeValue(id, crossoverID, "bands", 6).failed(), "D59: more than five bands is refused");
    require(session.undo() && channelConnections(id) == 7 && session.rackNodeValue(id, crossoverID, "bands") == 3, "D59: undo restores bands and cable");

    // ---- Values, bypass, position, name --------------------------------------
    require(session.setRackNodeValue(id, gainID, "gain", -6).wasOk() && std::abs(session.rackNodeValue(id, gainID, "gain") + 6) < 1e-4,
        "D59: gain is set in dB");
    require(session.setRackNodeValue(id, gainID, "gain", 99).wasOk() && session.rackNodeValue(id, gainID, "gain") == 24, "D59: values clamp to the range");
    require(session.setRackNodeValue(id, gainID, "invertLeft", 1).wasOk() && session.rackNodeValue(id, gainID, "invertLeft") == 1, "D59: phase invert");
    require(session.setRackNodeValue(id, gainID, "nonsense", 1).failed(), "D59: unknown settings are refused");
    require(session.setRackNodesBypassed(id, { gainID, mixID }, true).wasOk(), "D59: bypass two nodes");
    rack = *session.rack(id);
    require(node(rack, rackNode::gainType)->bypassed && node(rack, rackNode::mixType)->bypassed, "D59: both read back bypassed");
    require(session.undo() && !node(*session.rack(id), rackNode::gainType)->bypassed, "D59: one undo step re-enables both");
    require(session.redo(), "D59: bypass again for the save");
    require(session.moveRackNode(id, encodeID, { 1.6f, -0.4f }).wasOk(), "D59: move a node beyond the first canvas (it has no edge)");
    require(session.moveRackNode(id, encodeID, { std::nanf(""), 0.0f }).failed(), "D59: a position that is not a number is refused");
    require(session.renameRack(id, "Multiband").wasOk() && session.renameRack(id, "  ").failed(), "D59: rename, never to blank");
    require(session.effectNames(track) == juce::StringArray { "Multiband" }, "D59: the insert shows the rack's name");

    // ---- Save and reopen ----------------------------------------------------
    const auto file = directory.getChildFile("Racks.composer");
    require(session.save(file).wasOk() && session.open(file).wasOk(), "D59: save and reopen");
    const auto reopened = session.racks(session.trackIdentity(0));
    require(reopened.size() == 1 && reopened.front().name == "Multiband" && reopened.front().nodes.size() == 7, "D59: the rack and its nodes return");
    const auto& back = reopened.front();
    const auto* moved = node(back, rackNode::msEncodeType);
    require(moved && std::abs(moved->position.x - 1.6f) < 1e-4f && std::abs(moved->position.y + 0.4f) < 1e-4f, "D59: positions return, beyond 0..1 too");
    require(node(back, rackNode::gainType)->bypassed && back.cables.size() == 4, "D59: bypass and cables return");
    require(session.rackNodeValue(back.id, node(back, rackNode::gainType)->id, "gain") == 24
        && session.rackNodeValue(back.id, node(back, rackNode::gainType)->id, "invertLeft") == 1, "D59: node values return");

    // ---- Hosted plugins name their pins after their buses ---------------------
    {
        const auto previous = SidechainChecks::installEffect();
        juce::PluginDescription description;
        SidechainChecks::SidechainEffect().fillInPluginDescription(description);
        const auto rackID = session.racks(session.trackIdentity(0)).front().id;
        require(session.addRackPlugin(rackID, description, { 0.6f, 0.2f }).wasOk(), "D59: a hosted plugin as a node");
        const ProjectSession::RackNode* hosted = nullptr;
        const auto withPlugin = *session.rack(rackID);
        for (auto& n : withPlugin.nodes) if (n.plugin) hosted = &n;
        require(hosted != nullptr && hosted->format == "VST3", "D59: the node knows its plugin format");
        require(hosted->inputs.size() == 3 && hosted->inputs[0].name == "Input" && hosted->inputs[1].name == "Key"
            && hosted->inputs[2].name == "Aux" && hosted->inputs[2].count == 1, "D59: pins are named after the plugin's buses");
        require(session.undo(), "D59: remove the hosted plugin again");
        te::Engine::getEngines()[0]->getPluginManager().createPluginInstance = previous;
    }

    // ---- Duplicate copies nodes, values and the cables among them ------------
    {
        const auto rackID = session.racks(session.trackIdentity(0)).front().id;
        auto before = *session.rack(rackID);
        const auto* xo = node(before, rackNode::crossoverType);
        const auto* g = node(before, rackNode::gainType);
        require(xo && g, "D59: crossover and gain to duplicate");
        const auto xoID = xo->id, gID = g->id;
        const int connections = channelConnections(rackID);
        juce::StringArray created;
        require(session.duplicateRackNodes(rackID, { xoID, gID }, &created).wasOk() && created.size() == 2, "D59: duplicate two nodes");
        const auto after = *session.rack(rackID);
        require(after.nodes.size() == before.nodes.size() + 2, "D59: two copies appear");
        require(channelConnections(rackID) == connections + 2, "D59: the High → Gain cable is copied between the copies, the In cable is not");
        require(session.rackNodeValue(rackID, created[1], "gain") == 24 && session.rackNodeValue(rackID, created[1], "invertLeft") == 1,
            "D59: copies keep their values");
        require(session.duplicateRackNodes(rackID, { ProjectSession::rackInput }).failed(), "D59: In and Out cannot be duplicated");
        require(session.undo() && session.rack(rackID)->nodes.size() == before.nodes.size() && channelConnections(rackID) == connections,
            "D59: one undo removes the copies and their cables");
    }

    // ---- Removing the insert removes the rack --------------------------------
    const auto racksBefore = liveEdit().getRackList().size();
    require(session.removeEffect(0, session.trackIdentity(0)).wasOk() && session.racks(session.trackIdentity(0)).empty()
        && liveEdit().getRackList().size() == racksBefore - 1, "D59: deleting the insert deletes the rack");
    require(session.undo() && session.racks(session.trackIdentity(0)).size() == 1, "D59: undo brings the rack back");
}

static juce::AudioBuffer<float> noise(int channels, int samples)
{
    juce::Random random(59);
    juce::AudioBuffer<float> buffer(channels, samples);
    buffer.clear();
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < samples; ++i) buffer.setSample(c, i, random.nextFloat() * 1.6f - 0.8f);
    return buffer;
}

static void process(te::Plugin& p, juce::AudioBuffer<float>& buffer)
{
    te::PluginRenderContext context(&buffer, 0, buffer.getNumSamples(), nullptr, 0.0, {}, true, false, true, false);
    p.applyToBuffer(context);
}

static float decibelsBelow(const juce::AudioBuffer<float>& error, const juce::AudioBuffer<float>& signal, int channel)
{
    const auto e = error.getRMSLevel(channel, 0, error.getNumSamples()), s = signal.getRMSLevel(channel, 0, signal.getNumSamples());
    return juce::Decibels::gainToDecibels(e, -300.0f) - juce::Decibels::gainToDecibels(s, -300.0f);
}

static void runDsp(const juce::File& directory)
{
    ProjectSession session(directory.getChildFile("RackDsp"));
    const auto track = session.trackIdentity(0);
    require(session.addRack(track).wasOk(), "D59 DSP: a rack");
    const auto id = only(session, track).id;
    for (const auto* type : { rackNode::crossoverType, rackNode::msEncodeType, rackNode::msDecodeType, rackNode::gainType, rackNode::mixType })
        require(session.addRackNode(id, type, {}).wasOk(), "D59 DSP: native nodes");
    const auto rack = *session.rack(id);
    constexpr double rate = 48000;
    constexpr int samples = 48000;
    const te::PluginInitialisationInfo info { {}, rate, samples };

    // Crossover: bands sum to the input through the split allpasses, below -90 dB.
    auto& crossover = dynamic_cast<rackNode::CrossoverNode&>(*plugin(id, node(rack, rackNode::crossoverType)->id));
    for (int bands = rackNode::minimumBands; bands <= rackNode::maximumBands; ++bands)
    {
        require(session.setRackNodeValue(id, crossover.itemID.toString(), "bands", bands).wasOk(), "D59 DSP: set the band count");
        crossover.initialise(info);
        crossover.reset();
        const auto input = noise(2, samples);
        auto buffer = noise(bands * 2, samples);
        process(crossover, buffer);
        std::array<juce::dsp::LinkwitzRileyFilter<float>, rackNode::maximumBands - 1> reference;
        float previous = 10.0f;
        for (int k = 0; k < bands - 1; ++k)
        {
            reference[(size_t) k].prepare({ rate, (juce::uint32) samples, 2 });
            const auto f = std::max(previous * 1.05f, crossover.splits[(size_t) k]->getCurrentValue());
            previous = f;
            reference[(size_t) k].setCutoffFrequency(f);
        }
        juce::AudioBuffer<float> error(2, samples);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < samples; ++i)
            {
                auto expected = input.getSample(c, i);
                for (int k = 0; k < bands - 1; ++k)
                {
                    float low = 0, high = 0;
                    reference[(size_t) k].processSample(c, expected, low, high);
                    expected = low + high;
                }
                float sum = 0;
                for (int b = 0; b < bands; ++b) sum += buffer.getSample(b * 2 + c, i);
                error.setSample(c, i, sum - expected);
            }
        require(decibelsBelow(error, input, 0) < -90 && decibelsBelow(error, input, 1) < -90,
            "D59 DSP: crossover bands sum to the allpassed input below -90 dB");
    }
    require(session.setRackNodeValue(id, crossover.itemID.toString(), "bands", 3).wasOk(), "D59 DSP: back to three bands");
    {
        // A 60 Hz tone stays in the Low band: the High band is at least 60 dB down.
        crossover.initialise(info);
        crossover.reset();
        juce::AudioBuffer<float> buffer(6, samples);
        buffer.clear();
        for (int i = 0; i < samples; ++i)
            buffer.setSample(0, i, std::sin(juce::MathConstants<float>::twoPi * 60.0f * static_cast<float>(i) / static_cast<float>(rate)));
        buffer.copyFrom(1, 0, buffer, 0, 0, samples);
        process(crossover, buffer);
        const auto low = buffer.getRMSLevel(0, samples / 2, samples / 2), high = buffer.getRMSLevel(4, samples / 2, samples / 2);
        require(juce::Decibels::gainToDecibels(high) - juce::Decibels::gainToDecibels(low) < -60, "D59 DSP: the low band keeps the bass");
    }

    // M/S encode then decode is the identity.
    {
        auto& encode = *plugin(id, node(rack, rackNode::msEncodeType)->id);
        auto& decode = *plugin(id, node(rack, rackNode::msDecodeType)->id);
        const auto input = noise(2, samples);
        auto buffer = noise(4, samples);
        process(encode, buffer);
        require(std::abs(buffer.getSample(0, 100) - buffer.getSample(1, 100)) < 1e-7f, "D59 DSP: Mid is dual-mono");
        process(decode, buffer);
        juce::AudioBuffer<float> error(2, samples);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < samples; ++i) error.setSample(c, i, buffer.getSample(c, i) - input.getSample(c, i));
        require(decibelsBelow(error, input, 0) < -120 && decibelsBelow(error, input, 1) < -120, "D59 DSP: M/S encode + decode nulls");
    }

    // Mix: equal-power law at its ends and centre.
    {
        auto& mixNode = dynamic_cast<rackNode::MixNode&>(*plugin(id, node(rack, rackNode::mixType)->id));
        const auto check = [&](double wet, float dryGain, float wetGain)
        {
            require(session.setRackNodeValue(id, mixNode.itemID.toString(), "wet", wet).wasOk(), "D59 DSP: set the wet amount");
            mixNode.initialise(info);
            juce::AudioBuffer<float> buffer(4, 64);
            for (int c = 0; c < 4; ++c) juce::FloatVectorOperations::fill(buffer.getWritePointer(c), c < 2 ? 1.0f : 0.5f, 64);
            process(mixNode, buffer);
            return std::abs(buffer.getSample(0, 10) - (dryGain + 0.5f * wetGain)) < 1e-5f;
        };
        const auto half = std::sqrt(0.5f);
        require(check(0.0, 1.0f, 0.0f) && check(1.0, 0.0f, 1.0f) && check(0.5, half, half), "D59 DSP: Mix is equal power");
    }

    // Gain: dB, balance pan, width to mono and phase invert.
    {
        auto& gainNode = *plugin(id, node(rack, rackNode::gainType)->id);
        const auto gainID = gainNode.itemID.toString();
        const auto run = [&](float l, float r) -> std::pair<float, float>
        {
            gainNode.initialise(info);
            gainNode.reset();
            juce::AudioBuffer<float> buffer(2, 64);
            juce::FloatVectorOperations::fill(buffer.getWritePointer(0), l, 64);
            juce::FloatVectorOperations::fill(buffer.getWritePointer(1), r, 64);
            process(gainNode, buffer);
            return { buffer.getSample(0, 32), buffer.getSample(1, 32) };
        };
        require(session.setRackNodeValue(id, gainID, "gain", -6.0).wasOk(), "D59 DSP: -6 dB");
        auto [l, r] = run(1.0f, 1.0f);
        require(std::abs(l - juce::Decibels::decibelsToGain(-6.0f)) < 1e-4f && std::abs(r - l) < 1e-6f, "D59 DSP: gain in dB");
        require(session.setRackNodeValue(id, gainID, "gain", 0.0).wasOk() && session.setRackNodeValue(id, gainID, "width", 0.0).wasOk(), "D59 DSP: mono");
        std::tie(l, r) = run(1.0f, 0.0f);
        require(std::abs(l - 0.5f) < 1e-5f && std::abs(r - 0.5f) < 1e-5f, "D59 DSP: width 0 is mono");
        require(session.setRackNodeValue(id, gainID, "width", 1.0).wasOk() && session.setRackNodeValue(id, gainID, "pan", 1.0).wasOk()
            && session.setRackNodeValue(id, gainID, "invertRight", 1.0).wasOk(), "D59 DSP: hard right, right inverted");
        std::tie(l, r) = run(1.0f, 1.0f);
        require(std::abs(l) < 1e-6f && std::abs(r + 1.0f) < 1e-5f, "D59 DSP: pan and phase invert");
    }
}

// One render through Tracktion's rack graph: In → M/S Encode → (Mid, Side) → M/S Decode → Out
// must equal the dry render; then the Side cable alone must leave a mono-cancelled image.
static void runRender(const juce::File& directory)
{
    const auto source = directory.getChildFile("RackSource.wav");
    {
        juce::WavAudioFormat wav;
        source.deleteFile();
        std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(new juce::FileOutputStream(source), 44100, 2, 24, {}, 0));
        require(writer != nullptr, "D59 render: write a stereo source");
        juce::AudioBuffer<float> buffer = noise(2, 44100);
        buffer.applyGain(1, 0, buffer.getNumSamples(), 0.3f); // L and R differ
        writer->writeFromAudioSampleBuffer(buffer, 0, buffer.getNumSamples());
    }
    ProjectSession session(directory.getChildFile("RackRender"));
    auto& edit = liveEdit();
    auto* track = te::getAudioTracks(edit)[0];
    require(track->insertWaveClip("source", source, { { {}, te::TimePosition::fromSeconds(1.0) }, {} }, false) != nullptr,
        "D59 render: an audio clip on the track");
    const auto renderTo = [&](const juce::String& name)
    {
        const auto file = directory.getChildFile(name);
        file.deleteFile();
        require(te::Renderer::renderToFile(edit, file, false), "D59 render: render the edit");
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
        require(reader != nullptr, "D59 render: read the render back");
        juce::AudioBuffer<float> buffer(2, static_cast<int>(reader->lengthInSamples));
        reader->read(&buffer, 0, buffer.getNumSamples(), 0, true, true);
        return buffer;
    };
    const auto dry = renderTo("RackDry.wav");
    require(dry.getMagnitude(0, 0, dry.getNumSamples()) > 0.01f, "D59 render: the dry render has signal");

    const auto identity = session.trackIdentity(0);
    require(session.addRack(identity).wasOk(), "D59 render: a rack insert");
    const auto id = only(session, identity).id;
    require(session.addRackNode(id, rackNode::msEncodeType, { 0.3f, 0.5f }).wasOk()
        && session.addRackNode(id, rackNode::msDecodeType, { 0.7f, 0.5f }).wasOk(), "D59 render: M/S pair");
    auto rack = *session.rack(id);
    const auto encode = node(rack, rackNode::msEncodeType)->id, decode = node(rack, rackNode::msDecodeType)->id;
    require(session.connectRack(id, { ProjectSession::rackInput, 1, encode, 0 }).wasOk()
        && session.connectRack(id, { encode, 0, decode, 0 }).wasOk()
        && session.connectRack(id, { encode, 1, decode, 1 }).wasOk()
        && session.connectRack(id, { decode, 0, ProjectSession::rackOutput, 1 }).wasOk(), "D59 render: wire the M/S pair");
    const auto wet = renderTo("RackMS.wav");
    require(wet.getNumSamples() == dry.getNumSamples(), "D59 render: same length");
    juce::AudioBuffer<float> error(2, dry.getNumSamples());
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < dry.getNumSamples(); ++i) error.setSample(c, i, wet.getSample(c, i) - dry.getSample(c, i));
    require(decibelsBelow(error, dry, 0) < -90 && decibelsBelow(error, dry, 1) < -90, "D59 render: M/S through the rack nulls against dry");

    // Without the Mid cable only the side remains: L = -R.
    require(session.disconnectRack(id, { { encode, 0, decode, 0 } }).wasOk(), "D59 render: drop the Mid cable");
    const auto side = renderTo("RackSide.wav");
    juce::AudioBuffer<float> sum(1, side.getNumSamples());
    for (int i = 0; i < side.getNumSamples(); ++i) sum.setSample(0, i, side.getSample(0, i) + side.getSample(1, i));
    require(side.getMagnitude(0, 0, side.getNumSamples()) > 0.01f && sum.getMagnitude(0, 0, side.getNumSamples()) < 1e-4f,
        "D59 render: the Side pin alone carries the side signal");

    // D59.2: a macro on a Gain node in the playing graph sets its level in the render.
    require(session.connectRack(id, { encode, 0, decode, 0 }).wasOk()
        && session.addRackNode(id, rackNode::gainType, { 0.9f, 0.2f }).wasOk(), "D59.2 render: restore Mid, add a Gain");
    rack = *session.rack(id);
    const auto gain = node(rack, rackNode::gainType)->id;
    require(session.disconnectRack(id, { { decode, 0, ProjectSession::rackOutput, 1 } }).wasOk()
        && session.connectRack(id, { decode, 0, gain, 0 }).wasOk() && session.connectRack(id, { gain, 0, ProjectSession::rackOutput, 1 }).wasOk(),
        "D59.2 render: route through the Gain");
    const auto macro = session.macros(id).front().id;
    auto mapping = ProjectSession::MacroMapping {};
    require(session.mapMacro(id, macro, gain, "gain").wasOk(), "D59.2 render: map the gain");
    mapping = session.macro(id, macro)->mappings.front();
    mapping.at0 = *session.parseRackParameter(id, gain, "gain", "-40");
    mapping.at100 = *session.parseRackParameter(id, gain, "gain", "0");
    require(session.setMacroMapping(id, macro, 0, mapping).wasOk() && session.setMacroValue(id, macro, 1.0).wasOk(), "D59.2 render: macro at 0 dB");
    const auto open = renderTo("RackMacroOpen.wav");
    require(session.setMacroValue(id, macro, 0.0).wasOk(), "D59.2 render: macro at -40 dB");
    const auto closed = renderTo("RackMacroClosed.wav");
    const auto ratio = juce::Decibels::gainToDecibels(closed.getMagnitude(0, 0, closed.getNumSamples()) / open.getMagnitude(0, 0, open.getNumSamples()));
    require(open.getMagnitude(0, 0, open.getNumSamples()) > 0.01f && ratio < -38.0f && ratio > -42.0f, "D59.2 render: the macro sets the rendered level");
}

// D59.2: macros, mappings and their curves, learn, pins, undo and persistence.
static void runMacros(const juce::File& directory)
{
    using Curve = ProjectSession::MacroCurve;
    ProjectSession session(directory.getChildFile("Macros"));
    const auto track = session.trackIdentity(0);
    require(session.addRack(track).wasOk(), "D59.2: a rack");
    const auto id = only(session, track).id;
    auto macros = session.macros(id);
    require(macros.size() == 8 && macros.front().value == 0.0 && macros.front().kind == ProjectSession::MacroKind::knob,
        "D59.2: a new rack has 8 macros at zero");
    require(session.setMacroCount(id, 12).wasOk() && session.macros(id).size() == 12 && session.setMacroCount(id, 17).failed()
        && session.setMacroCount(id, 0).failed(), "D59.2: 1 to 16 macros");
    require(session.undo() && session.macros(id).size() == 8, "D59.2: the count is one undo step");

    require(session.addRackNode(id, rackNode::gainType, { 0.5f, 0.5f }).wasOk(), "D59.2: a Gain node");
    const auto gainID = node(only(session, track), rackNode::gainType)->id;
    const auto macro = macros.front().id;
    require(session.mapMacro(id, macro, gainID, "gain").wasOk(), "D59.2: map the gain");
    require(session.macroMapping(id, gainID, "gain") == macros.front().name && session.macro(id, macro)->mappings.size() == 1
        && session.macro(id, macro)->mappings.front().label.endsWith("Gain"), "D59.2: the mapping is listed with its target");
    const auto gainAt = [&] { return session.rackNodeValue(id, gainID, "gain"); };
    require(std::abs(gainAt() + 60.0) < 1e-3, "D59.2: at 0 % the target sits at its minimum");
    require(session.setMacroValue(id, macro, 1.0).wasOk() && std::abs(gainAt() - 24.0) < 1e-3, "D59.2: at 100 % at its maximum");
    require(session.setRackNodeValue(id, gainID, "gain", 0.0).failed(), "D59.2: a mapped parameter takes no direct edit");
    require(session.macroValueText(id, *session.macro(id, macro)).contains("dB") && session.macroValueText(id, macros[1]) == "0 %",
        "D59.2: a macro with one mapping shows its target's value, otherwise its percentage");
    require(session.mapMacro(id, macros[1].id, gainID, "gain").failed(), "D59.2: one macro per parameter");
    require(session.mapMacro(id, macro, "nowhere", "gain").failed(), "D59.2: only nodes of the macro's own rack");

    // Range, invert and Step: the target jumps between its two values at the midpoint.
    auto mapping = session.macro(id, macro)->mappings.front();
    mapping.at0 = 0.25; mapping.at100 = 0.75; mapping.curve = Curve::step;
    require(session.setMacroMapping(id, macro, 0, mapping).wasOk(), "D59.2: edit the mapping");
    const auto normal = [&] { return session.rackParameterNormalised(id, gainID, "gain"); };
    require(session.setMacroValue(id, macro, 0.4).wasOk() && std::abs(normal() - 0.25) < 1e-3
        && session.setMacroValue(id, macro, 0.6).wasOk() && std::abs(normal() - 0.75) < 1e-3, "D59.2: Step jumps at 50 %");
    mapping.curve = Curve::linear; mapping.invert = true;
    require(session.setMacroMapping(id, macro, 0, mapping).wasOk() && session.setMacroValue(id, macro, 0.0).wasOk()
        && std::abs(normal() - 0.75) < 1e-3, "D59.2: invert swaps the ends");
    mapping.invert = false; mapping.curve = Curve::exponential;
    require(session.setMacroMapping(id, macro, 0, mapping).wasOk() && session.setMacroValue(id, macro, 0.5).wasOk()
        && normal() < 0.5 - 0.02, "D59.2: Exponential starts slow");
    mapping.curve = Curve::logarithmic;
    require(session.setMacroMapping(id, macro, 0, mapping).wasOk() && normal() > 0.5 + 0.02, "D59.2: Logarithmic starts fast");
    require(session.rackParameterText(id, gainID, "gain", 0.0).contains("dB")
        && session.parseRackParameter(id, gainID, "gain", "-60").value_or(-1) < 1e-3, "D59.2: values in the parameter's units");

    // Parameters exposed as knobs on a node: only real IDs, saved on the node, one undo step.
    require(session.rackParameters(id, gainID).size() >= 3 && session.setExposedParameters(id, gainID, { "pan", "nope", "pan" }).wasOk()
        && session.exposedParameters(id, gainID) == juce::StringArray { "pan" } && node(only(session, track), rackNode::gainType)->exposed.size() == 1,
        "D59.2: exposed parameters");
    require(session.undo() && session.exposedParameters(id, gainID).isEmpty() && session.redo(), "D59.2: exposure undoes");

    // Kind, name, default, pin, learn.
    require(session.setMacroKind(id, macro, ProjectSession::MacroKind::toggle).wasOk() && session.macro(id, macro)->value == 1.0,
        "D59.2: a toggle rests at an end");
    require(session.renameMacro(id, macro, "Drive").wasOk() && session.renameMacro(id, macro, " ").failed(), "D59.2: rename");
    require(session.setMacroDefault(id, macro, 0.0).wasOk() && session.resetMacro(id, macro).wasOk() && session.macro(id, macro)->value == 0.0,
        "D59.2: reset to the default");
    require(session.setMacroPinned(id, macro, true).wasOk() && session.pinnedMacros(track).size() == 1, "D59.2: pin");
    require(session.pinnedMacrosShown(track) && session.setPinnedMacrosShown(track, false).wasOk() && !session.pinnedMacrosShown(track),
        "D59.2: the header toggle");
    session.learnMacroMidi(id, macro);
    require(session.learningMacro() == macro, "D59.2: learning");
    session.receiveMacroController("Keys", 2, 21, 0);
    require(session.learningMacro().isEmpty() && session.macro(id, macro)->cc == 21 && session.macro(id, macro)->channel == 2,
        "D59.2: the next controller is learned");
    session.receiveMacroController("Keys", 2, 21, 127);
    require(session.macro(id, macro)->value == 1.0 && std::abs(normal() - 0.75) < 1e-3, "D59.2: the learned CC moves the macro and its target");
    session.receiveMacroController("Keys", 3, 21, 0);
    require(session.macro(id, macro)->value == 1.0, "D59.2: another channel is ignored");

    // Save and reopen keep everything.
    const auto file = directory.getChildFile("Macros.composer");
    require(session.save(file).wasOk() && session.open(file).wasOk(), "D59.2: save and reopen");
    const auto back = session.racks(session.trackIdentity(0)).front().id;
    const auto saved = session.macros(back).front();
    require(saved.name == "Drive" && saved.kind == ProjectSession::MacroKind::toggle && saved.pinned && saved.cc == 21
        && saved.mappings.size() == 1 && saved.mappings.front().curve == Curve::logarithmic
        && std::abs(saved.mappings.front().at100 - 0.75) < 1e-6 && !session.pinnedMacrosShown(session.trackIdentity(0)),
        "D59.2: macros, mappings and pins return");

    // Unmapping leaves the target where it was; fewer macros take their mappings along.
    const auto gainBack = node(only(session, session.trackIdentity(0)), rackNode::gainType)->id;
    const auto before = session.rackParameterNormalised(back, gainBack, "gain");
    require(session.unmapMacro(back, saved.id, 0).wasOk() && session.macroMapping(back, gainBack, "gain").isEmpty()
        && std::abs(session.rackParameterNormalised(back, gainBack, "gain") - before) < 1e-3, "D59.2: unmap keeps the value");
    require(session.undo() && session.macro(back, saved.id)->mappings.size() == 1, "D59.2: undo maps again");
    const auto last = session.macros(back).back().id;
    require(session.mapMacro(back, last, gainBack, "pan").wasOk() && session.setMacroCount(back, 1).wasOk()
        && session.macroMapping(back, gainBack, "pan").isEmpty() && session.macros(back).size() == 1, "D59.2: removed macros drop their mappings");
    require(session.undo() && session.macroMapping(back, gainBack, "pan").isNotEmpty(), "D59.2: undo restores macro and mapping");

    // Map mode: a parameter touched outside a gesture is mapped to the armed macro.
    session.armMacroMap(back, saved.id);
    require(session.armedMacro() == saved.id, "D59.2: map mode armed");
    plugin(back, gainBack)->getAutomatableParameterByID("width")->setParameter(1.5f, juce::sendNotificationSync);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    require(session.macroMapping(back, gainBack, "width") == saved.name, "D59.2: a touched parameter is mapped");
    session.armMacroMap({}, {});
    require(session.armedMacro().isEmpty(), "D59.2: map mode left");

    // A node's power as a mapping target: on at or above half way, no direct switch while mapped,
    // undone with the macro move that switched it.
    const auto& power = ProjectSession::nodePower;
    const auto switcher = session.macros(back)[2].id;
    const auto on = [&] { return session.rackParameterNormalised(back, gainBack, power) >= 0.5; };
    require(session.mapMacro(back, switcher, gainBack, power).wasOk() && session.macroMapping(back, gainBack, power).isNotEmpty()
        && session.macro(back, switcher)->mappings.back().parameter == power && !on(), "D59.2: map a node's power; at 0 % it is off");
    const int revision = session.macroValueRevision();
    require(session.setMacroValue(back, switcher, 0.7).wasOk() && on() && session.macroValueRevision() > revision,
        "D59.2: past half way the node is on, and views are told");
    require(session.setRackNodesBypassed(back, { gainBack }, true).failed() && on(), "D59.2: a mapped power takes no direct switch");
    require(session.undo() && !on() && session.macro(back, switcher)->value == 0.0, "D59.2: undoing the move undoes the value and the switch");
    require(session.rackParameterText(back, gainBack, power, 1.0) == "On" && session.parseRackParameter(back, gainBack, power, "off") == 0.0,
        "D59.2: power reads On and Off");
    auto powerMapping = session.macro(back, switcher)->mappings.back();
    const int powerRow = static_cast<int>(session.macro(back, switcher)->mappings.size()) - 1;
    powerMapping.invert = true;
    require(session.setMacroMapping(back, switcher, powerRow, powerMapping).wasOk() && on(), "D59.2: inverted, the node is on at 0 %");
    require(session.unmapMacro(back, switcher, powerRow).wasOk() && session.macroMapping(back, gainBack, power).isEmpty() && on()
        && session.setRackNodesBypassed(back, { gainBack }, true).wasOk() && !on(), "D59.2: unmapped, the power is a plain switch again");
}

static void run(const juce::File& directory)
{
    runModel(directory);
    runDsp(directory);
    runRender(directory);
    runMacros(directory);
}
};

// The FX Racks tab inside the real window: tab switching, boxes, the rack slot route and the
// commands' context rules.
struct RackEditorChecks
{
template <typename Type>
static Type* titled(juce::Component& root, const juce::String& title)
{
    for (auto* child : root.getChildren())
    {
        if (auto* typed = dynamic_cast<Type*>(child); typed != nullptr && child->getTitle() == title) return typed;
        if (auto* nested = titled<Type>(*child, title)) return nested;
    }
    return nullptr;
}

// With COMPOSER_NODE_SNAPSHOTS set to a folder, every node view on screen is written there as a PNG.
static void snapshotNodes(MainComponent& main)
{
    const auto folder = juce::SystemStats::getEnvironmentVariable("COMPOSER_NODE_SNAPSHOTS", {});
    if (folder.isEmpty()) return;
    for (auto* view : main.rackEditor.nodeViews(0))
    {
        auto file = juce::File(folder).getChildFile(view->getTitle().retainCharacters("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789") + ".png");
        file.deleteFile();
        juce::FileOutputStream stream(file);
        juce::PNGImageFormat().writeImageToStream(view->createComponentSnapshot(view->getLocalBounds(), true, 2.0f), stream);
    }
}

// With COMPOSER_NODE_SNAPSHOTS set, one component written there as <name>.png.
static void snapshot(juce::Component& component, const juce::String& name)
{
    const auto folder = juce::SystemStats::getEnvironmentVariable("COMPOSER_NODE_SNAPSHOTS", {});
    if (folder.isEmpty()) return;
    auto file = juce::File(folder).getChildFile(name + ".png");
    file.deleteFile();
    juce::FileOutputStream stream(file);
    juce::PNGImageFormat().writeImageToStream(component.createComponentSnapshot(component.getLocalBounds(), true, 1.0f), stream);
}

// Every MIDI node in one instrument rack, written out by snapshotNodes (only with the variable set).
static void snapshotMidiNodes(const juce::File& directory)
{
    if (juce::SystemStats::getEnvironmentVariable("COMPOSER_NODE_SNAPSHOTS", {}).isEmpty()) return;
    MainComponent main(directory.getChildFile("SnapshotRacksUI"));
    main.setSize(1600, 1200);
    require(main.session.selectTrack(0), "Snapshots: select the first track");
    main.refresh();
    require(main.commands.invoke(command::newInstrumentRack), "Snapshots: an instrument rack");
    const auto rack = main.session.instrumentRack(main.session.selectedTrackIdentity());
    for (const auto* type : { rackNode::keySplitType, rackNode::velocitySplitType, rackNode::velocityCurveType, rackNode::midiFilterType,
                              rackNode::transposeType, rackNode::channelType, rackNode::midiMergeType, rackNode::articulationType,
                              rackNode::rangeGuardType, rackNode::ccRemapType, rackNode::arpeggiatorType })
        require(main.session.addRackNode(rack, type, { 0.2f, 0.2f }).wasOk(), "Snapshots: every MIDI node");
    const auto model = main.session.rack(rack);
    const auto remap = std::find_if(model->nodes.begin(), model->nodes.end(), [](const auto& node) { return node.type == rackNode::ccRemapType; });
    require(remap != model->nodes.end() && main.session.setRackNodeText(rack, remap->id, "map", "1>11 2>21").wasOk(), "Snapshots: remap rows");
    main.refresh();
    snapshotNodes(main);
}

// With COMPOSER_NODE_SNAPSHOTS set, the modulator nodes and the first box's macro strip as PNGs.
static void snapshotModulators(MainComponent& main)
{
    if (juce::SystemStats::getEnvironmentVariable("COMPOSER_NODE_SNAPSHOTS", {}).isNotEmpty())
    {
        // With a cable each way, so the chip and the target rows show.
        const auto rack = main.session.racks(main.session.selectedTrackIdentity()).front().id;
        const auto nodes = main.session.rack(rack)->nodes;
        juce::String lfo, envelope, gain;
        for (const auto& n : nodes)
        {
            if (n.type == rackNode::lfoType) lfo = n.id;
            if (n.type == rackNode::envelopeType) envelope = n.id;
            if (n.type == rackNode::gainType) gain = n.id;
        }
        main.session.modulate(rack, lfo, gain, "pan");
        main.session.modulate(rack, envelope, lfo, "depth");
        main.refresh();
    }
    snapshotNodes(main);
    const auto folder = juce::SystemStats::getEnvironmentVariable("COMPOSER_NODE_SNAPSHOTS", {});
    if (folder.isEmpty()) return;
    if (auto* strip = titled<juce::Component>(main.rackEditor, "Macros"))
    {
        auto file = juce::File(folder).getChildFile("MacroStrip.png");
        file.deleteFile();
        juce::FileOutputStream stream(file);
        juce::PNGImageFormat().writeImageToStream(strip->createComponentSnapshot(strip->getLocalBounds(), true, 2.0f), stream);
    }
    if (auto* graph = main.rackEditor.graphOf(0))
    {
        auto file = juce::File(folder).getChildFile("ModulationGraph.png");
        file.deleteFile();
        juce::FileOutputStream stream(file);
        juce::PNGImageFormat().writeImageToStream(graph->createComponentSnapshot(graph->getLocalBounds(), true, 1.0f), stream);
    }
}

static juce::MouseEvent mouse(juce::Component& target, juce::Point<float> point, int extraModifiers = 0)
{
    return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier | extraModifiers),
                            1.0f, 0, 0, 0, 0, &target, &target, juce::Time::getCurrentTime(), point, juce::Time::getCurrentTime(), 1, false);
}

// D59.4: the modulator nodes, a mod cable dragged onto a knob and onto a macro, the arc's end dragged,
// the modulation callout, the snapshot row and its commands.
static void runModulation(const juce::File& directory)
{
    MainComponent main(directory.getChildFile("ModulationUI"));
    main.setSize(1600, 1100);
    auto& session = main.session;
    require(session.selectTrack(0), "D59.4 UI: select the first track");
    main.refresh();
    require(main.commands.invoke(command::showFxRacks) && main.commands.invoke(command::newRack), "D59.4 UI: a rack in the tab");
    const auto rack = session.racks(session.selectedTrackIdentity()).front().id;
    require(!main.commands.enabled(command::rackMorphToA) && main.commands.enabled(command::rackStoreSnapshotA), "D59.4 UI: Store waits for nothing, Morph for a snapshot");
    for (const auto& [type, at] : { std::pair { rackNode::lfoType, juce::Point<float> { 0.0f, 0.0f } }, std::pair { rackNode::envelopeType, juce::Point<float> { 0.0f, 0.55f } },
                                    std::pair { rackNode::pumpType, juce::Point<float> { 0.45f, 0.6f } }, std::pair { rackNode::gainType, juce::Point<float> { 0.45f, 0.1f } } })
        require(session.addRackNode(rack, type, at).wasOk(), "D59.4 UI: the modulators and a Gain");
    main.refresh();
    const auto find = [&](const juce::String& name) -> juce::Component*
    {
        for (auto* view : main.rackEditor.nodeViews(0)) if (view->getTitle() == name) return view;
        return nullptr;
    };
    const auto idOf = [&](const juce::String& type)
    {
        const auto current = *session.rack(rack); // a copy: the loop must not run over a temporary
        for (const auto& n : current.nodes) if (n.type == type) return n.id;
        return juce::String();
    };
    auto* lfo = find("LFO");
    auto* envelope = find("Envelope");
    auto* pump = find("Pump");
    auto* gain = find("Gain");
    require(lfo && envelope && pump && gain, "D59.4 UI: every node is shown");
    require(titled<juce::Component>(*lfo, "LFO shape") && titled<juce::Button>(*lfo, "Shape Custom") && titled<juce::Slider>(*lfo, "Depth")
        && titled<juce::TextButton>(*lfo, "Retrigger")->getButtonText().startsWith("Retrig Free") && titled<juce::TextButton>(*lfo, "Snap")->getButtonText().startsWith("Snap 1/8"),
        "D59.4 UI (board 9): the LFO's shapes, shape box, knobs, Retrig and Snap menus");
    require(titled<juce::Slider>(*lfo, "Synced rate")->isVisible() && !titled<juce::Slider>(*lfo, "Rate")->isVisible()
        && titled<juce::Label>(*lfo, "Synced rate value")->getText() == "1/2", "D59.4 UI (board 9): synced, the one Rate knob shows a note value");
    titled<juce::Label>(*lfo, "Synced rate value")->setText("1/8 T", juce::sendNotificationSync);
    require(session.rackNodeValue(rack, idOf(rackNode::lfoType), "rateIndex") == 3 && session.rackNodeValue(rack, idOf(rackNode::lfoType), "feel") == 1,
        "D59.4 UI (board 9): a typed note value with its feel");
    lfo = find("LFO");
    titled<juce::Button>(*lfo, "Rate free")->onClick();
    lfo = find("LFO");
    require(session.rackNodeValue(rack, idOf(rackNode::lfoType), "sync") == 0 && titled<juce::Label>(*lfo, "Rate value")->isVisible()
        && !titled<juce::Slider>(*lfo, "Synced rate")->isVisible() && titled<juce::Slider>(*lfo, "Rate")->isVisible(), "D59.4 UI: Hz shows the free rate as a knob");
    titled<juce::Label>(*lfo, "Rate value")->setText("2.5", juce::sendNotificationSync);
    require(std::abs(session.rackNodeValue(rack, idOf(rackNode::lfoType), "rate") - 2.5) < 0.01, "D59.4 UI: the value under the knob takes a typed value");
    titled<juce::Button>(*lfo, "Shape Custom")->onClick();
    require(session.rackNodeValue(rack, idOf(rackNode::lfoType), "shape") == rackNode::LfoNode::custom, "D59.4 UI: a shape segment picks the shape");
    require(titled<juce::Slider>(*envelope, "Hold") != nullptr && !titled<juce::Slider>(*envelope, "Hold")->isEnabled()
        && titled<juce::Label>(*envelope, "Threshold value")->getText() == "-24.0 dB", "D59.4 UI: ADSR dims Hold; the threshold's one readout");
    require(titled<juce::Slider>(*envelope, "Threshold") != nullptr, "D59.4 UI: the threshold is a knob too");
    titled<juce::Button>(*envelope, "Mode AHDSR")->onClick();
    envelope = find("Envelope");
    require(titled<juce::Slider>(*envelope, "Hold")->isEnabled(), "D59.4 UI: AHDSR lights Hold");
    pump = find("Pump");
    require(!titled<juce::Button>(*pump, "Pump note")->isVisible() && titled<juce::Button>(*pump, "Rate")->isVisible()
        && titled<juce::Slider>(*pump, "Lookahead") != nullptr && titled<juce::Label>(*pump, "Lookahead value")->getText() == "0.0 ms",
        "D59.4 UI (board 9): on the grid the trigger row shows Rate, not Note; Lookahead is a knob");
    titled<juce::Label>(*pump, "Lookahead value")->setText("4", juce::sendNotificationSync);
    require(session.rackNodeValue(rack, idOf(rackNode::pumpType), "lookahead") == 40, "D59.4 UI: a typed lookahead");
    titled<juce::Button>(*pump, "Trigger MIDI note")->onClick();
    main.refresh();
    pump = find("Pump");
    require(titled<juce::Button>(*pump, "Pump note")->isVisible() && !titled<juce::Button>(*pump, "Rate")->isVisible(),
        "D59.4 UI (board 9): MIDI note swaps Note in for Rate");
    titled<juce::Button>(*pump, "Trigger Grid")->onClick();
    main.refresh();
    for (auto* view : main.rackEditor.nodeViews(0))
    {
        std::vector<juce::Component*> shown;
        for (auto* child : view->getChildren())
            if (child->isVisible() && !child->getBounds().isEmpty())
            {
                require(view->getLocalBounds().contains(child->getBounds()), "D59.4 UI: every control sits inside its node");
                shown.push_back(child);
            }
        if (view != find("LFO") && view != find("Envelope") && view != find("Pump")) continue; // the D59.4 nodes
        for (size_t i = 0; i < shown.size(); ++i)
            for (size_t j = i + 1; j < shown.size(); ++j)
                require(!shown[i]->getBounds().intersects(shown[j]->getBounds()) || shown[i]->getTitle().endsWith(" value") || shown[j]->getTitle().endsWith(" value")
                        || shown[i]->getTitle().startsWith("Edit modulation of") || shown[j]->getTitle().startsWith("Edit modulation of"),
                        ("D59.4 UI: no two controls overlap in " + view->getTitle() + ": " + shown[i]->getTitle() + " / " + shown[j]->getTitle()).toRawUTF8());
    }

    // A mod cable dragged from the LFO's hollow pin onto the Gain's Pan knob.
    auto* graph = main.rackEditor.graphOf(0);
    lfo = find("LFO");
    gain = find("Gain");
    const auto pin = juce::Point<float>(static_cast<float>(lfo->getRight()), static_cast<float>(lfo->getY() + 32 + 9 - 4));
    auto* pan = titled<juce::Slider>(*gain, "Pan");
    main.rackEditor.viewportOf(0)->setViewPosition(gain->getX() - 20, gain->getY() - 20); // the knob in view, as when dropping by hand
    const auto onPan = graph->getLocalPoint(pan, pan->getLocalBounds().getCentre()).toFloat();
    graph->mouseDown(mouse(*graph, pin));
    require(main.rackEditor.modulationDragSource() == idOf(rackNode::lfoType), "D59.4 UI: the hollow pin starts a mod cable");
    graph->mouseDrag(mouse(*graph, onPan));
    graph->mouseUp(mouse(*graph, onPan));
    auto mods = session.modulations(rack);
    require(mods.size() == 1 && mods[0].node == idOf(rackNode::gainType) && mods[0].parameter == "pan" && main.rackEditor.modulationDragSource().isEmpty(),
        "D59.4 UI: dropped on Pan, the cable modulates it");
    // A dimmed knob takes no cable: the Pump's Rate menu waits, so use the Envelope's Hold outside AHDSR.
    graph = main.rackEditor.graphOf(0);
    envelope = find("Envelope");
    lfo = find("LFO");
    require(session.setRackNodeValue(rack, idOf(rackNode::envelopeType), "mode", rackNode::EnvelopeNode::adsr).wasOk(), "D59.4 UI: back to ADSR");
    main.refresh();
    graph = main.rackEditor.graphOf(0);
    envelope = find("Envelope");
    lfo = find("LFO");
    auto* hold = titled<juce::Slider>(*envelope, "Hold");
    require(!hold->isEnabled(), "D59.4 UI: Hold is dimmed in ADSR");
    main.rackEditor.viewportOf(0)->setViewPosition(envelope->getX() - 20, envelope->getY() - 20);
    const auto lfoPin = juce::Point<float>(static_cast<float>(lfo->getRight()), static_cast<float>(lfo->getY() + 32 + 9 - 4));
    const auto onHold = graph->getLocalPoint(hold, hold->getLocalBounds().getCentre()).toFloat();
    graph->mouseDown(mouse(*graph, lfoPin));
    graph->mouseDrag(mouse(*graph, onHold));
    graph->mouseUp(mouse(*graph, onHold));
    require(session.modulations(rack).size() == 1, "D59.4 UI: a dimmed knob takes no mod cable");
    // ... and from the Envelope's onto macro 1 in the strip (the new cable rebuilt the views).
    graph = main.rackEditor.graphOf(0);
    envelope = find("Envelope");
    const auto envelopePin = juce::Point<float>(static_cast<float>(envelope->getRight()), static_cast<float>(envelope->getY() + 32 + 9 - 4));
    auto* macroKnob = titled<juce::Slider>(main.rackEditor, "Macro 1");
    require(macroKnob != nullptr, "D59.4 UI: macro 1's knob");
    const auto onMacro = graph->getLocalPoint(macroKnob, macroKnob->getLocalBounds().getCentre()).toFloat();
    graph->mouseDown(mouse(*graph, envelopePin));
    graph->mouseDrag(mouse(*graph, onMacro));
    graph->mouseUp(mouse(*graph, onMacro));
    require(session.modulations(rack).size() == 1, "D59.4 UI: dropped on a macro, nothing happens (macros take no mod cables)");
    main.refresh();
    // The ways to the callout: a "~" chip by the modulated knob, and the LFO's target row.
    gain = find("Gain");
    lfo = find("LFO");
    auto* chip = titled<juce::Button>(*gain, "Edit modulation of Pan");
    require(chip != nullptr && chip->isVisible() && titled<juce::Label>(*lfo, "Amount to Gain" + juce::String::fromUTF8(" › ") + "Pan") != nullptr
        && titled<juce::Button>(*lfo, "Remove modulation to Gain" + juce::String::fromUTF8(" › ") + "Pan") != nullptr, "D59.4 UI: the chip and the target row");
    titled<juce::Label>(*lfo, "Amount to Gain" + juce::String::fromUTF8(" › ") + "Pan")->setText("30", juce::sendNotificationSync);
    require(std::abs(session.modulations(rack)[0].amount - 0.3) < 1.0e-3, "D59.4 UI: a typed amount on the target row");
    require(session.undo(), "D59.4 UI: back to 50 %");
    main.refresh();

    // The arc's end: Pan sits at the centre, 50 % reaches its right end; dragging the end back to 3/4 makes it 25 %.
    gain = find("Gain");
    pan = titled<juce::Slider>(*gain, "Pan");
    const auto knob = pan->getBounds().toFloat();
    const auto radius = std::min(knob.getWidth(), knob.getHeight()) * 0.5f + 3.0f;
    const auto sweep = [&](double at)
    { return knob.getCentre().getPointOnCircumference(radius, juce::MathConstants<float>::pi * (1.2f + 1.6f * static_cast<float>(at))); };
    gain->mouseDown(mouse(*gain, sweep(1.0)));
    gain->mouseDrag(mouse(*gain, sweep(0.75)));
    gain->mouseUp(mouse(*gain, sweep(0.75)));
    mods = session.modulations(rack);
    const auto onGain = std::find_if(mods.begin(), mods.end(), [](auto& m) { return m.parameter == "pan"; });
    require(onGain != mods.end() && std::abs(onGain->amount - 0.25) < 0.03, "D59.4 UI: the arc's end sets the amount");
    require(session.undo() && std::abs(session.modulations(rack)[0].amount - 0.5) < 1.0e-3, "D59.4 UI: the arc drag is one undo step");
    require(session.redo(), "D59.4 UI: redo");

    // Selected and deleted with the shared Delete; the callout lists the control's sources.
    main.rackEditor.editModulation(rack, onGain->node, "pan", gain->getScreenBounds());
    require(main.rackEditor.modulationEditorOpen(), "D59.4 UI: the modulation callout opens");
    main.rackEditor.selectModulation(rack, *onGain);
    require(main.rackEditor.canDeleteSelection(), "D59.4 UI: a selected mod cable can be deleted");
    main.rackEditor.deleteSelection();
    require(session.modulations(rack).empty(), "D59.4 UI: Delete removes the mod cable");

    // The snapshot row: Store A, a macro move, Store B, then the morph between them.
    auto* storeA = titled<juce::Button>(main.rackEditor, "Store snapshot A");
    require(storeA != nullptr && !titled<juce::Slider>(main.rackEditor, "Morph")->isEnabled(), "D59.4 UI: the morph waits for a snapshot");
    const auto macro = session.macros(rack)[1].id;
    require(session.setMacroValue(rack, macro, 0.0).wasOk(), "D59.4 UI: macro 2 at 0 %");
    storeA->onClick();
    require(session.setMacroValue(rack, macro, 1.0).wasOk(), "D59.4 UI: macro 2 at 100 %");
    titled<juce::Button>(main.rackEditor, "Store snapshot B")->onClick();
    auto* morph = titled<juce::Slider>(main.rackEditor, "Morph");
    require(morph->isEnabled() && main.commands.enabled(command::rackMorphToA), "D59.4 UI: the morph and its commands wake up");
    morph->setValue(0.5, juce::sendNotificationSync);
    require(std::abs(session.macro(rack, macro)->value - 0.5) < 1.0e-3, "D59.4 UI: the fader morphs the macros");
    require(main.commands.invoke(command::rackMorphToA) && std::abs(session.macro(rack, macro)->value) < 1.0e-3, "D59.4 UI: Morph to A");
    snapshotModulators(main);
}

static void checkSingleSplitFeedback(const juce::File& directory)
{
    MainComponent main(directory.getChildFile("D63SplitFeedback"));
    main.setSize(1400, 900);
    auto& session = main.session;
    const auto track = session.trackIdentity(0);
    require(session.selectTrack(0) && session.addInstrumentRack(track).wasOk(), "D63 UI: instrument rack");
    const auto rack = session.instrumentRack(track);
    require(session.addRackNode(rack, rackNode::articulationType, {}).wasOk(), "D63 UI: Split");
    const auto node = RackChecks::node(*session.rack(rack), rackNode::articulationType)->id;
    main.refresh();
    main.rackEditor.select(rack, { node }, {});
    const auto before = session.rackPreset(rack);
    main.rackEditor.duplicateSelection();
    require(main.status.getText() == "This track already has an Articulation Split."
        && main.rackEditor.selectedNodes() == juce::StringArray { node }
        && before.isEquivalentTo(session.rackPreset(rack)),
        "D63 UI: duplicate rejection uses the existing status log and preserves selection/state");
    auto effect = session.rackPreset(rack);
    effect.setProperty("kind", "effect", nullptr);
    main.rackEditor.insertPreset(effect, "Conflicting preset");
    require(main.status.getText() == "This track already has an Articulation Split."
        && main.rackEditor.selectedNodes() == juce::StringArray { node } && session.racks(track).size() == 1,
        "D63 UI: preset rejection uses the existing status log and preserves selection");
}

static void run(const juce::File& directory)
{
    checkSingleSplitFeedback(directory);
    MainComponent main(directory.getChildFile("RacksUI"));
    main.setSize(1400, 900);
    auto& session = main.session;
    require(session.selectTrack(0), "D59 UI: select the first track");
    main.refresh();
    require(main.racksButton.isVisible() && !main.racksButton.getToggleState(), "D59 UI: FX Racks sits beside Mixer, off");
    require(main.commands.invoke(command::showFxRacks) && session.racksShown() && !session.mixerShown()
        && main.rackEditor.isVisible() && !main.mixer.isVisible() && main.racksButton.getToggleState(), "D59 UI: the command shows the tab");
    require(main.rackEditor.boxCount() == 0 && main.rackEditor.newRack != nullptr && main.rackEditor.newRack->isVisible(),
        "D59 UI: a track without racks shows only the New rack box");
    require(main.commands.enabled(command::newRack) && main.commands.invoke(command::newRack), "D59 UI: New rack");
    const auto rack = session.racks(session.trackIdentity(0)).front().id;
    require(main.rackEditor.boxCount() == 1 && main.rackEditor.focusedRack() == rack, "D59 UI: one box, focused");
    auto* box = main.rackEditor.graphOf(0)->getParentComponent();
    require(main.rackEditor.nodeViews(0).size() == 2 && box->getWidth() > 400 && main.rackEditor.graphOf(0)->getHeight() > 100,
        "D59 UI: the box shows In and Out in a graph");
    require(main.commands.enabled(command::rackAddNode) && !main.commands.enabled(command::rackBypassSelection),
        "D59 UI: add is available, bypass waits for a selection");

    require(session.addRackNode(rack, rackNode::gainType, { 0.5f, 0.3f }).wasOk(), "D59 UI: a Gain node");
    main.refresh();
    require(main.rackEditor.nodeViews(0).size() == 3, "D59 UI: the new node is shown");
    auto* gain = main.rackEditor.nodeViews(0)[1];
    const auto gainID = session.rack(rack)->nodes[1].id;
    require(titled<juce::Slider>(*gain, "Gain") && titled<juce::Slider>(*gain, "Pan") && titled<juce::Slider>(*gain, "Width")
        && titled<juce::Button>(*gain, "Invert left phase"), "D59 UI: Gain shows its fader, knobs and phase buttons");
    titled<juce::Slider>(*gain, "Gain")->setValue(-12.0, juce::sendNotificationSync);
    require(std::abs(session.rackNodeValue(rack, gainID, "gain") + 12.0) < 1e-3, "D59 UI: the fader sets the node");

    main.rackEditor.select(rack, { gainID }, {});
    require(main.commands.enabled(command::rackBypassSelection) && main.commands.invoke(command::rackBypassSelection)
        && session.rack(rack)->nodes[1].bypassed, "D59 UI: bypass the selected node");
    main.rackEditor.graphOf(0)->grabKeyboardFocus();
    main.rackEditor.select(rack, { gainID }, {});
    // Off screen nothing takes keyboard focus; on screen the graph's focus makes the racks context.
    if (main.commandContext() == MainComponent::CommandContext::racks)
        require(main.commands.enabled(command::deleteSelection) && main.commands.invoke(command::deleteSelection)
            && session.rack(rack)->nodes.size() == 2, "D59 UI: Delete removes the selected node");
    else
        main.rackEditor.deleteSelection();
    require(session.undo() && session.rack(rack)->nodes.size() == 3, "D59 UI: undo brings it back");

    // The graph scrolls in both directions over nodes spread wider than the box, and its range
    // shrinks again when they go.
    require(session.moveRackNode(rack, gainID, { 1.0f, 1.0f }).wasOk() && session.addRackNode(rack, rackNode::mixType, { 0.0f, 0.0f }).wasOk(),
        "D59 UI: spread two nodes to opposite corners");
    main.refresh();
    auto* scroller = main.rackEditor.viewportOf(0);
    const auto spread = main.rackEditor.graphOf(0)->getBounds();
    require(scroller != nullptr && spread.getWidth() > scroller->getWidth() && spread.getHeight() > scroller->getHeight(),
        "D59 UI: the graph canvas scrolls both ways");
    // In and Out are rails on the visible edges, and stay there while the graph scrolls.
    const auto railsOnEdges = [&]
    {
        const auto area = scroller->getViewArea();
        juce::Component *in = nullptr, *out = nullptr;
        for (auto* view : main.rackEditor.nodeViews(0))
            (view->getTitle() == "In" ? in : view->getTitle() == "Out" ? out : view) = view;
        return in != nullptr && out != nullptr && in->getX() == area.getX() && out->getRight() == area.getRight()
            && in->getHeight() == area.getHeight();
    };
    require(railsOnEdges(), "D59 UI: In and Out sit on the visible edges");
    scroller->setViewPosition(scroller->getViewPosition() + juce::Point<int>(120, 60));
    require(railsOnEdges(), "D59 UI: In and Out follow the scroll");
    juce::String mixID;
    const auto spreadRack = *session.rack(rack); // a copy: the range must outlive the loop
    for (const auto& node : spreadRack.nodes)
        if (node.id != gainID && node.id != ProjectSession::rackInput && node.id != ProjectSession::rackOutput) mixID = node.id;
    require(session.removeRackNodes(rack, { mixID }).wasOk(), "D59 UI: remove the corner node");
    main.refresh();
    scroller = main.rackEditor.viewportOf(0);
    require(main.rackEditor.graphOf(0)->getWidth() < spread.getWidth() && main.rackEditor.graphOf(0)->getHeight() < spread.getHeight()
        && railsOnEdges(), "D59 UI: the scroll range shrinks to the remaining nodes");

    // Duplicate through the shared command and the selection; the copies become the selection.
    main.rackEditor.select(rack, { gainID }, {});
    require(main.rackEditor.canDuplicateSelection(), "D59 UI: a selected node can be duplicated");
    main.rackEditor.duplicateSelection();
    require(session.rack(rack)->nodes.size() == 4 && main.rackEditor.selectedNodes().size() == 1
        && !main.rackEditor.selectedNodes().contains(gainID), "D59 UI: the copy is selected");
    main.rackEditor.select(rack, { gainID, main.rackEditor.selectedNodes()[0] }, {});
    main.rackEditor.deleteSelection();
    require(session.rack(rack)->nodes.size() == 2, "D59 UI: several selected nodes go in one delete");
    require(session.undo() && session.rack(rack)->nodes.size() == 4 && session.undo() && session.rack(rack)->nodes.size() == 3,
        "D59 UI: undo restores them, then removes the copy");

    // The plugin format and the crossover's spectrum.
    require(session.addRackNode(rack, rackNode::crossoverType, { 0.2f, 0.5f }).wasOk(), "D59 UI: a crossover");
    main.refresh();
    juce::Component* crossover = nullptr;
    for (auto* view : main.rackEditor.nodeViews(0)) if (view->getTitle() == "Crossover") crossover = view;
    require(crossover != nullptr && titled<juce::Component>(*crossover, "Crossover spectrum") != nullptr
        && titled<juce::Label>(*crossover, "Split 1") != nullptr && titled<juce::Label>(*crossover, "Split 1")->getText() == "250 Hz"
        && titled<juce::Label>(*crossover, "Split 2")->getText() == "3.20 kHz", "D59 UI: spectrum and split fields with units");

    // Detach: the rack opens in its own window, which is part of the racks context.
    main.rackEditor.detach(rack);
    require(main.rackEditor.isDetached(rack) && main.rackEditor.hasWindows(), "D59 UI: the rack detaches into a window");
    main.rackEditor.detach(rack);
    require(main.rackEditor.windowCount() == 1, "D59 UI: detaching again brings the same window forward");
    require(main.rackEditor.owns(main.rackEditor.windowOf(rack)), "D59 UI: the window belongs to the racks context");
    require(&main.rackEditor.windowOf(rack)->getLookAndFeel() == &main.getLookAndFeel(), "D59 UI: the window uses the app's look and feel");
    // A full-screen window shows the grid to its edges: the graph grows to fill a viewport larger than the canvas.
    if (auto* window = dynamic_cast<juce::ResizableWindow*>(main.rackEditor.windowOf(rack)))
    {
        window->getContentComponent()->setSize(2600, 1500);
        juce::Viewport* big = nullptr;
        for (auto* child : window->getContentComponent()->getChildren())
            if (auto* found = dynamic_cast<juce::Viewport*>(child)) big = found;
        // The visible area, not the viewport's bounds: on a small screen the window is clamped and a scroll bar takes a strip.
        require(big != nullptr && big->getViewedComponent()->getWidth() >= big->getViewWidth()
            && big->getViewedComponent()->getHeight() >= big->getViewHeight(), "D59 UI: a large window's grid is never cut off");
    }
    main.rackEditor.closeWindows();
    require(!main.rackEditor.hasWindows(), "D59 UI: windows close");

    // An insert slot holding a rack opens its box, not a plugin window.
    require(main.commands.invoke(command::showMixer) && session.mixerShown(), "D59 UI: back to the mixer");
    main.openEffectEditor(0);
    require(session.racksShown() && main.rackEditor.focusedRack() == rack, "D59 UI: the rack's slot opens its box");
    require(main.commands.invoke(command::showFxRacks) && !main.rackEditor.isVisible(), "D59 UI: the command toggles the tab off");

    // ---- D59.2: the macro strip, map mode, pins in the header and the mixer column ----------
    require(main.commands.invoke(command::showFxRacks) && main.rackEditor.isVisible(), "D59.2 UI: the tab again");
    main.rackEditor.refresh();
    const auto macros = session.macros(rack);
    require(main.rackEditor.macroCellCount(0) == static_cast<int>(macros.size()) && macros.size() == 8, "D59.2 UI: the box shows its 8 macros");
    // Lowering the count over macros with mappings asks first; over empty ones it does not.
    require(main.rackEditor.macroCountLoss(rack, 4).isEmpty(), "D59.2 UI: empty macros go without a question");
    main.rackEditor.setMacroCount(rack, 4);
    require(session.macros(rack).size() == 4 && !main.rackEditor.confirmingMacroCount() && session.undo() && session.macros(rack).size() == 8,
        "D59.2 UI: and their count changes at once");
    {
        const auto gainNode = RackChecks::node(*session.rack(rack), rackNode::gainType)->id;
        require(session.mapMacro(rack, macros[6].id, gainNode, "pan").wasOk() && session.setMacroPinned(rack, macros[7].id, true).wasOk(),
            "D59.2 UI: map and pin the highest macros");
        require(main.rackEditor.macroCountLoss(rack, 6) == juce::String::fromUTF8("Macros 7–8 have 1 mapping, 1 pin."),
            "D59.2 UI: the question names what would go");
        main.rackEditor.setMacroCount(rack, 6);
        require(main.rackEditor.confirmingMacroCount() && session.macros(rack).size() == 8, "D59.2 UI: nothing goes before the answer");
        // Answer "Remove" through the box's own callback, as a click does (it once crashed here).
        auto* alert = style::Dialog::frontmost();
        if (alert != nullptr)
        {
            alert->answer(1);
            require(!main.rackEditor.confirmingMacroCount() && session.macros(rack).size() == 6, "D59.2 UI: Remove removes them");
            require(session.undo() && session.macros(rack).size() == 8, "D59.2 UI: and undo brings them back");
        }
        else main.rackEditor.countConfirmation = {};
        require(session.undo() && session.undo() && session.macros(rack)[6].mappings.empty() && !session.macros(rack)[7].pinned,
            "D59.2 UI: undo the map and the pin");
    }
    require(!main.commands.enabled(command::rackMacroMap) || main.rackEditor.mapModeOn(), "D59.2 UI: map waits for a selected macro");
    main.rackEditor.selectMacro(rack, macros.front().id);
    for (const auto id : { command::rackMacroMap, command::rackMacroLearn, command::rackMacroPin, command::rackMacroEdit,
                           command::rackMacroRename, command::rackMacroReset })
        require(main.commands.enabled(id), "D59.2 UI: macro commands follow the selected macro");
    require(main.commands.invoke(command::rackMacroMap) && session.armedMacro() == macros.front().id, "D59.2 UI: Map arms the macro");
    main.rackEditor.selectMacro(rack, macros[1].id);
    require(main.rackEditor.mapModeOn() && session.armedMacro() == macros[1].id, "D59.2 UI: in map mode a click on another macro arms it");
    main.rackEditor.selectMacro(rack, macros.front().id);
    require(session.armedMacro() == macros.front().id, "D59.2 UI: and back");
    main.refresh();
    const auto gainView = [&]() -> juce::Component*
    {
        for (auto* view : main.rackEditor.nodeViews(0)) if (titled<juce::Slider>(*view, "Gain") != nullptr) return view;
        return nullptr;
    };
    const auto takesClicks = [&] { bool self = false, children = false; titled<juce::Slider>(*gainView(), "Gain")->getInterceptsMouseClicks(self, children); return self; };
    require(gainView() != nullptr && !takesClicks(),
        "D59.2 UI: in map mode the node takes the click on a control");
    {
        bool self = true, children = true;
        auto* nodePower = titled<juce::Button>(*gainView(), "Gain power");
        if (nodePower != nullptr) nodePower->getInterceptsMouseClicks(self, children);
        require(nodePower != nullptr && !self, "D59.2 UI: in map mode the node's power maps too");
    }
    const auto gainNode = RackChecks::node(*session.rack(rack), rackNode::gainType)->id;
    require(session.mapMacro(rack, macros.front().id, gainNode, "gain").wasOk(), "D59.2 UI: map the gain");
    require(main.commands.invoke(command::rackMacroMap) && !main.rackEditor.mapModeOn(), "D59.2 UI: Map again leaves map mode");
    main.refresh();
    require(!takesClicks(), "D59.2 UI: a mapped control ignores drags");
    if (main.rackEditor.isShowing())
    {
        require(main.commands.invoke(command::rackMacroEdit) && main.rackEditor.editorOpen(), "D59.2 UI: the mapping editor opens");
        juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    }
    require(main.commands.invoke(command::rackMacroPin) && session.macro(rack, macros.front().id)->pinned
        && session.hasPinnedMacros(session.selectedTrackIdentity()), "D59.2 UI: pin the macro");
    main.refresh();
    require(main.commands.enabled(command::showPinnedMacros) && main.commands.enabled(command::toggleMacroColumn), "D59.2 UI: pin commands");
    // The macro lane: a row of its own under the track (track -1, so no part gesture lands on it).
    const auto laneRows = [&]
    {
        int lanes = 0;
        const auto info = main.arrangement.rowInfo();
        for (size_t i = 1; i < info.size(); ++i) if (!info[i].isFolder && info[i].track < 0 && info[i - 1].track >= 0) ++lanes;
        return lanes;
    };
    require(laneRows() == 1, "D59.2 UI: a pinned macro opens the track's macro lane");
    require(main.commands.invoke(command::showPinnedMacros) && !session.pinnedMacrosShown(session.selectedTrackIdentity()) && laneRows() == 0,
        "D59.2 UI: the chip's command hides the lane");
    require(main.commands.invoke(command::showPinnedMacros) && session.pinnedMacrosShown(session.selectedTrackIdentity()) && laneRows() == 1,
        "D59.2 UI: and shows it again");
    // D121: MIXER toggles the lower panel on its own.
    require((session.mixerShown() || main.commands.invoke(command::showMixer)) && session.mixerShown(), "D59.2 UI: the mixer");
    main.refresh();
    const auto selected = session.selectedTrackIdentity();
    auto* column = main.mixer.macroColumnFor(selected);
    require(column != nullptr && main.mixer.macroColumnOpen(selected) && column->getWidth() == Mixer::columnOpenWidth,
        "D59.2 UI: the selected track's macro column is open beside its strip");
    require(column->getX() == main.mixer.stripFor(selected)->getRight(), "D59.2 UI: the column sits right of its strip");
    require(titled<juce::TextButton>(*main.mixer.stripFor(selected), juce::String::fromUTF8("Macros ◂")) != nullptr,
        "D59.2 UI: the strip carries the column's toggle row");
    require(main.commands.invoke(command::toggleMacroColumn) && !main.mixer.macroColumnOpen(selected) && !column->isVisible(),
        "D59.2 UI: a closed column leaves no trace beside the strip");
    require(titled<juce::TextButton>(*main.mixer.stripFor(selected), juce::String::fromUTF8("Macros ▸")) != nullptr,
        "D59.2 UI: the strip's row opens it again");
    main.commands.invoke(command::toggleMacroColumn);
    // A short mixer wraps the macros into more columns rather than hiding any.
    for (const auto& macro : macros) session.setMacroPinned(rack, macro.id, true);
    main.refresh();
    const auto mixerSize = main.mixer.getBounds();
    main.mixer.setSize(mixerSize.getWidth(), 300);
    auto* grid = titled<PinnedMacroGrid>(*column, "Pinned macros");
    require(grid != nullptr && column->getWidth() == 2 * Mixer::columnOpenWidth && grid->count() == 8 && grid->fitting() == 8,
        "D59.2 UI: a short mixer wraps the macro column");
    main.mixer.setBounds(mixerSize);
    runMidi(directory);
    runPerformance(directory);
    snapshotMidiNodes(directory);
    runModulation(directory);
    runFolding(directory);
}

// D59.4 review 3 (board 12): the tab's own height, spines, the focused rack at full width, folded nodes.
static void runFolding(const juce::File& directory)
{
    MainComponent main(directory.getChildFile("FoldingUI"));
    main.setSize(2000, 1000); // D121: the view shares the width with the track column; two open racks still fit
    auto& session = main.session;
    require(session.selectTrack(0), "D59.4 fold UI: select the first track");
    main.refresh();
    require(main.commands.invoke(command::showFxRacks), "D59.4 fold UI: the FX Racks tab");
    // D121: FX Racks takes the arrangement's area right of the track column, under the tool row and the
    // timeline header; the Mixer opens below it on its own.
    main.resized();
    require(main.rackEditor.isVisible() && main.rackEditor.getY() == main.arrangement.getY() + main.arrangement.bodyTop()
                && main.rackEditor.getX() == main.arrangement.getX() + main.arrangement.trackColumnWidth(),
            "D59.4 fold UI: the view fills the arrangement's area");
    main.commands.invoke(command::showMixer);
    require(main.rackEditor.isVisible() && main.mixer.isVisible(), "D59.4 fold UI: the mixer opens below the racks");
    main.commands.invoke(command::showMixer);

    // Three racks: the newest opens across the tab, the others fold to spines in chain order.
    for (int i = 0; i < 3; ++i) require(main.commands.invoke(command::newRack), "D59.4 fold UI: a new rack");
    main.refresh();
    auto& editor = main.rackEditor;
    const auto box = [&](int i) { return editor.viewportOf(i)->getParentComponent(); };
    auto racks = session.racks(session.selectedTrackIdentity());
    require(racks.size() == 3 && editor.boxCount() == 1 && editor.spineCount() == 2 && editor.boxRack(0) == racks[2].id,
        "D59.4 fold UI: the new rack is open, the others are spines");
    require(editor.spineOf(0)->getX() < editor.spineOf(1)->getX() && editor.spineOf(1)->getX() < box(0)->getX()
        && editor.spineOf(0)->getWidth() == 32 && editor.newRack->getX() > box(0)->getRight() && editor.newRack->getRight() <= editor.view.getWidth()
        && box(0)->getWidth() >= editor.view.getWidth() - 2 * (32 + 8) - (120 + 8) - 3 * 8, "D59.4 fold UI: the open rack takes the width; spines, then New rack, in view");
    auto* spine = editor.spineOf(0);
    spine->mouseDown(mouse(*spine, { 10.0f, 60.0f }));
    require(editor.boxCount() == 1 && editor.boxRack(0) == racks[0].id && editor.focusedRack() == racks[0].id && editor.spineCount() == 2,
        "D59.4 fold UI: a click on a spine swaps that rack in");
    spine = editor.spineOf(0);
    spine->mouseDown(mouse(*spine, { 10.0f, 60.0f }, juce::ModifierKeys::shiftModifier));
    require(editor.boxCount() == 2 && editor.spineCount() == 1 && box(0)->getWidth() == box(1)->getWidth()
        && editor.newRack->getRight() <= editor.getWidth(), "D59.4 fold UI: Shift-click opens a rack beside the open one");
    require(main.commands.invoke(command::rackFoldRack) && editor.boxCount() == 1 && editor.boxRack(0) == racks[1].id,
        "D59.4 fold UI: Fold or unfold rack folds the focused rack to its spine");
    require(main.commands.invoke(command::rackFocusNext) && editor.focusedRack() == racks[1].id && editor.boxCount() == 1 && editor.boxRack(0) == racks[1].id,
        "D59.4 fold UI: Focus next rack opens the next rack in chain order");
    require(main.commands.invoke(command::rackFocusNext) && editor.focusedRack() == racks[2].id && editor.boxRack(0) == racks[2].id
        && main.commands.invoke(command::rackFocusPrevious) && editor.focusedRack() == racks[1].id, "D59.4 fold UI: next and previous");

    // Folded nodes: one line with power, name and pins; ▸ opens them again; nothing enters the history.
    const auto rack = racks[1].id;
    require(session.addRackNode(rack, rackNode::lfoType, { 0.1f, 0.1f }).wasOk() && session.addRackNode(rack, rackNode::gainType, { 0.5f, 0.4f }).wasOk(),
        "D59.4 fold UI: an LFO and a Gain");
    const auto idOf = [&](const juce::String& type)
    {
        const auto current = *session.rack(rack); // a copy: the loop must not run over a temporary
        for (const auto& n : current.nodes) if (n.type == type) return n.id;
        return juce::String();
    };
    const auto lfoID = idOf(rackNode::lfoType), gainID = idOf(rackNode::gainType);
    require(session.modulate(rack, lfoID, gainID, "pan").wasOk(), "D59.4 fold UI: the LFO moves the Gain's Pan");
    main.refresh();
    const auto view = [&](const juce::String& name) -> juce::Component*
    {
        for (auto* v : editor.nodeViews(0)) if (v->getTitle() == name) return v;
        return nullptr;
    };
    const auto folded = [&](juce::Component* v) { return editor.viewFolded(v); };
    const auto openAt = view("Gain")->getPosition();
    editor.select(rack, { gainID }, {});
    require(main.commands.invoke(command::rackFoldNodes) && session.rack(rack)->nodes.size() > 0, "D59.4 fold UI: fold the selected node");
    auto* gain = view("Gain");
    int shown = 0;
    for (auto* child : gain->getChildren()) shown += child->isVisible() ? 1 : 0;
    require(folded(gain) && gain->getHeight() == 24 && gain->getWidth() < 210 && gain->getPosition() == openAt && shown == 3
        && titled<juce::Button>(*gain, "Edit modulation of Gain")->isVisible() && titled<juce::Button>(*gain, "Unfold node")->isVisible()
        && std::abs(editor.viewPin(gain, false, 0).y - static_cast<float>(gain->getY() + 12)) < 0.5f,
        "D59.4 fold UI: a folded node is one line (power, name, ~, ▸) in its place, its pins on the edges");
    const int nameRight = titled<juce::Button>(*gain, "Edit modulation of Gain")->getX() - 4;
    require(nameRight - 24 >= juce::GlyphArrangement::getStringWidthInt(style::font(12.0f).boldened(), "Gain") + 2,
            "The folded Gain label fits before its modulation chip");
    titled<juce::Button>(*gain, "Unfold node")->onClick();
    require(!folded(view("Gain")) && view("Gain")->getHeight() > 24, "D59.4 fold UI: ▸ opens it again");
    require(main.commands.invoke(command::rackFoldAll), "D59.4 fold UI: Fold all");
    const auto all = *session.rack(rack);
    for (const auto& n : all.nodes)
        if (n.id != ProjectSession::rackInput && n.id != ProjectSession::rackOutput) require(n.folded, "D59.4 fold UI: Fold all folds every node");
    require(session.undo() && session.modulations(rack).empty() && session.rack(rack)->nodes[1].folded, "D59.4 fold UI: folding is not an undo step");

    // Holding a mod pin over a folded node opens it until the drop, so the cable lands on a knob.
    main.refresh();
    auto* lfo = view("LFO");
    gain = view("Gain");
    require(folded(lfo) && folded(gain), "D59.4 fold UI: both folded");
    auto* graph = editor.graphOf(0);
    editor.viewportOf(0)->setViewPosition(lfo->getX() - 20, lfo->getY() - 20);
    graph->mouseDown(mouse(*graph, editor.viewModPin(lfo)));
    require(editor.modulationDragSource() == lfoID, "D59.4 fold UI: a folded modulator's mod pin starts a cable");
    graph->mouseDrag(mouse(*graph, { static_cast<float>(gain->getX() + 30), static_cast<float>(gain->getY() + 10) }));
    require(!folded(gain) && titled<juce::Slider>(*gain, "Pan")->isVisible(), "D59.4 fold UI: the folded Gain opens under the pointer");
    auto* pan = titled<juce::Slider>(*gain, "Pan");
    editor.viewportOf(0)->setViewPosition(gain->getX() - 20, gain->getY() - 20); // the knob in view, as when dropping by hand
    const auto onPan = graph->getLocalPoint(pan, pan->getLocalBounds().getCentre()).toFloat();
    graph->mouseDrag(mouse(*graph, onPan));
    graph->mouseUp(mouse(*graph, onPan));
    const auto mods = session.modulations(rack);
    require(mods.size() == 1 && mods[0].node == gainID && mods[0].parameter == "pan" && session.rack(rack)->nodes[2].folded,
        "D59.4 fold UI: dropped on Pan, the cable lands and the Gain folds again");
    main.refresh();
    gain = view("Gain");
    require(folded(gain) && titled<juce::Button>(*gain, "Edit modulation of Gain")->isVisible(), "D59.4 fold UI: the folded target shows its ~ chip");
    // For the board comparison: the window with the tab, the spines, a folded target and an open modulator.
    session.setRackNodesFolded(rack, { lfoID }, false);
    main.refresh();
    snapshot(main, "FxRacksTab");
}

// D59.3a: the instrument rack's commands, its PLUGIN box and the MIDI node views.
static void runMidi(const juce::File& directory)
{
    MainComponent main(directory.getChildFile("MidiRacksUI"));
    main.setSize(1400, 900);
    auto& session = main.session;
    require(session.selectTrack(0), "D59.3a UI: select the first track");
    main.refresh();
    const auto track = session.selectedTrackIdentity();
    require(main.commands.enabled(command::newInstrumentRack) && !main.commands.enabled(command::wrapInstrumentRack),
        "D59.3a UI: an empty slot offers a new instrument rack, nothing to wrap");
    require(main.commands.invoke(command::newInstrumentRack) && session.racksShown(), "D59.3a UI: the command opens the FX Racks tab");
    const auto rack = session.instrumentRack(track);
    require(rack.isNotEmpty() && main.rackEditor.focusedRack() == rack && main.rackEditor.boxCount() == 1, "D59.3a UI: the instrument rack's box, focused");
    require(!main.commands.enabled(command::newInstrumentRack) && !main.commands.enabled(command::wrapInstrumentRack),
        "D59.3a UI: a slot holding a rack offers neither");
    main.commands.invoke(command::showPianoRoll);
    require(main.commands.enabled(command::instrumentEditor) && main.commands.invoke(command::instrumentEditor) && session.racksShown()
        && main.rackEditor.focusedRack() == rack, "D59.3a UI: opening the instrument opens its rack");

    auto* power = titled<juce::Button>(main.rackEditor, session.rack(rack)->name + " power");
    require(power != nullptr, "D59.3a UI: the box has its power");
    power->onClick();
    require(session.instrumentBypassed(track), "D59.3a UI: the PLUGIN box's power bypasses the slot");
    require(session.setInstrumentBypassed(track, false).wasOk(), "D59.3a UI: back on");

    for (const auto* type : { rackNode::keySplitType, rackNode::midiFilterType, rackNode::transposeType, rackNode::channelType })
        require(session.addRackNode(rack, type, { 0.2f, 0.2f }).wasOk(), "D59.3a UI: MIDI nodes");
    main.refresh();
    const auto find = [&](const juce::String& name) -> juce::Component*
    {
        for (auto* view : main.rackEditor.nodeViews(0)) if (view->getTitle() == name) return view;
        return nullptr;
    };
    const auto idOf = [&](const juce::String& type)
    {
        const auto current = *session.rack(rack);
        for (const auto& n : current.nodes) if (n.type == type) return n.id;
        return juce::String();
    };
    auto* split = find("Key Split");
    require(split != nullptr && titled<juce::Component>(*split, "Key Split keyboard") != nullptr
        && titled<juce::Label>(*split, "Split 1") != nullptr && titled<juce::Label>(*split, "Split 1")->getText() == "C3",
        "D59.3a UI: Key Split shows its keyboard and split field");
    titled<juce::Button>(*split, "More zones")->onClick();
    main.refresh();
    split = find("Key Split");
    const auto splitID = idOf(rackNode::keySplitType);
    int zonePins = 0;
    const auto current = *session.rack(rack);
    for (const auto& n : current.nodes) if (n.id == splitID) zonePins = static_cast<int>(n.outputs.size());
    require(titled<juce::Label>(*split, "Split 2") != nullptr && titled<juce::Label>(*split, "Split 2")->getText() == "C4" && zonePins == 3,
        "D59.3a UI: More zones adds a zone pin and its split");
    titled<juce::Label>(*split, "Split 1")->setText("G2", juce::sendNotificationSync);
    require(session.rackNodeValue(rack, splitID, "split1") == 55, "D59.3a UI: a typed note moves the split");

    auto* filter = find("MIDI Filter");
    require(titled<juce::TextButton>(*filter, "Filter mode")->getButtonText().startsWith("Mode: Block"), "D59.3a UI: the filter starts in Block");
    titled<juce::Label>(*filter, "Add CC")->setText("64", juce::sendNotificationSync);
    main.refresh();
    filter = find("MIDI Filter");
    require(titled<juce::Button>(*filter, "Remove CC 64") != nullptr, "D59.3a UI: a typed CC becomes a chip");
    titled<juce::Button>(*filter, "Notes")->onClick();
    const auto filterID = idOf(rackNode::midiFilterType);
    require(session.rackNodeValue(rack, filterID, "notes") == 1, "D59.3a UI: the Notes switch");

    auto* transpose = find("Transpose");
    require(titled<juce::Slider>(*transpose, "Shift") != nullptr && titled<juce::TextButton>(*transpose, "Tonic")->getButtonText().startsWith("Key: C")
        && titled<juce::TextButton>(*transpose, "Scale")->getButtonText().startsWith("Scale: Major"), "D59.3a UI: Transpose shows its knob, tonic and scale");
    titled<juce::Slider>(*transpose, "Shift")->setValue(7.0, juce::sendNotificationSync);
    require(titled<juce::Slider>(*transpose, "Shift")->getTextFromValue(7.0) == "+7 st", "D59.3a UI: semitones read with their unit");
    auto* channel = find("Channel");
    require(titled<juce::TextButton>(*channel, "Listen")->getButtonText().startsWith("Listen: All")
        && titled<juce::TextButton>(*channel, "Send on")->getButtonText().startsWith("Send on: Keep"), "D59.3a UI: Channel shows Listen and Send on");
    for (auto* view : main.rackEditor.nodeViews(0))
        for (auto* child : view->getChildren())
            if (child->isVisible() && !child->getBounds().isEmpty())
                require(view->getLocalBounds().contains(child->getBounds()), "D59.3a UI: every control sits inside its node");
}

// D59.3b: the four new MIDI nodes' views.
static ProjectSession& compoundSession(MainComponent& main) { return main.session; }
static bool newCompoundRack(MainComponent& main) { main.refresh(); return main.commands.invoke(command::newInstrumentRack); }
static void commitSends(MainComponent& main, int row, const juce::String& text)
{
    main.refresh();
    for (auto* view : main.rackEditor.nodeViews(0))
        if (view->getTitle() == "Articulation Split")
        {
            auto* field = titled<juce::Label>(*view, "Row " + juce::String(row) + " keyswitch out");
            field->showEditor();
            require(field->getCurrentTextEditor() != nullptr, "D63 Sends: native field editor");
            field->getCurrentTextEditor()->setText(text, false);
            field->hideEditor(false);
            return;
        }
    require(false, "D63 Sends: field exists");
}

static void runCompoundSendsUI(const juce::File& directory, const juce::File& images)
{
    MainComponent main(directory.getChildFile("CompoundSendsUI"));
    main.setSize(1024, 640);
    auto& session = main.session;
    require(session.selectTrack(0), "D63 Sends UI: track");
    main.refresh();
    const auto track = session.selectedTrackIdentity();
    require(main.commands.invoke(command::newInstrumentRack), "D63 Sends UI: rack");
    const auto rack = session.instrumentRack(track);
    require(session.addRackNode(rack, rackNode::articulationType, { 0.1f, 0.1f }).wasOk(), "D63 Sends UI: Split");
    juce::String id;
    const auto model = *session.rack(rack);
    for (const auto& node : model.nodes) if (node.type == rackNode::articulationType) id = node.id;
    const auto find = [&]() -> juce::Component*
    { for (auto* view : main.rackEditor.nodeViews(0)) if (view->getTitle() == "Articulation Split") return view; return nullptr; };
    main.refresh();
    auto* view = find();
    require(view != nullptr, "D63 Sends UI: visible node");
    auto* skip = titled<juce::ToggleButton>(*view, "Row 1 skip first note");
    require(skip && skip->getButtonText() == "Skip first note" && !skip->getToggleState()
        && view->getLocalBounds().contains(skip->getBounds()) && skip->getWidth() >= 125,
        "D63 Advance UI: full checkbox beside Advance, default off");
    main.commands.manager.getKeyMappings()->addKeyPress(command::articulationSkipFirst1, juce::KeyPress(juce::KeyPress::F10Key));
    main.commands.onMappingsChanged(); view = find();
    skip = titled<juce::ToggleButton>(*view, "Row 1 skip first note");
    require(skip->getTooltip().contains(main.commands.shortcut(command::articulationSkipFirst1)),
        "D63 Advance UI: remapping updates the live checkbox shortcut hint");
    skip->onClick(); main.refresh(); view = find();
    require(session.rackNodeValue(rack, id, "skipFirst1") == 1
        && main.commands.enabled(command::articulationSkipFirst1)
        && !main.commands.enabled(command::articulationSkipFirst1 + 2), "D63 Advance UI: checkbox uses contextual registry action");
    require(main.commands.invoke(command::articulationSkipFirst1) && session.rackNodeValue(rack, id, "skipFirst1") == 0
        && session.undo() && session.rackNodeValue(rack, id, "skipFirst1") == 1, "D63 Advance UI: command and undo");
    main.refresh(); view = find();
    juce::String firstRow, secondRow;
    for (const auto& node : model.nodes) if (node.id == id) { firstRow = node.outputs[0].via; secondRow = node.outputs[1].via; }
    const auto blue = style::colours::tracks[2], ochre = style::colours::tracks[1];
    require(session.articulationColour(rack, id, firstRow) == session.trackColour(track), "D63 colour: legacy rows inherit track colour");
    auto* swatch = titled<juce::TextButton>(*view, "Row 1 colour");
    auto* name = titled<juce::Label>(*view, "Row 1 name");
    require(swatch && name && swatch->getWidth() == 24 && name->getX() == swatch->getRight() + 4
        && view->getLocalBounds().contains(swatch->getBounds()), "D63 colour: swatch fits before name without squeezing fields");
    main.commands.manager.getKeyMappings()->addKeyPress(command::articulationColour1, juce::KeyPress(juce::KeyPress::F9Key));
    main.commands.onMappingsChanged(); view = find();
    require(titled<juce::TextButton>(*view, "Row 1 colour")->getTooltip().contains(main.commands.shortcut(command::articulationColour1)),
        "D63 colour: swatch reflects live key binding");
    const auto chooser = main.rackEditor.onChooseColour;
    std::function<void(juce::Colour)> applyColour;
    main.rackEditor.onChooseColour = [&](const juce::String&, juce::Colour initial, std::function<void(juce::Colour)> apply)
    { require(initial == session.trackColour(track), "D63 colour: chooser starts with effective row colour"); applyColour = std::move(apply); };
    const auto beforeColour = RackChecks::liveEdit().state.createCopy();
    titled<juce::TextButton>(*view, "Row 1 colour")->onClick();
    require(applyColour && main.commands.enabled(command::articulationColour1) && !main.commands.enabled(command::articulationColour1 + 2),
        "D63 colour: click invokes contextual row command");
    applyColour = {};
    require(beforeColour.isEquivalentTo(RackChecks::liveEdit().state), "D63 colour: cancelled chooser does not mutate model");
    require(main.commands.invoke(command::articulationColour1), "D63 colour: keyboard choose action");
    auto commitColour = std::exchange(applyColour, {}); commitColour(blue);
    require(session.articulationColour(rack, id, firstRow) == blue && session.setArticulationColour(rack, id, firstRow, blue).wasOk() && session.undo()
        && session.articulationColour(rack, id, firstRow) == session.trackColour(track) && session.redo()
        && session.articulationColour(rack, id, firstRow) == blue, "D63 colour: commit is one undo step");
    require(main.commands.invoke(command::articulationColour1 + 1) && applyColour, "D63 colour: second row chooser");
    require(session.removeArticulationRow(rack, id, 0).wasOk(), "D63 colour: remove earlier row while choosing");
    commitColour = std::exchange(applyColour, {}); commitColour(ochre);
    require(session.articulationColour(rack, id, secondRow) == ochre && session.undo() && session.undo()
        && session.articulationColour(rack, id, firstRow) == blue,
        "D63 colour: delayed chooser follows stable row, not its shifted number; removal and colour undo separately");
    require(session.setArticulationColour(rack, id, secondRow, ochre).wasOk(), "D63 colour: independent row colour");
    main.rackEditor.onChooseColour = chooser;
    require(main.commands.invoke(command::articulationResetColour1) && session.articulationColour(rack, id, firstRow) == session.trackColour(track)
        && session.undo() && session.articulationColour(rack, id, firstRow) == blue, "D63 colour: reset command is undoable");
    const auto colourState = RackChecks::liveEdit().state.createCopy();
    require(session.setArticulationColour(rack, id, "missing-row", blue).failed()
        && session.setArticulationColour(rack, id, firstRow, blue.withAlpha(0.5f)).failed()
        && colourState.isEquivalentTo(RackChecks::liveEdit().state), "D63 colour: stale targets never redirect");
    require(session.setRackNodeText(rack, id, "name1", "Legato").wasOk()
        && session.setRackNodeText(rack, id, "name2", "Staccato").wasOk()
        && session.articulationColour(rack, id, firstRow) == blue, "D63 colour: rename retains row colour");
    main.refresh(); view = find();
    require(titled<juce::TextButton>(*view, "Row 1 colour")->findColour(juce::TextButton::buttonColourId) == blue
        && titled<juce::TextButton>(*view, "Row 2 colour")->findColour(juce::TextButton::buttonColourId) == ochre,
        "D63 colour: swatches refresh from row model");
    const int original = view->getWidth();
    const juce::String compound = "F0,CC1:23,CC11:10,PR0:0:1,CH2,V50";
    titled<juce::Label>(*view, "Row 1 keyswitch out")->setText(compound, juce::sendNotificationSync);
    main.refresh(); view = find();
    auto* field = titled<juce::Label>(*view, "Row 1 keyswitch out");
    require(field->getText() == compound && view->getWidth() > original
        && field->getWidth() >= juce::TextLayout::getStringWidth(field->getFont(), compound) + 8
        && field->getTooltip().contains("programs 1-128") && field->getDescription() == field->getTooltip(),
        "D63 Sends UI: full compound value, grown node, accessible grammar");
    field->setText("F0,V128", juce::sendNotificationSync);
    main.refresh(); view = find();
    require(titled<juce::Label>(*view, "Row 1 keyswitch out")->getText() == compound
        && main.status.getText().contains("V1-V127"), "D63 Sends UI: rejected input restores text with visible error");
    if (images != juce::File())
    {
        require(images.createDirectory().wasOk(), "D63 Sends UI: image directory");
        juce::PNGImageFormat format;
        juce::FileOutputStream stream(images.getChildFile("D63-compound-sends.png"));
        stream.setPosition(0); stream.truncate();
        require(stream.openedOk() && format.writeImageToStream(view->createComponentSnapshot(view->getLocalBounds()), stream), "D63 Sends UI: real component snapshot");
    }
    juce::StringArray maximum;
    for (int i = 0; i < 16; ++i) maximum.add("PR127:127:128");
    require(session.setRackNodeText(rack, id, "out1", maximum.joinIntoString(",")).wasOk(), "D63 Sends UI: dense maximum");
    main.refresh(); view = find(); field = titled<juce::Label>(*view, "Row 1 keyswitch out");
    require(view->getLocalBounds().contains(field->getBounds())
        && field->getWidth() >= juce::TextLayout::getStringWidth(field->getFont(), field->getText()) + 8,
        "D63 Sends UI: bounded maximum remains complete inside its node");
    const auto preset = session.rackPreset(rack);
    require(session.addTrack().wasOk(), "D63 colour: preset destination track");
    juce::String copiedRack;
    require(session.loadRackPreset(session.selectedTrackIdentity(), preset, {}, false, &copiedRack).wasOk(), "D63 colour: duplicate rack through preset");
    const auto copied = *session.rack(copiedRack);
    for (const auto& node : copied.nodes) if (node.type == rackNode::articulationType)
        require(node.outputs[0].via != firstRow && session.articulationColour(copiedRack, node.id, node.outputs[0].via) == blue
            && session.articulationColour(copiedRack, node.id, node.outputs[1].via) == ochre, "D63 colour: remapped preset preserves independent row colours");
    const auto colourFile = directory.getChildFile("ArticulationColours.composer");
    require(session.save(colourFile).wasOk() && session.open(colourFile).wasOk()
        && session.articulationColour(rack, id, firstRow) == blue && session.articulationColour(rack, id, secondRow) == ochre,
        "D63 colour: save/reopen preserves colours");
}

static void runPerformance(const juce::File& directory)
{
    MainComponent main(directory.getChildFile("PerformanceRacksUI"));
    main.setSize(1400, 900);
    auto& session = main.session;
    require(session.selectTrack(0), "D59.3b UI: select the first track");
    main.refresh();
    const auto track = session.selectedTrackIdentity();
    require(main.commands.invoke(command::newInstrumentRack), "D59.3b UI: an instrument rack");
    const auto rack = session.instrumentRack(track);
    for (const auto* type : { rackNode::articulationType, rackNode::rangeGuardType, rackNode::ccRemapType, rackNode::arpeggiatorType })
        require(session.addRackNode(rack, type, { 0.2f, 0.2f }).wasOk(), "D59.3b UI: the new MIDI nodes");
    main.refresh();
    const auto find = [&](const juce::String& name) -> juce::Component*
    {
        for (auto* view : main.rackEditor.nodeViews(0)) if (view->getTitle() == name) return view;
        return nullptr;
    };
    const auto idOf = [&](const juce::String& type)
    {
        const auto current = *session.rack(rack);
        for (const auto& n : current.nodes) if (n.type == type) return n.id;
        return juce::String();
    };
    auto* art = find("Articulation Split");
    require(art != nullptr && titled<juce::Label>(*art, "Row 1 trigger")->getText() == "C0" && titled<juce::Label>(*art, "Row 2 name")->getText() == "Staccato"
        && titled<juce::Label>(*art, "Advance 1")->getText() == "0 ms" && titled<juce::TextButton>(*art, "Active articulation") != nullptr,
        "D59.3b UI: one row per articulation: trigger, name, advance; Active under them");
    titled<juce::Label>(*art, "Row 2 trigger")->setText("CC32 3", juce::sendNotificationSync);
    const auto artID = idOf(rackNode::articulationType);
    require(session.rackNodeText(rack, artID, "trigger2") == "CC32" + juce::String::fromUTF8(" · ") + "3", "D59.3b UI: a typed trigger");
    titled<juce::Label>(*art, "Row 2 trigger")->setText("C0", juce::sendNotificationSync);
    require(session.rackNodeText(rack, artID, "trigger2").startsWith("CC32") && titled<juce::Label>(*art, "Row 2 trigger")->getText().startsWith("CC32"),
        "D59.3b UI: a refused trigger keeps the old one in the field");
    require(titled<juce::Label>(*art, "Row 2 keyswitch out")->getText().startsWith("CC32"), "D59.3b UI: Out follows the trigger");
    titled<juce::Label>(*art, "Row 2 keyswitch out")->setText("F0", juce::sendNotificationSync);
    require(session.rackNodeText(rack, artID, "out2") == "F0" && session.rackNodeText(rack, artID, "trigger2").startsWith("CC32"),
        "D59.3b UI: a typed keyswitch out, the trigger unchanged");
    titled<juce::Label>(*art, "Advance 1")->setText("250", juce::sendNotificationSync);
    require(session.rackNodeValue(rack, artID, "advance1") == 250, "D59.3b UI: a typed advance");
    require(titled<juce::Button>(*art, "Articulation Libraries settings") != nullptr, "D128 UI: the node opens the Articulation Libraries settings");
    titled<juce::Button>(*art, "More rows")->onClick();
    main.refresh();
    art = find("Articulation Split");
    require(titled<juce::Label>(*art, "Row 3 name") != nullptr && session.rack(rack)->nodes.size() == 6, "D59.3b UI: + Row adds a row and its pin");
    require(titled<juce::TextButton>(*art, "Active articulation")->getButtonText().startsWith("Active: "), "D59.3b UI: Active names the articulation");
    titled<juce::Button>(*art, "Remove row 1")->onClick();
    main.refresh();
    art = find("Articulation Split");
    require(titled<juce::Label>(*art, "Row 3 name") == nullptr && titled<juce::Label>(*art, "Row 1 name")->getText() == "Staccato",
        "D59.3b UI: a row's × removes that row, the next moves up");

    auto* guard = find("Range Guard");
    titled<juce::TextButton>(*guard, "Instrument");
    require(guard != nullptr && titled<juce::Component>(*guard, "Range Guard range") != nullptr && titled<juce::Label>(*guard, "Low") != nullptr,
        "D59.3b UI: Range Guard shows its range, preset and limits");
    titled<juce::Label>(*guard, "Low")->setText("A2", juce::sendNotificationSync);
    require(session.rackNodeValue(rack, idOf(rackNode::rangeGuardType), "low") == 57, "D59.3b UI: a typed limit");

    auto* remap = find("CC Remap");
    titled<juce::Button>(*remap, "Add CC row")->onClick();
    main.refresh();
    remap = find("CC Remap");
    const auto remapID = idOf(rackNode::ccRemapType);
    require(titled<juce::Label>(*remap, "Row 1 source") != nullptr && session.rackNodeText(rack, remapID, "map") == "1>1", "D59.3b UI: + Row adds a CC row");
    titled<juce::Label>(*remap, "Row 1 target")->setText("CC11", juce::sendNotificationSync);
    main.refresh();
    require(session.rackNodeText(rack, remapID, "map") == "1>11", "D59.3b UI: a typed target");
    remap = find("CC Remap");
    titled<juce::Button>(*remap, "Remove row 1")->onClick();
    require(session.rackNodeText(rack, remapID, "map").isEmpty(), "D59.3b UI: × removes the row");
    main.refresh();

    auto* arp = find("Arpeggiator");
    auto* arpRate = arp != nullptr ? titled<juce::Slider>(*arp, "Rate") : nullptr;
    require(arp != nullptr && titled<juce::TextButton>(*arp, "Mode Notes")->getToggleState() && titled<juce::TextButton>(*arp, "Order")->getButtonText().startsWith("Order Up")
        && titled<juce::TextButton>(*arp, "Ends")->getButtonText().startsWith("Ends Repeat") && titled<juce::Component>(*arp, "Arpeggiator steps") != nullptr
        && titled<juce::Slider>(*arp, "Gate") != nullptr && arpRate != nullptr && arpRate->getTextFromValue(arpRate->getValue()) == "1/16"
        && titled<juce::TextButton>(*arp, "More octaves") != nullptr && titled<juce::TextButton>(*arp, "Retrigger")->getButtonText().startsWith("Retrig Off"),
        "D59.3b UI (board 9): Arpeggiator shows its mode segments, Order and Ends menus, the Rate knob, octaves, knobs, Retrig and its steps");
    const auto arpID = idOf(rackNode::arpeggiatorType);
    // The Rate knob steps through the note values with their triplet and dotted forms, slowest first.
    const auto stepOf = [&](const juce::String& text) { for (int i = 0; i <= arpRate->getMaximum(); ++i) if (arpRate->getTextFromValue(i) == text) return i; return -1; };
    require(stepOf("1/16") > stepOf(juce::String::fromUTF8("1/8 ·")) && stepOf("1/16 T") > stepOf("1/16") && stepOf("1/1") < stepOf("1/2"),
        "D59.3b UI (board 9): the Rate knob orders the note values by length");
    arpRate->setValue(stepOf("1/16 T"), juce::sendNotificationSync);
    titled<juce::Button>(*arp, "More octaves")->onClick();
    require(session.rackNodeValue(rack, arpID, "rate") == 4 && session.rackNodeValue(rack, arpID, "feel") == 1
        && session.rackNodeValue(rack, arpID, "octaves") == 1, "D59.3b UI: the Rate knob sets the value and its triplet feel, + an octave");
    session.undo();
    require(session.rackNodeValue(rack, arpID, "octaves") == 0 && session.rackNodeValue(rack, arpID, "feel") == 1, "D59.3b UI: + is its own undo step");
    session.undo();
    require(session.rackNodeValue(rack, arpID, "feel") == 0 && session.rackNodeValue(rack, arpID, "rate") == 4, "D59.3b UI: one Rate knob move is one undo step");
    main.refresh();
    arp = find("Arpeggiator");
    session.setRackNodeValue(rack, arpID, "mode", rackNode::ArpeggiatorNode::chord);
    main.refresh();
    arp = find("Arpeggiator");
    require(!titled<juce::TextButton>(*arp, "Order")->isEnabled() && titled<juce::Slider>(*arp, "Strum")->isEnabled(),
        "D59.3b UI: Order dims outside Notes mode, Strum lights in the chord modes");
    titled<juce::Button>(*arp, "More steps")->onClick();
    require(session.rackNodeValue(rack, idOf(rackNode::arpeggiatorType), "steps") == 9, "D59.3b UI: + adds a step");
    for (auto* view : main.rackEditor.nodeViews(0))
        for (auto* child : view->getChildren())
            if (child->isVisible() && !child->getBounds().isEmpty())
                require(view->getLocalBounds().contains(child->getBounds()), "D59.3b UI: every control sits inside its node");
}
};
}
