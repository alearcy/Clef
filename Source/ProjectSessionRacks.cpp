#include "ProjectSession.h"
#include "ProjectSessionRackHelpers.h"
#include "RandomColours.h"
#include "ArticulationValidation.h"
#include "RackModulatorNodes.h"
#include "BuiltinFx.h"
#include "LinkedTracks.h"
#include "OutputLayout.h"

// D59.1: the rack graph. Tracktion owns the model (RackType plugins, positions and channel
// connections) and its undo history; this file only translates between Tracktion's channel pins
// and the editor's pins (MIDI, or an audio pair) and validates every edit before mutating.
namespace te = tracktion;

namespace composer
{
namespace
{
juce::Result validateArticulationTargetChange(te::Edit& edit, const juce::String& node,
                                            const std::function<void(directions::Target&)>& change)
{
    auto targets = directions::targets(edit);
    for (auto& target : targets) if (target.node == node) change(target);
    std::vector<directions::Span> spans;
    return directions::compile(directions::parts(edit), targets, edit.tempoSequence, spans);
}
}
juce::Result validateArticulationBase(te::Edit& edit, te::AutomatableParameter& parameter, float value)
{
    auto* split = dynamic_cast<rackNode::ArticulationSplitNode*>(&parameter.automatableEditElement);
    if (split == nullptr || parameter.paramID != "articulation") return juce::Result::ok();
    return validateArticulationTargetChange(edit, split->itemID.toString(), [value](directions::Target& target)
    {
        if (!target.rows.empty()) target.initialRow = target.rows[static_cast<size_t>(juce::jlimit(0, static_cast<int>(target.rows.size()) - 1, juce::roundToInt(value)))];
    });
}
std::vector<te::Plugin*> serialInserts(te::AudioTrack&);
te::RackInstance* instrumentRackOf(te::AudioTrack&);
bool addToInstrumentRack(te::RackType&, te::Plugin&, juce::Point<float> at = { -1.0f, -1.0f });

te::RackType::Ptr findRack(te::Edit& edit, const juce::String& id)
{
    return id.isEmpty() ? nullptr : edit.getRackList().getRackTypeForID(te::EditItemID::fromString(id));
}
te::Plugin* findNode(te::RackType& rack, const juce::String& id)
{
    for (auto* plugin : rack.getPlugins())
        if (plugin->itemID.toString() == id) return plugin;
    return nullptr;
}
void deleteNode(te::RackType& rack, te::Plugin& node)
{
    std::vector<std::tuple<te::EditItemID, int, te::EditItemID, int>> cables;
    for (const auto* c : rack.getConnections())
        if (c->sourceID.get() == node.itemID || c->destID.get() == node.itemID)
            cables.emplace_back(c->sourceID.get(), c->sourcePin.get(), c->destID.get(), c->destPin.get());
    for (const auto& [source, sourcePin, dest, destPin] : cables) rack.removeConnection(source, sourcePin, dest, destPin);
    node.deleteFromParent();
}
namespace
{

// D150: a rack with output channels has further instances on their tracks; its own is the one named here.
te::RackInstance* findInstance(te::Edit& edit, te::RackType& rack)
{
    for (auto* plugin : te::getAllPlugins(edit, false))
        // By ID: an instance reused by Tracktion's plugin cache after an undo and redo keeps the
        // previous RackType object, which shares the restored state tree but is not the listed one.
        if (auto* instance = dynamic_cast<te::RackInstance*>(plugin))
            if (te::EditItemID::fromProperty(instance->state, te::IDs::rackType) == rack.itemID && !instance->state[outputChannel::instanceID]) return instance;
    return nullptr;
}

}
// D59.3a: a rack in the Plugin slot, where MIDI nodes and instruments belong.
bool isInstrumentRack(te::Edit& edit, te::RackType& rack)
{
    auto* instance = findInstance(edit, rack);
    return instance != nullptr && static_cast<bool>(instance->state["composerInstrument"]);
}
namespace
{

bool isOutlet(const te::Plugin& plugin) { return plugin.state[te::IDs::type].toString() == rackNode::outletType; }
}
rackNode::MorphNode* morphOf(te::RackType& rack)
{
    for (auto* plugin : rack.getPlugins())
        if (auto* morph = dynamic_cast<rackNode::MorphNode*>(plugin)) return morph;
    return nullptr;
}
// Never drawn as nodes: a split's outlets and the D59.4 snapshot holder.
bool isHidden(const te::Plugin& plugin) { return isOutlet(plugin) || plugin.state[te::IDs::type].toString() == rackNode::morphType; }
namespace
{

// D59.4: every assignment child on the rack's nodes and macros (mod cables live on their targets).
template <typename Visit>
void forEachModulatableState(te::RackType& rack, Visit&& visit)
{
    std::vector<juce::ValueTree> lists;
    for (auto* plugin : rack.getPlugins()) lists.push_back(plugin->state.getChildWithName(te::IDs::MODIFIERASSIGNMENTS));
    if (auto* macros = rack.getMacroParameterList()) lists.push_back(macros->state.getChildWithName(te::IDs::MODIFIERASSIGNMENTS));
    for (auto& list : lists)
        for (auto child : list) visit(child);
}

// A split's hidden outlets, one per zone, in zone order.
std::vector<te::Plugin*> outletsOf(te::RackType& rack, const te::Plugin& parent)
{
    std::vector<te::Plugin*> outlets;
    for (auto* plugin : rack.getPlugins())
        if (isOutlet(*plugin) && plugin->state[rackNode::outletOfID].toString() == parent.itemID.toString()) outlets.push_back(plugin);
    std::sort(outlets.begin(), outlets.end(), [](auto* a, auto* b)
    { return static_cast<int>(a->state[rackNode::outletIndexID]) < static_cast<int>(b->state[rackNode::outletIndexID]); });
    return outlets;
}

const juce::Identifier articulationColourID { "composerArticulationColour" };
te::Plugin* articulationOutlet(te::RackType& rack, const juce::String& node, const juce::String& row)
{
    auto* split = dynamic_cast<rackNode::ArticulationSplitNode*>(findNode(rack, node));
    auto* outlet = findNode(rack, row);
    return split && outlet && isOutlet(*outlet) && outlet->state[rackNode::outletOfID].toString() == node
        && juce::isPositiveAndBelow(static_cast<int>(outlet->state[rackNode::outletIndexID]), split->zones()) ? outlet : nullptr;
}

// Adds one outlet for `zone` beside its parent, fed by the parent's MIDI.
bool addOutlet(te::Edit& edit, te::RackType& rack, te::Plugin& parent, int zone)
{
    auto outlet = edit.getPluginCache().createNewPlugin(te::createValueTree(te::IDs::PLUGIN, te::IDs::type, rackNode::outletType,
        rackNode::outletOfID, parent.itemID.toString(), rackNode::outletIndexID, zone));
    const int index = rack.getPlugins().indexOf(&parent);
    if (outlet == nullptr || !rack.addPlugin(outlet, index >= 0 ? rack.getPluginPosition(index) : juce::Point<float>(), false)) return false;
    if (parent.getPluginType() == rackNode::articulationType)
        outlet->state.setProperty(directions::rowTokenKey, juce::Uuid().toString(), nullptr);
    return rack.addConnection(parent.itemID, 0, outlet->itemID, 0);
}

// Channel names come in L/R pairs for native nodes ("Mid L", "Mid R"); external plugins name
// channels freely, so their pins are numbered.
juce::String pinName(const juce::StringArray& names, int index, bool native, const juce::String& fallback, int pinNumber)
{
    if (native && index < names.size())
        return names[index].upToLastOccurrenceOf(" ", false, false);
    return pinNumber == 0 ? fallback : fallback + " " + juce::String(pinNumber + 1);
}

std::vector<ProjectSession::RackPin> audioPins(const juce::StringArray& names, bool native, const juce::String& fallback)
{
    std::vector<ProjectSession::RackPin> pins;
    for (int channel = 0, pin = 0; channel < names.size(); channel += 2, ++pin)
        pins.push_back({ pinName(names, channel, native, fallback, pin), false, channel + 1, std::min(2, names.size() - channel) });
    return pins;
}

// A hosted plugin names its pins after its buses ("Input", "Sidechain"), as its own editor does.
std::vector<ProjectSession::RackPin> busPins(juce::AudioPluginInstance& instance, bool input, int channels)
{
    std::vector<ProjectSession::RackPin> pins;
    int channel = 0;
    for (int b = 0; b < instance.getBusCount(input); ++b)
    {
        auto* bus = instance.getBus(input, b);
        if (bus == nullptr || !bus->isEnabled()) continue;
        const int count = bus->getNumberOfChannels();
        for (int c = 0; c < count; c += 2)
            pins.push_back({ bus->getName() + (count > 2 ? " " + juce::String(c / 2 + 1) : juce::String()), false,
                             channel + c + 1, std::min(2, count - c) });
        channel += count;
    }
    if (channel != channels) return {}; // Tracktion exposes another layout: fall back to numbered pins.
    return pins;
}

std::vector<ProjectSession::RackPin> pinsOf(te::Plugin& plugin, bool input)
{
    auto* external = dynamic_cast<te::ExternalPlugin*>(&plugin);
    auto* instance = external != nullptr ? external->getAudioPluginInstance() : nullptr;
    juce::StringArray ins, outs;
    plugin.getChannelNames(&ins, &outs);
    const auto& names = input ? ins : outs;
    auto pins = instance != nullptr ? busPins(*instance, input, names.size()) : std::vector<ProjectSession::RackPin> {};
    return pins.empty() ? audioPins(names, rackNode::isNativeType(plugin.getPluginType()), input ? "In" : "Out") : pins;
}

ProjectSession::RackNode describe(te::RackType& rack, int index)
{
    auto* plugin = rack.getPlugins()[index];
    ProjectSession::RackNode node;
    node.id = plugin->itemID.toString();
    node.name = plugin->getName();
    node.type = plugin->getPluginType();
    node.position = rack.getPluginPosition(index);
    node.bypassed = !plugin->isEnabled();
    auto* external = dynamic_cast<te::ExternalPlugin*>(plugin);
    const bool builtin = builtinFx::isType(node.type); // D139-D141: drawn and opened like a hosted plugin
    node.plugin = external != nullptr || builtin;
    node.missing = external != nullptr && external->isMissing();
    node.quarantined = external != nullptr && external->isDisabled();
    if (external != nullptr) node.pluginIdentifier = external->getIdentifierString();
    else if (builtin) node.pluginIdentifier = node.type;
    juce::StringArray ins, outs;
    plugin->getChannelNames(&ins, &outs);
    node.format = external != nullptr ? external->desc.pluginFormatName : builtin ? juce::String(builtinFx::formatName) : juce::String();
    node.exposed = juce::StringArray::fromTokens(plugin->state["composerExposed"].toString(), "\n", {});
    node.modulator = rackNode::isModulatorType(node.type);
    node.folded = static_cast<bool>(plugin->state["composerFolded"]);
    if (auto* remap = dynamic_cast<rackNode::CcRemapNode*>(plugin)) node.listRows = static_cast<int>(remap->rows().size());
    if (auto* split = dynamic_cast<rackNode::ArticulationSplitNode*>(plugin))
        for (int r = 0; r < split->zones(); ++r) node.articulationSends.add(split->text("out" + juce::String(r + 1)).value_or(juce::String()));
    auto* instance = external != nullptr ? external->getAudioPluginInstance() : nullptr;
    if (node.type == rackNode::midiMergeType)
    {
        // One more input than the cables arriving, from two: every MIDI cable lands on Tracktion's pin 0.
        int arriving = 0;
        for (const auto* connection : rack.getConnections())
            if (connection->destID.get() == plugin->itemID && connection->destPin.get() == 0) ++arriving;
        for (int i = 0; i < std::max(2, arriving + 1); ++i) node.inputs.push_back({ "In " + juce::String(i + 1), true, 0, 1 });
    }
    else if (plugin->takesMidiInput()) node.inputs.push_back({ "MIDI", true, 0, 1 });
    if (auto* split = dynamic_cast<rackNode::SplitNode*>(plugin))
    {
        int zone = 0;
        for (auto* outlet : outletsOf(rack, *plugin)) node.outputs.push_back({ split->zoneName(zone++), true, 0, 1, outlet->itemID.toString() });
    }
    else if (node.type == rackNode::linkType) {} // D151: its sound is on the instrument's own track
    else if (rackNode::isMidiType(node.type) || node.type == rackNode::emptyType || (instance != nullptr && instance->producesMidi()))
        node.outputs.push_back({ "MIDI", true, 0, 1 });
    // D59.5: a missing plugin reports no channels; it keeps a stereo pin each way (MIDI in for an
    // instrument), so its cables stay drawn and keep their place for a Replace.
    if ((node.missing || node.quarantined) && ins.isEmpty() && outs.isEmpty())
    {
        if (external->desc.isInstrument && node.inputs.empty()) node.inputs.push_back({ "MIDI", true, 0, 1 });
        node.inputs.push_back({ "In", false, 1, 2 });
        node.outputs.push_back({ "Out", false, 1, 2 });
    }
    node.caption = plugin->state[rackNode::captionID].toString();
    for (auto& pin : pinsOf(*plugin, true)) { pin.sidechain = node.modulator && pin.name == "Sidechain"; node.inputs.push_back(pin); }
    const auto connections = rack.getConnections();
    const auto cabled = [&](const ProjectSession::RackPin& pin)
    {
        return std::any_of(connections.begin(), connections.end(), [&](const auto* c)
            { return c->sourceID.get() == plugin->itemID && juce::isPositiveAndBelow(c->sourcePin.get() - pin.first, pin.count); });
    };
    // D150: an output the instrument does not use has no pin, unless a cable leaves it.
    for (auto& pin : pinsOf(*plugin, false))
        if (!outputLayout::unassigned(pin.name) || cabled(pin)) node.outputs.push_back(pin);
    return node;
}

ProjectSession::RackNode rackEnd(te::RackType& rack, bool input)
{
    ProjectSession::RackNode node;
    node.id = input ? ProjectSession::rackInput : ProjectSession::rackOutput;
    node.name = input ? "In" : "Out";
    node.type = node.id;
    node.position = { input ? 0.0f : 1.0f, 0.5f };
    auto& pins = input ? node.outputs : node.inputs;
    pins.push_back({ "MIDI", true, 0, 1 });
    pins.push_back({ "Audio", false, 1, 2 });
    // D59.4: Rack In's sidechain, Tracktion's rack inputs 3 and 4, fed by the instance's sidechain.
    if (input) pins.push_back({ "SC", false, 3, 2, {}, true });
    // D150: Rack Out has one more input per output channel, named after it, in channel order.
    else
        for (auto* track : te::getAudioTracks(rack.edit))
            if (outputChannel::is(track->state))
                for (auto* plugin : track->pluginList)
                    if (auto* instance = dynamic_cast<te::RackInstance*>(plugin); instance != nullptr && instance->state[outputChannel::instanceID]
                        && te::EditItemID::fromProperty(instance->state, te::IDs::rackType) == rack.itemID)
                    {
                        if (auto* owner = outputChannel::instrumentOf(*track)) pins[1].name = "Audio (" + owner->getName() + ")";
                        pins.push_back({ track->getName(), false, instance->getOutputMapping(0), 2 });
                    }
    return node;
}

std::vector<ProjectSession::RackNode> nodesOf(te::RackType& rack)
{
    std::vector<ProjectSession::RackNode> nodes { rackEnd(rack, true) };
    for (int i = 0; i < rack.getPlugins().size(); ++i)
        if (!isHidden(*rack.getPlugins()[i])) nodes.push_back(describe(rack, i));
    nodes.push_back(rackEnd(rack, false));
    return nodes;
}

const ProjectSession::RackNode* nodeIn(const std::vector<ProjectSession::RackNode>& nodes, const juce::String& id)
{
    for (auto& node : nodes) if (node.id == id) return &node;
    return nullptr;
}

int pinContaining(const std::vector<ProjectSession::RackPin>& pins, int channelPin)
{
    for (size_t i = 0; i < pins.size(); ++i)
        if (channelPin >= pins[i].first && channelPin < pins[i].first + pins[i].count) return static_cast<int>(i);
    return -1;
}

te::EditItemID itemOf(const juce::String& id)
{
    return id == ProjectSession::rackInput || id == ProjectSession::rackOutput ? te::EditItemID() : te::EditItemID::fromString(id);
}

// The Tracktion item a cable leaves from: the node itself, or the outlet behind a split's zone pin.
te::EditItemID sourceItemOf(const ProjectSession::RackCable& cable, const ProjectSession::RackPin& from)
{
    return from.via.isNotEmpty() ? te::EditItemID::fromString(from.via) : itemOf(cable.source);
}

// The Tracktion channel connections one editor cable stands for. A mono pin feeds both channels
// of a stereo pin; a stereo pin into a mono one sums into it.
std::vector<std::pair<int, int>> channelPairs(const ProjectSession::RackPin& from, const ProjectSession::RackPin& to)
{
    std::vector<std::pair<int, int>> pairs;
    if (from.midi) { pairs.push_back({ 0, 0 }); return pairs; }
    for (int i = 0; i < std::max(from.count, to.count); ++i)
        pairs.push_back({ from.first + std::min(i, from.count - 1), to.first + std::min(i, to.count - 1) });
    return pairs;
}

struct ResolvedCable { const ProjectSession::RackPin* from = nullptr; const ProjectSession::RackPin* to = nullptr; };

ResolvedCable resolve(const std::vector<ProjectSession::RackNode>& nodes, const ProjectSession::RackCable& cable)
{
    const auto* source = nodeIn(nodes, cable.source);
    const auto* dest = nodeIn(nodes, cable.dest);
    if (source == nullptr || dest == nullptr) return {};
    if (!juce::isPositiveAndBelow(cable.sourcePin, static_cast<int>(source->outputs.size()))
        || !juce::isPositiveAndBelow(cable.destPin, static_cast<int>(dest->inputs.size()))) return {};
    return { &source->outputs[static_cast<size_t>(cable.sourcePin)], &dest->inputs[static_cast<size_t>(cable.destPin)] };
}

std::vector<ProjectSession::RackCable> cablesOf(te::RackType& rack, const std::vector<ProjectSession::RackNode>& nodes)
{
    std::vector<ProjectSession::RackCable> cables;
    // A split's zone pins stand for its outlets; a merge's cables take its input pins in turn.
    std::map<juce::String, std::pair<juce::String, int>> zones;
    for (auto& node : nodes)
        for (size_t i = 0; i < node.outputs.size(); ++i)
            if (node.outputs[i].via.isNotEmpty()) zones[node.outputs[i].via] = { node.id, static_cast<int>(i) };
    std::map<juce::String, int> merged;
    for (const auto* connection : rack.getConnections())
    {
        const auto sourceID = connection->sourceID.get(), destID = connection->destID.get();
        auto source = sourceID.isValid() ? sourceID.toString() : ProjectSession::rackInput;
        const auto dest = destID.isValid() ? destID.toString() : ProjectSession::rackOutput;
        int zonePin = -1;
        if (const auto zone = zones.find(source); zone != zones.end()) { zonePin = zone->second.second; source = zone->second.first; }
        const auto* from = nodeIn(nodes, source);
        const auto* to = nodeIn(nodes, dest);
        if (from == nullptr || to == nullptr) continue;
        const int sourcePin = zonePin >= 0 ? zonePin : pinContaining(from->outputs, connection->sourcePin.get());
        int destPin = pinContaining(to->inputs, connection->destPin.get());
        if (to->type == rackNode::midiMergeType && connection->destPin.get() == 0) destPin = merged[dest]++;
        if (sourcePin < 0 || destPin < 0) continue;
        ProjectSession::RackCable cable { source, sourcePin, dest, destPin, connection->sourcePin.get() == 0 };
        if (std::find(cables.begin(), cables.end(), cable) == cables.end()) cables.push_back(cable);
    }
    return cables;
}
}

std::vector<ProjectSession::RackPin> outputPins(te::Plugin& plugin) { return pinsOf(plugin, false); }

// D59.4: racks made before D59.4 have no sidechain inputs (Tracktion pins 3 and 4); added when first used.
void ensureSidechainInputs(te::RackType& rack, bool needed)
{
    if (!needed) return;
    for (int i = rack.getInputNames().size(); i < 5; ++i) rack.addInput(-1, i == 3 ? "sidechain (left)" : "sidechain (right)");
}

// A new rack: no cables (the user wires In and Out), with its macros.
// The whole tree is built first and added in one undoable step. Built piece by piece, Tracktion's
// constructors added children outside the history (the rack's window state and pins) or from
// inside another undo action (each macro's MODIFIERASSIGNMENTS list), so undo broke the tree and
// redo lost the macros. Every child they would create is here already, so they add nothing.
// D59.5: the same tree feeds the templates, which take their IDs from `nextID` and are remapped on load.
juce::ValueTree newRackTree(const juce::String& name, int macros, const std::function<te::EditItemID()>& nextID)
{
    juce::ValueTree rack(te::IDs::RACK);
    nextID().writeID(rack, nullptr);
    rack.setProperty(te::IDs::name, name, nullptr);
    rack.appendChild(juce::ValueTree(te::IDs::WINDOWSTATE), nullptr);
    for (const auto* pin : { "midi input", "input 1 (left)", "input 2 (right)", "sidechain (left)", "sidechain (right)" })
        rack.appendChild(te::createValueTree(te::IDs::INPUT, te::IDs::name, pin), nullptr);
    for (const auto* pin : { "midi output", "output 1 (left)", "output 2 (right)" })
        rack.appendChild(te::createValueTree(te::IDs::OUTPUT, te::IDs::name, pin), nullptr);
    rack.appendChild(juce::ValueTree(te::IDs::MODIFIERS), nullptr);
    juce::ValueTree list(te::IDs::MACROPARAMETERS);
    nextID().writeID(list, nullptr);
    list.appendChild(juce::ValueTree(te::IDs::MODIFIERASSIGNMENTS), nullptr);
    for (int i = 0; i < macros; ++i)
    {
        juce::ValueTree macro(te::IDs::MACROPARAMETER);
        nextID().writeID(macro, nullptr);
        macro.setProperty(te::IDs::name, "Macro " + juce::String(i + 1), nullptr);
        macro.setProperty(te::IDs::value, 0.0f, nullptr);
        list.appendChild(macro, nullptr);
    }
    rack.appendChild(list, nullptr);
    return rack;
}

te::RackType::Ptr createRackType(te::Edit& edit, const juce::String& name, int macros)
{
    return edit.getRackList().addRackTypeFrom(newRackTree(name, macros, [&edit] { return edit.createNewItemID(); }));
}

// D59.3a: an instrument joins a rack cabled MIDI In -> it and its main output -> Rack Out, summed with
// the other instruments there; a multi-out instrument's other outputs stay free.
bool addToInstrumentRack(te::RackType& rack, te::Plugin& plugin, juce::Point<float> at)
{
    // Without a place given, instruments stack down the middle of the graph.
    int instruments = 0;
    for (auto* other : rack.getPlugins()) if (other->isSynth()) ++instruments;
    if (at.x < 0) at = { 0.5f, juce::jlimit(0.0f, 1.0f, 0.2f + 0.2f * static_cast<float>(instruments % 4)) };
    if (!rack.addPlugin(&plugin, at, false)) return false;
    // The instrument takes over from an In -> Out passthrough (drawn by hand, or saved by older projects).
    std::vector<std::pair<int, int>> passthrough;
    for (const auto* connection : rack.getConnections())
        if (!connection->sourceID.get().isValid() && !connection->destID.get().isValid())
            passthrough.push_back({ connection->sourcePin.get(), connection->destPin.get() });
    for (const auto& [from, to] : passthrough) rack.removeConnection({}, from, {}, to);
    // D132: an Articulation Split fed by MIDI In feeds the instrument instead, so its switches reach it.
    te::EditItemID midiSource;
    for (const auto* connection : rack.getConnections())
        if (!connection->sourceID.get().isValid() && connection->sourcePin.get() == 0)
            if (auto* node = rack.getPluginForID(connection->destID.get()); node != nullptr && node->getPluginType() == rackNode::articulationType)
                midiSource = node->itemID;
    rack.addConnection(midiSource, 0, plugin.itemID, 0);
    // The main output alone: a mono one feeds both sides, never the output after it (D150).
    if (const auto pins = outputPins(plugin); !pins.empty())
        for (int side = 0; side < 2; ++side) rack.addConnection(plugin.itemID, pins.front().first + std::min(side, pins.front().count - 1), {}, side + 1);
    return true;
}

// Removes a rack and its instance. Tracktion's removeRackType finds instances by pointer and misses
// one its plugin cache reused after an undo and redo (it keeps the previous RackType object).
void removeRack(te::Edit& edit, te::RackInstance& instance)
{
    const auto type = edit.getRackList().getRackTypeForID(te::EditItemID::fromProperty(instance.state, te::IDs::rackType));
    if (type != nullptr)
        for (auto* node : type->getPlugins()) node->windowState->closeWindowExplicitly();
    instance.deleteFromParent();
    if (type != nullptr) edit.getRackList().removeRackType(type);
}

// The track's racks in chain order: the instrument rack first, then the inserts, which a linked track (D151) keeps
// unused.
std::vector<te::RackInstance*> trackRacks(te::AudioTrack& track)
{
    std::vector<te::RackInstance*> result;
    if (auto* instrument = instrumentRackOf(track)) result.push_back(instrument);
    if (linkedTrack::linkOf(track)) return result;
    for (auto* plugin : serialInserts(track))
        if (auto* instance = dynamic_cast<te::RackInstance*>(plugin)) result.push_back(instance);
    return result;
}

juce::ValueTree ProjectSession::rackPluginState(const juce::String& rackID) const
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    auto* instance = type != nullptr ? findInstance(*edit, *type) : nullptr;
    if (instance == nullptr) return {};
    // Only a rack in a channel's chain can take a sidechain.
    return findPlugin(instance->state) != nullptr ? instance->state : juce::ValueTree();
}

