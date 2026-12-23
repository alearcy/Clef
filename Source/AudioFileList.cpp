#include "AudioFileList.h"
#include "AudioMedia.h"
#include "Commands.h"

namespace composer
{
namespace
{
const juce::Identifier dragFiles { "composerAudioFiles" };
constexpr int indent = 10, depthStep = 12;

juce::Image dragChip(const juce::String& name)
{
    const auto font = style::font(12.0f);
    const int w = juce::roundToInt(juce::TextLayout::getStringWidth(font, name)) + 16;
    juce::Image image(juce::Image::ARGB, w, 22, true);
    juce::Graphics g(image);
    g.setColour(palette::field);
    g.fillRoundedRectangle(image.getBounds().toFloat(), 2.0f);
    g.setColour(palette::text);
    g.setFont(font);
    g.drawText(name, 8, 0, w - 16, 22, juce::Justification::centredLeft, false);
    return image;
}
juce::String clock(double seconds)
{
    const auto whole = static_cast<int>(std::round(seconds));
    return juce::String(whole / 60) + ":" + juce::String(whole % 60).paddedLeft('0', 2);
}
}

//==============================================================================
class AudioFileList::List final : public juce::Component, public juce::TooltipClient
{
public:
    explicit List(AudioFileList& owner) : browser(owner)
    {
        setTitle("Audio files");
        setWantsKeyboardFocus(true);
    }
    juce::String getTooltip() override
    {
        if (!juce::isPositiveAndBelow(browser.hovered, static_cast<int>(browser.list.size()))) return {};
        const auto& row = browser.list[static_cast<size_t>(browser.hovered)];
        return row.kind == Row::Kind::file ? browser.tooltipFor(row.file) : row.file.getFullPathName();
    }
    void paint(juce::Graphics& g) override
    {
        for (int i = 0; i < static_cast<int>(browser.list.size()); ++i)
        {
            const auto& row = browser.list[static_cast<size_t>(i)];
            const auto area = browser.rowBounds(i);
            if (!g.getClipBounds().intersects(area)) continue;
            if (row.kind == Row::Kind::heading)
            {
                g.setColour(palette::secondary);
                g.setFont(style::font(11.0f));
                g.drawText(row.headingText.isNotEmpty() ? row.headingText : "FOLDERS", area.withTrimmedLeft(indent), juce::Justification::bottomLeft, false);
                continue;
            }
            const bool picked = row.kind == Row::Kind::file ? browser.picked.count(row.file.getFullPathName()) > 0 : i == browser.selected;
            if (i == browser.hovered && !picked)
            {
                g.setColour(palette::field);
                g.fillRect(area);
            }
            if (picked)
            {
                g.setColour(palette::field);
                g.fillRect(area);
                g.setColour(palette::accent.withAlpha(0.8f));
                g.drawRect(area.toFloat().reduced(0.75f), 1.5f);
            }
            auto text = area.withTrimmedLeft(indent + row.depth * depthStep).withTrimmedRight(indent);
            if (row.kind == Row::Kind::folder)
            {
                style::drawDisclosure(g, text.removeFromLeft(18).toFloat(), row.open, palette::text);
                g.setColour(palette::text);
                g.setFont(style::font(12.0f).boldened());
                const auto name = row.file.getFileName();
                const int nameWidth = std::min(text.getWidth() - 30, juce::roundToInt(juce::TextLayout::getStringWidth(style::font(12.0f).boldened(), name)) + 4);
                g.drawText(name, text.removeFromLeft(std::max(0, nameWidth)), juce::Justification::centredLeft, true);
                g.setColour(palette::secondary);
                g.setFont(style::font(11.0f));
                g.drawText(juce::String(row.count), text.withTrimmedLeft(4), juce::Justification::centredLeft, false);
                continue;
            }
            const auto caption = browser.captionFor(row.file);
            g.setFont(style::font(style::metrics::small));
            g.setColour(palette::secondary);
            const int captionWidth = juce::roundToInt(juce::TextLayout::getStringWidth(style::font(style::metrics::small), caption)) + 6;
            g.drawText(caption, text.removeFromRight(captionWidth), juce::Justification::centredRight, false);
            g.setColour(palette::text);
            g.setFont(style::font(12.0f));
            g.drawText(row.file.getFileName(), text, juce::Justification::centredLeft, true);
        }
    }
    void mouseMove(const juce::MouseEvent& event) override { hover(browser.rowAt(event.getPosition())); }
    void mouseExit(const juce::MouseEvent&) override { hover(-1); }
    void mouseDown(const juce::MouseEvent& event) override
    {
        grabKeyboardFocus();
        dragging = false;
        const int index = browser.rowAt(event.getPosition());
        if (index < 0 || browser.list[static_cast<size_t>(index)].kind == Row::Kind::heading) return;
        const auto& row = browser.list[static_cast<size_t>(index)];
        if (event.mods.isPopupMenu())
        {
            browser.selectRow(index);
            if (row.kind == Row::Kind::folder && row.depth == 0) browser.showFolderMenu(index);
            return;
        }
        // Pressing a picked file keeps the multi-selection for a drag; a click collapses it on release.
        if (row.kind == Row::Kind::file && browser.picked.count(row.file.getFullPathName()) && !event.mods.isCommandDown()) return;
        browser.selectRow(index, event.mods);
        if (row.kind == Row::Kind::folder) browser.toggleFolder(index);
    }
    void mouseUp(const juce::MouseEvent& event) override
    {
        if (dragging || event.mods.isPopupMenu() || event.mods.isCommandDown() || event.mouseWasDraggedSinceMouseDown()) return;
        const int index = browser.rowAt(event.getPosition());
        if (index >= 0 && browser.list[static_cast<size_t>(index)].kind == Row::Kind::file && browser.picked.size() > 1)
            browser.selectRow(index);
    }
    void mouseDrag(const juce::MouseEvent& event) override
    {
        if (dragging || event.getDistanceFromDragStart() < 5) return;
        const auto files = browser.selectedFiles();
        if (files.isEmpty()) return;
        if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor(this))
        {
            dragging = true;
            const auto label = files.size() == 1 ? files[0].getFileName() : juce::String(files.size()) + " files";
            container->startDragging(dragDescription(files), this, juce::ScaledImage(dragChip(label)), false);
        }
    }
    void mouseDoubleClick(const juce::MouseEvent& event) override
    {
        const int index = browser.rowAt(event.getPosition());
        if (index >= 0 && browser.list[static_cast<size_t>(index)].kind == Row::Kind::file) browser.activateSelected();
    }
    bool keyPressed(const juce::KeyPress& key) override
    {
        const int count = static_cast<int>(browser.list.size());
        const auto move = [&](int direction)
        {
            for (int i = browser.selected + direction; i >= 0 && i < count; i += direction)
                if (browser.list[static_cast<size_t>(i)].kind != Row::Kind::heading) { browser.selectRow(i); return; }
        };
        if (key == juce::KeyPress::downKey) { move(1); return true; }
        if (key == juce::KeyPress::upKey) { move(-1); return true; }
        if (key == juce::KeyPress::returnKey) return browser.activateSelected();
        return false;
    }
private:
    void hover(int index)
    {
        if (browser.hovered == index) return;
        browser.hovered = index;
        repaint();
    }
    AudioFileList& browser;
    bool dragging = false;
};

