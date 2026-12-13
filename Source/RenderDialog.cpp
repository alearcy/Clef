#include "RenderDialog.h"
#include <set>

namespace composer
{
namespace rx = renderExport;
namespace
{
constexpr int pad = 20, rowH = 22, gapH = 13, labelW = 120, captionH = 16;
const juce::String masterId { "" };

juce::String clock(double seconds)
{
    const auto whole = std::max(0.0, seconds);
    const auto minutes = static_cast<int>(whole / 60.0);
    return juce::String(minutes) + ":" + juce::String(whole - minutes * 60.0, 1).paddedLeft('0', 4);
}
juce::String minus(juce::String text) { return text.replace("-", juce::String::fromUTF8("\xe2\x88\x92")); }

void lightChoice(juce::TextButton* buttons, size_t count, int chosen)
{
    for (size_t i = 0; i < count; ++i) buttons[i].setToggleState(static_cast<int>(i) == chosen, juce::dontSendNotification);
}
void paintCheck(juce::Graphics& g, juce::Rectangle<float> box, bool on, bool enabled)
{
    g.setColour(palette::field);
    g.fillRoundedRectangle(box, 2.0f);
    g.setColour(enabled ? style::colours::controlEdge : palette::divider);
    g.drawRoundedRectangle(box.reduced(0.5f), 2.0f, 1.0f);
    if (!on) return;
    juce::Path tick;
    tick.startNewSubPath(box.getX() + box.getWidth() * 0.18f, box.getY() + box.getHeight() * 0.52f);
    tick.lineTo(box.getX() + box.getWidth() * 0.42f, box.getY() + box.getHeight() * 0.74f);
    tick.lineTo(box.getRight() - box.getWidth() * 0.16f, box.getY() + box.getHeight() * 0.22f);
    g.setColour(enabled ? palette::accent : palette::disabled);
    g.strokePath(tick, juce::PathStrokeType(1.6f));
}
}

// The sources: one 24-pixel row per source, the mix first; a click ticks or unticks, a folder's triangle folds it.
struct RenderDialog::SourceList final : juce::Component
{
    explicit SourceList(RenderDialog& d) : dialog(d) { setTitle("Render sources"); setWantsKeyboardFocus(false); }
    static constexpr int rowHeight = 24;
    struct Row { juce::String id; const ProjectSession::RenderSource* source = nullptr; };
    std::vector<Row> rows;
    std::set<juce::String> folded;
    RenderDialog& dialog;

