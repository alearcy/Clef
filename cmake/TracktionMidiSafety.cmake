# D21: generated Tracktion TUs, never modify dependency source checkouts.
set(_te_module "${TRACKTION_ENGINE_SOURCE_DIR}/modules/tracktion_engine")
set(_te_generated "${CMAKE_BINARY_DIR}/ComposerTracktion")
file(MAKE_DIRECTORY "${_te_generated}")
function(composer_replace_unique variable before after)
    string(FIND "${${variable}}" "${before}" index)
    if(index EQUAL -1)
        message(FATAL_ERROR "D21 Tracktion safety anchor missing: ${before}")
    endif()
    string(LENGTH "${before}" length)
    math(EXPR next "${index} + ${length}")
    string(SUBSTRING "${${variable}}" ${next} -1 suffix)
    string(FIND "${suffix}" "${before}" duplicate)
    if(NOT duplicate EQUAL -1)
        message(FATAL_ERROR "D21 Tracktion safety anchor ambiguous: ${before}")
    endif()
    string(REPLACE "${before}" "${after}" content "${${variable}}")
    set(${variable} "${content}" PARENT_SCOPE)
endfunction()
function(composer_write_if_changed path content)
    if(EXISTS "${path}")
        file(READ "${path}" previous)
        if(previous STREQUAL content)
            return()
        endif()
    endif()
    file(WRITE "${path}" "${content}")
endfunction()
# D63: graph and engine include the MIDI payload directly as well as through their umbrellas.
# Mirror both umbrellas and every module TU so every consumer uses the same payload layout.
set(_composer_modules "${_te_generated}/modules")
set(_tg_module "${TRACKTION_ENGINE_SOURCE_DIR}/modules/tracktion_graph")
file(MAKE_DIRECTORY "${_composer_modules}/tracktion_graph" "${_composer_modules}/tracktion_engine")
# Core is visited before engine/graph by consumers and exports the original shared module root.
target_include_directories(tracktion_core BEFORE INTERFACE "${_composer_modules}")
file(READ "${_tg_module}/utilities/tracktion_MidiMessageWithSource.h" composerMidi)
composer_replace_unique(composerMidi "#pragma once"
    "#pragma once\n#include \"${CMAKE_SOURCE_DIR}/Source/RackMidiContext.h\"")
composer_replace_unique(composerMidi "    MPESourceID mpeSourceID = {};"
    "    MPESourceID mpeSourceID = {};\n    composer::midi::AttackContext composerAttack;")
composer_replace_unique(composerMidi "juce::MidiMessage (m), mpeSourceID (source) {}"
    "juce::MidiMessage (m), mpeSourceID (source) { composerAttack.sourceTime = getTimeStamp(); }")
composer_replace_unique(composerMidi "juce::MidiMessage (std::move (m)), mpeSourceID (source) {}"
    "juce::MidiMessage (std::move (m)), mpeSourceID (source) { composerAttack.sourceTime = getTimeStamp(); }")
composer_write_if_changed("${_composer_modules}/ComposerMidiMessageWithSource.h" "${composerMidi}")
file(READ "${_tg_module}/utilities/tracktion_MidiMessageArray.h" composerMidiArray)
composer_replace_unique(composerMidiArray "    void addMidiMessage (const juce::MidiMessage& m, MPESourceID mpeSourceID)"
    "    void addMidiMessage (const MidiMessageWithSource& m, MPESourceID source) { auto copy = m; copy.mpeSourceID = source; add (std::move (copy)); }\n    void addMidiMessage (const MidiMessageWithSource& m, double time, MPESourceID source) { auto copy = m; copy.mpeSourceID = source; add (std::move (copy), time); }\n\n    void addMidiMessage (const juce::MidiMessage& m, MPESourceID mpeSourceID)")
composer_write_if_changed("${_composer_modules}/ComposerMidiMessageArray.h" "${composerMidiArray}")
file(READ "${_tg_module}/tracktion_graph/tracktion_Node.h" composerGraphNode)
composer_replace_unique(composerGraphNode "    virtual ~Node() = default;"
    "    virtual ~Node() = default;\n    void reserveMidiMessages (int count) { midiBuffer.reserve (count); }")
composer_write_if_changed("${_composer_modules}/ComposerNode.h" "${composerGraphNode}")
# D26: a graph rebuilt during playback with another latency (a plugin that declares some was added or removed) started
# every balancing delay again from silence, a gap as long as the whole delay. The new delay now continues with what the
# old one still held, so only the difference is heard. The old delay goes on in the old graph until the audio thread
# changes graph, so the content moves in the first block of the new one: no allocation, nothing freed there.
file(READ "${_tg_module}/utilities/tracktion_LatencyProcessor.h" composerLatencyProcessor)
composer_replace_unique(composerLatencyProcessor "private:\n    int latencyNumSamples = 0;" [=[    // Message thread, before this processor is used.
    void composerContinue (std::shared_ptr<LatencyProcessor> old)
    {
        if (old->sampleRate != sampleRate) return;
        if (! old->composerPending.load (std::memory_order_acquire)) old->composerPredecessor.reset();
        composerPredecessor = std::move (old);
        composerPending.store (true, std::memory_order_release);
    }

    // Audio thread, first thing in a block. `scratch` is overwritten.
    void composerTakeOver (choc::buffer::ChannelArrayView<float> scratch)
    {
        if (! composerPending.load (std::memory_order_acquire)) return;
        auto& old = *composerPredecessor;
        old.composerTakeOver (scratch); // a graph replaced before its first block
        const auto channels = fifo.getNumChannels(), frames = scratch.getNumFrames();
        if (channels > 0 && channels == old.fifo.getNumChannels() && channels == scratch.getNumChannels() && frames > 0)
        {
            const int held = old.fifo.getNumReady();
            int left = juce::jmin (held, fifo.getNumReady());
            old.fifo.removeSamples (held - left);
            fifo.removeSamples (left); // of the silence it was prepared with
            while (left > 0)
            {
                auto part = scratch.getStart (juce::jmin (frames, (choc::buffer::FrameCount) left));
                old.fifo.readOverwriting (part);
                fifo.write (part);
                left -= (int) part.getNumFrames();
            }
        }
        midi.swapWith (old.midi);
        for (auto& m : midi)
            m.setTimeStamp (juce::jmax (0.0, m.getTimeStamp() + latencyTimeSeconds - old.latencyTimeSeconds));
        composerPending.store (false, std::memory_order_release);
    }

private:
    std::shared_ptr<LatencyProcessor> composerPredecessor;
    std::atomic<bool> composerPending { false };
    int latencyNumSamples = 0;]=])
composer_write_if_changed("${_composer_modules}/ComposerLatencyProcessor.h" "${composerLatencyProcessor}")
file(READ "${_tg_module}/tracktion_graph/nodes/tracktion_LatencyNode.h" composerLatencyNode)
composer_replace_unique(composerLatencyNode "                latencyProcessor = oldNode->latencyProcessor;"
    "                latencyProcessor = oldNode->latencyProcessor;\n            else\n                latencyProcessor->composerContinue (oldNode->latencyProcessor);")
composer_replace_unique(composerLatencyNode "        latencyProcessor->writeAudio (inputBuffer);"
    "        latencyProcessor->composerTakeOver (pc.buffers.audio);\n        latencyProcessor->writeAudio (inputBuffer);")
composer_write_if_changed("${_composer_modules}/ComposerLatencyNode.h" "${composerLatencyNode}")
file(READ "${_tg_module}/tracktion_graph/nodes/tracktion_ConnectedNode.h" composerConnectedNode)
composer_replace_unique(composerConnectedNode "#include \"tracktion_LatencyNode.h\"" "#include <ComposerLatencyNode.h>")
composer_write_if_changed("${_composer_modules}/ComposerConnectedNode.h" "${composerConnectedNode}")

function(composer_absolute_includes variable directory)
    set(absolute "${${variable}}")
    string(REGEX MATCHALL "#include \"[^\"]+\"" includes "${absolute}")
    foreach(include IN LISTS includes)
        string(REGEX REPLACE "#include \"([^\"]+)\"" "\\1" path "${include}")
        if(path MATCHES "(^|/)tracktion_graph\\.h$")
            string(REPLACE "${include}" "#include <tracktion_graph/tracktion_graph.h>" absolute "${absolute}")
        elseif(NOT IS_ABSOLUTE "${path}" AND NOT path MATCHES "^[A-Za-z]:[/\\\\]")
            if(EXISTS "${directory}/${path}")
                string(REPLACE "${include}" "#include \"${directory}/${path}\"" absolute "${absolute}")
            elseif(EXISTS "${TRACKTION_ENGINE_SOURCE_DIR}/modules/${path}")
                string(REPLACE "${include}" "#include \"${TRACKTION_ENGINE_SOURCE_DIR}/modules/${path}\"" absolute "${absolute}")
            endif()
        endif()
    endforeach()
    set(${variable} "${absolute}" PARENT_SCOPE)
endfunction()
# D59: an edit item can be built again while its previous object is still alive (a rack's macro list after undo and
# redo of the rack, held by Tracktion's plugin cache). The newer object takes the ID, and the older one, destroyed
# later, no longer erases the newer one's entry.
file(READ "${_te_module}/model/edit/tracktion_EditItem.h" composerEditItem)
composer_replace_unique(composerEditItem "        jassert (knownEditItems.find (item.itemID) == knownEditItems.end());\n\n        if (item.itemID.isValid())\n            knownEditItems[item.itemID] = &item;"
    "        if (item.itemID.isValid())\n            knownEditItems[item.itemID] = &item;")
composer_replace_unique(composerEditItem "        if (item.itemID.isValid())\n            knownEditItems.erase (item.itemID);"
    "        if (auto found = knownEditItems.find (item.itemID); found != knownEditItems.end() && found->second == &item)\n            knownEditItems.erase (found);")
composer_write_if_changed("${_composer_modules}/ComposerEditItem.h" "${composerEditItem}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_te_module}/model/edit/tracktion_EditItem.h")
foreach(module tracktion_graph tracktion_engine)
    set(moduleDir "${TRACKTION_ENGINE_SOURCE_DIR}/modules/${module}")
    file(READ "${moduleDir}/${module}.h" umbrella)
    if(module STREQUAL "tracktion_graph")
        composer_replace_unique(umbrella "#include \"utilities/tracktion_MidiMessageWithSource.h\""
            "#include <ComposerMidiMessageWithSource.h>")
        composer_replace_unique(umbrella "#include \"utilities/tracktion_MidiMessageArray.h\"" "#include <ComposerMidiMessageArray.h>")
        composer_replace_unique(umbrella "#include \"tracktion_graph/tracktion_Node.h\"" "#include <ComposerNode.h>")
        composer_replace_unique(umbrella "#include \"utilities/tracktion_LatencyProcessor.h\"" "#include <ComposerLatencyProcessor.h>")
        composer_replace_unique(umbrella "#include \"tracktion_graph/nodes/tracktion_LatencyNode.h\"" "#include <ComposerLatencyNode.h>")
        composer_replace_unique(umbrella "#include \"tracktion_graph/nodes/tracktion_ConnectedNode.h\"" "#include <ComposerConnectedNode.h>")
    else()
        composer_replace_unique(umbrella "#include \"../tracktion_graph/utilities/tracktion_MidiMessageWithSource.h\""
            "#include <ComposerMidiMessageWithSource.h>")
        composer_replace_unique(umbrella "#include \"../tracktion_graph/utilities/tracktion_MidiMessageArray.h\"" "#include <ComposerMidiMessageArray.h>")
        composer_replace_unique(umbrella "#include \"model/edit/tracktion_EditItem.h\"" "#include <ComposerEditItem.h>")
    endif()
    composer_absolute_includes(umbrella "${moduleDir}")
    composer_write_if_changed("${_composer_modules}/${module}/${module}.h" "${umbrella}")
    target_include_directories(${module} BEFORE INTERFACE "${_composer_modules}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${moduleDir}/${module}.h")
endforeach()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${_tg_module}/utilities/tracktion_MidiMessageWithSource.h"
    "${_tg_module}/utilities/tracktion_MidiMessageArray.h" "${_tg_module}/tracktion_graph/tracktion_Node.h"
    "${_tg_module}/utilities/tracktion_LatencyProcessor.h" "${_tg_module}/tracktion_graph/nodes/tracktion_LatencyNode.h"
    "${_tg_module}/tracktion_graph/nodes/tracktion_ConnectedNode.h")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${_te_module}/tracktion_engine_playback.cpp" "${_te_module}/tracktion_engine_plugins.cpp"
    "${_te_module}/playback/graph/tracktion_EditNodeBuilder.cpp"
    "${_te_module}/playback/graph/tracktion_PluginNode.cpp"
    "${_te_module}/playback/graph/tracktion_CombiningNode.cpp"
    "${_te_module}/plugins/external/tracktion_ExternalPlugin.cpp")