std::optional<ProjectSession::Rack> ProjectSession::rack(const juce::String& rackID) const
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    if (type == nullptr) return std::nullopt;
    Rack result;
    result.id = rackID;
    result.name = type->rackName.get();
    result.folded = static_cast<bool>(type->state["composerFolded"]);
    result.nodes = nodesOf(*type);
    result.cables = cablesOf(*type, result.nodes);
    // D59.4: each modulator lists what its mod cables reach, with the amount.
    for (const auto& m : modulations(rackID))
        for (auto& node : result.nodes)
            if (node.id == m.source)
                node.modTargets.add(juce::String::fromUTF8("→ ") + m.label + juce::String::fromUTF8(" · ")
                                    + (m.amount > 0 ? "+" : "") + juce::String(juce::roundToInt(m.amount * 100.0)) + " %");
    if (auto* instance = findInstance(*edit, *type))
    {
        result.bypassed = !instance->isEnabled();
        const auto rate = engine->getDeviceManager().getSampleRate();
        result.latencySamples = juce::roundToInt(instance->getLatencySeconds() * (rate > 0 ? rate : 44100.0));
        if (static_cast<bool>(instance->state["composerInstrument"]))
        {
            result.instrument = true;
            result.slot = -1;
            result.slotName = "PLUGIN";
            // D151: the channel is given at the entrance, and nothing sounds at the way out.
            if (auto* owner = instance->getOwnerTrack())
                if (const auto link = trackLink(owner->state))
                {
                    for (auto& node : result.nodes)
                    {
                        if (node.id == rackInput)
                        {
                            std::erase_if(node.outputs, [](const auto& pin) { return !pin.midi; });
                            for (auto& pin : node.outputs) pin.name << juce::String::fromUTF8(" \xc2\xb7 Ch ") << link->channel;
                        }
                        else if (node.id == rackOutput) { node.inputs.clear(); node.caption = "No sound here"; }
                        else if (node.type == rackNode::linkType)
                        {
                            node.name = link->problem.isEmpty() ? link->trackName : juce::String("No instrument");
                            node.caption = link->problem.isEmpty() ? link->instrumentName : link->problem;
                            node.unlinked = link->problem.isNotEmpty();
                        }
                    }
                    std::erase_if(result.cables, [](const auto& cable) { return cable.dest == rackOutput || (cable.source == rackInput && !cable.midi); });
                }
        }
        else if (auto* track = dynamic_cast<te::AudioTrack*>(instance->getOwnerTrack()))
        {
            const auto inserts = serialInserts(*track);
            const auto found = std::find(inserts.begin(), inserts.end(), instance);
            result.slot = static_cast<int>(found - inserts.begin());
            result.slotName = "INSERT " + juce::String(result.slot + 1);
        }
    }
    return result;
}