    void rebuild()
    {
        rows.clear();
        rows.push_back({ masterId, nullptr });
        for (const auto& s : dialog.sources)
        {
            // Hidden while any enclosing visual folder is folded.
            bool hidden = false;
            for (auto parent = s.parent; parent.isNotEmpty() && !hidden;)
            {
                hidden = folded.count(parent) > 0;
                const auto it = std::find_if(dialog.sources.begin(), dialog.sources.end(), [&](const auto& f) { return f.id == juce::String("folder:") + parent; });
                parent = it != dialog.sources.end() ? it->parent : juce::String();
            }
            if (!hidden) rows.push_back({ s.id, &s });
        }
        setSize(getWidth(), static_cast<int>(rows.size()) * rowHeight + 8);
        repaint();
    }
    bool ticked(const Row& r) const { return r.source == nullptr ? dialog.current.mix : dialog.current.sources.contains(r.id); }
    void paint(juce::Graphics& g) override
    {
        g.fillAll(palette::canvas);
        int y = 4;
        for (const auto& r : rows)
        {
            auto line = juce::Rectangle<int>(0, y, getWidth(), rowHeight);
            y += rowHeight;
            if (ticked(r) && r.source == nullptr) { g.setColour(palette::field); g.fillRect(line); }
            const int depth = r.source ? r.source->depth : 0;
            line.removeFromLeft(10 + depth * 16);
            const bool muted = r.source && r.source->muted;
            paintCheck(g, line.removeFromLeft(13).withSizeKeepingCentre(13, 13).toFloat(), ticked(r), true);
            line.removeFromLeft(7);
            if (r.source && r.source->kind == ProjectSession::RenderSource::Kind::folder)
            {
                g.setColour(palette::secondary);
                g.setFont(style::font(10.0f));
                const auto id = r.id.fromFirstOccurrenceOf("folder:", false, false);
                g.drawText(folded.count(id) ? juce::String::fromUTF8("\xe2\x96\xb8") : juce::String::fromUTF8("\xe2\x96\xbe"), line.removeFromLeft(10), juce::Justification::centred, false);
                line.removeFromLeft(5);
            }
            const auto colour = r.source ? r.source->colour : palette::accent;
            g.setColour(muted ? colour.withMultipliedAlpha(0.5f) : colour);
            g.fillRoundedRectangle(line.removeFromLeft(3).withSizeKeepingCentre(3, 14).toFloat(), 1.0f);
            line.removeFromLeft(7);
            juce::String kind = "stereo";
            if (r.source)
            {
                using K = ProjectSession::RenderSource::Kind;
                const auto& s = *r.source;
                kind = s.kind == K::folder ? "folder " + juce::String::fromUTF8("\xc2\xb7 ") + juce::String(s.members)
                     : s.kind == K::bus ? (s.members > 0 ? "bus " + juce::String::fromUTF8("\xc2\xb7 ") + juce::String(s.members) : juce::String("bus"))
                     : s.kind == K::fx ? juce::String("FX return") : juce::String("track");
                if (muted) kind = "muted";
            }
            g.setFont(style::font(10.0f));
            const auto kindWidth = juce::roundToInt(juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), kind)) + 18;
            auto kindArea = line.removeFromRight(kindWidth);
            g.setColour(palette::secondary);
            g.drawText(kind, kindArea.withTrimmedRight(10), juce::Justification::centredRight, false);
            const auto name = r.source ? r.source->name : juce::String("Master mix");
            g.setFont(r.source ? style::font() : style::font().boldened());
            g.setColour(muted ? palette::disabled : palette::text);
            const auto nameWidth = std::min(line.getWidth() - 22, juce::roundToInt(juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), name)) + 2);
            g.drawText(name, line.removeFromLeft(nameWidth), juce::Justification::centredLeft, true);
            if (muted)
            {
                line.removeFromLeft(6);
                const auto badge = line.removeFromLeft(14).withSizeKeepingCentre(14, 14).toFloat();
                g.setColour(palette::selection);
                g.fillRoundedRectangle(badge, 2.0f);
                g.setColour(foregroundOn(palette::selection));
                g.setFont(style::font(10.0f).boldened());
                g.drawText("M", badge, juce::Justification::centred, false);
            }
        }
    }
    void mouseDown(const juce::MouseEvent& e) override
    {
        const auto index = (e.y - 4) / rowHeight;
        if (index < 0 || index >= static_cast<int>(rows.size())) return;
        const auto& r = rows[static_cast<size_t>(index)];
        const int depth = r.source ? r.source->depth : 0;
        const int triangle = 10 + depth * 16 + 13 + 7;
        if (r.source && r.source->kind == ProjectSession::RenderSource::Kind::folder && e.x >= triangle && e.x < triangle + 14)
        {
            const auto id = r.id.fromFirstOccurrenceOf("folder:", false, false);
            if (!folded.erase(id)) folded.insert(id);
            rebuild();
            return;
        }
        auto& s = dialog.current;
        if (r.source == nullptr) s.mix = !s.mix;
        else if (s.sources.contains(r.id)) s.sources.removeString(r.id);
        else
        {
            // Kept in tree order, so the files come out in arrangement order.
            juce::StringArray ordered;
            for (const auto& src : dialog.sources) if (src.id == r.id || s.sources.contains(src.id)) ordered.add(src.id);
            s.sources = ordered;
        }
        dialog.changed();
    }
};

