#include "AudioEditorDrawer.h"
#include <set>

namespace composer
{
namespace
{
constexpr float hitPixels = 4.0f, snapPixels = 6.0f;
}

double AudioEditorPanel::Lane::warpOf(double p) const
{
    const auto x = (offset + p) / stretch;
    return reversed ? fileSeconds - x : x;
}
double AudioEditorPanel::Lane::sourceOf(double p) const { return audioQuantise::sourceOf(markers, fileSeconds, warpOf(p)); }
double AudioEditorPanel::Lane::partOf(double source) const
{
    const auto w = audioQuantise::warpOf(markers, fileSeconds, source);
    return (reversed ? fileSeconds - w : w) * stretch - offset;
}

// ---- The panel ----------------------------------------------------------------------------------

AudioEditorPanel::AudioEditorPanel(ProjectSession& s) : session(s), drawer(std::make_unique<Drawer>(*this))
{
    setWantsKeyboardFocus(true);
    addAndMakeVisible(*drawer);
    laneBar.addListener(this);
    laneBar.setAutoHide(false);
    addChildComponent(laneBar);
}
AudioEditorPanel::~AudioEditorPanel() { stopTimer(); }

void AudioEditorPanel::show(const std::vector<juce::ValueTree>& shown, const juce::ValueTree& active)
{
    const bool changed = shown != parts;
    parts = shown;
    // A new set, or a newly chosen active part (a double-click in the selection), focuses that part.
    if ((changed || active != lastActive) && std::find(parts.begin(), parts.end(), active) != parts.end()) focusPart = active;
    lastActive = active;
    if (std::find(parts.begin(), parts.end(), focusPart) == parts.end()) focusPart = parts.empty() ? juce::ValueTree() : parts.front();
    if (changed) { selectedTransients.clear(); selectedMarkers.clear(); drag.reset(); viewFitted = false; }
    reload();
    // A part is detected only by Find markers; a warp from before markers were the transients is adopted once.
    for (const auto& part : parts) session.adoptEarlierWarp(part);
    if (!focusPart.isValid()) return;
    reload();
    drawer->refresh();
    startTimerHz(25);
}
void AudioEditorPanel::release()
{
    stopTimer();
    parts.clear();
    lanes.clear(); // the thumbnails stay: showing the part again draws at once
    focusPart = {};
    layoutGuideButtons();
}

void AudioEditorPanel::reload()
{
    lanes.clear();
    const auto all = session.parts(); // once: a Slice can leave hundreds of pieces
    for (const auto& part : parts)
    {
        auto lane = laneFor(part, all);
        if (!lane) continue;
        // The other pieces of this file on this track (a Slice leaves several), drawn in the same lane.
        int track = -1;
        for (const auto& info : all) if (info.identity == part) track = info.track;
        for (const auto& info : all)
            if (info.audio && info.track == track && info.identity != part
                && std::find(parts.begin(), parts.end(), info.identity) == parts.end()
                && session.audioOriginalFile(info.identity).getFullPathName() == lane->reference)
                if (auto piece = laneFor(info.identity, all)) lane->pieces.push_back(std::move(*piece));
        lanes.push_back(std::move(*lane));
    }
    sharedRow = lanes.size() > 1 && std::all_of(lanes.begin(), lanes.end(), [this](const Lane& l) { return l.trackIndex == lanes.front().trackIndex; });
    // The pentagons: a lane's own markers, or for a lane that follows guides their hits where it plays them.
    for (size_t i = 0; i < lanes.size(); ++i)
        if (ownMarkers(i)) lanes[i].points = session.audioMarkers(lanes[i].part);
    for (size_t i = 0; i < lanes.size(); ++i)
    {
        if (ownMarkers(i)) continue;
        auto& lane = lanes[i];
        for (const auto& mark : marks())
        {
            const auto& from = lanes[mark.lane];
            const auto p = from.start + from.partOf(mark.source) - lane.start;
            if (p > 0 && p < lane.length) lane.points.push_back({ lane.sourceOf(p), lane.warpOf(p), audioQuantise::MarkerKind::guided });
        }
    }
    // Each lane's Guide toggle, a real button (accessible, raised like the drawer's choices) kept across reloads.
    while (guideButtons.size() < lanes.size())
    {
        auto button = std::make_unique<juce::TextButton>("Guide");
        button->setColour(juce::TextButton::buttonOnColourId, palette::content);
        button->setTooltip("Use this part's transients for the group (several guides merge)");
        addChildComponent(*button);
        guideButtons.push_back(std::move(button));
    }
    while (gainButtons.size() < lanes.size())
    {
        auto button = std::make_unique<juce::TextButton>("Gain lines");
        button->setTitle("Show Gain Lines");
        button->setColour(juce::TextButton::buttonOnColourId, palette::content);
        button->setMouseClickGrabsKeyboardFocus(false);
        button->onClick = [this] { if (onToggleGainLines) onToggleGainLines(); };
        addChildComponent(*button);
        gainButtons.push_back(std::move(button));
    }
    for (size_t i = 0; i < guideButtons.size(); ++i)
    {
        auto& button = *guideButtons[i];
        if (i >= lanes.size()) { button.onClick = nullptr; continue; }
        button.setToggleState(session.isGuidePart(lanes[i].part), juce::dontSendNotification);
        button.onClick = [this, part = lanes[i].part] { toggleGuide(part); };
    }
    const auto target = parts.size() == 1 ? juce::String("1 part") : juce::String(static_cast<int>(parts.size())) + " parts";
    int guides = 0;
    for (const auto& lane : lanes) if (session.isGuidePart(lane.part)) ++guides;
    const auto count = static_cast<int>(marks().size());
    drawer->target = parts.empty() ? juce::String("Nothing to process")
                   : target + (parts.size() > 1 ? audioEditor::middot() + juce::String(guides) + (guides == 1 ? " guide" : " guides") : juce::String())
                     + audioEditor::middot() + juce::String(count) + (count == 1 ? " marker" : " markers");
    int below = 0;
    for (const auto i : sourceLanes()) below += static_cast<int>(session.ignoredTransients(lanes[i].part).size());
    drawer->markerCount = juce::String(count) + (count == 1 ? " marker" : " markers")
                        + (below > 0 ? audioEditor::middot() + juce::String(below) + " below the threshold" : juce::String());
    drawer->hasMarkers = count > 0;
    drawer->targetAny = !parts.empty();
    describeStretch();
    drawer->guides = {};
    for (const auto& lane : lanes) if (session.isGuidePart(lane.part)) drawer->guides.add(lane.track);
    drawer->showThreshold();
    drawer->refresh();
    if (!viewFitted) fitView();
    clampLaneScroll();
    playheadSeconds = session.secondsAtBeat(session.positionInBeats());
    for (auto& button : gainButtons) button->setToggleState(session.showEditorGainLines(), juce::dontSendNotification);
    if (!session.showEditorGainLines()) { gainEditor.cancel(); gainEditor.clearSelection(); }
    repaint();
}

std::optional<AudioEditorPanel::Lane> AudioEditorPanel::laneFor(const juce::ValueTree& part, const std::vector<PartInfo>& all)
{
    const auto view = session.audioPart(part);
    if (!view) return std::nullopt;
    Lane lane;
    lane.part = part;
    lane.start = view->startSeconds;
    lane.length = view->lengthSeconds;
    lane.offset = view->offsetSeconds;
    lane.stretch = view->stretch;
    lane.reversed = view->reversed;
    lane.preparing = view->preparing;
    lane.pending = view->warpPending;
    lane.prepared = view->prepared;
    lane.fileSeconds = session.audioFileSeconds(part);
    lane.markers = session.warpMarkers(part);
    lane.name = part[tracktion::IDs::name].toString();
    for (const auto& info : all)
        if (info.identity == part)
        {
            const auto track = session.trackIdentity(info.track);
            lane.trackIndex = info.track;
            lane.track = session.trackName(track);
            lane.colour = session.trackColour(track);
        }
    const auto file = session.audioOriginalFile(part);
    lane.reference = file.getFullPathName();
    auto& thumb = thumbnails[lane.reference];
    if (!thumb && file.existsAsFile()) thumb = session.createWaveformThumbnail(file, *this);
    lane.thumbnail = thumb.get();
    return lane;
}
bool AudioEditorPanel::thumbnailsReady() const
{
    return std::all_of(thumbnails.begin(), thumbnails.end(), [](const auto& t) { return t.second == nullptr || (t.second->isFullyLoaded() && t.second->getTotalLength() > 0); });
}

void AudioEditorPanel::fitView()
{
    if (lanes.empty() || timeline().getWidth() <= 0) return;
    double from = lanes.front().start, to = from + lanes.front().length;
    for (const auto& lane : lanes) { from = std::min(from, lane.start); to = std::max(to, lane.start + lane.length); }
    const auto span = std::max(0.1, to - from);
    pixelsPerSecond = timeline().getWidth() / (span * 1.06);
    viewStart = from - span * 0.03;
    viewFitted = true;
}

// D75 board 3: the Stretch section reads the shown parts: their mode (Auto names what it resolves to, a group that
// differs is Mixed), their stretch, the engine and, while copies are prepared, how many are ready.
void AudioEditorPanel::describeStretch()
{
    std::set<juce::String> own, effective, follows;
    double low = 0, high = 0;
    int plain = 0, pending = 0, markerCount = 0;
    float progress = 0;
    for (const auto& lane : lanes)
    {
        const auto view = session.audioPart(lane.part);
        if (!view || view->araPlugin.isNotEmpty()) continue;
        const auto mode = session.partStretchMode(lane.part);
        own.insert(mode ? stretch::idOf(*mode) : juce::String());
        effective.insert(stretch::idOf(view->stretchMode));
        follows.insert(session.trackName(lane.part.getParent()));
        low = plain == 0 ? view->stretch : std::min(low, view->stretch);
        high = plain == 0 ? view->stretch : std::max(high, view->stretch);
        for (const auto& m : view->warpMarkers) if (m.kind != audioQuantise::MarkerKind::edge) ++markerCount;
        if (view->preparing || view->warpPending) { ++pending; progress += view->prepared; }
        ++plain;
    }
    const auto percent = [](double r) { return juce::String(juce::roundToInt(r * 100.0)) + " %"; };
    auto& d = *drawer;
    d.stretchAvailable = plain > 0;
    const auto single = effective.size() == 1 ? stretch::fromId(*effective.begin()) : std::nullopt;
    if (plain == 0) d.modeText = "None";
    else if (own.size() > 1 || effective.size() > 1) d.modeText = "Mixed";
    else if (own.begin()->isEmpty()) d.modeText = "Auto" + audioEditor::middot() + stretch::nameOf(*single);
    else d.modeText = stretch::nameOf(*single);
    if (plain == 1) d.stretchText = percent(low) + audioEditor::middot() + juce::String(markerCount) + (markerCount == 1 ? " warp marker" : " warp markers");
    else if (plain > 1) d.stretchText = juce::String(plain) + " parts" + audioEditor::middot() + (std::abs(high - low) < 1.0e-6 ? percent(low) : percent(low) + juce::String::fromUTF8("–") + percent(high));
    else d.stretchText = {};
    d.engineText = single ? stretch::engineOf(*single) + "." : juce::String();
    if (single && own.size() == 1 && own.begin()->isEmpty() && follows.size() == 1) d.engineText << " Follows the track " << *follows.begin() << ".";
    d.preparingText = pending == 0 ? juce::String()
                    : juce::String::fromUTF8("Preparing ") + (single ? stretch::nameOf(*single) : juce::String("copies")) + juce::String::fromUTF8("… ")
                      + juce::String(plain - pending) + " of " + juce::String(plain);
    d.prepared = pending > 0 ? progress / static_cast<float>(pending) : 0.0f;
    d.refresh();
}

void AudioEditorPanel::timerCallback()
{
    const auto detecting = std::any_of(parts.begin(), parts.end(), [this](const juce::ValueTree& p) { return session.detectingTransients(p); });
    const auto preparing = std::any_of(lanes.begin(), lanes.end(), [](const Lane& l) { return l.preparing || l.pending; });
    // A finished detection feeds a running preview its new transients.
    if (wasDetecting && !detecting && session.audioQuantisePreviewing()) previewQuantize();
    if (detecting || preparing || wasDetecting) reload();
    wasDetecting = detecting;
    if (detecting) repaint(bandBounds()); // the detection sweep
}
void AudioEditorPanel::movePlayhead(double seconds)
{
    if (seconds == playheadSeconds) return;
    // Only its old and new column repaint, never the whole waveforms.
    const auto t = timeline();
    const auto column = [&](double at) { return juce::Rectangle<int>(juce::roundToInt(std::floor(xOf(at))) - 1, t.getY(), 3, t.getHeight()); };
    repaint(column(playheadSeconds));
    playheadSeconds = seconds;
    repaint(column(playheadSeconds));
}
ScrollFollow::Axis AudioEditorPanel::followAxis(double seconds) const
{
    const auto view = std::round(viewStart * pixelsPerSecond);
    return { seconds * pixelsPerSecond, view, timeline().getWidth(), std::min(0.0, view), {} };
}
bool AudioEditorPanel::showsTime(double seconds) const
{
    return std::any_of(lanes.begin(), lanes.end(), [seconds](const Lane& l) { return seconds >= l.start && seconds <= l.start + l.length; });
}
void AudioEditorPanel::followTo(double x)
{
    const auto start = x / pixelsPerSecond;
    if (start == viewStart) return;
    viewStart = start;
    viewFitted = true;
    repaint();
}

juce::Rectangle<int> AudioEditorPanel::timeline() const
{
    return getLocalBounds().withTrimmedTop(headerHeight).withTrimmedLeft(drawerWidth + 8 + labelWidth);
}
juce::Rectangle<int> AudioEditorPanel::bandBounds() const
{
    const auto t = timeline();
    return { t.getX(), t.getY() + rulerHeight, t.getWidth(), bandHeight };
}
juce::Rectangle<int> AudioEditorPanel::laneBounds(size_t lane) const
{
    const auto area = lanesArea();
    const auto count = rowCount();
    const auto height = std::max(minimumLane, area.getHeight() / static_cast<int>(count));
    const auto row = sharedRow ? 0 : static_cast<int>(lane);
    return { area.getX(), area.getY() - laneScroll + row * height, area.getWidth(), height };
}
juce::Rectangle<int> AudioEditorPanel::spanBounds(size_t lane) const
{
    const auto r = laneBounds(lane);
    const auto x0 = juce::roundToInt(xOf(lanes[lane].start)), x1 = juce::roundToInt(xOf(lanes[lane].start + lanes[lane].length));
    return r.withLeft(std::max(r.getX(), x0)).withRight(std::min(r.getRight(), std::max(x0, x1)));
}
juce::Rectangle<int> AudioEditorPanel::lanesArea() const
{
    const auto t = timeline();
    return t.withTrimmedTop(rulerHeight + bandHeight);
}
int AudioEditorPanel::lanesHeight() const
{
    const auto count = rowCount();
    return std::max(minimumLane, lanesArea().getHeight() / static_cast<int>(count)) * static_cast<int>(count);
}
void AudioEditorPanel::clampLaneScroll()
{
    const auto area = lanesArea();
    laneScroll = std::clamp(laneScroll, 0, std::max(0, lanesHeight() - area.getHeight()));
    const bool overflow = lanesHeight() > area.getHeight();
    laneBar.setVisible(overflow);
    laneBar.setBounds(getWidth() - 10, area.getY(), 10, area.getHeight());
    laneBar.setRangeLimits(0, lanesHeight(), juce::dontSendNotification);
    laneBar.setCurrentRange(laneScroll, area.getHeight(), juce::dontSendNotification);
    layoutGuideButtons();
}
void AudioEditorPanel::layoutGuideButtons()
{
    // In the label column under the names; hidden when scrolled under the rulers or past the panel.
    const auto visible = lanesArea().withLeft(lanesArea().getX() - labelWidth);
    for (size_t i = 0; i < guideButtons.size(); ++i)
    {
        const bool shown = i < lanes.size() && !sharedRow;
        juce::Rectangle<int> r;
        if (shown) { const auto lane = laneBounds(i); r = { lane.getX() - labelWidth + 10, lane.getY() + 46, 60, 22 }; }
        guideButtons[i]->setBounds(r);
        guideButtons[i]->setVisible(shown && visible.contains(r));
    }
    // D77 (composer, 2026-11-19): Gain lines at the foot of each lane's header, aligned with Guide.
    for (size_t i = 0; i < gainButtons.size(); ++i)
    {
        const bool shown = i < lanes.size() && (!sharedRow || i == 0);
        juce::Rectangle<int> r;
        if (shown) { const auto lane = laneBounds(i); r = { lane.getX() - labelWidth + 10, std::max(lane.getY() + 74, lane.getBottom() - 30), 92, 22 }; }
        gainButtons[i]->setBounds(r);
        gainButtons[i]->setVisible(shown && visible.contains(r));
    }
}
void AudioEditorPanel::scrollBarMoved(juce::ScrollBar*, double start)
{
    laneScroll = static_cast<int>(start);
    layoutGuideButtons();
    repaint();
}
float AudioEditorPanel::xOf(double seconds) const { return static_cast<float>(timeline().getX() + (seconds - viewStart) * pixelsPerSecond); }
double AudioEditorPanel::secondsAt(float x) const { return viewStart + (x - timeline().getX()) / pixelsPerSecond; }
const AudioEditorPanel::Lane* AudioEditorPanel::focusLane() const
{
    for (const auto& lane : lanes) if (lane.part == focusPart) return &lane;
    return nullptr;
}
std::vector<size_t> AudioEditorPanel::sourceLanes() const
{
    std::vector<size_t> result;
    for (size_t i = 0; i < lanes.size(); ++i) if (session.isGuidePart(lanes[i].part)) result.push_back(i);
    if (result.empty()) for (size_t i = 0; i < lanes.size(); ++i) if (lanes[i].part == focusPart) result.push_back(i);
    return result;
}
bool AudioEditorPanel::ownMarkers(size_t lane) const
{
    const auto anyGuide = std::any_of(lanes.begin(), lanes.end(), [this](const Lane& l) { return session.isGuidePart(l.part); });
    return !anyGuide || session.isGuidePart(lanes[lane].part);
}
bool AudioEditorPanel::countsTransients(size_t lane) const
{
    const auto list = sourceLanes();
    return std::find(list.begin(), list.end(), lane) != list.end();
}
std::vector<AudioEditorPanel::Mark> AudioEditorPanel::marks() const
{
    std::vector<Mark> result;
    for (const auto i : sourceLanes())
        for (const auto& t : session.transients(lanes[i].part)) result.push_back({ i, t.seconds, t.hand });
    std::stable_sort(result.begin(), result.end(), [this](const Mark& a, const Mark& b)
    {
        return lanes[a.lane].start + lanes[a.lane].partOf(a.source) < lanes[b.lane].start + lanes[b.lane].partOf(b.source);
    });
    return result;
}
float AudioEditorPanel::thresholdOffset(size_t lane, double db) const
{
    const auto body = laneBounds(lane).withTrimmedTop(handleHeight).withTrimmedBottom(1);
    const auto half = body.getHeight() * 0.5f - 2.0f;
    return std::min(1.0f, juce::Decibels::decibelsToGain(static_cast<float>(db))) * half;
}
std::optional<size_t> AudioEditorPanel::thresholdAt(juce::Point<float> p) const
{
    const auto index = laneAt(p);
    if (index < 0 || !countsTransients(static_cast<size_t>(index))) return std::nullopt;
    const auto lane = static_cast<size_t>(index);
    const auto body = laneBounds(lane).withTrimmedTop(handleHeight).withTrimmedBottom(1);
    if (p.y < body.getY()) return std::nullopt;
    const auto offset = thresholdOffset(lane, session.transientThreshold(lanes[lane].part));
    return std::abs(std::abs(p.y - body.getCentreY()) - offset) <= hitPixels ? std::optional<size_t>(lane) : std::nullopt;
}
int AudioEditorPanel::laneAt(juce::Point<float> p) const
{
    if (!lanesArea().toFloat().contains(p)) return -1;
    if (sharedRow)
    {
        // The part under the pointer, else the nearest one in the row.
        if (lanes.empty() || !laneBounds(0).toFloat().contains(p)) return -1;
        int best = 0;
        float distance = std::numeric_limits<float>::max();
        for (size_t i = 0; i < lanes.size(); ++i)
        {
            const auto x0 = xOf(lanes[i].start), x1 = xOf(lanes[i].start + lanes[i].length);
            const auto d = p.x < x0 ? x0 - p.x : p.x > x1 ? p.x - x1 : 0.0f;
            if (d < distance) { distance = d; best = static_cast<int>(i); }
        }
        return best;
    }
    for (size_t i = 0; i < lanes.size(); ++i) if (laneBounds(i).toFloat().contains(p)) return static_cast<int>(i);
    return -1;
}
std::optional<size_t> AudioEditorPanel::transientAt(float x) const
{
    const auto list = marks();
    std::optional<size_t> best;
    float distance = hitPixels;
    for (size_t i = 0; i < list.size(); ++i)
    {
        const auto& lane = lanes[list[i].lane];
        if (const auto d = std::abs(xOf(lane.start + lane.partOf(list[i].source)) - x); d <= distance) { best = i; distance = d; }
    }
    return best;
}
std::optional<size_t> AudioEditorPanel::markerAt(size_t laneIndex, float x) const
{
    const auto& lane = lanes[laneIndex];
    std::optional<size_t> best;
    float distance = hitPixels + 1;
    for (size_t i = 0; i < lane.points.size(); ++i)
        if (const auto d = std::abs(xOf(lane.start + lane.partOf(lane.points[i].source)) - x); d <= distance) { best = i; distance = d; }
    return best;
}
double AudioEditorPanel::snappedSource(const Lane& lane, float x, bool free) const
{
    const auto source = lane.sourceOf(secondsAt(x) - lane.start);
    if (free) return source;
    // Snaps to the nearest transient of this part within a few pixels.
    double best = source;
    float distance = snapPixels;
    for (const auto& t : session.transients(lane.part))
        if (const auto d = std::abs(xOf(lane.start + lane.partOf(t.seconds)) - x); d <= distance) { best = t.seconds; distance = d; }
    return best;
}

// ---- Painting -----------------------------------------------------------------------------------

void AudioEditorPanel::paint(juce::Graphics& g)
{
    g.fillAll(palette::background);
    // Header, as the ARA editor's: the track colour strip, "Audio", the track and the parts.
    auto header = getLocalBounds().removeFromTop(headerHeight);
    g.setColour(palette::surface);
    g.fillRect(header);
    g.setColour(palette::divider);
    g.fillRect(header.removeFromBottom(1));
    if (!lanes.empty())
    {
        g.setColour(lanes.front().colour);
        g.fillRect(0, 0, 4, headerHeight);
        g.setColour(palette::text);
        g.setFont(style::font(13.0f).boldened());
        g.drawText("Audio", 14, 0, 60, headerHeight, juce::Justification::centredLeft);
        juce::StringArray names;
        for (const auto& lane : lanes) names.add(lane.name);
        g.setColour(palette::secondary);
        g.setFont(style::font(11.0f));
        g.drawText(lanes.front().track + audioEditor::middot() + names.joinIntoString(", "), 64, 0, getWidth() - 300, headerHeight, juce::Justification::centredLeft);
        if (lanes.size() == 1)
            g.drawText("Warp" + audioEditor::middot() + juce::String(static_cast<int>(lanes.front().points.size())) + " markers", getWidth() - 220, 0, 180, headerHeight, juce::Justification::centredRight);
    }
    const auto t = timeline();
    // The lane labels column and the rulers.
    g.setColour(palette::surface);
    g.fillRect(t.getX() - labelWidth, t.getY(), labelWidth, t.getHeight());
    paintRuler(g, { t.getX(), t.getY(), t.getWidth(), rulerHeight });
    g.setColour(palette::secondary);
    g.setFont(style::font(11.0f));
    g.drawText("Bars", t.getX() - labelWidth, t.getY(), labelWidth - 8, 24, juce::Justification::centredRight);
    g.drawText("Time", t.getX() - labelWidth, t.getY() + 24, labelWidth - 8, 16, juce::Justification::centredRight);
    // The guide's transient band.
    const auto band = bandBounds();
    g.setColour(style::colours::automationLane);
    g.fillRect(band);
    g.setColour(palette::secondary);
    g.setFont(style::font(style::metrics::small));
    g.drawText("Markers", t.getX() - labelWidth, band.getY(), labelWidth - 8, bandHeight, juce::Justification::centredRight);
    {
        // The candidates under a threshold, grey and short; then the transients that count.
        g.setColour(palette::secondary.withAlpha(0.7f));
        for (const auto index : sourceLanes())
        {
            const auto& lane = lanes[index];
            for (const auto& t : session.ignoredTransients(lane.part))
            {
                const auto x = xOf(lane.start + lane.partOf(t.seconds));
                if (x >= band.getX() && x <= band.getRight()) g.fillRect(x - 0.5f, band.getY() + 8.0f, 1.0f, bandHeight - 8.0f);
            }
        }
        const auto list = marks();
        for (size_t i = 0; i < list.size(); ++i)
        {
            const auto* lane = &lanes[list[i].lane];
            auto source = list[i].source;
            if (drag && drag->kind == Drag::Kind::transient && drag->index == i && drag->moved) source = lane->sourceOf(drag->toSeconds - lane->start);
            const auto x = xOf(lane->start + lane->partOf(source));
            if (x < band.getX() || x > band.getRight()) continue;
            const bool selected = selectedTransients.count(i) > 0;
            const bool hand = list[i].hand;
            g.setColour(selected ? palette::danger : hand ? style::colours::capLight : palette::accent);
            g.fillRect(x - 1.0f, static_cast<float>(band.getY() + (hand || selected ? 6 : 2)), 2.0f, static_cast<float>(band.getBottom() - band.getY() - (hand || selected ? 6 : 2)));
            if (hand || selected)
            {
                g.setColour(selected ? palette::selection : style::colours::capLight);
                g.fillEllipse(x - 3.0f, band.getY() + 1.0f, 6.0f, 6.0f);
            }
        }
        const auto sources = sourceLanes();
        if (std::any_of(sources.begin(), sources.end(), [this](size_t i) { return session.detectingTransients(lanes[i].part); }))
            style::paintSweepBar(g, band.toFloat().withTrimmedTop(band.getHeight() - 3.0f), juce::Time::getMillisecondCounterHiRes() / 1000.0);
    }
    {
        // The lanes scroll under the rulers and the band; their label column scrolls with them.
        const juce::Graphics::ScopedSaveState keep(g);
        g.reduceClipRegion(lanesArea().withLeft(lanesArea().getX() - labelWidth));
        if (sharedRow)
        {
            // The row and its label from the focused part, then each other part inside its own span.
            const auto* focused = focusLane();
            const auto first = focused != nullptr ? static_cast<size_t>(focused - lanes.data()) : size_t { 0 };
            paintLane(g, lanes[first], laneBounds(first));
            for (size_t i = 0; i < lanes.size(); ++i)
            {
                if (i == first) continue;
                const juce::Graphics::ScopedSaveState part(g);
                g.reduceClipRegion(spanBounds(i));
                paintLane(g, lanes[i], laneBounds(i));
            }
        }
        else
            for (size_t i = 0; i < lanes.size(); ++i) paintLane(g, lanes[i], laneBounds(i));
    }
    // The playhead.
    const auto playhead = xOf(playheadSeconds);
    if (playhead >= t.getX() && playhead <= t.getRight())
    {
        g.setColour(palette::accent);
        g.fillRect(playhead, static_cast<float>(t.getY()), 1.0f, static_cast<float>(t.getHeight()));
    }
    if (lanes.empty())
    {
        g.setColour(palette::secondary);
        g.setFont(style::font(13.0f));
        g.drawText("Select an audio part.", t, juce::Justification::centred);
    }
}

void AudioEditorPanel::paintRuler(juce::Graphics& g, juce::Rectangle<int> r) const
{
    // A bar that starts left of the ruler keeps its line and labels out of the caption column.
    const juce::Graphics::ScopedSaveState keep(g);
    g.reduceClipRegion(r);
    g.setColour(palette::surface);
    g.fillRect(r);
    g.setColour(palette::divider);
    g.fillRect(r.getX(), r.getBottom() - 1, r.getWidth(), 1);
    const auto fromBeat = session.beatAtSeconds(std::max(0.0, secondsAt(static_cast<float>(r.getX()))));
    const auto toBeat = session.beatAtSeconds(std::max(0.0, secondsAt(static_cast<float>(r.getRight()))));
    const auto bars = meter::barsBetween(session.timeSignatures(), fromBeat, toBeat + 1.0e-6);
    int lastLabel = -1000;
    for (const auto& bar : bars)
    {
        const auto x = xOf(session.secondsAtBeat(bar.start));
        g.setColour(palette::barLine);
        g.fillRect(x, static_cast<float>(r.getY()), 1.0f, 24.0f);
        const auto beatStep = bar.length / bar.numerator;
        for (int k = 1; k < bar.numerator; ++k)
        {
            const auto bx = xOf(session.secondsAtBeat(bar.start + k * beatStep));
            if (bx - x < style::roll::minimumGridPixels) break;
            g.fillRect(bx, r.getY() + 16.0f, 1.0f, 8.0f);
        }
        if (x - lastLabel < 36) continue;
        lastLabel = static_cast<int>(x);
        g.setColour(palette::text);
        g.setFont(style::font(11.0f));
        g.drawText(juce::String(bar.number), static_cast<int>(x) + 4, r.getY() + 3, 40, 16, juce::Justification::centredLeft);
        g.setColour(palette::secondary);
        g.setFont(style::font(style::metrics::small));
        const auto seconds = session.secondsAtBeat(bar.start);
        g.drawText(juce::String(static_cast<int>(seconds) / 60) + ":" + juce::String(std::fmod(seconds, 60.0), 3).paddedLeft('0', 6), static_cast<int>(x) + 4,
                   r.getY() + 24, 80, 16, juce::Justification::centredLeft);
    }
}

void AudioEditorPanel::paintLane(juce::Graphics& g, const Lane& lane, juce::Rectangle<int> r) const
{
    // The label column.
    auto label = juce::Rectangle<int>(r.getX() - labelWidth, r.getY(), labelWidth, r.getHeight());
    g.setColour(palette::surface);
    g.fillRect(label);
    g.setColour(lane.colour);
    g.fillRect(label.getX(), label.getY() + 8, 3, 34);
    g.setColour(palette::text);
    g.setFont(style::font(12.0f).boldened());
    g.drawText(lane.track, label.getX() + 10, label.getY() + 8, labelWidth - 14, 16, juce::Justification::centredLeft, true);
    g.setColour(palette::secondary);
    g.setFont(style::font(11.0f));
    g.drawText(lane.name, label.getX() + 10, label.getY() + 24, labelWidth - 14, 16, juce::Justification::centredLeft, true);
    // Grid, part body, waveform through the warp map, inside the lane: a bar or a part that starts left of it stays
    // out of the label column.
    const juce::Graphics::ScopedSaveState keep(g);
    g.reduceClipRegion(r);
    g.setColour(palette::canvas);
    g.fillRect(r);
    const auto fromBeat = session.beatAtSeconds(std::max(0.0, secondsAt(static_cast<float>(r.getX()))));
    const auto toBeat = session.beatAtSeconds(std::max(0.0, secondsAt(static_cast<float>(r.getRight()))));
    for (const auto& bar : meter::barsBetween(session.timeSignatures(), fromBeat, toBeat + 1.0e-6))
    {
        g.setColour(palette::barLine);
        g.fillRect(xOf(session.secondsAtBeat(bar.start)), static_cast<float>(r.getY()), 1.0f, static_cast<float>(r.getHeight()));
        g.setColour(palette::grid);
        const auto beatStep = bar.length / bar.numerator;
        for (int k = 1; k < bar.numerator; ++k)
            g.fillRect(xOf(session.secondsAtBeat(bar.start + k * beatStep)), static_cast<float>(r.getY()), 1.0f, static_cast<float>(r.getHeight()));
    }
    g.setColour(style::colours::automationLane);
    g.fillRect(r.getX(), r.getY(), r.getWidth(), handleHeight);
    g.setColour(palette::divider);
    g.fillRect(r.getX(), r.getBottom() - 1, r.getWidth(), 1);
    const auto body = r.withTrimmedTop(handleHeight).withTrimmedBottom(1);
    // A marker dragged by hand redraws the waveform live.
    auto shown = lane;
    if (drag && drag->kind == Drag::Kind::marker && drag->moved && &lanes[drag->lane] == &lane && drag->index < shown.points.size())
    {
        auto& point = shown.points[drag->index];
        std::vector<audioQuantise::Marker> map;
        for (const auto& m : shown.markers) if (std::abs(m.source - point.source) >= 0.002) map.push_back(m);
        point.warp = lane.warpOf(drag->toSeconds - lane.start);
        map.push_back(point);
        if (std::none_of(map.begin(), map.end(), [](const audioQuantise::Marker& m) { return m.kind == audioQuantise::MarkerKind::edge; }))
        {
            map.push_back({ lane.sourceOf(0), lane.warpOf(0), audioQuantise::MarkerKind::edge });
            map.push_back({ lane.sourceOf(lane.length), lane.warpOf(lane.length), audioQuantise::MarkerKind::edge });
        }
        shown.markers = audioQuantise::normalised(map, lane.fileSeconds);
    }
    for (const auto& piece : lane.pieces) paintWave(g, piece, piece, body);
    paintWave(g, lane, shown, body);
    if (lane.preparing || std::any_of(lane.pieces.begin(), lane.pieces.end(), [](const Lane& p) { return p.preparing; }))
    {
        g.setColour(palette::secondary);
        g.setFont(style::font(11.0f));
        g.drawText(lane.name + audioEditor::middot() + juce::String::fromUTF8("Preparing warp…"), body.reduced(6, 2).removeFromTop(18), juce::Justification::centredLeft);
    }
    // The threshold of a lane whose transients count: a dashed accent pair around the centre, scaled like the
    // waveform (D72's strip silence threshold), its level at the right; the candidates under it ticked grey.
    const auto laneIndex = static_cast<size_t>(&lane - lanes.data());
    if (countsTransients(laneIndex))
    {
        const auto db = drag && drag->kind == Drag::Kind::threshold && drag->lane == laneIndex ? drag->toSeconds : session.transientThreshold(lane.part);
        const auto offset = thresholdOffset(laneIndex, db);
        const auto mid = static_cast<float>(body.getCentreY());
        g.setColour(palette::accent);
        for (const auto y : { mid - offset, mid + offset })
            for (float x = static_cast<float>(body.getX()); x < body.getRight(); x += 8.0f)
                g.fillRect(x, y, std::min(5.0f, body.getRight() - x), 1.0f);
        g.setColour(palette::secondary);
        for (const auto& t : session.ignoredTransients(lane.part))
        {
            const auto x = xOf(lane.start + lane.partOf(t.seconds));
            if (x >= body.getX() && x <= body.getRight()) g.fillRect(x - 0.75f, mid - offset - 8.0f, 1.5f, 6.0f);
        }
        const auto text = juce::String(juce::roundToInt(db)).replace("-", juce::String::fromUTF8("\xe2\x88\x92")) + " dB";
        const juce::Rectangle<float> chip(body.getRight() - 52.0f, std::max(static_cast<float>(body.getY()) + 1.0f, mid - offset - 17.0f), 46.0f, 15.0f);
        g.setColour(palette::accent);
        g.fillRoundedRectangle(chip, 3.0f);
        g.setColour(palette::background);
        g.setFont(style::font(style::metrics::small).boldened());
        g.drawText(text, chip, juce::Justification::centred);
    }
    paintGainLine(g, laneIndex, body); // D77
    // The markers: a dashed line through the waveform and a handle in the warp row.
    for (size_t i = 0; i < shown.points.size(); ++i)
    {
        auto x = xOf(lane.start + shown.partOf(shown.points[i].source));
        if (x < r.getX() || x > r.getRight()) continue;
        const bool selected = selectedMarkers.count({ laneIndex, i }) > 0;
        g.setColour(palette::accent.withAlpha(0.65f));
        for (float y = static_cast<float>(body.getY()); y < body.getBottom(); y += 6.0f) g.fillRect(x, y, 1.0f, 3.0f);
        juce::Path handle;
        handle.startNewSubPath(x - 4.0f, r.getY() + 1.0f);
        handle.lineTo(x + 4.0f, r.getY() + 1.0f);
        handle.lineTo(x + 4.0f, r.getY() + 7.0f);
        handle.lineTo(x, r.getY() + 12.0f);
        handle.lineTo(x - 4.0f, r.getY() + 7.0f);
        handle.closeSubPath();
        g.setColour(selected ? palette::selection : palette::accent);
        g.fillPath(handle);
        if (selected) { g.setColour(style::colours::capLight); g.strokePath(handle, juce::PathStrokeType(1.0f)); }
    }
}

void AudioEditorPanel::paintWave(juce::Graphics& g, const Lane& piece, const Lane& shown, juce::Rectangle<int> body) const
{
    const auto x0 = std::max(static_cast<float>(body.getX()), xOf(piece.start)), x1 = std::min(static_cast<float>(body.getRight()), xOf(piece.start + piece.length));
    if (x1 <= x0) return;
    g.setColour(piece.colour.withAlpha(0.10f));
    g.fillRect(juce::Rectangle<float>(x0, static_cast<float>(body.getY()), x1 - x0, static_cast<float>(body.getHeight())));
    if (piece.thumbnail == nullptr || piece.thumbnail->getTotalLength() <= 0) return;
    // The arrangement's smoothed outline, read through the warp map: the file's own samples where the overview is
    // coarser than a column (D105), the overview otherwise.
    const auto from = secondsAt(static_cast<float>(body.getX())), to = secondsAt(static_cast<float>(body.getRight()));
    const auto toSource = [&shown, &piece](double seconds) { return shown.sourceOf(seconds - piece.start); };
    // Only the columns inside the clip are read and drawn (a playhead strip repaints a few).
    const auto clip = g.getClipBounds();
    const auto xa = std::max(x0, static_cast<float>(clip.getX())), xb = std::min(x1, static_cast<float>(clip.getRight()));
    if (xb <= xa) return;
    const auto s0 = toSource(secondsAt(xa - 8.0f)), s1 = toSource(secondsAt(xb + 8.0f));
    const auto channels = piece.thumbnail->getNumChannels();
    waveform::ColumnPeaks peaks = waveform::thumbnailPeaks(*piece.thumbnail, 0, channels);
    if (auto* reader = sampleReaders.readerFor(juce::File(piece.reference)); reader != nullptr && to > from
        && std::abs(s1 - s0) / (xb - xa + 16.0f) * reader->sampleRate < waveform::overviewSamplesPerPixel)
        peaks = waveform::filePeaks(*reader, std::max(0.0, std::min(s0, s1)), std::max(s0, s1), 0, channels);
    const juce::Graphics::ScopedSaveState saved(g);
    g.reduceClipRegion(juce::Rectangle<float>(x0, static_cast<float>(body.getY()), x1 - x0, static_cast<float>(body.getHeight())).getSmallestIntegerContainer());
    g.setColour(piece.colour.withAlpha(piece.preparing ? 0.45f : 0.95f));
    const auto inner = body.reduced(0, 2);
    const juce::Rectangle<int> columns(juce::roundToInt(std::floor(xa)), inner.getY(), juce::roundToInt(std::ceil(xb - std::floor(xa))), inner.getHeight());
    // D77: scaled by the part's gain curve at each column's original-file second.
    const auto curve = gainScale(piece);
    waveform::fillSmooth(g, inner, columns, from, to, 1.0f, [&peaks, &toSource, &curve](double s, double e)
    {
        const auto a = toSource(s), b = toSource(e);
        const auto [least, most] = peaks(std::min(a, b), std::max(a, b) + 1.0e-5);
        const auto k = curve ? curve((a + b) * 0.5) : 1.0f;
        return std::pair { least * k, most * k };
    }, 2);
}

void AudioEditorPanel::resized()
{
    drawer->setBounds(0, headerHeight, drawerWidth, getHeight() - headerHeight);
    clampLaneScroll();
    if (!viewFitted) fitView();
}

// ---- Gestures -----------------------------------------------------------------------------------

void AudioEditorPanel::locate(float x)
{
    session.moveTransport(session.beatAtSeconds(std::max(0.0, secondsAt(x))));
    playheadSeconds = session.secondsAtBeat(session.positionInBeats());
    repaint();
}

void AudioEditorPanel::editTransients(const std::function<juce::Result()>& change)
{
    const bool previewing = session.audioQuantisePreviewing();
    if (previewing) session.cancelAudioQuantisePreview();
    if (const auto result = change(); result.failed()) status(result.getErrorMessage());
    if (previewing) previewQuantize();
    reload();
}

std::optional<size_t> AudioEditorPanel::thresholdLane() const
{
    if (drag && drag->kind == Drag::Kind::threshold) return drag->lane;
    const auto list = sourceLanes();
    for (const auto i : list) if (lanes[i].part == focusPart) return i;
    return list.empty() ? std::nullopt : std::optional<size_t>(list.front());
}
void AudioEditorPanel::showThreshold(double db)
{
    const auto lane = thresholdLane();
    if (!lane) return;
    const auto& part = lanes[*lane].part;
    session.setTransientThreshold(part, db, false);
    status("Threshold " + juce::String(session.transientThreshold(part), 1) + " dB" + audioEditor::middot()
           + juce::String(static_cast<int>(session.transients(part).size())) + " transients");
    reload();
}
void AudioEditorPanel::commitThreshold(double from, double to)
{
    session.holdWarpRenders(false);
    const auto lane = thresholdLane();
    if (!lane) return;
    const auto part = lanes[*lane].part;
    session.setTransientThreshold(part, from, false);
    if (std::abs(to - from) < 1.0e-6) { reload(); return; }
    editTransients([this, part, to] { session.setTransientThreshold(part, to, true); return juce::Result::ok(); });
}

void AudioEditorPanel::mouseDown(const juce::MouseEvent& e)
{
    grabKeyboardFocus();
    drag.reset();
    locating = false;
    const auto p = e.position;
    // The rulers locate, as the piano roll's do.
    if (p.y >= timeline().getY() && p.y < timeline().getY() + rulerHeight && p.x >= timeline().getX())
    {
        locating = true;
        locate(p.x);
        return;
    }
    const auto sources = sourceLanes();
    if (bandBounds().toFloat().contains(p) && !sources.empty())
    {
        if (const auto hit = transientAt(p.x))
        {
            const auto mark = marks()[*hit];
            if (e.mods.isAltDown())
            {
                selectedTransients.clear();
                editTransients([this, part = lanes[mark.lane].part, gone = mark.source] { return session.removeTransients(part, { gone }); });
                return;
            }
            if (!e.mods.isShiftDown()) selectedTransients.clear();
            selectedTransients.insert(*hit);
            selectedMarkers.clear();
            drag = Drag { Drag::Kind::transient, mark.lane, *hit, mark.source, secondsAt(p.x), false, p.x };
            repaint();
            return;
        }
        // A click on the band's empty space adds a transient there, to the focused lane when it counts.
        const auto focused = std::find_if(sources.begin(), sources.end(), [this](size_t i) { return lanes[i].part == focusPart; });
        const auto& lane = lanes[focused != sources.end() ? *focused : sources.front()];
        const auto source = lane.sourceOf(secondsAt(p.x) - lane.start);
        selectedTransients.clear();
        editTransients([this, part = lane.part, source] { return session.addTransient(part, source); });
        return;
    }
    const auto index = laneAt(p);
    if (index < 0) { selectedTransients.clear(); selectedMarkers.clear(); repaint(); return; }
    const auto laneIndex = static_cast<size_t>(index);
    // A click in a lane focuses it.
    if (focusPart != lanes[laneIndex].part) { focusPart = lanes[laneIndex].part; reload(); }
    if (p.y < laneBounds(laneIndex).getY() + handleHeight + 4)
        if (const auto hit = markerAt(laneIndex, p.x))
        {
            if (!e.mods.isShiftDown()) selectedMarkers.clear();
            selectedMarkers.insert({ laneIndex, *hit });
            selectedTransients.clear();
            drag = Drag { Drag::Kind::marker, laneIndex, *hit, lanes[laneIndex].points[*hit].source, secondsAt(p.x), false, p.x };
            repaint();
            return;
        }
    if (pressGain(laneIndex, e)) return; // D77
    if (const auto lane = thresholdAt(p))
    {
        const auto db = session.transientThreshold(lanes[*lane].part);
        drag = Drag { Drag::Kind::threshold, *lane, 0, db, db, false, p.x };
        session.holdWarpRenders(true); // the copy is rendered once, on release
        repaint();
        return;
    }
    selectedTransients.clear();
    selectedMarkers.clear();
    // D77: with the gain lines shown, Select on empty waveform starts a marquee over the lane's gain points (Shift or
    // Cmd adds to the selection); a plain click clears it.
    if (session.showEditorGainLines() && laneBody(laneIndex).contains(p.toInt()) && session.canEditGainCurve(lanes[laneIndex].part))
        gainEditor.press(session, gainContext(laneIndex), automationLane::Editor::Tool::select, e);
    repaint();
}

void AudioEditorPanel::mouseDrag(const juce::MouseEvent& e)
{
    if (locating) { locate(e.position.x); return; }
    if (gainEditor.active()) { gainEditor.drag(e); repaint(); return; }
    if (gainDrag && gainDrag->lane < lanes.size())
    {
        // ⇧ fine: a tenth of the travel.
        const auto body = laneBody(gainDrag->lane).toFloat();
        const auto y = gainDrag->downY + (e.position.y - gainDrag->downY) * (e.mods.isShiftDown() ? 0.1f : 1.0f);
        const auto startY = body.getBottom() - static_cast<float>(gainCurve::positionOf(gainDrag->startDb)) * body.getHeight();
        const auto value = juce::jlimit(0.0, 1.0, static_cast<double>((body.getBottom() - (startY + (y - gainDrag->downY))) / std::max(1.0f, body.getHeight())));
        const auto db = std::max(audioAnalysis::minimumGain, gainCurve::dbOf(value));
        if (std::abs(db - gainDrag->db) < 1.0e-4) return;
        if (const auto result = session.changeAudioPartGains({ { lanes[gainDrag->lane].part, db } }, gainDrag->moved); result.failed()) status(result.getErrorMessage());
        gainDrag->db = db;
        gainDrag->moved = true;
        status("Part gain " + ProjectSession::gainText(db));
        repaint();
        return;
    }
    if (!drag) return;
    if (drag->kind == Drag::Kind::threshold)
    {
        // The pair opens or closes around the centre: the pointer's distance from it is the level.
        const auto body = laneBounds(drag->lane).withTrimmedTop(handleHeight).withTrimmedBottom(1);
        const auto half = body.getHeight() * 0.5f - 2.0f;
        const auto level = std::abs(e.position.y - body.getCentreY()) / std::max(1.0f, half);
        const auto db = std::clamp(static_cast<double>(juce::Decibels::gainToDecibels(level, -200.0f)), audioQuantise::minimumThresholdDb, 0.0);
        drag->moved = drag->moved || std::abs(db - drag->fromSource) > 1.0e-3;
        drag->toSeconds = db;
        showThreshold(db);
        return;
    }
    if (std::abs(e.position.x - drag->startX) > 2.0f) drag->moved = true;
    auto seconds = secondsAt(e.position.x);
    if (drag->kind == Drag::Kind::marker)
    {
        // Never across the neighbours.
        const auto& lane = lanes[drag->lane];
        const auto here = lane.partOf(lane.points[drag->index].source);
        const auto low = drag->index > 0 ? lane.partOf(lane.points[drag->index - 1].source) : 0.0;
        const auto high = drag->index + 1 < lane.points.size() ? lane.partOf(lane.points[drag->index + 1].source) : lane.length;
        juce::ignoreUnused(here);
        seconds = lane.start + std::clamp(seconds - lane.start, low + 0.002, high - 0.002);
        status(juce::String((seconds - (lane.start + here)) * 1000.0, 1) + " ms");
    }
    drag->toSeconds = seconds;
    repaint();
}

void AudioEditorPanel::mouseUp(const juce::MouseEvent&)
{
    locating = false;
    if (gainEditor.active())
    {
        if (const auto result = gainEditor.release(session); result.failed()) status(result.getErrorMessage());
        reload();
        return;
    }
    if (gainDrag) { gainDrag.reset(); reload(); return; }
    if (!drag) return;
    const auto done = *drag;
    drag.reset();
    if (done.kind == Drag::Kind::threshold) session.holdWarpRenders(false);
    if (!done.moved) { repaint(); return; }
    if (done.kind == Drag::Kind::threshold)
    {
        // One undo step from the value before the drag.
        commitThreshold(done.fromSource, done.toSeconds);
        return;
    }
    if (done.kind == Drag::Kind::transient)
    {
        if (done.lane < lanes.size())
        {
            const auto& lane = lanes[done.lane];
            const auto to = lane.sourceOf(done.toSeconds - lane.start);
            selectedTransients.clear();
            editTransients([this, part = lane.part, from = done.fromSource, to] { return session.moveTransient(part, from, to); });
            return;
        }
        selectedTransients.clear();
    }
    else if (done.lane < lanes.size() && done.index < lanes[done.lane].points.size())
    {
        // The pentagon places its marker in time: the audio stretches.
        const auto& lane = lanes[done.lane];
        const auto point = lane.points[done.index];
        const auto warp = lane.warpOf(done.toSeconds - lane.start);
        editTransients([this, part = lane.part, point, warp] { return session.moveWarpMarker(part, point.source, warp, point.kind); });
        return;
    }
    reload();
}

void AudioEditorPanel::mouseDoubleClick(const juce::MouseEvent& e)
{
    // A double-click in a waveform adds a marker (a transient) there, snapped to a candidate within a few pixels
    // (Alt free). A lane that follows the guides takes its markers from them.
    const auto index = laneAt(e.position);
    if (index < 0 || e.position.y < laneBounds(static_cast<size_t>(index)).getY() + handleHeight) return;
    if (!ownMarkers(static_cast<size_t>(index))) { status("This part follows the guides: add the marker on a guide."); return; }
    const auto& lane = lanes[static_cast<size_t>(index)];
    const auto source = snappedSource(lane, e.position.x, e.mods.isAltDown());
    editTransients([this, part = lane.part, source] { return session.addTransient(part, source); });
}

void AudioEditorPanel::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (e.mods.isCommandDown())
    {
        const auto anchor = secondsAt(e.position.x);
        pixelsPerSecond = std::clamp(pixelsPerSecond * std::pow(1.25, wheel.deltaY * 4.0), 2.0, 48000.0 * 16.0);
        viewStart = anchor - (e.position.x - timeline().getX()) / pixelsPerSecond;
    }
    else if (std::abs(wheel.deltaY) > std::abs(wheel.deltaX) && !e.mods.isShiftDown() && lanesHeight() > lanesArea().getHeight())
    {
        // Vertical over overflowing lanes scrolls them; Shift or a sideways swipe moves in time.
        laneScroll -= juce::roundToInt(wheel.deltaY * 300.0f);
        clampLaneScroll();
    }
    else
    {
        viewStart -= (std::abs(wheel.deltaX) > std::abs(wheel.deltaY) ? wheel.deltaX : wheel.deltaY) * 200.0 / pixelsPerSecond;
        if (onScrolled) onScrolled();
    }
    viewFitted = true;
    repaint();
}