std::vector<ProjectSession::Rack> ProjectSession::racks(const juce::ValueTree& identity) const
{
    std::vector<Rack> result;
    auto* track = resolveTrack(identity);
    if (track == nullptr) return result;
    for (auto* instance : trackRacks(*track))
        if (auto found = rack(instance->type->itemID.toString()))
        {
            if (!instance->type->state.hasProperty("composerFolded")) found->folded = !result.empty();
            result.push_back(*found);
        }
    return result;
}

juce::Result ProjectSession::renameRack(const juce::String& rackID, const juce::String& name)
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    if (type == nullptr) return juce::Result::fail("The rack no longer exists.");
    const auto trimmed = name.trim();
    if (trimmed.isEmpty()) return juce::Result::fail("A rack needs a name.");
    if (trimmed == type->rackName.get()) return juce::Result::ok();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Rename rack");
    type->rackName = trimmed;
    history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}

// D59.5 review: a rack deleted from the FX Racks tab, an insert or the Plugin slot's; one undo step brings back
// the rack, its instance, states and cables.
juce::Result ProjectSession::deleteRack(const juce::String& rackID)
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    auto* instance = type != nullptr ? findInstance(*edit, *type) : nullptr;
    if (instance == nullptr) return juce::Result::fail("The rack no longer exists.");
    const bool instrumentRack = static_cast<bool>(instance->state["composerInstrument"]);
    if (instrumentRack) cancelInstrumentLoad();
    stop();
    edit->getUndoManager().beginNewTransaction(instrumentRack ? "Remove instrument rack" : "Delete rack");
    auto result = juce::Result::ok();
    if (instrumentRack) result = removeInstrumentRack(*instance);
    else removeRack(*edit, *instance);
    reconcileOutputs();
    pruneSidechains();
    edit->getUndoManager().beginNewTransaction();
    modified = true;
    return result;
}

