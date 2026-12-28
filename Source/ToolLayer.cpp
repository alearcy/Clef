#include "ToolLayer.h"
#include "ChordVoicing.h"
#include "PresetLibrary.h"
#include "ProjectTemplates.h"

namespace te = tracktion::engine;

namespace composer
{
namespace
{
struct Fail { juce::String message; };

void check(const juce::Result& result) { if (result.failed()) throw Fail { result.getErrorMessage() }; }

// ---- JSON ----------------------------------------------------------------------------------------

using Fields = std::initializer_list<std::pair<const char*, juce::var>>;
juce::var object(Fields fields = {})
{
    auto* result = new juce::DynamicObject();
    for (const auto& [name, value] : fields) result->setProperty(name, value);
    return juce::var(result);
}
void set(juce::var& target, const char* name, const juce::var& value) { target.getDynamicObject()->setProperty(name, value); }
juce::var list() { return juce::var(juce::Array<juce::var>()); }

bool has(const juce::var& a, const char* name) { return a.hasProperty(name) && !a[name].isVoid(); }
juce::var need(const juce::var& a, const char* name)
{
    if (!has(a, name)) throw Fail { "Missing argument: " + juce::String(name) + "." };
    return a[name];
}
juce::String text(const juce::var& a, const char* name) { return need(a, name).toString(); }
double number(const juce::var& value, const char* name)
{
    if (!(value.isInt() || value.isInt64() || value.isDouble()) || !std::isfinite(static_cast<double>(value)))
        throw Fail { juce::String(name) + " must be a number." };
    return static_cast<double>(value);
}
double number(const juce::var& a, const char* name, std::optional<double> fallback)
{
    if (!has(a, name) && fallback) return *fallback;
    return number(need(a, name), name);
}
int integer(const juce::var& a, const char* name, std::optional<int> fallback = std::nullopt)
{
    return juce::roundToInt(number(a, name, fallback ? std::optional<double>(*fallback) : std::nullopt));
}
bool flag(const juce::var& a, const char* name, bool fallback) { return has(a, name) ? static_cast<bool>(a[name]) : fallback; }
juce::Array<juce::var> array(const juce::var& a, const char* name)
{
    const auto value = need(a, name);
    if (!value.isArray() || value.getArray()->isEmpty()) throw Fail { juce::String(name) + " must be a non-empty list." };
    return *value.getArray();
}

juce::String counted(size_t count, const char* noun)
{
    return juce::String(static_cast<int>(count)) + " " + noun + (count == 1 ? "" : "s");
}

// ---- Schemas -------------------------------------------------------------------------------------

// "name:type!" per property: s string, n number, i integer, b boolean, a array, p position; "!" required.
juce::var schema(std::initializer_list<const char*> properties)
{
    auto fields = object();
    auto required = list();
    for (const auto* entry : properties)
    {
        const juce::String spec(entry);
        const auto name = spec.upToFirstOccurrenceOf(":", false, false);
        auto rest = spec.fromFirstOccurrenceOf(":", false, false);
        const auto description = rest.fromFirstOccurrenceOf(" ", false, false);
        rest = rest.upToFirstOccurrenceOf(" ", false, false);
        if (rest.endsWithChar('!')) { required.append(name); rest = rest.dropLastCharacters(1); }
        auto property = object();
        if (rest == "p") set(property, "description", "Position: \"bar.beat.tick\" (1-based, e.g. \"3.1\") or seconds as a number.");
        else set(property, "type", rest == "s" ? "string" : rest == "n" ? "number" : rest == "i" ? "integer" : rest == "b" ? "boolean" : "array");
        if (description.isNotEmpty()) set(property, "description", description);
        fields.getDynamicObject()->setProperty(name, property);
    }
    return object({ { "type", "object" }, { "properties", fields }, { "required", required } });
}

// ---- Model lookups -------------------------------------------------------------------------------

juce::String idOf(const juce::ValueTree& state) { return state[te::IDs::id].toString(); }

std::vector<juce::ValueTree> allTracks(const ProjectSession& session)
{
    std::vector<juce::ValueTree> result;
    const auto count = session.trackNames().size();
    for (int i = 0; i < count; ++i) result.push_back(session.trackIdentity(i));
    return result;
}
juce::ValueTree track(const ProjectSession& session, const juce::String& id)
{
    for (const auto& identity : allTracks(session)) if (idOf(identity) == id) return identity;
    throw Fail { "No track with id " + id + ". Use get_tracks." };
}
std::vector<juce::ValueTree> tracks(const ProjectSession& session, const juce::var& a, const char* name)
{
    std::vector<juce::ValueTree> result;
    for (const auto& id : array(a, name)) result.push_back(track(session, id.toString()));
    return result;
}
int indexOfTrack(const ProjectSession& session, const juce::ValueTree& identity)
{
    const auto all = allTracks(session);
    return static_cast<int>(std::find(all.begin(), all.end(), identity) - all.begin());
}
PartInfo part(const ProjectSession& session, const juce::String& id)
{
    for (const auto& info : session.parts()) if (idOf(info.identity) == id) return info;
    throw Fail { "No part with id " + id + ". Use get_parts." };
}
PartInfo midiPart(const ProjectSession& session, const juce::var& a)
{
    const auto info = part(session, text(a, "part"));
    if (info.audio) throw Fail { info.name + " is an audio part." };
    return info;
}
ProjectSession::FolderInfo folder(const ProjectSession& session, const juce::String& id)
{
    for (const auto& info : session.folders()) if (info.id == id) return info;
    throw Fail { "No folder with id " + id + ". Use get_tracks." };
}
juce::PluginDescription plugin(const ProjectSession& session, const juce::String& id)
{
    for (const auto& source : { session.effects(), session.instruments() })
        for (const auto& description : source)
            if (description.createIdentifierString() == id || description.name.equalsIgnoreCase(id)) return description;
    throw Fail { "\"" + id + "\" is not installed. Use list_plugins." };
}
ProjectSession::Rack rackOf(const ProjectSession& session, const juce::String& id)
{
    if (auto rack = session.rack(id)) return *rack;
    throw Fail { "No rack with id " + id + ". Use get_racks." };
}
juce::String roleName(const ProjectSession& session, const juce::ValueTree& identity)
{
    switch (session.role(identity))
    {
        case ProjectSession::TrackRole::fx: return "fx";
        case ProjectSession::TrackRole::bus: return "bus";
        case ProjectSession::TrackRole::master: return "master";
        case ProjectSession::TrackRole::output: return "instrument output";
        case ProjectSession::TrackRole::hybrid: break;
    }
    return session.canAcceptMidiParts(identity) ? "midi" : "audio";
}
juce::Colour colourFrom(const juce::String& hex)
{
    const auto digits = hex.trimCharactersAtStart("#");
    if (digits.length() != 6 || !digits.containsOnly("0123456789abcdefABCDEF")) throw Fail { "A colour is \"#rrggbb\"." };
    return juce::Colour(static_cast<juce::uint32>(0xff000000u | static_cast<juce::uint32>(digits.getHexValue32())));
}

// ---- Positions -----------------------------------------------------------------------------------

double beatAt(const ProjectSession& session, const juce::var& value, const char* name)
{
    if (value.isString())
    {
        if (const auto beat = session.parsePosition(timecode::Format::bars, value.toString())) return *beat;
        throw Fail { juce::String(name) + ": \"" + value.toString() + "\" is not a bar.beat.tick position." };
    }
    return session.beatAtSeconds(std::max(0.0, number(value, name)));
}
double position(const ProjectSession& session, const juce::var& a, const char* name) { return beatAt(session, need(a, name), name); }
double position(const ProjectSession& session, const juce::var& a, const char* name, double fallback)
{
    return has(a, name) ? position(session, a, name) : fallback;
}
juce::String at(const ProjectSession& session, double beat) { return session.formatPosition(timecode::Format::bars, beat); }

// ---- Reading -------------------------------------------------------------------------------------

juce::var partJson(const ProjectSession& session, const PartInfo& info)
{
    return object({ { "id", idOf(info.identity) }, { "name", info.name }, { "track", idOf(session.trackIdentity(info.track)) },
                    { "start", at(session, info.start) }, { "end", at(session, info.start + info.length) },
                    { "length_beats", info.length }, { "audio", info.audio }, { "muted", info.muted } });
}
juce::var trackJson(const ProjectSession& session, const juce::ValueTree& identity)
{
    return object({ { "id", idOf(identity) }, { "name", session.trackName(identity) }, { "type", roleName(session, identity) },
                    { "folder", session.trackFolder(identity) }, { "instrument", session.instrumentName(identity) == "None" ? juce::String() : session.instrumentName(identity) } });
}
juce::var mixerJson(const ProjectSession& session, const juce::ValueTree& identity)
{
    auto sends = list();
    for (const auto& send : session.sends(identity))
        sends.append(object({ { "destination", send.destination }, { "level_db", send.levelDb }, { "enabled", send.enabled }, { "pre_fader", send.preFader } }));
    const auto output = session.trackOutputDestination(identity);
    return object({ { "id", idOf(identity) }, { "name", session.trackName(identity) }, { "volume_db", session.trackGainDb(identity) },
                    { "pan", session.trackPan(identity) }, { "mute", session.trackMuted(identity) }, { "solo", session.trackSoloed(identity) },
                    { "output", output.isValid() ? juce::var(idOf(output)) : juce::var("master") }, { "sends", sends } });
}
juce::var rackJson(const ProjectSession::Rack& rack)
{
    auto nodes = list(), cables = list();
    for (const auto& node : rack.nodes)
        nodes.append(object({ { "id", node.id }, { "name", node.name }, { "plugin", node.plugin }, { "bypassed", node.bypassed } }));
    for (const auto& cable : rack.cables)
        cables.append(object({ { "from", cable.source }, { "to", cable.dest }, { "midi", cable.midi } }));
    return object({ { "id", rack.id }, { "name", rack.name }, { "instrument", rack.instrument }, { "nodes", nodes }, { "cables", cables } });
}

// ---- Rack series ---------------------------------------------------------------------------------

// The index of a node's first audio pin on that side; Rack In and Rack Out keep theirs at 1 (0 is MIDI).
int audioPin(const ProjectSession::Rack& rack, const juce::String& node, bool output)
{
    if (node == ProjectSession::rackInput || node == ProjectSession::rackOutput) return 1;
    for (const auto& candidate : rack.nodes)
        if (candidate.id == node)
        {
            const auto& pins = output ? candidate.outputs : candidate.inputs;
            for (size_t i = 0; i < pins.size(); ++i)
                if (!pins[i].midi && !pins[i].sidechain) return static_cast<int>(i);
        }
    throw Fail { "That rack node has no audio pin to wire in series." };
}
ProjectSession::RackCable cable(const ProjectSession::Rack& rack, const juce::String& from, const juce::String& to)
{
    return { from, audioPin(rack, from, true), to, audioPin(rack, to, false), false };
}
// Puts `node`, which has no audio cable, between whatever feeds `before` and `before`.
void splice(ProjectSession& session, const juce::String& rackID, const juce::String& node, const juce::String& before)
{
    auto rack = rackOf(session, rackID);
    std::vector<ProjectSession::RackCable> feeding;
    for (const auto& existing : rack.cables)
        if (!existing.midi && existing.dest == before && existing.source != node) feeding.push_back(existing);
    if (!feeding.empty()) check(session.disconnectRack(rackID, feeding));
    for (const auto& existing : feeding) check(session.connectRack(rackID, cable(rack, existing.source, node)));
    // A new rack has no cables: the series starts at its In.
    if (feeding.empty()) check(session.connectRack(rackID, cable(rack, ProjectSession::rackInput, node)));
    check(session.connectRack(rackID, cable(rack, node, before)));
}
// Takes `node` out of the audio path, joining its sources to its destinations.
void unsplice(ProjectSession& session, const juce::String& rackID, const juce::String& node)
{
    const auto rack = rackOf(session, rackID);
    std::vector<ProjectSession::RackCable> touching;
    juce::StringArray sources, destinations;
    for (const auto& existing : rack.cables)
        if (!existing.midi && (existing.source == node || existing.dest == node))
        {
            touching.push_back(existing);
            if (existing.dest == node) sources.addIfNotAlreadyThere(existing.source);
            else destinations.addIfNotAlreadyThere(existing.dest);
        }
    if (!touching.empty()) check(session.disconnectRack(rackID, touching));
    for (const auto& from : sources)
        for (const auto& to : destinations)
            if (const auto joined = cable(rack, from, to); session.canConnectRack(rackID, joined))
                check(session.connectRack(rackID, joined));
}
}

// ---- Tools ---------------------------------------------------------------------------------------

struct ToolLayer::Call
{
    juce::String name, source;
    juce::var a;
    juce::File folder; // chosen in the file question
};

namespace
{
using Definition = ToolLayer::Definition;
std::vector<Definition> makeDefinitions()
{
    return {
        { "get_project", "Read project", "Tempo, meter, markers, chords, length, selection and playhead.", schema({}) },
        { "get_tracks", "Read tracks", "Every track and folder with its id.", schema({}) },
        { "get_parts", "Read parts", "The parts of a track, or of all tracks.", schema({ "track:s" }) },
        { "get_part", "Read part", "Notes and controllers of a MIDI part, optionally between two positions, and the chords over it.",
          schema({ "part:s!", "from:p", "to:p", "controller:i MIDI CC number to read" }) },
        { "get_mixer", "Read mixer", "Volume, pan, mute, solo, output and sends of every track.", schema({}) },
        { "get_automation", "Read automation", "The automatable parameters of a track; with parameter, its points (values 0..1).",
          schema({ "track:s!", "parameter:s" }) },
        { "get_racks", "Read FX racks", "The racks of a track with their nodes; with node, its parameters.", schema({ "track:s!", "rack:s", "node:s" }) },
        { "list_plugins", "List plugins", "Installed instruments and effects.", schema({}) },
        { "list_commands", "List commands", "The app's commands and whether each is available now.", schema({ "query:s" }) },
        { "run_command", "Run command", "Run an app command by its exact name from list_commands.", schema({ "command:s!" }) },
        { "create_tracks", "Add tracks", "Create tracks of one type.",
          schema({ "type:s! midi, audio, fx or bus", "name:s", "count:i", "colour:s #rrggbb", "folder:s existing folder id to place them in" }) },
        { "create_folder", "New folder", "Create a folder holding the given tracks.", schema({ "name:s!", "tracks:a! track ids" }) },
        { "rename", "Rename", "Rename a track, folder or part.", schema({ "name:s!", "track:s", "folder:s", "part:s" }) },
        { "set_colour", "Set colour", "Colour a track or folder.", schema({ "colour:s! #rrggbb", "track:s", "folder:s" }) },
        { "move_to_folder", "Move to folder", "Move tracks into a folder; without folder, out of it.", schema({ "tracks:a! track ids", "folder:s" }) },
        { "folder_to_bus", "Folder to bus", "Give a folder a bus channel (needed for an FX rack on a folder). Returns the bus track.", schema({ "folder:s!" }) },
        { "delete_tracks", "Delete tracks", "Delete tracks. The composer is asked first.", schema({ "tracks:a! track ids" }) },
        { "load_instrument", "Load instrument", "Load an installed instrument on a MIDI track. Replacing one asks the composer first.",
          schema({ "track:s!", "plugin:s! id or name from list_plugins" }) },
        { "create_part", "New part", "Create an empty MIDI part.", schema({ "track:s!", "start:p!", "length_beats:n!", "name:s" }) },
        { "move_part", "Move part", "Move a part to a position, optionally to another track.", schema({ "part:s!", "start:p!", "track:s" }) },
        { "resize_part", "Resize part", "Change a part's length.", schema({ "part:s!", "length_beats:n!" }) },
        { "delete_parts", "Delete parts", "Delete parts. The composer is asked first.", schema({ "parts:a! part ids" }) },
        { "add_notes", "Write notes", "Add notes to a MIDI part. Each note: {pitch 0-127, start position, length_beats, velocity 1-127}.",
          schema({ "part:s!", "notes:a!" }) },
        { "edit_notes", "Edit notes", "Change notes named by {pitch, start}; give new_pitch, new_start, length_beats or velocity.",
          schema({ "part:s!", "notes:a!" }) },
        { "delete_notes", "Delete notes", "Delete notes named by {pitch, start}.", schema({ "part:s!", "notes:a!" }) },
        { "write_chords", "Write chords", "Replace the chord lane over a range. Each chord: {start, end, chord e.g. \"Bbmaj7/D\"}.",
          schema({ "chords:a!" }) },
        { "set_tempo", "Set tempo", "Set a tempo point.", schema({ "bpm:n!", "position:p", "ramp:b ramp to the next point" }) },
        { "set_meter", "Set meter", "Set the time signature from a bar.", schema({ "position:p!", "numerator:i!", "denominator:i!" }) },
        { "add_marker", "Add marker", "Add a marker; with end, a range marker.", schema({ "name:s!", "start:p!", "end:p" }) },
        { "set_mixer", "Set mixer", "Set a track's volume (dB), pan (-1..1), mute or solo.",
          schema({ "track:s!", "volume_db:n", "pan:n", "mute:b", "solo:b" }) },
        { "set_send", "Set send", "Send a track to an FX or bus track; remove deletes the send.",
          schema({ "track:s!", "destination:s!", "level_db:n", "pre_fader:b", "remove:b" }) },
        { "set_output", "Set output", "Route a track to a bus track; without bus, to the master.", schema({ "track:s!", "bus:s" }) },
        { "write_automation", "Write automation", "Replace a parameter's points between two positions. Points: {position, value 0..1}. No points deletes them.",
          schema({ "track:s!", "parameter:s! key from get_automation", "points:a!", "from:p", "to:p" }) },
        { "create_rack", "Add FX rack", "Add an empty FX rack at the end of a track's chain.", schema({ "track:s!", "name:s" }) },
        { "add_rack_plugin", "Insert plugin", "Insert an installed effect at the end of a rack's series.", schema({ "rack:s!", "plugin:s! id or name from list_plugins" }) },
        { "remove_rack_plugin", "Remove plugin", "Remove a rack node. The composer is asked first.", schema({ "rack:s!", "node:s!" }) },
        { "move_rack_plugin", "Move plugin", "Move a node just before another node in the series, or to the end without before.",
          schema({ "rack:s!", "node:s!", "before:s" }) },
        { "set_rack_parameter", "Set parameter", "Set a plugin parameter (0..1).", schema({ "rack:s!", "node:s!", "parameter:s!", "value:n!" }) },
        { "set_rack_bypass", "Bypass", "Bypass or restore a rack node.", schema({ "rack:s!", "node:s!", "bypassed:b!" }) },
        { "bounce", "Bounce", "Bounce parts, or every part of the tracks, in place. The composer confirms the file location first.",
          schema({ "tracks:a", "parts:a", "mode:s new_track or replace", "signal:s instrument, post_insert or post_fader", "tail_seconds:n" }) },
        { "list_track_presets", "List track presets", "The track preset library: categories, presets, kind and track count.", schema({}) },
        { "load_track_preset", "Load track preset", "Create the tracks of a track preset. Below the selected track unless before or folder says where.",
          schema({ "category:s!", "name:s!", "before:s track id to insert before", "folder:s existing folder id to place it in" }) },
        { "save_track_preset", "Save track preset", "Save a track (a folder bus saves its folder) as a track preset. The composer confirms first.",
          schema({ "track:s!", "name:s!", "category:s!", "on_clash:s overwrite, keep_both or fail (default)" }) },
        { "list_project_templates", "List project templates", "The template library: categories, templates, whether each includes parts, and the default.", schema({}) },
        { "save_project_as_template", "Save project as template", "Save the open project as a template. The composer confirms first.",
          schema({ "name:s!", "category:s!", "include_parts:b keep MIDI and audio parts (default false)", "on_clash:s overwrite, keep_both or fail (default)" }) },
        { "new_project_from_template", "New project from template", "Open a new untitled project from a template in its own tab; empty or no arguments use Empty or the default. The composer confirms first.",
          schema({ "category:s", "name:s", "empty:b start with Empty" }) },
        { "set_default_template", "Set default template", "Choose the template New starts from, or Empty.", schema({ "category:s", "name:s", "empty:b make Empty the default" }) },
        { "render", "Render", "Render the mix or stems to files. The composer confirms the folder first.",
          schema({ "sources:a track or folder ids for stems", "mix:b", "range:s project, loop, selection or markers", "format:s wav, aiff or flac", "tail_seconds:n" }) },
    };
}
// Tools that change the model: each call is one undo step.
bool editsModel(const juce::String& name)
{
    static const juce::StringArray readOnly { "get_project", "get_tracks", "get_parts", "get_part", "get_mixer", "get_automation",
                                              "get_racks", "list_plugins", "list_commands", "run_command", "render",
                                              "list_track_presets", "save_track_preset", "list_project_templates", "save_project_as_template",
                                              "new_project_from_template", "set_default_template",
                                              "load_instrument" /* the session makes its step when the plugin arrives */ };
    return !readOnly.contains(name);
}

renderExport::Settings renderSettings(const ProjectSession& session, const juce::var& a, const juce::File& chosen)
{
    auto settings = session.lastRenderSettings().value_or(renderExport::Settings());
    settings.mix = flag(a, "mix", !has(a, "sources"));
    settings.sources.clear();
    if (has(a, "sources")) for (const auto& id : array(a, "sources")) settings.sources.add(id.toString());
    const auto range = a.getProperty("range", "project").toString();
    if (range == "project") settings.range = renderExport::RangeKind::project;
    else if (range == "loop") settings.range = renderExport::RangeKind::loop;
    else if (range == "selection") settings.range = renderExport::RangeKind::selection;
    else if (range == "markers") settings.range = renderExport::RangeKind::markers;
    else throw Fail { "range is project, loop, selection or markers." };
    const auto format = a.getProperty("format", "wav").toString();
    if (format == "wav") settings.format = renderExport::Format::wav;
    else if (format == "aiff") settings.format = renderExport::Format::aiff;
    else if (format == "flac") settings.format = renderExport::Format::flac;
    else throw Fail { "format is wav, aiff or flac." };
    if (!renderExport::bitDepthAllowed(settings.format, settings.bitDepth)) settings.bitDepth = 24;
    settings.tailSeconds = juce::jlimit(0.0, renderExport::maximumTail, number(a, "tail_seconds", settings.tailSeconds));
    settings.importTracks = false;
    settings.reveal = false;
    if (chosen != juce::File()) settings.folder = chosen.getFullPathName();
    return settings;
}
// D110: a track preset or a template named by category and name, and how a name clash is settled.
juce::File trackPresetFile(const ProjectSession& session, const juce::var& a)
{
    const auto category = text(a, "category"), name = text(a, "name");
    const auto file = presetLibrary::fileFor(session.trackLibraryRoot(), category, name, presetLibrary::trackExtension);
    if (!file.existsAsFile()) throw Fail { "No track preset \"" + name + "\" in " + category + ". Use list_track_presets." };
    return file;
}
ProjectSession::TemplateClash clashFrom(const juce::var& a)
{
    const auto value = a.getProperty("on_clash", "fail").toString();
    if (value == "fail") return ProjectSession::TemplateClash::fail;
    if (value == "overwrite") return ProjectSession::TemplateClash::overwrite;
    if (value == "keep_both") return ProjectSession::TemplateClash::keepBoth;
    throw Fail { "on_clash is overwrite, keep_both or fail." };
}
// The template an argument list names; an invalid file is Empty. Without arguments, the default.
juce::File templateFrom(const ProjectSession& session, const juce::var& a, bool defaultWhenUnnamed)
{
    if (flag(a, "empty", false)) return {};
    if (!has(a, "category") && !has(a, "name"))
    {
        if (!defaultWhenUnnamed) throw Fail { "Give a category and name, or empty." };
        return session.defaultTemplate();
    }
    const auto category = text(a, "category"), name = text(a, "name");
    const auto found = projectTemplate::find(session.templateLibraryRoot(), category, name);
    if (found == juce::File()) throw Fail { "No template \"" + name + "\" in " + category + ". Use list_project_templates." };
    return found;
}
int positionOf(const ProjectSession& session, const juce::ValueTree& identity)
{
    for (int i = 0; i < session.trackNames().size(); ++i) if (session.trackIdentity(i) == identity) return i;
    return session.trackNames().size();
}
ProjectSession::BounceSettings bounceSettings(const ProjectSession& session, const juce::var& a)
{
    auto settings = session.lastBounceSettings().value_or(ProjectSession::BounceSettings());
    const auto mode = a.getProperty("mode", "new_track").toString();
    if (mode != "new_track" && mode != "replace") throw Fail { "mode is new_track or replace." };
    settings.newTrack = mode == "new_track";
    const auto signal = a.getProperty("signal", "post_insert").toString();
    if (signal == "instrument") settings.signal = ProjectSession::BounceSignal::instrument;
    else if (signal == "post_insert") settings.signal = ProjectSession::BounceSignal::postInsert;
    else if (signal == "post_fader") settings.signal = ProjectSession::BounceSignal::postFader;
    else throw Fail { "signal is instrument, post_insert or post_fader." };
    settings.tailSeconds = juce::jlimit(0.0, 30.0, number(a, "tail_seconds", settings.tailSeconds));
    return settings;
}
ProjectSession::BounceSource bounceSource(const ProjectSession& session, const juce::var& a)
{
    ProjectSession::BounceSource source;
    if (has(a, "parts")) for (const auto& id : array(a, "parts")) source.parts.push_back(part(session, id.toString()).identity);
    if (has(a, "tracks")) source.tracks = tracks(session, a, "tracks");
    if (source.parts.empty() && source.tracks.empty()) throw Fail { "Give parts or tracks to bounce." };
    return source;
}
}

const std::vector<ToolLayer::Definition>& ToolLayer::definitions()
{
    static const auto all = makeDefinitions();
    return all;
}
const ToolLayer::Definition* ToolLayer::definition(const juce::String& name)
{
    for (const auto& candidate : definitions()) if (candidate.name == name) return &candidate;
    return nullptr;
}

ToolLayer::ToolLayer(ProjectSession& s, Commands* c) : session(s), commands(c) {}

bool ToolLayer::commandHidden(int id)
{
    using namespace command;
    static const std::set<int> hidden { editTemplate, setDefaultTemplate, clearDefaultTemplate, newFromTrackPreset, record, monitor, audioSettings, discoverPlugins, trackArm, trackInput, trackAudioInput,
        trackAudioMonitor, trackOutput, audioInputGroups, selectAllAudioInputs, selectAllAudioOutputs, captureMidi, stepInput,
        settings, tapTempoLearn, lowLatencyToggle, lowLatencyManual, lowLatencyAutomatic, lowLatencyBuffer, cycleAutoMonitoring,
        toggleAiChat, toggleMcpServer, setApiKey, removeApiKey, newMcpToken, keybindings, palette,
        assistantEffortDefault, assistantEffortLow, assistantEffortMedium, assistantEffortHigh,
        calibrateRecordingLatency, resetRecordingLatency };
    return hidden.count(id) > 0;
}
bool ToolLayer::commandWritesFiles(int id)
{
    using namespace command;
    static const std::set<int> files { save, saveAs, importMidi, importMidiIntoProject, exportMidi, importAudio, relinkMissingAudio, renderDialog, renderAgain,
        bounceInPlace, bounceAgain, rackSavePreset, saveTrackPreset, browserAddAudioFolder, glueParts, freezeTrack, toggleFreeze,
        refreezeStale, openRecoveryCopy, saveAsTemplate, importDawProject, exportDawProject, mergeMonoTracks, resampleSelected, separateStems };
    return files.count(id) > 0;
}
bool ToolLayer::commandDestroys(int id, const juce::String& name)
{
    using namespace command;
    static const std::set<int> destroying { newDocument, newFromDefaultTemplate, openDocument, openRecentSession, closeDocument, cutSelection, arrangementCut,
        noteCut, takeFlatten, flattenPlaylist, araRender, stripSilence, folderToBus, folderToVisual, rangeCutCloseGap };
    if (destroying.count(id) > 0) return true;
    // A command added later that removes something asks without being listed here.
    for (const auto* word : { "Delete", "Remove", "Clear", "Discard", "Flatten", "Reset" })
        if (name.containsIgnoreCase(word)) return true;
    return false;
}

juce::Result ToolLayer::ask(Call& call, std::optional<Question>& question)
{
    try
    {
        const auto& a = call.a;
        Question q;
        q.source = call.source;
        if (call.name == "delete_tracks")
        {
            const auto doomed = tracks(session, a, "tracks");
            juce::StringArray names;
            size_t partCount = 0;
            for (const auto& identity : doomed)
            {
                names.add(session.trackName(identity));
                for (const auto& info : session.parts()) if (session.trackIdentity(info.track) == identity) ++partCount;
            }
            q.heading = (doomed.size() == 1 ? "Delete the track " + names[0] : "Delete " + counted(doomed.size(), "track")) + "?";
            q.body = (doomed.size() == 1 ? juce::String("It holds ") : names.joinIntoString(", ") + ". They hold ") + counted(partCount, "part") + ".";
            q.destructive = true;
        }
        else if (call.name == "load_instrument")
        {
            const auto identity = track(session, text(a, "track"));
            const auto description = plugin(session, text(a, "plugin"));
            if (!description.isInstrument) return juce::Result::fail(description.name + " is not an instrument.");
            if (roleName(session, identity) != "midi") return juce::Result::fail("Instruments go on MIDI tracks.");
            const auto current = session.instrumentName(identity);
            // A rack in the Plugin slot receives the instrument beside what it holds.
            if (session.instrumentPluginIdentifier(identity).isEmpty() || session.instrumentRack(identity).isNotEmpty()) return juce::Result::ok();
            q.heading = "Replace " + current + " on " + session.trackName(identity) + "?";
            q.body = "Loading " + description.name + " removes " + current + " and its settings.";
            q.destructive = true;
        }
        else if (call.name == "delete_parts")
        {
            juce::StringArray names;
            for (const auto& id : array(a, "parts")) names.add(part(session, id.toString()).name);
            q.heading = names.size() == 1 ? "Delete the part " + names[0] + "?" : "Delete " + juce::String(names.size()) + " parts?";
            q.body = names.joinIntoString(", ");
            q.destructive = true;
        }
        else if (call.name == "remove_rack_plugin")
        {
            const auto rack = rackOf(session, text(a, "rack"));
            juce::String name = text(a, "node");
            for (const auto& node : rack.nodes) if (node.id == name) name = node.name;
            q.heading = "Delete " + name + " from " + rack.name + "?";
            q.destructive = true;
        }
        else if (call.name == "bounce")
        {
            const auto plan = session.bouncePlan(bounceSettings(session, a), bounceSource(session, a));
            if (plan.targets.empty()) return juce::Result::fail(plan.refusal);
            juce::StringArray names;
            for (const auto& target : plan.targets) names.add(target.trackName + " (" + target.name + ")");
            q.heading = "Bounce to a file?";
            q.body = "It wants to bounce " + names.joinIntoString(", ") + ".";
            q.path = session.mediaRoot().getChildFile("Audio");
        }
        else if (call.name == "render")
        {
            const auto settings = renderSettings(session, a, {});
            const auto plan = session.renderPlan(settings, true);
            if (plan.empty()) return juce::Result::fail("Nothing to render for that source and range.");
            juce::StringArray names;
            for (const auto& file : plan) names.add(file.file.getFileName());
            q.heading = "Render to files?";
            q.body = "It wants to render " + names.joinIntoString(", ") + ".";
            q.path = session.renderFolder(settings);
            q.canChangeFolder = true;
        }
        else if (call.name == "save_track_preset")
        {
            const auto identity = track(session, text(a, "track"));
            if (!session.trackPreset(identity).isValid()) return juce::Result::fail("That track cannot be saved as a preset.");
            const auto file = presetLibrary::fileFor(session.trackLibraryRoot(), text(a, "category"), text(a, "name"), presetLibrary::trackExtension);
            if (file.existsAsFile() && clashFrom(a) == ProjectSession::TemplateClash::fail)
                return juce::Result::fail(text(a, "name") + " already exists in " + text(a, "category") + ". Use on_clash overwrite or keep_both.");
            q.heading = "Save a track preset?";
            q.body = "It wants to save " + session.trackName(identity) + " as " + text(a, "name") + " in " + text(a, "category") + ".";
            q.path = file;
        }
        else if (call.name == "save_project_as_template")
        {
            const auto file = projectTemplate::fileFor(session.templateLibraryRoot(), text(a, "category"), text(a, "name"));
            if (file.exists() && clashFrom(a) == ProjectSession::TemplateClash::fail)
                return juce::Result::fail(text(a, "name") + " already exists in " + text(a, "category") + ". Use on_clash overwrite or keep_both.");
            q.heading = "Save the project as a template?";
            q.body = "It wants to save " + text(a, "name") + " in " + text(a, "category") + (flag(a, "include_parts", false) ? ", with its parts." : ", without parts.");
            q.path = file;
        }
        else if (call.name == "new_project_from_template")
        {
            const auto package = templateFrom(session, a, true);
            q.heading = "Start a new project?";
            const auto wanted = package == juce::File() ? juce::String("an empty one") : "one from the template " + projectTemplate::identify(package).second;
            q.body = newDocumentKeepsProject ? "It wants to open a new tab with " + wanted + "."
                     : "It wants to replace the open project with " + wanted + (session.isModified() ? ". The project has unsaved changes." : ".");
            q.destructive = !newDocumentKeepsProject;
        }
        else if (call.name == "run_command")
        {
            const auto wanted = text(a, "command");
            if (commands == nullptr) return juce::Result::fail("Commands are not available.");
            for (const auto id : commands->search({}))
            {
                const auto* entry = commands->find(id);
                if (entry->name != wanted) continue;
                if (commandHidden(id)) return juce::Result::fail(wanted + " is not available to the assistant.");
                if (!commands->enabled(id)) return juce::Result::fail(wanted + " is not available in the current context.");
                const bool destroys = commandDestroys(id, entry->name), writes = commandWritesFiles(id);
                if (!destroys && !writes) return juce::Result::ok();
                q.heading = "Run " + entry->name + "?";
                q.body = entry->description + (destroys && session.isModified() ? ". The project has unsaved changes." : "");
                q.destructive = destroys;
                if (writes && (id == command::save) && session.file() != juce::File()) q.path = session.file();
                else if (writes) q.body << ". You choose the file in the window it opens.";
                question = q;
                return juce::Result::ok();
            }
            return juce::Result::fail("No command named \"" + wanted + "\". Use list_commands.");
        }
        else return juce::Result::ok();
        question = q;
        return juce::Result::ok();
    }
    catch (const Fail& fail) { return juce::Result::fail(fail.message); }
}

void ToolLayer::call(const juce::String& name, const juce::var& arguments, const juce::String& source, std::function<void(Outcome)> done)
{
    const auto refuse = [&done](const juce::String& message) { done({ false, juce::var(message), message, {} }); };
    if (definition(name) == nullptr) return refuse("Unknown tool: " + name);
    if (const auto reason = unavailable ? unavailable() : juce::String(); reason.isNotEmpty()) return refuse(reason);
    const auto scoped = [this](const std::function<void()>& work) { if (inCommandContext) inCommandContext(work); else work(); };
    Call request { name, source, arguments.isObject() ? arguments : object(), {} };
    std::optional<Question> question;
    auto asked = juce::Result::ok();
    scoped([&] { asked = ask(request, question); });
    if (asked.failed()) return refuse(asked.getErrorMessage());
    const auto perform = [this, scoped](Call& call)
    {
        Outcome outcome;
        scoped([&] { outcome = run(call); });
        return outcome;
    };
    // An instrument may finish loading later, so this tool reports through its own callback.
    const auto proceed = [this, perform, done](Call& call)
    {
        if (call.name == "load_instrument") loadInstrument(call, done);
        else done(perform(call));
    };
    if (!question) return proceed(request);
    if (!confirm) return refuse("This needs the composer's confirmation, which is not available.");
    // The answer arrives later; the call revalidates every id when it runs.
    confirm(*question, [this, proceed, request, done](bool allowed, juce::File chosen) mutable
    {
        if (!allowed) return done({ false, juce::var("The composer refused. Nothing was changed."), "Refused", {} });
        request.folder = chosen;
        if (const auto reason = unavailable ? unavailable() : juce::String(); reason.isNotEmpty())
            return done({ false, juce::var(reason), reason, {} });
        proceed(request);
    });
}

void ToolLayer::loadInstrument(const Call& request, std::function<void(Outcome)> done)
{
    const auto fail = [&done](const juce::String& message) { done({ false, juce::var(message), message, {} }); };
    try
    {
        const auto identity = track(session, text(request.a, "track"));
        const auto description = plugin(session, text(request.a, "plugin"));
        const juce::String step = "AI: load instrument";
        session.loadInstrumentStep(description, identity, step,
            [this, identity, name = description.name, step, done](juce::Result result)
        {
            if (result.failed()) return done({ false, juce::var(result.getErrorMessage()), result.getErrorMessage(), {} });
            if (onChanged) onChanged();
            const auto summary = name + " on " + session.trackName(identity);
            done({ true, object({ { "loaded", name }, { "track", idOf(identity) } }), summary, step });
        });
    }
    catch (const Fail& failure) { fail(failure.message); }
}

ToolLayer::Outcome ToolLayer::run(Call& request)
{
    const auto& name = request.name;
    const auto& a = request.a;
    Outcome outcome;
    auto body = [&]() -> juce::var
    {
        // ---- Read -------------------------------------------------------------------------------
        if (name == "get_project")
        {
            auto meters = list(), tempos = list(), markers = list(), chords = list(), selection = list();
            for (const auto& change : session.timeSignatures())
                meters.append(object({ { "position", at(session, change.startBeat) }, { "numerator", change.numerator }, { "denominator", change.denominator } }));
            for (const auto& point : session.tempoPoints()) tempos.append(object({ { "position", at(session, point.beat) }, { "bpm", point.bpm } }));
            for (const auto& marker : session.markers())
                markers.append(object({ { "id", marker.id }, { "name", marker.name }, { "start", at(session, marker.start) },
                                        { "end", marker.range ? juce::var(at(session, marker.end)) : juce::var() } }));
            for (const auto& event : session.chords())
                chords.append(object({ { "start", at(session, event.start) }, { "end", at(session, event.end) },
                                       { "chord", chord::name(event.chord, session.scaleAt(event.start)) } }));
            for (const auto& identity : session.selectedArrangementParts()) selection.append(idOf(identity));
            const auto end = session.projectRange().end;
            outcome.summary = juce::String(session.tempo(), 0) + " BPM, " + counted(static_cast<size_t>(session.musicalTrackCount()), "track");
            return object({ { "name", session.file() == juce::File() ? juce::String("Untitled") : session.file().getFileNameWithoutExtension() },
                            { "tempo", tempos }, { "meter", meters }, { "markers", markers }, { "chords", chords },
                            { "end", at(session, end) }, { "playhead", at(session, session.positionInBeats()) },
                            { "selected_tracks", [&] { auto ids = list(); for (const auto& t : session.selectedTrackIdentities()) ids.append(idOf(t)); return ids; }() },
                            { "selected_parts", selection } });
        }
        if (name == "get_tracks")
        {
            auto items = list(), folders = list();
            for (const auto& identity : allTracks(session)) items.append(trackJson(session, identity));
            for (const auto& info : session.folders())
                folders.append(object({ { "id", info.id }, { "name", info.name }, { "parent", info.parent },
                                        { "bus", info.hasBus() ? juce::var(idOf(info.bus)) : juce::var() } }));
            outcome.summary = counted(static_cast<size_t>(items.size()), "track");
            return object({ { "tracks", items }, { "folders", folders } });
        }
        if (name == "get_parts")
        {
            const auto only = has(a, "track") ? track(session, text(a, "track")) : juce::ValueTree();
            auto items = list();
            for (const auto& info : session.parts())
                if (!only.isValid() || session.trackIdentity(info.track) == only) items.append(partJson(session, info));
            outcome.summary = counted(static_cast<size_t>(items.size()), "part");
            return object({ { "parts", items } });
        }
        if (name == "get_part")
        {
            const auto info = midiPart(session, a);
            const auto from = position(session, a, "from", info.start), to = position(session, a, "to", info.start + info.length);
            auto notes = list(), points = list(), chords = list();
            for (const auto& note : session.notes(info.identity))
            {
                const auto start = info.start + note.value.start;
                if (start + note.value.duration <= from || start >= to) continue;
                notes.append(object({ { "pitch", note.value.pitch }, { "note", chord::pitchName(note.value.pitch) }, { "start", at(session, start) },
                                      { "length_beats", note.value.duration }, { "velocity", note.value.velocity } }));
            }
            if (has(a, "controller"))
                for (const auto& point : session.controllerPoints(info.identity, integer(a, "controller")))
                    if (const auto beat = info.start + point.beat; beat >= from && beat < to)
                        points.append(object({ { "position", at(session, beat) }, { "value", point.value } }));
            for (const auto& event : session.chords())
                if (event.end > from && event.start < to)
                    chords.append(object({ { "start", at(session, event.start) }, { "chord", chord::name(event.chord, session.scaleAt(event.start)) } }));
            outcome.summary = counted(static_cast<size_t>(notes.size()), "note");
            return object({ { "part", partJson(session, info) }, { "notes", notes }, { "controller_points", points }, { "chords", chords } });
        }
        if (name == "get_mixer")
        {
            auto items = list();
            for (const auto& identity : allTracks(session)) items.append(mixerJson(session, identity));
            outcome.summary = counted(static_cast<size_t>(items.size()), "channel");
            return object({ { "channels", items } });
        }
        if (name == "get_automation")
        {
            const auto identity = track(session, text(a, "track"));
            auto targets = list(), points = list();
            for (const auto& target : session.automationTargets(identity))
                targets.append(object({ { "key", target.key }, { "group", target.group }, { "name", target.name }, { "automated", target.automated } }));
            if (has(a, "parameter"))
                for (const auto& point : session.automationPoints(identity, text(a, "parameter")))
                    points.append(object({ { "position", at(session, point.beat) }, { "value", point.value } }));
            outcome.summary = session.trackName(identity);
            return object({ { "parameters", targets }, { "points", points } });
        }
        if (name == "get_racks")
        {
            const auto identity = track(session, text(a, "track"));
            auto items = list(), parameters = list();
            for (const auto& rack : session.racks(identity)) items.append(rackJson(rack));
            if (has(a, "rack") && has(a, "node"))
                for (const auto& parameter : session.rackParameters(text(a, "rack"), text(a, "node")))
                    parameters.append(object({ { "id", parameter.id }, { "name", parameter.name },
                                               { "value", session.rackParameterNormalised(text(a, "rack"), text(a, "node"), parameter.id) } }));
            outcome.summary = counted(static_cast<size_t>(items.size()), "rack");
            return object({ { "racks", items }, { "parameters", parameters } });
        }
        if (name == "list_plugins")
        {
            auto items = list();
            for (const auto& source : { session.instruments(), session.effects() })
                for (const auto& description : source)
                    items.append(object({ { "id", description.createIdentifierString() }, { "name", description.name },
                                          { "maker", description.manufacturerName }, { "instrument", description.isInstrument } }));
            outcome.summary = counted(static_cast<size_t>(items.size()), "plugin");
            return object({ { "plugins", items } });
        }
        // ---- Commands ---------------------------------------------------------------------------
        if (name == "list_commands")
        {
            if (commands == nullptr) throw Fail { "Commands are not available." };
            auto items = list();
            for (const auto id : commands->search(a.getProperty("query", "").toString()))
                if (!commandHidden(id))
                {
                    const auto* entry = commands->find(id);
                    items.append(object({ { "name", entry->name }, { "category", entry->category }, { "available", commands->enabled(id) } }));
                }
            outcome.summary = counted(static_cast<size_t>(items.size()), "command");
            return object({ { "commands", items } });
        }
        if (name == "run_command")
        {
            const auto wanted = text(a, "command");
            for (const auto id : commands->search({}))
                if (commands->find(id)->name == wanted)
                {
                    if (commandHidden(id) || !commands->invoke(id)) throw Fail { wanted + " is not available in the current context." };
                    outcome.summary = wanted;
                    return object({ { "ran", wanted } });
                }
            throw Fail { "No command named \"" + wanted + "\"." };
        }
        // ---- Tracks -----------------------------------------------------------------------------
        if (name == "create_tracks")
        {
            ProjectSession::NewTracks request_;
            const auto type = text(a, "type");
            if (type == "midi") request_.kind = ProjectSession::TrackKind::midi;
            else if (type == "audio") request_.kind = ProjectSession::TrackKind::audio;
            else if (type == "fx") request_.role = ProjectSession::TrackRole::fx;
            else if (type == "bus") request_.role = ProjectSession::TrackRole::bus;
            else throw Fail { "type is midi, audio, fx or bus." };
            request_.count = integer(a, "count", 1);
            request_.baseName = a.getProperty("name", "").toString();
            if (has(a, "colour")) request_.colour = colourFrom(text(a, "colour"));
            const auto into = has(a, "folder") ? folder(session, text(a, "folder")).id : juce::String();
            std::vector<juce::ValueTree> made;
            check(session.addTracks(request_, &made));
            if (into.isNotEmpty()) check(session.moveTracksToFolder(made, into));
            auto items = list();
            juce::StringArray names;
            for (const auto& identity : made) { items.append(trackJson(session, identity)); names.add(session.trackName(identity)); }
            outcome.summary = names.joinIntoString(", ");
            return object({ { "tracks", items } });
        }
        if (name == "create_folder")
        {
            const auto members = tracks(session, a, "tracks");
            check(session.createFolder(text(a, "name"), members));
            outcome.summary = text(a, "name");
            return object({ { "folder", session.trackFolder(members.front()) } });
        }
        if (name == "rename")
        {
            const auto to = text(a, "name");
            if (has(a, "track")) check(session.renameTrack(track(session, text(a, "track")), to));
            else if (has(a, "folder")) check(session.renameFolder(folder(session, text(a, "folder")).id, to));
            else if (has(a, "part")) check(session.renamePart(part(session, text(a, "part")).identity, to));
            else throw Fail { "Give a track, folder or part." };
            outcome.summary = to;
            return object({ { "name", to } });
        }
        if (name == "set_colour")
        {
            const auto colour = colourFrom(text(a, "colour"));
            if (has(a, "track")) check(session.setTrackColour(track(session, text(a, "track")), colour));
            else check(session.setFolderColour(folder(session, text(a, "folder")).id, colour));
            outcome.summary = text(a, "colour");
            return object({ { "colour", text(a, "colour") } });
        }
        if (name == "move_to_folder")
        {
            const auto into = has(a, "folder") && text(a, "folder").isNotEmpty() ? folder(session, text(a, "folder")).id : juce::String();
            const auto members = tracks(session, a, "tracks");
            check(session.moveTracksToFolder(members, into));
            outcome.summary = counted(members.size(), "track");
            return object({ { "folder", into } });
        }
        if (name == "folder_to_bus")
        {
            const auto id = folder(session, text(a, "folder")).id;
            check(session.convertFolderToBus(id));
            const auto info = session.folder(id);
            outcome.summary = info.name;
            return object({ { "bus", idOf(info.bus) } });
        }
        if (name == "delete_tracks")
        {
            const auto doomed = tracks(session, a, "tracks");
            check(session.deleteTracks(doomed, true));
            outcome.summary = counted(doomed.size(), "track");
            return object({ { "deleted", static_cast<int>(doomed.size()) } });
        }
        // ---- Parts and content ------------------------------------------------------------------
        if (name == "create_part")
        {
            const auto identity = track(session, text(a, "track"));
            const auto start = position(session, a, "start");
            std::set<juce::String> before;
            for (const auto& info : session.parts()) before.insert(idOf(info.identity));
            check(session.addPart(indexOfTrack(session, identity), start, number(a, "length_beats", std::nullopt)));
            for (const auto& info : session.parts())
                if (before.count(idOf(info.identity)) == 0)
                {
                    if (has(a, "name")) check(session.renamePart(info.identity, text(a, "name")));
                    const auto made = part(session, idOf(info.identity));
                    outcome.summary = made.name + " " + at(session, made.start);
                    return partJson(session, made);
                }
            throw Fail { "The part was not created." };
        }
        if (name == "move_part")
        {
            const auto info = part(session, text(a, "part"));
            const auto to = has(a, "track") ? indexOfTrack(session, track(session, text(a, "track"))) : info.track;
            check(session.movePart(info.identity, to, position(session, a, "start")));
            outcome.summary = info.name;
            return partJson(session, part(session, text(a, "part")));
        }
        if (name == "resize_part")
        {
            const auto info = part(session, text(a, "part"));
            check(session.resizePart(info.identity, number(a, "length_beats", std::nullopt)));
            outcome.summary = info.name;
            return partJson(session, part(session, text(a, "part")));
        }
        if (name == "delete_parts")
        {
            std::vector<juce::ValueTree> doomed;
            for (const auto& id : array(a, "parts")) doomed.push_back(part(session, id.toString()).identity);
            check(session.deleteParts(doomed));
            outcome.summary = counted(doomed.size(), "part");
            return object({ { "deleted", static_cast<int>(doomed.size()) } });
        }
        if (name == "add_notes" || name == "edit_notes" || name == "delete_notes")
        {
            const auto info = midiPart(session, a);
            const auto items = array(a, "notes");
            // The note edits work in the editor's frame; with one selected part that is the part's own time.
            const auto selected = session.selectedParts();
            const auto active = session.selectedPart();
            if (!session.selectParts({ info.identity }, info.identity)) throw Fail { "That part cannot be edited." };
            const juce::ScopeGuard restore { [&] { if (!selected.empty()) session.selectParts(selected, active); } };
            const auto local = [&](const juce::var& note, const char* key) { return position(session, note, key) - info.start; };
            const auto pitchOf = [](const juce::var& note, const char* key)
            {
                const auto pitch = integer(note, key);
                if (pitch < 0 || pitch > 127) throw Fail { "A pitch is 0 to 127." };
                return pitch;
            };
            if (name == "add_notes")
            {
                std::vector<NoteValue> values;
                for (const auto& note : items)
                    values.push_back({ local(note, "start"), number(note, "length_beats", std::nullopt), pitchOf(note, "pitch"), integer(note, "velocity", 80) });
                std::vector<juce::ValueTree> added;
                check(session.addNotes(values, added));
            }
            else
            {
                const auto existing = session.notes(info.identity);
                std::vector<NoteEdit> edits;
                std::vector<juce::ValueTree> doomed;
                for (const auto& note : items)
                {
                    const auto pitch = pitchOf(note, "pitch");
                    const auto start = local(note, "start");
                    const auto found = std::find_if(existing.begin(), existing.end(), [&](const NoteEdit& e)
                    { return e.value.pitch == pitch && std::abs(e.value.start - start) < 2.0 / 960.0; });
                    if (found == existing.end()) throw Fail { "No note " + chord::pitchName(pitch) + " at " + note["start"].toString() + "." };
                    auto value = found->value;
                    if (has(note, "new_pitch")) value.pitch = pitchOf(note, "new_pitch");
                    if (has(note, "new_start")) value.start = local(note, "new_start");
                    value.duration = number(note, "length_beats", value.duration);
                    value.velocity = integer(note, "velocity", value.velocity);
                    edits.push_back({ found->identity, value });
                    doomed.push_back(found->identity);
                }
                if (name == "edit_notes") check(session.editNotes(edits));
                else check(session.deleteNotes(doomed));
            }
            outcome.summary = session.trackName(session.trackIdentity(info.track)) + ", " + counted(static_cast<size_t>(items.size()), "note");
            return object({ { "part", idOf(info.identity) }, { "notes", items.size() } });
        }
        if (name == "write_chords")
        {
            std::vector<chord::Event> events;
            double from = std::numeric_limits<double>::max(), to = 0;
            juce::StringArray written;
            for (const auto& item : array(a, "chords"))
            {
                const auto parsed = chord::parse(text(item, "chord"));
                if (!parsed) throw Fail { "\"" + text(item, "chord") + "\" is not a chord name." };
                chord::Event event;
                event.start = position(session, item, "start");
                event.end = position(session, item, "end");
                if (event.end <= event.start) throw Fail { "A chord ends after it starts." };
                event.chord = *parsed;
                from = std::min(from, event.start);
                to = std::max(to, event.end);
                events.push_back(event);
                written.add(text(item, "chord") + " @" + at(session, event.start));
            }
            check(session.replaceChords(from, to, events, "Write chords"));
            outcome.summary = counted(events.size(), "chord");
            return object({ { "written", written.joinIntoString(", ") } });
        }
        if (name == "set_tempo")
        {
            const auto bpm = number(a, "bpm", std::nullopt);
            const auto beat = position(session, a, "position", 0);
            auto points = session.tempoPoints();
            points.erase(std::remove_if(points.begin(), points.end(), [&](const auto& p) { return std::abs(p.beat - beat) < 1.0e-6; }), points.end());
            points.push_back({ beat, bpm, flag(a, "ramp", false) ? 0.0f : 1.0f });
            std::sort(points.begin(), points.end(), [](const auto& l, const auto& r) { return l.beat < r.beat; });
            check(session.setTempoPoints(points, "Set tempo"));
            outcome.summary = juce::String(bpm, 1) + " BPM @" + at(session, beat);
            return object({ { "bpm", bpm }, { "position", at(session, beat) } });
        }
        if (name == "set_meter")
        {
            const auto numerator = integer(a, "numerator"), denominator = integer(a, "denominator");
            check(session.setTimeSignature(position(session, a, "position"), numerator, denominator));
            outcome.summary = juce::String(numerator) + "/" + juce::String(denominator);
            return object({ { "meter", outcome.summary } });
        }
        if (name == "add_marker")
        {
            const bool range = has(a, "end");
            const auto start = position(session, a, "start"), end = position(session, a, "end", start);
            int id = 0;
            check(session.addMarker({}, start, end, range, &id));
            auto marker = session.markerById(id);
            if (!marker) throw Fail { "The marker was not created." };
            marker->name = text(a, "name");
            check(session.updateMarker(id, *marker, "Rename marker"));
            outcome.summary = marker->name;
            return object({ { "id", id } });
        }
        // ---- Mixer ------------------------------------------------------------------------------
        if (name == "set_mixer")
        {
            const auto identity = track(session, text(a, "track"));
            if (has(a, "volume_db")) check(session.setTrackGainDb(identity, number(a, "volume_db", std::nullopt)));
            if (has(a, "pan")) check(session.setTrackPan(identity, number(a, "pan", std::nullopt)));
            if (has(a, "mute")) check(session.setTrackState({ identity }, false, flag(a, "mute", false)));
            if (has(a, "solo")) check(session.setTrackState({ identity }, true, flag(a, "solo", false)));
            outcome.summary = session.trackName(identity) + (has(a, "volume_db") ? " " + juce::String(session.trackGainDb(identity), 1) + " dB" : juce::String());
            return mixerJson(session, identity);
        }
        if (name == "set_send")
        {
            const auto identity = track(session, text(a, "track")), destination = track(session, text(a, "destination"));
            int bus = -1;
            for (const auto& candidate : session.sendDestinations(identity)) if (candidate.track == destination) bus = candidate.bus;
            if (bus < 0) throw Fail { session.trackName(identity) + " cannot send to " + session.trackName(destination) + "." };
            if (flag(a, "remove", false)) check(session.removeSend(identity, bus));
            else check(session.setSend(identity, bus, true, number(a, "level_db", 0.0), flag(a, "pre_fader", false)));
            outcome.summary = session.trackName(identity) + " to " + session.trackName(destination);
            return mixerJson(session, identity);
        }
        if (name == "set_output")
        {
            const auto identity = track(session, text(a, "track"));
            if (has(a, "bus") && text(a, "bus").isNotEmpty()) check(session.setTrackOutput(identity, track(session, text(a, "bus"))));
            else check(session.resetTrackOutput(identity));
            outcome.summary = session.trackName(identity);
            return mixerJson(session, identity);
        }
        // ---- Automation -------------------------------------------------------------------------
        if (name == "write_automation")
        {
            const auto identity = track(session, text(a, "track"));
            const auto key = text(a, "parameter");
            if (!session.automationTarget(identity, key)) throw Fail { "No parameter " + key + ". Use get_automation." };
            std::vector<ProjectSession::AutomationPoint> added;
            const auto items = need(a, "points");
            if (!items.isArray()) throw Fail { "points must be a list." };
            for (const auto& item : *items.getArray())
            {
                const auto value = number(item, "value", std::nullopt);
                if (value < 0 || value > 1) throw Fail { "An automation value is 0 to 1." };
                added.push_back({ position(session, item, "position"), value, 0 });
            }
            std::sort(added.begin(), added.end(), [](const auto& l, const auto& r) { return l.beat < r.beat; });
            const auto from = position(session, a, "from", added.empty() ? 0.0 : added.front().beat);
            const auto to = position(session, a, "to", added.empty() ? std::numeric_limits<double>::max() : added.back().beat);
            auto points = session.automationPoints(identity, key);
            points.erase(std::remove_if(points.begin(), points.end(), [&](const auto& p) { return p.beat >= from - 1.0e-6 && p.beat <= to + 1.0e-6; }), points.end());
            points.insert(points.end(), added.begin(), added.end());
            std::sort(points.begin(), points.end(), [](const auto& l, const auto& r) { return l.beat < r.beat; });
            check(session.addAutomationLane(identity, key));
            check(session.setAutomationPoints(identity, key, points, "Write automation"));
            outcome.summary = session.trackName(identity) + ", " + session.automationTarget(identity, key)->name;
            return object({ { "points", static_cast<int>(points.size()) } });
        }
        // ---- FX racks ---------------------------------------------------------------------------
        if (name == "create_rack")
        {
            const auto identity = track(session, text(a, "track"));
            std::set<juce::String> before;
            for (const auto& rack : session.racks(identity)) before.insert(rack.id);
            check(session.addRack(identity));
            for (const auto& rack : session.racks(identity))
                if (before.count(rack.id) == 0)
                {
                    if (has(a, "name")) check(session.renameRack(rack.id, text(a, "name")));
                    outcome.summary = session.trackName(identity);
                    return rackJson(rackOf(session, rack.id));
                }
            throw Fail { "The rack was not created." };
        }
        if (name == "add_rack_plugin")
        {
            const auto id = text(a, "rack");
            const auto before = rackOf(session, id);
            const auto description = plugin(session, text(a, "plugin"));
            if (description.isInstrument) throw Fail { "Only effects can be inserted in an FX rack." };
            check(session.addRackPlugin(id, description, { 0.5f, 0.3f + 0.12f * static_cast<float>(before.nodes.size() % 5) }));
            const auto after = rackOf(session, id);
            for (const auto& node : after.nodes)
                if (std::none_of(before.nodes.begin(), before.nodes.end(), [&](const auto& old) { return old.id == node.id; }))
                {
                    splice(session, id, node.id, ProjectSession::rackOutput);
                    outcome.summary = node.name;
                    return object({ { "node", node.id }, { "rack", rackJson(rackOf(session, id)) } });
                }
            throw Fail { description.name + " was not added." };
        }
        if (name == "remove_rack_plugin")
        {
            const auto id = text(a, "rack"), node = text(a, "node");
            rackOf(session, id);
            unsplice(session, id, node);
            check(session.removeRackNodes(id, { node }));
            outcome.summary = "removed";
            return rackJson(rackOf(session, id));
        }
        if (name == "move_rack_plugin")
        {
            const auto id = text(a, "rack"), node = text(a, "node");
            const auto before = has(a, "before") ? text(a, "before") : ProjectSession::rackOutput;
            if (before == node) throw Fail { "A node cannot move before itself." };
            rackOf(session, id);
            unsplice(session, id, node);
            splice(session, id, node, before);
            outcome.summary = "reordered";
            return rackJson(rackOf(session, id));
        }
        if (name == "set_rack_parameter")
        {
            const auto value = number(a, "value", std::nullopt);
            if (value < 0 || value > 1) throw Fail { "A parameter value is 0 to 1." };
            check(session.setRackParameterNormalised(text(a, "rack"), text(a, "node"), text(a, "parameter"), value));
            outcome.summary = session.rackParameterText(text(a, "rack"), text(a, "node"), text(a, "parameter"), value);
            return object({ { "value", value }, { "text", outcome.summary } });
        }
        if (name == "set_rack_bypass")
        {
            const bool bypassed = flag(a, "bypassed", true);
            check(session.setRackNodesBypassed(text(a, "rack"), { text(a, "node") }, bypassed));
            outcome.summary = bypassed ? "bypassed" : "on";
            return object({ { "bypassed", bypassed } });
        }
        // ---- Track presets and project templates (D110) -------------------------------------------
        if (name == "list_track_presets")
        {
            auto categories = list();
            const auto root = session.trackLibraryRoot();
            for (const auto& category : presetLibrary::categories(root))
            {
                auto presets = list();
                for (const auto& preset : presetLibrary::presets(root, category, presetLibrary::trackExtension))
                    presets.append(object({ { "name", preset.name }, { "kind", preset.kind }, { "tracks", preset.count } }));
                categories.append(object({ { "category", category }, { "presets", presets } }));
            }
            return object({ { "categories", categories } });
        }
        if (name == "load_track_preset")
        {
            const auto file = trackPresetFile(session, a);
            const auto preset = presetLibrary::load(file);
            if (!preset.hasType(ProjectSession::trackPresetType)) throw Fail { text(a, "name") + " could not be read as a track preset." };
            int index = session.trackNames().size();
            juce::String into;
            if (has(a, "folder")) into = folder(session, text(a, "folder")).id;
            else if (has(a, "before"))
            {
                const auto before = track(session, text(a, "before"));
                index = positionOf(session, before);
                into = session.trackFolder(before);
            }
            else if (const auto selected = session.selectedTrackIdentity(); selected.isValid() && session.role(selected) == ProjectSession::TrackRole::hybrid)
            {
                index = session.selectedTrackIndex() + 1;
                into = session.trackFolder(selected);
            }
            juce::StringArray missing;
            std::vector<juce::ValueTree> made;
            check(session.loadTrackPreset(preset, index, into, &missing, &made, false));
            auto items = list(), notFound = list();
            for (const auto& identity : made) items.append(trackJson(session, identity));
            for (const auto& entry : missing) notFound.append(entry);
            outcome.summary = made.empty() ? juce::String() : session.trackName(made.front());
            return object({ { "tracks", items }, { "missing", notFound } });
        }
        if (name == "save_track_preset")
        {
            const auto identity = track(session, text(a, "track"));
            const auto preset = session.trackPreset(identity);
            if (!preset.isValid()) throw Fail { "That track cannot be saved as a preset." };
            const auto root = session.trackLibraryRoot();
            const auto category = text(a, "category");
            auto presetName = text(a, "name");
            if (const auto existing = presetLibrary::fileFor(root, category, presetName, presetLibrary::trackExtension); existing.existsAsFile())
            {
                const auto clash = clashFrom(a);
                if (clash == ProjectSession::TemplateClash::fail) throw Fail { presetName + " already exists in " + category + "." };
                if (clash == ProjectSession::TemplateClash::keepBoth) presetName = presetLibrary::freeName(root, category, presetName, presetLibrary::trackExtension);
                else check(presetLibrary::trash(existing));
            }
            check(presetLibrary::save(root, category, presetName, preset, presetLibrary::trackExtension));
            outcome.summary = presetName;
            return object({ { "saved", presetName }, { "category", category },
                            { "path", presetLibrary::fileFor(root, category, presetName, presetLibrary::trackExtension).getFullPathName() } });
        }
        if (name == "list_project_templates")
        {
            auto categories = list();
            const auto root = session.templateLibraryRoot();
            const auto standing = session.defaultTemplate();
            for (const auto& category : presetLibrary::categories(root))
            {
                auto items = list();
                for (const auto& entry : projectTemplate::templates(root, category))
                    items.append(object({ { "name", entry.name }, { "includes_parts", entry.parts }, { "default", entry.file == standing } }));
                categories.append(object({ { "category", category }, { "templates", items } }));
            }
            auto chosen = juce::var();
            if (standing != juce::File())
            {
                const auto [category, templateName] = projectTemplate::identify(standing);
                chosen = object({ { "category", category }, { "name", templateName } });
            }
            return object({ { "categories", categories }, { "default", chosen } });
        }
        if (name == "save_project_as_template")
        {
            juce::File written;
            check(session.saveAsTemplate(text(a, "category"), text(a, "name"), flag(a, "include_parts", false), clashFrom(a), &written));
            outcome.summary = projectTemplate::identify(written).second;
            return object({ { "saved", projectTemplate::identify(written).second }, { "category", projectTemplate::identify(written).first },
                            { "path", written.getFullPathName() } });
        }
        if (name == "new_project_from_template")
        {
            const auto package = templateFrom(session, a, true);
            check(newDocumentRunner ? newDocumentRunner(package)
                                    : package == juce::File() ? session.newComposition(false) : session.newFromTemplate(package));
            outcome.summary = package == juce::File() ? juce::String("empty") : projectTemplate::identify(package).second;
            return object({ { "created", true }, { "template", package == juce::File() ? juce::var() : juce::var(projectTemplate::identify(package).second) } });
        }
        if (name == "set_default_template")
        {
            const auto package = templateFrom(session, a, false);
            check(session.setDefaultTemplate(package));
            outcome.summary = package == juce::File() ? juce::String("empty") : projectTemplate::identify(package).second;
            return object({ { "default", package == juce::File() ? juce::var() : juce::var(projectTemplate::identify(package).second) } });
        }
        // ---- Bounce and render ------------------------------------------------------------------
        if (name == "bounce")
        {
            const auto settings = bounceSettings(session, a);
            const auto source = bounceSource(session, a);
            int parts = 0, made = 0;
            check(bounceRunner ? bounceRunner(settings, source) : session.bounceInPlace(settings, source, {}, &parts, &made));
            outcome.summary = settings.newTrack ? "new track" : "in place";
            return object({ { "bounced", true } });
        }
        if (name == "render")
        {
            const auto settings = renderSettings(session, a, request.folder);
            const auto plan = session.renderPlan(settings, true); // never over an existing file
            if (plan.empty()) throw Fail { "Nothing to render for that source and range." };
            session.setLastRenderSettings(settings);
            if (renderRunner) check(renderRunner(settings, plan));
            else
            {
                ProjectSession::RenderOutcome rendered;
                check(session.render(settings, plan, renderExport::lameExecutable(session.lamePath()), {}, rendered));
            }
            auto files = list();
            for (const auto& file : plan) files.append(file.file.getFullPathName());
            outcome.summary = counted(plan.size(), "file");
            return object({ { "files", files } });
        }
        throw Fail { "Unknown tool: " + name };
    };

    const auto guarded = [&]
    {
        try
        {
            outcome.data = body();
            outcome.ok = true;
        }
        catch (const Fail& fail)
        {
            outcome.data = fail.message;
            outcome.summary = fail.message;
        }
        return outcome.ok;
    };
    if (editsModel(name))
    {
        const auto title = "AI: " + definition(name)->title.substring(0, 1).toLowerCase() + definition(name)->title.substring(1);
        const auto before = session.undoDescription();
        const auto couldUndo = session.canUndo();
        session.runUndoStep(title, guarded);
        if (outcome.ok && session.canUndo() && (!couldUndo || session.undoDescription() != before || before == title))
            outcome.undoName = session.undoDescription();
    }
    else guarded();
    if (onChanged && (editsModel(name) || name == "run_command" || name == "render" || (name == "new_project_from_template" && !newDocumentRunner))) onChanged();
    return outcome;
}
}