//==============================================================================
AudioFileList::AudioFileList(ProjectSession& owner) : session(owner)
{
    setTitle("Audio");
    formats.registerBasicFormats();
    body = std::make_unique<List>(*this);
    scroller.setViewedComponent(body.get(), false);
    scroller.setScrollBarsShown(true, false);
    scroller.setScrollBarThickness(8);
    addAndMakeVisible(scroller);
    search.setTitle("Search audio files by name");
    search.setTextToShowWhenEmpty("Search audio", palette::secondary);
    search.setIndents(22, 4);
    search.onTextChange = [this] { rebuildRows(); };
    search.onEscapeKey = [this] { search.clear(); rebuildRows(); };
    search.onReturnKey = [this] { activateSelected(); };
    addAndMakeVisible(search);
    addButton.setTitle("Add a folder to the Browser's Audio segment");
    addButton.onClick = [this] { if (onCommand) onCommand(command::browserAddAudioFolder); };
    addChildComponent(addButton);
    rescan();
}
AudioFileList::~AudioFileList() = default;

juce::var AudioFileList::dragDescription(const juce::Array<juce::File>& files)
{
    juce::StringArray paths;
    for (const auto& file : files) paths.add(file.getFullPathName());
    auto* object = new juce::DynamicObject();
    object->setProperty(dragFiles, paths.joinIntoString("\n"));
    return juce::var(object);
}
juce::Array<juce::File> AudioFileList::filesFor(const juce::var& description)
{
    juce::Array<juce::File> files;
    if (!description.hasProperty(dragFiles)) return files;
    for (const auto& path : juce::StringArray::fromLines(description[dragFiles].toString()))
        if (juce::File::isAbsolutePath(path)) files.add(juce::File(path));
    return files;
}