bool ProjectSession::canAddArticulationSplit(const juce::String& rackID) const
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    if (type == nullptr) return false;
    bool owned = false;
    for (auto* plugin : te::getAllPlugins(*edit, false))
        if (auto* instance = dynamic_cast<te::RackInstance*>(plugin))
            if (te::EditItemID::fromProperty(instance->state, te::IDs::rackType) == type->itemID && !instance->state[outputChannel::instanceID])
            {
                auto* track = dynamic_cast<te::AudioTrack*>(instance->getOwnerTrack());
                if (track == nullptr || articulation::count(track->state, edit->state) != 0) return false;
                owned = true;
            }
    return owned;
}

juce::Result ProjectSession::addRackNode(const juce::String& rackID, const juce::String& nativeType, juce::Point<float> position)
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    if (type == nullptr) return juce::Result::fail("The rack no longer exists.");
    if (!rackNode::isNativeType(nativeType) || nativeType == rackNode::outletType || nativeType == rackNode::linkType) return juce::Result::fail("Unknown rack node.");
    if (rackNode::isMidiType(nativeType) && !isInstrumentRack(*edit, *type))
        return juce::Result::fail("MIDI nodes live in instrument racks, before the instruments.");
    if (nativeType == rackNode::articulationType && !canAddArticulationSplit(rackID))
        return juce::Result::fail(articulation::occupiedMessage);
    stop();
    auto& history = edit->getUndoManager();
    beginTransaction("Add rack node");
    auto plugin = edit->getPluginCache().createNewPlugin(te::createValueTree(te::IDs::PLUGIN, te::IDs::type, nativeType));
    if (plugin == nullptr || !type->addPlugin(plugin, position, false))
        return juce::Result::fail("The node could not be added.");
    if (auto* split = dynamic_cast<rackNode::SplitNode*>(plugin.get()))
        for (int zone = 0; zone < split->zones(); ++zone)
            if (!addOutlet(*edit, *type, *plugin, zone)) { rollBackTransaction(); return juce::Result::fail("The node could not be added."); }
    modified = true;
    return juce::Result::ok();
}

juce::Result ProjectSession::addRackPlugin(const juce::String& rackID, const juce::PluginDescription& description, juce::Point<float> position)
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    if (type == nullptr) return juce::Result::fail("The rack no longer exists.");
    if (builtinFx::isBuiltin(description))
    {
        stop();
        auto plugin = edit->getPluginCache().createNewPlugin(te::createValueTree(te::IDs::PLUGIN, te::IDs::type, builtinFx::typeOf(description)));
        if (plugin == nullptr) return juce::Result::fail("Plugin creation failed; the rack is unchanged.");
        edit->getUndoManager().beginNewTransaction("Add plugin to rack");
        if (!type->addPlugin(plugin, position, false)) return juce::Result::fail("The plugin cannot live in a rack.");
        modified = true;
        showOnLoad(*plugin);
        return juce::Result::ok();
    }
    if (description.pluginFormatName != "VST3" && description.pluginFormatName != "AudioUnit")
        return juce::Result::fail("Choose a VST3 or Audio Unit plugin.");
    const bool instrumentRack = isInstrumentRack(*edit, *type);
    if (description.isInstrument && !instrumentRack)
        return juce::Result::fail("Instruments go in an instrument rack, in the Plugin slot.");
    // A hosted instrument may finish loading later; its outputs, and so its cables, only exist then.
    // The slot's loader waits for it and adds it to the slot's rack, cabled, as choosing it there does.
    if (description.isInstrument)
        if (auto* owner = findInstance(*edit, *type) != nullptr ? dynamic_cast<te::AudioTrack*>(findInstance(*edit, *type)->getOwnerTrack()) : nullptr)
        {
            addingToRack = true;
            const auto result = loadInstrument(description, { owner->state });
            if (!pendingInstrument) addingToRack = false;
            return result;
        }
    stop();
    engine->getPluginManager().knownPluginList.addType(description);
    auto plugin = edit->getPluginCache().createNewPlugin(te::ExternalPlugin::xmlTypeName, description);
    if (plugin == nullptr) return juce::Result::fail("Plugin creation failed; the rack is unchanged.");
    auto& history = edit->getUndoManager();
    history.beginNewTransaction(description.isInstrument ? "Add instrument to rack" : "Add plugin to rack");
    plugin->initialiseFully();
    // D59.3a: an instrument arrives cabled; an effect arrives free, where the user dropped it.
    const bool placed = description.isInstrument ? addToInstrumentRack(*type, *plugin, position) : type->addPlugin(plugin, position, false);
    if (!placed) return juce::Result::fail("The plugin cannot live in a rack.");
    modified = true;
    showOnLoad(*plugin);
    return juce::Result::ok();
}

juce::Result ProjectSession::removeRackNodes(const juce::String& rackID, const juce::StringArray& ids)
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    if (type == nullptr) return juce::Result::fail("The rack no longer exists.");
    std::vector<te::Plugin::Ptr> doomed;
    for (const auto& id : ids)
        if (auto* plugin = findNode(*type, id); plugin != nullptr && !isHidden(*plugin))
        {
            doomed.push_back(plugin);
            for (auto* outlet : outletsOf(*type, *plugin)) doomed.push_back(outlet); // a split's zones go with it
        }
    if (doomed.empty()) return juce::Result::fail("Select a node to delete; the rack's In and Out stay.");
    stop();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction(doomed.size() == 1 ? "Delete rack node" : "Delete rack nodes");
    // D59.4: a modulator's mod cables go with it (they live on their targets).
    std::set<juce::String> gone;
    for (auto& plugin : doomed) gone.insert(plugin->itemID.toString());
    std::vector<juce::ValueTree> cut;
    forEachModulatableState(*type, [&](juce::ValueTree child)
    {
        if (child.hasType(composer::modulation::assignmentType) && gone.count(te::EditItemID::fromProperty(child, te::IDs::source).toString()) > 0)
            cut.push_back(child);
    });
    for (auto& child : cut) child.getParent().removeChild(child, &history);
    // Tracktion removes the node's cables with it (removeBrokenConnections).
    for (auto& plugin : doomed)
    {
        plugin->windowState->closeWindowExplicitly();
        deleteNode(*type, *plugin);
    }
    reconcileOutputs(); // D150
    modified = true;
    return juce::Result::ok();
}