bool AudioEditorPanel::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey && gainEditor.active()) { gainEditor.cancel(); repaint(); return true; }
    if (key == juce::KeyPress::escapeKey && drag)
    {
        if (drag->kind == Drag::Kind::threshold)
        {
            session.setTransientThreshold(lanes[drag->lane].part, drag->fromSource, false);
            session.holdWarpRenders(false);
        }
        drag.reset();
        reload();
        return true;
    }
    if ((key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey) && hasSelection())
    {
        if (onDeleteKey) onDeleteKey(); else deleteSelection();
        return true;
    }
    return false;
}

// ---- Commands -----------------------------------------------------------------------------------

void AudioEditorPanel::deleteSelection()
{
    if (gainEditor.hasSelection()) // D77: the selected gain points, one undo step
    {
        if (const auto result = gainEditor.deleteSelection(session, "Delete gain points"); result.failed()) status(result.getErrorMessage());
        reload();
        return;
    }
    if (!selectedTransients.empty())
    {
        const auto list = marks();
        std::map<size_t, std::vector<double>> gone;
        for (const auto i : selectedTransients) if (i < list.size()) gone[list[i].lane].push_back(list[i].source);
        for (const auto& [lane, seconds] : gone)
            editTransients([this, part = lanes[lane].part, seconds] { return session.removeTransients(part, seconds); });
    }
    // A pentagon is its transient: deleting it removes the transient (a guided one, on a lane that follows the
    // guides, only stops pulling).
    std::map<size_t, std::vector<double>> sources;
    for (const auto& [lane, index] : selectedMarkers)
        if (lane < lanes.size() && index < lanes[lane].points.size()) sources[lane].push_back(lanes[lane].points[index].source);
    for (const auto& [lane, list] : sources)
    {
        if (ownMarkers(lane)) editTransients([this, part = lanes[lane].part, list] { return session.removeTransients(part, list); });
        else editTransients([this, part = lanes[lane].part, list] { return session.removeWarpMarkers(part, list); });
    }
    selectedTransients.clear();
    selectedMarkers.clear();
    reload();
}