void AudioFileList::rescan()
{
    scanned.clear();
    projectFiles.clear();
    infos.clear();
    for (const auto& folder : session.audioFolders())
    {
        auto& files = scanned[folder.getFullPathName()];
        if (!folder.isDirectory()) continue;
        for (const auto& entry : juce::RangedDirectoryIterator(folder, true, "*", juce::File::findFiles | juce::File::ignoreHiddenFiles))
            if (audioMedia::listed(entry.getFile()) && files.size() < 5000) files.push_back(entry.getFile());
        std::sort(files.begin(), files.end(), [](const juce::File& a, const juce::File& b)
                  { return a.getFullPathName().compareNatural(b.getFullPathName()) < 0; });
    }
    std::set<juce::String> seen;
    const auto addProjectFile = [&](const juce::File& file)
    {
        if (file.existsAsFile() && audioMedia::listed(file) && seen.insert(file.getFullPathName()).second && projectFiles.size() < 5000)
            projectFiles.push_back(file);
    };
    for (const auto& part : session.parts())
        if (part.audio)
            if (const auto view = session.audioPart(part.identity))
                addProjectFile(view->file);
    if (const auto audioDir = session.mediaRoot().getChildFile("Audio"); audioDir.isDirectory())
        for (const auto& entry : juce::RangedDirectoryIterator(audioDir, true, "*", juce::File::findFiles | juce::File::ignoreHiddenFiles))
            addProjectFile(entry.getFile());
    std::sort(projectFiles.begin(), projectFiles.end(), [](const juce::File& a, const juce::File& b)
              { return a.getFileName().compareNatural(b.getFileName()) < 0; });
    rebuildRows();
}
void AudioFileList::setSearch(const juce::String& text)
{
    search.setText(text, false);
    rebuildRows();
}