juce::Result ProjectSession::duplicateRackNodes(const juce::String& rackID, const juce::StringArray& ids, juce::StringArray* created)
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    if (type == nullptr) return juce::Result::fail("The rack no longer exists.");
    std::vector<std::pair<te::Plugin*, int>> sources;
    for (const auto& id : ids)
        if (auto* plugin = findNode(*type, id); plugin != nullptr && !isHidden(*plugin))
        {
            sources.push_back({ plugin, type->getPlugins().indexOf(plugin) });
            for (auto* outlet : outletsOf(*type, *plugin)) sources.push_back({ outlet, type->getPlugins().indexOf(outlet) });
        }
    if (sources.empty()) return juce::Result::fail("Select a node to duplicate; the rack's In and Out stay single.");
    for (const auto& source : sources)
        if (linkedTrack::isNode(*source.first)) return juce::Result::fail("A track plays one instrument of another track: the node stays single.");
    for (const auto& source : sources)
        if (articulation::count(source.first->state, edit->state) > 0)
            return juce::Result::fail(articulation::occupiedMessage);
    stop();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction(sources.size() == 1 ? "Duplicate rack node" : "Duplicate rack nodes");
    std::map<te::EditItemID, te::EditItemID> copies;
    for (const auto& [plugin, index] : sources)
    {
        plugin->flushPluginStateToValueTree();
        auto state = plugin->state.createCopy();
        te::EditItemID::remapIDs(state, nullptr, *edit);
        auto copy = edit->getPluginCache().createNewPlugin(state);
        // A copy sits a little below and right of its original, so both stay visible.
        const auto at = type->getPluginPosition(index) + juce::Point<float> { 0.03f, 0.05f };
        if (copy == nullptr || !type->addPlugin(copy, { juce::jlimit(0.0f, 1.0f, at.x), juce::jlimit(0.0f, 1.0f, at.y) }, false))
            return juce::Result::fail("The node could not be duplicated.");
        copies[plugin->itemID] = copy->itemID;
        if (created && !isOutlet(*copy)) created->add(copy->itemID.toString());
    }
    // A copied split's outlets follow the copy, not the original.
    for (auto* plugin : type->getPlugins())
        if (isOutlet(*plugin))
            for (const auto& [original, copy] : copies)
                if (copy == plugin->itemID)
                    if (const auto parent = copies.find(te::EditItemID::fromString(plugin->state[rackNode::outletOfID].toString())); parent != copies.end())
                        plugin->state.setProperty(rackNode::outletOfID, parent->second.toString(), &history);
    // Cables inside the selection are copied with it; cables to the rest of the graph are not.
    std::vector<std::tuple<te::EditItemID, int, te::EditItemID, int>> inner;
    for (const auto* connection : type->getConnections())
        if (copies.count(connection->sourceID.get()) && copies.count(connection->destID.get()))
            inner.push_back({ copies[connection->sourceID.get()], connection->sourcePin.get(), copies[connection->destID.get()], connection->destPin.get() });
    for (const auto& [source, sourcePin, dest, destPin] : inner) type->addConnection(source, sourcePin, dest, destPin);
    modified = true;
    return juce::Result::ok();
}

juce::Result ProjectSession::moveRackNode(const juce::String& rackID, const juce::String& id, juce::Point<float> position)
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    if (type == nullptr) return juce::Result::fail("The rack no longer exists.");
    const int index = type->getPlugins().indexOf(findNode(*type, id));
    if (index < 0) return juce::Result::fail("The node no longer exists.");
    // D59: the graph's canvas has no edge; 0..1 is its first screenful, other values lie beyond it.
    if (!std::isfinite(position.x) || !std::isfinite(position.y)) return juce::Result::fail("The position is not a number.");
    if (type->getPluginPosition(index) == position) return juce::Result::ok();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Move rack node");
    // RackType::setPluginPosition clamps to 0..1 and getPluginPosition does not: the canvas has no edge,
    // so the node's state takes the position itself (same properties, same undo manager).
    int seen = 0;
    for (auto child : type->state)
        if (child.hasType(tracktion::IDs::PLUGININSTANCE) && seen++ == index)
        {
            child.setProperty(tracktion::IDs::x, position.x, &history);
            child.setProperty(tracktion::IDs::y, position.y, &history);
            break;
        }
    history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}

bool ProjectSession::canConnectRack(const juce::String& rackID, const RackCable& cable) const
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    if (type == nullptr || cable.source == rackOutput || cable.dest == rackInput || cable.source == cable.dest) return false;
    const auto nodes = nodesOf(*type);
    const auto [from, to] = resolve(nodes, cable);
    if (from == nullptr || to == nullptr || from->midi != to->midi) return false;
    // D59.4: Rack In's SC pin on a rack made before it: its inputs are added by the connection itself.
    if (from->sidechain && cable.source == rackInput && type->getInputNames().size() < 5) return true;
    for (const auto& [sourcePin, destPin] : channelPairs(*from, *to))
        if (!type->isConnectionLegal(sourceItemOf(cable, *from), sourcePin, itemOf(cable.dest), destPin)) return false;
    return true;
}

juce::Result ProjectSession::connectRack(const juce::String& rackID, const RackCable& cable)
{
    if (!canConnectRack(rackID, cable))
        return juce::Result::fail("Those pins cannot be joined: different kinds, or the cable would close a loop.");
    auto type = findRack(*edit, rackID);
    const auto nodes = nodesOf(*type);
    const auto [from, to] = resolve(nodes, cable);
    stop();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Connect rack cable");
    ensureSidechainInputs(*type, from->sidechain && cable.source == rackInput);
    bool added = false;
    for (const auto& [sourcePin, destPin] : channelPairs(*from, *to))
        added = type->addConnection(sourceItemOf(cable, *from), sourcePin, itemOf(cable.dest), destPin) || added;
    history.beginNewTransaction();
    if (added) modified = true;
    return juce::Result::ok();
}

juce::Result ProjectSession::disconnectRack(const juce::String& rackID, const std::vector<RackCable>& cables)
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    if (type == nullptr) return juce::Result::fail("The rack no longer exists.");
    const auto nodes = nodesOf(*type);
    std::vector<std::tuple<te::EditItemID, int, te::EditItemID, int>> doomed;
    for (const auto& cable : cables)
    {
        const auto [from, to] = resolve(nodes, cable);
        if (from == nullptr || to == nullptr) continue;
        const auto source = sourceItemOf(cable, *from), dest = itemOf(cable.dest);
        for (const auto* connection : type->getConnections())
            if (connection->sourceID.get() == source && connection->destID.get() == dest
                && pinContaining({ *from }, connection->sourcePin.get()) == 0
                && pinContaining({ *to }, connection->destPin.get()) == 0)
                doomed.push_back({ source, connection->sourcePin.get(), dest, connection->destPin.get() });
    }
    if (doomed.empty()) return juce::Result::fail("Select a cable to delete.");
    stop();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction(cables.size() == 1 ? "Delete rack cable" : "Delete rack cables");
    for (const auto& [source, sourcePin, dest, destPin] : doomed) type->removeConnection(source, sourcePin, dest, destPin);
    history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}

juce::Result ProjectSession::setRackNodesBypassed(const juce::String& rackID, const juce::StringArray& ids, bool bypassed)
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    if (type == nullptr) return juce::Result::fail("The rack no longer exists.");
    std::vector<te::Plugin*> nodes;
    juce::String driver;
    for (const auto& id : ids)
        if (auto* plugin = findNode(*type, id); plugin != nullptr && plugin->canBeDisabled() && plugin->isEnabled() == bypassed)
        {
            // A mapped power follows its macro, like a mapped parameter.
            if (const auto macro = macroMapping(rackID, id, nodePower); macro.isNotEmpty()) driver = macro;
            else nodes.push_back(plugin);
        }
    if (nodes.empty()) return driver.isEmpty() ? juce::Result::ok() : juce::Result::fail("Power mapped to " + driver + ": move the macro to switch it.");
    auto& history = edit->getUndoManager();
    history.beginNewTransaction(bypassed ? "Bypass rack node" : "Enable rack node");
    for (auto* plugin : nodes) plugin->setEnabled(!bypassed);
    history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}