file(READ "${_te_module}/playback/graph/tracktion_EditNodeBuilder.cpp" builder)
set(before "    node = createPluginNodeForTrack (at, *trackMuteState, std::move (node), playHeadState, params);")
composer_replace_unique(builder "${before}"
    "    const auto* composerMuteState = trackMuteState.get();\n    // D06.2: the chords of Play via join the clip MIDI of the target track, upstream of everything a part goes through.\n    node = makeNode<ComposerChordPlaybackNode> (at, std::move (node), params.processState,\n                                               composer::chordPlayback::Registry::instance().slotFor (at.itemID.getRawID()));\n    // D78: the global transposition, on everything the instrument hears (parts, Play via, live input).\n    node = makeNode<ComposerTranspositionNode> (at, std::move (node), params.processState,\n                                               composer::transpose::Registry::instance().slotFor (at.itemID.getRawID()));\n    // D31: the chased MIDI state of this track, upstream of the plugin chain and of the mute gate.\n    node = makeNode<ComposerMidiStateChaseNode> (at, std::move (node), params.processState,\n                                                composer::chase::Registry::instance().slotFor (at.itemID.getRawID()));\n    // F12: a render's MIDI sources end with the export range; chords and chased notes above are sources too.\n    node = composerSourceEnd (std::move (node), params, ComposerSourceEndNode::Kind::midi);\n    // D151: what a linked track plays leaves on its channel, whatever the parts say.\n    const auto composerLink = composer::linkedTrack::linkOf (at);\n    if (composerLink)\n        node = makeNode<ComposerLinkedChannelNode> (std::move (node), composerLink.channel);\n    node = makeNode<ComposerTrackMidiGate> (at, *composerMuteState, std::move (node), false, composerLink ? composerLink.channel : 0);\n    node = makeNode<ComposerTrackLatencyNode> (at, std::move (node), params.sampleRate, composerPeerAdvance (at, params, composerPlaysLive));\n${before}")
set(after "    if (isSidechainSource (at))\n        node = makeNode<SendNode> (std::move (node), getSidechainBusID (at.itemID));\n\n    node = makeNode<TrackMutingNode> (std::move (trackMuteState), std::move (node), false);")
composer_replace_unique(builder "${after}"
    "${after}\n    node = makeNode<ComposerTrackMidiGate> (at, *composerMuteState, std::move (node), true);")
composer_replace_unique(builder "                if ((in->isLivePlayEnabled (track) || in->getInputDevice().isTrackDevice()) && in->getTargets().contains (track.itemID))"
    "                if (composer::audioInputMatches (*in, track) && (in->isLivePlayEnabled (track) || in->getInputDevice().isTrackDevice()) && in->getTargets().contains (track.itemID))")
# D106: a mono input is heard and metered on both sides of the track; WaveInputDeviceNode copies its last
# channel into the extra ones. The recorded file keeps the device's own channel count.
composer_replace_unique(builder "        return makeNode<WaveInputDeviceNode> (inputDeviceInstance, *waveDevice,\n                                              waveDevice->getChannelSet());"
    "        return makeNode<WaveInputDeviceNode> (inputDeviceInstance, *waveDevice,\n                                              waveDevice->getChannelSet().size() == 1 ? juce::AudioChannelSet::stereo()\n                                                                                      : waveDevice->getChannelSet());")
# D59.3b: the clip feed of an Articulation Split reads the track's clips early (Source/ClipAdvanceNode.h).
composer_replace_unique(builder "    std::unique_ptr<Node> node = createClipsNode (at, *clipsMuteState, params);"
    "    const auto* composerClipsMute = clipsMuteState.get();\n    std::unique_ptr<Node> node = composerSourceEnd (createClipsNode (at, *clipsMuteState, params), params, ComposerSourceEndNode::Kind::audio);")
composer_replace_unique(builder "        node = createTrackCompNode (at, std::move (node), params);"
    "        node = createTrackCompNode (at, std::move (node), params);\n        node = composerAdvanceClips (at, std::move (node), params, *composerClipsMute);")
# D38: live MIDI is marked where it enters the track, so the delay of the parts leaves it alone (Source/LiveInputNodes.h).
composer_replace_unique(builder "    auto liveInputNode = createLiveInputsNode (at, playHeadState, params);"
    "    auto liveInputNode = createLiveInputsNode (at, playHeadState, params);\n    const bool composerPlaysLive = liveInputNode != nullptr;\n    if (composerPlaysLive)\n        liveInputNode = makeNode<ComposerLiveMidiNode> (std::move (liveInputNode), composer::liveInput::gateFor (at.itemID.getRawID()));")
# D59.4: a rack's sidechain bus (its instance's sidechain source) reaches rack inputs 3 and 4, when the rack has them.
composer_replace_unique(builder "    // Send — use numInputChannels"
    "    if (rackInstance.getSidechainSourceID().isValid() && rackInstance.type != nullptr\n        && rackInstance.type->getInputNames().size() >= 5 && node->getNodeProperties().numberOfChannels > 0)\n    {\n        ChannelMap composerSidechainMap;\n        composerSidechainMap.entries.emplace_back (0, 2);\n        composerSidechainMap.entries.emplace_back (1, 3);\n        auto composerSidechain = makeNode<ReturnNode> (getSidechainBusID (rackInstance.getSidechainSourceID()),\n                                                       std::make_optional (static_cast<size_t> (rackInstance.itemID.getRawID())));\n        composerSidechain = makeNode<ChannelRemappingNode> (std::move (composerSidechain), std::move (composerSidechainMap));\n        node = makeSummingNode ({ node.release(), composerSidechain.release() });\n    }\n\n    // Send — use numInputChannels")
composer_replace_unique(builder "    node = makeNode<RackInstanceNode> (rackInstance, std::move (node), std::move (sendChannelMap), processState, sampleRateAndBlockSize);"
    "    if (rackInstance.getSidechainSourceID().isValid() && rackInstance.type != nullptr && rackInstance.type->getInputNames().size() >= 5)\n        for (int i = 0; i < 2; ++i)\n            sendChannelMap.push_back ({ i + 2, i + 2, rackInstance.getInputGainParam (i) });\n\n    node = makeNode<RackInstanceNode> (rackInstance, std::move (node), std::move (sendChannelMap), processState, sampleRateAndBlockSize);")
# Count-in: each output device's mix is silent before the start position; the click is summed in after it.
composer_replace_unique(builder "            node = EditNodeBuilder::insertOptionalLastStageNode (std::move (node));"
    "            node = EditNodeBuilder::insertOptionalLastStageNode (std::move (node));\n            if (! edit.getIsPreviewEdit())\n                node = makeNode<ComposerCountInGate> (std::move (node), params.processState, params.sampleRate);")
# D100: on a MIDI track with audio parts, the track input's audio bypasses the Plugin slot and joins its
# output, latency balanced by the SummingNode, before the first insert (Source/TrackKindNodes.h).
composer_replace_unique(builder "    for (auto p : list)\n    {\n        if (! params.forRendering && p->isFrozen())\n            continue;\n"
    "    auto* composerBypassSlot = composerAudioPartBypassSlot (list);\n    Node* composerAudioParts = nullptr;\n\n    for (auto p : list)\n    {\n        if (! params.forRendering && p->isFrozen())\n            continue;\n\n        if (p == composerBypassSlot && node != nullptr)\n        {\n            composerAudioParts = node.get();\n            node = makeNode<ComposerSlotMidiOnlyNode> (std::move (node));\n        }\n")
composer_replace_unique(builder "            node = createNodeForPlugin (*p, trackMuteState, std::move (node), params);\n        }\n    }\n\n    return node;\n}"
    "            node = createNodeForPlugin (*p, trackMuteState, std::move (node), params);\n        }\n\n        if (composerAudioParts != nullptr)\n        {\n            auto composerSum = std::make_unique<SummingNode>();\n            composerSum->addInput (std::move (node));\n            composerSum->addInput (makeNode<ComposerAudioPartTapNode> (*composerAudioParts));\n            node = std::move (composerSum);\n            composerAudioParts = nullptr;\n        }\n    }\n\n    return node;\n}")
# D81: a frozen track's file replaces its parts and the plugins before its freeze point, in playback and in
# renders (Source/FreezeNode.h). Anchored on the D100 text above.
composer_replace_unique(builder "    auto* composerBypassSlot = composerAudioPartBypassSlot (list);\n"
    "    const auto composerFrozen = composerFrozenList (list);\n    int composerFrozenIndex = 0;\n\n    if (composerFrozen.track != nullptr)\n    {\n        const AudioFile composerFrozenAudio (list.getEdit().engine, composerFrozen.file);\n        node = makeNode<WaveNode> (composerFrozenAudio,\n                                   TimeRange (TimePosition(), TimePosition::fromSeconds (composerFrozenAudio.getLength())),\n                                   TimeDuration(), TimeRange(), LiveClipLevel(), 1.0,\n                                   composerFrozen.track->getChannelConfiguration(), composerFrozen.track->getChannelConfiguration(),\n                                   params.processState, composerFrozen.track->itemID, params.forRendering);\n        node = composerSourceEnd (std::move (node), params, ComposerSourceEndNode::Kind::audio);\n    }\n\n    auto* composerBypassSlot = composerFrozen.track != nullptr ? nullptr : composerAudioPartBypassSlot (list);\n")
composer_replace_unique(builder "        if (! params.forRendering && p->isFrozen())\n            continue;\n"
    "        if (composerFrozenIndex++ < composerFrozen.plugins || (! params.forRendering && p->isFrozen()))\n            continue;\n")
# D70: the anti-click fade of Settings › Editing on every audio part edge without a fade (Source/AudioFades.h).
composer_replace_unique(builder "    auto fIn = clip.getFadeIn();\n    auto fOut = clip.getFadeOut();"
    "    auto fIn = composer::audioFades::played (clip.getFadeIn());\n    auto fOut = composer::audioFades::played (clip.getFadeOut());")
# D83: a disabled track (its own flag or a folder's, Source/TrackDisable.h) leaves the playback and render graphs, so
# its parts, plugins, sends and output produce nothing and what is routed into it is silent there.
composer_replace_unique(builder "        if (! t->isProcessing (true))\n            return {};\n\n        if (! t->createsOutput())"
    "        if (! t->isProcessing (true) || composer::trackDisable::effective (t->edit.state, t->state))\n            return {};\n\n        if (! t->createsOutput())")
# E11: an audio part whose file has another rate than the graph is converted by WaveNodeRealTime (continuous
# libsamplerate stream) at sinc best quality, in playback and renders. WaveNode, the proxy path, re-derives its
# Lagrange ratio per block from rounded file positions (block-rate phase jitter) and has no anti-alias filter.
composer_replace_unique(builder "    if (clip.canUseProxy())\n    {\n        assert (role != ClipRole::launcher);"
    "    const auto composerFileRate = original.getSampleRate();\n    const bool composerConvertsRate = composerFileRate > 0.0 && composerFileRate != params.sampleRate;\n\n    if (clip.canUseProxy() && (clip.usesTimeStretchedProxy() || ! composerConvertsRate))\n    {\n        assert (role != ClipRole::launcher);")
composer_replace_unique(builder "                                               clip.getResamplingQuality(),\n                                               speedFadeDesc, std::move (editTempoPosition),\n                                               timeStretcherMode, timeStretcherOpts,"
    "                                               composerConvertsRate ? ResamplingQuality::sincBest : clip.getResamplingQuality(),\n                                               speedFadeDesc, std::move (editTempoPosition),\n                                               timeStretcherMode, timeStretcherOpts,")
# A converted part that is neither stretched, transposed nor warped has nothing for a stretcher to do: at 1:1 it
# returns the same sound, and primes itself inside one block (about 10 ms) whenever the part starts or is jumped into.
composer_replace_unique(builder "        const auto timeStretcherMode = clip.getActualTimeStretchMode();"
    "        const bool composerOnlyConverts = role != ClipRole::launcher && clip.canUseProxy() && ! clip.usesTimeStretchedProxy() && ! clip.getWarpTime();\n        const auto timeStretcherMode = composerOnlyConverts ? TimeStretcher::disabled : clip.getActualTimeStretchMode();")
# D151: a linked track (Source/LinkedTracks.h) ends at its Plugin slot, on the bus of the instrument it plays: nothing
# after the slot is built, and it is no input of its output destination, so no route, mute or solo there reaches it.
composer_replace_unique(builder "    // Create the PluginNode\n"
    "    node = composerLinkedInput (plugin, std::move (node), params.forRendering);\n\n    // Create the PluginNode\n")
