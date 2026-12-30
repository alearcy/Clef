#pragma once
#include "OrchestraLinks.h"
#include "Orchestration.h"
#include "PartPerformance.h"
#include "ProjectSession.h"
#include "Transcription.h"

// D154: the orchestrations of a project. Each has one source part and its players: tracks that play voices of the
// source through a linked part, an ordinary Tracktion MIDI part whose notes Clef writes. What the composer decides
// (settings, voices, players, linked parts added and removed) is in the undo history; the notes of a linked part are
// derived from it and from the source, so sync() writes them outside the history. An audio source keeps the notes Dettato
// heard in it, in the seconds of its file, so they follow the part when it is moved, trimmed or stretched. Message thread only.
namespace composer
{
namespace orchestra
{
inline const juce::Identifier itemID { "ORCHESTRATION" }, playerID { "PLAYER" };
inline const juce::Identifier sourceID { "source" }, voicesID { "voices" }, topDownID { "topDown" }, removeShortID { "removeShort" }, shortMsID { "shortMs" },
    alignID { "align" }, alignMsID { "alignMs" }, mergeID { "merge" }, playsID { "sourcePlays" }, wasMutedID { "sourceWasMuted" }, shownID { "shown" },
    classifyID { "classify" }, dynamicsID { "dynamics" }, levelsID { "levels" };
inline const juce::Identifier trackID { "track" }, rolesID { "roles" }, octaveID { "octave" }, doublingID { "doubling" }, instrumentID { "instrument" },
    writtenID { "written" }, stampID { "stamp" }, noMapID { "noMap" };
// What was heard in an audio source: the file, Dettato's settings, the notes and the dynamics (from, to: seconds of the
// original file). A DYNAMIC is a level (v: 0 ppp to 7 fff) that holds from `from` to `to`, or a hairpin (v: 0 crescendo,
// 1 diminuendo, as the file plays).
inline const juce::Identifier heardID { "HEARD" }, fileID { "file" }, fromID { "from" }, toID { "to" }, dettatoID { "dettato" }, leftOutID { "leftOut" },
    dynamicMarkID { "DYNAMIC" }, hairpinID { "hairpin" };
// On a source note: the role chosen by hand.
inline const juce::Identifier noteRoleID { "composerVoice" };

inline constexpr const char* linkedMessage = "This part follows its source. Edit it in Orchestra, or write it first.";
inline constexpr const char* sourceCutMessage = "This part is orchestrated. Write the orchestra to tracks or remove it before splitting the part.";

// The orchestration a part belongs to, read from the edit's state: `source` when it is the source, `player` when it is
// a linked part. A linked part whose source is gone is an ordinary part.
struct Link
{
    juce::ValueTree item, player;
    bool source = false;
    bool linked() const { return player.isValid(); }
};
Link linkOf(const juce::ValueTree& part);
juce::ValueTree sourceOf(const juce::ValueTree& item); // its source part, invalid when it is gone
// The linked parts of a source part.
std::vector<juce::ValueTree> linkedParts(const juce::ValueTree& source);
}

class Orchestra
{
public:
    explicit Orchestra(ProjectSession& s) : session(s) {}

    // ---- The orchestrations ----
    struct Item { juce::ValueTree state, source; juce::String name; };
    std::vector<Item> items() const; // those whose source exists, in the order they were made
    bool any() const { return !items().empty(); }
    juce::ValueTree current() const; // the one the view shows: the last chosen, else the first
    void show(const juce::ValueTree& item);
    juce::String openRefusal(const juce::ValueTree& part) const; // why Orchestrate… cannot take the part, or empty
    // What Dettato heard in an audio part.
    struct Hearing { transcription::Settings settings; audioAnalysis::Region region; transcription::Result result; };
    // Shows the part's orchestration, making it when it has none; an audio part then needs what was heard in it.
    juce::Result open(const juce::ValueTree& part, const Hearing* = nullptr);
    // What an audio part plays now of its original file, a warped part too: Dettato hears the file, and the notes follow the part.
    std::optional<audioAnalysis::Region> regionOf(const juce::ValueTree& part) const;