bool AudioEditorPanel::canAddAtPlayhead() const
{
    const auto* lane = focusLane();
    if (!lane || !ownMarkers(static_cast<size_t>(lane - lanes.data()))) return false;
    const auto now = session.secondsAtBeat(session.positionInBeats());
    return now > lane->start && now < lane->start + lane->length;
}
void AudioEditorPanel::addMarkerAtPlayhead()
{
    if (!canAddAtPlayhead()) return;
    const auto* lane = focusLane();
    const auto p = session.secondsAtBeat(session.positionInBeats()) - lane->start;
    const auto source = lane->sourceOf(p);
    editTransients([this, source] { return session.addTransient(focusPart, source); });
}
void AudioEditorPanel::findMarkers()
{
    if (parts.empty()) return;
    if (const auto result = session.detectTransients(parts); result.failed()) status(result.getErrorMessage());
    startTimerHz(25);
    reload();
}
bool AudioEditorPanel::canSliceAtMarkers() const { return canQuantize() && hasMarkers(); }
void AudioEditorPanel::sliceAtMarkers()
{
    if (!canSliceAtMarkers()) return;
    int cuts = 0;
    const auto result = session.sliceAtMarkers(parts, drawer->crossfadeMs / 1000.0, cuts);
    status(result.failed() ? result.getErrorMessage() : juce::String(cuts) + (cuts == 1 ? " cut" : " cuts"));
    reload();
}
void AudioEditorPanel::toggleGuide(const juce::ValueTree& part)
{
    if (std::find(parts.begin(), parts.end(), part) == parts.end()) return;
    selectedTransients.clear();
    editTransients([this, part] { return session.setGuideParts({ part }, !session.isGuidePart(part)); });
    drawer->refresh();
}