composer_replace_unique(builder "    Node* composerAudioParts = nullptr;\n\n    for (auto p : list)\n"
    "    Node* composerAudioParts = nullptr;\n    auto* composerListTrack = dynamic_cast<AudioTrack*> (list.getOwnerTrack());\n    const auto composerListLink = composerListTrack != nullptr && &composerListTrack->pluginList == &list ? composer::linkedTrack::linkOf (*composerListTrack)\n                                                                                                    : composer::linkedTrack::Link();\n\n    for (auto p : list)\n")
composer_replace_unique(builder "            node = std::move (composerSum);\n            composerAudioParts = nullptr;\n        }\n"
    "            node = std::move (composerSum);\n            composerAudioParts = nullptr;\n        }\n\n        if (composerListLink && (p == composerListLink.node || (dynamic_cast<RackInstance*> (p) != nullptr && static_cast<bool> (p->state[\"composerInstrument\"]))))\n        {\n            if (p == composerListLink.node && p->isEnabled())\n                return composerLinkedSend (std::shared_ptr<Node> (std::move (node)), *p);\n\n            return makeNode<SinkNode> (std::move (node));\n        }\n")
composer_replace_unique(builder "        if (! track->isPartOfSubmix() && track != &at && track->getOutput().outputsToDestTrack (at))"
    "        if (! track->isPartOfSubmix() && track != &at && track->getOutput().outputsToDestTrack (at) && ! composer::linkedTrack::linkOf (*track))")
composer_replace_unique(builder "std::unique_ptr<tracktion::graph::Node> createNodeForEdit (EditPlaybackContext& epc, std::atomic<double>& audibleTimeToUpdate, const CreateNodeParams& params)\n{\n    Edit& edit = epc.edit;\n"
    "static bool composerIsLinked (Track& track)\n{\n    auto* audio = dynamic_cast<AudioTrack*> (&track);\n    return audio != nullptr && composer::linkedTrack::linkOf (*audio);\n}\n\nstd::unique_ptr<tracktion::graph::Node> createNodeForEdit (EditPlaybackContext& epc, std::atomic<double>& audibleTimeToUpdate, const CreateNodeParams& params)\n{\n    Edit& edit = epc.edit;\n    composerLinkedIndex() = composer::linkedTrack::index (edit);\n")
composer_replace_unique(builder "        if (auto output = getTrackOutput (*t))\n        {\n            if (auto device = output->getOutputDevice (false))"
    "        if (composerIsLinked (*t))\n            continue;\n\n        if (auto output = getTrackOutput (*t))\n        {\n            if (auto device = output->getOutputDevice (false))")
composer_replace_unique(builder "                if (output->getOutputDevice (false) != nullptr || output->getDestinationTrack() != nullptr)"
    "                if (! composerIsLinked (*t) && (output->getOutputDevice (false) != nullptr || output->getDestinationTrack() != nullptr))")
composer_replace_unique(builder "    std::vector<std::unique_ptr<tracktion::graph::Node>> trackNodes;\n    auto params = originalParams;\n"
    "    std::vector<std::unique_ptr<tracktion::graph::Node>> trackNodes;\n    auto params = originalParams;\n    composerLinkedIndex() = composer::linkedTrack::index (edit);\n")
composer_replace_unique(builder "            if (output->getDestinationTrack() != nullptr)\n                continue;"
    "            if (output->getDestinationTrack() != nullptr && ! composerIsLinked (*t))\n                continue;")
file(WRITE "${_te_generated}/ComposerEditNodeBuilder.cpp" "${builder}")
file(READ "${_te_module}/playback/graph/tracktion_PluginNode.cpp" pluginNode)
# E12: automation of an internal stage (fader, pan, Clef's channel stages) is read every 32 samples (64 at 88.2 and
# 96 kHz), so a breakpoint lands within 0.75 ms at any block size; a hosted plugin keeps 128 (one processBlock each).
composer_replace_unique(pluginNode "        subBlockSizeToUse = std::max (128, 128 * juce::roundToInt (info.sampleRate / 44100.0));"
    "        subBlockSizeToUse = dynamic_cast<ExternalPlugin*> (plugin.get()) != nullptr ? std::max (128, 128 * juce::roundToInt (info.sampleRate / 44100.0))\n                                                                                   : std::max (32, 32 * juce::roundToInt (info.sampleRate / 44100.0));")
composer_replace_unique(pluginNode "            // Process the plugin"
    "            if (plugin->isEnabled() && dynamic_cast<ExternalPlugin*> (plugin.get()) != nullptr)\n                midiMessageArray.removeIf ([] (const auto& m)\n                {\n                    if (! m.composerAttack.isDirected() || m.composerAttack.routedTarget == m.composerAttack.target) return false;\n                    ::composer::midi::opaqueMidiEncountered = true;\n                    return true;\n                });\n\n            // Process the plugin")
composer_replace_unique(pluginNode "    isPrepared = true;"
    "    if (plugin->getPluginType().startsWith (\"composerRack\") && plugin->takesMidiInput() && ! plugin->takesAudioInput())\n    {\n        reserveMidiMessages (4096);\n        midiMessageArray.reserve (4096);\n    }\n    isPrepared = true;")
# The pre-plugin gate already emits scoped cleanup. A redundant global panic
# would reset MPE remapping before those original-source releases are remapped.
composer_replace_unique(pluginNode "            isAllNotesOff = isAllNotesOff || trackMuteState->wasJustMuted();"
    "            // Composer: explicit scoped mute cleanup arrives from the pre-plugin MIDI gate.")
composer_replace_unique(pluginNode "        outputBuffers.midi.isAllNotesOff = isAllNotesOff;"
    "        outputBuffers.midi.isAllNotesOff = isAllNotesOff;\n        if (auto* native = dynamic_cast<::composer::rackNode::MidiNode*> (plugin.get()))\n        {\n            midiMessageArray.swapWith (outputBuffers.midi);\n            auto audio = toAudioBuffer (outputAudioView);\n            auto context = getPluginRenderContext (getEditTimeRange(), audio);\n            native->applyBypassedToBuffer (context);\n            midiMessageArray.swapWith (outputBuffers.midi);\n        }")
# F18: NaN and infinity never leave a plugin node (Tracktion's sanitiser caught NaN only); a fault is counted.
composer_replace_unique(pluginNode "    sanitise (outputAudioView);"
    "    {\n        auto composerGuarded = toAudioBuffer (outputAudioView);\n        bool composerFound = false;\n        for (int c = 0; c < composerGuarded.getNumChannels(); ++c)\n            composerFound = ::composer::audioGuard::clean (composerGuarded.getWritePointer (c), composerGuarded.getNumSamples()) || composerFound;\n        if (composerFound)\n            ::composer::audioGuard::report (plugin->itemID.getRawID());\n    }")
# D135: a live block records its slowest plugins (Source/AudioDiagnosticsProbe.h).
composer_replace_unique(pluginNode "        auto inputMidiIter = inputBuffers.midi.begin();"
    "        auto inputMidiIter = inputBuffers.midi.begin();\n        const ::composer::audioDiagnostics::PluginTimer composerPluginTimer (isRendering ? nullptr : plugin.get());")
file(WRITE "${_te_generated}/ComposerPluginNode.cpp" "${pluginNode}")
file(READ "${_te_module}/playback/graph/tracktion_RackNode.cpp" rackNode)
# D59.4: a Composer modulator that feeds nothing keeps processing, through a silent sink.
composer_replace_unique(rackNode "        if (finalOutput->getDirectInputNodes().size() > 0)"
    "        for (auto plugin : rack.getPlugins())\n            if (dynamic_cast<::composer::modulation::Output*> (plugin) != nullptr && getConnectionsFrom (rack, plugin->itemID).empty())\n                if (auto composerNode = itemNodes[plugin->itemID])\n                    finalOutput->addInput (makeNode<ComposerModulatorSinkNode> (composerNode, (size_t) plugin->itemID.getRawID()));\n\n        if (finalOutput->getDirectInputNodes().size() > 0)")
# D151: an instrument other tracks play takes their MIDI beside its cables, and a linked track's rack ends at its link node.
composer_replace_unique(rackNode "        auto connectedNode = node->getDirectInputNodes().front();"
    "        auto connectedNode = node->getDirectInputNodes().front();\n        if (auto* composerLinked = dynamic_cast<ComposerLinkedInputNode*> (connectedNode))\n            connectedNode = composerLinked->connected;")
composer_replace_unique(rackNode "        for (auto plugin : rack.getPlugins())\n            itemNodes[plugin->itemID] = makeNode<PluginNode> (makeNode<ConnectedNode> ((size_t) plugin->itemID.getRawID()),\n"
    "        const auto composerPluginInput = [isRendering] (Plugin& plugin)\n        {\n            auto connected = std::make_unique<ConnectedNode> ((size_t) plugin.itemID.getRawID());\n            auto* cables = connected.get();\n            return composerLinkedInput (plugin, std::move (connected), isRendering, cables);\n        };\n\n        for (auto plugin : rack.getPlugins())\n            itemNodes[plugin->itemID] = makeNode<PluginNode> (composerPluginInput (*plugin),\n")
composer_replace_unique(rackNode "        if (finalOutput->getDirectInputNodes().size() > 0)"
    "        for (auto plugin : rack.getPlugins())\n            if (composer::linkedTrack::isNode (*plugin) && plugin->isEnabled())\n                finalOutput->addInput (composerLinkedSend (itemNodes[plugin->itemID], *plugin));\n\n        if (finalOutput->getDirectInputNodes().size() > 0)")
file(WRITE "${_te_generated}/ComposerRackNode.cpp" "${rackNode}")
# F07: each track's CombiningNode finds its counterpart in the replaced graph through an index built once,
# instead of a scan of the whole old graph per track (quadratic in the track count on every rebuild).
file(READ "${_te_module}/playback/graph/tracktion_CombiningNode.cpp" combiningNode)
composer_replace_unique(combiningNode "        if (auto oldNode = findNode<CombiningNode> (*info.nodeGraphToReplace,\n                                                    [id = itemID] (auto& cn) { return cn.itemID == id; }))"
    "        if (auto oldNode = composerFindCombiningNode<CombiningNode> (*info.nodeGraphToReplace, itemID,\n                                                                    [] (CombiningNode& cn) { return cn.itemID; }))")
composer_absolute_includes(combiningNode "${_te_module}/playback/graph")
composer_write_if_changed("${_te_generated}/ComposerCombiningNode.cpp" "${combiningNode}")
file(READ "${_te_module}/playback/tracktion_MPEStartTrimmer.h" mpeTrimmer)
composer_replace_unique(mpeTrimmer
    "mpeMessagesToAddAtStart.add (juce::MidiMessage::noteOn (channel, noteOn.getNoteNumber(), noteOn.getVelocity()));"
    "mpeMessagesToAddAtStart.add (juce::MidiMessage::noteOn (channel, noteOn.getNoteNumber(), noteOn.getVelocity()));\n        mpeMessagesToAddAtStart.getReference (mpeMessagesToAddAtStart.size() - 1).setTimeStamp (noteOn.getTimeStamp());")
composer_replace_unique(mpeTrimmer
    "mpeMessagesToAddAtStart.add (juce::MidiMessage::noteOn (channel1to16, noteOn.getNoteNumber(), noteOn.getVelocity()));"
    "mpeMessagesToAddAtStart.add (juce::MidiMessage::noteOn (channel1to16, noteOn.getNoteNumber(), noteOn.getVelocity()));\n        mpeMessagesToAddAtStart.getReference (mpeMessagesToAddAtStart.size() - 1).setTimeStamp (data.events[(size_t) lastNoteOnIndex].timeStamp);")
composer_write_if_changed("${_te_generated}/ComposerMPEStartTrimmer.h" "${mpeTrimmer}")
file(READ "${_te_module}/playback/graph/tracktion_MidiNode.cpp" midiNode)
composer_replace_unique(midiNode
    "}\n\nvoid MidiNode::processSection"
    "    for (auto& message : pc.buffers.midi)\n    {\n        message.composerAttack.part = editItemID.getRawID();\n        message.composerAttack.sourceTime += editRange.getStart();\n        message.composerAttack.position = timeBase == MidiList::TimeBase::beats ? composer::midi::AttackContext::Position::editBeats : composer::midi::AttackContext::Position::editSeconds;\n    }\n}\n\nvoid MidiNode::processSection")
composer_absolute_includes(midiNode "${_te_module}/playback/graph")
composer_write_if_changed("${_te_generated}/ComposerMidiNode.cpp" "${midiNode}")
file(READ "${_te_module}/playback/graph/tracktion_LoopingMidiNode.cpp" loopingMidi)
composer_replace_unique(loopingMidi "        generator.createMessagesForTime (destBuffer,"
    "        const auto composerFirst = destBuffer.size();\n        generator.createMessagesForTime (destBuffer,")