    // ---- What the view shows ----
    struct Note { juce::ValueTree note; double start = 0, end = 0; int pitch = 60, role = -1; bool corrected = false; }; // role -1: left out
    struct Heard { double start = 0, end = 0; int pitch = 60, role = 0; bool moved = false, doubled = false; };
    struct Player
    {
        juce::ValueTree track;
        juce::String name, icon, folder; // folder: its id, empty at the top level
        juce::String instrument;         // of its range; empty when it is not recognised
        juce::Colour colour;
        bool muted = false, soloed = false, frozen = false, silent = false; // silent: no instrument on the track
        orchestra::Playing playing;
        std::vector<Heard> notes;
        int moved = 0;        // notes out of range
        juce::ValueTree part; // the linked or written part
        bool linked = false, written = false, partHere = false;
        bool outOfDate = false; // frozen, and its voices changed since
        bool made = false;      // created here, with + New Track or + Ensemble
        bool split = false;     // it has an Articulation Split, and `library` is where its rows come from (empty: nowhere)
        juce::String library;
        bool noMap = false;     // the composer chose No map
        bool mapped = false;    // its notes can be classified
        bool clash = false;     // another part in the same bars has articulations of its own: this one has none
        std::array<int, articulationmap::articulationCount> articulations {}; // attacks of each, as classified
        bool active() const { return playing.roles != 0; }
    };
    // One line of the articulation libraries: the players of a folder that share one, or one player.
    struct Library
    {
        juce::String name, library; // empty: no map
        std::vector<juce::ValueTree> tracks;
        bool folder = false;
    };
    struct Picture
    {
        juce::ValueTree item, source;
        juce::String name, track;
        double start = 0, length = 0; // project beats
        orchestra::Settings settings;
        orchestra::Voices voices;
        std::vector<Note> notes; // in the part's beats
        std::vector<Player> players;
        bool sourcePlays = false;
        bool audio = false;              // the source is audio, and `dettato` how it was heard
        transcription::Settings dettato;
        bool sourceChanged = false;      // the audio plays another file than the one heard
        juce::String stem;               // of D146, when Separate Stems made it
        double sampleRate = 0;           // 0: the file is missing
        bool warped = false;
        orchestra::Expression expression;
        std::vector<dynamics::Mark> marks; // the source's dynamics, in the part's beats
        bool levelsDiffer = false;         // a library in use has levels to even out
        std::vector<Library> libraries;    // of the players in use, in their order
        int linked = 0, written = 0;
        const Player* player(const juce::ValueTree& track) const;
    };
    // The shown orchestration, read again only when the project changed. Empty item: none.
    const Picture& picture();
    // Writes what every linked part should play now. Called after every change of the project; cheap when nothing changed.
    void sync();

    // ---- Changes: one undo step each ----
    juce::Result setSettings(const orchestra::Settings&, const juce::String& step);
    juce::Result setExpression(const orchestra::Expression&, const juce::String& step);
    // The articulation library of these players, loaded in their Articulation Split (added when there is none), or none:
    // their notes then play without articulations and the split stays as it is.
    juce::Result setLibrary(const std::vector<juce::ValueTree>& tracks, const articulationmap::Map* library);
    // The tracks whose split has rows made or edited by hand: a library replaces them.
    int editedRows(const std::vector<juce::ValueTree>& tracks) const;
    // The shown audio source heard again: its notes change, the corrections stay on the notes that are still there.
    juce::Result hear(const Hearing&, const juce::String& step);
    // The same without a step, while a control moves: the view shows it and the linked parts play it, and the project
    // keeps what it had until keepPreview(). Any other change keeps it first.
    void preview(const Hearing&);
    bool previewing() const { return previewed.isValid(); }
    juce::Result keepPreview();
    void dropPreview();
    juce::Result setRoles(const juce::ValueTree& track, unsigned roles);
    juce::Result moveRole(const juce::ValueTree& from, const juce::ValueTree& to, int role);
    juce::Result setOctave(const juce::ValueTree& track, int octave);
    juce::Result setDoubling(const juce::ValueTree& track, int doubling);
    juce::Result setInstrument(const juce::ValueTree& track, const juce::String& instrument); // empty: by its icon or name
    juce::Result setNoteRole(const std::vector<juce::ValueTree>& notes, int role);            // -1: as found
    juce::Result clearCorrections();
    juce::Result setSourcePlays(bool plays);
    // A new MIDI track with the instrument's name and icon, below the source's folder mates. Returns it in `created`.
    juce::Result addTrack(const juce::String& instrument, juce::ValueTree& created);
    juce::Result addPreset(const juce::ValueTree& preset, juce::StringArray& missing, juce::ValueTree& created);
    struct Ensemble { const char* name; std::vector<std::pair<const char*, const char*>> players; }; // track name, icon
    static const std::vector<Ensemble>& ensembles();
    juce::Result addEnsemble(int index); // its tracks take the voices from the top