ProjectSession::AudioQuantiseRequest AudioEditorPanel::request() const
{
    ProjectSession::AudioQuantiseRequest r;
    r.parts = parts;
    r.slice = drawer->slice;
    r.settings = drawer->settings;
    r.crossfade = drawer->crossfadeMs / 1000.0;
    return r;
}

bool AudioEditorPanel::canQuantize() const { return !parts.empty() && session.audioQuantiseRefusal(parts).isEmpty(); }

void AudioEditorPanel::previewQuantize()
{
    if (parts.empty()) return;
    int moved = 0;
    const auto result = session.previewAudioQuantise(request(), moved);
    // A Slice preview replaces the parts by their pieces: the first piece keeps the part's place.
    drawer->previewing = session.audioQuantisePreviewing();
    drawer->readout = result.failed() ? result.getErrorMessage()
                    : moved == 0 ? juce::String("Nothing to quantize.")
                    : juce::String(moved) + (moved == 1 ? " transient moves" : " transients move")
                      + (parts.size() < 2 ? juce::String()
                         : std::any_of(parts.begin(), parts.end(), [this](const juce::ValueTree& p) { return session.isGuidePart(p); })
                           ? audioEditor::middot() + "all parts move together"
                           : audioEditor::middot() + "no guide: each part on its own");
    drawer->refresh();
    reload();
}