composer_replace_unique(loopingMidi
    "                                         controllerMessagesScratchBuffer);\n    }\n\n    ActiveNoteList getNotesOnAtTime (EditBeatPosition time"
    "                                         controllerMessagesScratchBuffer);\n        for (int i = composerFirst; i < destBuffer.size(); ++i) destBuffer[i].composerAttack.sourceTime -= cachedSequenceOffset;\n    }\n\n    ActiveNoteList getNotesOnAtTime (EditBeatPosition time")
composer_replace_unique(loopingMidi
    "        // Ensure the correct sequence is cached\n        setTime (editBeatPosition);"
    "        // Ensure the correct sequence is cached\n        setTime (editBeatPosition);\n        const auto composerFirst = destBuffer.size();")
composer_replace_unique(loopingMidi
    "                                          editBeatPositionToSequenceBeatPosition (editBeatPosition),\n                                          noteList,\n                                          channelNumbers,\n                                          clipLevel,\n                                          useMPEChannelMode, midiSourceID,\n                                          controllerMessagesScratchBuffer);"
    "                                          editBeatPositionToSequenceBeatPosition (editBeatPosition),\n                                          noteList,\n                                          channelNumbers,\n                                          clipLevel,\n                                          useMPEChannelMode, midiSourceID,\n                                          controllerMessagesScratchBuffer);\n        for (int i = composerFirst; i < destBuffer.size(); ++i) destBuffer[i].composerAttack.sourceTime += clipRange.getStart() - loopTimes.getStart() + loopIndex * loopTimes.getLength();")
composer_replace_unique(loopingMidi
    "        generator->createMessagesForTime (destBuffer,\n                                          editBeatPosition + getOffset(),"
    "        const auto composerFirst = destBuffer.size();\n        generator->createMessagesForTime (destBuffer,\n                                          editBeatPosition + getOffset(),")
composer_replace_unique(loopingMidi
    "                                          editBeatPosition + getOffset(),\n                                          noteList,\n                                          channelNumbers,\n                                          clipLevel,\n                                          useMPEChannelMode, midiSourceID,\n                                          controllerMessagesScratchBuffer);"
    "                                          editBeatPosition + getOffset(),\n                                          noteList,\n                                          channelNumbers,\n                                          clipLevel,\n                                          useMPEChannelMode, midiSourceID,\n                                          controllerMessagesScratchBuffer);\n        for (int i = composerFirst; i < destBuffer.size(); ++i) destBuffer[i].composerAttack.sourceTime -= getOffset();")
composer_replace_unique(loopingMidi
    "                                          getPlayHeadState().isLastBlockOfLoop());\n}"
    "                                          getPlayHeadState().isLastBlockOfLoop());\n    for (auto& message : pc.buffers.midi)\n    {\n        message.composerAttack.part = editItemID.getRawID();\n        message.composerAttack.position = composer::midi::AttackContext::Position::editBeats;\n    }\n}")
composer_absolute_includes(loopingMidi "${_te_module}/playback/graph")
composer_write_if_changed("${_te_generated}/ComposerLoopingMidiNode.cpp" "${loopingMidi}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${_te_module}/playback/tracktion_MPEStartTrimmer.h"
    "${_te_module}/playback/graph/tracktion_MidiNode.cpp"
    "${_te_module}/playback/graph/tracktion_LoopingMidiNode.cpp")
# D135: every device block is timed against its budget for the audio diagnostics (Source/AudioDiagnosticsProbe.h):
# two clock reads and a lock-free push per block. A block Tracktion silences for overload counts as an overrun.
# D106: a silenced block reads no input, so during a take the block is processed even when it runs late.
file(READ "${_te_module}/playback/tracktion_DeviceManager.cpp" deviceManagerSource)
composer_replace_unique(deviceManagerSource "        const ScopedPerformanceMeasurement spm (performanceMeasurement);"
    "        const ScopedPerformanceMeasurement spm (performanceMeasurement);\n        ::composer::audioDiagnostics::BlockTimer composerBlockTimer (numSamples, currentSampleRate);")
composer_replace_unique(deviceManagerSource "        if (currentCpuUsage > cpuLimitBeforeMuting)\n        {"
    "        if (currentCpuUsage > cpuLimitBeforeMuting && ! ::composer::recording::takeActive.load (std::memory_order_acquire))\n        {\n            composerBlockTimer.silence();")
composer_absolute_includes(deviceManagerSource "${_te_module}/playback")
composer_write_if_changed("${_te_generated}/ComposerDeviceManager.cpp" "${deviceManagerSource}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_te_module}/playback/tracktion_DeviceManager.cpp")
file(READ "${_te_module}/tracktion_engine_playback.cpp" playback)
composer_replace_unique(playback "#include \"playback/tracktion_DeviceManager.cpp\""
    "#include \"${CMAKE_SOURCE_DIR}/Source/AudioDiagnosticsProbe.h\"\n#include \"${CMAKE_SOURCE_DIR}/Source/AudioRecordQueue.h\"\n#include \"${_te_generated}/ComposerDeviceManager.cpp\"")
composer_replace_unique(playback "#include \"playback/tracktion_MPEStartTrimmer.h\""
    "#include \"${_te_generated}/ComposerMPEStartTrimmer.h\"")
composer_replace_unique(playback "#include \"playback/graph/tracktion_MidiNode.cpp\""
    "#include \"${_te_generated}/ComposerMidiNode.cpp\"")
composer_replace_unique(playback "#include \"playback/graph/tracktion_LoopingMidiNode.cpp\""
    "#include \"${_te_generated}/ComposerLoopingMidiNode.cpp\"")
composer_replace_unique(playback "#include \"playback/graph/tracktion_EditNodeBuilder.cpp\""
    "#include \"${CMAKE_SOURCE_DIR}/Source/TrackMidiMuteNode.h\"\n#include \"${CMAKE_SOURCE_DIR}/Source/MidiStateChaseNode.h\"\n#include \"${CMAKE_SOURCE_DIR}/Source/ChordPlaybackNode.h\"\n#include \"${CMAKE_SOURCE_DIR}/Source/TranspositionNode.h\"\n#include \"${CMAKE_SOURCE_DIR}/Source/AudioInputRouting.h\"\n#include \"${CMAKE_SOURCE_DIR}/Source/TrackKindNodes.h\"\n#include \"${CMAKE_SOURCE_DIR}/Source/FreezeNode.h\"\n#include \"${CMAKE_SOURCE_DIR}/Source/TrackDisable.h\"\n#include \"${CMAKE_SOURCE_DIR}/Source/TrackLatencyNode.h\"\n#include \"${CMAKE_SOURCE_DIR}/Source/RenderSourceEndNode.h\"\n#include \"${CMAKE_SOURCE_DIR}/Source/ClipAdvanceNode.h\"\n#include \"${CMAKE_SOURCE_DIR}/Source/LiveInputNodes.h\"\n#include \"${CMAKE_SOURCE_DIR}/Source/CountInGateNode.h\"\n#include \"${CMAKE_SOURCE_DIR}/Source/AudioFades.h\"\n#include \"${_te_generated}/ComposerEditNodeBuilder.cpp\"")
composer_replace_unique(playback "#include \"playback/graph/tracktion_PluginNode.cpp\""
    "#include \"${CMAKE_SOURCE_DIR}/Source/RackPerformanceNodes.h\"\n#include \"${CMAKE_SOURCE_DIR}/Source/AudioGuard.h\"\n#include \"${CMAKE_SOURCE_DIR}/Source/AudioDiagnosticsProbe.h\"\n#include \"${_te_generated}/ComposerPluginNode.cpp\"")
composer_replace_unique(playback "#include \"playback/graph/tracktion_CombiningNode.cpp\""
    "#include \"${CMAKE_SOURCE_DIR}/Source/CombiningNodeLookup.h\"\n#include \"${_te_generated}/ComposerCombiningNode.cpp\"")
composer_replace_unique(playback "#include \"playback/graph/tracktion_RackNode.cpp\""
    "#include \"${CMAKE_SOURCE_DIR}/Source/ModulatorSinkNode.h\"\n#include \"${CMAKE_SOURCE_DIR}/Source/LinkedMidiNodes.h\"\n#include \"${_te_generated}/ComposerRackNode.cpp\"")
# D65: read access to the retrospective MIDI buffer, whose type is private to this TU.
composer_replace_unique(playback "#include \"playback/devices/tracktion_MidiInputDevice.cpp\""
    "#include \"playback/devices/tracktion_MidiInputDevice.cpp\"\n#include \"${CMAKE_SOURCE_DIR}/Source/RetrospectiveCapture.h\"\n#include \"${CMAKE_SOURCE_DIR}/Source/RetrospectiveBufferAccess.inl\"")
# D106: audio recording hands its blocks to Source/AudioRecordQueue.h. The audio callback copies into a
# preallocated pool and never waits; overflow, a failed write and a full disk raise one stop reason that the
# session polls (it stops and keeps what was recorded), instead of Tracktion's growing queue and warning.
file(READ "${_te_module}/playback/devices/tracktion_WaveInputDevice.cpp" waveInput)
# Publish low space from the job itself. A pending AsyncUpdater is cancelled on context destruction.
composer_replace_unique(waveInput "                            private juce::Timer,\n                            private juce::AsyncUpdater"
    "                            private juce::Timer")
composer_replace_unique(waveInput [=[            triggerAsyncUpdate();

        return jobHasFinished;
    }

    void handleAsyncUpdate() override
    {
        TransportControl::stopAllTransports (engine, false, false);
        engine.getUIBehaviour().showWarningMessage (TRANS("Recording error - disk space is getting dangerously low!"));]=]
    "            ::composer::recording::Queue::instance().raise (::composer::recording::Stop::diskFull);\n\n        return jobHasFinished;")
composer_replace_unique(waveInput "class WaveInputDeviceInstance  : public InputDeviceInstance\n{"
    "static bool composerWriteRecordedBlock (void* writer, void* thumbnail, juce::AudioBuffer<float>& block)\n{\n    const bool written = static_cast<AudioFileWriter*> (writer)->appendBuffer (block, block.getNumSamples());\n    if (written && thumbnail != nullptr)\n        static_cast<RecordingThumbnailManager::Thumbnail*> (thumbnail)->addBlock (block, 0, block.getNumSamples());\n    return written;\n}\n\nclass WaveInputDeviceInstance  : public InputDeviceInstance\n{")
composer_replace_unique(waveInput "          inputBuffer (1, 128)"
    "          inputBuffer (::composer::recording::Queue::maxChannels, 8192)")
composer_replace_unique(waveInput "        inputBuffer.setSize (channelSet.size(), numSamples);"
    "        inputBuffer.setSize (channelSet.size(), numSamples, false, false, true);")
composer_replace_unique(waveInput "              editPlaybackContext (epc), file (f)\n        {}"
    "              editPlaybackContext (epc), file (f)\n        {\n            ::composer::recording::Queue::instance().setWriteFunction (&composerWriteRecordedBlock);\n        }")
composer_replace_unique(waveInput "        void addBlockToRecord (const juce::AudioBuffer<float>& buffer, int start, int numSamples)\n        {\n            if (isWaitingToClose.load (std::memory_order_acquire))\n                return;\n\n            std::scoped_lock sl (fileWriterLock);\n\n            if (fileWriter != nullptr)\n                engine.getWaveInputRecordingThread().addBlockToRecord (*fileWriter, buffer,\n                                                                       start, numSamples, thumbnail);\n        }"
    "        void addBlockToRecord (const juce::AudioBuffer<float>& buffer, int start, int numSamples)\n        {\n            composerQueue (buffer.getArrayOfReadPointers(), buffer.getNumChannels(), start, numSamples);\n        }\n\n        void addSilenceToRecord (int numChannels, int numSamples)\n        {\n            composerQueue (nullptr, numChannels, 0, numSamples);\n        }\n\n        void composerQueue (const float* const* channels, int numChannels, int start, int numSamples)\n        {\n            if (isWaitingToClose.load (std::memory_order_acquire))\n                return;\n\n            std::unique_lock sl (fileWriterLock, std::try_to_lock);\n\n            if (! sl.owns_lock())\n            {\n                if (! isWaitingToClose.load (std::memory_order_acquire))\n                    ::composer::recording::Queue::instance().raise (::composer::recording::Stop::overflow);\n                return;\n            }\n\n            if (fileWriter != nullptr)\n                ::composer::recording::Queue::instance().push (composerWriter, fileWriter.get(), thumbnail.get(), channels, numChannels, start, numSamples);\n        }")
# F10: fileWriterLock excludes producers before drain. The context owns both the
# thumbnail and the per-file counter until the last consumer ticket is retired.
composer_replace_unique(waveInput "        std::mutex fileWriterLock;"
    "        ::composer::recording::WriterState composerWriter;\n        std::mutex fileWriterLock;")
