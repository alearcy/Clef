#pragma once
#include "ArticulationLibraries.h"
#include "ComposerStyleDialog.h"
#include "ComposerTheme.h"
#include "Orchestra.h"

// D154: the Orchestra view, left to right: the source and its clean-up, the voices and the players that play them, and
// their expression and the output. It shows Orchestra::picture() and turns gestures into Orchestra's changes; it keeps no model of its own.
namespace composer
{
class OrchestraView final : public juce::Component
{
public:
    OrchestraView(ProjectSession&, Orchestra&);
    ~OrchestraView() override;

    std::function<void()> onChanged;                             // the project changed: the host refreshes every view
    std::function<void(const juce::String&, bool error)> onStatus;
    std::function<void()> onDetach;
    std::function<void(const juce::ValueTree& part)> onOpenPart; // in the piano roll
    std::function<void(int command)> onCommand;
    // An audio source: how its Dettato controls stand, and what they do. `pending`: a change not in the project yet;
    // `kept`: the analysis they need is there; `running`: a transcription is.
    struct Dettato { std::optional<transcription::Settings> pending; bool kept = false, running = false; };
    std::function<Dettato()> hearing;
    std::function<void(const transcription::Settings&, bool released)> onHear;
    std::function<void()> onAdvanced;
    std::function<articulationmap::LibraryStore*()> libraries; // of Settings
    // The saved track presets by category; an entry calls back with its preset.
    std::function<juce::PopupMenu(std::function<void(const juce::ValueTree&, const juce::String&)>)> presetMenu;

    void refresh();                  // after a change of the project, or of the shown orchestration
    void movePlayhead(double beat);  // project beats, on every display frame
    void setDetached(bool);
    void takeKeys(); // the keyboard focus, once it is on screen

    // What commands act on.
    int voiceCount() const;
    juce::Result giveVoice(int number); // 1 is the top voice: the selected notes, else the selected track (given or taken)
    bool canGiveVoice(int number) const;
    void linkAgain(); // asks when written parts were edited

    bool keyPressed(const juce::KeyPress&) override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void lookAndFeelChanged() override;
    void mouseDown(const juce::MouseEvent&) override;

private:
    friend struct OrchestraUIChecks; friend struct OrchestraAudioChecks;
    class Source;
    class Palette;
    class Notes;
    class Keyboard;
    class Players;
    class PlayerRow;
    class Output;
    class DragNumber;
    // The columns shared by the keyboard and every player row.
    struct Columns { juce::Rectangle<int> icon, name, mute, solo, range, octave, doubling, status; };
    static Columns columns(int width);
    static constexpr int lowestKey = 21, highestKey = 108; // the piano's
    static float keyX(float pitch, juce::Rectangle<float> area)
    { return area.getX() + (pitch - lowestKey) / static_cast<float>(highestKey - lowestKey + 1) * area.getWidth(); }

    ProjectSession& session;
    Orchestra& orchestra;
    int picked = 0;                          // the role in hand
    std::vector<juce::ValueTree> selected;   // source notes
    bool onlyInUse = false, showRemoved = true;
    double lookBeat = 0;                     // where the numbers read the pitches, in the source's beats
    bool lookFromClick = false;
    std::array<int, orchestra::mostVoices> sounding {}; // the pitch of each role at lookBeat; -1 for none
    std::array<std::vector<std::pair<double, int>>, orchestra::mostVoices> lines; // each role's (start, pitch)

    std::unique_ptr<Source> source;
    std::unique_ptr<Palette> palette;
    std::unique_ptr<Notes> notes;
    std::unique_ptr<Keyboard> keyboard;
    std::unique_ptr<Players> players;
    std::unique_ptr<Output> output;
    std::unique_ptr<DragNumber> dragNumber;
    std::unique_ptr<style::NoticeBox> question;
    style::ScopedDialog libraryDialog;
    std::vector<std::unique_ptr<juce::TextButton>> counts; // Auto, 3, 4, 5, 6, and the menu of the others
    juce::TextButton followLines { "Follow lines" }, topDown { "Top down" }, newTrack, newEnsemble, allTracks { "All tracks" }, inUse { "In use" };
    style::DetachButton detach { "Open Orchestra in its own window" };
    juce::Rectangle<int> headingArea;

    // Where a player's row is, for the checks; no component when the row is out of view.
    struct RowPlace { juce::Component* row = nullptr; juce::Rectangle<float> range; std::vector<juce::Rectangle<float>> numbers; };
    RowPlace rowPlace(const juce::ValueTree& track) const;
    juce::Rectangle<float> noteBounds(const Orchestra::Note&) const;
    int rowsShown() const;
    int listHeight() const;

    const Orchestra::Picture& picture() const { return orchestra.picture(); }
    int numberOf(int role) const; // 1 for the top voice; 0 when the role is not there
    juce::Colour colourOf(int role) const { return style::colours::voices[static_cast<size_t>(role)]; }
    void apply(const juce::Result&, const juce::String& done = {});
    void setCount(int voices);
    void pick(int role);
    void selectNotes(std::vector<juce::ValueTree>);
    void look(double beat, bool fromClick);
    void readSounding();
    void showCountMenu();
    // The menu of a line of the articulation libraries, and its choice (null: No map).
    juce::PopupMenu libraryMenu(const Orchestra::Library&);
    void chooseLibrary(const std::vector<juce::ValueTree>& tracks, std::optional<articulationmap::Map>);
    void showNewTrackMenu();
    void showEnsembleMenu();
    void showNoteMenu();
    void showPlayerMenu(const juce::ValueTree& track);
    // Dragging a voice's number: from a player's range or from the list of voices (an invalid track).
    void dragVoice(int role, const juce::ValueTree& from, juce::Point<int> inView);
    void dropVoice(int role, const juce::ValueTree& from, juce::Point<int> inView, bool copy);
};
}