RenderDialog::RenderDialog(ProjectSession& owner, rx::Settings initial) : session(owner), current(std::move(initial))
{
    setTitle("Render");
    setWantsKeyboardFocus(true);
    sources = session.renderSources();
    lame = rx::lameExecutable(session.lamePath());
    list = std::make_unique<SourceList>(*this);
    listView.setViewedComponent(list.get(), false);
    listView.setScrollBarsShown(true, false);
    addAndMakeVisible(listView);

    presetButton.onClick = [this] { showPresets(); };
    presetButton.setTooltip("Choose a saved preset");
    savePreset.setButtonText("Save");
    savePreset.setTooltip("Save these settings as a preset in the project");
    savePreset.onClick = [this] { askPresetName(); };
    selectedTracks.setButtonText("Selected tracks");
    selectedTracks.setTooltip("Tick the tracks selected in the arrangement, untick the others");
    selectedTracks.onClick = [this] {
        juce::StringArray ids;
        for (const auto& track : session.selectedTrackIdentities())
            for (const auto& s : sources)
                if (s.kind != ProjectSession::RenderSource::Kind::folder && s.name == session.trackName(track)) ids.addIfNotAlreadyThere(s.id);
        current.sources = ids;
        changed();
    };
    noSources.setButtonText("None");
    noSources.setTooltip("Untick every stem (the master mix stays as it is)");
    noSources.onClick = [this] { current.sources.clear(); changed(); };
    for (auto* b : { &presetButton, &savePreset, &selectedTracks, &noSources }) addAndMakeVisible(*b);

    const juce::StringArray rangeNames { "Project", "Loop", "Selection", "Markers" };
    for (int i = 0; i < 4; ++i)
    {
        rangeButtons[static_cast<size_t>(i)].setButtonText(rangeNames[i]);
        rangeButtons[static_cast<size_t>(i)].onClick = [this, i] { current.range = static_cast<rx::RangeKind>(i); changed(); };
        formatButtons[static_cast<size_t>(i)].setButtonText(rx::formatName(static_cast<rx::Format>(i)));
        formatButtons[static_cast<size_t>(i)].onClick = [this, i] {
            current.format = static_cast<rx::Format>(i);
            if (!rx::bitDepthAllowed(current.format, current.bitDepth)) current.bitDepth = 24;
            changed();
        };
    }
    modeButtons[0].setButtonText("Offline");
    modeButtons[1].setButtonText("Real time");
    for (int i = 0; i < 2; ++i) modeButtons[static_cast<size_t>(i)].onClick = [this, i] { current.realTime = i == 1; changed(); };
    const int bits[] = { 16, 24, 32 };
    const juce::StringArray bitNames { "16-bit", "24-bit", "32-bit float" }, normaliseNames { "Off", "Peak", "LUFS" };
    for (int i = 0; i < 3; ++i)
    {
        bitsButtons[static_cast<size_t>(i)].setButtonText(bitNames[i]);
        bitsButtons[static_cast<size_t>(i)].onClick = [this, b = bits[i]] {
            current.bitDepth = b;
            current.dither = b == 16; // TPDF by default at 16 bits only
            changed();
        };
        normaliseButtons[static_cast<size_t>(i)].setButtonText(normaliseNames[i]);
        normaliseButtons[static_cast<size_t>(i)].onClick = [this, i] { current.normalise = static_cast<rx::Normalise>(i); changed(); };
    }
    const int kbps[] = { 128, 192, 256, 320 };
    for (int i = 0; i < 4; ++i)
    {
        auto& b = kbpsButtons[static_cast<size_t>(i)];
        b.setButtonText(juce::String(kbps[i]) + " kb/s");
        b.setTooltip("MP3 at " + juce::String(kbps[i]) + " kb/s CBR");
        b.onClick = [this, k = kbps[i]] { current.mp3Kbps = k; changed(); };
        addChildComponent(b);
    }
    for (auto& b : rangeButtons) addAndMakeVisible(b);
    for (auto& b : formatButtons) addAndMakeVisible(b);
    for (auto& b : modeButtons) addAndMakeVisible(b);
    for (auto& b : bitsButtons) addAndMakeVisible(b);
    for (auto& b : normaliseButtons) addAndMakeVisible(b);

    rateButton.setTooltip("The sample rate of the files");
    rateButton.onClick = [this] {
        juce::PopupMenu menu;
        const auto device = juce::String(session.engineSampleRate() / 1000.0, 1);
        menu.addItem(1, "Project rate (" + device + " kHz)", true, current.sampleRate == 0);
        for (int i = 0; i < rx::rates.size(); ++i)
        {
            const auto rate = rx::rates[i].getDoubleValue();
            menu.addItem(10 + i, juce::String(rate / 1000.0, rate == 44100 || rate == 88200 ? 1 : 0) + " kHz", true, current.sampleRate == rate);
        }
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&rateButton), [safe = juce::Component::SafePointer<RenderDialog>(this)](int id) {
            if (!safe || id == 0) return;
            safe->current.sampleRate = id == 1 ? 0.0 : rx::rates[id - 10].getDoubleValue();
            safe->changed();
        });
    };
    addAndMakeVisible(rateButton);

    const auto slider = [this](juce::Slider& s, const juce::String& name, double low, double high, double fallback, std::function<void(double)> set) {
        s.setRange(low, high, 0.1);
        style::makeValueSlider(s, fallback);
        s.setTextBoxStyle(juce::Slider::TextBoxRight, false, 78, rowH);
        s.setTitle(name);
        s.onValueChange = [this, &s, set = std::move(set)] { set(s.getValue()); changed(); };
        addAndMakeVisible(s);
    };
    slider(tail, "Tail", 0.0, rx::maximumTail, 2.0, [this](double v) { current.tailSeconds = v; });
    tail.setSkewFactorFromMidPoint(5.0);
    tail.textFromValueFunction = [](double v) { return juce::String(v, 1) + " s"; };
    tail.valueFromTextFunction = [](const juce::String& t) { return t.retainCharacters("0123456789.").getDoubleValue(); };
    slider(target, "Target", -36.0, 0.0, -1.0, [this](double v) { (current.normalise == rx::Normalise::lufs ? current.lufsTarget : current.peakTarget) = v; });
    slider(ceiling, "Ceiling", -12.0, 0.0, -1.0, [this](double v) { current.ceiling = v; });
    const auto parse = [](const juce::String& t) { return t.replace(juce::String::fromUTF8("\xe2\x88\x92"), "-").retainCharacters("-0123456789.").getDoubleValue(); };
    target.valueFromTextFunction = parse;
    ceiling.valueFromTextFunction = parse;
    ceiling.textFromValueFunction = [](double v) { return minus(juce::String(v, 1)) + " dBTP"; };

    truePeak.onClick = [this] { current.truePeak = truePeak.getToggleState(); changed(); };
    truePeak.setTooltip("Measure the peak 4x oversampled (true peak)");
    common.onClick = [this] { current.commonGain = common.getToggleState(); changed(); };
    common.setTooltip("One gain for every file of a range, so the stems keep their balance");
    dither.onClick = [this] { current.dither = dither.getToggleState(); changed(); };
    importTracks.onClick = [this] { current.importTracks = importTracks.getToggleState(); changed(); };
    importTracks.setTooltip("Add the rendered files as new audio tracks at the range start (one Undo step)");
    reveal.onClick = [this] { current.reveal = reveal.getToggleState(); changed(); };
    reveal.setTooltip("Show the files in Finder when the render is done");
    for (auto* t : { &truePeak, &common, &dither, &importTracks, &reveal }) addAndMakeVisible(*t);

    folder.setReadOnly(true);
    folder.setTitle("Render folder");
    folder.setCaretVisible(false);
    addAndMakeVisible(folder);
    chooseFolder.setButtonText(juce::String::fromUTF8("Choose\xe2\x80\xa6"));
    chooseFolder.onClick = [this] {
        chooser = std::make_unique<juce::FileChooser>("Render folder", session.renderFolder(current));
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                             [safe = juce::Component::SafePointer<RenderDialog>(this)](const juce::FileChooser& c) {
                                 if (!safe || c.getResult() == juce::File()) return;
                                 safe->current.folder = c.getResult().getFullPathName();
                                 safe->changed();
                             });
    };
    addAndMakeVisible(chooseFolder);
    pattern.setTitle("File name pattern");
    pattern.onTextChange = [this] { current.pattern = pattern.getText(); changed(); };
    addAndMakeVisible(pattern);
    const juce::StringArray tokenNames { "$project", "$range", "$source", "$index", "$date", "$time" };
    for (int i = 0; i < 6; ++i)
    {
        auto& b = tokens[static_cast<size_t>(i)];
        b.setButtonText(tokenNames[i]);
        b.setTooltip("Insert " + tokenNames[i] + " into the name");
        b.setWantsKeyboardFocus(false);
        b.onClick = [this, t = tokenNames[i]] { pattern.insertTextAtCaret(t); };
        addAndMakeVisible(b);
    }

    cancel.setButtonText("Cancel");
    cancel.onClick = [this] { if (onCancel) onCancel(); };
    render.setColour(juce::TextButton::buttonColourId, palette::content);
    render.onClick = [this] { if (render.isEnabled() && onRender) onRender(current); };
    addAndMakeVisible(cancel);
    addAndMakeVisible(render);
    setSize(width, height);
    refresh();
}