composer_replace_unique(waveInput "                engine.getWaveInputRecordingThread().waitForWriterToFinish (*extractedFileWriter);"
    [=[            {
                auto& queue = ::composer::recording::Queue::instance();
                queue.drain();
                const auto channels = extractedFileWriter->getNumChannels();
                extractedFileWriter.reset();
                const auto available = ::composer::recording::recoverableFrames (file, 3 * channels);
                if (available != composerWriter.frames)
                    queue.raise (::composer::recording::Stop::writeFailed);
                composerWriter.frames = std::min (composerWriter.frames, available);
            }]=])
# Device teardown can reset the playhead before Stop. Never discard a nonempty prefix
# based on that clock, or let a padded reader extend a loop into unwritten frames.
composer_replace_unique(waveInput "        if (rc->punchTimes.getStart() >= context.getUnloopedPosition())"
    "        if (rc->composerWriter.frames == 0)")
composer_replace_unique(waveInput "            rc->file.deleteFile();\n            return {};"
    "            if (! rc->composerWriter.failed && ::composer::recording::Queue::instance().stopReason() == ::composer::recording::Stop::none)\n                rc->file.deleteFile();\n            return {};")
composer_replace_unique(waveInput "        return applyLastRecording (*rc, recordedFile, *clipOwner,"
    [=[        if (::composer::recording::Queue::instance().stopReason() != ::composer::recording::Stop::none
            || unloopedEndTime <= rc->punchTimes.getStart())
            unloopedEndTime = rc->punchTimes.getStart() + TimeDuration::fromSamples (rc->composerWriter.frames, rc->sampleRate);

        return applyLastRecording (*rc, recordedFile, *clipOwner,]=])
composer_replace_unique(waveInput "        auto recordedFileLength = TimeDuration::fromSeconds (recordedFile.getLength());"
    "        auto recordedFileLength = std::min (TimeDuration::fromSeconds (recordedFile.getLength()),\n                                            TimeDuration::fromSamples (rc.composerWriter.frames, rc.sampleRate));")
# Tracktion normally rejects takes of 10 ms or less and can delete the file.
# Preserve a verified short prefix when a failure cut the recording short.
composer_replace_unique(waveInput "        if (recordedFileLength <= 1ms)"
    [=[        const bool interrupted = ::composer::recording::Queue::instance().stopReason() != ::composer::recording::Stop::none;
        if (recordedFileLength <= 0s || (! interrupted && recordedFileLength <= 1ms))]=])
composer_replace_unique(waveInput "        if (newClipLen <= 0.01s)"
    "        if (! interrupted && newClipLen <= 0.01s)")
composer_replace_unique(waveInput "        if (isLooping)\n            if (! splitRecordingIntoMultipleTakes"
    "        if (isLooping && recordedFileLength > context.transport.getLoopRange().getLength())\n            if (! splitRecordingIntoMultipleTakes")
composer_replace_unique(waveInput "            endPos = juce::jlimit (rc.punchTimes.getStart() + 0.5s, loopEnd, endPos);"
    "            endPos = std::min (loopEnd, endPos);")
composer_replace_unique(waveInput "                        AudioScratchBuffer silence (inputBuffer.getNumChannels(), -adjustSamples);\n                        silence.buffer.clear();\n\n                        recordingContext->addBlockToRecord (silence.buffer, 0, silence.buffer.getNumSamples());"
    "                        recordingContext->addSilenceToRecord (inputBuffer.getNumChannels(), -adjustSamples);")
composer_replace_unique(waveInput "            const auto blockStart = context.globalStreamTimeToEditTimeUnlooped (streamTime);\n            const std::shared_lock sl (contextLock);"
    "            const auto blockStart = context.globalStreamTimeToEditTimeUnlooped (streamTime);\n            std::shared_lock sl (contextLock, std::try_to_lock);\n\n            // The message thread holds this lock only to add or remove a context: once one is writing,\n            // a block it cannot reach is lost, so the take stops there.\n            if (! sl.owns_lock())\n            {\n                if (composerWriting.load (std::memory_order_acquire))\n                    ::composer::recording::Queue::instance().raise (::composer::recording::Stop::overflow);\n                return;\n            }")
composer_replace_unique(waveInput "                        recordingContext->firstRecCallback = false;"
    "                        recordingContext->firstRecCallback = false;\n                        composerWriting.store (true, std::memory_order_release);")
composer_replace_unique(waveInput "            recContext->stopRecording();\n        }\n    }\n\n    tl::expected<Clip::Array, juce::String> stopRecording (StopRecordingParameters params) override"
    "            recContext->stopRecording();\n        }\n\n        composerWriting.store (false, std::memory_order_release);\n    }\n\n    tl::expected<Clip::Array, juce::String> stopRecording (StopRecordingParameters params) override")
composer_replace_unique(waveInput "    juce::AudioBuffer<float> inputBuffer;\n"
    "    juce::AudioBuffer<float> inputBuffer;\n    std::atomic<bool> composerWriting { false };\n")
# D127: a track feeding another track's input can deliver fewer channels than the device (mono while its bus is
# silent or its source is mono): the missing ones follow the last one instead of keeping the previous block.
composer_replace_unique(waveInput "                jassertfalse; // Is an input device getting created with more channels than the total number of device channels?"
    "                if (wi.isTrackDevice())\n                    juce::FloatVectorOperations::copy (inputBuffer.getWritePointer (channelSet.getChannelIndexForType (ci.channel)),\n                                                       allChannels[numChannels - 1], numSamples);\n                else\n                    jassertfalse; // Is an input device getting created with more channels than the total number of device channels?")
# D108: keep Tracktion's exact compensated recording origin and stream format with the checkpoint.
composer_replace_unique(waveInput "                rc->punchTimes = punchRange;"
    "                rc->punchTimes = punchRange;
                if (auto& recovery = ::composer::recording::Queue::instance().recoveryInput)
                    recovery (targetID.toString(), recordedFile, punchRange.getStart().inSeconds(), rc->sampleRate, rc->fileWriter->getNumChannels());")
composer_write_if_changed("${_te_generated}/ComposerWaveInputDevice.cpp" "${waveInput}")
composer_replace_unique(playback "#include \"playback/devices/tracktion_WaveInputDevice.cpp\""
    "#include \"${CMAKE_SOURCE_DIR}/Source/AudioRecordQueue.h\"\n#include \"${_te_generated}/ComposerWaveInputDevice.cpp\"")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_te_module}/playback/devices/tracktion_WaveInputDevice.cpp")
# The message-thread device rebuild may clear the nodes before Clef receives its
# change notification. Finish live inputs together before Tracktion discards them.
file(READ "${_te_module}/playback/tracktion_EditPlaybackContext.cpp" playbackContext)
composer_replace_unique(playbackContext "    {\n        InputDeviceInstance::StopRecordingParameters params;\n        params.discardRecordings = true;"
    [=[    if (std::any_of (waveInputs.begin(), waveInputs.end(), [] (auto* input) { return input->isRecording(); }))
    {
        ::composer::recording::Queue::instance().raise (::composer::recording::Stop::deviceChanged);
        stopRecording (getUnloopedPosition(), false);
    }
    else
    {
        InputDeviceInstance::StopRecordingParameters params;
        params.discardRecordings = true;]=])
# D137: TransportControl::performRecord calls setPosition then postPlay. If an audio block runs between
# those two calls while stopped and clears positionUpdatePending, fillNextNodeBlock advances
# referenceSampleRange by one block without re-syncing playHead, playing a block early while recording
# starts on this block. Re-arming the pending position in nextBlockStarted makes both orderings identical.
composer_replace_unique(playbackContext "        if (playPending.exchange (false, std::memory_order_acquire))\n            playHead.play();"
    "        if (playPending.exchange (false, std::memory_order_acquire))\n        {\n            const auto posSamples = playHead.getPosition();\n            playHead.play();\n            if (! positionUpdatePending.load (std::memory_order_acquire) && getSampleRate() > 0.0)\n            {\n                const auto pos = TimePosition::fromSamples (posSamples, getSampleRate());\n                if (playHead.isRollingIntoLoop())\n                    postRollInToLoop (pos.inSeconds());\n                else\n                    postPosition (pos, {});\n            }\n        }")
# Live playback asks for the real-time worker pool below; offline renders keep the ordinary one.
composer_replace_unique(playbackContext
    "getPoolCreatorFunction (static_cast<tracktion::graph::ThreadPoolStrategy> (getThreadPoolStrategy()))"
    "tracktion::graph::getLivePoolCreatorFunction ([this] { return EditPlaybackContextInternal::getAudioWorkgroupIfEnabled (editPlaybackContext.edit.engine) ? composerWorkerInterval.workgroup() : juce::AudioWorkgroup(); })")
# Its workers join a workgroup of Clef's with a deadline shorter than the device's (Source/WorkerInterval.h), told about
# every block. Declared before the player, whose threads must stop before it goes.
composer_replace_unique(playbackContext "    TracktionNodePlayer player;"
    "    ::composer::WorkerInterval composerWorkerInterval;\n    TracktionNodePlayer player;")
composer_replace_unique(playbackContext "        scratchMidiBuffer.clear();\n"
    "        scratchMidiBuffer.clear();\n        const ::composer::WorkerInterval::Block composerWorkerBlock (composerWorkerInterval, getSampleRate() > 0.0 ? 1000.0 * destNumSamples / getSampleRate() : 0.0);\n")
string(PREPEND playbackContext
    "namespace tracktion::inline graph { LockFreeMultiThreadedNodePlayer::ThreadPoolCreator getLivePoolCreatorFunction (std::function<juce::AudioWorkgroup()>); }\n\n")
# The number of workers also follows the device in use: its workgroup says how many threads it can run in parallel.
# Tracktion read it once, when the playback context was created.
composer_replace_unique(playbackContext "        player.setNumThreads (std::min (numThreads, maxNumThreads));"
    "        if (numThreads > 0)\n            maxNumThreads = EditPlaybackContextInternal::getMaxNumThreadsToUse (editPlaybackContext.edit);\n\n        player.setNumThreads (std::min (numThreads, maxNumThreads));")
composer_replace_unique(playbackContext "    const size_t maxNumThreads;" "    size_t maxNumThreads;")
composer_write_if_changed("${_te_generated}/ComposerEditPlaybackContext.cpp" "${playbackContext}")
composer_replace_unique(playback "#include \"playback/tracktion_EditPlaybackContext.cpp\""
    "#include \"${CMAKE_SOURCE_DIR}/Source/AudioRecordQueue.h\"\n#include \"${CMAKE_SOURCE_DIR}/Source/WorkerInterval.h\"\n#include \"${_te_generated}/ComposerEditPlaybackContext.cpp\"")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_te_module}/playback/tracktion_EditPlaybackContext.cpp")
# D150: an instrument track heard only through its output channels (Source/OutputChannels.h) keeps receiving its
# notes: its clip states count as played, and its MIDI gate passes, while any of those channels is played.
file(READ "${_te_module}/playback/graph/tracktion_TrackMutingNode.h" mutingHeader)
composer_replace_unique(mutingHeader "    bool shouldTrackMidiBeProcessed() const;"
    "    bool shouldTrackMidiBeProcessed() const;\n\n    /** False while the track's notes must be held back, in the block being processed. */\n    bool composerPassesNotes (bool leavingTrack) const   { return wasBeingPlayedFlag || (! leavingTrack && composerOutputsPlayed); }")
composer_replace_unique(mutingHeader "    bool wasBeingPlayedFlag = false;"
    "    std::vector<juce::ReferenceCountedObjectPtr<Track>> composerOutputs;\n    bool composerClips = false, composerOutputsPlayed = false;\n    bool wasBeingPlayedFlag = false;")
# D151: while only tracks linked to its instrument are soloed, an instrument track is heard but its own parts and live
# notes are not (Source/LinkedTracks.h, OwnNotes).
composer_replace_unique(mutingHeader "{ return wasBeingPlayedFlag || (! leavingTrack && composerOutputsPlayed); }"
    "{ return leavingTrack ? wasBeingPlayedFlag : (wasBeingPlayedFlag || composerOutputsPlayed) && composerOwnNotesPlayed; }")
composer_replace_unique(mutingHeader "    bool composerClips = false, composerOutputsPlayed = false;"
    "    std::shared_ptr<std::atomic<bool>> composerOwnNotes;\n    bool composerClips = false, composerOutputsPlayed = false, composerOwnNotesPlayed = true;")
file(READ "${_te_module}/playback/graph/tracktion_TrackMutingNode.cpp" mutingNode)
composer_replace_unique(mutingNode "    wasBeingPlayedFlag = t.shouldBePlayed();"
    "    composerClips = muteForInputsWhenRecording;\n    if (auto* composerTrack = dynamic_cast<AudioTrack*> (&t))\n        for (auto* output : ::composer::outputChannel::channelsOf (*composerTrack))\n            composerOutputs.emplace_back (output);\n\n    if (auto* composerTrack = dynamic_cast<AudioTrack*> (&t))\n        composerOwnNotes = ::composer::linkedTrack::OwnNotes::slotFor (*composerTrack);\n\n    composerOutputsPlayed = composerAnyOutputPlayed();\n    composerOwnNotesPlayed = composerOwnNotes == nullptr || composerOwnNotes->load (std::memory_order_acquire);\n    wasBeingPlayedFlag = composerClips ? (t.shouldBePlayed() || composerOutputsPlayed) && composerOwnNotesPlayed : t.shouldBePlayed();")
composer_replace_unique(mutingNode "    const bool isPlayingNow = isBeingPlayed();"
    "    composerOutputsPlayed = composerAnyOutputPlayed();\n    composerOwnNotesPlayed = composerOwnNotes == nullptr || composerOwnNotes->load (std::memory_order_acquire);\n    const bool isPlayingNow = isBeingPlayed();")
composer_replace_unique(mutingNode "    bool playing = track != nullptr ? track->shouldBePlayed() : ! edit.areAnyTracksSolo();"
    "    bool playing = track != nullptr ? (composerClips ? (track->shouldBePlayed() || composerOutputsPlayed) && composerOwnNotesPlayed : track->shouldBePlayed()) : ! edit.areAnyTracksSolo();")
composer_replace_unique(mutingHeader "    bool isBeingPlayed() const;"
    "    bool isBeingPlayed() const;\n    bool composerAnyOutputPlayed() const\n    {\n        for (auto& output : composerOutputs)\n            if (output->shouldBePlayed())\n                return true;\n\n        return false;\n    }")
composer_write_if_changed("${_te_generated}/ComposerTrackMutingNode.h" "${mutingHeader}")
composer_write_if_changed("${_te_generated}/ComposerTrackMutingNode.cpp" "${mutingNode}")
composer_replace_unique(playback "#include \"playback/graph/tracktion_TrackMutingNode.h\""
    "#include \"${CMAKE_SOURCE_DIR}/Source/LinkedTracks.h\"\n#include \"${_te_generated}/ComposerTrackMutingNode.h\"")
composer_replace_unique(playback "#include \"playback/graph/tracktion_TrackMutingNode.cpp\""
    "#include \"${_te_generated}/ComposerTrackMutingNode.cpp\"")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_te_module}/playback/graph/tracktion_TrackMutingNode.h"
    "${_te_module}/playback/graph/tracktion_TrackMutingNode.cpp")