void AudioEditorPanel::quantize()
{
    if (parts.empty()) return;
    int moved = 0;
    juce::Result result = juce::Result::ok();
    if (session.audioQuantisePreviewing())
    {
        session.applyAudioQuantisePreview();
        moved = -1;
    }
    else result = session.runAudioQuantise(request(), moved);
    drawer->previewing = false;
    drawer->readout = {};
    drawer->refresh();
    if (result.failed()) status(result.getErrorMessage());
    else if (moved == 0) status("Nothing to quantize.");
    else status(drawer->slice ? "Quantize audio: sliced into pieces on the grid" : "Quantize audio: transients warped onto the grid");
    reload();
}

void AudioEditorPanel::cancelPreview()
{
    session.cancelAudioQuantisePreview();
    drawer->previewing = false;
    drawer->readout = {};
    drawer->refresh();
    reload();
}

void AudioEditorPanel::status(const juce::String& text) const { if (onStatus) onStatus(text); }

// ---- D77 gain lines ---------------------------------------------------------------------------------

automationLane::Editor::Context AudioEditorPanel::gainContext(size_t index) const
{
    const auto& lane = lanes[index];
    automationLane::Editor::Context context;
    context.track = lane.part.getParent();
    context.key = ProjectSession::gainLaneSecondsKey;
    context.part = lane.part;
    context.frame = { laneBody(index).toFloat().reduced(0, 2), static_cast<double>(xOf(lane.start)), pixelsPerSecond };
    context.lowest = 0.0;
    context.highest = lane.length;
    const auto start = lane.start;
    const auto scale = pixelsPerSecond * session.secondsPerBeatAt(start);
    context.snap = [this, start, scale](double s)
    { return session.secondsAtBeat(session.snapToGrid(session.beatAtSeconds(start + s), scale)) - start; };
    context.gridLines = [this, start, scale](double from, double to)
    {
        auto lines = session.gridLines(session.beatAtSeconds(start + from), session.beatAtSeconds(start + to), scale);
        for (auto& line : lines) line = session.secondsAtBeat(line) - start;
        return lines;
    };
    context.lanesIn = [this, index](juce::Rectangle<float>) { return std::vector<automationLane::Editor::Context> { gainContext(index) }; };
    return context;
}