RenderDialog::~RenderDialog() { listView.setViewedComponent(nullptr, false); }

void RenderDialog::setSettings(const rx::Settings& s)
{
    current = s;
    refresh();
}

void RenderDialog::refresh()
{
    const auto presets = session.renderPresets();
    juce::String name = "Unsaved settings";
    for (const auto& [presetName, preset] : presets) if (preset == current) name = presetName;
    presetButton.setButtonText(name + juce::String::fromUTF8("  \xe2\x96\xbe"));
    presetButton.setEnabled(!presets.empty());

    lightChoice(rangeButtons.data(), 4, static_cast<int>(current.range));
    for (int i = 0; i < 4; ++i)
    {
        const auto kind = static_cast<rx::RangeKind>(i);
        const bool available = !session.renderRanges(kind).empty();
        rangeButtons[static_cast<size_t>(i)].setEnabled(available);
        rangeButtons[static_cast<size_t>(i)].setTooltip(available ? juce::String()
            : kind == rx::RangeKind::selection ? juce::String("Selection: select parts in the arrangement first.")
            : kind == rx::RangeKind::markers ? juce::String("Markers: add a range marker to render one set of files per cue.")
            : juce::String("Nothing to render in this range."));
    }
    lightChoice(modeButtons.data(), 2, current.realTime ? 1 : 0);
    lightChoice(formatButtons.data(), 4, static_cast<int>(current.format));
    formatButtons[3].setEnabled(lame.existsAsFile());
    formatButtons[3].setTooltip(lame.existsAsFile() ? "MP3 at " + juce::String(current.mp3Kbps) + " kb/s CBR through " + lame.getFullPathName()
                                                    : juce::String::fromUTF8("MP3 needs the LAME encoder. Install lame, or set its path in Settings \xe2\x80\xba Render."));
    lightChoice(bitsButtons.data(), 3, current.bitDepth == 16 ? 0 : current.bitDepth == 24 ? 1 : 2);
    const bool mp3 = current.format == rx::Format::mp3;
    lightChoice(kbpsButtons.data(), 4, current.mp3Kbps <= 128 ? 0 : current.mp3Kbps <= 192 ? 1 : current.mp3Kbps <= 256 ? 2 : 3);
    for (auto& b : kbpsButtons) b.setVisible(mp3);
    for (auto& b : bitsButtons) b.setVisible(!mp3);
    for (int i = 0; i < 3; ++i)
    {
        const int bits = i == 0 ? 16 : i == 1 ? 24 : 32;
        auto& b = bitsButtons[static_cast<size_t>(i)];
        b.setEnabled(current.format != rx::Format::mp3 && rx::bitDepthAllowed(current.format, bits));
        b.setTooltip(current.format == rx::Format::mp3 ? juce::String("MP3 has no bit depth.")
                     : !rx::bitDepthAllowed(current.format, bits) ? juce::String("FLAC stores 16 or 24-bit only.") : juce::String());
    }
    rateButton.setButtonText((current.sampleRate == 0 ? juce::String("Project rate")
                              : juce::String(current.sampleRate / 1000.0, current.sampleRate == 44100 || current.sampleRate == 88200 ? 1 : 0) + " kHz")
                             + juce::String::fromUTF8("  \xe2\x96\xbe"));

    lightChoice(normaliseButtons.data(), 3, static_cast<int>(current.normalise));
    const bool lufs = current.normalise == rx::Normalise::lufs, off = current.normalise == rx::Normalise::off;
    target.setRange(lufs ? -36.0 : -24.0, lufs ? -6.0 : 0.0, 0.1);
    target.setDoubleClickReturnValue(true, lufs ? -23.0 : -1.0);
    target.textFromValueFunction = [lufs](double v) { return minus(juce::String(v, 1)) + (lufs ? " LUFS" : " dBFS"); };
    target.setValue(lufs ? current.lufsTarget : current.peakTarget, juce::dontSendNotification);
    target.updateText();
    ceiling.setValue(current.ceiling, juce::dontSendNotification);
    target.setEnabled(!off);
    ceiling.setVisible(lufs);
    truePeak.setVisible(!lufs);
    truePeak.setEnabled(!off);
    truePeak.setToggleState(current.truePeak, juce::dontSendNotification);
    common.setEnabled(!off);
    common.setToggleState(current.commonGain, juce::dontSendNotification);
    const bool canDither = rx::ditherApplies(current.format, current.bitDepth);
    dither.setEnabled(canDither);
    dither.setToggleState(canDither && current.dither, juce::dontSendNotification);
    dither.setTooltip(canDither ? "TPDF dither at the output word length" : "Dither applies to 16 and 24-bit files.");
    tail.setValue(current.tailSeconds, juce::dontSendNotification);

    folder.setText(session.renderFolder(current).getFullPathName(), false);
    if (pattern.getText() != current.pattern) pattern.setText(current.pattern, false);
    const bool oneRange = current.range != rx::RangeKind::markers;
    importTracks.setEnabled(oneRange);
    importTracks.setToggleState(oneRange && current.importTracks, juce::dontSendNotification);
    importTracks.setTooltip(oneRange ? "Add the rendered files as new audio tracks at the range start (one Undo step)" : "Import works with one range.");
    reveal.setToggleState(current.reveal, juce::dontSendNotification);
    list->rebuild();

    // Counts and captions.
    const auto plan = session.renderPlan(current);
    files = static_cast<int>(plan.size());
    const auto ranges = session.renderRanges(current.range);
    juce::StringArray names;
    for (const auto& r : ranges) names.add(r.name);
    rangeCaption = current.range == rx::RangeKind::markers
        ? juce::String(static_cast<int>(ranges.size())) + " range marker" + (ranges.size() == 1 ? "" : "s") + ": " + names.joinIntoString(juce::String::fromUTF8(" \xc2\xb7 "))
        : ranges.empty() ? juce::String("Nothing to render in this range.")
        : clock(ranges[0].start) + juce::String::fromUTF8(" \xe2\x80\x93 ") + clock(ranges[0].end);
    modeCaption = current.realTime ? "At play speed, for plugins that misbehave faster than real time. It is not heard."
                                   : "Faster than real time.";
    juce::StringArray preview;
    for (size_t i = 0; i < std::min<size_t>(3, plan.size()); ++i) preview.add(plan[i].file.getFileName());
    if (plan.size() > 3) preview.add(juce::String::fromUTF8("\xe2\x80\xa6 ") + juce::String(files) + " files in all");
    previewText = preview.joinIntoString("\n");
    bool masterInserts = false;
    const auto master = session.masterTrackIdentity();
    const auto effects = session.effectNames(master);
    for (int i = 0; i < effects.size(); ++i) masterInserts = masterInserts || !session.effectBypassed(i, master);
    masterNote = masterInserts && !current.sources.isEmpty() ? "Master inserts are not in the stems." : juce::String();
    const bool mp3Blocked = current.format == rx::Format::mp3 && !lame.existsAsFile();
    render.setButtonText(files == 1 ? juce::String("Render 1 file") : "Render " + juce::String(files) + " files");
    render.setEnabled(files > 0 && !mp3Blocked);
    resized();
    repaint();
}