file(WRITE "${_te_generated}/ComposerTracktionPlayback.cpp" "${playback}")
file(READ "${_te_module}/plugins/external/tracktion_ExternalPlugin.cpp" external)
composer_replace_unique(external "    static constexpr int lowChannel = 2, highChannel = 16;"
    "    static constexpr int lowChannel = 2, highChannel = 16;\n    ComposerMpeOwnership composerOwnership;")
composer_replace_unique(external "        for (auto& s : sourceAndChannel)\n            s = {};"
    "        for (auto& s : sourceAndChannel)\n            s = {};\n        composerOwnership.reset();")
composer_replace_unique(external "        sourceAndChannel[channel] = {};"
    "        sourceAndChannel[channel] = {};\n        composerOwnership.clear (channel);")
composer_replace_unique(external "                sourceAndChannel[channel] = sourceAndChannelID;\n                return;"
    "                sourceAndChannel[channel] = sourceAndChannelID;\n                composerOwnership.clear (channel);\n                composerOwnership.observe (channel, m);\n                return;")
composer_replace_unique(external "            sourceAndChannel[chan] = sourceAndChannelID;\n            lastUsed[chan] = counter;"
    "            sourceAndChannel[chan] = sourceAndChannelID;\n            composerOwnership.clear (chan);\n            composerOwnership.observe (chan, m);\n            lastUsed[chan] = counter;")
composer_replace_unique(external "            if (m.isNoteOff() || m.isAllNotesOff() || m.isResetAllControllers())"
    "            composerOwnership.observe (channel, m);\n            if (composerOwnership.mayRelease (channel, m))")
# D82: a `layout` property taken away again (the undo of a plugin's first state flush) is not a layout to apply:
# Tracktion would hand the instance an empty one.
composer_replace_unique(external "        if (isFlushingLayoutToState)\n            return;\n\n        if (auto ap = getAudioPluginInstance())\n        {\n            auto stateLayout"
    "        if (isFlushingLayoutToState || ! v.hasProperty (IDs::layout))\n            return;\n\n        if (auto ap = getAudioPluginInstance())\n        {\n            auto stateLayout")