void AudioFileList::rebuildRows()
{
    const auto previous = juce::isPositiveAndBelow(selected, static_cast<int>(list.size())) ? list[static_cast<size_t>(selected)].file : juce::File();
    const auto query = search.getText().trim();
    list.clear();
    const auto folders = session.audioFolders();
    if (!folders.isEmpty()) list.push_back({ Row::Kind::heading });
    for (const auto& root : folders)
    {
        const auto found = scanned.find(root.getFullPathName());
        const auto& files = found != scanned.end() ? found->second : std::vector<juce::File> {};
        std::vector<juce::File> shown;
        for (const auto& file : files)
            if (query.isEmpty() || file.getFileName().containsIgnoreCase(query)) shown.push_back(file);
        if (query.isNotEmpty() && shown.empty()) continue;
        // One folder row per directory on the way to each shown file; files follow their folder.
        std::function<void(const juce::File&, int)> add = [&](const juce::File& dir, int depth)
        {
            int count = 0;
            for (const auto& file : shown) if (file.isAChildOf(dir)) ++count;
            const bool open = query.isNotEmpty() || opened.count(dir.getFullPathName()) > 0;
            list.push_back({ Row::Kind::folder, dir, root, depth, count, open });
            if (!open) return;
            juce::Array<juce::File> subfolders;
            for (const auto& file : shown)
                if (file.isAChildOf(dir) && file.getParentDirectory() != dir)
                {
                    auto child = file.getParentDirectory();
                    while (child.getParentDirectory() != dir) child = child.getParentDirectory();
                    subfolders.addIfNotAlreadyThere(child);
                }
            std::sort(subfolders.begin(), subfolders.end(), [](const juce::File& a, const juce::File& b)
                      { return a.getFileName().compareNatural(b.getFileName()) < 0; });
            for (const auto& child : subfolders) add(child, depth + 1);
            for (const auto& file : shown)
                if (file.getParentDirectory() == dir) list.push_back({ Row::Kind::file, file, root, depth + 1 });
        };
        add(root, 0);
    }
    std::vector<juce::File> shownProject;
    for (const auto& file : projectFiles)
        if (query.isEmpty() || file.getFileName().containsIgnoreCase(query)) shownProject.push_back(file);
    if (!shownProject.empty())
    {
        list.push_back({ Row::Kind::heading, {}, {}, 0, 0, false, "PROJECT AUDIO" });
        for (const auto& file : shownProject)
            list.push_back({ Row::Kind::file, file, {}, 0 });
    }
    selected = -1;
    for (int i = 0; i < static_cast<int>(list.size()); ++i)
        if (previous != juce::File() && list[static_cast<size_t>(i)].file == previous) selected = i;
    if (query.isNotEmpty() && selected < 0)
        for (int i = 0; i < static_cast<int>(list.size()); ++i)
            if (list[static_cast<size_t>(i)].kind == Row::Kind::file) { selectRow(i); break; }
    addButton.setVisible(folders.isEmpty() && projectFiles.empty());
    resized();
    if (body) body->repaint();
    repaint();
}

juce::Rectangle<int> AudioFileList::rowBounds(int index) const
{
    int y = 0;
    for (int i = 0; i < index && i < static_cast<int>(list.size()); ++i) y += list[static_cast<size_t>(i)].kind == Row::Kind::heading ? rowHeight + 6 : rowHeight;
    const int h = index < static_cast<int>(list.size()) && list[static_cast<size_t>(index)].kind == Row::Kind::heading ? rowHeight + 6 : rowHeight;
    return { 0, y, body ? body->getWidth() : getWidth(), h };
}
int AudioFileList::rowAt(juce::Point<int> point) const
{
    for (int i = 0; i < static_cast<int>(list.size()); ++i)
        if (rowBounds(i).contains(point)) return i;
    return -1;
}

void AudioFileList::selectRow(int index, juce::ModifierKeys mods)
{
    if (!juce::isPositiveAndBelow(index, static_cast<int>(list.size())) || list[static_cast<size_t>(index)].kind == Row::Kind::heading)
    {
        selected = -1;
        picked.clear();
        if (body) body->repaint();
        repaint();
        return;
    }
    const auto& row = list[static_cast<size_t>(index)];
    if (row.kind == Row::Kind::file && mods.isCommandDown())
    {
        const auto path = row.file.getFullPathName();
        if (picked.count(path) && picked.size() > 1) picked.erase(path);
        else picked.insert(path);
    }
    else
    {
        picked.clear();
        if (row.kind == Row::Kind::file) picked.insert(row.file.getFullPathName());
    }
    selected = index;
    target = row.root;
    scroller.setViewPosition(0, std::clamp(scroller.getViewPositionY(), rowBounds(selected).getBottom() - scroller.getHeight(), rowBounds(selected).getY()));
    if (body) body->repaint();
    repaint();
}
bool AudioFileList::selectFile(const juce::File& file)
{
    if (!file.existsAsFile()) return false;
    if (search.getText().isNotEmpty())
    {
        search.setText({}, juce::dontSendNotification);
        rebuildRows();
    }
    const auto targetPath = file.getFullPathName();
    for (int i = 0; i < static_cast<int>(list.size()); ++i)
        if (list[static_cast<size_t>(i)].kind == Row::Kind::file
            && list[static_cast<size_t>(i)].file.getFullPathName() == targetPath)
        {
            selectRow(i);
            return true;
        }
    return false;
}
juce::Array<juce::File> AudioFileList::selectedFiles() const
{
    juce::Array<juce::File> files;
    for (const auto& row : list)
        if (row.kind == Row::Kind::file && picked.count(row.file.getFullPathName())) files.add(row.file);
    return files;
}
void AudioFileList::toggleFolder(int index)
{
    if (!juce::isPositiveAndBelow(index, static_cast<int>(list.size())) || list[static_cast<size_t>(index)].kind != Row::Kind::folder) return;
    if (search.getText().trim().isNotEmpty()) return; // a search keeps every matching folder open
    const auto path = list[static_cast<size_t>(index)].file.getFullPathName();
    if (opened.count(path)) opened.erase(path); else opened.insert(path);
    rebuildRows();
}
bool AudioFileList::activateSelected()
{
    const auto files = selectedFiles();
    if (files.isEmpty()) return false;
    if (onImport) onImport(files);
    return true;
}