void RenderDialog::changed() { refresh(); }

void RenderDialog::showPresets()
{
    juce::PopupMenu menu;
    const auto presets = session.renderPresets();
    for (int i = 0; i < static_cast<int>(presets.size()); ++i) menu.addItem(1 + i, presets[static_cast<size_t>(i)].first, true, presets[static_cast<size_t>(i)].second == current);
    menu.addSeparator();
    menu.addItem(1000, "Default settings");
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&presetButton), [safe = juce::Component::SafePointer<RenderDialog>(this), presets](int id) {
        if (!safe || id == 0) return;
        if (id == 1000) safe->current = rx::Settings();
        else safe->current = presets[static_cast<size_t>(id - 1)].second;
        safe->refresh();
    });
}

void RenderDialog::askPresetName()
{
    juce::String suggestion = "Preset " + juce::String(static_cast<int>(session.renderPresets().size()) + 1);
    for (const auto& [name, preset] : session.renderPresets()) if (preset == current) suggestion = name;
    presetName = style::Dialog::showScopedAsync(style::Dialog::Options().withTitle("Save render preset")
        .withMessage("Name this preset. A preset with the same name is replaced.").withAssociatedComponent(this)
        .withTextField("name", "Name", suggestion).withButton("Save", 1).withButton("Cancel", 0),
        [safe = juce::Component::SafePointer<RenderDialog>(this)](const style::Dialog::Answer& answer)
        {
            if (!safe || answer.result != 1) return;
            if (safe->session.saveRenderPreset(answer.text("name"), safe->current).wasOk()) safe->refresh();
        });
}

