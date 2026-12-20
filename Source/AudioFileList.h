#pragma once
#include "ProjectSession.h"
#include "ComposerTheme.h"
#include <map>
#include <set>

namespace composer
{
// D05: the Browser's Audio segment (board 3 of the Audio Editing canvas). The folders the composer added
// (per-user settings, never project data), each with its listed audio files and subfolders; folders fold
// with ▾/▸ and show how many files they hold. Rows follow PluginList's pattern: 22 px, field hover, the
// accent selection edge, the length and format as the caption, rate and channels in the tooltip. The details
// panel at the foot (D05 refinement, board 4) describes the selected file: format and sample format, rate
// (flagged when the project plays at another), channels, length, size and folder. The search
// filters file names across every folder and opens the folders that hold a match. A row or a Cmd
// multi-selection drags onto the arrangement; Return imports the selection onto the selected track at the
// playhead. A top-level folder's menu runs Show in Finder, Rescan Folder and Remove Folder from Browser.
class AudioFileList final : public juce::Component
{
public:
    explicit AudioFileList(ProjectSession&);
    ~AudioFileList() override;

    struct Row
    {
        enum class Kind { heading, folder, file };
        Kind kind = Kind::heading;
        juce::File file; // the folder, or the audio file
        juce::File root; // the top-level folder it belongs to
        int depth = 0, count = 0;
        bool open = false;
        juce::String headingText;
    };
    static juce::var dragDescription(const juce::Array<juce::File>&);
    static juce::Array<juce::File> filesFor(const juce::var& description);

    // Rereads every folder's files.
    void rescan();
    const std::vector<Row>& rows() const { return list; }
    void setSearch(const juce::String&);
    juce::String searchText() const { return search.getText(); }
    void selectRow(int index, juce::ModifierKeys mods = {});
    int selectedRow() const { return selected; }
    juce::Array<juce::File> selectedFiles() const;
    // The top-level folder the folder commands act on: the selected row's, or the one whose menu opened.
    juce::File targetFolder() const { return target; }
    void toggleFolder(int index);
    // Return: imports the selected files; false when no file is selected.
    bool activateSelected();
    juce::String captionFor(const juce::File&) const;
    juce::String tooltipFor(const juce::File&) const;
    // What the header says about a file, read once with the caption.
    struct Details
    {
        juce::String format;      // "WAV · 24-bit integer", "MP3 · compressed"
        double sampleRate = 0, seconds = 0;
        int channels = 0;
        juce::int64 bytes = 0;
        bool readable = false, converted = false; // converted: decoded to a 32-bit float WAV on import
    };
    Details detailsFor(const juce::File&) const;
    // The details panel's lines for the current selection, top to bottom.
    struct DetailLine
    {
        enum class Tone { title, value, flag, refused, note, path };
        Tone tone = Tone::value;
        juce::String label, text;
    };
    std::vector<DetailLine> detailLines() const;
    static juce::String rateText(double sampleRate);
    static juce::String lengthText(double seconds);
    juce::PopupMenu folderMenu() const;
    void showFolderMenu(int index);
    bool selectFile(const juce::File&);

    std::function<void(const juce::Array<juce::File>&)> onImport;
    std::function<void(int)> onCommand;
    std::function<juce::String(int)> commandShortcut;

    void paint(juce::Graphics&) override;
    void paintOverChildren(juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;

    class List;
    static constexpr int rowHeight = 22, searchHeight = 24, detailsHeight = 158;

private:
    friend class List;
    void rebuildRows();
    juce::Rectangle<int> rowBounds(int) const;
    int rowAt(juce::Point<int>) const;
    struct Info { juce::String caption, tooltip; Details details; };
    const Info& infoFor(const juce::File&) const;

    ProjectSession& session;
    std::unique_ptr<List> body;
    juce::Viewport scroller;
    juce::TextEditor search;
    juce::TextButton addButton { juce::String::fromUTF8("Add folder…") };
    std::vector<Row> list;
    std::map<juce::String, std::vector<juce::File>> scanned; // top folder path → its listed files
    std::vector<juce::File> projectFiles;
    std::set<juce::String> opened;                           // folder paths shown open
    std::set<juce::String> picked;                           // selected file paths
    mutable std::map<juce::String, Info> infos;
    mutable juce::AudioFormatManager formats;
    juce::File target;
    int selected = -1, hovered = -1;
};
}