juce::Result ProjectSession::setRackNodesFolded(const juce::String& rackID, const juce::StringArray& ids, bool folded)
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    if (type == nullptr) return juce::Result::fail("The rack no longer exists.");
    for (const auto& id : ids)
        if (auto* plugin = findNode(*type, id); plugin != nullptr && static_cast<bool>(plugin->state["composerFolded"]) != folded)
        {
            plugin->state.setProperty("composerFolded", folded, nullptr);
            modified = true;
        }
    return juce::Result::ok();
}

juce::Result ProjectSession::setRackFolded(const juce::String& rackID, bool folded)
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    if (type == nullptr) return juce::Result::fail("The rack no longer exists.");
    if (type->state.hasProperty("composerFolded") && static_cast<bool>(type->state["composerFolded"]) == folded) return juce::Result::ok();
    type->state.setProperty("composerFolded", folded, nullptr);
    modified = true;
    return juce::Result::ok();
}

juce::Result ProjectSession::showRackNodeEditor(const juce::String& rackID, const juce::String& id)
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    if (auto* node = type != nullptr ? findNode(*type, id) : nullptr; node != nullptr && builtinFx::isType(node->getPluginType()))
    {
        node->showWindowExplicitly();
        return juce::Result::ok();
    }
    auto* external = type != nullptr ? dynamic_cast<te::ExternalPlugin*>(findNode(*type, id)) : nullptr;
    if (external == nullptr) return juce::Result::fail("Only plugin nodes have their own window.");
    if (!external->getAudioPluginInstance()) return juce::Result::fail("Plugin unavailable. Scan plugins and load it again.");
    external->showWindowExplicitly();
    return juce::Result::ok();
}

bool ProjectSession::rackSpectrumInput(const juce::String& rackID, const juce::String& id, float* dest, int count, double& sampleRate) const
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    auto* crossover = type != nullptr ? dynamic_cast<rackNode::CrossoverNode*>(findNode(*type, id)) : nullptr;
    if (crossover == nullptr) return false;
    crossover->copyScope(dest, count);
    const auto rate = engine->getDeviceManager().getSampleRate();
    sampleRate = rate > 0 ? rate : 44100.0;
    return true;
}

double ProjectSession::rackNodeValue(const juce::String& rackID, const juce::String& id, const juce::String& key) const
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    auto* plugin = type != nullptr ? findNode(*type, id) : nullptr;
    if (plugin == nullptr) return 0.0;
    if (auto* gain = dynamic_cast<rackNode::GainNode*>(plugin))
    {
        if (key == "invertLeft") return gain->invertLeft.get() ? 1.0 : 0.0;
        if (key == "invertRight") return gain->invertRight.get() ? 1.0 : 0.0;
    }
    if (auto* crossover = dynamic_cast<rackNode::CrossoverNode*>(plugin); crossover != nullptr && key == "bands")
        return crossover->bands();
    // D59.4 live readouts: a modulator's output, and where an LFO is in its cycle.
    if (auto* modulator = dynamic_cast<rackNode::ModulatorNode*>(plugin); modulator != nullptr && key == "live") return modulator->modulationValue();
    if (auto* lfo = dynamic_cast<rackNode::LfoNode*>(plugin); lfo != nullptr && key == "phaseNow") return lfo->displayPhase();
    if (auto* midi = dynamic_cast<rackNode::MidiNode*>(plugin))
        if (const auto value = midi->setting(key)) return *value;
    if (auto parameter = plugin->getAutomatableParameterByID(key))
    {
        // D59.4: a modulated control shows where its knob sits, not the swing.
        if (const auto view = modulationView(rackID, id, key)) return parameter->getValueRange().getStart() + view->base * parameter->getValueRange().getLength();
        return parameter->getCurrentValue();
    }
    return 0.0;
}

juce::String ProjectSession::rackValueText(const juce::String& rackID, const juce::String& id, const juce::String& key, double value) const
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    auto* plugin = type != nullptr ? findNode(*type, id) : nullptr;
    auto parameter = plugin != nullptr ? plugin->getAutomatableParameterByID(key) : nullptr;
    if (parameter == nullptr) return juce::String(value);
    auto text = parameter->valueToString(static_cast<float>(value)).trim();
    const auto label = parameter->getLabel().trim();
    if (label.isNotEmpty() && !text.endsWithIgnoreCase(label)) text << " " << label;
    return text;
}

juce::Array<int> ProjectSession::rackNodeControllers(const juce::String& rackID, const juce::String& id) const
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    auto* filter = type != nullptr ? dynamic_cast<rackNode::MidiFilterNode*>(findNode(*type, id)) : nullptr;
    return filter != nullptr ? filter->controllers() : juce::Array<int> {};
}

juce::String ProjectSession::rackNodeText(const juce::String& rackID, const juce::String& id, const juce::String& key) const
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    auto* midi = type != nullptr ? dynamic_cast<rackNode::MidiNode*>(findNode(*type, id)) : nullptr;
    return midi != nullptr ? midi->text(key).value_or(juce::String()) : juce::String();
}

juce::Result ProjectSession::setRackNodeText(const juce::String& rackID, const juce::String& id, const juce::String& key, const juce::String& text)
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    auto* midi = type != nullptr ? dynamic_cast<rackNode::MidiNode*>(findNode(*type, id)) : nullptr;
    if (midi == nullptr || !midi->text(key)) return juce::Result::fail("Unknown node setting.");
    if (dynamic_cast<rackNode::ArticulationSplitNode*>(midi) != nullptr && key.startsWith("out") && !rackNode::parseSends(text))
        return juce::Result::fail(rackNode::sendsError);
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Rack node setting");
    const auto before = *midi->text(key);
    if (const auto result = midi->setText(key, text, &history); result.failed()) return result;
    history.beginNewTransaction();
    if (*midi->text(key) != before) modified = true;
    return juce::Result::ok();
}

// D128: the rows of a split as the library mapping describes them, to tell an unedited load from edited rows.
namespace
{
const juce::Identifier articulationLibraryID("composerLibrary"), articulationLibraryNameID("composerLibraryName");

std::vector<articulationmap::NodeRow> currentArticulationRows(const rackNode::ArticulationSplitNode& split)
{
    std::vector<articulationmap::NodeRow> rows;
    for (int r = 0; r < split.zones(); ++r)
    {
        const auto n = juce::String(r + 1);
        articulationmap::NodeRow row;
        row.name = split.rowName(r);
        row.sends = split.text("out" + n).value_or(juce::String());
        row.advanceMs = split.advances[static_cast<size_t>(r)].get();
        row.skipFirst = split.setting("skipFirst" + n).value_or(0) != 0;
        if (const auto zones = articulationmap::parseZones(split.text("velzones" + n).value_or(juce::String()))) row.zones = *zones;
        if (const auto first = split.text("firstnote" + n).value_or(juce::String()); first.isNotEmpty()) row.firstNoteMs = first.getDoubleValue();
        rows.push_back(std::move(row));
    }
    return rows;
}
// What a node holds before anyone touches it: two rows, default names, advances 0.
bool isDefaultArticulationRows(const std::vector<articulationmap::NodeRow>& rows)
{
    if (rows.size() != 2) return false;
    for (size_t r = 0; r < rows.size(); ++r)
        if (rows[r].name != rackNode::ArticulationSplitNode::defaultName(static_cast<int>(r)) || rows[r].sends.isNotEmpty()
            || rows[r].advanceMs != 0.0 || rows[r].skipFirst || !rows[r].zones.empty() || rows[r].firstNoteMs)
            return false;
    return true;
}
}

std::optional<ProjectSession::ArticulationLibraryLink> ProjectSession::articulationLibraryLink(const juce::String& rackID, const juce::String& node) const
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    auto* plugin = type != nullptr ? findNode(*type, node) : nullptr;
    auto* split = dynamic_cast<rackNode::ArticulationSplitNode*>(plugin);
    if (split == nullptr || !plugin->state.hasProperty(articulationLibraryNameID)) return std::nullopt;
    ArticulationLibraryLink link;
    link.name = plugin->state[articulationLibraryNameID].toString();
    if (auto loaded = articulationmap::parse(plugin->state[articulationLibraryID].toString()); loaded.ok())
    {
        link.embedded = *loaded.map;
        link.rowsEdited = !articulationmap::matchesLibrary(currentArticulationRows(*split), *loaded.map);
    }
    return link;
}

bool ProjectSession::articulationRowsReplaceable(const juce::String& rackID, const juce::String& node) const
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    auto* split = type != nullptr ? dynamic_cast<rackNode::ArticulationSplitNode*>(findNode(*type, node)) : nullptr;
    if (split == nullptr) return false;
    if (const auto link = articulationLibraryLink(rackID, node)) return link->embedded && !link->rowsEdited;
    return isDefaultArticulationRows(currentArticulationRows(*split));
}