# D150: when a plugin has changed its outputs (Source/OutputLayout.h), its cables follow and the graph is built again.
# `layout`, which Tracktion saves with the state, always says which outputs the cables were made for.
composer_replace_unique(external "    void restoreChannelLayout (ExternalPlugin& plugin)"
    "    void composerFollowOutputs (ExternalPlugin& plugin, juce::AudioPluginInstance& instance)
    {
        if (instance.getVST3Client() == nullptr || instance.getBusCount (false) < 2)
            return;

        const auto now = ::composer::outputLayout::widths (instance);
        const auto before = ::composer::outputLayout::savedWidths (plugin.state[IDs::layout]);

        if (before == now)
            return;

        if (! before.empty())
            ::composer::followOutputs (plugin, before, now);

        plugin.state.setProperty (IDs::layout, createBusesLayoutProperty (instance.getBusesLayout()), nullptr);

        if (! before.empty())
            plugin.edit.restartPlayback();
    }

    void restoreChannelLayout (ExternalPlugin& plugin)")
composer_replace_unique(external "        lastBlockSizeSamples = info.blockSizeSamples;\n"
    "        lastBlockSizeSamples = info.blockSizeSamples;\n        composerFollowOutputs (*this, *pi);\n")
composer_replace_unique(external "        if (auto pi = plugin.getAudioPluginInstance())\n        {\n            if (plugin.latencySamples != pi->getLatencySamples())"
    "        if (auto pi = plugin.getAudioPluginInstance())\n        {\n            ::composer::readOutputsAgain (plugin);\n\n            if (plugin.latencySamples != pi->getLatencySamples())")
string(APPEND external "
namespace composer
{
// Whether the plugin had changed its outputs since they were last read. Playback stops for the time it takes, as for any
// change of a plugin's buses; never while recording or rendering.
bool readOutputsAgain (tracktion::ExternalPlugin& plugin)
{
    auto* instance = plugin.getAudioPluginInstance();

    if (instance == nullptr || instance->getSampleRate() <= 0 || instance->getBlockSize() <= 0
         || plugin.edit.getTransport().isRecording() || plugin.edit.isRendering() || ! outputLayout::changed (*instance))
        return false;

    const tracktion::Edit::ScopedRenderStatus status (plugin.edit, true);
    instance->releaseResources();
    instance->prepareToPlay (instance->getSampleRate(), instance->getBlockSize());
    tracktion::engine::composerFollowOutputs (plugin, *instance);
    return true;
}
}
")
file(WRITE "${_te_generated}/ComposerExternalPlugin.cpp" "${external}")
# D59: Tracktion's plugin cache hands back a rack instance it kept after its RackType was removed and added back
# (undo and redo of a rack): that instance still holds the old RackType object, so its rack is never built and it is
# silent. A stale instance leaves the cache and a fresh one, resolving the current RackType, takes its place.
file(READ "${_te_module}/plugins/tracktion_PluginManager.cpp" pluginManager)
composer_replace_unique(pluginManager "    const juce::ScopedLock sl (lock);\n\n    if (auto f = getPluginFor (v))\n        return f;\n"
    "    const juce::ScopedLock sl (lock);\n\n    if (auto f = getPluginFor (v))\n    {\n        auto* composerRack = dynamic_cast<RackInstance*> (f.get());\n        if (composerRack == nullptr || composerRack->type == edit.getRackList().getRackTypeForID (composerRack->rackTypeID))\n            return f;\n        activePlugins.removeObject (f.get());\n    }\n")
composer_absolute_includes(pluginManager "${_te_module}/plugins")
composer_write_if_changed("${_te_generated}/ComposerPluginManager.cpp" "${pluginManager}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_te_module}/plugins/tracktion_PluginManager.cpp")
file(READ "${_te_module}/tracktion_engine_plugins.cpp" plugins)
composer_replace_unique(plugins "#include \"plugins/external/tracktion_ExternalPlugin.cpp\""
    "#include \"${CMAKE_SOURCE_DIR}/Source/TracktionMpeOwnership.h\"\n#include \"${CMAKE_SOURCE_DIR}/Source/OutputLayout.h\"\n#include \"${_te_generated}/ComposerExternalPlugin.cpp\"")
composer_replace_unique(plugins "#include \"playback/graph/tracktion_TrackMutingNode.h\""
    "#include \"${_te_generated}/ComposerTrackMutingNode.h\"") # D150: one definition in both TUs
composer_replace_unique(plugins "#include \"plugins/tracktion_PluginManager.cpp\""
    "#include \"${_te_generated}/ComposerPluginManager.cpp\"")
# D123: an ARA plugin telling the host its content changed (RePitch does it after every region update) made
# Tracktion send the same playback region properties again, which made the plugin tell it again, for ever: RePitch
# analysed without end. The regions are updated again only when what they carry (position, length, offset, speed,
# loop, names, colours) changed since the last time.
file(READ "${_te_module}/plugins/ARA/tracktion_ARAFileReader.cpp" araReader)
composer_replace_unique(araReader "    std::unique_ptr<ContentUpdater> contentUpdater;"
    "    std::unique_ptr<ContentUpdater> contentUpdater;\n    juce::String composerRegionKey;")
composer_replace_unique(araReader "            bool regionsRecreated = false;\n"
    "            bool regionsRecreated = false;\n            const auto composerKey = [this]\n            {\n                const auto pos = clip.getPosition();\n                auto* composerTrack = clip.getTrack();\n                return juce::String (pos.getStart().inSeconds(), 9) + \"|\" + juce::String (pos.getLength().inSeconds(), 9) + \"|\" + juce::String (pos.getOffset().inSeconds(), 9)\n                     + \"|\" + juce::String (clip.getSpeedRatio(), 9) + \"|\" + juce::String (clip.getLoopStart().inSeconds(), 9) + \"|\" + juce::String (clip.getLoopLength().inSeconds(), 9)\n                     + (clip.isLooping() ? \"L|\" : \"|\") + clip.getName() + \"|\" + clip.getColour().toString()\n                     + (composerTrack != nullptr ? \"|\" + composerTrack->getName() + \"|\" + composerTrack->getColour().toString() : juce::String());\n            }();\n            const bool composerRegionChanged = composerKey != composerRegionKey;\n            composerRegionKey = composerKey;\n")
composer_replace_unique(araReader "                    else\n                    {\n                        const ScopedDocumentEditor sde (*this, true);\n\n                        for (auto& pr : playbackRegionAndSource->playbackRegions)\n                            pr->updateRange();\n                    }"
    "                    else if (composerRegionChanged)\n                    {\n                        const ScopedDocumentEditor sde (*this, true);\n\n                        for (auto& pr : playbackRegionAndSource->playbackRegions)\n                            pr->updateRange();\n                    }")
# Opening a project restored every plugin's whole ARA archive once per audio part, in ARA or not: a song with 837 parts,
# 6 of them in ARA, took minutes. Only the parts in ARA have objects in the plugins' documents to restore.
composer_replace_unique(araReader "            if (c == nullptr)\n                return true;\n\n            auto audioFile = c->getAudioFile();"
    "            if (c == nullptr || ! c->isUsingARA())\n                return true;\n\n            auto audioFile = c->getAudioFile();")
# A project that moved finds its edits by the IDs saved with each part: every piece of a file names its own (only the first
# one did, the others lost their edits), and a part with saved IDs needs no search under the IDs of older versions.
composer_replace_unique(araReader "                    auto srcDedupKey = storedSourceID + \"|\" + hashString;"
    "                    auto srcDedupKey = storedSourceID + \"|\" + hashString + \"|\" + newModID;")
composer_replace_unique(araReader "                if (! seenSourceMappings.contains (srcDedupKey))\n                {\n                    seenSourceMappings.add (srcDedupKey);\n\n                    ARAClipPlayer::PersistentIDMappingGroup group;\n                    group.sourceMapping = { oldSourceID, hashString };"
    "                if (c->state.getProperty (IDs::araSourceID).toString().isEmpty() && ! seenSourceMappings.contains (srcDedupKey))\n                {\n                    seenSourceMappings.add (srcDedupKey);\n\n                    ARAClipPlayer::PersistentIDMappingGroup group;\n                    group.sourceMapping = { oldSourceID, hashString };")
composer_replace_unique(araReader "                if (c == nullptr)\n                    return true;\n\n                auto hashString = c->getAudioFile().getHashString();"
    "                if (c == nullptr || ! c->isUsingARA())\n                    return true;\n\n                auto hashString = c->getAudioFile().getHashString();")
composer_replace_unique(araReader "        jassert (file.getFile().existsAsFile());"
    "        jassert (file.getFile().existsAsFile());\n        composerAraRememberSource (clip, file);")
# The parts' persistent IDs do not change when the project moves (composerAraHash, Source/AraSourceRate.h).
composer_replace_unique(araReader "return clip.getAudioFile().getHashString();" "return composerAraID (clip);")
composer_replace_unique(araReader "HashCode newModificationID = file.getHash()" "HashCode newModificationID = composerAraHash (clip)")
composer_replace_unique(araReader "auto hashString = audioFile.getHashString();" "auto hashString = composerAraID (*c);")
composer_replace_unique(araReader "auto fileHash = audioFile.getHash();" "auto fileHash = composerAraHash (*c);")
composer_replace_unique(araReader "auto hashString = c->getAudioFile().getHashString();" "auto hashString = composerAraID (*c);")
# D124: the plugin reads the part's audio at the engine's rate: every place that names the clip's file asks
# composerAraAudioFile (Source/AraSourceRate.h), which maps it to the session's copy at that rate.
file(READ "${_te_module}/plugins/ARA/tracktion_ARAWrapperInterfaces.h" araWrapper)
string(REPLACE "audioClip.getAudioFile().getHashString()" "composerAraID (audioClip)" araWrapper "${araWrapper}")
foreach(araText araReader araWrapper)
    string(REGEX REPLACE "([A-Za-z_][A-Za-z0-9_]*)\\.getAudioFile\\(\\)" "composerAraAudioFile(\\1)" ${araText} "${${araText}}")
    string(REGEX REPLACE "([A-Za-z_][A-Za-z0-9_]*)->getAudioFile\\(\\)" "composerAraAudioFile(*\\1)" ${araText} "${${araText}}")
endforeach()
# A plugin reads its source in small blocks, some on the message thread, and each block of a file that is gone waited five
# seconds: Clef stood still for as long as the plugin kept asking. A new reader follows a project's folder that moved, and
# after one failed read the next ones do not wait until a read succeeds again.
composer_replace_unique(araWrapper "        return new NodeReader (audioFile, use64BitSamples);"
    "        return new NodeReader (composerAraReadableFile (audioFile), use64BitSamples);")
composer_replace_unique(araWrapper "channels, 0, channels, 5000);"
    "channels, 0, channels, composerReadFailed ? 0 : 5000);\n        composerReadFailed = ! ok;")
composer_replace_unique(araWrapper "    juce::AudioBuffer<float> buffer;\n    const bool use64BitSamples;"
    "    juce::AudioBuffer<float> buffer;\n    bool composerReadFailed = false;\n    const bool use64BitSamples;")
composer_write_if_changed("${_te_generated}/ComposerARAWrapperInterfaces.h" "${araWrapper}")
composer_replace_unique(araReader "#include \"tracktion_ARAWrapperInterfaces.h\""
    "#include \"${_te_generated}/ComposerARAWrapperInterfaces.h\"")
composer_replace_unique(araReader "namespace tracktion::inline engine {\n\nusing namespace ARA;"
    "#include \"${CMAKE_SOURCE_DIR}/Source/AraSourceRate.h\"\nnamespace tracktion::inline engine {\n\nusing namespace ARA;")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_te_module}/plugins/ARA/tracktion_ARAWrapperInterfaces.h")
composer_absolute_includes(araReader "${_te_module}/plugins/ARA")
composer_write_if_changed("${_te_generated}/ComposerARAFileReader.cpp" "${araReader}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_te_module}/plugins/ARA/tracktion_ARAFileReader.cpp")
composer_replace_unique(plugins "#include \"plugins/ARA/tracktion_ARAFileReader.cpp\""
    "#include \"${_te_generated}/ComposerARAFileReader.cpp\"")
file(WRITE "${_te_generated}/ComposerTracktionPlugins.cpp" "${plugins}")
file(READ "${_te_module}/model/automation/tracktion_AutomatableParameter.cpp" parameter)
# D59.4: COMPOSERMOD assignments (Source/Modulation.h) are modifier sources like Tracktion's own.
composer_replace_unique(parameter "|| v.hasType (IDs::MIDITRACKER) || v.hasType (IDs::AUTOMATIONCURVE);"
    "|| v.hasType (IDs::MIDITRACKER) || v.hasType (IDs::AUTOMATIONCURVE)\n            || v.hasType (::composer::modulation::assignmentType);")
composer_replace_unique(parameter "struct AutomatableParameter::AutomationSourceList  : private"
    "#include \"${CMAKE_SOURCE_DIR}/Source/ModulationSource.inl\"\n\nstruct AutomatableParameter::AutomationSourceList  : private")
composer_replace_unique(parameter "        if (auto mod = findModifierForID (parameter.getEdit(), EditItemID::fromProperty (v, IDs::source)))\n        {\n            if (v.isAChildOf (mod->state))"
    "        if (v.hasType (::composer::modulation::assignmentType))\n        {\n            as = new ComposerModulationSource (parameter, v);\n        }\n        else if (auto mod = findModifierForID (parameter.getEdit(), EditItemID::fromProperty (v, IDs::source)))\n        {\n            if (v.isAChildOf (mod->state))")
# D59.4: an attached value stores the parameter's base, not its modulated value, so a modulated or
# macro-mapped control saves (and reopens at) the value the user set, not a snapshot of the swing.
composer_replace_unique(parameter "    void handleAsyncUpdate() override               { value.setValue (parameter.currentValue, nullptr); }"
    "    void handleAsyncUpdate() override               { value.setValue (parameter.currentBaseValue, nullptr); }")
composer_replace_unique(parameter "    void handleAsyncUpdate() override               { value.setValue (juce::roundToInt (parameter.getCurrentValue()), nullptr); }"
    "    void handleAsyncUpdate() override               { value.setValue (juce::roundToInt (parameter.getCurrentBaseValue()), nullptr); }")
composer_replace_unique(parameter "    void handleAsyncUpdate() override                     { value.setValue (parameter.currentValue != 0.0f, nullptr); }"
    "    void handleAsyncUpdate() override                     { value.setValue (parameter.currentBaseValue != 0.0f, nullptr); }")
# D61.2: global read gates Region (clip) curves as it gates track curves, and a stopped transport
# follows a bypassed Region curve no more than a playing one.
composer_replace_unique(parameter "        if (! enabledAtCurrentStreamTime.load (std::memory_order_acquire))"
    "        if (! curveModifier.edit.getAutomationRecordManager().isReadingAutomation()\n            || ! enabledAtCurrentStreamTime.load (std::memory_order_acquire))")
composer_replace_unique(parameter "        auto curveClipRange = toTime (curveModifier.getPosition().clipRange, ts);"
    "        if (! curveModifier.edit.getAutomationRecordManager().isReadingAutomation()\n            || std::all_of (curves.begin(), curves.end(), [] (auto& c) { return c.curveInfo.curve.bypass.get(); }))\n            return false;\n\n        auto curveClipRange = toTime (curveModifier.getPosition().clipRange, ts);")
file(WRITE "${_te_generated}/ComposerAutomatableParameter.cpp" "${parameter}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_te_module}/tracktion_engine_model_1.cpp"
    "${_te_module}/model/automation/tracktion_AutomatableParameter.cpp" "${_te_module}/playback/graph/tracktion_RackNode.cpp")
file(READ "${_te_module}/model/tracks/tracktion_AudioTrack.cpp" articulationAudioTrack)
composer_replace_unique(articulationAudioTrack
    "        tracktion::mergeInMidiSequence (*mc, std::move (ms), toDuration (startTime), automationType);"
    "        if (! composer::directions::canMergeRecording (*mc, ms, startTime)) return false;\n        tracktion::mergeInMidiSequence (*mc, std::move (ms), toDuration (startTime), automationType);")
# D150: an output channel follows the mute and solo of its instrument track besides its own.
composer_replace_unique(articulationAudioTrack
    "    if (areAnyTracksSolo && isInputTrackSolo (*this))\n        return true;"
    "    // D151: a linked track follows its instrument track too, which is heard while a linked track is soloed.\n    if (const auto composerAudible = ::composer::linkedTrack::audible (*this, areAnyTracksSolo))\n        return *composerAudible;\n\n    if (areAnyTracksSolo && isInputTrackSolo (*this))\n        return true;")
composer_absolute_includes(articulationAudioTrack "${_te_module}/model/tracks")
composer_write_if_changed("${_te_generated}/ComposerArticulationAudioTrack.cpp" "${articulationAudioTrack}")
file(READ "${_te_module}/model/clips/tracktion_MidiClip.cpp" articulationMidiClip)
composer_replace_unique(articulationMidiClip
    "void MidiClip::valueTreeChildAdded (juce::ValueTree& p, juce::ValueTree& c)\n{"
    "void MidiClip::valueTreeChildAdded (juce::ValueTree& p, juce::ValueTree& c)\n{\n    if ((p == state && c.hasType (composer::directions::listType))\n        || (p.hasType (composer::directions::listType) && c.hasType (composer::directions::itemType)))\n    { clearCachedLoopSequence(); edit.restartPlayback(); }")
composer_replace_unique(articulationMidiClip
    "void MidiClip::valueTreeChildRemoved (juce::ValueTree& p, juce::ValueTree& c, int)\n{"
    "void MidiClip::valueTreeChildRemoved (juce::ValueTree& p, juce::ValueTree& c, int)\n{\n    if ((p == state && c.hasType (composer::directions::listType))\n        || (p.hasType (composer::directions::listType) && c.hasType (composer::directions::itemType)))\n    { clearCachedLoopSequence(); edit.restartPlayback(); }")
composer_replace_unique(articulationMidiClip
    "void MidiClip::valueTreePropertyChanged (juce::ValueTree& tree, const juce::Identifier& id)\n{"
    "void MidiClip::valueTreePropertyChanged (juce::ValueTree& tree, const juce::Identifier& id)\n{\n    if (tree.hasType (composer::directions::itemType)) { clearCachedLoopSequence(); edit.restartPlayback(); return; }")
composer_replace_unique(articulationMidiClip
    "void MidiClip::rescale (TimePosition pivotTimeInEdit, double factor)\n{\n    getSequence().rescale"
    "void MidiClip::rescale (TimePosition pivotTimeInEdit, double factor)\n{\n    std::optional<composer::directions::Part> composerScaled;\n    if (state.getChildWithName (composer::directions::listType).getNumChildren() > 0)\n    {\n        if (factor == 1.0) return;\n        composerScaled = composer::directions::rescaled (*this, pivotTimeInEdit, factor);\n        if (! composerScaled || composer::directions::preflight (edit, { *composerScaled }).failed()) return;\n    }\n    getSequence().rescale")
composer_replace_unique(articulationMidiClip
    "    Clip::rescale (pivotTimeInEdit, factor);"
    "    Clip::rescale (pivotTimeInEdit, factor);\n    if (composerScaled) composer::directions::write (state, composerScaled->changes, getUndoManager());")
composer_replace_unique(articulationMidiClip
    "    if (pos.getStart() > start)\n        mc.extendStart (std::max (0_tp, start - 0.1s));"
    "    if (pos.getStart() > start)\n    {\n        const auto directionsBefore = composer::directions::describe (mc);\n        mc.extendStart (std::max (0_tp, start - 0.1s));\n        if (! directionsBefore.changes.empty())\n            composer::directions::write (mc.state, composer::directions::shifted (directionsBefore.changes, directionsBefore.start - mc.getStartBeat().inBeats(), false, 0.0, 0.0), mc.getUndoManager());\n    }")
composer_absolute_includes(articulationMidiClip "${_te_module}/model/clips")
composer_write_if_changed("${_te_generated}/ComposerArticulationMidiClip.cpp" "${articulationMidiClip}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${_te_module}/model/tracks/tracktion_AudioTrack.cpp" "${_te_module}/model/clips/tracktion_MidiClip.cpp")
# D05: an audio part is locked to real time. Tracktion turns a file that names its tempo ("… 78bpm", whole bars, under a
# minute) or carries loop metadata into a part following the tempo and key, played from a stretched copy that starts late.
file(READ "${_te_module}/model/clips/tracktion_ClipOwner.cpp" clipOwner)
composer_replace_unique(clipOwner "                    if (loopInfo.getRootNote() != -1)"
    "                    if (clipState.hasType (IDs::EDITCLIP) && loopInfo.getRootNote() != -1)")
composer_replace_unique(clipOwner "                    if (loopInfo.isLoopable())"
    "                    if (clipState.hasType (IDs::EDITCLIP) && loopInfo.isLoopable())")
composer_absolute_includes(clipOwner "${_te_module}/model/clips")
composer_write_if_changed("${_te_generated}/ComposerClipOwner.cpp" "${clipOwner}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_te_module}/model/clips/tracktion_ClipOwner.cpp")
file(READ "${_te_module}/tracktion_engine_model_1.cpp" model1)
composer_replace_unique(model1 "#include \"model/clips/tracktion_ClipOwner.cpp\""
    "#include \"${_te_generated}/ComposerClipOwner.cpp\"")
composer_replace_unique(model1 "#include \"model/clips/tracktion_MidiClip.cpp\""
    "#include \"${CMAKE_SOURCE_DIR}/Source/ArticulationDirections.h\"\n#include \"${_te_generated}/ComposerArticulationMidiClip.cpp\"")
composer_replace_unique(model1 "#include \"model/automation/tracktion_AutomatableParameter.cpp\""
    "#include \"${CMAKE_SOURCE_DIR}/Source/Modulation.h\"\n#include \"${_te_generated}/ComposerAutomatableParameter.cpp\"")
file(WRITE "${_te_generated}/ComposerTracktionModel1.cpp" "${model1}")
get_target_property(sources tracktion_engine INTERFACE_SOURCES)
set(replacements)
set(replacedPlayback FALSE)
set(replacedPlugins FALSE)
set(replacedModel FALSE)
foreach(source IN LISTS sources)
    if(source MATCHES "tracktion_engine_playback\\.cpp")
        composer_replace_unique(source "${_te_module}/tracktion_engine_playback.cpp" "${_te_generated}/ComposerTracktionPlayback.cpp")
        set(replacedPlayback TRUE)
    elseif(source MATCHES "tracktion_engine_model_1\\.cpp")
        composer_replace_unique(source "${_te_module}/tracktion_engine_model_1.cpp" "${_te_generated}/ComposerTracktionModel1.cpp")
        set(replacedModel TRUE)
    elseif(source MATCHES "tracktion_engine_plugins\\.cpp")
        composer_replace_unique(source "${_te_module}/tracktion_engine_plugins.cpp" "${_te_generated}/ComposerTracktionPlugins.cpp")
        set(replacedPlugins TRUE)
    endif()
    list(APPEND replacements "${source}")
endforeach()
if(NOT replacedPlayback OR NOT replacedPlugins OR NOT replacedModel)
    message(FATAL_ERROR "D21 cannot locate Tracktion module sources")
endif()
set_property(TARGET tracktion_engine PROPERTY INTERFACE_SOURCES "${replacements}")
target_include_directories(tracktion_engine INTERFACE "${_te_module}")

# Graph player race: resetProcessQueue queued every node whose live input counter read 0. A pool thread that checked
# numNodesQueued during the previous block and dequeues only now can take a leaf queued here, process it and bring a
# downstream counter to 0 before this loop reads it; that node was then queued twice and processed twice, and its
# retain count went below zero. Queue only nodes that have no inputs; the others are queued by their last input.
file(READ "${_tg_module}/tracktion_graph/tracktion_LockFreeMultiThreadedNodePlayer.cpp" lockFreePlayer)
composer_replace_unique(lockFreePlayer
    "        if (playbackNode->numInputsToBeProcessed.load (std::memory_order_acquire) == 0)\n        {\n            jassert (! playbackNode->hasBeenQueued);"
    "        if (playbackNode->numInputs == 0)\n        {\n            jassert (! playbackNode->hasBeenQueued);")
composer_write_if_changed("${_te_generated}/ComposerLockFreeMultiThreadedNodePlayer.cpp" "${lockFreePlayer}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${_tg_module}/tracktion_graph/tracktion_LockFreeMultiThreadedNodePlayer.cpp")

# Pool threads: createThreads called tryToUpgradeCurrentThreadToRealtime on the thread that creates the pool, so the
# message thread became real-time and the workers that process the plugins did not: any busy program could hold a
# worker, and the block, past its deadline. In the pool Clef uses (the default strategy, ThreadPoolSemHybrid) each
# worker now upgrades itself, with the current block length, and only for live playback: a render runs for minutes
# without pause and must not hold every core at real-time priority.
# Those workers also join an audio workgroup, which tells macOS their deadline: without it a lightly loaded Mac keeps the
# cores slow and a block takes twice as long. The pool asks for the workgroup each time it creates its threads, as they are
# recreated whenever the device starts; Tracktion kept the first device's. Playback gives it Source/WorkerInterval.h's.
file(READ "${_tg_module}/tracktion_graph/tracktion_NodePlayerThreadPools.cpp" threadPools)
string(FIND "${threadPools}" "struct ThreadPoolSemHybrid" poolStart)
if(poolStart EQUAL -1)
    message(FATAL_ERROR "Tracktion thread pool anchor missing: ThreadPoolSemHybrid")
endif()
string(SUBSTRING "${threadPools}" 0 ${poolStart} poolsBefore)
string(SUBSTRING "${threadPools}" ${poolStart} -1 hybridPool)
composer_replace_unique(hybridPool
    "    ThreadPoolSemHybrid (LockFreeMultiThreadedNodePlayer& p)\n        : ThreadPool (p)\n"
    "    ThreadPoolSemHybrid (LockFreeMultiThreadedNodePlayer& p, std::function<juce::AudioWorkgroup()> deviceWorkgroupToUse = {})\n        : ThreadPool (p), deviceWorkgroup (std::move (deviceWorkgroupToUse)), live (deviceWorkgroup != nullptr)\n")
composer_replace_unique(hybridPool "        workgroup = workgroupToUse;" "        workgroup = live ? deviceWorkgroup() : workgroupToUse;")
composer_replace_unique(hybridPool
    "        const auto rtOpts = juce::Thread::RealtimeOptions()\n                      .withPriority (10)\n                      .withApproximateAudioProcessingTime (player.getBlockSize(), player.getSampleRate());\n\n"
    "        // Held until every worker has its ordinary priority, which would otherwise replace the real-time one.\n        const std::scoped_lock startLock (startMutex);\n\n")
composer_replace_unique(hybridPool
    "            setThreadPriority (threads.back(), 10);\n            tryToUpgradeCurrentThreadToRealtime (rtOpts);\n"
    "            setThreadPriority (threads.back(), 10);\n")
composer_replace_unique(hybridPool
    "    juce::AudioWorkgroup workgroup;\n\n    void runThread()\n    {\n"
    "    juce::AudioWorkgroup workgroup;
    const std::function<juce::AudioWorkgroup()> deviceWorkgroup;
    const bool live;
    std::mutex startMutex;

    // Follows the player's block length, which is known only after the pool is created and changes with the device.
    void updateRealtimePriority (double& appliedBlockMs)
    {
        const auto sampleRate = player.getSampleRate();
        const auto blockMs = sampleRate > 0.0 ? player.getBlockSize() * 1000.0 / sampleRate : 0.0;

        if (blockMs <= 0.0 || blockMs == appliedBlockMs)
            return;

        appliedBlockMs = blockMs;
        const auto processingMs = juce::jlimit (0.1, 50.0, blockMs * 0.5); // macOS refuses less than 50 us or more than 50 ms
        tryToUpgradeCurrentThreadToRealtime (juce::Thread::RealtimeOptions()
                                                 .withPriority (10)
                                                 .withPeriodMs (blockMs)
                                                 .withProcessingTimeMs (processingMs)
                                                 .withMaximumProcessingTimeMs (std::max (processingMs, blockMs)));
    }

    void runThread()
    {
        { const std::scoped_lock startLock (startMutex); }
        double appliedBlockMs = 0.0;

")
composer_replace_unique(hybridPool
    "            if (shouldExit())\n                return;\n\n            if (! process())"
    "            if (shouldExit())\n                return;\n\n            if (live)\n                updateRealtimePriority (appliedBlockMs);\n\n            if (! process())")
string(FIND "${hybridPool}" "LockFreeMultiThreadedNodePlayer::ThreadPoolCreator getPoolCreatorFunction" creatorStart)
if(creatorStart EQUAL -1)
    message(FATAL_ERROR "Tracktion thread pool anchor missing: getPoolCreatorFunction")
endif()
string(SUBSTRING "${hybridPool}" 0 ${creatorStart} hybridOnly)
string(SUBSTRING "${hybridPool}" ${creatorStart} -1 poolsAfter)
composer_write_if_changed("${_te_generated}/ComposerNodePlayerThreadPools.cpp"
    "${poolsBefore}${hybridOnly}// Clef: the pool of live playback, whose workers run at real-time priority in the workgroup of the device in use.
LockFreeMultiThreadedNodePlayer::ThreadPoolCreator getLivePoolCreatorFunction (std::function<juce::AudioWorkgroup()> deviceWorkgroup)
{
    return [deviceWorkgroup] (LockFreeMultiThreadedNodePlayer& p) { return std::make_unique<ThreadPoolSemHybrid<LightweightSemaphore>> (p, deviceWorkgroup); };
}

${poolsAfter}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${_tg_module}/tracktion_graph/tracktion_NodePlayerThreadPools.cpp")

# Render job lifetime: a finished or cancelled job dropped its last reference when it was not running, but it could still be
# queued, and a pool thread could pick it between that test and the deletion and run a freed job (undo while a reversed
# copy is prepared). The pool's own lock now decides: the job leaves the queue first, or, when it is running, the message
# is tried again later. A job cancelled before its start message is not queued at all: addJob would clear its stop flag.
file(READ "${_te_module}/model/export/tracktion_RenderManager.cpp" renderManager)
composer_replace_unique(renderManager
    "            engine.getRenderManager().addJobToPool (this);\n"
    "            {\n                const juce::ScopedLock sl (finishedLock);\n\n                if (! hasFinished)\n                    engine.getRenderManager().addJobToPool (this);\n            }\n\n")
composer_replace_unique(renderManager
    "            if (isRunning())\n"
    "            if (! engine.getBackgroundJobs().getPool().removeJob (this, false, 0))\n")
composer_write_if_changed("${_te_generated}/ComposerRenderManager.cpp" "${renderManager}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_te_module}/model/export/tracktion_RenderManager.cpp")

foreach(module tracktion_graph tracktion_engine)
    get_target_property(moduleSources ${module} INTERFACE_SOURCES)
    set(mirroredSources)
    foreach(source IN LISTS moduleSources)
        if(source MATCHES "\\.cpp$")
            get_filename_component(sourceDir "${source}" DIRECTORY)
            get_filename_component(sourceName "${source}" NAME)
            file(READ "${source}" tu)
            if(module STREQUAL "tracktion_engine" AND sourceName STREQUAL "tracktion_engine_model_2.cpp")
                composer_replace_unique(tu "#include \"model/tracks/tracktion_AudioTrack.cpp\""
                    "#include \"${CMAKE_SOURCE_DIR}/Source/ArticulationDirections.h\"\n#include \"${CMAKE_SOURCE_DIR}/Source/LinkedTracks.h\"\n#include \"${_te_generated}/ComposerArticulationAudioTrack.cpp\"")
                composer_replace_unique(tu "#include \"model/export/tracktion_RenderManager.cpp\""
                    "#include \"${_te_generated}/ComposerRenderManager.cpp\"")
            elseif(module STREQUAL "tracktion_graph" AND sourceName STREQUAL "tracktion_graph.cpp")
                composer_replace_unique(tu "#include \"tracktion_graph/tracktion_LockFreeMultiThreadedNodePlayer.cpp\""
                    "#include \"${_te_generated}/ComposerLockFreeMultiThreadedNodePlayer.cpp\"")
                composer_replace_unique(tu "#include \"tracktion_graph/tracktion_NodePlayerThreadPools.cpp\""
                    "#include \"${_te_generated}/ComposerNodePlayerThreadPools.cpp\"")
            endif()
            composer_replace_unique(tu "#include \"${module}.h\"" "#include <${module}/${module}.h>")
            composer_absolute_includes(tu "${TRACKTION_ENGINE_SOURCE_DIR}/modules/${module}")
            set(mirror "${_te_generated}/D63-${sourceName}")
            composer_write_if_changed("${mirror}" "${tu}")
            list(APPEND mirroredSources "${mirror}")
            if(NOT sourceDir STREQUAL _te_generated)
                set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${source}")
            endif()
        else()
            list(APPEND mirroredSources "${source}")
        endif()
    endforeach()
    if(module STREQUAL "tracktion_engine")
        list(APPEND mirroredSources "${CMAKE_SOURCE_DIR}/Source/WorkerInterval.mm")
    endif()
    set_property(TARGET ${module} PROPERTY INTERFACE_SOURCES "${mirroredSources}")
endforeach()
# D71: Signalsmith Stretch renders a stretched audio part's proxy off the audio thread. Unoptimised (Debug) it is
# several times slower than the audio it prepares, so its translation unit is always built optimised.
set_source_files_properties("${_te_generated}/D63-tracktion_engine_timestretch.cpp" PROPERTIES COMPILE_OPTIONS "-O3")