std::function<double(double)> AudioEditorPanel::gainPositionAt(const Lane& lane) const
{
    const auto gain = session.partGainDb(lane.part);
    if (gainEditor.editing(lane.part.getParent(), ProjectSession::gainLaneSecondsKey, lane.part))
    {
        const auto points = gainEditor.pointsFor(session, lane.part.getParent(), ProjectSession::gainLaneSecondsKey, lane.part);
        if (!points.empty())
            return [points, start = lane.start](double seconds) { return automationLane::valueAt(points, seconds - start, false); };
    }
    const auto points = session.gainCurvePoints(lane.part);
    const auto mapping = session.gainCurveMapping(lane.part);
    if (points.empty() || !mapping) return [level = gainCurve::positionOf(gain)](double) { return level; };
    return [points, gain, map = *mapping](double seconds) { return gainCurve::positionAt(points, gain, map.anchorOf(seconds)); };
}

std::function<float(double)> AudioEditorPanel::gainScale(const Lane& lane) const
{
    const auto mapping = session.gainCurveMapping(lane.part);
    const bool editing = gainEditor.editing(lane.part.getParent(), ProjectSession::gainLaneSecondsKey, lane.part);
    if (!mapping || (!editing && session.gainCurvePoints(lane.part).empty())) return {};
    const auto gain = session.partGainDb(lane.part);
    return [at = gainPositionAt(lane), map = *mapping, gain](double source)
    { return static_cast<float>(gainCurve::gainOf(gainCurve::dbOf(at(map.editOf(source)))) / gainCurve::gainOf(gain)); };
}