juce::Result ProjectSession::loadArticulationLibrary(const juce::String& rackID, const juce::String& node, const articulationmap::Map& map, juce::StringArray* warnings)
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    auto* plugin = type != nullptr ? findNode(*type, node) : nullptr;
    auto* split = dynamic_cast<rackNode::ArticulationSplitNode*>(plugin);
    if (split == nullptr) return juce::Result::fail("The articulation split no longer exists.");
    const auto built = articulationmap::buildRows(map);
    if (built.rows.empty()) return juce::Result::fail("The library has no articulations to load.");
    if (warnings != nullptr) *warnings = built.warnings;
    auto& history = edit->getUndoManager();
    // One undo step for the whole load: the per-setting calls below join the open transaction.
    const bool wasGesture = channelGesture;
    channelGesture = true;
    beginTransaction("Load articulation library");
    const auto fail = [&](const juce::Result& result)
    {
        rollBackTransaction();
        channelGesture = wasGesture;
        return result;
    };
    const int count = static_cast<int>(built.rows.size());
    if (auto result = setRackNodeValue(rackID, node, "rows", count); result.failed()) return fail(result);
    for (int r = 0; r < count; ++r)
    {
        const auto& row = built.rows[static_cast<size_t>(r)];
        const auto n = juce::String(r + 1);
        if (auto result = split->setText("name" + n, row.name, &history); result.failed()) return fail(result);
        if (auto result = split->setText("out" + n, row.sends, &history); result.failed()) return fail(result);
        if (auto result = split->setText("velzones" + n, articulationmap::formatZones(row.zones), &history); result.failed()) return fail(result);
        if (auto result = split->setText("firstnote" + n, row.firstNoteMs ? juce::String(juce::roundToInt(*row.firstNoteMs)) : juce::String(), &history); result.failed()) return fail(result);
        if (auto result = setRackNodeValue(rackID, node, "advance" + n, row.advanceMs); result.failed()) return fail(result);
        if (auto result = setRackNodeValue(rackID, node, "skipFirst" + n, row.skipFirst ? 1.0 : 0.0); result.failed()) return fail(result);
        writeArticulationRowLink(rackID, node, r, row.abstract);
    }
    plugin->state.setProperty(articulationLibraryID, articulationmap::serialise(map), &history);
    plugin->state.setProperty(articulationLibraryNameID, map.library, &history);
    channelGesture = wasGesture;
    endTransaction();
    modified = true;
    return juce::Result::ok();
}

juce::Result ProjectSession::addArticulationSplit(const juce::ValueTree& identity, const articulationmap::Map& library)
{
    auto* track = resolveTrack(identity);
    if (track == nullptr) return juce::Result::fail("Track no longer exists.");
    auto rackID = instrumentRack(identity);
    if (rackID.isEmpty())
    {
        const auto made = instrumentSlot(track) != nullptr ? wrapInstrumentInRack(identity) : addInstrumentRack(identity);
        if (made.failed()) return made;
        rackID = instrumentRack(identity);
    }
    if (auto result = addRackNode(rackID, rackNode::articulationType, { 0.25f, 0.5f }); result.failed()) return result;
    auto type = findRack(*edit, rackID);
    te::Plugin* split = nullptr;
    for (auto* plugin : type->getPlugins())
        if (plugin->getPluginType() == rackNode::articulationType) split = plugin;
    if (split == nullptr) return juce::Result::fail("The node could not be added.");
    // What MIDI In fed (the instruments) is fed by the split.
    std::vector<std::pair<te::EditItemID, int>> fed;
    for (const auto* connection : type->getConnections())
        if (!connection->sourceID.get().isValid() && connection->sourcePin.get() == 0 && connection->destID.get().isValid()
            && connection->destID.get() != split->itemID)
            fed.emplace_back(connection->destID.get(), connection->destPin.get());
    for (const auto& [node, pin] : fed)
    {
        type->removeConnection({}, 0, node, pin);
        type->addConnection(split->itemID, 0, node, pin);
    }
    type->addConnection({}, 0, split->itemID, 0);
    return loadArticulationLibrary(rackID, split->itemID.toString(), library);
}

juce::Result ProjectSession::unloadArticulationLibrary(const juce::String& rackID, const juce::String& node)
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    auto* plugin = type != nullptr ? findNode(*type, node) : nullptr;
    if (dynamic_cast<rackNode::ArticulationSplitNode*>(plugin) == nullptr) return juce::Result::fail("The articulation split no longer exists.");
    if (!plugin->state.hasProperty(articulationLibraryNameID)) return juce::Result::ok();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("No articulation library");
    plugin->state.removeProperty(articulationLibraryID, &history);
    plugin->state.removeProperty(articulationLibraryNameID, &history);
    history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}

juce::Colour ProjectSession::articulationColour(const juce::String& rackID, const juce::String& node, const juce::String& row) const
{
    auto rack = edit ? findRack(*edit, rackID) : nullptr;
    auto* outlet = rack ? articulationOutlet(*rack, node, row) : nullptr;
    if (!outlet) return {};
    const auto stored = outlet->state[articulationColourID].toString();
    if (stored.length() == 8 && stored.containsOnly("0123456789abcdefABCDEF"))
        if (const auto colour = juce::Colour::fromString(stored); !colour.isTransparent()) return colour.withAlpha(1.0f);
    auto* instance = findInstance(*edit, *rack);
    return trackColour(instance && instance->getOwnerTrack() ? instance->getOwnerTrack()->state : juce::ValueTree());
}

juce::Result ProjectSession::setArticulationColour(const juce::String& rackID, const juce::String& node, const juce::String& row, juce::Colour colour)
{
    auto rack = edit ? findRack(*edit, rackID) : nullptr;
    auto* outlet = rack ? articulationOutlet(*rack, node, row) : nullptr;
    if (!outlet) return juce::Result::fail("The articulation no longer exists.");
    if (!colour.isTransparent() && !colour.isOpaque()) return juce::Result::fail("Articulation colours must be opaque.");
    const auto value = colour.isTransparent() ? juce::String() : colour.withAlpha(1.0f).toString();
    if (outlet->state[articulationColourID].toString() == value) return juce::Result::ok();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Articulation colour");
    if (value.isEmpty()) outlet->state.removeProperty(articulationColourID, &history);
    else outlet->state.setProperty(articulationColourID, value, &history);
    history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}

juce::Result ProjectSession::randomiseArticulationColours(const juce::String& rackID, const juce::String& node)
{
    auto rack = edit ? findRack(*edit, rackID) : nullptr;
    const auto model = this->rack(rackID);
    std::vector<juce::ValueTree> outlets;
    if (rack && model)
        for (const auto& candidate : model->nodes)
            if (candidate.id == node && candidate.type == rackNode::articulationType)
                for (const auto& output : candidate.outputs)
                    if (auto* outlet = articulationOutlet(*rack, node, output.via)) outlets.push_back(outlet->state);
    if (outlets.empty()) return juce::Result::fail("The articulation split no longer exists.");
    const auto colours = randomColours(outlets.size());
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Random articulation colours");
    for (size_t i = 0; i < outlets.size(); ++i) outlets[i].setProperty(articulationColourID, colours[i].toString(), &history);
    history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}

juce::Result ProjectSession::removeArticulationRow(const juce::String& rackID, const juce::String& id, int row)
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    auto* split = type != nullptr ? dynamic_cast<rackNode::ArticulationSplitNode*>(findNode(*type, id)) : nullptr;
    if (split == nullptr) return juce::Result::fail("The node no longer exists.");
    const int rows = split->zones();
    if (!juce::isPositiveAndBelow(row, rows)) return juce::Result::fail("No such row.");
    if (rows <= rackNode::minimumRows) return juce::Result::fail("An articulation split keeps at least one row.");
    if (auto result = validateArticulationTargetChange(*edit, id, [&](directions::Target& target)
    {
        if (!juce::isPositiveAndBelow(row, static_cast<int>(target.rows.size()))) return;
        const auto removed = target.rows[static_cast<size_t>(row)];
        target.rows.erase(target.rows.begin() + row); target.rowTokens.erase(removed);
        const auto active = juce::roundToInt(split->active.parameter->getCurrentBaseValue());
        const auto base = active >= row ? (active > row ? active - 1 : 0) : active;
        target.initialRow = target.rows[static_cast<size_t>(juce::jlimit(0, static_cast<int>(target.rows.size()) - 1, base))];
    }); result.failed()) return result;
    stop();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Remove articulation " + split->rowName(row));
    auto outlets = outletsOf(*type, *split);
    // The row's output goes with its cables; the outputs after it move up one, cables and all.
    deleteNode(*type, *outlets[(size_t) row]);
    for (int k = row + 1; k < static_cast<int>(outlets.size()); ++k) outlets[(size_t) k]->state.setProperty(rackNode::outletIndexID, k - 1, &history);
    // shortcut: automation and macro mappings on a later row's advance stay with its old number; move them if that matters.
    // Names and triggers default by row number, so later rows move up with their values written out.
    std::vector<std::pair<juce::String, int>> moved;
    for (int k = row + 1; k < rows; ++k) moved.push_back({ split->rowName(k), split->trigger(k).pack() });
    for (int k = row; k < rows; ++k)
    {
        const auto id = [k](const char* prefix) { return juce::Identifier(prefix + juce::String(k + 1)); };
        const auto next = [k](const char* prefix) { return juce::Identifier(prefix + juce::String(k + 2)); };
        if (k + 1 < rows)
        {
            split->state.setProperty(id("composerMidi_name"), moved[(size_t) (k - row)].first, &history);
            split->state.setProperty(id("composerMidi_trigger"), moved[(size_t) (k - row)].second, &history);
            split->state.setProperty(id("composerMidi_skipFirst"), split->state.getProperty(next("composerMidi_skipFirst"), 0), &history);
            if (split->state.hasProperty(next("composerMidi_out"))) split->state.setProperty(id("composerMidi_out"), split->state[next("composerMidi_out")], &history);
            else split->state.removeProperty(id("composerMidi_out"), &history);
        }
        else
            for (const auto* prefix : { "composerMidi_name", "composerMidi_trigger", "composerMidi_out", "composerMidi_skipFirst" }) split->state.removeProperty(id(prefix), &history);
    }
    // Parameters move through themselves (their stored values follow, undoable), so playback sees them now.
    for (int k = row; k < rows; ++k)
        split->advances[(size_t) k].parameter->setParameter(k + 1 < rows ? split->advances[(size_t) k + 1].get() : 0.0f, juce::sendNotificationSync);
    const int active = juce::roundToInt(split->active.parameter->getCurrentBaseValue());
    if (active >= row) split->active.parameter->setParameter(static_cast<float>(active > row ? active - 1 : 0), juce::sendNotificationSync);
    split->setSetting("rows", rows - 1, &history);
    history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}