void RenderDialog::layoutRow(juce::Rectangle<int>& area, int h, std::function<void(juce::Rectangle<int>)> place)
{
    auto row = area.removeFromTop(h);
    place(row.withTrimmedLeft(labelW + 12));
    area.removeFromTop(gapH);
}

void RenderDialog::resized()
{
    labels.clear();
    auto area = getLocalBounds().reduced(pad, 0);
    auto header = area.removeFromTop(14 + 22 + 6).withTrimmedTop(14);
    savePreset.setBounds(header.removeFromRight(64).withHeight(rowH));
    header.removeFromRight(8);
    presetButton.setBounds(header.removeFromRight(200).withHeight(rowH));
    footer = area.removeFromBottom(16 + rowH + 14).withTrimmedBottom(16).withTrimmedTop(14);
    {
        auto f = footer;
        const auto w = juce::roundToInt(juce::GlyphArrangement::getStringWidth(style::font(), render.getButtonText())) + 44;
        render.setBounds(f.removeFromRight(std::max(120, w)));
        f.removeFromRight(10);
        cancel.setBounds(f.removeFromRight(80));
    }
    area.removeFromTop(10);
    left = area.removeFromLeft(300);
    area.removeFromLeft(20);
    right = area;

    auto l = left;
    auto top = l.removeFromTop(20);
    noSources.setBounds(top.removeFromRight(46));
    top.removeFromRight(4);
    selectedTracks.setBounds(top.removeFromRight(106));
    l.removeFromTop(8);
    l.removeFromBottom(captionH + 4);
    listView.setBounds(l);
    list->setSize(l.getWidth() - (list->getHeight() > l.getHeight() ? listView.getScrollBarThickness() : 0), list->getHeight());

    auto r = right;
    const auto label = [this](const juce::String& text, const juce::Rectangle<int>& rr) { labels.push_back({ text, rr.getY() }); };
    const auto choices = [](juce::TextButton* buttons, size_t count, juce::Rectangle<int> row) {
        for (size_t i = 0; i < count; ++i)
        {
            const auto w = juce::roundToInt(juce::GlyphArrangement::getStringWidth(style::font(), buttons[i].getButtonText())) + 26;
            buttons[i].setBounds(row.removeFromLeft(w).withHeight(rowH));
            row.removeFromLeft(4);
        }
        return row;
    };
    label("Range", r);
    layoutRow(r, rowH + 6 + captionH, [&](auto row) { choices(rangeButtons.data(), 4, row); });
    label("Tail", r);
    layoutRow(r, rowH, [&](auto row) { tail.setBounds(row.removeFromLeft(150 + 8 + 78)); });
    label("Mode", r);
    layoutRow(r, rowH + 6 + captionH, [&](auto row) { choices(modeButtons.data(), 2, row); });
    label("Format", r);
    layoutRow(r, rowH * 3 + 12, [&](auto row) {
        choices(formatButtons.data(), 4, row.removeFromTop(rowH));
        row.removeFromTop(6);
        const auto depthRow = row.removeFromTop(rowH);
        const auto afterKbps = choices(kbpsButtons.data(), 4, depthRow);
        const auto afterBits = choices(bitsButtons.data(), 3, depthRow);
        auto bitsRow = current.format == rx::Format::mp3 ? afterKbps : afterBits;
        bitsRow.removeFromLeft(10);
        rateButton.setBounds(bitsRow.removeFromLeft(130));
        row.removeFromTop(6);
        dither.setBounds(row.removeFromTop(rowH).removeFromLeft(160));
    });
    label("Normalise", r);
    layoutRow(r, rowH * 4 + 18, [&](auto row) {
        choices(normaliseButtons.data(), 3, row.removeFromTop(rowH));
        row.removeFromTop(6);
        target.setBounds(row.removeFromTop(rowH).withTrimmedLeft(60).removeFromLeft(150 + 8 + 78));
        row.removeFromTop(6);
        auto third = row.removeFromTop(rowH);
        ceiling.setBounds(third.withTrimmedLeft(60).removeFromLeft(150 + 8 + 78));
        truePeak.setBounds(third.withTrimmedLeft(60).removeFromLeft(160));
        row.removeFromTop(6);
        common.setBounds(row.removeFromTop(rowH).removeFromLeft(240));
    });
    label("Folder", r);
    layoutRow(r, rowH, [&](auto row) {
        chooseFolder.setBounds(row.removeFromRight(90));
        row.removeFromRight(6);
        folder.setBounds(row);
    });
    label("Name", r);
    layoutRow(r, rowH + 6 + 18 + 6 + 4 * captionH, [&](auto row) {
        pattern.setBounds(row.removeFromTop(rowH));
        row.removeFromTop(6);
        auto tokenRow = row.removeFromTop(18);
        for (auto& t : tokens)
        {
            const auto w = juce::roundToInt(juce::GlyphArrangement::getStringWidth(style::font(10.0f), t.getButtonText())) + 14;
            t.setBounds(tokenRow.removeFromLeft(w));
            tokenRow.removeFromLeft(4);
        }
    });
    label("After render", r);
    layoutRow(r, rowH, [&](auto row) {
        importTracks.setBounds(row.removeFromLeft(190));
        row.removeFromLeft(12);
        reveal.setBounds(row.removeFromLeft(160));
    });
}