void AudioEditorPanel::paintGainLine(juce::Graphics& g, size_t index, juce::Rectangle<int> body) const
{
    if (!session.showEditorGainLines()) return;
    const auto& lane = lanes[index];
    const auto context = gainContext(index);
    const auto& frame = context.frame;
    const auto x0 = std::max(static_cast<float>(body.getX()), xOf(lane.start)), x1 = std::min(static_cast<float>(body.getRight()), xOf(lane.start + lane.length));
    if (x1 <= x0 || frame.band.getHeight() < 8) return;
    const juce::Graphics::ScopedSaveState saved(g);
    g.reduceClipRegion(juce::Rectangle<float>(x0, frame.band.getY() - 6, x1 - x0, frame.band.getHeight() + 12).getSmallestIntegerContainer());
    const bool live = session.canEditGainCurve(lane.part);
    const float zeroY = frame.y(gainCurve::unityPosition);
    g.setColour(palette::text.withAlpha(0.28f));
    for (float x = x0; x < x1; x += 6.0f) g.fillRect(x, zeroY, std::min(3.0f, x1 - x), 1.0f);
    g.setColour(palette::secondary);
    g.setFont(style::font(style::metrics::small));
    g.drawText("0 dB", juce::Rectangle<float>(x1 - 40, zeroY - 14, 34, 12), juce::Justification::centredRight, false);
    const auto at = gainPositionAt(lane);
    juce::Path line;
    for (float x = x0; ; x += 2.0f)
    {
        const auto px = std::min(x, x1);
        const auto y = frame.y(at(secondsAt(px)));
        if (x == x0) line.startNewSubPath(px, y); else line.lineTo(px, y);
        if (px >= x1) break;
    }
    g.setColour(live ? style::colours::capLight : palette::disabled);
    g.strokePath(line, juce::PathStrokeType(1.5f));
    const auto track = context.track;
    const auto points = gainEditor.pointsFor(session, track, context.key, lane.part);
    const auto selected = gainEditor.selectionFor(track, context.key, lane.part);
    const auto doomed = gainEditor.doomedFor(track, context.key, lane.part);
    for (size_t i = 0; i + 1 < points.size(); ++i)
        if (automationLane::bendable(points, i) && std::abs(points[i].curve) > 1.0e-6)
        {
            g.setColour(style::colours::capLight.withAlpha(0.75f));
            g.drawEllipse(juce::Rectangle<float>(6, 6).withCentre(automationLane::bendHandle(points, i, frame)), 1.0f);
        }
    for (size_t i = 0; i < points.size(); ++i)
    {
        const auto dot = juce::Rectangle<float>(8, 8).withCentre({ frame.x(points[i].beat), frame.y(points[i].value) });
        g.setColour(doomed.count(i) ? palette::danger : selected.count(i) ? palette::selection : palette::canvas);
        g.fillEllipse(dot);
        g.setColour(live ? style::colours::capLight : palette::disabled);
        g.drawEllipse(dot.reduced(0.75f), 1.5f);
    }
    if (const auto area = gainEditor.marquee()) style::paintRangeOverlay(g, *area, true);
    // The dragged point's readout: its level and where it sits.
    if (gainEditor.active() && !selected.empty() && *selected.begin() < points.size())
    {
        const auto& p = points[*selected.begin()];
        const auto text = ProjectSession::gainText(gainCurve::dbOf(p.value)) + audioEditor::middot()
                        + session.formatPosition(timecode::Format::bars, session.beatAtSeconds(lane.start + p.beat));
        g.setFont(style::font(style::metrics::small));
        const auto w = juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), text) + 12.0f;
        const juce::Rectangle<float> chip(frame.x(p.beat) + 8, std::max(frame.band.getY(), frame.y(p.value) - 26), w, 18);
        g.setColour(palette::content);
        g.fillRoundedRectangle(chip, 2.0f);
        g.setColour(palette::text);
        g.drawText(text, chip, juce::Justification::centred);
    }
}