int ProjectSession::rackPlayingArticulation(const juce::String& rackID, const juce::String& id) const
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    auto* split = type != nullptr ? dynamic_cast<rackNode::ArticulationSplitNode*>(findNode(*type, id)) : nullptr;
    return split != nullptr ? split->playingRow() : -1;
}

std::optional<std::pair<int, int>> ProjectSession::instrumentRange(const juce::ValueTree& identity) const
{
    auto* track = resolveTrack(identity);
    auto* guard = track != nullptr ? rackNode::firstOnPath<rackNode::RangeGuardNode>(*track) : nullptr;
    if (guard == nullptr || !guard->isEnabled()) return std::nullopt;
    return guard->range();
}

juce::Result ProjectSession::setRackNodeValue(const juce::String& rackID, const juce::String& id, const juce::String& key, double value)
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    auto* plugin = type != nullptr ? findNode(*type, id) : nullptr;
    if (plugin == nullptr) return juce::Result::fail("The node no longer exists.");
    if (!std::isfinite(value)) return juce::Result::fail("Enter a number.");
    auto& history = edit->getUndoManager();
    if (auto* gain = dynamic_cast<rackNode::GainNode*>(plugin); gain != nullptr && (key == "invertLeft" || key == "invertRight"))
    {
        auto& flag = key == "invertLeft" ? gain->invertLeft : gain->invertRight;
        if (flag.get() == (value != 0.0)) return juce::Result::ok();
        if (!channelGesture) history.beginNewTransaction("Phase invert");
        flag = value != 0.0;
    }
    else if (auto* crossover = dynamic_cast<rackNode::CrossoverNode*>(plugin); crossover != nullptr && key == "bands")
    {
        const int bands = juce::roundToInt(value);
        if (bands < rackNode::minimumBands || bands > rackNode::maximumBands)
            return juce::Result::fail("A crossover has 2 to 5 bands.");
        if (bands == crossover->bands()) return juce::Result::ok();
        stop();
        history.beginNewTransaction("Crossover bands");
        // Cables from bands that no longer exist go with them, inside the same undo step.
        std::vector<std::tuple<int, te::EditItemID, int>> doomed;
        for (const auto* connection : type->getConnections())
            if (connection->sourceID.get() == plugin->itemID && connection->sourcePin.get() > bands * 2)
                doomed.push_back({ connection->sourcePin.get(), connection->destID.get(), connection->destPin.get() });
        for (const auto& [sourcePin, dest, destPin] : doomed) type->removeConnection(plugin->itemID, sourcePin, dest, destPin);
        crossover->bandsValue = bands;
        // The band count sets the node's channel count, which the playback graph reads when built.
        edit->restartPlayback();
    }
    else if (auto* split = dynamic_cast<rackNode::SplitNode*>(plugin);
             split != nullptr && ((key == "zones" && dynamic_cast<rackNode::KeySplitNode*>(plugin) != nullptr)
                                  || (key == "rows" && dynamic_cast<rackNode::ArticulationSplitNode*>(plugin) != nullptr)))
    {
        auto* keys = dynamic_cast<rackNode::KeySplitNode*>(plugin);
        auto* articulations = dynamic_cast<rackNode::ArticulationSplitNode*>(plugin);
        const int zones = juce::roundToInt(value);
        if (keys != nullptr && (zones < rackNode::minimumZones || zones > rackNode::maximumZones)) return juce::Result::fail("A key split has 2 to 8 zones.");
        if (articulations != nullptr && (zones < rackNode::minimumRows || zones > rackNode::maximumRows))
            return juce::Result::fail("An articulation split has 1 to 16 rows.");
        if (zones == split->zones()) return juce::Result::ok();
        if (articulations != nullptr)
            if (auto result = validateArticulationTargetChange(*edit, id, [&](directions::Target& target)
            {
                while (static_cast<int>(target.rows.size()) > zones) { target.rowTokens.erase(target.rows.back()); target.rows.pop_back(); }
                while (static_cast<int>(target.rows.size()) < zones)
                {
                    const auto future = "new-articulation-row-" + juce::String(static_cast<int>(target.rows.size()));
                    target.rows.push_back(future); target.rowTokens[future] = juce::Uuid().toString();
                }
                target.initialRow = target.rows[static_cast<size_t>(juce::jlimit(0, zones - 1, juce::roundToInt(articulations->active.parameter->getCurrentBaseValue())))];
            }); result.failed()) return result;
        stop();
        if (!channelGesture) history.beginNewTransaction(keys != nullptr ? "Key split zones" : "Articulation rows");
        auto outlets = outletsOf(*type, *plugin);
        // Zones that go take their cables with them; new zones start an octave above the last split.
        for (int z = static_cast<int>(outlets.size()) - 1; z >= zones; --z) deleteNode(*type, *outlets[(size_t) z]);
        for (int z = static_cast<int>(outlets.size()); z < zones; ++z)
        {
            if (keys != nullptr && z >= 1)
            {
                auto& next = keys->splits[(size_t) z - 1];
                const auto below = z >= 2 ? keys->splits[(size_t) z - 2].value.get() : -12.0f;
                next.value = std::min(127.0f, below + 12.0f);
            }
            // A new articulation row takes a free keyswitch, starting from its own default.
            if (articulations != nullptr)
            {
                auto trigger = rackNode::ArticulationSplitNode::defaultTrigger(z);
                const auto taken = [&](const rackNode::Trigger& t)
                { for (int r = 0; r < z; ++r) if (articulations->trigger(r) == t) return true; return false; };
                while (taken(trigger) && trigger.number < 127) ++trigger.number;
                plugin->state.setProperty("composerMidi_trigger" + juce::String(z + 1), taken(trigger) ? rackNode::Trigger {}.pack() : trigger.pack(), &history);
            }
            if (!addOutlet(*edit, *type, *plugin, z))
            {
                if (!channelGesture) history.undoCurrentTransactionOnly(); // a gesture's owner rolls it back
                return juce::Result::fail("The zone could not be added.");
            }
        }
        if (articulations != nullptr && juce::roundToInt(articulations->active.value.get()) >= zones)
            articulations->active.value.setValue(static_cast<float>(zones - 1), &history);
        split->setSetting(keys != nullptr ? "zones" : "rows", zones, &history);
    }
    else if (auto* midi = dynamic_cast<rackNode::MidiNode*>(plugin); midi != nullptr && midi->setting(key).has_value())
    {
        const int setting = juce::roundToInt(value);
        if (*midi->setting(key) == setting) return juce::Result::ok();
        if (!channelGesture) history.beginNewTransaction("Rack node setting");
        if (const auto result = midi->setSetting(key, setting, &history); result.failed()) return result;
        // D59.4: the Pump's lookahead is its latency, which the playback graph reads when built.
        if (dynamic_cast<rackNode::PumpNode*>(plugin) != nullptr && key == "lookahead") edit->restartPlayback();
    }
    else if (auto parameter = plugin->getAutomatableParameterByID(key))
    {
        // A mapped parameter follows its macro; its range is edited in the mapping editor.
        if (const auto driver = macroMapping(rackID, id, key); driver.isNotEmpty())
            return juce::Result::fail("Mapped to " + driver + ": edit its range in the mapping editor.");
        const auto range = parameter->getValueRange();
        const auto clamped = juce::jlimit(range.getStart(), range.getEnd(), static_cast<float>(value));
        if (juce::approximatelyEqual(parameter->getCurrentBaseValue(), clamped)) return juce::Result::ok();
        if (auto result = validateArticulationBase(*edit, *parameter, clamped); result.failed()) return result;
        // A knob or fader drag is one channel gesture: one undo step for the whole movement.
        if (!channelGesture) history.beginNewTransaction("Rack node " + parameter->getParameterName());
        parameter->setParameter(clamped, juce::sendNotificationSync);
    }
    else return juce::Result::fail("Unknown node setting.");
    if (!channelGesture) history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}

//==============================================================================
}