const AudioFileList::Info& AudioFileList::infoFor(const juce::File& file) const
{
    const auto key = file.getFullPathName();
    if (const auto found = infos.find(key); found != infos.end()) return found->second;
    Info info;
    auto format = file.getFileExtension().trimCharactersAtStart(".").toUpperCase();
    if (format == "AIF") format = "AIFF";
    info.details.bytes = file.getSize();
    info.details.converted = !audioMedia::copiedUnchanged(file);
    if (std::unique_ptr<juce::AudioFormatReader> reader { formats.createReaderFor(file) })
    {
        const auto seconds = reader->sampleRate > 0 ? static_cast<double>(reader->lengthInSamples) / reader->sampleRate : 0;
        // Lossy formats have no sample format of their own: their decoder's is not the file's.
        static const juce::StringArray lossy { "MP3", "M4A", "AAC", "OGG" };
        info.details.format = format + juce::String::fromUTF8(" · ")
                            + (lossy.contains(format) ? juce::String("compressed")
                               : juce::String(static_cast<int>(reader->bitsPerSample)) + "-bit " + (reader->usesFloatingPointData ? "float" : "integer"));
        info.details.sampleRate = reader->sampleRate;
        info.details.seconds = seconds;
        info.details.channels = static_cast<int>(reader->numChannels);
        info.details.readable = true;
        info.caption = clock(seconds) + juce::String::fromUTF8(" · ") + format;
        info.tooltip = file.getFileName() + juce::String::fromUTF8(" · ") + juce::String(reader->sampleRate / 1000.0, 1) + " kHz"
                     + juce::String::fromUTF8(" · ") + (reader->numChannels == 1 ? "Mono" : reader->numChannels == 2 ? "Stereo"
                                                        : juce::String(static_cast<int>(reader->numChannels)) + " channels");
    }
    else
    {
        info.caption = format;
        info.tooltip = file.getFileName() + juce::String::fromUTF8(" · unreadable");
    }
    return infos.emplace(key, info).first->second;
}
juce::String AudioFileList::captionFor(const juce::File& file) const { return infoFor(file).caption; }
juce::String AudioFileList::tooltipFor(const juce::File& file) const { return infoFor(file).tooltip; }
AudioFileList::Details AudioFileList::detailsFor(const juce::File& file) const { return infoFor(file).details; }

