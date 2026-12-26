#include "ProjectSession.h"
#include "ProjectPackage.h"
#include "RackPerformanceNodes.h"
#include "InputTrimPlugin.h"
#include "StereoWidthPlugin.h"
#include "ChannelMutePlugin.h"
#include "PartGainPlugin.h"

namespace te = tracktion;

// D85: DAWproject import and export. The format itself lives in DawProject.cpp; this file maps between it and
// the Clef document. Export reads the open document and never changes it; import builds a new Tracktion Edit,
// adopts it as an untitled document (the open() path), then finishes with the session's own operations.
namespace composer
{
namespace
{
const juce::Identifier importTrackID { "composerDawImportTrack" }, importDeviceID { "composerDawImportDevice" },
    takesTag { "COMPOSER_TAKES" };
constexpr double keyswitchLead = 1.0 / 64.0; // beats a flattened articulation's Sends lead the notes they set up
constexpr double keyswitchLength = 1.0 / 16.0;

#ifndef CLEF_VERSION
 #define CLEF_VERSION "0"
#endif

// ---- VST3 presets ---------------------------------------------------------------------------------------
// DAWproject stores a VST3 state as a .vstpreset file; JUCE keeps it as the two VST3 state streams in XML.
// The preset's header carries the class ID ("VST3", version, 32 ASCII hex digits, list offset).

juce::String vstPresetClassID(const juce::MemoryBlock& preset)
{
    if (preset.getSize() < 48 || std::memcmp(preset.getData(), "VST3", 4) != 0) return {};
    const auto id = juce::String(static_cast<const char*>(preset.getData()) + 8, 32);
    return id.containsOnly("0123456789abcdefABCDEF") ? id.toUpperCase() : juce::String();
}

// JUCE's deprecatedUid for a VST3 class: the hash of the TUID's sixteen (signed) bytes.
std::optional<int> vst3DeprecatedUid(const juce::String& classID)
{
    if (classID.length() != 32 || !classID.containsOnly("0123456789abcdefABCDEF")) return std::nullopt;
    juce::uint32 value = 0;
    for (int i = 0; i < 16; ++i)
    {
        const auto byte = static_cast<char>(classID.substring(i * 2, i * 2 + 2).getHexValue32());
        value = value * 31 + static_cast<juce::uint32>(static_cast<int>(byte));
    }
    return static_cast<int>(value);
}

// The Comp and Cont chunks of a .vstpreset as the JUCE VST3 state, or empty when the file is not one.
juce::MemoryBlock juceStateFromVstPreset(const juce::MemoryBlock& preset)
{
    if (vstPresetClassID(preset).isEmpty()) return {};
    juce::MemoryInputStream in(preset, false);
    in.setPosition(40);
    const auto listOffset = in.readInt64();
    if (listOffset <= 0 || listOffset + 8 > static_cast<juce::int64>(preset.getSize())) return {};
    in.setPosition(listOffset);
    char tag[4];
    if (in.read(tag, 4) != 4 || std::memcmp(tag, "List", 4) != 0) return {};
    const auto count = in.readInt();
    juce::XmlElement state("VST3PluginState");
    for (int i = 0; i < count && !in.isExhausted(); ++i)
    {
        char id[4];
        in.read(id, 4);
        const auto offset = in.readInt64(), size = in.readInt64();
        if (offset < 0 || size < 0 || offset + size > static_cast<juce::int64>(preset.getSize())) return {};
        const juce::MemoryBlock chunk(static_cast<const char*>(preset.getData()) + offset, static_cast<size_t>(size));
        if (std::memcmp(id, "Comp", 4) == 0) state.createNewChildElement("IComponent")->addTextElement(chunk.toBase64Encoding());
        else if (std::memcmp(id, "Cont", 4) == 0) state.createNewChildElement("IEditController")->addTextElement(chunk.toBase64Encoding());
    }
    if (state.getChildByName("IComponent") == nullptr) return {};
    juce::MemoryBlock result;
    juce::AudioProcessor::copyXmlToBinary(state, result);
    return result;
}

juce::String archiveName(const juce::String& name) { return juce::File::createLegalFileName(name).replaceCharacter(' ', '_'); }

double normalisedPan(double pan) { return juce::jlimit(0.0, 1.0, (pan + 1.0) / 2.0); }
}

// =============================================================================================================
// Export
// =============================================================================================================

juce::Result ProjectSession::exportDawProject(const juce::File& file, dawproject::Report& report)
{
    if (!edit) return juce::Result::fail("There is no document to export.");
    if (audioImportJob) return juce::Result::fail("Wait for the audio import to finish, or cancel it, before exporting.");
    report = {};
    auto& tempo = edit->tempoSequence;
    const auto beatsAt = [&tempo](double seconds) { return tempo.toBeats(te::TimePosition::fromSeconds(seconds)).inBeats(); };
    const auto secondsAt = [&tempo](double beats) { return tempo.toTime(te::BeatPosition::fromBeats(beats)).inSeconds(); };

    dawproject::Project project;
    project.applicationVersion = CLEF_VERSION;
    project.metadata.title = documentFile != juce::File() ? documentFile.getFileNameWithoutExtension() : juce::String("Untitled");
    project.tempoID = "tempo";
    project.timeSignatureID = "timeSignature";
    std::vector<dawproject::Embedded> embedded;

    // Tempo and meter: the first values on the transport, every change as automation.
    const auto& tempos = tempo.getTempos();
    project.tempo = tempos.isEmpty() ? 120.0 : tempos.getFirst()->getBpm();
    if (tempos.size() > 1)
    {
        dawproject::Envelope automation;
        automation.parameter = project.tempoID;
        automation.unit = "bpm";
        for (auto* t : tempos) automation.points.push_back({ t->getStartBeat().inBeats(), t->getBpm(), t->getCurve() >= 0.99f });
        project.tempoAutomation = automation;
    }
    const auto& signatures = tempo.getTimeSigs();
    if (!signatures.isEmpty())
    {
        project.numerator = signatures.getFirst()->numerator;
        project.denominator = signatures.getFirst()->denominator;
        if (signatures.size() > 1)
            for (auto* s : signatures) project.meters.push_back({ s->getStartBeat().inBeats(), s->numerator.get(), s->denominator.get() });
    }

    // Ids: every channel and parameter the document refers to.
    int nextID = 0;
    const auto newID = [&nextID](const char* prefix) { return juce::String(prefix) + juce::String(++nextID); };
    std::map<te::EditItemID, juce::String> channelIDs, trackIDs;
    const auto masterTree = masterTrackIdentity();
    const auto channels = channelTracks(*edit);
    for (auto* track : channels) { channelIDs[track->itemID] = newID("channel"); trackIDs[track->itemID] = newID("track"); }
    const auto channelIDOf = [&](const juce::ValueTree& state) -> juce::String
    {
        for (auto* track : channels) if (track->state == state) return channelIDs[track->itemID];
        return {};
    };
    const auto busTrack = [&](int bus) -> juce::ValueTree
    {
        for (const auto& b : fxBuses()) if (b.bus == bus) return b.track;
        return {};
    };

    // Articulation directions compiled once: span by part, and each Split's row order.
    std::vector<directions::Span> spans;
    const bool articulations = compiledArticulationSpans(spans).wasOk() && !spans.empty();
    std::map<juce::String, std::vector<juce::String>> splitRows; // node id -> row ids in row order
    if (articulations) for (const auto& target : directions::targets(*edit)) splitRows[target.node] = target.rows;
    const auto rowSends = [&](const directions::Span& span) -> std::optional<rackNode::ArticulationSends>
    {
        const auto rows = splitRows.find(span.node);
        if (rows == splitRows.end()) return std::nullopt;
        const auto at = std::find(rows->second.begin(), rows->second.end(), span.row);
        if (at == rows->second.end()) return std::nullopt;
        for (auto* plugin : te::getAllPlugins(*edit, false))
            if (plugin->itemID.toString() == span.node)
                if (auto* split = dynamic_cast<rackNode::ArticulationSplitNode*>(plugin))
                {
                    auto sends = split->sends(static_cast<int>(std::distance(rows->second.begin(), at)));
                    if (sends.valid) return sends;
                }
        return std::nullopt;
    };

    // ---- One channel ----
    std::map<juce::String, juce::String> embeddedFiles; // full path -> archive path
    const auto device = [&](te::ExternalPlugin& plugin, std::vector<dawproject::Parameter> parameters) -> dawproject::Device
    {
        dawproject::Device d;
        const auto& desc = plugin.desc;
        d.element = desc.pluginFormatName == "VST3" ? "Vst3Plugin" : desc.pluginFormatName == "AudioUnit" ? "AuPlugin"
                  : desc.pluginFormatName == "CLAP" ? "ClapPlugin" : desc.pluginFormatName == "VST" ? "Vst2Plugin" : "Device";
        d.id = newID("device");
        d.name = desc.name.isNotEmpty() ? desc.name : plugin.getName();
        d.vendor = desc.manufacturerName;
        d.role = plugin.isSynth() || static_cast<bool>(plugin.state.getProperty("composerInstrument")) ? "instrument" : "audioFX";
        d.enabled = plugin.isEnabled();
        d.parameters = std::move(parameters);
        auto* instance = plugin.getAudioPluginInstance();
        if (instance == nullptr)
        {
            d.loaded = false;
            report.add("Plugin state", d.name + " is not loaded here; it is listed without its settings");
            return d;
        }
        juce::MemoryBlock state;
        if (auto* vst3 = instance->getVST3Client())
        {
            state = vst3->getPreset();
            d.deviceID = vstPresetClassID(state);
            d.statePath = "plugins/" + d.id + ".vstpreset";
        }
        else
        {
            instance->getStateInformation(state);
            d.deviceID = desc.fileOrIdentifier.fromLastOccurrenceOf("/", false, false);
            d.statePath = "plugins/" + d.id + (d.element == "AuPlugin" ? ".aupreset" : ".bin");
        }
        if (state.getSize() == 0) { d.statePath = {}; report.add("Plugin state", d.name + " gave no state"); }
        else embedded.push_back({ d.statePath, {}, state });
        return d;
    };

    struct TrackAutomation { juce::String key; juce::String parameter; enum Kind { volume, pan, mute, normalised, send } kind; const te::AutomatableParameter* sendParameter = nullptr; };
    const auto channelFor = [&](te::AudioTrack& track, std::vector<TrackAutomation>& automation) -> dawproject::Channel
    {
        dawproject::Channel c;
        c.id = channelIDs[track.itemID];
        const auto role = trackRole::read(track.state);
        c.role = role == TrackRole::master ? "master" : role == TrackRole::fx ? "effect" : role == TrackRole::bus ? "submix" : "regular";
        if (role != TrackRole::master)
        {
            const auto destination = trackOutputDestination(track.state);
            c.destination = destination.isValid() ? channelIDOf(destination) : channelIDOf(masterTree);
        }
        c.volume = { newID("volume"), juce::Decibels::decibelsToGain(trackGainDb(track.state), -150.0), "linear" };
        c.volume.minimum = 0.0; c.volume.maximum = 2.0;
        c.pan = { newID("pan"), normalisedPan(trackPan(track.state)), "normalized" };
        c.pan.minimum = 0.0; c.pan.maximum = 1.0;
        c.mute.id = newID("mute");
        c.mute.value = trackMuted(track.state) ? 1.0 : 0.0;
        c.solo = trackSoloed(track.state);
        // Which automated parameters belong to which plugin, so a device declares the ones automation names.
        std::map<te::Plugin*, std::vector<dawproject::Parameter>> automatedParameters;
        std::vector<std::pair<juce::String, te::AutomatableParameter*>> pluginCurves;
        for (const auto& target : automationTargets(track.state))
        {
            if (!target.automated) continue;
            if (target.key == "channel/volume") { automation.push_back({ target.key, c.volume.id, TrackAutomation::volume }); continue; }
            if (target.key == "channel/pan") { automation.push_back({ target.key, c.pan.id, TrackAutomation::pan }); continue; }
            if (target.key == "channel/mute") { automation.push_back({ target.key, c.mute.id, TrackAutomation::mute }); continue; }
            auto* parameter = automationParameter(track.state, target.key);
            if (parameter == nullptr) continue;
            auto* owner = parameter->getPlugin();
            if (dynamic_cast<te::AuxSendPlugin*>(owner) != nullptr) { pluginCurves.push_back({ target.key, parameter }); continue; }
            if (dynamic_cast<te::ExternalPlugin*>(owner) != nullptr && parameter->paramID.containsOnly("0123456789") && parameter->paramID.isNotEmpty())
            {
                dawproject::Parameter p { newID("parameter"), parameter->getCurrentNormalisedValue(), "normalized" };
                p.minimum = 0.0; p.maximum = 1.0;
                p.parameterID = parameter->paramID.getIntValue();
                automatedParameters[owner].push_back(p);
                automation.push_back({ target.key, p.id, TrackAutomation::normalised });
                continue;
            }
            report.add("Automation", track.getName() + " " + target.name);
        }
        for (auto* plugin : track.pluginList)
        {
            if (auto* external = dynamic_cast<te::ExternalPlugin*>(plugin)) { c.devices.push_back(device(*external, automatedParameters[plugin])); continue; }
            if (dynamic_cast<te::RackInstance*>(plugin) != nullptr) { report.add("Racks and macros", track.getName() + " " + plugin->getName()); continue; }
            if (auto* trim = dynamic_cast<inputTrim::InputTrimPlugin*>(plugin))
            {
                if (std::abs(inputTrimDb(track.state)) > 0.01) report.add("Input trim", track.getName());
                juce::ignoreUnused(trim);
                continue;
            }
            if (dynamic_cast<stereoWidth::StereoWidthPlugin*>(plugin) != nullptr)
            {
                if (std::abs(trackWidth(track.state) - 1.0) > 0.001) report.add("Stereo width", track.getName());
                continue;
            }
            if (dynamic_cast<masterMono::MasterMonoPlugin*>(plugin) != nullptr) { if (masterMono()) report.add("Master mono", {}); continue; }
            if (dynamic_cast<te::VolumeAndPanPlugin*>(plugin) != nullptr || dynamic_cast<te::LevelMeterPlugin*>(plugin) != nullptr
                || dynamic_cast<te::AuxSendPlugin*>(plugin) != nullptr || dynamic_cast<te::AuxReturnPlugin*>(plugin) != nullptr
                || plugin->getPluginType().startsWith("composer"))
                continue;
            report.add("Built-in plugins", track.getName() + " " + plugin->getName());
        }
        if (trackRole::acceptsSends(trackRole::read(track.state)))
            for (const auto& s : sends(track.state))
            {
                const auto destination = busTrack(s.bus);
                if (!destination.isValid()) continue;
                dawproject::Send send;
                send.id = newID("send");
                send.destination = channelIDOf(destination);
                send.volume = { newID("sendVolume"), juce::Decibels::decibelsToGain(s.levelDb, -150.0), "linear" };
                send.volume.minimum = 0.0; send.volume.maximum = 2.0;
                send.pre = s.preFader;
                send.enabled = s.enabled;
                for (const auto& [key, parameter] : pluginCurves)
                    if (auto* plugin = dynamic_cast<te::AuxSendPlugin*>(parameter->getPlugin()); plugin != nullptr && plugin->getBusNumber() == s.bus)
                        automation.push_back({ key, send.volume.id, TrackAutomation::send, parameter });
                c.sends.push_back(send);
            }
        return c;
    };

    const auto curve = [&](const juce::ValueTree& state, const TrackAutomation& a) -> dawproject::Envelope
    {
        dawproject::Envelope envelope;
        envelope.parameter = a.parameter;
        envelope.boolean = a.kind == TrackAutomation::mute;
        envelope.unit = a.kind == TrackAutomation::volume || a.kind == TrackAutomation::send ? "linear" : "normalized";
        const auto discrete = automationTarget(state, a.key).value_or(AutomationTarget {}).discrete;
        bool bent = false;
        for (const auto& p : automationPoints(state, a.key))
        {
            double value = p.value;
            if (a.kind == TrackAutomation::volume) value = juce::Decibels::decibelsToGain(static_cast<double>(te::volumeFaderPositionToDB(static_cast<float>(p.value))), -150.0);
            else if (a.kind == TrackAutomation::send && a.sendParameter != nullptr)
                value = juce::Decibels::decibelsToGain(static_cast<double>(a.sendParameter->valueRange.convertFrom0to1(static_cast<float>(p.value))), -150.0);
            bent = bent || std::abs(p.curve) > 0.001;
            envelope.points.push_back({ p.beat, value, discrete || envelope.boolean });
        }
        if (bent) report.add("Curved automation", "written with straight segments", false);
        return envelope;
    };

    // ---- Parts ----
    const auto midiClip = [&](te::MidiClip& part, const juce::ValueTree& trackState) -> dawproject::Clip
    {
        dawproject::Clip c;
        c.name = part.getName();
        const auto start = beatsAt(part.getPosition().time.getStart().inSeconds());
        const auto end = beatsAt(part.getPosition().time.getEnd().inSeconds());
        const auto offset = part.getOffsetInBeats().inBeats();
        c.time = start;
        c.duration = end - start;
        c.enabled = !part.isMuted();
        if (part.isLooping())
        {
            c.loopStart = part.getLoopStartBeats().inBeats();
            c.loopEnd = *c.loopStart + part.getLoopLengthBeats().inBeats();
            c.playStart = *c.loopStart + offset;
        }
        else
        {
            c.playStart = offset;
            c.playStop = offset + c.duration;
        }
        const int channel = juce::jlimit(1, 16, part.getSequence().getMidiChannel().getChannelNumber()) - 1;
        const auto absolute = [&](double content) { return start + content - c.playStart; };
        // Articulation spans of this part, in content beats.
        struct Setup { double from, to; rackNode::ArticulationSends sends; };
        std::vector<Setup> setups;
        if (articulations)
            for (const auto& span : spans)
                if (span.part == part.state && span.available)
                    if (const auto sends = rowSends(span))
                        setups.push_back({ span.start - start + c.playStart, span.end - start + c.playStart, *sends });
        const auto channelAt = [&](double content)
        {
            for (const auto& s : setups) if (content >= s.from - 1.0e-9 && content < s.to - 1.0e-9 && s.sends.channel > 0) return s.sends.channel - 1;
            return channel;
        };
        for (auto* note : part.getSequence().getNotes())
        {
            dawproject::Note n;
            n.time = note->getStartBeat().inBeats();
            n.duration = note->getLengthBeats().inBeats();
            n.key = juce::jlimit(0, 127, note->getNoteNumber() + transpositionFor(trackState, absolute(n.time)));
            n.velocity = note->getVelocity() / 127.0;
            n.release = note->getNoteOffVelocity() / 127.0;
            n.channel = channelAt(n.time);
            c.notes.push_back(n);
        }
        std::map<std::tuple<int, int, int, int>, dawproject::Envelope> expression; // kind, controller, channel, key
        const auto point = [&](dawproject::Envelope::Target target, int controller, int ch, int key, double time, double value)
        {
            auto& e = expression[{ static_cast<int>(target), controller, ch, key }];
            e.target = target; e.controller = controller; e.channel = ch; e.key = key;
            e.points.push_back({ time, juce::jlimit(0.0, 1.0, value), true });
        };
        const auto loopLength = part.isLooping() ? part.getLoopLengthBeats().inBeats() : std::numeric_limits<double>::max();
        auto events = part.getSequence().exportToPlaybackMidiSequence(part, te::MidiList::TimeBase::beatsRaw, false);
        for (int e = 0; e < events.getNumEvents(); ++e)
        {
            const auto& m = events.getEventPointer(e)->message;
            if (m.isNoteOnOrOff() || m.getChannel() <= 0) continue;
            const auto time = m.getTimeStamp() + offset + (part.isLooping() ? *c.loopStart : 0.0);
            if (m.getTimeStamp() >= loopLength) continue;
            const int ch = m.getChannel() - 1;
            using T = dawproject::Envelope::Target;
            if (m.isController()) point(T::controller, m.getControllerNumber(), ch, -1, time, m.getControllerValue() / 127.0);
            else if (m.isPitchWheel()) point(T::pitchBend, -1, ch, -1, time, m.getPitchWheelValue() / 16383.0);
            else if (m.isChannelPressure()) point(T::channelPressure, -1, ch, -1, time, m.getChannelPressureValue() / 127.0);
            else if (m.isAftertouch()) point(T::polyPressure, -1, ch, m.getNoteNumber(), time, m.getAfterTouchValue() / 127.0);
            else if (m.isProgramChange()) point(T::programChange, -1, ch, -1, time, m.getProgramChangeNumber() / 127.0);
        }
        // Flattened articulations: each span's Sends just before the notes it sets up.
        for (const auto& s : setups)
        {
            const auto at = std::max(c.playStart, s.from - keyswitchLead);
            const int ch = s.sends.channel > 0 ? s.sends.channel - 1 : channel;
            using T = dawproject::Envelope::Target;
            for (int i = 0; i < s.sends.count; ++i)
            {
                const auto& entry = s.sends.entries[static_cast<size_t>(i)];
                switch (entry.kind)
                {
                    case rackNode::ArticulationSends::Entry::note:
                        c.notes.push_back({ at, keyswitchLength, s.sends.velocity / 127.0, 0.5, ch, entry.a });
                        break;
                    case rackNode::ArticulationSends::Entry::controller: point(T::controller, entry.a, ch, -1, at, entry.b / 127.0); break;
                    case rackNode::ArticulationSends::Entry::program: point(T::programChange, -1, ch, -1, at, entry.a / 127.0); break;
                    case rackNode::ArticulationSends::Entry::bankProgram:
                        point(T::controller, 0, ch, -1, at, entry.a / 127.0);
                        point(T::controller, 32, ch, -1, at, entry.b / 127.0);
                        point(T::programChange, -1, ch, -1, at, entry.c / 127.0);
                        break;
                }
            }
        }
        if (!setups.empty()) report.add("Articulations", "written as their Sends (keyswitches, CC, programs, channels) in the parts", false);
        std::stable_sort(c.notes.begin(), c.notes.end(), [](const auto& a, const auto& b) { return a.time < b.time; });
        for (auto& [key, envelope] : expression)
        {
            std::stable_sort(envelope.points.begin(), envelope.points.end(), [](const auto& a, const auto& b) { return a.time < b.time; });
            c.envelopes.push_back(std::move(envelope));
        }
        if (part.state.getChildWithName(takesTag).isValid()) report.add("Takes", "only each part's active take", false);
        return c;
    };

    const auto audioClip = [&](te::WaveAudioClip& part, const juce::String& trackName) -> std::optional<dawproject::Clip>
    {
        const auto view = audioPart(part.state);
        if (!view || view->missing || !view->file.existsAsFile()) { report.add("Audio parts", trackName + " " + part.getName() + " (file missing)"); return std::nullopt; }
        dawproject::Clip c;
        c.name = part.getName();
        c.enabled = !part.isMuted();
        c.time = beatsAt(view->startSeconds);
        c.duration = beatsAt(view->startSeconds + view->lengthSeconds) - c.time;
        // A part playing a prepared copy (warped or stretched) exports that copy: what plays is what travels.
        const bool copy = view->originalSeconds > 0;
        const double ratio = copy ? 1.0 : std::max(0.0001, view->stretch);
        const auto fileStart = view->offsetSeconds / ratio, fileEnd = (view->offsetSeconds + view->lengthSeconds) / ratio;
        te::AudioFile audio(*engine, view->file);
        const auto info = audio.getInfo();
        dawproject::AudioFile f;
        f.channels = std::max(1, info.numChannels);
        f.sampleRate = static_cast<int>(info.sampleRate > 0 ? info.sampleRate : 44100.0);
        f.duration = audio.getLength();
        auto& stored = embeddedFiles[view->file.getFullPathName()];
        if (stored.isEmpty())
        {
            stored = "audio/" + archiveName(view->file.getFileName());
            for (int n = 2; std::any_of(embeddedFiles.begin(), embeddedFiles.end(), [&](const auto& e) { return e.first != view->file.getFullPathName() && e.second == stored; }); ++n)
                stored = "audio/" + archiveName(view->file.getFileNameWithoutExtension() + " " + juce::String(n) + view->file.getFileExtension());
            embedded.push_back({ stored, view->file, {} });
        }
        f.path = stored;
        c.audio = f;
        if (std::abs(ratio - 1.0) < 1.0e-6)
        {
            c.contentTimeUnit = dawproject::TimeUnit::seconds;
            c.playStart = fileStart;
            c.playStop = fileEnd;
        }
        else
        {
            // Stretched: two warps map the part's beats onto the file's seconds.
            c.contentTimeUnit = dawproject::TimeUnit::beats;
            c.playStart = 0;
            c.warps = { { 0.0, fileStart }, { c.duration, fileEnd } };
        }
        if (view->fadeInSeconds > 0) c.fadeIn = view->fadeInSeconds;
        if (view->fadeOutSeconds > 0) c.fadeOut = view->fadeOutSeconds;
        c.fadeTimeUnit = dawproject::TimeUnit::seconds;
        if (std::abs(view->gainDb) > 0.01) report.add("Part gain", trackName + " " + part.getName());
        if (view->reversed && !copy) report.add("Reversed audio", trackName + " " + part.getName());
        if (view->warped) report.add("Warp markers", "warped parts travel as their rendered audio", false);
        return c;
    };

    // ---- Structure: channels in order, folders as tracks holding tracks ----
    std::map<juce::String, juce::ValueTree> folderBus;            // folder id -> its bus channel
    std::vector<juce::ValueTree> busOfFolder;
    for (const auto& f : folders()) if (f.hasBus()) { folderBus[f.id] = f.bus; busOfFolder.push_back(f.bus); }
    struct Item { juce::String folder; te::AudioTrack* track = nullptr; };
    std::map<juce::String, std::vector<Item>> children; // folder id ("" for the root) -> its items in order
    const auto addOnce = [&](const juce::String& parent, const Item& item)
    {
        auto& list = children[parent];
        if (item.track == nullptr && std::any_of(list.begin(), list.end(), [&](const Item& i) { return i.track == nullptr && i.folder == item.folder; })) return;
        list.push_back(item);
    };
    for (auto* track : channels)
    {
        if (std::find(busOfFolder.begin(), busOfFolder.end(), track->state) != busOfFolder.end()) continue;
        juce::StringArray chain;
        for (auto f = trackFolder(track->state); f.isNotEmpty(); f = folder(f).parent) chain.insert(0, f);
        juce::String parent;
        for (const auto& f : chain) { addOnce(parent, { f, nullptr }); parent = f; }
        addOnce(parent, { {}, track });
    }
    std::vector<std::pair<te::AudioTrack*, std::vector<TrackAutomation>>> automated;
    std::function<dawproject::Track(const Item&)> build = [&](const Item& item) -> dawproject::Track
    {
        dawproject::Track t;
        if (item.track == nullptr)
        {
            const auto info = folder(item.folder);
            t.id = newID("folder");
            t.name = info.name;
            if (info.colour.getAlpha() > 0) t.colour = dawproject::colourText(info.colour.getARGB());
            t.contentTypes = { "tracks" };
            if (const auto bus = folderBus.find(item.folder); bus != folderBus.end())
                for (auto* track : channels)
                    if (track->state == bus->second)
                    {
                        automated.push_back({ track, {} });
                        t.channel = channelFor(*track, automated.back().second);
                        t.id = trackIDs[track->itemID];
                    }
            for (const auto& child : children[item.folder]) t.children.push_back(build(child));
            return t;
        }
        auto& track = *item.track;
        t.id = trackIDs[track.itemID];
        t.name = track.getName();
        if (trackHasCustomColour(track.state)) t.colour = dawproject::colourText(trackColour(track.state).getARGB());
        t.loaded = !trackDisabled(track.state);
        const auto role = trackRole::read(track.state);
        // D150: the format has no channel that plays another track's instrument.
        if (role == TrackRole::output) report.add("Instrument output channels", track.getName() + ": mixer settings only, without its instrument's output");
        // D151: nor does it have a track that plays another track's instrument.
        if (const auto link = trackLink(track.state)) report.add("Linked MIDI tracks", track.getName() + ": its notes, without the instrument of " + link->trackName);
        if (role == TrackRole::hybrid)
        {
            bool notes = trackKind::isMidi(track.state), audio = trackKind::isAudio(track.state);
            for (auto* clip : track.getClips()) { notes = notes || dynamic_cast<te::MidiClip*>(clip) != nullptr; audio = audio || dynamic_cast<te::WaveAudioClip*>(clip) != nullptr; }
            if (notes) t.contentTypes.add("notes");
            if (audio) t.contentTypes.add("audio");
        }
        automated.push_back({ &track, {} });
        t.channel = channelFor(track, automated.back().second);
        if (!t.loaded) report.add("Disabled tracks", "exported as not loaded", false);
        return t;
    };
    for (const auto& item : children[{}]) project.structure.push_back(build(item));

    // ---- Arrangement ----
    for (auto& [track, automation] : automated)
    {
        dawproject::Lane lane;
        lane.track = trackIDs[track->itemID];
        for (auto* clip : track->getClips())
        {
            if (auto* midi = dynamic_cast<te::MidiClip*>(clip)) lane.clips.push_back(midiClip(*midi, track->state));
            else if (auto* wave = dynamic_cast<te::WaveAudioClip*>(clip)) { if (auto c = audioClip(*wave, track->getName())) lane.clips.push_back(*c); }
            else report.add("Parts", track->getName() + " " + clip->getName());
        }
        for (const auto& a : automation)
        {
            auto envelope = curve(track->state, a);
            if (envelope.points.empty())
            {
                if (hasAutomation(track->state, a.key)) report.add("Region automation", track->getName());
                continue;
            }
            lane.envelopes.push_back(std::move(envelope));
        }
        if (!lane.clips.empty() || !lane.envelopes.empty()) project.lanes.push_back(std::move(lane));
    }

    // The chord track as a MIDI track of its voicing, at the top, routed to the master.
    if (const auto chordEvents = chords(); !chordEvents.empty())
    {
        dawproject::Track t;
        t.id = newID("track");
        t.name = "Chords";
        t.contentTypes = { "notes" };
        dawproject::Channel c;
        c.id = newID("channel");
        c.destination = channelIDOf(masterTree);
        c.volume.id = newID("volume"); c.pan.id = newID("pan"); c.mute.id = newID("mute");
        t.channel = c;
        dawproject::Lane lane;
        lane.track = t.id;
        const auto voiced = chord::render(chordEvents, chordWrite);
        for (const auto& e : chordEvents)
        {
            dawproject::Clip clip;
            clip.name = chord::name(e.chord);
            clip.time = e.start;
            clip.duration = e.end - e.start;
            clip.playStop = clip.duration;
            for (const auto& n : voiced)
                if (n.start >= e.start - chord::epsilon && n.start < e.end - chord::epsilon)
                    clip.notes.push_back({ n.start - e.start, n.length, juce::jlimit(1, 127, n.velocity) / 127.0, 0.5, 0, juce::jlimit(0, 127, n.pitch) });
            lane.clips.push_back(std::move(clip));
        }
        project.structure.insert(project.structure.begin(), t);
        project.lanes.push_back(std::move(lane));
        report.add("Chord track", "written as the MIDI track Chords", false);
    }
    if (transpose::anyNonZero(transpositions())) report.add("Transposition", "applied to the exported notes", false);

    // Markers: every marker track and the arrangement sections, merged into the one list DAWproject has.
    const auto lanes = markerLanes();
    for (const auto& m : markers())
    {
        project.markers.push_back({ m.start, dawproject::TimeUnit::beats, m.name, m.colour.getAlpha() > 0 ? dawproject::colourText(m.colour.getARGB()) : juce::String() });
        if (m.range) report.add("Range markers", "only their start", false);
    }
    if (lanes.size() > 1) report.add("Marker tracks", "merged into one marker list", false);
    for (const auto& block : arrangementBlocks())
    {
        project.markers.push_back({ block.start, dawproject::TimeUnit::beats, block.name, block.colour.getAlpha() > 0 ? dawproject::colourText(block.colour.getARGB()) : juce::String() });
        report.add("Arrangement sections", "written as markers", false);
    }
    std::stable_sort(project.markers.begin(), project.markers.end(), [](const auto& a, const auto& b) { return a.time < b.time; });
    if (loopLocators() || punchRange()) report.add("Locators", {});
    juce::ignoreUnused(secondsAt);

    if (const auto written = dawproject::write(project, embedded, file); written.failed()) return written;
    return juce::Result::ok();
}

// =============================================================================================================
// Import
// =============================================================================================================

juce::Result ProjectSession::importDawProject(const juce::File& file, dawproject::Report& report)
{
    report = {};
    const auto work = recoveryDirectory().getChildFile("Work-" + juce::Uuid().toString());
    const auto media = work.getChildFile(projectPackage::audioFolder);
    const auto fail = [&work](const juce::String& reason) { work.deleteRecursively(); return juce::Result::fail(reason); };
    if (!work.createDirectory() || !media.createDirectory()) return fail("Could not prepare the imported project.");
    dawproject::Project project;
    if (const auto read = dawproject::read(file, project, media); read.failed()) return fail(read.getErrorMessage());
    for (const auto& notice : project.notices) report.add(notice, {});

    auto candidate = te::createEmptyEdit(*engine, {});
    if (!candidate) return fail("Could not create the imported project.");
    auto& tempo = candidate->tempoSequence;

    // ---- Tempo and meter ----
    const auto bpm = [](double value) { return juce::jlimit(static_cast<double>(te::TempoSetting::minBPM), static_cast<double>(te::TempoSetting::maxBPM), value); };
    tempo.getTempo(0)->setBpm(bpm(std::isfinite(project.tempo) ? project.tempo : 120.0));
    tempo.getTempo(0)->setCurve(1.0f);
    // Times in seconds read through the tempo map as it stands when they are converted.
    const auto toBeats = [&tempo](double value, dawproject::TimeUnit unit)
    { return unit == dawproject::TimeUnit::beats ? value : tempo.toBeats(te::TimePosition::fromSeconds(value)).inBeats(); };
    if (project.tempoAutomation)
    {
        auto points = project.tempoAutomation->points;
        std::stable_sort(points.begin(), points.end(), [](const auto& a, const auto& b) { return a.time < b.time; });
        for (const auto& p : points)
        {
            const auto beat = toBeats(p.time, project.tempoAutomation->timeUnit);
            if (!std::isfinite(beat) || beat < 0 || beat > 1000000) continue;
            if (beat < 1.0e-9) { tempo.getTempo(0)->setBpm(bpm(p.value)); tempo.getTempo(0)->setCurve(p.hold ? 1.0f : 0.0f); }
            else tempo.insertTempo(te::BeatPosition::fromBeats(beat), bpm(p.value), p.hold ? 1.0f : 0.0f);
        }
    }
    std::vector<meter::Change> meters { { 0, project.numerator, project.denominator } };
    for (const auto& m : project.meters)
    {
        const auto beat = std::round(toBeats(m.time, project.meterUnit));
        if (!std::isfinite(beat) || beat < 0 || beat > 1000000) continue;
        if (beat < 1.0e-9) meters.front() = { 0, m.numerator, m.denominator };
        else meters.push_back({ beat, m.numerator, m.denominator });
    }
    for (const auto& change : meters)
    {
        if (!meter::isValid(change.numerator, change.denominator)) { report.add("Time signatures", juce::String(change.numerator) + "/" + juce::String(change.denominator)); continue; }
        auto setting = change.startBeat <= 0 ? te::TimeSigSetting::Ptr(tempo.getTimeSig(0)) : tempo.insertTimeSig(te::BeatPosition::fromBeats(change.startBeat));
        if (setting == nullptr) continue;
        setting->numerator = change.numerator;
        setting->denominator = change.denominator;
    }

    // ---- Plugins: matched to the installed ones by class ID or name, their state converted ----
    auto& known = engine->getPluginManager().knownPluginList;
    const auto pluginTree = [&](const dawproject::Device& d, const juce::String& trackName) -> juce::ValueTree
    {
        const auto format = d.element == "Vst3Plugin" ? "VST3" : d.element == "AuPlugin" ? "AudioUnit" : d.element == "ClapPlugin" ? "CLAP"
                          : d.element == "Vst2Plugin" ? "VST" : "";
        if (juce::String(format).isEmpty()) { report.add("Built-in devices", trackName + " " + d.name); return {}; }
        const auto uid = d.element == "Vst3Plugin" ? vst3DeprecatedUid(d.deviceID) : std::nullopt;
        std::optional<juce::PluginDescription> found;
        for (const auto& candidateDesc : known.getTypes())
        {
            if (candidateDesc.pluginFormatName != format) continue;
            const bool byID = (uid && candidateDesc.deprecatedUid == *uid)
                || (d.element == "AuPlugin" && d.deviceID.isNotEmpty() && candidateDesc.fileOrIdentifier.endsWith(d.deviceID));
            const bool byName = candidateDesc.name.equalsIgnoreCase(d.name)
                && (d.vendor.isEmpty() || candidateDesc.manufacturerName.equalsIgnoreCase(d.vendor));
            if (byID) { found = candidateDesc; break; }
            if (byName && !found) found = candidateDesc;
        }
        if (!found)
        {
            // Not installed here: kept with its settings as a missing plugin, as when a project is opened.
            juce::PluginDescription missing;
            missing.name = missing.descriptiveName = d.name;
            missing.pluginFormatName = format;
            missing.manufacturerName = d.vendor;
            missing.isInstrument = d.role == "instrument";
            if (uid) missing.deprecatedUid = missing.uniqueId = *uid;
            if (d.element == "AuPlugin") missing.fileOrIdentifier = d.deviceID;
            found = missing;
            report.add("Plugins not installed", d.name + " (" + juce::String(format) + ") on " + trackName + ", kept as a missing plugin", false);
        }
        auto tree = te::ExternalPlugin::create(*engine, *found);
        juce::MemoryBlock state = d.element == "Vst3Plugin" ? juceStateFromVstPreset(d.state) : d.state;
        if (d.element == "Vst3Plugin" && d.state.getSize() > 0 && state.getSize() == 0) report.add("Plugin state", d.name + " (unreadable preset)");
        if (state.getSize() > 0) tree.setProperty(te::IDs::state, state.toBase64Encoding(), nullptr);
        if (!d.enabled) tree.setProperty(te::IDs::enabled, false, nullptr);
        if (d.role == "instrument") tree.setProperty("composerInstrument", true, nullptr);
        tree.setProperty(importDeviceID, d.id, nullptr);
        return tree;
    };
    const auto addDevices = [&](te::AudioTrack& track, const dawproject::Channel& channel)
    {
        int instruments = 0;
        for (const auto& d : channel.devices)
        {
            if (d.role == "noteFX") { report.add("Note effects", track.getName() + " " + d.name); continue; }
            auto tree = pluginTree(d, track.getName());
            if (!tree.isValid()) continue;
            const bool instrument = d.role == "instrument";
            if (instrument && trackRole::read(track.state) != TrackRole::hybrid) { report.add("Instruments on FX, bus or master", track.getName()); continue; }
            if (instrument && ++instruments > 1) { report.add("Second instruments", track.getName() + " " + d.name); continue; }
            int index = instrument ? 0 : track.pluginList.indexOf(track.getVolumePlugin());
            if (index < 0) index = track.pluginList.size();
            track.pluginList.insertPlugin(tree, index);
        }
    };
    const auto applyMixer = [&](te::AudioTrack& track, const dawproject::Channel& channel)
    {
        if (auto* fader = track.getVolumePlugin())
        {
            fader->setVolumeDb(static_cast<float>(juce::jlimit(faderMinimumDb, faderMaximumDb,
                juce::Decibels::gainToDecibels(dawproject::gainFromParameter(channel.volume), -100.0))));
            auto pan = channel.pan.value;
            if (channel.pan.minimum && channel.pan.maximum && *channel.pan.maximum > *channel.pan.minimum)
                pan = (pan - *channel.pan.minimum) / (*channel.pan.maximum - *channel.pan.minimum);
            fader->setPan(static_cast<float>(juce::jlimit(-1.0, 1.0, pan * 2.0 - 1.0)));
        }
        track.setMute(channel.mute.value >= 0.5);
        track.setSolo(channel.solo);
    };

    // ---- Channels of the structure ----
    struct Imported { const dawproject::Track* track; const dawproject::Track* parent; };
    std::vector<Imported> regular, routing, foldersFound;
    const dawproject::Track* master = nullptr;
    dawproject::forEachTrack(project.structure, [&](const dawproject::Track& t, const dawproject::Track* parent)
    {
        const bool isFolder = !t.children.empty() || t.contentTypes.contains("tracks");
        if (isFolder) { foldersFound.push_back({ &t, parent }); return; }
        if (!t.channel) { if (!t.contentTypes.isEmpty() && !t.contentTypes.contains("markers")) report.add("Tracks without a channel", t.name); return; }
        const auto& role = t.channel->role;
        if (role == "master") { if (master == nullptr) master = &t; else report.add("Second master channels", t.name); return; }
        if (role == "effect" || role == "submix") { routing.push_back({ &t, parent }); return; }
        if (role == "vca") { report.add("VCA channels", t.name); return; }
        regular.push_back({ &t, parent });
    });
    // A folder's own channel (a submix) becomes the folder's bus after adoption.
    const auto laneOf = [&project](const juce::String& id) -> const dawproject::Lane*
    {
        for (const auto& lane : project.lanes) if (lane.track == id) return &lane;
        return nullptr;
    };
    std::set<juce::String> lanesUsed;

    const auto importClips = [&](te::AudioTrack& track, const dawproject::Lane& lane)
    {
        for (const auto& clip : lane.clips)
        {
            const auto label = track.getName() + (clip.name.isNotEmpty() ? " " + clip.name : juce::String());
            if (!clip.unsupported.isEmpty()) report.add("Part content", label + " (" + clip.unsupported.joinIntoString(", ") + ")");
            const auto start = toBeats(clip.time, clip.timeUnit);
            const auto end = clip.timeUnit == dawproject::TimeUnit::beats ? clip.time + clip.duration
                           : tempo.toBeats(te::TimePosition::fromSeconds(clip.time + clip.duration)).inBeats();
            if (!std::isfinite(start) || !std::isfinite(end) || start < 0 || end <= start + 1.0e-6 || end > 1000000)
            { report.add("Parts with an invalid position", label); continue; }
            const auto range = tempo.toTime(te::BeatRange { te::BeatPosition::fromBeats(start), te::BeatPosition::fromBeats(end) });
            if (clip.audio)
            {
                const juce::File source(clip.audio->path);
                if (clip.audio->path.isEmpty() || !juce::File::isAbsolutePath(clip.audio->path) || !source.existsAsFile())
                { report.add("Audio files missing", label); continue; }
                auto inPackage = source.isAChildOf(media) ? source : media.getChildFile(source.getFileName());
                if (inPackage != source && !inPackage.existsAsFile() && !source.copyFileTo(inPackage)) { report.add("Audio files missing", label); continue; }
                // The file's seconds where the part starts, through warps when the part maps beats onto them.
                double offset = clip.playStart;
                if (!clip.warps.empty())
                {
                    if (clip.warps.size() > 2) report.add("Warped audio", label + " plays unwarped from its start", false);
                    const auto& a = clip.warps.front();
                    const auto& b = clip.warps.size() > 1 ? clip.warps[1] : clip.warps.front();
                    const auto rate = b.time != a.time ? (b.contentTime - a.contentTime) / (b.time - a.time) : 0.0;
                    offset = a.contentTime + (clip.playStart - a.time) * rate;
                    const auto fileSpan = (end - start) * rate, partSeconds = range.getLength().inSeconds();
                    if (fileSpan > 0 && std::abs(partSeconds / fileSpan - 1.0) > 0.005) report.add("Stretched audio", label + " plays at its own speed");
                }
                else if (clip.contentTimeUnit == dawproject::TimeUnit::beats)
                    offset = tempo.toTime(te::BeatPosition::fromBeats(start + clip.playStart)).inSeconds() - range.getStart().inSeconds();
                if (clip.loopStart || clip.loopEnd) report.add("Looped audio parts", label + " plays once");
                auto wave = track.insertWaveClip(clip.name.isNotEmpty() ? clip.name : inPackage.getFileNameWithoutExtension(), inPackage,
                                                 { range, te::TimeDuration::fromSeconds(std::max(0.0, offset)) }, false);
                if (!wave) { report.add("Audio parts", label); continue; }
                wave->state.setProperty(te::IDs::source, projectPackage::reference(inPackage.getFileName()), nullptr);
                const auto fadeSeconds = [&](double value)
                { return clip.fadeTimeUnit == dawproject::TimeUnit::seconds ? value : value * 60.0 / tempo.getBpmAt(range.getStart()); };
                if (clip.fadeIn && *clip.fadeIn > 0) wave->setFadeIn(te::TimeDuration::fromSeconds(fadeSeconds(*clip.fadeIn)));
                if (clip.fadeOut && *clip.fadeOut > 0) wave->setFadeOut(te::TimeDuration::fromSeconds(fadeSeconds(*clip.fadeOut)));
                if (!clip.enabled) wave->setMuted(true);
                continue;
            }
            if (clip.contentTimeUnit == dawproject::TimeUnit::seconds && (!clip.notes.empty() || !clip.envelopes.empty()))
            { report.add("Parts timed in seconds", label); continue; }
            // Content beats onto the part's own beats, from playStart, repeating the loop to the part's end.
            const auto length = end - start;
            const auto loopStart = clip.loopStart.value_or(0.0), loopEnd = clip.loopEnd.value_or(0.0);
            const bool looping = clip.loopStart && clip.loopEnd && loopEnd > loopStart + 1.0e-6;
            std::vector<std::pair<double, double>> passes; // (content shift, part start) for each pass through the content
            if (!looping) passes.push_back({ clip.playStart, 0.0 });
            else
            {
                double at = 0, from = clip.playStart;
                for (int guard = 0; at < length - 1.0e-9 && guard < 4096; ++guard)
                {
                    passes.push_back({ from, at });
                    at += loopEnd - from;
                    from = loopStart;
                }
                report.add("Looped parts", "written out as repeated notes", false);
            }
            const auto place = [&](double content, std::vector<double>& out)
            {
                for (size_t i = 0; i < passes.size(); ++i)
                {
                    const auto [shift, partStart] = passes[i];
                    const auto passEnd = looping ? (i + 1 < passes.size() ? passes[i + 1].second : length) : length;
                    const auto contentEnd = looping ? loopEnd : std::numeric_limits<double>::max();
                    if (content < shift - 1.0e-9 || content >= contentEnd - 1.0e-9) continue;
                    const auto t = partStart + content - shift;
                    if (t >= -1.0e-9 && t < passEnd - 1.0e-9) out.push_back(std::max(0.0, t));
                }
            };
            juce::MidiMessageSequence sequence;
            std::map<int, int> channels;
            int dropped = 0;
            for (const auto& n : clip.notes)
            {
                if (n.key < 0 || n.key > 127 || !(n.duration > 0) || !std::isfinite(n.time)) { ++dropped; continue; }
                std::vector<double> starts;
                place(n.time, starts);
                if (starts.empty()) { ++dropped; continue; }
                const int ch = juce::jlimit(0, 15, n.channel) + 1;
                ++channels[ch];
                for (const auto s : starts)
                {
                    const auto stop = std::min(s + n.duration, length);
                    if (stop <= s + 1.0e-6) { ++dropped; continue; }
                    auto on = juce::MidiMessage::noteOn(ch, n.key, static_cast<juce::uint8>(juce::jlimit(1, 127, juce::roundToInt(n.velocity * 127.0))));
                    auto off = juce::MidiMessage::noteOff(ch, n.key, static_cast<juce::uint8>(juce::jlimit(0, 127, juce::roundToInt(n.release * 127.0))));
                    on.setTimeStamp(s); off.setTimeStamp(stop);
                    sequence.addEvent(on); sequence.addEvent(off);
                }
            }
            for (const auto& e : clip.envelopes)
                for (const auto& p : e.points)
                {
                    std::vector<double> times;
                    place(p.time, times);
                    const int ch = juce::jlimit(0, 15, e.channel < 0 ? 0 : e.channel) + 1;
                    for (const auto t : times)
                    {
                        juce::MidiMessage m;
                        const auto v = juce::jlimit(0.0, 1.0, p.value);
                        using T = dawproject::Envelope::Target;
                        switch (e.target)
                        {
                            case T::controller: if (e.controller < 0 || e.controller > 127) continue;
                                m = juce::MidiMessage::controllerEvent(ch, e.controller, juce::roundToInt(v * 127.0)); break;
                            case T::pitchBend: m = juce::MidiMessage::pitchWheel(ch, juce::roundToInt(v * 16383.0)); break;
                            case T::channelPressure: m = juce::MidiMessage::channelPressureChange(ch, juce::roundToInt(v * 127.0)); break;
                            case T::polyPressure: if (e.key < 0 || e.key > 127) continue;
                                m = juce::MidiMessage::aftertouchChange(ch, e.key, juce::roundToInt(v * 127.0)); break;
                            case T::programChange: m = juce::MidiMessage::programChange(ch, juce::roundToInt(v * 127.0)); break;
                            default: report.add("Part automation", label); continue;
                        }
                        m.setTimeStamp(t);
                        sequence.addEvent(m);
                    }
                    if (!p.hold) report.add("MIDI controller ramps", "written as steps at their points", false);
                }
            if (dropped > 0) report.add("Notes outside their part or invalid", label + " (" + juce::String(dropped) + ")");
            sequence.sort();
            // Same-pitch overlaps on one channel end where the next one starts, as the part model requires.
            sequence.updateMatchedPairs();
            std::map<std::pair<int, int>, juce::MidiMessageSequence::MidiEventHolder*> sounding;
            for (int i = 0; i < sequence.getNumEvents(); ++i)
            {
                auto* event = sequence.getEventPointer(i);
                if (!event->message.isNoteOn() || event->noteOffObject == nullptr) continue;
                const auto key = std::make_pair(event->message.getChannel(), event->message.getNoteNumber());
                if (auto previous = sounding.find(key); previous != sounding.end() && previous->second->noteOffObject != nullptr
                    && previous->second->noteOffObject->message.getTimeStamp() > event->message.getTimeStamp())
                    previous->second->noteOffObject->message.setTimeStamp(event->message.getTimeStamp());
                sounding[key] = event;
            }
            sequence.sort();
            sequence.updateMatchedPairs();
            for (int i = sequence.getNumEvents(); --i >= 0;) // overlaps cut down to nothing go
                if (auto* event = sequence.getEventPointer(i); event->message.isNoteOn() && event->noteOffObject != nullptr
                    && event->noteOffObject->message.getTimeStamp() <= event->message.getTimeStamp() + 1.0e-6)
                    sequence.deleteEvent(i, true);
            auto part = te::insertMIDIClip(track, clip.name.isNotEmpty() ? clip.name : track.getName(), range);
            if (!part) { report.add("Parts", label); continue; }
            if (!channels.empty())
            {
                const auto main = std::max_element(channels.begin(), channels.end(), [](const auto& a, const auto& b) { return a.second < b.second; })->first;
                part->getSequence().setMidiChannel(te::MidiChannel(static_cast<uint8_t>(main)));
                if (channels.size() > 1) report.add("Notes on several MIDI channels", label + " plays on channel " + juce::String(main), false);
            }
            part->getSequence().importMidiSequence(sequence, nullptr, te::TimePosition(), nullptr);
            if (!clip.enabled) part->setMuted(true);
        }
    };

    for (const auto& item : regular)
    {
        const auto& t = *item.track;
        candidate->ensureNumberOfAudioTracks(te::getAudioTracks(*candidate).size() + 1);
        auto* track = te::getAudioTracks(*candidate).getLast();
        track->setName(t.name.isNotEmpty() ? t.name : "Track");
        if (const auto colour = dawproject::parseColour(t.colour)) track->setColour(juce::Colour(*colour));
        const auto* lane = laneOf(t.id);
        bool audio = t.contentTypes.contains("audio") && !t.contentTypes.contains("notes");
        if (lane != nullptr && t.contentTypes.isEmpty())
            audio = std::all_of(lane->clips.begin(), lane->clips.end(), [](const auto& c) { return c.audio.has_value(); }) && !lane->clips.empty();
        track->state.setProperty(trackKind::property, audio ? trackKind::audioValue : trackKind::midiValue, nullptr);
        track->state.setProperty(importTrackID, t.id, nullptr);
        applyMixer(*track, *t.channel);
        addDevices(*track, *t.channel);
        if (lane != nullptr) { importClips(*track, *lane); lanesUsed.insert(t.id); }
        if (!t.loaded) report.add("Tracks not loaded in the source", t.name + " imported enabled", false);
    }
    for (const auto& lane : project.lanes)
        if (lanesUsed.count(lane.track) == 0 && !lane.clips.empty()) report.add("Parts on tracks Clef cannot hold them on", lane.track);

    candidate->state.setProperty("composerSchemaVersion", 3, nullptr);
    candidate->getUndoManager().clearUndoHistory();
    // Adopted exactly like an opened document: master, routes, track kinds, markers and recovery are set up.
    if (const auto adopted = adoptOpened(std::move(candidate), work, {}, true); adopted.failed()) return fail(adopted.getErrorMessage());

    // ---- Finishing on the adopted document with the session's own operations ----
    std::map<juce::String, juce::ValueTree> channelByID; // DAWproject channel id -> Clef channel
    std::map<juce::String, juce::ValueTree> trackByID;   // DAWproject track id -> Clef channel
    for (auto* track : channelTracks(*edit))
        if (const auto id = track->state[importTrackID].toString(); id.isNotEmpty())
            for (const auto& item : regular)
                if (item.track->id == id) { trackByID[id] = track->state; channelByID[item.track->channel->id] = track->state; }
    if (master != nullptr)
        if (auto* track = resolveTrack(masterTrackIdentity()))
        {
            applyMixer(*track, *master->channel);
            addDevices(*track, *master->channel);
            channelByID[master->channel->id] = track->state;
            trackByID[master->id] = track->state;
        }
    for (const auto& item : routing)
    {
        const auto& t = *item.track;
        auto* track = insertRoutingChannel(t.name.isNotEmpty() ? t.name : nextChannelName(t.channel->role == "effect" ? TrackRole::fx : TrackRole::bus),
                                           t.channel->role == "effect" ? TrackRole::fx : TrackRole::bus,
                                           dawproject::parseColour(t.colour) ? juce::Colour(*dawproject::parseColour(t.colour)) : juce::Colour());
        if (track == nullptr) { report.add("Channels", t.name); continue; }
        applyMixer(*track, *t.channel);
        addDevices(*track, *t.channel);
        channelByID[t.channel->id] = track->state;
        trackByID[t.id] = track->state;
        if (const auto* lane = laneOf(t.id); lane != nullptr && !lane->clips.empty()) report.add("Parts on FX or bus channels", t.name);
    }
    // Folders: members are the imported channels below them; a folder with its own channel becomes a bus folder.
    std::map<const dawproject::Track*, juce::String> folderIDs;
    for (const auto& item : foldersFound)
    {
        std::vector<juce::ValueTree> members;
        for (const auto& child : item.track->children)
            if (const auto found = trackByID.find(child.id); found != trackByID.end()) members.push_back(found->second);
        const auto before = folders();
        if (createFolder(item.track->name.isNotEmpty() ? item.track->name : juce::String("Folder"), members).failed()) { report.add("Folders", item.track->name); continue; }
        for (const auto& f : folders())
            if (std::none_of(before.begin(), before.end(), [&](const FolderInfo& b) { return b.id == f.id; })) folderIDs[item.track] = f.id;
        const auto id = folderIDs[item.track];
        if (id.isEmpty()) continue;
        if (const auto colour = dawproject::parseColour(item.track->colour)) setFolderColour(id, juce::Colour(*colour));
        if (item.parent != nullptr)
            if (const auto parent = folderIDs.find(item.parent); parent != folderIDs.end()) setFolderParent(id, parent->second);
        if (item.track->channel)
        {
            if (convertFolderToBus(id).failed()) { report.add("Folder channels", item.track->name); continue; }
            if (const auto bus = folder(id).bus; bus.isValid())
                if (auto* track = resolveTrack(bus))
                {
                    applyMixer(*track, *item.track->channel);
                    addDevices(*track, *item.track->channel);
                    channelByID[item.track->channel->id] = bus;
                    trackByID[item.track->id] = bus;
                }
        }
    }
    // Outputs and sends, now that every destination exists.
    std::vector<std::pair<const dawproject::Channel*, juce::ValueTree>> sources;
    dawproject::forEachTrack(project.structure, [&](const dawproject::Track& t, const dawproject::Track*)
    {
        if (t.channel) if (const auto found = channelByID.find(t.channel->id); found != channelByID.end()) sources.push_back({ &*t.channel, found->second });
    });
    const auto masterID = master != nullptr ? master->channel->id : juce::String();
    for (const auto& [channel, state] : sources)
    {
        if (channel->destination.isNotEmpty() && channel->destination != masterID)
        {
            const auto destination = channelByID.find(channel->destination);
            if (destination == channelByID.end() || trackRole::read(destination->second) != TrackRole::bus) report.add("Outputs", channel->id);
            else if (trackOutputDestination(state) != destination->second && setTrackOutput(state, destination->second).failed())
                report.add("Outputs", resolveTrack(state) != nullptr ? resolveTrack(state)->getName() : channel->id);
        }
        for (const auto& send : channel->sends)
        {
            const auto destination = channelByID.find(send.destination);
            const auto buses = fxBuses();
            const auto bus = destination == channelByID.end() ? buses.end()
                : std::find_if(buses.begin(), buses.end(), [&](const FxBus& b) { return b.track == destination->second; });
            if (bus == buses.end()) { report.add("Sends", send.destination); continue; }
            const auto db = juce::jlimit(faderMinimumDb, faderMaximumDb, juce::Decibels::gainToDecibels(dawproject::gainFromParameter(send.volume), -100.0));
            if (setSend(state, bus->bus, send.enabled, db, send.pre).failed()) report.add("Sends", send.destination);
        }
    }
    // Markers on one marker track.
    if (!project.markers.empty())
    {
        juce::String lane;
        addMarkerLane("Markers", &lane);
        for (const auto& m : project.markers)
        {
            const auto beat = toBeats(m.time, m.timeUnit);
            int id = 0;
            if (!std::isfinite(beat) || beat < 0 || addMarker(lane, beat, beat, false, &id).failed()) { report.add("Markers", m.name); continue; }
            if (auto existing = markerById(id))
            {
                auto changed = *existing;
                changed.name = m.name;
                if (const auto colour = dawproject::parseColour(m.colour)) changed.colour = juce::Colour(*colour);
                updateMarker(id, changed, "Import marker");
            }
        }
    }
    // Track automation: channel volume, pan and mute, and plugin parameters by their number.
    for (const auto& lane : project.lanes)
    {
        const auto owner = trackByID.find(lane.track);
        for (const auto& envelope : lane.envelopes)
        {
            if (envelope.target != dawproject::Envelope::Target::parameter || owner == trackByID.end()) { report.add("Track MIDI automation", lane.track); continue; }
            const dawproject::Channel* channel = nullptr;
            dawproject::forEachTrack(project.structure, [&](const dawproject::Track& t, const dawproject::Track*) { if (t.id == lane.track && t.channel) channel = &*t.channel; });
            if (channel == nullptr) continue;
            juce::String key;
            const dawproject::Parameter* definition = nullptr;
            enum { volume, pan, mute, plain } kind = plain;
            if (envelope.parameter == channel->volume.id) { key = "channel/volume"; kind = volume; definition = &channel->volume; }
            else if (envelope.parameter == channel->pan.id) { key = "channel/pan"; kind = pan; definition = &channel->pan; }
            else if (envelope.parameter == channel->mute.id) { key = "channel/mute"; kind = mute; definition = &channel->mute; }
            else
                for (const auto& d : channel->devices)
                    for (const auto& p : d.parameters)
                        if (p.id == envelope.parameter && p.parameterID >= 0)
                            if (auto* track = resolveTrack(owner->second))
                                for (auto* plugin : track->pluginList)
                                    if (plugin->state[importDeviceID].toString() == d.id)
                                        if (auto parameter = plugin->getAutomatableParameterByID(juce::String(p.parameterID)))
                                        { key = plugin->itemID.toString() + "/" + parameter->paramID; definition = &p; }
            if (key.isEmpty()) { report.add("Automation", envelope.parameter); continue; }
            std::vector<AutomationPoint> points;
            for (const auto& p : envelope.points)
            {
                double value = p.value;
                if (kind == volume)
                    value = te::decibelsToVolumeFaderPosition(static_cast<float>(juce::Decibels::gainToDecibels(
                        dawproject::gainFromParameter({ {}, value, envelope.unit }), -100.0)));
                else if (kind != mute && envelope.unit != "normalized" && definition != nullptr && definition->minimum && definition->maximum
                         && *definition->maximum > *definition->minimum)
                    value = (value - *definition->minimum) / (*definition->maximum - *definition->minimum);
                const auto beat = toBeats(p.time, envelope.timeUnit);
                if (std::isfinite(beat) && beat >= 0) points.push_back({ beat, juce::jlimit(0.0, 1.0, value), 0.0 });
            }
            if (setAutomationPoints(owner->second, key, points, "Import automation").failed()) report.add("Automation", envelope.parameter);
        }
    }
    for (auto* track : channelTracks(*edit))
    {
        track->state.removeProperty(importTrackID, nullptr);
        for (auto* plugin : track->pluginList) plugin->state.removeProperty(importDeviceID, nullptr);
    }
    edit->getUndoManager().clearUndoHistory();
    modified = true;
    reconcileRouting();
    return juce::Result::ok();
}
}