    juce::Result write(const juce::ValueTree& onlyPart = {}); // linked parts become ordinary ones
    // Written parts that differ from what was written.
    int editedParts();
    juce::Result linkAgain(bool keepEdited);
    juce::Result remove();
    void releaseAll(juce::ValueTree item); // write(), inside the caller's step

    // The range of an instrument by the kit icon or track name; nothing when neither names one.
    static juce::String instrumentOf(const juce::String& icon, const juce::String& trackName);
    static juce::StringArray instruments();

private:
    struct Derived { std::vector<Note> notes; orchestra::Voices voices; std::vector<dynamics::Mark> marks; double length = 0; };
    // What a linked part holds.
    struct Performed
    {
        std::vector<juce::ValueTree> notes;
        std::vector<directions::Direction> directions;
        std::vector<dynamics::Mark> marks;
        std::map<int, std::vector<controller::Point>> controllers;
        std::array<int, articulationmap::articulationCount> articulations {};
        bool clash = false;
    };
    // The project's Articulation Splits, read once for all the players of a pass.
    struct Splits
    {
        std::vector<directions::Target> targets;
        std::vector<directions::Part> parts; // that have directions
        explicit Splits(tracktion::Edit&);
    };
    ProjectSession& session;
    Picture shown;
    juce::ValueTree previewedItem, previewed; // an orchestration and its HEARD tree, not in the project
    std::uint64_t pictureGeneration = ~std::uint64_t {}, syncGeneration = ~std::uint64_t {};
    juce::ValueTree list(bool create = false) const;
    juce::ValueTree findPart(const juce::var& id) const;
    juce::ValueTree playerOf(juce::ValueTree item, const juce::ValueTree& track, bool create);
    juce::ValueTree heardOf(const juce::ValueTree& item) const;
    juce::ValueTree heardTree(const Hearing&, const juce::ValueTree& before) const;
    void invalidate() { pictureGeneration = syncGeneration = ~std::uint64_t {}; }
    Derived derive(const juce::ValueTree& item, const juce::ValueTree& source) const;
    orchestra::Playing playingOf(const juce::ValueTree& player, const juce::ValueTree& track) const;
    std::vector<juce::ValueTree> notesFor(const Derived&, const orchestra::Playing&) const;
    std::vector<dynamics::Mark> heardMarks(const juce::ValueTree& heard, const juce::ValueTree& source, double length) const;
    Performed perform(const Derived&, const juce::ValueTree& item, const juce::ValueTree& player, const juce::ValueTree& track, const Splits&) const;
    // Makes the part hold this; `compare` only tells whether it differs.
    bool writePart(juce::ValueTree part, const Performed&, bool compare = false) const;
    bool writeNotes(juce::ValueTree part, const std::vector<juce::ValueTree>& notes, bool compare = false) const;
    void nameRows(directions::Target&) const;
    juce::ValueTree addPart(const juce::ValueTree& source, const juce::ValueTree& track);
    void removePart(const juce::ValueTree& part);
    juce::Result change(const juce::String& step, juce::ValueTree item, const std::function<juce::Result(juce::ValueTree item)>&);
    juce::Result change(const juce::String& step, const std::function<juce::Result(juce::ValueTree item)>&);
    juce::Result applyRoles(juce::ValueTree item, const juce::ValueTree& track, unsigned roles);
    void applySourceMute(juce::ValueTree item);
    juce::Result release(juce::ValueTree item, juce::ValueTree player);
    juce::ValueTree newTrack(const juce::ValueTree& item, const juce::String& name, const juce::String& icon);
};
}