juce::String AudioFileList::rateText(double sampleRate)
{
    // 48 kHz, 44.1 kHz, 22.05 kHz: the digits the rate needs, no trailing zeros.
    auto text = juce::String(sampleRate / 1000.0, 3);
    while (text.endsWithChar('0')) text = text.dropLastCharacters(1);
    if (text.endsWithChar('.')) text = text.dropLastCharacters(1);
    return text + " kHz";
}
juce::String AudioFileList::lengthText(double seconds)
{
    const auto ms = juce::roundToInt(std::max(0.0, seconds) * 1000.0);
    return juce::String(ms / 3600000) + ":" + juce::String((ms / 60000) % 60).paddedLeft('0', 2) + ":"
         + juce::String((ms / 1000) % 60).paddedLeft('0', 2) + "." + juce::String(ms % 1000).paddedLeft('0', 3);
}
std::vector<AudioFileList::DetailLine> AudioFileList::detailLines() const
{
    using Tone = DetailLine::Tone;
    std::vector<DetailLine> lines;
    const auto picks = selectedFiles();
    if (picks.isEmpty())
    {
        lines.push_back({ Tone::note, {}, "Select a file to see its details." });
        return lines;
    }
    if (picks.size() > 1)
    {
        double seconds = 0;
        juce::int64 bytes = 0;
        for (const auto& file : picks) { const auto details = detailsFor(file); seconds += details.seconds; bytes += details.bytes; }
        lines.push_back({ Tone::title, {}, juce::String(picks.size()) + " files selected" });
        lines.push_back({ Tone::value, "Length", lengthText(seconds) + " in all" });
        lines.push_back({ Tone::value, "Size", juce::File::descriptionOfSizeInBytes(bytes) + " in all" });
        return lines;
    }
    const auto& file = picks[0];
    const auto details = detailsFor(file);
    lines.push_back({ Tone::title, {}, file.getFileName() });
    if (!details.readable)
    {
        lines.push_back({ Tone::refused, "Format", "Unreadable" });
        lines.push_back({ Tone::value, "Size", juce::File::descriptionOfSizeInBytes(details.bytes) });
    }
    else
    {
        lines.push_back({ Tone::value, "Format", details.format });
        lines.push_back({ Tone::value, "Rate", rateText(details.sampleRate) });
        // The project plays at the device's rate; another rate is resampled in real time.
        if (const auto project = session.displaySampleRate(); project > 0 && std::abs(project - details.sampleRate) > 0.5)
            lines.push_back({ Tone::flag, {}, "Project runs at " + rateText(project) + ": resampled" });
        if (details.channels > 2) lines.push_back({ Tone::refused, "Channels", juce::String(details.channels) + juce::String::fromUTF8(" · can't be imported") });
        else lines.push_back({ Tone::value, "Channels", details.channels == 1 ? "Mono" : "Stereo" });
        lines.push_back({ Tone::value, "Length", lengthText(details.seconds) });
        lines.push_back({ Tone::value, "Size", juce::File::descriptionOfSizeInBytes(details.bytes) });
        if (details.converted && details.channels <= 2) lines.push_back({ Tone::note, {}, "Converted to a 32-bit float WAV on import" });
    }
    auto folder = file.getParentDirectory().getFullPathName();
    if (const auto home = juce::File::getSpecialLocation(juce::File::userHomeDirectory).getFullPathName(); folder.startsWith(home + "/"))
        folder = "~" + folder.substring(home.length());
    lines.push_back({ Tone::path, {}, folder });
    return lines;
}

juce::PopupMenu AudioFileList::folderMenu() const
{
    juce::PopupMenu menu;
    const auto add = [&](int id, const juce::String& label, bool danger = false)
    {
        juce::PopupMenu::Item item(label);
        item.itemID = id;
        if (danger) item.colour = palette::danger;
        if (commandShortcut) item.shortcutKeyDescription = commandShortcut(id);
        menu.addItem(std::move(item));
    };
    add(command::browserShowAudioFolder, "Show in Finder");
    add(command::browserRescanAudioFolder, "Rescan Folder");
    menu.addSeparator();
    add(command::browserRemoveAudioFolder, "Remove Folder from Browser", true);
    return menu;
}
void AudioFileList::showFolderMenu(int index)
{
    if (!juce::isPositiveAndBelow(index, static_cast<int>(list.size()))) return;
    target = list[static_cast<size_t>(index)].root;
    auto menu = folderMenu();
    menu.setLookAndFeel(&getLookAndFeel());
    juce::Component::SafePointer<AudioFileList> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(body.get()).withMousePosition(),
                       [safe](int id) { if (safe && id != 0 && safe->onCommand) safe->onCommand(id); });
}

