#include "ComposerStyle.h"
#include <melatonin_blur/melatonin_blur.h>
#include <algorithm>
#include <cmath>

namespace composer::style
{
// Piano roll -----------------------------------------------------------------
namespace
{
bool validView(double start, double length)
{
    return std::isfinite(start) && std::isfinite(length) && length > 0 && std::isfinite(start + length);
}
float beatToX(juce::Rectangle<int> area, double beat, double viewStart, double viewLength)
{
    return (float) (area.getX() + (beat - viewStart) / viewLength * area.getWidth());
}
float levelToY(juce::Rectangle<int> area, float normalised)
{
    const auto inset = juce::jmin(6.0f, (float) area.getHeight() * 0.25f);
    const auto usable = std::max(1.0f, (float) area.getHeight() - 2.0f * inset);
    return ((float) area.getBottom() - inset) - juce::jlimit(0.0f, 1.0f, normalised) * usable;
}
void fillLaneSurface(juce::Graphics& g, juce::Rectangle<int> area)
{
    g.setColour(colours::panel.withAlpha(0.45f)); g.fillRect(area);
    g.setColour(colours::divider);
    g.drawHorizontalLine(area.getBottom() - 1, (float) area.getX(), (float) area.getRight());
}
}

bool isBlackKey(int pitch)
{
    switch (((pitch % 12) + 12) % 12)
    {
        case 1: case 3: case 6: case 8: case 10: return true;
        default: return false;
    }
}

juce::String pitchName(int pitch)
{
    static constexpr const char* names[] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const auto octave = (pitch >= 0 ? pitch : pitch - 11) / 12;
    return juce::String(names[((pitch % 12) + 12) % 12]) + juce::String(octave - 1);
}

std::optional<juce::Rectangle<int>> pitchRowBounds(juce::Rectangle<int> area, int pitch,
    int lowestPitch, int highestPitch, int rowHeight)
{
    if (area.isEmpty() || rowHeight <= 0 || highestPitch < lowestPitch || pitch < lowestPitch || pitch > highestPitch)
        return {};
    const auto y = area.getY() + (highestPitch - pitch) * rowHeight;
    const auto row = juce::Rectangle<int>(area.getX(), y, area.getWidth(), rowHeight).getIntersection(area);
    if (row.isEmpty()) return {};
    return row;
}

void paintPitchRows(juce::Graphics& g, juce::Rectangle<int> area, int lowestPitch, int highestPitch, int rowHeight)
{
    if (area.isEmpty() || rowHeight <= 0 || highestPitch < lowestPitch) return;
    juce::Graphics::ScopedSaveState state(g); g.reduceClipRegion(area);
    g.setColour(colours::canvas); g.fillRect(area);
    // A piano key cannot follow the semitone rows, so the rows carry the pitch class instead: a white
    // key's row is the lighter surface and a black key's row stays on the canvas. That is the only cue
    // that tells the composer which key a row belongs to, so it must read at a glance.
    const auto whiteRow = isLightTheme() ? colours::panel : colours::field.withAlpha(0.6f);
    for (int pitch = lowestPitch; pitch <= highestPitch; ++pitch)
    {
        if (isBlackKey(pitch)) continue;
        if (const auto row = pitchRowBounds(area, pitch, lowestPitch, highestPitch, rowHeight))
        {
            g.setColour(whiteRow);
            g.fillRect(*row);
        }
    }
    const auto octaveSeal = isLightTheme() ? colours::barLine : colours::background.darker(0.6f);
    for (int pitch = lowestPitch; pitch <= highestPitch; ++pitch)
    {
        const auto pitchClass = ((pitch % 12) + 12) % 12;
        // Two white rows meet twice per octave: F-E at the top edge of the E row, and C-B at the top
        // edge of the B row (C sits above B). Without a seal each pair merges into one light band. The
        // C-B edge is also the octave boundary and the edge the keybed's C key closes on, so it takes
        // the darker of the two seals.
        if (pitchClass != 11 && pitchClass != 4) continue;
        if (const auto row = pitchRowBounds(area, pitch, lowestPitch, highestPitch, rowHeight))
        {
            g.setColour(pitchClass == 11 ? octaveSeal : colours::canvas);
            g.drawHorizontalLine(row->getY(), (float) area.getX(), (float) area.getRight());
        }
    }
}

void paintPitchRows(juce::Graphics& g, juce::Rectangle<int> area, const std::vector<int>& pitches, int rowHeight)
{
    if (area.isEmpty() || rowHeight <= 0) return;
    juce::Graphics::ScopedSaveState state(g); g.reduceClipRegion(area);
    g.setColour(colours::canvas); g.fillRect(area);
    const auto whiteRow = isLightTheme() ? colours::panel : colours::field.withAlpha(0.6f);
    const auto octaveSeal = isLightTheme() ? colours::barLine : colours::background.darker(0.6f);
    for (size_t i = 0; i < pitches.size(); ++i)
    {
        const auto pitch = pitches[i];
        const juce::Rectangle<int> row(area.getX(), area.getY() + (int) i * rowHeight, area.getWidth(), rowHeight);
        if (!row.intersects(g.getClipBounds())) continue;
        if (!isBlackKey(pitch)) { g.setColour(whiteRow); g.fillRect(row); }
        // The seals of the unfolded rows (E-F, and the darker B-C), plus a darker seal over a gap.
        const bool gap = i > 0 && pitches[i - 1] != pitch + 1;
        const auto pitchClass = ((pitch % 12) + 12) % 12;
        if (gap || (i > 0 && (pitchClass == 11 || pitchClass == 4)))
        {
            g.setColour(gap || pitchClass == 11 ? octaveSeal : colours::canvas);
            g.drawHorizontalLine(row.getY(), (float) area.getX(), (float) area.getRight());
        }
    }
}

void paintKeyRows(juce::Graphics& g, juce::Rectangle<int> area, const std::vector<int>& pitches, int rowHeight,
                  const std::array<bool, 128>& sounding, juce::Colour soundingColour, int hoverPitch)
{
    if (area.isEmpty() || rowHeight <= 0) return;
    juce::Graphics::ScopedSaveState state(g); g.reduceClipRegion(area);
    g.setColour(colours::capLight); g.fillRect(area);
    g.setFont(font(metrics::small));
    for (size_t i = 0; i < pitches.size(); ++i)
    {
        const auto pitch = pitches[i];
        const juce::Rectangle<int> row(area.getX(), area.getY() + (int) i * rowHeight, area.getWidth(), rowHeight);
        if (!row.intersects(g.getClipBounds())) continue;
        const bool active = pitch >= 0 && pitch < 128 && sounding[(size_t) pitch];
        const bool black = isBlackKey(pitch);
        auto key = black ? row.withWidth(juce::roundToInt(area.getWidth() * 0.57f)) : row;
        const auto blackFill = isLightTheme() ? juce::Colour(0xff232a2c) : colours::background;
        const auto fill = active ? soundingColour : black ? blackFill : colours::capLight;
        g.setColour(fill); g.fillRect(key);
        g.setColour(active ? fill.darker(0.3f) : colours::capDark.withAlpha(0.55f));
        g.fillRect(row.getX(), row.getBottom() - 1, row.getWidth(), 1);
        if (pitch == hoverPitch) { g.setColour(colours::accent.withAlpha(0.4f)); g.fillRect(key); }
        const bool gap = i > 0 && pitches[i - 1] != pitch + 1;
        if (gap) { g.setColour(colours::capDark); g.fillRect(row.getX(), row.getY(), row.getWidth(), 2); }
        if (rowHeight >= 9 && (((pitch % 12) + 12) % 12 == 0 || gap || i == 0))
        {
            const auto back = black && !active ? colours::capLight : fill;
            g.setColour(foregroundFor(back).withAlpha(0.75f));
            g.drawText(pitchName(pitch), row.withTrimmedRight(5), juce::Justification::centredRight, false);
        }
    }
    g.setColour(colours::divider);
    g.drawVerticalLine(area.getRight() - 1, (float) area.getY(), (float) area.getBottom());
}

void paintScaleMark(juce::Graphics& g, juce::Rectangle<int> keybedRow)
{
    if (keybedRow.getHeight() < 3) return;
    g.setColour(colours::accent);
    g.fillRect(keybedRow.getRight() - 4, keybedRow.getY() + 1, 3, keybedRow.getHeight() - 2);
}

// White-key index inside its octave: C=0, D=1, E=2, F=3, G=4, A=5, B=6. Black keys are -1.
int whiteKeyIndex(int pitch)
{
    switch (((pitch % 12) + 12) % 12)
    {
        case 0: return 0;
        case 2: return 1;
        case 4: return 2;
        case 5: return 3;
        case 7: return 4;
        case 9: return 5;
        case 11: return 6;
        default: return -1;
    }
}

std::optional<juce::Rectangle<float>> keybedKeyBounds(juce::Rectangle<int> area, int pitch,
    int lowestPitch, int highestPitch, int rowHeight)
{
    if (area.isEmpty() || rowHeight <= 0 || highestPitch < lowestPitch || pitch < lowestPitch || pitch > highestPitch)
        return {};
    const auto left = (float) area.getX(), width = (float) area.getWidth();
    const auto rowTop = (float) area.getY() + (float) (highestPitch - pitch) * (float) rowHeight;
    const auto white = whiteKeyIndex(pitch);
    if (white < 0)
    {
        // Black keys keep real keyboard proportions: narrower than the deck, and a little taller than
        // their own semitone row so they overlap the white keys on either side.
        const auto keyHeight = (float) rowHeight * 1.25f;
        return juce::Rectangle<float>(left, rowTop + (float) rowHeight * 0.5f - keyHeight * 0.5f,
                                      width * 0.57f, keyHeight);
    }
    // White keys form one continuous deck: seven equal keys per octave, anchored so the C key ends on
    // the bottom edge of the C row. A piano's white keys cannot follow the semitones one by one;
    // the grid rows carry the pitch class so alignment stays readable.
    const auto octaveBottom = (float) area.getY()
        + (float) (highestPitch - (pitch - ((pitch % 12) + 12) % 12) + 1) * (float) rowHeight;
    const auto keyHeight = 12.0 * (double) rowHeight / 7.0;
    const auto top = octaveBottom - (float) std::lround((double) (white + 1) * keyHeight);
    const auto bottom = octaveBottom - (float) std::lround((double) white * keyHeight);
    return juce::Rectangle<float>(left, top, width, bottom - top);
}

void paintKeybed (juce::Graphics& g, juce::Rectangle<int> area, int lowestPitch, int highestPitch, int rowHeight)
{
    paintKeybed (g, area, lowestPitch, highestPitch, rowHeight, {}, colours::accent);
}

void paintKeybed (juce::Graphics& g, juce::Rectangle<int> area, int lowestPitch, int highestPitch, int rowHeight,
                  const std::array<bool, 128>& sounding, juce::Colour soundingColour, int hoverPitch, bool compactLabels)
{
    if (area.isEmpty() || rowHeight <= 0 || highestPitch < lowestPitch) return;
    juce::Graphics::ScopedSaveState state (g); g.reduceClipRegion (area);
    // A piano keyboard, not one key per row: white keys form a continuous deck of seven equal keys per
    // octave and black keys are narrower, shorter and laid over it. `keybedKeyBounds` owns the geometry,
    // so the keys stay a piano while the editor's rows keep the semitone grid.
    const auto isSounding = [&sounding] (int pitch)
    {
        return pitch >= 0 && pitch < 128 && sounding[(size_t) pitch];
    };
    // The pointer cue is a second, weaker reading than a sounding key, and it is a fill alone: the
    // composer reads the pitch from the lit key body, so no outline is stacked on it.
    const auto paintHover = [&g, hoverPitch] (int pitch, juce::Rectangle<float> key)
    {
        if (pitch != hoverPitch) return;
        if (key.getWidth() < 2.0f || key.getHeight() < 2.0f) return;
        g.setColour (colours::accent.withAlpha (0.4f)); g.fillRect (key);
    };
    // Keys are solid fills, so they snap to whole pixels: a fractional key edge would blur into a seam.
    const auto snapped = [] (juce::Rectangle<float> r)
    {
        const auto x = std::round (r.getX()), y = std::round (r.getY());
        return juce::Rectangle<float> (x, y, std::round (r.getRight()) - x, std::round (r.getBottom()) - y);
    };
    g.setColour (colours::capLight); g.fillRect (area);
    for (int pitch = lowestPitch; pitch <= highestPitch; ++pitch)
    {
        if (isBlackKey (pitch)) continue;
        const auto bounds = keybedKeyBounds (area, pitch, lowestPitch, highestPitch, rowHeight);
        if (!bounds) continue;
        const auto key = snapped (*bounds);
        const auto active = isSounding (pitch);
        const auto fill = active ? soundingColour : colours::capLight;
        if (active) { g.setColour (fill); g.fillRect (key); }
        // Each white key owns its lower edge, so the deck reads as separate keys at any row height.
        g.setColour (active ? fill.darker (0.3f) : colours::capDark.withAlpha (0.55f));
        g.fillRect (key.getX(), key.getBottom() - 1.0f, key.getWidth(), 1.0f);
        paintHover (pitch, key);
    }
    {
        // UI09: the black keys sit above the deck with one faint shadow toward the key tips. A single
        // path keeps one cached blur for the whole keybed until the zoom changes.
        static melatonin::DropShadow blackKeyShadow { juce::Colours::black.withAlpha (0.35f), 3, { 1, 1 } };
        juce::Path blackKeys;
        for (int pitch = lowestPitch; pitch <= highestPitch; ++pitch)
            if (isBlackKey (pitch))
                if (const auto bounds = keybedKeyBounds (area, pitch, lowestPitch, highestPitch, rowHeight))
                    blackKeys.addRectangle (snapped (*bounds));
        if (! blackKeys.isEmpty()) blackKeyShadow.render (g, blackKeys);
    }
    const auto blackKeyFill = isLightTheme() ? juce::Colour(0xff232a2c) : colours::background;
    for (int pitch = lowestPitch; pitch <= highestPitch; ++pitch)
    {
        if (! isBlackKey (pitch)) continue;
        const auto bounds = keybedKeyBounds (area, pitch, lowestPitch, highestPitch, rowHeight);
        if (!bounds) continue;
        const auto key = snapped (*bounds);
        const auto active = isSounding (pitch);
        const auto fill = active ? soundingColour : blackKeyFill;
        g.setColour (fill); g.fillRect (key);
        // The black key's own edge is the only separation it gets: no white key reaches behind it.
        g.setColour (active ? fill.darker (0.3f) : colours::capDark.withAlpha (0.45f));
        g.fillRect (key.getRight() - 1.0f, key.getY(), 1.0f, key.getHeight());
        g.fillRect (key.getX(), key.getBottom() - 1.0f, key.getWidth(), 1.0f);
        paintHover (pitch, key);
    }
    // One name per octave: a label on every semitone row is noise, not information.
    g.setFont (font (metrics::small));
    for (int pitch = lowestPitch; pitch <= highestPitch; ++pitch)
    {
        if ((((pitch % 12) + 12) % 12) != 0 || isBlackKey (pitch)) continue;
        const auto key = keybedKeyBounds (area, pitch, lowestPitch, highestPitch, rowHeight);
        if (!key || key->getHeight() < 9.0f) continue;
        const auto fill = isSounding (pitch) ? soundingColour : colours::capLight;
        g.setColour (foregroundFor (fill).withAlpha (0.75f));
        if (compactLabels)
            g.drawText (pitchName (pitch), snapped (*key).withTrimmedRight (2.0f).withTrimmedBottom (1.0f),
                        juce::Justification::bottomRight, false);
        else
            g.drawText (pitchName (pitch), snapped (*key).withTrimmedRight (5.0f), juce::Justification::centredRight, false);
    }
    g.setColour (colours::divider);
    g.drawVerticalLine (area.getRight() - 1, (float) area.getY(), (float) area.getBottom());
}

GridLevels rollGridLevels(double pixelsPerBeat, double beatsPerBar, double requestedSubdivisionBeats)
{
    GridLevels levels;
    if (!std::isfinite(pixelsPerBeat) || pixelsPerBeat <= 0 || !std::isfinite(beatsPerBar) || beatsPerBar <= 0)
        return levels; // Bar lines stay as the only, quiet rhythm cue.
    levels.bars = true;
    levels.beats = pixelsPerBeat >= roll::minimumGridPixels;
    if (std::isfinite(requestedSubdivisionBeats) && requestedSubdivisionBeats > 0)
    {
        const auto spacing = requestedSubdivisionBeats * pixelsPerBeat;
        levels.subdivision = levels.beats && spacing >= roll::minimumGridPixels && requestedSubdivisionBeats < 1.0;
        levels.subdivisionBeats = levels.subdivision ? requestedSubdivisionBeats : 0;
    }
    return levels;
}

void paintRollGrid(juce::Graphics& g, juce::Rectangle<int> area, double viewStartBeat,
                   double viewLengthBeats, double beatsPerBar, double requestedSubdivisionBeats)
{
    if (area.isEmpty() || !validView(viewStartBeat, viewLengthBeats) || !std::isfinite(beatsPerBar)
        || beatsPerBar <= 0) return;
    const auto pixelsPerBeat = (double) area.getWidth() / viewLengthBeats;
    const auto levels = rollGridLevels(pixelsPerBeat, beatsPerBar, requestedSubdivisionBeats);
    const auto firstBar = std::floor(viewStartBeat / beatsPerBar);
    const auto lastBar = std::ceil((viewStartBeat + viewLengthBeats) / beatsPerBar);
    if (lastBar - firstBar > 10000.0) return; // Refuse pathological ranges instead of painting millions of lines.
    juce::Graphics::ScopedSaveState state(g); g.reduceClipRegion(area);
    const auto line = [&](double beat, juce::Colour colour)
    {
        const auto x = juce::roundToInt(beatToX(area, beat, viewStartBeat, viewLengthBeats));
        if (x < area.getX() || x >= area.getRight()) return;
        g.setColour(colour); g.fillRect(juce::Rectangle<int>(x, area.getY(), 1, area.getHeight()));
    };
    for (auto bar = firstBar; bar <= lastBar; ++bar)
    {
        const auto barStart = bar * beatsPerBar;
        if (levels.subdivision)
            for (int step = 1;; ++step)
            {
                const auto offset = step * levels.subdivisionBeats;
                if (offset >= beatsPerBar - 1e-9) break;
                if (std::abs(offset - std::round(offset)) < 1e-9) continue; // Whole beats are drawn separately.
                line(barStart + offset, colours::grid);
            }
        if (levels.beats)
            for (int beat = 1; beat < (int) std::ceil(beatsPerBar - 1e-9); ++beat)
                line(barStart + beat, colours::grid);
        line(barStart, colours::barLine);
    }
}

void paintRollRuler(juce::Graphics& g, juce::Rectangle<int> area, double viewStartBeat,
                    double viewLengthBeats, double beatsPerBar)
{
    if (area.isEmpty() || !validView(viewStartBeat, viewLengthBeats) || !std::isfinite(beatsPerBar) || beatsPerBar <= 0)
        return;
    juce::Graphics::ScopedSaveState state(g); g.reduceClipRegion(area);
    g.setColour(colours::panel); g.fillRect(area);
    g.setColour(colours::divider);
    g.drawHorizontalLine(area.getBottom() - 1, (float) area.getX(), (float) area.getRight());
    const auto pixelsPerBeat = (double) area.getWidth() / viewLengthBeats;
    const auto levels = rollGridLevels(pixelsPerBeat, beatsPerBar, 0);
    const auto pixelsPerBar = pixelsPerBeat * beatsPerBar;
    const auto firstBar = (int) std::floor(viewStartBeat / beatsPerBar);
    const auto lastBar = (int) std::ceil((viewStartBeat + viewLengthBeats) / beatsPerBar);
    if ((double) lastBar - (double) firstBar > 10000.0) return;
    g.setFont(font(metrics::small));
    for (int bar = firstBar; bar <= lastBar; ++bar)
    {
        const auto x = beatToX(area, bar * beatsPerBar, viewStartBeat, viewLengthBeats);
        if (x < (float) area.getX() || x >= (float) area.getRight()) continue;
        g.setColour(colours::barLine);
        g.drawVerticalLine(juce::roundToInt(x), (float) area.getY() + (float) area.getHeight() * 0.6f, (float) area.getBottom());
        if (levels.beats)
            for (int beat = 1; beat < (int) std::ceil(beatsPerBar - 1e-9); ++beat)
            {
                const auto tickX = juce::roundToInt(beatToX(area, bar * beatsPerBar + beat, viewStartBeat, viewLengthBeats));
                if (tickX <= area.getX() || tickX >= area.getRight()) continue;
                g.setColour(colours::grid);
                g.drawVerticalLine(tickX, (float) area.getBottom() - 4.0f, (float) area.getBottom());
            }
        if (pixelsPerBar >= 24)
        {
            g.setColour(colours::secondary);
            g.drawText(juce::String(bar + 1), juce::Rectangle<float>(x + 4.0f, (float) area.getY(), 44.0f,
                       (float) area.getHeight() * 0.6f), juce::Justification::centredLeft, false);
        }
    }
}

void paintPlayhead(juce::Graphics& g, juce::Rectangle<int> area, double beat, double viewStartBeat,
                   double viewLengthBeats)
{
    if (area.isEmpty() || !validView(viewStartBeat, viewLengthBeats) || !std::isfinite(beat)) return;
    const auto x = juce::roundToInt(beatToX(area, beat, viewStartBeat, viewLengthBeats));
    if (x < area.getX() || x >= area.getRight()) return;
    g.setColour(colours::accent);
    g.fillRect(juce::Rectangle<int>(x, area.getY(), roll::playheadWidth, area.getHeight()));
}

void paintVelocityLane(juce::Graphics& g, juce::Rectangle<int> area, std::span<const VelocityBar> bars,
                       juce::Colour trackColour, double viewStartBeat, double viewLengthBeats)
{
    if (area.isEmpty()) return;
    juce::Graphics::ScopedSaveState state(g); g.reduceClipRegion(area);
    fillLaneSurface(g, area);
    if (!validView(viewStartBeat, viewLengthBeats)) return;
    const auto usable = (float) juce::jmax(1, area.getHeight() - 3);
    for (const auto& bar : bars)
    {
        if (!std::isfinite(bar.beat) || !std::isfinite(bar.velocity)) continue;
        const auto x = beatToX(area, bar.beat, viewStartBeat, viewLengthBeats);
        if (x < (float) area.getX() - 2 || x > (float) area.getRight() + 2) continue;
        const auto height = juce::jmax(1.0f, juce::jlimit(0.0f, 1.0f, bar.velocity) * usable);
        g.setColour(bar.selected ? trackColour : trackColour.withMultipliedAlpha(0.45f));
        g.fillRect(juce::Rectangle<int>(juce::roundToInt(x) - roll::velocityBarWidth / 2,
                                        juce::roundToInt((float) area.getBottom() - 1 - height),
                                        roll::velocityBarWidth, juce::jmax(1, juce::roundToInt(height))));
    }
}

juce::String controllerName(int ccNumber)
{
    switch (ccNumber)
    {
        case 0: return "Bank Select";
        case 1: return "Modulation";
        case 2: return "Breath";
        case 4: return "Foot";
        case 5: return "Portamento Time";
        case 7: return "Volume";
        case 10: return "Pan";
        case 11: return "Expression";
        case 64: return "Sustain";
        case 65: return "Portamento";
        case 66: return "Sostenuto";
        case 67: return "Soft Pedal";
        case 68: return "Legato";
        case 69: return "Hold 2";
        case 71: return "Resonance";
        case 74: return "Brightness";
        case 84: return "Portamento Control";
        case 91: return "Reverb";
        case 93: return "Chorus";
        default:
            return ccNumber >= 0 && ccNumber <= 127 ? "CC " + juce::String(ccNumber) : juce::String("CC ?");
    }
}

bool isSwitchController(int ccNumber) { return ccNumber >= 64 && ccNumber <= 69; }

juce::Point<float> controllerLanePosition(juce::Rectangle<int> area, double beat, float value,
                                          double viewStartBeat, double viewLengthBeats)
{
    if (!validView(viewStartBeat, viewLengthBeats)) return {};
    return { beatToX(area, beat, viewStartBeat, viewLengthBeats), levelToY(area, value) };
}

void paintControllerLane(juce::Graphics& g, juce::Rectangle<int> area, std::span<const ControllerPoint> points,
                         const ControllerLaneStyle& style, double viewStartBeat, double viewLengthBeats,
                         std::span<const ControllerBendHandle> handles)
{
    if (area.isEmpty()) return;
    juce::Graphics::ScopedSaveState state(g); g.reduceClipRegion(area);
    // Review 2026-11-05: controller lanes are automation, recessed like the automation lanes.
    g.setColour(colours::automationLane); g.fillRect(area);
    if (!validView(viewStartBeat, viewLengthBeats)) return;
    struct Placed { juce::Point<float> at; bool selected; double controlBeat; float controlValue; };
    std::vector<Placed> placed;
    placed.reserve(points.size());
    for (const auto& point : points)
    {
        if (!std::isfinite(point.beat) || !std::isfinite(point.value)) continue;
        placed.push_back({ { beatToX(area, point.beat, viewStartBeat, viewLengthBeats), levelToY(area, point.value) },
                           point.selected, point.controlBeat, point.controlValue });
    }
    // Segments reaching into the view from either side are drawn too; the clip trims them.
    const auto left = (float) area.getX() - 1, right = (float) area.getRight() + 1;
    size_t first = 0, last = placed.size();
    while (first + 1 < placed.size() && placed[first + 1].at.x < left) ++first;
    while (last > first + 1 && placed[last - 2].at.x > right) --last;
    const bool anyVisible = std::any_of(placed.begin(), placed.end(), [&](const Placed& p) { return p.at.x >= left && p.at.x <= right; });
    const bool crossing = first + 1 < last && placed[first].at.x < left && placed[last - 1].at.x > right;
    // A controller holds its last value: points all left of the view still draw their level.
    const bool holding = !placed.empty() && placed.back().at.x < left;
    if (placed.empty() || (!anyVisible && !crossing && !holding))
    {
        g.setColour(colours::disabled); g.setFont(font(metrics::small));
        g.drawText("No data", area.withTrimmedLeft(8), juce::Justification::centredLeft, false);
        return;
    }
    if (style.shape == ControllerShape::steps)
    {
        for (size_t i = first; i < last; ++i)
        {
            const auto x1 = juce::jmax(left, placed[i].at.x);
            const auto x2 = juce::jmin(right, i + 1 < placed.size() ? placed[i + 1].at.x : right);
            const auto y = placed[i].at.y;
            if (x2 <= x1) continue;
            g.setColour(style.colour.withMultipliedAlpha(0.30f));
            g.fillRect(juce::Rectangle<float>(x1, y, x2 - x1, (float) area.getBottom() - 1 - y));
            g.setColour(style.colour);
            g.fillRect(juce::Rectangle<float>(x1, y, x2 - x1, 1.5f));
        }
        return;
    }
    juce::Path curve;
    curve.startNewSubPath(placed[first].at);
    for (size_t i = first + 1; i < last; ++i)
    {
        const auto& from = placed[i - 1];
        if (std::isfinite(from.controlBeat) && std::isfinite(from.controlValue))
            curve.quadraticTo(controllerLanePosition(area, from.controlBeat, from.controlValue, viewStartBeat, viewLengthBeats), placed[i].at);
        else
            curve.lineTo(placed[i].at);
    }
    // The last value holds to the right edge, so even a single point reads as a level line.
    if (placed[last - 1].at.x < right) curve.lineTo(right, placed[last - 1].at.y);
    juce::Path filled(curve);
    filled.lineTo(juce::jmax(right, placed[last - 1].at.x), (float) area.getBottom() - 1);
    filled.lineTo(placed[first].at.x, (float) area.getBottom() - 1);
    filled.closeSubPath();
    g.setColour(style.colour.withMultipliedAlpha(0.22f)); g.fillPath(filled);
    g.setColour(style.colour);
    g.strokePath(curve, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    // Bend handles: a hollow ring, the selection fill when its segment is selected (automation's look).
    for (const auto& handle : handles)
    {
        if (!std::isfinite(handle.beat) || !std::isfinite(handle.value)) continue;
        const auto centre = controllerLanePosition(area, handle.beat, handle.value, viewStartBeat, viewLengthBeats);
        if (centre.x < left - 8 || centre.x > right + 8) continue;
        const auto ring = juce::Rectangle<float>(4.0f, 4.0f).withCentre(centre); // Smaller than a point: the point leads.
        g.setColour(handle.selected ? colours::oxblood : colours::canvas); g.fillEllipse(ring);
        g.setColour(handle.selected ? colours::text : colours::secondary); g.drawEllipse(ring, 1.2f);
    }
    auto previousX = -1000.0f;
    for (size_t i = first; i < last; ++i)
    {
        const auto& p = placed[i];
        if (p.at.x < left || p.at.x > right) continue;
        if (p.at.x - previousX < 6.0f) continue; // Dense data is read as a curve, not as dots.
        previousX = p.at.x;
        const auto r = p.selected ? 4.0f : 3.5f;
        g.setColour(p.selected ? colours::accent : style.colour);
        g.fillEllipse(p.at.x - r, p.at.y - r, r * 2, r * 2);
    }
}

LaneHeaderRects layoutLaneHeader(juce::Rectangle<int> area, bool removable)
{
    LaneHeaderRects r;
    if (area.isEmpty()) return r;
    r.compact = area.getWidth() < 72;
    const auto side = juce::jmin(roll::laneHeaderButton, juce::jmax(0, area.getHeight() - 2));
    const bool expanded = area.getHeight() >= 34;
    r.collapse = juce::Rectangle<int>(area.getX() + 4, area.getY() + 4, side, side).getIntersection(area);
    if (removable)
    {
        const auto removeY = expanded ? area.getCentreY() - side / 2 : area.getY() + 4;
        r.remove = juce::Rectangle<int>(area.getRight() - 4 - side, removeY, side, side).getIntersection(area);
    }
    const auto nameLeft = r.collapse.getRight() + 4;
    const auto rightReserve = expanded ? 28 : (removable ? side + 6 : 4);
    const auto nameRight = area.getRight() - rightReserve;
    r.name = juce::Rectangle<int>(nameLeft, area.getY() + 4, juce::jmax(0, nameRight - nameLeft), side)
                  .getIntersection(area);
    return r;
}

void paintLaneHeader(juce::Graphics& g, juce::Rectangle<int> area, const juce::String& name,
                     const juce::String& topValue, const juce::String& bottomValue, bool collapsed,
                     bool focused, bool removable, juce::Colour laneColour)
{
    if (area.isEmpty()) return;
    juce::Graphics::ScopedSaveState state(g); g.reduceClipRegion(area);
    g.setColour(focused ? colours::panel : colours::automationHeader); g.fillRect(area);
    g.setColour(laneColour); g.fillRect(area.getX(), area.getY(), 2, area.getHeight());
    g.setColour(colours::divider);
    g.fillRect(area.getRight() - 1, area.getY(), 1, area.getHeight());
    const auto header = layoutLaneHeader(area, removable);
    drawDisclosure(g, juce::Rectangle<float>(16.0f, 16.0f).withCentre(header.collapse.toFloat().getCentre()), !collapsed, colours::secondary);
    if (! header.remove.isEmpty())
        drawIcon(g, Icon::close, header.remove.toFloat().reduced(2.0f), colours::secondary);
    if (area.getHeight() >= 22 && !header.name.isEmpty())
    {
        g.setColour(colours::text); g.setFont(font(metrics::small).boldened());
        g.drawFittedText(name, header.name, juce::Justification::centredLeft, 1);
    }
    if (area.getHeight() >= 34)
    {
        g.setColour(colours::secondary); g.setFont(font(metrics::small));
        const auto values = area.withTrimmedLeft(6).withTrimmedRight(4);
        // Align scale labels directly with levelToY(1.0) and levelToY(0.0) (6 px inset from top/bottom).
        g.drawText(topValue, values.withY(area.getY()).withHeight(12),
                   juce::Justification::centredRight, false);
        g.drawText(bottomValue, values.withY(area.getBottom() - 12).withHeight(12),
                   juce::Justification::centredRight, false);
    }
}

LaneStackLayout layoutLaneStack(juce::Rectangle<int> area, std::span<const int> controllerHeights,
                                int velocityHeight)
{
    LaneStackLayout layout;
    if (area.isEmpty()) return layout;
    const auto laneHeight = [](int h)
    { return juce::jlimit(roll::laneMinimumHeight, roll::laneMaximumHeight, h); };
    // Velocity opens the stack; controller lanes follow it downwards in the order they were added.
    auto height = juce::jlimit(0, area.getHeight(), velocityHeight);
    if (height < roll::laneMinimumHeight) height = juce::jmin(area.getHeight(), roll::laneMinimumHeight);
    layout.velocity = area.withHeight(height);
    auto cursor = layout.velocity.getBottom();
    // The gutter below velocity is the resize handle of the first controller lane.
    layout.velocityGutter = juce::Rectangle<int>(area.getX(), cursor, area.getWidth(), roll::laneGutterHeight);
    cursor += roll::laneGutterHeight;
    for (const auto requested : controllerHeights)
    {
        const auto lane = juce::Rectangle<int>(area.getX(), cursor, area.getWidth(), laneHeight(requested));
        layout.controllers.push_back(lane);
        layout.gutters.push_back(juce::Rectangle<int>(area.getX(), lane.getY() - roll::laneGutterHeight,
                                                      area.getWidth(), roll::laneGutterHeight));
        if (lane.getBottom() > area.getBottom()) layout.overflow = true;
        cursor = lane.getBottom() + roll::laneGutterHeight;
    }
    return layout;
}
}