bool AudioEditorPanel::pressGain(size_t index, const juce::MouseEvent& e)
{
    if (index >= lanes.size() || e.mods.isPopupMenu() || !session.showEditorGainLines()) return false;
    const auto& lane = lanes[index];
    const auto context = gainContext(index);
    const auto points = session.gainLanePoints(lane.part, true);
    const auto onPoint = automationLane::pointAt(points, context.frame, e.position);
    const auto lineY = context.frame.y(gainPositionAt(lane)(secondsAt(e.position.x)));
    const bool inPart = e.position.x >= xOf(lane.start) && e.position.x <= xOf(lane.start + lane.length);
    const bool near = inPart && (std::abs(e.position.y - lineY) <= automationLane::hitRadius || onPoint
                                 || automationLane::bendAt(points, context.frame, e.position, false));
    if (!near && !(e.mods.isCommandDown() && inPart && context.frame.band.contains(e.position))) return false;
    if (!session.canEditGainCurve(lane.part))
    {
        status(session.isAraPart(lane.part) ? "Render the part's ARA edits to audio before drawing its gain." : "Relink the file to edit its gain curve.");
        return true;
    }
    selectedTransients.clear();
    selectedMarkers.clear();
    if (!e.mods.isCommandDown() && !e.mods.isAltDown() && points.empty())
    {
        if (session.isAudioTakePart(lane.part)) return true;
        const auto db = session.partGainDb(lane.part);
        gainDrag = GainDrag { index, db, db, e.position.y, false };
        return true;
    }
    const auto tool = e.mods.isCommandDown() ? automationLane::Editor::Tool::draw
                    : e.mods.isAltDown() && onPoint ? automationLane::Editor::Tool::erase
                                                    : automationLane::Editor::Tool::select;
    gainEditor.press(session, context, tool, e);
    repaint();
    return true;
}
}