void AudioFileList::paint(juce::Graphics& g)
{
    if (session.audioFolders().isEmpty() && projectFiles.empty())
    {
        g.setColour(palette::secondary);
        g.setFont(style::font(11.0f));
        g.drawFittedText("Add a folder to browse its audio files. Folders are yours, not the project's: they stay in every project.",
                         juce::Rectangle<int>(10, searchHeight + 16, getWidth() - 20, 32), juce::Justification::topLeft, 2, 1.0f);
        return;
    }
    // The details panel: a divider, then one line per detail (board 4).
    auto area = juce::Rectangle<int>(10, getHeight() - detailsHeight, getWidth() - 20, detailsHeight);
    g.setColour(palette::divider);
    g.fillRect(area.removeFromTop(1));
    area.removeFromTop(8);
    using Tone = DetailLine::Tone;
    const auto lines = detailLines();
    for (const auto& line : lines)
    {
        switch (line.tone)
        {
            case Tone::title:
                g.setColour(palette::text);
                g.setFont(style::font(12.0f).boldened());
                g.drawText(line.text, area.removeFromTop(19).withTrimmedBottom(3), juce::Justification::centredLeft, true);
                break;
            case Tone::value:
            case Tone::refused:
            {
                auto row = area.removeFromTop(16);
                g.setFont(style::font(11.0f));
                g.setColour(palette::secondary);
                g.drawText(line.label, row.removeFromLeft(62), juce::Justification::centredLeft, false);
                g.setColour(line.tone == Tone::refused ? palette::danger : palette::text);
                g.drawText(line.text, row, juce::Justification::centredLeft, true);
                break;
            }
            case Tone::flag:
            {
                auto row = area.removeFromTop(14).withTrimmedLeft(62);
                style::drawIcon(g, style::Icon::warning, row.removeFromLeft(10).withSizeKeepingCentre(10, 10).toFloat(), style::colours::solo);
                row.removeFromLeft(4);
                g.setColour(palette::secondary);
                g.setFont(style::font(style::metrics::small));
                g.drawText(line.text, row, juce::Justification::centredLeft, true);
                break;
            }
            case Tone::note:
                g.setColour(palette::secondary);
                g.setFont(style::font(style::metrics::small));
                g.drawText(line.text, area.removeFromTop(14), juce::Justification::centredLeft, true);
                break;
            case Tone::path:
                g.setColour(palette::secondary);
                g.setFont(style::font(style::metrics::small));
                g.drawText(line.text, area.removeFromTop(17).withTrimmedTop(3), juce::Justification::centredLeft, true);
                break;
        }
    }
}
void AudioFileList::paintOverChildren(juce::Graphics& g)
{
    const auto glass = juce::Rectangle<float>(12.0f, 12.0f).withPosition(search.getX() + 7.0f, search.getY() + (searchHeight - 12) * 0.5f);
    g.setColour(palette::secondary);
    g.drawEllipse(glass.withSize(8.0f, 8.0f), 1.3f);
    g.drawLine(glass.getX() + 7.0f, glass.getY() + 7.0f, glass.getRight(), glass.getBottom(), 1.3f);
}
void AudioFileList::resized()
{
    search.setBounds(8, 0, std::max(0, getWidth() - 16), searchHeight);
    addButton.setBounds(10, searchHeight + 56, 120, 24);
    const int top = searchHeight + 8;
    scroller.setBounds(0, top, getWidth(), std::max(0, getHeight() - top - detailsHeight));
    int total = 0;
    for (const auto& row : list) total += row.kind == Row::Kind::heading ? rowHeight + 6 : rowHeight;
    if (body) body->setSize(scroller.getMaximumVisibleWidth(), std::max(total + 40, scroller.getHeight()));
}
void AudioFileList::visibilityChanged() { if (isShowing()) rescan(); }
}