void RenderDialog::paint(juce::Graphics& g)
{
    g.fillAll(palette::surface);
    g.setColour(palette::text);
    g.setFont(style::font(style::metrics::heading).boldened());
    g.drawText("Render", pad, 14, 200, rowH, juce::Justification::centredLeft, false);
    g.setColour(palette::secondary);
    g.setFont(style::font(11.0f));
    g.drawText("Preset", presetButton.getX() - 50, presetButton.getY(), 42, rowH, juce::Justification::centredRight, false);

    g.setFont(style::font(11.0f));
    g.drawText("SOURCES", left.getX(), left.getY(), 120, 20, juce::Justification::centredLeft, false);
    const int perRange = (current.mix ? 1 : 0) + current.sources.size();
    g.drawText(juce::String(perRange) + (perRange == 1 ? " file" : " files") + juce::String::fromUTF8(" per range \xc2\xb7 muted tracks start unticked \xc2\xb7 solo is ignored"),
               left.getX(), left.getBottom() - captionH, left.getWidth(), captionH, juce::Justification::centredLeft, true);

    for (const auto& [text, y] : labels)
    {
        g.setColour(palette::secondary);
        g.setFont(style::font());
        g.drawText(text, right.getX(), y, labelW, rowH, juce::Justification::centredLeft, false);
    }
    g.setFont(style::font(11.0f));
    g.setColour(palette::secondary);
    const auto x = right.getX() + labelW + 12, w = right.getRight() - x;
    g.drawText(rangeCaption, x, rangeButtons[0].getBottom() + 6, w, captionH, juce::Justification::centredLeft, true);
    g.drawText(modeCaption, x, modeButtons[0].getBottom() + 6, w, captionH, juce::Justification::centredLeft, true);
    if (target.isVisible()) g.drawText("Target", x, target.getY(), 56, rowH, juce::Justification::centredLeft, false);
    if (ceiling.isVisible()) g.drawText("Ceiling", x, ceiling.getY(), 56, rowH, juce::Justification::centredLeft, false);
    g.drawMultiLineText(previewText, x, tokens[0].getBottom() + 6 + 12, w);
    if (masterNote.isNotEmpty())
    {
        g.setFont(style::font(11.0f));
        const auto nw = juce::roundToInt(juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), masterNote)) + 16;
        const auto note = juce::Rectangle<int>(footer.getX(), footer.getY() + 1, nw, rowH - 2);
        g.setColour(palette::field);
        g.fillRoundedRectangle(note.toFloat(), 2.0f);
        g.setColour(palette::secondary);
        g.drawText(masterNote, note, juce::Justification::centred, false);
    }
}

bool RenderDialog::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey) { if (onCancel) onCancel(); return true; }
    if (key == juce::KeyPress::returnKey && !pattern.hasKeyboardFocus(true)) { render.triggerClick(); return true; }
    return false;
}
}
