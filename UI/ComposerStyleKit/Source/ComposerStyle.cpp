#include "ComposerStyle.h"
#include <melatonin_blur/melatonin_blur.h>
#include <cmath>

namespace composer::style
{
namespace
{
// UI09: black on the near-black surfaces stays subtle. Each DropShadow caches its blur for one shape
// and only re-composites when that shape is translated, so every distinct shape keeps its own cache.
melatonin::DropShadow liftedShadow() { return { juce::Colours::black.withAlpha(0.5f), 10, { 0, 4 } }; }
}
void paintLiftShadow(juce::Graphics& g, const juce::Path& lifted)
{
    static auto shadow = liftedShadow();
    if (!lifted.isEmpty()) shadow.render(g, lifted);
}
void paintOverlapEdgeShadow(juce::Graphics& g, juce::Rectangle<float> lowerPartBounds, float edgeX, bool castLeft)
{
    constexpr float maxWidth = 10.0f;
    const float available = castLeft ? (edgeX - lowerPartBounds.getX()) : (lowerPartBounds.getRight() - edgeX);
    const float width = std::min(maxWidth, available);
    if (width <= 0.5f || lowerPartBounds.isEmpty()) return;
    const bool light = isLightTheme();
    const float peak = light ? 0.24f : 0.42f;
    const float edgeAlpha = light ? 0.30f : 0.55f;
    juce::Path clip;
    clip.addRoundedRectangle(lowerPartBounds, metrics::controlRadius);
    const juce::Graphics::ScopedSaveState saved(g);
    g.reduceClipRegion(clip);
    const float x0 = castLeft ? edgeX - width : edgeX;
    juce::ColourGradient gradient(juce::Colours::black.withAlpha(peak), edgeX, lowerPartBounds.getY(),
                                  juce::Colours::black.withAlpha(0.0f), castLeft ? edgeX - width : edgeX + width,
                                  lowerPartBounds.getY(), false);
    gradient.addColour(0.45, juce::Colours::black.withAlpha(peak * 0.42f));
    g.setGradientFill(gradient);
    g.fillRect(x0, lowerPartBounds.getY(), width, lowerPartBounds.getHeight());
    g.setColour(juce::Colours::black.withAlpha(edgeAlpha));
    g.fillRect(castLeft ? edgeX - 1.0f : edgeX, lowerPartBounds.getY(), 1.0f, lowerPartBounds.getHeight());
}
juce::Font font(float h) { return juce::Font(juce::FontOptions(h)); }

juce::Colour foregroundFor(juce::Colour c)
{
    const auto linear = [](float s) { return s <= 0.04045f ? s / 12.92 : std::pow((s + 0.055) / 1.055, 2.4); };
    const auto y = 0.2126 * linear(c.getFloatRed()) + 0.7152 * linear(c.getFloatGreen()) + 0.0722 * linear(c.getFloatBlue());
    return (y + 0.05) / 0.05 >= 1.05 / (y + 0.05) ? juce::Colours::black : juce::Colours::white;
}

void drawIcon(juce::Graphics& g, Icon icon, juce::Rectangle<float> r, juce::Colour colour)
{
    if (r.isEmpty()) return;
    juce::Path p, solid;
    bool filled = false;
    switch (icon)
    {
        case Icon::select:
            p.startNewSubPath(3, 1); p.lineTo(15, 11); p.lineTo(9, 11); p.lineTo(12, 18);
            p.lineTo(9, 19); p.lineTo(6, 12); p.lineTo(3, 16); p.closeSubPath(); filled = true; break;
        case Icon::draw:
            p.startNewSubPath(3, 17); p.lineTo(5, 11); p.lineTo(14, 2); p.lineTo(18, 6);
            p.lineTo(9, 15); p.closeSubPath(); p.startNewSubPath(12, 4); p.lineTo(16, 8); break;
        case Icon::erase:
            p.startNewSubPath(2, 12); p.lineTo(11, 2); p.lineTo(19, 9); p.lineTo(11, 18);
            p.lineTo(8, 18); p.closeSubPath(); p.startNewSubPath(6, 8); p.lineTo(14, 15); break;
        case Icon::scissors:
            // Two crossing blades ending in two finger rings, pivot at the centre.
            p.startNewSubPath(5.6f, 13.2f); p.lineTo(15.5f, 2.2f);
            p.startNewSubPath(14.4f, 13.2f); p.lineTo(4.5f, 2.2f);
            p.addEllipse(2.6f, 12.4f, 5.0f, 5.0f); p.addEllipse(12.4f, 12.4f, 5.0f, 5.0f); break;
        case Icon::glue:
        {
            // D79: a glue tube tilted 45 degrees, its nozzle down-left, one drop at the tip.
            p.addRoundedRectangle(6.8f, 0.7f, 6.4f, 10.0f, 1.4f);
            p.startNewSubPath(7.5f, 10.7f); p.lineTo(9.1f, 13.7f); p.lineTo(10.9f, 13.7f); p.lineTo(12.5f, 10.7f);
            p.startNewSubPath(10, 13.7f); p.lineTo(10, 17.0f);
            p.startNewSubPath(6.8f, 3.7f); p.lineTo(13.2f, 3.7f);
            p.applyTransform(juce::AffineTransform::rotation(juce::MathConstants<float>::pi / 4, 10, 10));
            solid.addEllipse(2.3f, 15.6f, 2.6f, 2.6f);
            break;
        }
        case Icon::shape:
            // D61.3: one and a half sine periods, the board's Shape glyph.
            p.startNewSubPath(1.9f, 10); p.cubicTo(3.75f, 3.1f, 6.25f, 3.1f, 7.5f, 10);
            p.cubicTo(8.75f, 16.9f, 11.25f, 16.9f, 12.5f, 10); p.cubicTo(13.75f, 3.1f, 16.25f, 3.1f, 18.1f, 10); break;
        case Icon::paint:
            p.startNewSubPath(7, 12); p.lineTo(15, 2); p.quadraticTo(20, -1, 17, 5);
            p.lineTo(11, 14); p.closeSubPath(); p.startNewSubPath(8, 12);
            p.cubicTo(2, 11, 7, 17, 2, 19); p.cubicTo(10, 20, 13, 16, 8, 12); filled = true; break;
        case Icon::folder:
            p.startNewSubPath(2, 6); p.lineTo(2, 3); p.lineTo(8, 3); p.lineTo(10, 6);
            p.lineTo(18, 6); p.lineTo(18, 17); p.lineTo(2, 17); p.closeSubPath();
            p.startNewSubPath(2, 8); p.lineTo(18, 8); break;
        case Icon::chevronRight: p.startNewSubPath(7, 3); p.lineTo(14, 10); p.lineTo(7, 17); break;
        case Icon::chevronDown: p.startNewSubPath(3, 7); p.lineTo(10, 14); p.lineTo(17, 7); break;
        case Icon::plus: p.startNewSubPath(10, 2); p.lineTo(10, 18);
            p.startNewSubPath(2, 10); p.lineTo(18, 10); break;
        case Icon::close: p.startNewSubPath(5, 5); p.lineTo(15, 15);
            p.startNewSubPath(15, 5); p.lineTo(5, 15); break;
        case Icon::play: p.addTriangle(4, 2, 18, 10, 4, 18); filled = true; break;
        case Icon::stop: p.addRectangle(3, 3, 14, 14); filled = true; break;
        case Icon::record: p.addEllipse(3, 3, 14, 14); filled = true; break;
        case Icon::rewind:
            p.addRectangle(2, 3, 2, 14);
            p.startNewSubPath(18, 3); p.lineTo(18, 17); p.lineTo(6, 10); p.closeSubPath();
            filled = true; break;
        case Icon::loop:
            // An open cycle plus one solid arrow head: the two parts cannot be confused with
            // the record dot or the stop square at 16 pixels.
            p.addCentredArc(10, 10, 6, 6, 0, 0.55f, juce::MathConstants<float>::twoPi - 0.05f, true);
            solid.startNewSubPath(14.2f, 1.6f); solid.lineTo(19.2f, 6.2f); solid.lineTo(13.2f, 7.0f);
            solid.closeSubPath(); break;
        case Icon::settings:
            p.addStar({ 10, 10 }, 8, 7.2f, 5.4f, 0.0f);
            p.addEllipse(7.6f, 7.6f, 4.8f, 4.8f); break;
        case Icon::metronome:
            // A tapered metronome case with its pendulum and weight: the one transport glyph that
            // shows a moving part, so it cannot be mistaken for the loop cycle beside it.
            p.startNewSubPath(7.6f, 2.6f); p.lineTo(12.4f, 2.6f); p.lineTo(15.4f, 17.8f);
            p.lineTo(4.6f, 17.8f); p.closeSubPath();
            p.startNewSubPath(10, 16.6f); p.lineTo(11.9f, 7.4f);
            solid.addCentredArc(11.0f, 12.0f, 1.6f, 1.6f, 0.0f, 0.0f,
                                juce::MathConstants<float>::twoPi, true);
            solid.closeSubPath(); break;
        case Icon::capture:
            // D65 Capture MIDI: a back chevron and a record dot; neither the full Record dot nor the Loop cycle.
            p.startNewSubPath(7.5f, 4); p.lineTo(2.5f, 10); p.lineTo(7.5f, 16);
            solid.addEllipse(8.5f, 5, 10, 10); break;
        // D81: a snowflake, three crossing arms with a tick at the top and the bottom: a frozen track.
        case Icon::freeze:
            p.startNewSubPath(10, 2); p.lineTo(10, 18);
            p.startNewSubPath(3.1f, 6); p.lineTo(16.9f, 14); p.startNewSubPath(16.9f, 6); p.lineTo(3.1f, 14);
            p.startNewSubPath(7.8f, 3.4f); p.lineTo(10, 5.4f); p.lineTo(12.2f, 3.4f);
            p.startNewSubPath(7.8f, 16.6f); p.lineTo(10, 14.6f); p.lineTo(12.2f, 16.6f); break;
        // D112 (updated 2026-12-28): classic single vertical I-beam with top and bottom serifs (Range tool).
        case Icon::range:
            p.startNewSubPath(10, 2.5f); p.lineTo(10, 17.5f);
            p.startNewSubPath(6.5f, 2.5f); p.lineTo(13.5f, 2.5f);
            p.startNewSubPath(6.5f, 17.5f); p.lineTo(13.5f, 17.5f); break;
        case Icon::warning:
            // D88: a triangle with its mark: a quarantined plugin.
            p.addTriangle(10, 2.5f, 18.5f, 17.5f, 1.5f, 17.5f);
            p.startNewSubPath(10, 8); p.lineTo(10, 12.5f); p.startNewSubPath(10, 14.9f); p.lineTo(10, 15.1f); break;
        case Icon::search:
            // A magnifying glass: command search.
            p.addEllipse(3, 3, 10, 10); p.startNewSubPath(11.6f, 11.6f); p.lineTo(17, 17); break;
        case Icon::conductor:
            // D41: a baton held at its grip, with the arc of its beat; no case, so not the metronome.
            p.startNewSubPath(6.2f, 13.8f); p.lineTo(16.8f, 3.2f);
            p.addCentredArc(10, 10, 8, 8, 0, juce::MathConstants<float>::pi * 0.62f,
                            juce::MathConstants<float>::pi * 0.98f, true);
            solid.addEllipse(2.6f, 13.4f, 4.8f, 4.8f); break;
        case Icon::punch:
            // A take dot between an in and an out bracket: the record dot alone is the record glyph.
            p.startNewSubPath(7, 3); p.lineTo(3, 3); p.lineTo(3, 17); p.lineTo(7, 17);
            p.startNewSubPath(13, 3); p.lineTo(17, 3); p.lineTo(17, 17); p.lineTo(13, 17);
            solid.addEllipse(7.5f, 7.5f, 5, 5); break;
        // A window with its left column: the channel strip toggle.
        case Icon::panelLeft:
            p.addRoundedRectangle(2.5f, 3.5f, 15, 13, 2); p.startNewSubPath(8, 3.5f); p.lineTo(8, 16.5f);
            solid.addRectangle(3.5f, 4.5f, 4, 11); break;
        case Icon::minus: p.startNewSubPath(2, 10); p.lineTo(18, 10); break;
        // D91: two arrow heads pushed out to a pair of walls, horizontal for width, vertical for height.
        case Icon::fitWidth:
            p.startNewSubPath(2, 3); p.lineTo(2, 17); p.startNewSubPath(18, 3); p.lineTo(18, 17);
            p.startNewSubPath(5, 10); p.lineTo(15, 10);
            solid.addTriangle(5, 10, 9, 6.5f, 9, 13.5f); solid.addTriangle(15, 10, 11, 6.5f, 11, 13.5f); break;
        case Icon::fitHeight:
            p.startNewSubPath(3, 2); p.lineTo(17, 2); p.startNewSubPath(3, 18); p.lineTo(17, 18);
            p.startNewSubPath(10, 5); p.lineTo(10, 15);
            solid.addTriangle(10, 5, 6.5f, 9, 13.5f, 9); solid.addTriangle(10, 15, 6.5f, 11, 13.5f, 11); break;
        // A flag on its pole: the marker lanes.
        // D06: three stacked note heads on a stem: the chord lane.
        case Icon::hidden:
            // D101: an eye crossed out: a track hidden by a view preset, shown because it matches a search.
            p.startNewSubPath(2, 10); p.quadraticTo(10, 2.5f, 18, 10); p.quadraticTo(10, 17.5f, 2, 10);
            p.addEllipse(7.5f, 7.5f, 5, 5); p.startNewSubPath(3.5f, 17); p.lineTo(16.5f, 3); break;
        case Icon::visibility:
            // D153: an open eye (counterpart to Icon::hidden): the Visibility drawer toggle and header glyph.
            p.startNewSubPath(2, 10); p.quadraticTo(10, 2.5f, 18, 10); p.quadraticTo(10, 17.5f, 2, 10);
            p.addEllipse(7.5f, 7.5f, 5, 5); break;
        // D102: the feel toggles. Triplet: a bracket over a 3. Dotted: a note head and stem with its dot.
        case Icon::triplet:
            p.startNewSubPath(3, 7); p.lineTo(3, 3); p.lineTo(17, 3); p.lineTo(17, 7);
            p.startNewSubPath(7.5f, 9); p.quadraticTo(10, 7, 12.5f, 9); p.quadraticTo(13, 12, 10, 12.5f);
            p.quadraticTo(13.5f, 13, 12.5f, 16.5f); p.quadraticTo(10, 18.5f, 7.5f, 16.5f); break;
        case Icon::dotted:
            solid.addEllipse(3, 13, 7, 5); solid.addEllipse(14, 14, 3, 3);
            p.startNewSubPath(9.5f, 15); p.lineTo(9.5f, 3); break;
        case Icon::trackMidi:
            p.addRoundedRectangle(2.1f, 3.6f, 15.8f, 12.8f, 1.4f);
            solid.addRectangle(6.3f, 3.6f, 2.2f, 7.1f); solid.addRectangle(11.5f, 3.6f, 2.2f, 7.1f); break;
        case Icon::trackOutput: // D150: an output leaving its instrument
            p.startNewSubPath(11, 3.5f); p.lineTo(4.5f, 3.5f); p.quadraticTo(3, 3.5f, 3, 5); p.lineTo(3, 15);
            p.quadraticTo(3, 16.5f, 4.5f, 16.5f); p.lineTo(11, 16.5f);
            p.startNewSubPath(8, 10); p.lineTo(17.5f, 10);
            p.startNewSubPath(14, 6.5f); p.lineTo(17.5f, 10); p.lineTo(14, 13.5f); break;
        case Icon::trackAudio:
            // Separate peaks survive at 1x, even in a compact header.
            for (const auto [x, h] : { std::pair{ 2, 6 }, { 6, 14 }, { 10, 20 }, { 14, 10 }, { 18, 6 } })
                solid.addRoundedRectangle(x - 1.2f, 10.0f - h * 0.5f, 2.4f, (float) h, 1.2f);
            break;
        case Icon::sequencer:
            solid.addRoundedRectangle(1, 2, 11, 4, 1); solid.addRoundedRectangle(14, 2, 5, 4, 1);
            solid.addRoundedRectangle(6, 8, 13, 4, 1); solid.addRoundedRectangle(1, 14, 9, 4, 1); break;
        case Icon::editor:
            p.startNewSubPath(4, 2); p.lineTo(4, 18);
            solid.addRectangle(1, 5, 3, 3); solid.addRectangle(1, 12, 3, 3);
            solid.addRoundedRectangle(7, 13, 6, 3, 1); solid.addRoundedRectangle(10, 8, 8, 3, 1);
            solid.addRoundedRectangle(14, 3, 5, 3, 1); break;
        case Icon::racks:
            for (float y : { 2.0f, 12.0f })
            {
                p.addRoundedRectangle(1.5f, y, 17, 6, 1.5f);
                solid.addEllipse(4, y + 2, 2, 2); solid.addRectangle(10, y + 2, 6, 2);
            }
            break;
        case Icon::mixer:
            for (const auto [x, y] : { std::pair{ 3, 7 }, { 10, 14 }, { 17, 5 } })
            {
                p.startNewSubPath((float) x, 2); p.lineTo((float) x, 18);
                solid.addRoundedRectangle(x - 2.6f, y - 2.0f, 5.2f, 4, 1);
            }
            break;
        case Icon::assistant:
            p.addRoundedRectangle(2, 2, 16, 13, 4);
            p.startNewSubPath(9, 15); p.lineTo(5, 18); p.lineTo(5, 15);
            for (float x : { 5.0f, 9.0f, 13.0f }) solid.addEllipse(x, 7.5f, 2, 2);
            break;
        case Icon::info:
            p.addEllipse(2.5f, 2.5f, 15.0f, 15.0f);
            solid.addEllipse(9.1f, 5.6f, 1.8f, 1.8f);
            p.startNewSubPath(10.0f, 9.2f); p.lineTo(10.0f, 14.5f);
            break;
        // D72: an arrow running back to a start bar: a reversed audio part's badge.
        case Icon::reverse:
            p.startNewSubPath(17.6f, 10); p.lineTo(4, 10);
            p.startNewSubPath(8, 5.2f); p.lineTo(3.2f, 10); p.lineTo(8, 14.8f);
            p.startNewSubPath(1.6f, 4.4f); p.lineTo(1.6f, 15.6f); break;
        // D106: a speaker crossed out after a muted part's name; two stacked parts, the "muted below" badge.
        case Icon::muted:
            p.startNewSubPath(2, 7.5f); p.lineTo(5.5f, 7.5f); p.lineTo(10, 3.5f); p.lineTo(10, 16.5f); p.lineTo(5.5f, 12.5f);
            p.lineTo(2, 12.5f); p.closeSubPath();
            p.startNewSubPath(13, 7.5f); p.lineTo(18, 12.5f); p.startNewSubPath(18, 7.5f); p.lineTo(13, 12.5f); break;
        // D77: a gain line dipping between two points, the Show Gain Lines toggle.
        case Icon::gainLine:
            p.startNewSubPath(1.5f, 7); p.lineTo(6, 7); p.lineTo(12, 14); p.lineTo(18.5f, 14);
            p.addEllipse(4.4f, 5.4f, 3.2f, 3.2f); p.addEllipse(10.4f, 12.4f, 3.2f, 3.2f); break;
        // D78: an arrow up beside an arrow down, the global transposition.
        case Icon::transpose:
            p.startNewSubPath(6, 16); p.lineTo(6, 4); p.startNewSubPath(3, 7); p.lineTo(6, 4); p.lineTo(9, 7);
            p.startNewSubPath(14, 4); p.lineTo(14, 16); p.startNewSubPath(11, 13); p.lineTo(14, 16); p.lineTo(17, 13); break;
        case Icon::layers:
            p.addRectangle(2.5f, 8, 11, 8); p.startNewSubPath(6.5f, 4); p.lineTo(17.5f, 4); p.lineTo(17.5f, 12); break;
        case Icon::chord:
            solid.addEllipse(4, 13, 6, 4); solid.addEllipse(4, 8.5f, 6, 4); solid.addEllipse(4, 4, 6, 4);
            p.startNewSubPath(10, 15); p.lineTo(10, 2); break;
        case Icon::marker:
            p.startNewSubPath(5, 18); p.lineTo(5, 2);
            solid.startNewSubPath(5.75f, 2.5f); solid.lineTo(16, 5.5f); solid.lineTo(5.75f, 9.5f); solid.closeSubPath(); break;
        // Three song-form blocks of different lengths on one line: the arrangement track.
        case Icon::arrangement:
            solid.addRoundedRectangle(1.5f, 7, 5, 6, 1); solid.addRoundedRectangle(7.5f, 7, 7, 6, 1);
            solid.addRoundedRectangle(15.5f, 7, 3, 6, 1); break;
        // Two interlocked links: blocks welded to their content. Broken: the links pulled apart.
        case Icon::chain:
            p.addRoundedRectangle(1.5f, 6.5f, 10, 7, 3.5f); p.addRoundedRectangle(8.5f, 6.5f, 10, 7, 3.5f); break;
        case Icon::chainBroken:
            p.addRoundedRectangle(0.5f, 6.5f, 8, 7, 3.5f); p.addRoundedRectangle(11.5f, 6.5f, 8, 7, 3.5f);
            p.startNewSubPath(10, 2); p.lineTo(10, 4.5f); p.startNewSubPath(10, 15.5f); p.lineTo(10, 18); break;
        // A send's tap point: the signal runs down through a fader cap and branches right above it
        // (pre-fader) or below it (post-fader).
        case Icon::sendPre:
        case Icon::sendPost:
        {
            const float tap = icon == Icon::sendPre ? 4.5f : 15.5f;
            p.startNewSubPath(6, 1.5f); p.lineTo(6, 18.5f);
            p.startNewSubPath(6, tap); p.lineTo(17, tap);
            p.startNewSubPath(13.5f, tap - 3); p.lineTo(17, tap); p.lineTo(13.5f, tap + 3);
            solid.addRoundedRectangle(2, 8.5f, 8, 3, 1); break;
        }
        case Icon::pin:
            // Slanted pushpin: head, flared collar and needle pointing down-left.
            solid.startNewSubPath(12.0f, 2.5f); solid.lineTo(17.5f, 8.0f);
            solid.lineTo(16.0f, 9.5f); solid.lineTo(14.5f, 8.2f);
            solid.lineTo(11.3f, 11.4f); solid.lineTo(12.8f, 13.2f);
            solid.lineTo(11.3f, 14.7f); solid.lineTo(5.3f, 8.7f);
            solid.lineTo(6.8f, 7.2f); solid.lineTo(8.6f, 8.7f);
            solid.lineTo(11.8f, 5.5f); solid.lineTo(10.5f, 4.0f);
            solid.closeSubPath();
            p.startNewSubPath(8.3f, 11.7f); p.lineTo(3.0f, 17.0f); break;
        case Icon::orchestra:
            // One line opening into three: a part shared among players.
            p.startNewSubPath(2.5f, 10.0f); p.lineTo(7.0f, 10.0f);
            p.startNewSubPath(7.0f, 10.0f); p.cubicTo(10.0f, 10.0f, 9.0f, 4.0f, 13.0f, 4.0f); p.lineTo(14.0f, 4.0f);
            p.startNewSubPath(7.0f, 10.0f); p.lineTo(14.0f, 10.0f);
            p.startNewSubPath(7.0f, 10.0f); p.cubicTo(10.0f, 10.0f, 9.0f, 16.0f, 13.0f, 16.0f); p.lineTo(14.0f, 16.0f);
            for (const float y : { 4.0f, 10.0f, 16.0f }) solid.addEllipse(14.0f, y - 1.8f, 3.6f, 3.6f);
            break;
    }
    const auto t = juce::AffineTransform::scale(r.getWidth() / 20, r.getHeight() / 20).translated(r.getX(), r.getY());
    g.setColour(colour);
    if (filled) g.fillPath(p, t);
    else g.strokePath(p, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded), t);
    if (!solid.isEmpty()) g.fillPath(solid, t);
}

namespace
{
// The pencil and the brush point with their lower-left tip; the eraser sits on its centre.
juce::Point<int> toolCursorHotspot(Icon icon)
{
    if (icon == Icon::glue) return { 7, 20 }; // D79: the drop
    return icon == Icon::draw || icon == Icon::paint ? juce::Point<int>(6, 21) : juce::Point<int>(13, 13); // scissors: pivot
}
juce::MouseCursor makeToolCursor(Icon icon)
{
    const auto hotspot = toolCursorHotspot(icon);
    return juce::MouseCursor(toolCursorImage(icon), hotspot.x, hotspot.y);
}
}
juce::Image toolCursorImage(Icon icon)
{
    // 20-pixel glyph in a 26-pixel transparent box; a dark glyph with a crisp white halo
    // (matching macOS pointers and stretchCursorImage) stays readable on light, dark and coloured surfaces alike.
    constexpr int size = 26, glyph = 20, pad = 3;
    juce::Image image(juce::Image::ARGB, size, size, true);
    juce::Graphics g(image);
    const auto area = juce::Rectangle<float>((float) pad, (float) pad, (float) glyph, (float) glyph);
    for (const int dx : { -1, 0, 1 })
        for (const int dy : { -1, 0, 1 })
            if (dx != 0 || dy != 0)
                drawIcon(g, icon, area.translated((float) dx, (float) dy), juce::Colours::white.withAlpha(0.9f));
    drawIcon(g, icon, area, juce::Colours::black);
    return image;
}
juce::MouseCursor toolCursor(Icon icon)
{
    if (icon == Icon::select) return juce::MouseCursor::NormalCursor;
    static const std::array<Icon, 7> tools { Icon::draw, Icon::paint, Icon::erase, Icon::scissors, Icon::shape, Icon::glue, Icon::range };
    static const std::array<juce::MouseCursor, 7> cursors {
        makeToolCursor(Icon::draw), makeToolCursor(Icon::paint), makeToolCursor(Icon::erase), makeToolCursor(Icon::scissors),
        makeToolCursor(Icon::shape), makeToolCursor(Icon::glue), makeToolCursor(Icon::range) };
    for (size_t i = 0; i < tools.size(); ++i)
        if (tools[i] == icon) return cursors[i];
    return juce::MouseCursor::NormalCursor;
}
juce::Image stretchCursorImage()
{
    // The approved D71 glyph on a 24-unit grid, drawn at 2×.
    juce::Image image(juce::Image::ARGB, 48, 48, true);
    juce::Graphics g(image);
    g.addTransform(juce::AffineTransform::scale(2.0f));
    juce::Path glyph;
    glyph.startNewSubPath(2, 12); glyph.lineTo(7, 12); glyph.lineTo(8.5f, 7); glyph.lineTo(10.5f, 17);
    glyph.lineTo(12.5f, 7); glyph.lineTo(14.5f, 17); glyph.lineTo(16, 12); glyph.lineTo(22, 12);
    glyph.startNewSubPath(5.5f, 8.5f); glyph.lineTo(2, 12); glyph.lineTo(5.5f, 15.5f);
    glyph.startNewSubPath(18.5f, 8.5f); glyph.lineTo(22, 12); glyph.lineTo(18.5f, 15.5f);
    const auto stroke = [&](float width, juce::Colour colour)
    {
        g.setColour(colour);
        g.strokePath(glyph, juce::PathStrokeType(width, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    };
    stroke(3.6f, juce::Colours::white);
    stroke(1.6f, juce::Colours::black);
    return image;
}
juce::MouseCursor stretchCursor()
{
    static const juce::MouseCursor cursor(juce::ScaledImage(stretchCursorImage(), 2.0), { 12, 12 });
    return cursor;
}
void paintGlobalHeader(juce::Graphics& g, juce::Rectangle<int> area, Icon icon, const juce::String& caption)
{
    if (area.isEmpty()) return;
    g.setColour(colours::globalHeader); g.fillRect(area);
    const auto line = area.withHeight(juce::jmin(area.getHeight(), 20));
    drawIcon(g, icon, juce::Rectangle<float>((float) area.getX() + 20, (float) line.getCentreY() - 6.5f, 13, 13), colours::secondary);
    g.setColour(colours::secondary);
    g.setFont(font(metrics::small).boldened().withExtraKerningFactor(0.06f));
    g.drawText(caption.toUpperCase(), line.withTrimmedLeft(38).withTrimmedRight(4), juce::Justification::centredLeft, true);
}

void paintTransportBar(juce::Graphics& g, juce::Rectangle<int> area, bool joinedLeft)
{
    if (area.isEmpty()) return;
    g.setColour(colours::panel);
    g.fillRoundedRectangle(area.toFloat(), metrics::panelRadius);
    if (joinedLeft)
        g.fillRect(area.getX(), area.getY(), metrics::panelRadius, metrics::panelRadius);
}

void paintPanelCorners(juce::Graphics& g, juce::Rectangle<int> area)
{
    if (area.isEmpty() || !g.clipRegionIntersects(area)) return;
    const auto bounds = area.toFloat();
    juce::Path corners;
    corners.setUsingNonZeroWinding(false);
    corners.addRectangle(bounds);
    corners.addRoundedRectangle(bounds, metrics::panelRadius);
    g.setColour(colours::background);
    g.fillPath(corners);
}

std::uint8_t segmentsFor(char c)
{
    static constexpr std::uint8_t digits[] { 0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f };
    if (c >= '0' && c <= '9') return digits[c - '0'];
    if (c == '-') return 0x40;
    return c == '.' || c == ':' || c == ';' ? 0x80 : 0;
}

namespace
{
// Digits right-aligned in `inner`, as tall as it. Returns the width used, including the trailing gap.
float paintSegments(juce::Graphics& g, juce::Rectangle<float> inner, const juce::String& text, juce::Colour colour)
{
    if (inner.isEmpty()) return 0;
    const float h = inner.getHeight(), t = juce::jmax(1.5f, h * 0.13f);
    float w = h * 0.5f, gap = t, sep = t * 2.0f;
    float total = 0;
    for (auto c : text) total += (segmentsFor(static_cast<char>(c)) == 0x80 ? sep : w) + gap;
    // Shrink horizontally only when the text would not fit.
    if (total > inner.getWidth() && total > 0) { const auto k = inner.getWidth() / total; w *= k; gap *= k; sep *= k; total = inner.getWidth(); }
    float x = inner.getRight() - total;
    const auto y = inner.getY();
    auto segment = [&](juce::Path& p, int s)
    {
        // Horizontal a, g, d and vertical b, c, e, f, inset by half a stroke at the joints.
        const float half = h * 0.5f;
        switch (s)
        {
            case 0: p.addRoundedRectangle(x + t * 0.6f, y, w - t * 1.2f, t, t * 0.4f); break;
            case 1: p.addRoundedRectangle(x + w - t, y + t * 0.6f, t, half - t * 0.9f, t * 0.4f); break;
            case 2: p.addRoundedRectangle(x + w - t, y + half + t * 0.3f, t, half - t * 0.9f, t * 0.4f); break;
            case 3: p.addRoundedRectangle(x + t * 0.6f, y + h - t, w - t * 1.2f, t, t * 0.4f); break;
            case 4: p.addRoundedRectangle(x, y + half + t * 0.3f, t, half - t * 0.9f, t * 0.4f); break;
            case 5: p.addRoundedRectangle(x, y + t * 0.6f, t, half - t * 0.9f, t * 0.4f); break;
            default: p.addRoundedRectangle(x + t * 0.6f, y + half - t * 0.5f, w - t * 1.2f, t, t * 0.4f); break;
        }
    };
    // Rasterise each glyph separately so a changing digit cannot change
    // antialias coverage on a stationary neighbour.
    g.setColour(colour);
    juce::Path lit;
    for (auto c : text)
    {
        lit.clear();
        const auto mask = segmentsFor(static_cast<char>(c));
        if (mask == 0x80)
        {
            const auto dot = juce::jmin(sep, t);
            const auto cx = x + (sep - dot) * 0.5f;
            g.fillRect(cx, y + h - dot, dot, dot);
            if (c != '.') g.fillRect(cx, y + h * 0.3f - dot * 0.5f, dot, dot);
            x += sep + gap;
            continue;
        }
        if (mask != 0)
        {
            for (int s = 0; s < 7; ++s)
                if ((mask >> s) & 1) segment(lit, s);
            g.fillPath(lit);
        }
        x += w + gap;
    }
    return total;
}
}

void paintSegmentDisplay(juce::Graphics& g, juce::Rectangle<int> area, const juce::String& text, juce::Colour colour)
{
    paintSegments(g, area.toFloat().reduced(4.0f, 4.0f), text, colour);
}

FormatDisplay::FormatDisplay() : juce::Button("Audio format")
{
    setTitle("Audio format");
    setMouseClickGrabsKeyboardFocus(false);
}
void FormatDisplay::setFormat(double sampleRate, int bitDepth, int bufferSize)
{
    if (sampleRate == rate && bitDepth == bits && bufferSize == buffer) return;
    rate = sampleRate;
    bits = bitDepth;
    buffer = bufferSize;
    repaint();
}
juce::String FormatDisplay::rateText() const
{
    // kHz without trailing zeros: "48", "44.1", "176.4".
    if (rate <= 0) return "--";
    return juce::String(rate / 1000.0, 2).trimCharactersAtEnd("0").trimCharactersAtEnd(".");
}
juce::String FormatDisplay::depthText() const { return bits > 0 ? juce::String(bits) : juce::String("--"); }
juce::String FormatDisplay::bufferText() const { return buffer > 0 ? juce::String(buffer) : juce::String("--"); }
void FormatDisplay::paintButton(juce::Graphics& g, bool over, bool)
{
    const auto bounds = getLocalBounds().toFloat();
    if (showsFocusRing(*this) || over)
    {
        g.setColour(showsFocusRing(*this) ? colours::accent : colours::controlEdge);
        g.drawRoundedRectangle(bounds.reduced(0.5f), metrics::controlRadius, 1);
    }
    const bool wide = getWidth() >= wideWidth, known = rate > 0;
    const auto ink = known ? colours::text : colours::disabled;
    auto row = bounds.reduced(wide ? 6.0f : 5.0f, 5.0f);
    // From the right edge. The digits' trailing gap sits outside the row, so they end on its edge.
    const float gap = juce::jmax(1.5f, row.getHeight() * 0.13f);
    const auto digits = [&](const juce::String& text)
    { row.removeFromRight(paintSegments(g, row.withRight(row.getRight() + gap), text, ink) - gap); };
    const auto unit = [&](const char* word)
    {
        g.setColour(known ? colours::secondary : colours::disabled);
        g.setFont(font(metrics::small));
        const auto width = std::ceil(juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), word)) + 1.0f;
        g.drawText(word, row.removeFromRight(width).withBottom(bounds.getBottom() - 3.0f).withTrimmedTop(4.0f),
                   juce::Justification::bottomRight, false);
        row.removeFromRight(3.0f);
    };
    const auto divider = [&]
    {
        g.setColour(colours::divider);
        g.fillRect(row.removeFromRight(wide ? 11.0f : 9.0f).withSizeKeepingCentre(1.0f, 12.0f));
    };
    if (buffer > 0)
    {
        if (wide) unit("smp");
        digits(bufferText());
        divider();
    }
    if (wide) unit("bit");
    digits(depthText());
    divider();
    if (wide) unit("kHz");
    digits(rateText());
}

ToolRow::ToolRow(int l, int t, int r, juce::Button& fitWidth, juce::Button& fitHeight)
    : left(l), top(t), right(r), x(l), y(t), end(r - 2 * metrics::toolTarget - 4 - metrics::sectionGap)
{
    fitHeight.setBounds(r - metrics::toolTarget, t, metrics::toolTarget, metrics::toolTarget);
    fitWidth.setBounds(fitHeight.getX() - 4 - metrics::toolTarget, t, metrics::toolTarget, metrics::toolTarget);
}
void ToolRow::group(std::initializer_list<Item> items, int gap)
{
    int width = -gap;
    for (auto item : items) width += item.width + gap;
    if (x + width > end && (x != left || y == top))
    {
        x = left;
        y += metrics::toolTarget + 4;
        end = right;
    }
    for (auto [component, w] : items)
    {
        const int h = w == metrics::toolTarget ? metrics::toolTarget : metrics::controlHeight;
        component.setBounds(x, y + (metrics::toolTarget - h) / 2, w, h);
        x += w + gap;
    }
    x += metrics::sectionGap - gap;
}

ToolButton::ToolButton(Icon i, const juce::String& name) : juce::Button(name), icon(i)
{
    setTitle(name); setTooltip(name); setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(false);
    setSize(metrics::toolTarget, metrics::toolTarget);
}
void ToolButton::setActiveColour(const juce::Colour& c) { activeColour = c; repaint(); }
void ToolButton::setRestColour(const juce::Colour& c) { restColour = c; repaint(); }
SearchField::SearchField()
{
    setIndents(22, 4);
    setSelectAllWhenFocused(true);
    onEscapeKey = [this]
    {
        if (getText().isNotEmpty()) setText({}, true);
        if (onEscape) onEscape();
    };
    // The host's onTextChange stays its own: the clear glyph follows the text through the listener.
    addListener(this);
}

void SearchField::textEditorTextChanged(juce::TextEditor&) { sync(); }

void SearchField::setSearchText(const juce::String& text)
{
    setText(text, false);
    sync();
}

void SearchField::setShortcutHint(const juce::String& hint)
{
    if (hint == shortcutHint) return;
    shortcutHint = hint;
    repaint();
}

juce::Rectangle<int> SearchField::clearArea() const
{
    return getText().isEmpty() ? juce::Rectangle<int>() : getLocalBounds().removeFromRight(getHeight());
}

void SearchField::sync()
{
    // Text never runs under the clear glyph; set only on change (setBorder relayouts the editor).
    const juce::BorderSize<int> border { 0, 0, 0, getText().isEmpty() ? 0 : getHeight() - 4 };
    if (getBorder() != border) setBorder(border);
    if (getText().isEmpty()) overClear = false;
    repaint();
}

void SearchField::resized()
{
    juce::TextEditor::resized();
    sync();
}

void SearchField::paintOverChildren(juce::Graphics& g)
{
    juce::TextEditor::paintOverChildren(g);
    // The glass sits in the left indent, in `accent` while the field filters.
    const auto glass = juce::Rectangle<float>(12.0f, 12.0f).withPosition(7.0f, (getHeight() - 12) * 0.5f);
    drawIcon(g, Icon::search, glass, getText().isNotEmpty() ? colours::accent : colours::secondary);
    if (const auto area = clearArea(); !area.isEmpty())
        drawIcon(g, Icon::close, area.toFloat().withSizeKeepingCentre(9.0f, 9.0f), overClear ? colours::text : colours::secondary);
    else if (shortcutHint.isNotEmpty())
    {
        g.setColour(colours::disabled);
        g.setFont(font(metrics::small));
        g.drawText(shortcutHint, getLocalBounds().withTrimmedRight(7), juce::Justification::centredRight, false);
    }
}

void SearchField::mouseDown(const juce::MouseEvent& e)
{
    if (clearArea().contains(e.getPosition()))
    {
        setText({}, true);
        grabKeyboardFocus();
        return;
    }
    juce::TextEditor::mouseDown(e);
}

void SearchField::mouseMove(const juce::MouseEvent& e)
{
    const bool over = clearArea().contains(e.getPosition());
    if (over != overClear) { overClear = over; repaint(); }
    juce::TextEditor::mouseMove(e);
}

void SearchField::mouseExit(const juce::MouseEvent& e)
{
    if (overClear) { overClear = false; repaint(); }
    juce::TextEditor::mouseExit(e);
}

juce::MouseCursor SearchField::getMouseCursor()
{
    return overClear ? juce::MouseCursor::PointingHandCursor : juce::TextEditor::getMouseCursor();
}

void paintMatchHighlight(juce::Graphics& g, const juce::Font& font, const juce::String& text, int start, int length,
                         juce::Rectangle<float> area, juce::Justification justification)
{
    if (start < 0 || length <= 0 || start >= text.length()) return;
    const auto width = [&font](const juce::String& part) { return juce::GlyphArrangement::getStringWidth(font, part); };
    const float total = width(text);
    float x = area.getX();
    if (justification.testFlags(juce::Justification::horizontallyCentred)) x = area.getCentreX() - total * 0.5f;
    else if (justification.testFlags(juce::Justification::right)) x = area.getRight() - total;
    x += width(text.substring(0, start));
    const float w = width(text.substring(start, start + length));
    const float h = font.getHeight() + 2.0f;
    const auto wash = juce::Rectangle<float>(x - 1.0f, area.getCentreY() - h * 0.5f, w + 2.0f, h)
                          .getIntersection(area.expanded(1.0f, 0.0f));
    g.setColour(colours::accent.withAlpha(0.45f));
    g.fillRoundedRectangle(wash, 2.0f);
}

void ToolButton::paintButton(juce::Graphics& g, bool over, bool down)
{
    const auto active = getToggleState();
    auto c = active ? activeColour.resolve() : restColour.resolve();
    if (over || down) c = c.brighter(0.12f);
    // A lit lamp reports state, so a disabled play/record keeps glowing instead of going grey.
    if (!isEnabled() && !active) c = colours::disabled;
    const int side = juce::jlimit(0, metrics::toolGlyph, std::min(getWidth(), getHeight()) - 6);
    const auto r = getLocalBounds().toFloat().withSizeKeepingCentre(side, side);
    drawIcon(g, icon, r, c);
    // Keyboard focus is independent of active state and never a persistent button border.
    if (showsFocusRing(*this))
    {
        g.setColour(colours::text); g.drawEllipse(getLocalBounds().toFloat().reduced(2), 1);
    }
}

namespace
{
// A quiet hover/press wash for glyph-only buttons; at rest they paint no tile at all.
void paintGlyphHover(juce::Graphics& g, juce::Rectangle<float> area, bool over, bool down)
{
    if (!over && !down) return;
    g.setColour(colours::field.withAlpha(down ? 0.9f : 0.6f));
    g.fillRoundedRectangle(area.reduced(1.0f), 3);
}
void strokePowerGlyph(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour colour)
{
    // A small button (the mixer's 16 px) keeps a readable ring: the inset shrinks with the size.
    const auto side = juce::jmin(area.getWidth(), area.getHeight());
    const auto radius = side * 0.5f - juce::jmin(7.0f, side * 0.22f);
    const auto centre = area.getCentre();
    g.setColour(colour);
    // An arc with a gap at the top plus the bar through it; JUCE measures arcs from 12 o'clock.
    const auto gap = 0.5f;
    juce::Path arc;
    arc.addCentredArc(centre.x, centre.y, radius, radius, 0.0f, gap, juce::MathConstants<float>::twoPi - gap, true);
    g.strokePath(arc, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.drawLine(centre.x, centre.y - radius - juce::jmin(3.5f, radius * 0.6f), centre.x, centre.y + radius * 0.2f, 1.5f);
}
}

namespace
{
// The damask tile, drawn once at twice the logical size (crisp on Retina) in opaque `text` on transparent;
// the backdrop lays it down at `startupDamaskAlpha`. Drawn in a 140 x 184 design space, then scaled.
const juce::Image& damaskTile()
{
    static Theme cachedTheme = Theme::dark;
    static juce::Image tile;
    if (!tile.isNull() && cachedTheme == currentTheme()) return tile;
    cachedTheme = currentTheme();
    tile = []
    {
        constexpr float designW = 140.0f, designH = 184.0f, scale = 2.0f;
        juce::Image image(juce::Image::ARGB, startupDamaskWidth * 2, startupDamaskHeight * 2, true);
        juce::Graphics g(image);
        g.addTransform(juce::AffineTransform::scale(startupDamaskWidth * scale / designW, startupDamaskHeight * scale / designH));
        g.setColour(colours::text);
        // Right half of the ornament around its centre; the left half mirrors it. Outlines only.
        static constexpr const char* lines[] = {
            "M3,-20 C14,-31 31,-27 31,-14 C31,-5 22,-3 20,-10 C19,-15 24,-16 25,-12",
            "M4,12 C18,5 31,14 29,26 C27,35 16,35 15,27 C14,22 20,21 21,25",
            "M8,-4 C16,-6 22,0 22,6", "M0,10 L0,36", "M2,-42 C9,-45 13,-41 11,-37",
            "M0,-36 C6,-25 13,-14 9,-4 C7,2 3,6 0,10 Z", "M0,-41 C3,-46 3,-52 0,-58 Z",
            "M0,24 C7,28 11,35 6,40 C3,37 1,32 0,28 Z" };
        static constexpr float arc[] = { 36, 8, 44, -14, 34, -40, 12, -60 };
        static constexpr float dots[][3] = { { 35, 0, 1.6f }, { 0, -44, 1.8f }, { 18, -36, 1.1f }, { 17, 40, 1.1f } };
        juce::Path half, thin, beads;
        for (const auto* d : lines) half.addPath(juce::Drawable::parseSVGPath(d));
        thin.startNewSubPath(arc[0], arc[1]); thin.cubicTo(arc[2], arc[3], arc[4], arc[5], arc[6], arc[7]);
        for (const auto& d : dots) beads.addEllipse(d[0] - d[2], d[1] - d[2], d[2] * 2, d[2] * 2);
        const juce::PathStrokeType stroke(1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded), hair(1.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
        // Centre and the four corners: the corners complete the half-drop neighbours across the tile edges.
        for (const auto centre : { juce::Point<float>(designW / 2, designH / 2), juce::Point<float>(0, 0), juce::Point<float>(designW, 0),
                                   juce::Point<float>(0, designH), juce::Point<float>(designW, designH) })
            for (const float side : { 1.0f, -1.0f })
            {
                const auto t = juce::AffineTransform::scale(side, 1.0f).translated(centre);
                g.strokePath(half, stroke, t);
                g.strokePath(thin, hair, t);
                g.fillPath(beads, t);
            }
        return image;
    }();
    return tile;
}
}
void paintStartupBackdrop(juce::Graphics& g, juce::Rectangle<int> area)
{
    g.setColour(colours::canvas);
    g.fillRect(area);
    juce::Graphics::ScopedSaveState state(g);
    g.reduceClipRegion(area);
    g.setFillType(juce::FillType(damaskTile(), juce::AffineTransform::scale(0.5f).translated(area.getPosition().toFloat())));
    g.setOpacity(startupDamaskAlpha); // after the fill type, which would reset it
    g.fillRect(area);
}
void paintStartupPanel(juce::Graphics& g, juce::Rectangle<int> area)
{
    const auto b = area.toFloat();
    g.setColour(colours::panel);
    g.fillRoundedRectangle(b, 4.0f);
    g.setColour(colours::divider);
    g.drawRoundedRectangle(b.reduced(0.5f), 4.0f, 1.0f);
}
void paintSectionHeading(juce::Graphics& g, juce::Rectangle<int> area, const juce::String& title)
{
    g.setFont(font(metrics::small));
    g.setColour(colours::secondary);
    g.drawText(title.toUpperCase(), area, juce::Justification::centredLeft, true);
}

PowerButton::PowerButton(const juce::String& accessibleName) : juce::Button(accessibleName)
{
    setTitle(accessibleName); setTooltip(accessibleName); setDescription(accessibleName);
    setWantsKeyboardFocus(false); setMouseClickGrabsKeyboardFocus(false);
}
void PowerButton::paintButton(juce::Graphics& g, bool over, bool down)
{
    const auto area = getLocalBounds().toFloat();
    paintGlyphHover(g, area, over, down);
    // Accent on accent would vanish: inside a lit control the on glyph takes the contrasting foreground.
    if (onAccentFill && getToggleState() && isEnabled()) strokePowerGlyph(g, area, foregroundFor(colours::accent));
    else paintGlyph(g, area, getToggleState(), isEnabled(), over);
}
void PowerButton::paintGlyph(juce::Graphics& g, juce::Rectangle<float> area, bool on, bool available, bool over, bool onAccent)
{
    strokePowerGlyph(g, area, !available ? colours::disabled
                              : on ? (onAccent ? foregroundFor(colours::accent)
                                               : (over ? colours::accent.brighter(0.25f) : colours::accent))
                                   : colours::secondary);
}

StepButton::StepButton(bool inc) : juce::Button(inc ? "Increase" : "Decrease"), increment(inc)
{
    setTitle(getName()); setTooltip(getName());
    setWantsKeyboardFocus(false); setMouseClickGrabsKeyboardFocus(false);
}
void StepButton::paintButton(juce::Graphics& g, bool over, bool down)
{
    const auto area = getLocalBounds().toFloat();
    paintGlyphHover(g, area, over, down);
    const auto side = juce::jmin(12.0f, juce::jmin(area.getWidth(), area.getHeight()) - 6.0f);
    drawIcon(g, increment ? Icon::plus : Icon::minus, area.withSizeKeepingCentre(side, side),
             !isEnabled() ? colours::disabled : over || down ? colours::text : colours::secondary);
}

TapButton::TapButton(const juce::String& accessibleName) : juce::Button(accessibleName)
{
    setTitle(accessibleName);
    setWantsKeyboardFocus(false); setMouseClickGrabsKeyboardFocus(false);
    setPreFader(false);
}
void TapButton::setPreFader(bool pre)
{
    setToggleState(pre, juce::dontSendNotification);
    setTooltip(pre ? "Pre-fader send: click for post-fader" : "Post-fader send: click for pre-fader");
    setDescription(getTooltip());
}
void TapButton::paintButton(juce::Graphics& g, bool over, bool down)
{
    const auto area = getLocalBounds().toFloat();
    paintGlyphHover(g, area, over, down);
    // Pre is the exception, so it lights; post (the default) stays quiet.
    const auto side = juce::jmin(16.0f, juce::jmin(area.getWidth(), area.getHeight()) - 2.0f);
    drawIcon(g, getToggleState() ? Icon::sendPre : Icon::sendPost, area.withSizeKeepingCentre(side, side),
             !isEnabled() ? colours::disabled : getToggleState() ? colours::accent : colours::secondary);
}

void SlotButton::mouseDown(const juce::MouseEvent& e)
{
    draggedOut = false;
    juce::TextButton::mouseDown(e);
}
void SlotButton::mouseDrag(const juce::MouseEvent& e)
{
    if (!draggedOut && onDragOut && !e.mods.isPopupMenu() && e.getDistanceFromDragStart() >= 5)
    {
        draggedOut = true;
        setState(juce::Button::buttonNormal);
        onDragOut();
        return;
    }
    if (!draggedOut) juce::TextButton::mouseDrag(e);
}
void SlotButton::mouseUp(const juce::MouseEvent& e)
{
    // Left click is the everyday action; the option menu lives on the right button only.
    if (e.mods.isPopupMenu()) { if (onMenu) onMenu(); return; }
    if (draggedOut) { draggedOut = false; setState(juce::Button::buttonNormal); return; } // a drag never clicks
    juce::TextButton::mouseUp(e);
}

TrackStateButton::TrackStateButton(Kind k) : iconKind(k) {}
void TrackStateButton::setCapturing(bool value)
{
    if (capturing == value) return;
    capturing = value;
    repaint();
}
void TrackStateButton::setMonitorMark(MonitorMark value)
{
    if (mark == value) return;
    mark = value;
    repaint();
}
void TrackStateButton::setBadge(const juce::String& text, const juce::Colour& colour)
{
    if (badge == text && badgeColour == colour) return;
    badge = text; badgeColour = colour;
    repaint();
}
juce::Colour TrackStateButton::glyphColour(Kind k, bool on, bool enabled)
{
    const auto c = !on ? colours::text : k == Kind::record ? colours::danger : colours::accent;
    return enabled ? c : colours::disabled;
}
void TrackStateButton::paintButton(juce::Graphics& g, bool over, bool down)
{
    const auto rect = getLocalBounds().toFloat().reduced(1);
    paintGlyphHover(g, getLocalBounds().toFloat(), over, down);
    const bool on = getToggleState() || (iconKind == Kind::record && capturing);
    const bool automatic = iconKind == Kind::monitor && mark == MonitorMark::automatic && isEnabled();
    const auto ink = automatic && !on ? colours::secondary : glyphColour(iconKind, on, isEnabled());
    g.setColour(ink);
    const auto cx = rect.getCentreX(), cy = rect.getCentreY();
    if (iconKind == Kind::record)
    {
        g.drawEllipse(cx - 7, cy - 7, 14, 14, 1);
        if (capturing) g.fillRect(cx - 4, cy - 4, 8.0f, 8.0f);
        else if (getToggleState()) g.fillEllipse(cx - 4, cy - 4, 8, 8);
        else g.drawEllipse(cx - 3, cy - 3, 6, 6, 1);
    }
    else if (iconKind == Kind::notes)
    {
        // Three staggered note bars: a miniature piano roll.
        g.fillRect(cx - 7, cy + 2, 6.0f, 2.0f);
        g.fillRect(cx - 2, cy - 2, 5.0f, 2.0f);
        g.fillRect(cx + 2, cy - 6, 5.0f, 2.0f);
    }
    else
    {
        juce::Path speaker;
        speaker.startNewSubPath(cx - 7, cy - 3); speaker.lineTo(cx - 4, cy - 3);
        speaker.lineTo(cx, cy - 6); speaker.lineTo(cx, cy + 6);
        speaker.lineTo(cx - 4, cy + 3); speaker.lineTo(cx - 7, cy + 3); speaker.closeSubPath();
        g.fillPath(speaker);
        if (automatic)
        {
            // D67: Auto replaces the wave with a bold A after the speaker.
            g.setFont(font(metrics::glyphMark).boldened());
            g.drawText("A", juce::Rectangle<float>(cx + 2, cy - 5, 8, 10), juce::Justification::centred, false);
        }
        else if (getToggleState())
        {
            juce::Path wave;
            wave.startNewSubPath(cx + 3, cy - 5); wave.quadraticTo(cx + 8, cy, cx + 3, cy + 5);
            g.strokePath(wave, juce::PathStrokeType(1.5f));
        }
        else
        {
            // D67: Off (and disabled) is an X after the speaker.
            g.drawLine(cx + 3, cy - 3, cx + 8, cy + 3, 1.5f);
            g.drawLine(cx + 8, cy - 3, cx + 3, cy + 3, 1.5f);
        }
    }
    if (badge.isNotEmpty())
    {
        // The mark sits in the glyph's lower-right corner, inside the target, over a panel knock-out
        // so it stays legible over the speaker.
        g.setFont(font(metrics::glyphMark).boldened());
        const auto w = juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), badge) + 2;
        const auto mark = getLocalBounds().removeFromBottom(9).removeFromRight(w);
        g.setColour(colours::panel); g.fillRect(mark);
        g.setColour(isEnabled() ? badgeColour.resolve() : colours::disabled);
        g.drawText(badge, mark, juce::Justification::centred, false);
    }
    if (showsFocusRing(*this, true)) { g.setColour(colours::accent); g.drawRect(getLocalBounds(), 1); }
}

MuteSoloButton::MuteSoloButton(bool isSolo) : solo(isSolo)
{
    juce::TextButton::setButtonText(solo ? "S" : "M");
    setClickingTogglesState(true);
    setColour(juce::TextButton::buttonOnColourId, onColour(solo));
    setTooltip(solo ? "Solo this channel" : "Mute this channel");
}
void MuteSoloButton::lookAndFeelChanged()
{
    setColour(juce::TextButton::buttonOnColourId, onColour(solo));
    juce::TextButton::lookAndFeelChanged();
}
void MuteSoloButton::paintButton(juce::Graphics& g, bool over, bool down)
{
    getLookAndFeel().drawButtonBackground(g, *this, colours::field, over, down);
    g.setColour(getToggleState() ? foregroundFor(onColour(solo)) : (isEnabled() ? colours::text : colours::disabled));
    g.setFont(font(metrics::body).boldened());
    g.drawText(getButtonText(), captionBody(getLocalBounds()), juce::Justification::centred, false);
    if (showsFocusRing(*this, true)) { g.setColour(colours::accent); g.drawRect(getLocalBounds(), 1); }
}

DisableButton::DisableButton() : juce::Button("Disable")
{
    setColour(juce::TextButton::buttonOnColourId, colours::secondary);
    setTooltip("Disable track");
}
void DisableButton::setByFolder(bool value)
{
    if (byFolder == value) return;
    byFolder = value;
    repaint();
}
void DisableButton::lookAndFeelChanged()
{
    setColour(juce::TextButton::buttonOnColourId, colours::secondary);
    juce::Button::lookAndFeelChanged();
}
void DisableButton::paintButton(juce::Graphics& g, bool over, bool down)
{
    getLookAndFeel().drawButtonBackground(g, *this, colours::field, over, down);
    const auto body = controlBody(getLocalBounds());
    const auto side = static_cast<float>(juce::jmin(13, body.getHeight() - 2, body.getWidth() - 2));
    const auto glyph = byFolder ? colours::secondary
                     : !isEnabled() ? colours::disabled
                     : getToggleState() ? foregroundFor(colours::secondary) : colours::text;
    strokePowerGlyph(g, body.toFloat().withSizeKeepingCentre(side, side), glyph);
    if (byFolder)
    {
        // As the freeze button's "!": a mark on a panel knock-out, lower right; here a folder outline.
        const auto mark = getLocalBounds().removeFromBottom(8).removeFromRight(8).toFloat();
        g.setColour(colours::panel);
        g.fillRect(mark);
        const auto f = mark.reduced(1.0f, 1.5f);
        juce::Path folder;
        folder.startNewSubPath(f.getX(), f.getY());
        folder.lineTo(f.getX() + f.getWidth() * 0.4f, f.getY());
        folder.lineTo(f.getX() + f.getWidth() * 0.5f, f.getY() + 1.0f);
        folder.lineTo(f.getRight(), f.getY() + 1.0f);
        folder.lineTo(f.getRight(), f.getBottom());
        folder.lineTo(f.getX(), f.getBottom());
        folder.closeSubPath();
        g.setColour(colours::secondary);
        g.fillPath(folder);
    }
    if (showsFocusRing(*this, true)) { g.setColour(colours::accent); g.drawRect(getLocalBounds(), 1); }
}

FreezeButton::FreezeButton() : juce::Button("Freeze")
{
    setColour(juce::TextButton::buttonOnColourId, colours::accent);
    setTooltip("Freeze track");
}
void FreezeButton::setStale(bool value)
{
    if (stale == value) return;
    stale = value;
    repaint();
}
void FreezeButton::lookAndFeelChanged()
{
    setColour(juce::TextButton::buttonOnColourId, colours::accent);
    juce::Button::lookAndFeelChanged();
}
void FreezeButton::paintButton(juce::Graphics& g, bool over, bool down)
{
    getLookAndFeel().drawButtonBackground(g, *this, colours::field, over, down);
    const auto body = controlBody(getLocalBounds());
    const auto side = static_cast<float>(juce::jmin(13, body.getHeight() - 2, body.getWidth() - 2));
    drawIcon(g, Icon::freeze, body.toFloat().withSizeKeepingCentre(side, side),
             getToggleState() ? foregroundFor(colours::accent) : (isEnabled() ? colours::text : colours::disabled));
    if (stale)
    {
        // As the track state button's badge: an 8-px bold mark on a panel knock-out, lower right.
        const auto mark = getLocalBounds().removeFromBottom(9).removeFromRight(7);
        g.setColour(colours::panel);
        g.fillRect(mark);
        g.setColour(colours::danger);
        g.setFont(font(metrics::glyphMark).boldened());
        g.drawText("!", mark, juce::Justification::centred, false);
    }
    if (showsFocusRing(*this, true)) { g.setColour(colours::accent); g.drawRect(getLocalBounds(), 1); }
}

juce::Label* LookAndFeel::createSliderTextBox(juce::Slider& slider)
{
    auto* label = juce::LookAndFeel_V4::createSliderTextBox(slider);
    // Editable on a double-click only: the Slider keeps these flags because the label already reads as editable.
    label->setFont(font());
    if (static_cast<bool>(slider.getProperties()["composerValueSlider"])) label->setEditable(false, true);
    return label;
}

void makeValueSlider(juce::Slider& slider, double defaultValue, bool bipolar)
{
    slider.setSliderStyle(juce::Slider::LinearHorizontal);
    slider.getProperties().set("composerValueSlider", true); // before the text box exists (createSliderTextBox)
    slider.setTextBoxStyle(juce::Slider::TextBoxRight, false, valueSliderTextWidth, 22);
    slider.setDoubleClickReturnValue(true, defaultValue);
    // ⇧-drag: relative, slow movement for fine values.
    slider.setVelocityModeParameters(0.15, 1, 0.0, true, juce::ModifierKeys::shiftModifier);
    slider.setScrollWheelEnabled(true);
    // The value reads as plain text beside the travel (the mockup), not as a second raised box.
    slider.setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    slider.getProperties().set("composerBipolar", bipolar);
}

ValueBar::ValueBar(const juce::String& name) : juce::Slider(juce::Slider::LinearBar, juce::Slider::NoTextBox)
{
    setName(name);
    setTitle(name);
    setVelocityModeParameters(0.15, 1, 0.0, true, juce::ModifierKeys::shiftModifier);
    setScrollWheelEnabled(false); // a panel scrolled under the pointer must not change values
    setWantsKeyboardFocus(true);
}
juce::Rectangle<int> ValueBar::valueBounds()
{
    return getLocalBounds().reduced(8, 0).removeFromRight(std::max(24, juce::GlyphArrangement::getStringWidthInt(font(), valueText()) + 2));
}
void ValueBar::resized()
{
    juce::Slider::resized();
    if (typing) typing->setBounds(getLocalBounds().removeFromRight(64).reduced(2));
}
void ValueBar::mouseDown(const juce::MouseEvent& e)
{
    setSliderSnapsToMousePosition(!valueBounds().contains(e.getPosition())); // a press on the number never jumps there
    juce::Slider::mouseDown(e);
}
void ValueBar::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (isEnabled() && valueBounds().contains(e.getMouseDownPosition())) typeValue();
    else juce::Slider::mouseDoubleClick(e);
}
void ValueBar::typeValue()
{
    typing = std::make_unique<juce::TextEditor>();
    typing->setTitle(getName());
    typing->setFont(font());
    typing->setJustification(juce::Justification::centredRight);
    typing->setInputRestrictions(8, "0123456789.,-");
    typing->setText(juce::String(getValue()), false);
    typing->selectAll();
    // The editor is on the call stack when it ends: it goes away once its callback returned.
    const auto end = [safe = juce::Component::SafePointer<ValueBar>(this)](bool keep) { juce::MessageManager::callAsync([safe, keep] { if (safe) safe->endTyping(keep); }); };
    typing->onReturnKey = [end] { end(true); };
    typing->onFocusLost = [end] { end(true); };
    typing->onEscapeKey = [end] { end(false); };
    addAndMakeVisible(*typing);
    resized();
    if (isShowing()) typing->grabKeyboardFocus();
    repaint();
}
void ValueBar::endTyping(bool keep)
{
    if (typing == nullptr) return;
    const auto text = std::exchange(typing, nullptr)->getText().replaceCharacter(',', '.');
    if (keep && text.containsAnyOf("0123456789")) setValue(text.getDoubleValue(), juce::sendNotificationSync);
    repaint();
}
void ValueBar::paint(juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    const bool on = isEnabled();
    g.setColour(colours::field);
    g.fillRoundedRectangle(area, metrics::controlRadius);
    if (const auto part = static_cast<float>(valueToProportionOfLength(getValue())); part > 0)
    {
        juce::Graphics::ScopedSaveState clip(g);
        g.reduceClipRegion(area.withWidth(area.getWidth() * part).toNearestInt());
        const juce::Colour fill = colours::peacock;
        g.setColour(!on ? fill.withAlpha(0.35f) : isMouseOverOrDragging() ? fill.brighter(0.08f) : fill);
        g.fillRoundedRectangle(area, metrics::controlRadius);
    }
    g.setFont(font());
    g.setColour(on ? colours::text : colours::disabled);
    const auto value = valueBounds();
    if (typing == nullptr) g.drawText(valueText(), value, juce::Justification::centredRight, false);
    g.drawText(getName(), getLocalBounds().withTrimmedLeft(8).withRight(value.getX()), juce::Justification::centredLeft, true);
    if (showsFocusRing(*this)) { g.setColour(colours::accent); g.drawRoundedRectangle(area.reduced(0.5f), metrics::controlRadius, 1.0f); }
}

GlyphToggle::GlyphToggle(Icon i, const juce::String& accessibleName) : juce::Button(accessibleName), icon(i)
{
    setTitle(accessibleName);
    setTooltip(accessibleName);
}
void GlyphToggle::paintButton(juce::Graphics& g, bool over, bool down)
{
    const bool lit = getToggleState();
    paintControlBody(g, getLocalBounds(), lit ? colours::peacock : colours::field, isEnabled(), over, lit || down);
    const auto c = !isEnabled() ? colours::disabled : lit ? foregroundFor(colours::peacock) : over ? colours::text : colours::secondary;
    drawIcon(g, icon, getLocalBounds().toFloat().withSizeKeepingCentre(14, 14).translated(0, -1), c);
}

void ModChip::paintButton(juce::Graphics& g, bool over, bool down)
{
    g.setColour(down ? colours::accent.darker(0.2f) : over ? colours::accent.brighter(0.15f) : colours::accent);
    g.fillRoundedRectangle(getLocalBounds().toFloat(), 2.0f);
    g.setColour(foregroundFor(colours::accent));
    g.setFont(font(13.0f).boldened());
    g.drawText("~", getLocalBounds().translated(0, -1), juce::Justification::centred, false);
}

DetachButton::DetachButton(const juce::String& accessibleName) : juce::Button(accessibleName) { setTitle(accessibleName); }
namespace
{
// A band `share` of the area wide, fading to nothing at both ends, that crosses the area eased at both ends.
void paintCrossingLight(juce::Graphics& g, juce::Rectangle<float> area, float corner, double phase, juce::Colour light, float share)
{
    juce::Graphics::ScopedSaveState clip(g);
    juce::Path outline;
    outline.addRoundedRectangle(area, corner);
    g.reduceClipRegion(outline);
    const auto eased = phase * phase * (3.0 - 2.0 * phase);
    const auto width = area.getWidth() * share;
    const auto x = area.getX() - width + static_cast<float>(eased) * (area.getWidth() + width);
    juce::ColourGradient glow(light.withAlpha(0.0f), x, 0, light.withAlpha(0.0f), x + width, 0, false);
    glow.addColour(0.5, light);
    g.setGradientFill(glow);
    g.fillRect(area.withX(x).withWidth(width));
}
}
double sweepPhase(double startedMs)
{
    return std::fmod((juce::Time::getMillisecondCounterHiRes() - startedMs) / 1000.0, sweepSeconds) / sweepSeconds;
}
void paintSweepBar(juce::Graphics& g, juce::Rectangle<float> bar, double phase)
{
    g.setColour(colours::field);
    g.fillRoundedRectangle(bar, 2.0f);
    paintCrossingLight(g, bar, 2.0f, phase, colours::accent, 0.3f);
}
void paintSheen(juce::Graphics& g, juce::Rectangle<float> area, float corner, float phase, juce::Colour light, float share)
{
    paintCrossingLight(g, area, corner, phase, light, share);
}
void DetachButton::paintButton(juce::Graphics& g, bool over, bool down)
{
    const auto area = getLocalBounds().toFloat().reduced(3.0f);
    g.setColour(down ? colours::accent : over ? colours::text : colours::secondary);
    juce::Path frame;
    frame.startNewSubPath(area.getCentreX(), area.getY());
    frame.lineTo(area.getX(), area.getY());
    frame.lineTo(area.getX(), area.getBottom());
    frame.lineTo(area.getRight(), area.getBottom());
    frame.lineTo(area.getRight(), area.getCentreY());
    g.strokePath(frame, juce::PathStrokeType(1.4f));
    juce::Path arrow;
    arrow.startNewSubPath(area.getCentreX() - 1, area.getCentreY() + 1);
    arrow.lineTo(area.getRight(), area.getY());
    if (getToggleState())
    {
        // Detached: the arrow comes back into the frame (attach).
        arrow.startNewSubPath(area.getCentreX() + 4, area.getCentreY() + 1);
        arrow.lineTo(area.getCentreX() - 1, area.getCentreY() + 1);
        arrow.lineTo(area.getCentreX() - 1, area.getCentreY() - 4);
    }
    else
    {
        arrow.startNewSubPath(area.getRight() - 5, area.getY());
        arrow.lineTo(area.getRight(), area.getY());
        arrow.lineTo(area.getRight(), area.getY() + 5);
    }
    g.strokePath(arrow, juce::PathStrokeType(1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

TextToggle::TextToggle(const juce::String& text, const juce::Colour& rest, float fontHeight, std::optional<Icon> icon)
    : juce::Button(text), restColour(rest), height(fontHeight), navigation(icon)
{
    setTitle(text);
}
void TextToggle::paintButton(juce::Graphics& g, bool over, bool down)
{
    const auto bounds = getLocalBounds().toFloat();
    if (navigation)
    {
        const auto lit = motion::shown(*this, motion::State::lit, isEnabled() && getToggleState());
        const auto hover = motion::shown(*this, motion::State::hover, isEnabled() && over);
        g.setColour(colours::field.withMultipliedAlpha(hover).interpolatedWith(colours::peacock, lit));
        g.fillRoundedRectangle(bounds, metrics::controlRadius);
    }
    const auto c = !isEnabled() ? colours::disabled : getToggleState() ? (navigation ? foregroundFor(colours::peacock) : colours::accent)
                 : (over || down) ? colours::text : restColour.resolve();
    if (navigation && getWidth() == metrics::toolTarget)
        drawIcon(g, *navigation, bounds.withSizeKeepingCentre(metrics::toolGlyph, metrics::toolGlyph), c);
    else
    {
        g.setFont(navigation ? font(height).boldened() : font(height));
        g.setColour(c);
        g.drawText(getButtonText(), getLocalBounds(), juce::Justification::centred, false);
    }
    if (showsFocusRing(*this)) { g.setColour(colours::accent); g.drawRoundedRectangle(bounds.reduced(0.5f), metrics::controlRadius, 1.0f); }
}

ToggleMenuItem::ToggleMenuItem(const juce::String& t, const juce::String& key, std::function<bool()> isTicked,
                               std::function<void()> onToggle, bool enabled)
    : juce::PopupMenu::CustomComponent(false), text(t), shortcut(key), ticked(std::move(isTicked)), action(std::move(onToggle)), active(enabled)
{
    setTitle(t);
}
void ToggleMenuItem::getIdealSize(int& idealWidth, int& idealHeight)
{
    getLookAndFeel().getIdealPopupMenuItemSize(text, false, 26, idealWidth, idealHeight);
    if (shortcut.isNotEmpty()) idealWidth += juce::GlyphArrangement::getStringWidthInt(font(metrics::body), shortcut) + 16;
}
void ToggleMenuItem::paint(juce::Graphics& g)
{
    getLookAndFeel().drawPopupMenuItem(g, getLocalBounds(), false, active, isItemHighlighted(), ticked && ticked(), false,
                                       text, shortcut, nullptr, nullptr);
}
void ToggleMenuItem::toggle()
{
    if (!active) return;
    if (action) action();
    repaint();
}
void ToggleMenuItem::mouseUp(const juce::MouseEvent& e)
{
    if (getLocalBounds().contains(e.getPosition())) toggle();
}
bool ToggleMenuItem::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::returnKey || key == juce::KeyPress::spaceKey) { toggle(); return true; }
    return false;
}

NoticeBox::NoticeBox(NoticeContent content, std::function<void()> onSecondary, std::function<void()> onPrimary, std::function<void()> onDismiss)
    : notice(std::move(content)), runPrimary(std::move(onPrimary)), dismiss(std::move(onDismiss))
{
    setTitle(notice.title);
    setWantsKeyboardFocus(true);
    secondary.setButtonText(notice.secondary);
    secondary.onClick = [this, run = std::move(onSecondary)] { const auto done = dismiss; if (run) run(); if (done) done(); };
    primary.setButtonText(notice.primary);
    primary.setColour(juce::TextButton::buttonColourId, colours::peacock);
    primary.setColour(juce::TextButton::textColourOffId, foregroundFor(colours::peacock));
    primary.onClick = [this] { const auto run = runPrimary; const auto done = dismiss; if (run) run(); if (done) done(); };
    cancelling.setButtonText(notice.cancel);
    cancelling.onClick = [this] { const auto done = dismiss; if (done) done(); };
    for (auto* button : { &cancelling, &secondary, &primary }) { button->setWantsKeyboardFocus(false); addAndMakeVisible(*button); }
    secondary.setVisible(notice.secondary.isNotEmpty()); // D106: a notice with nothing to choose has one button
    cancelling.setVisible(notice.cancel.isNotEmpty());
}
juce::Rectangle<int> NoticeBox::box() const
{
    const int count = static_cast<int>(notice.rows.size());
    const int rows = std::min(count, shownRows) + (count > shownRows ? 1 : 0);
    return getLocalBounds().withSizeKeepingCentre(std::min(width, getWidth() - 24),
                                                  16 + 24 + 8 + 40 + (notice.question ? 0 : 12 + 18 + rows * 22) + 16 + 24 + 16);
}
void NoticeBox::resized()
{
    auto buttons = box().reduced(16).removeFromBottom(24);
    const auto widthOf = [](const juce::TextButton& b)
    { return std::max(96, juce::roundToInt(juce::GlyphArrangement::getStringWidth(font(), b.getButtonText())) + 40); };
    primary.setBounds(buttons.removeFromRight(widthOf(primary)));
    buttons.removeFromRight(8);
    secondary.setBounds(buttons.removeFromRight(widthOf(secondary)));
    buttons.removeFromRight(8);
    cancelling.setBounds(buttons.removeFromRight(widthOf(cancelling)));
}
void NoticeBox::lookAndFeelChanged()
{
    primary.setColour(juce::TextButton::buttonColourId, colours::peacock);
    primary.setColour(juce::TextButton::textColourOffId, foregroundFor(colours::peacock));
    juce::Component::lookAndFeelChanged();
}
void NoticeBox::paint(juce::Graphics& g)
{
    const auto frame = box();
    g.setColour(colours::panel);
    g.fillRect(frame);
    g.setColour(colours::divider);
    g.drawRect(frame, 1);
    auto area = frame.reduced(16);
    auto title = area.removeFromTop(24);
    if (!notice.question)
    {
        drawIcon(g, Icon::warning, title.removeFromLeft(16).withSizeKeepingCentre(16, 16).toFloat(), colours::danger);
        title.removeFromLeft(8);
    }
    g.setColour(colours::text);
    g.setFont(font(metrics::heading).boldened());
    g.drawText(notice.heading, title, juce::Justification::centredLeft, true);
    area.removeFromTop(8);
    g.setColour(colours::secondary);
    g.setFont(font());
    g.drawFittedText(notice.body, area.removeFromTop(40), juce::Justification::topLeft, 2, 1.0f);
    if (notice.question) return;
    area.removeFromTop(12);
    const auto columns = [](juce::Rectangle<int> row)
    {
        row = row.reduced(8, 0);
        std::array<juce::Rectangle<int>, 3> cells;
        cells[0] = row.removeFromLeft(150); row.removeFromLeft(12);
        cells[1] = row.removeFromLeft(170); row.removeFromLeft(12);
        cells[2] = row;
        return cells;
    };
    g.setFont(font(metrics::small));
    const auto heads = columns(area.removeFromTop(18));
    for (size_t i = 0; i < 3; ++i) g.drawText(notice.captions[i].toUpperCase(), heads[i], juce::Justification::centredLeft, true);
    g.setFont(font());
    const int count = static_cast<int>(notice.rows.size());
    for (int i = 0; i < std::min(count, shownRows); ++i)
    {
        const auto cells = columns(area.removeFromTop(22));
        const auto& row = notice.rows[static_cast<size_t>(i)];
        g.setColour(colours::danger);    g.drawText(row[0], cells[0], juce::Justification::centredLeft, true);
        g.setColour(colours::text);      g.drawText(row[1], cells[1], juce::Justification::centredLeft, true);
        g.setColour(colours::secondary); g.drawText(row[2], cells[2], juce::Justification::centredLeft, true);
    }
    if (count > shownRows)
    {
        g.setColour(colours::secondary);
        g.drawText(juce::String::fromUTF8("\xe2\x80\xa6 and ") + juce::String(count - shownRows) + " more",
                   area.removeFromTop(22).reduced(8, 0), juce::Justification::centredLeft, true);
    }
}
void NoticeBox::mouseDown(const juce::MouseEvent& event)
{
    if (!box().contains(event.getPosition())) { const auto done = dismiss; if (done) done(); }
}
bool NoticeBox::keyPressed(const juce::KeyPress& key)
{
    if (key.getKeyCode() == juce::KeyPress::returnKey) { if (primary.onClick) primary.onClick(); return true; }
    if (key.getKeyCode() == juce::KeyPress::escapeKey) { const auto done = dismiss; if (done) done(); }
    return true; // modal while shown
}

SegmentedControl::SegmentedControl(const juce::StringArray& labels)
{
    const int count = labels.size();
    for (int i = 0; i < count; ++i)
    {
        auto button = std::make_unique<juce::TextButton>(labels[i]);
        button->setTitle(labels[i]);
        button->setClickingTogglesState(false);
        button->setColour(juce::TextButton::buttonOnColourId, colours::peacock);
        button->setColour(juce::TextButton::textColourOnId, foregroundFor(colours::peacock));
        button->onClick = [this, i] { if (onSelect) onSelect(i); };
        addAndMakeVisible(*button);
        segments.push_back(std::move(button));
    }
}
void SegmentedControl::setSelected(int index)
{
    selected = index;
    for (int i = 0; i < size(); ++i) segments[static_cast<size_t>(i)]->setToggleState(i == index, juce::dontSendNotification);
}
void SegmentedControl::lookAndFeelChanged()
{
    for (auto& button : segments)
    {
        button->setColour(juce::TextButton::buttonOnColourId, colours::peacock);
        button->setColour(juce::TextButton::textColourOnId, foregroundFor(colours::peacock));
    }
    juce::Component::lookAndFeelChanged();
}
void SegmentedControl::resized()
{
    // UI12: flat text buttons side by side, equal widths, `segmentGap` apart; no well.
    if (segments.empty()) return;
    auto area = getLocalBounds();
    const int each = (area.getWidth() - segmentGap * (size() - 1)) / size();
    for (int i = 0; i < size(); ++i)
    {
        segments[static_cast<size_t>(i)]->setBounds(i < size() - 1 ? area.removeFromLeft(each) : area);
        area.removeFromLeft(segmentGap);
    }
}

WidthKnob::WidthKnob() : juce::Slider(juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox) {}
void WidthKnob::paint(juce::Graphics& g)
{
    // UI13: the fan glides to a new value (reset, another track, undo), however the host set it; a
    // drag stays one to one with the pointer, and off screen the tween lands at once.
    const auto target = static_cast<float>(valueToProportionOfLength(getValue()));
    if (shown.target() != target)
    {
        if (isMouseButtonDown()) shown.jump(target);
        else shown.set(target, motion::base);
    }
    paintWidthKnob(g, getLocalBounds().toFloat(), shown.value(), isEnabled(), isMouseOverOrDragging(), showsFocusRing(*this, true));
}

namespace
{
// Remembers the component the last mouse press landed on, so a focus that click gave is not drawn
// as a keyboard focus ring. A focus move anywhere else (Tab, arrows, a command) forgets it.
struct FocusCause final : juce::MouseListener, juce::FocusChangeListener
{
    juce::Component::SafePointer<juce::Component> pressed;
    int users = 0;
    void mouseDown(const juce::MouseEvent& e) override { pressed = e.originalComponent; }
    void globalFocusChanged(juce::Component* focused) override
    {
        if (focused == nullptr || pressed == nullptr) return;
        if (focused != pressed.getComponent() && !focused->isParentOf(pressed) && !pressed->isParentOf(focused)) pressed = nullptr;
    }
    static FocusCause& get() { static FocusCause instance; return instance; }
};
}
bool showsFocusRing(const juce::Component& c, bool orChild)
{
    if (!c.hasKeyboardFocus(orChild)) return false;
    const auto* pressed = FocusCause::get().pressed.getComponent();
    if (pressed == nullptr) return true;
    return !(pressed == &c || c.isParentOf(pressed) || pressed->isParentOf(&c));
}
LookAndFeel::~LookAndFeel()
{
    removeThemeListener(this);
    auto& cause = FocusCause::get();
    if (--cause.users == 0 && juce::MessageManager::getInstanceWithoutCreating() != nullptr)
    {
        juce::Desktop::getInstance().removeGlobalMouseListener(&cause);
        juce::Desktop::getInstance().removeFocusChangeListener(&cause);
    }
}
LookAndFeel::LookAndFeel()
{
    // Text is never squeezed: what does not fit ends in an ellipsis (TooltipWindow then shows it whole).
    juce::Font::setDefaultMinimumHorizontalScaleFactor(1.0f);
    if (auto& cause = FocusCause::get(); cause.users++ == 0 && juce::MessageManager::getInstanceWithoutCreating() != nullptr)
    {
        juce::Desktop::getInstance().addGlobalMouseListener(&cause);
        juce::Desktop::getInstance().addFocusChangeListener(&cause);
    }
    refreshColours();
    addThemeListener(this, [this](Theme) { refreshColours(); });
}
void LookAndFeel::refreshColours()
{
    const auto onPeacock = foregroundFor(colours::peacock);
    setColourScheme({ colours::background, colours::field, colours::panel, colours::divider,
                      colours::text, colours::secondary, colours::accent, onPeacock, colours::text });
    setColour(juce::ResizableWindow::backgroundColourId, colours::background);
    setColour(juce::Label::textColourId, colours::text);
    setColour(juce::TextButton::buttonColourId, colours::field);
    setColour(juce::TextButton::buttonOnColourId, colours::peacock);
    setColour(juce::TextButton::textColourOffId, colours::text);
    setColour(juce::TextButton::textColourOnId, onPeacock);
    setColour(juce::ToggleButton::textColourId, colours::text);
    setColour(juce::ToggleButton::tickColourId, colours::accent);
    setColour(juce::ToggleButton::tickDisabledColourId, colours::disabled);
    setColour(juce::ComboBox::backgroundColourId, colours::field);
    setColour(juce::ComboBox::textColourId, colours::text);
    setColour(juce::ComboBox::arrowColourId, colours::secondary);
    setColour(juce::ComboBox::outlineColourId, colours::controlEdge);
    setColour(juce::PopupMenu::backgroundColourId, juce::Colours::transparentBlack);
    setColour(juce::PopupMenu::textColourId, colours::text);
    setColour(juce::PopupMenu::headerTextColourId, colours::secondary);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, colours::peacock);
    setColour(juce::PopupMenu::highlightedTextColourId, onPeacock);
    setColour(juce::ListBox::backgroundColourId, colours::canvas);
    setColour(juce::ListBox::textColourId, colours::text);
    setColour(juce::TextEditor::backgroundColourId, colours::field);
    setColour(juce::TextEditor::textColourId, colours::text);
    setColour(juce::TextEditor::outlineColourId, colours::controlEdge);
    setColour(juce::TextEditor::focusedOutlineColourId, colours::accent);
    setColour(juce::TextEditor::highlightColourId, colours::peacock);
    setColour(juce::TextEditor::highlightedTextColourId, onPeacock);
    setColour(juce::Slider::textBoxTextColourId, colours::text);
    setColour(juce::Slider::textBoxBackgroundColourId, colours::field);
    // A value box is a flat field (drawLabel): no outline of its own, the edge comes on hover.
    setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour(juce::TooltipWindow::backgroundColourId, colours::panel);
    setColour(juce::TooltipWindow::textColourId, colours::text);
    setColour(juce::TableHeaderComponent::backgroundColourId, colours::panel);
    setColour(juce::TableHeaderComponent::textColourId, colours::text);
    setColour(juce::AlertWindow::backgroundColourId, colours::panel);
    setColour(juce::AlertWindow::textColourId, colours::text);
    setColour(juce::AlertWindow::outlineColourId, colours::divider);
    setColour(juce::ProgressBar::backgroundColourId, colours::field);
    setColour(juce::ProgressBar::foregroundColourId, colours::peacock);
}
juce::String TooltipWindow::getTipFor(juce::Component& component)
{
    if (auto tip = juce::TooltipWindow::getTipFor(component); tip.isNotEmpty()) return tip;
    juce::String text;
    int room = component.getWidth() - 8;
    if (auto* button = dynamic_cast<juce::TextButton*>(&component)) text = button->getButtonText();
    else if (auto* label = dynamic_cast<juce::Label*>(&component))
    { text = label->getText(); room = label->getBorderSize().subtractedFrom(label->getLocalBounds()).getWidth(); }
    return juce::GlyphArrangement::getStringWidth(font(), text) > (float) room ? text : juce::String();
}
juce::Typeface::Ptr LookAndFeel::getTypefaceForFont(const juce::Font& f)
{
    if (f.getTypefaceName() != juce::Font::getDefaultSansSerifFontName()) return juce::LookAndFeel_V4::getTypefaceForFont(f);
    static const auto regular = juce::Typeface::findSystemTypeface();
    if (regular == nullptr) return juce::LookAndFeel_V4::getTypefaceForFont(f);
    if (!f.isBold()) return regular;
    // The system font is variable: bold is its 700 weight, cloned once (the regular face when it has no weight axis).
    static const auto bold = [] {
        const juce::FontVariableSetting weight { juce::FontFeatureTag { "wght" }, 700.0f };
        auto face = regular->cloneWithVariableSettings({ &weight, 1 });
        return face != nullptr ? face : regular;
    }();
    return bold;
}
namespace
{
constexpr int menuChevronSlot = 14, menuChevronGap = 1;
juce::String menuMark() { return juce::String::fromUTF8("\xe2\x96\xbe"); }
}
int menuCaptionWidth(const juce::Font& font, const juce::String& text)
{
    const bool menu = text.endsWith(menuMark());
    const auto body = menu ? text.dropLastCharacters(1).trimEnd() : text;
    return juce::roundToInt(std::ceil(juce::GlyphArrangement::getStringWidth(font, body))) + (menu ? menuChevronSlot + menuChevronGap : 0);
}
void drawMenuCaption(juce::Graphics& g, const juce::String& text, juce::Rectangle<int> area, juce::Justification justification, juce::Colour colour)
{
    g.setColour(colour);
    if (!text.endsWith(menuMark())) { g.drawFittedText(text, area, justification, 1, 1.0f); return; }
    // A little slack: the fitted text must not round itself into an ellipsis.
    const int width = juce::jmin(area.getWidth(), menuCaptionWidth(g.getCurrentFont(), text) + 2);
    auto group = justification.appliedToRectangle(juce::Rectangle<int>(width, area.getHeight()), area);
    const auto chevron = group.removeFromRight(menuChevronSlot);
    group.removeFromRight(menuChevronGap);
    g.drawFittedText(text.dropLastCharacters(1).trimEnd(), group, juce::Justification::centredLeft, 1, 1.0f);
    drawDisclosure(g, chevron.toFloat(), true, colour);
}
juce::Font LookAndFeel::getTextButtonFont(juce::TextButton&, int) { return font(); }
juce::Font LookAndFeel::getComboBoxFont(juce::ComboBox&) { return font(); }
void paintControlEdge(juce::Graphics& g, juce::Rectangle<int> b, bool enabled)
{
    g.setColour(enabled ? colours::controlEdge : colours::divider);
    g.drawRoundedRectangle(b.toFloat().reduced(0.5f), metrics::controlRadius, 1.0f);
}
juce::Rectangle<int> controlBody(juce::Rectangle<int> bounds)
{
    // Retain the shared optical baseline and full hit area.
    return bounds.getHeight() > 8 ? bounds.withTrimmedBottom(2) : bounds;
}
juce::Rectangle<int> captionBody(juce::Rectangle<int> bounds)
{
    return controlBody(bounds);
}
void paintControlBody(juce::Graphics& g, juce::Rectangle<int> bounds, juce::Colour fill, bool enabled, bool over, bool lit)
{
    if (bounds.isEmpty()) return;
    const auto body = controlBody(bounds);
    const auto b = body.toFloat();
    if (!enabled)
    {
        g.setColour(colours::panel); g.fillRoundedRectangle(b, metrics::controlRadius);
        paintControlEdge(g, body, false);
        return;
    }
    g.setColour(fill);
    g.fillRoundedRectangle(b, metrics::controlRadius);
    if (over && !lit) paintControlEdge(g, body, true);
}
void LookAndFeel::drawLabel(juce::Graphics& g, juce::Label& label)
{
    // An editable value on a field fill is a flat control on the shared body height, unless it
    // set its own outline; every other label is JUCE's.
    if (label.findColour(juce::Label::backgroundColourId) != colours::field || label.isBeingEdited()
        || !label.findColour(juce::Label::outlineColourId).isTransparent())
    { juce::LookAndFeel_V4::drawLabel(g, label); return; }
    const auto body = controlBody(label.getLocalBounds());
    paintControlBody(g, label.getLocalBounds(), colours::field, label.isEnabled(), label.isMouseOver(true));
    const auto alpha = label.isEnabled() ? 1.0f : 0.5f;
    g.setColour(label.findColour(juce::Label::textColourId).withMultipliedAlpha(alpha));
    g.setFont(getLabelFont(label));
    const auto text = getLabelBorderSize(label).subtractedFrom(body);
    g.drawFittedText(label.getText(), text, label.getJustificationType(),
                     juce::jmax(1, (int) ((float) text.getHeight() / g.getCurrentFont().getHeight())), label.getMinimumHorizontalScale());
}
void LookAndFeel::fillTextEditorBackground(juce::Graphics& g, int w, int h, juce::TextEditor& editor)
{
    const auto fill = editor.findColour(juce::TextEditor::backgroundColourId);
    if (fill != colours::field) { juce::LookAndFeel_V4::fillTextEditorBackground(g, w, h, editor); return; }
    paintControlBody(g, { w, h }, fill, editor.isEnabled(), false);
}
void LookAndFeel::drawTextEditorOutline(juce::Graphics& g, int w, int h, juce::TextEditor& editor)
{
    if (editor.findColour(juce::TextEditor::backgroundColourId) != colours::field)
    { juce::LookAndFeel_V4::drawTextEditorOutline(g, w, h, editor); return; }
    if (!editor.isEnabled()) return;
    const auto body = controlBody({ w, h });
    if (editor.hasKeyboardFocus(true) && !editor.isReadOnly())
    { g.setColour(editor.findColour(juce::TextEditor::focusedOutlineColourId)); g.drawRoundedRectangle(body.toFloat().reduced(0.5f), metrics::controlRadius, 1); }
    else if (editor.isMouseOver(true)) paintControlEdge(g, body, true);
}
void LookAndFeel::positionComboBoxText(juce::ComboBox& box, juce::Label& label)
{
    // The text centres on the flat body, which is 2 px shorter than the box.
    label.setBounds(1, 0, box.getWidth() - 26, controlBody(box.getLocalBounds()).getHeight());
    label.setFont(getComboBoxFont(box));
}
void LookAndFeel::drawButtonBackground(juce::Graphics& g, juce::Button& b, const juce::Colour& base, bool over, bool down)
{
    // UI13: rest, hover, pressed and lit fade into each other (`fast`); a press lands at once.
    const float lit = motion::shown(b, motion::State::lit, b.getToggleState());
    const float hover = motion::shown(b, motion::State::hover, over && !down);
    const float press = motion::shown(b, motion::State::press, down);
    auto c = base.isTransparent() && lit > 0.0f ? b.findColour(juce::TextButton::buttonOnColourId).withMultipliedAlpha(lit)
                                                : base.interpolatedWith(b.findColour(juce::TextButton::buttonOnColourId), lit);
    c = c.interpolatedWith(c.brighter(0.10f), hover).interpolatedWith(c.darker(0.12f), press);
    if (!base.isTransparent())
    {
        paintControlBody(g, b.getLocalBounds(), c, b.isEnabled(), over, b.getToggleState() || down);
    }
    else if (lit > 0.0f && b.isEnabled())
    {
        // A transparent button (a segment inside its recessed track) fills its bounds when lit.
        g.setColour(c); g.fillRoundedRectangle(b.getLocalBounds().toFloat(), metrics::controlRadius);
    }
    if (static_cast<bool>(b.getProperties()["composerSidechain"]))
    { g.setColour(colours::sidechain); g.drawRoundedRectangle(b.getLocalBounds().toFloat().reduced(1.0f), metrics::controlRadius, 1.5f); }
    if (static_cast<bool>(b.getProperties()["composerQuarantine"]))
    { g.setColour(colours::danger); g.drawRoundedRectangle(controlBody(b.getLocalBounds()).toFloat().reduced(0.75f), metrics::controlRadius, 1.5f); }
    // UI13: the keyboard focus ring fades in.
    if (const float ring = motion::shown(b, motion::State::focus, showsFocusRing(b)); ring > 0.0f)
    { g.setColour(colours::accent.withMultipliedAlpha(ring)); g.drawRoundedRectangle(controlBody(b.getLocalBounds()).toFloat().reduced(0.5f), metrics::controlRadius, 1); }
}
void setQuarantineMark(juce::Button& b, bool on)
{
    if (static_cast<bool>(b.getProperties()["composerQuarantine"]) == on) return;
    b.getProperties().set("composerQuarantine", on);
    b.repaint();
}
void setAraTag(juce::Button& b, AraTag tag)
{
    if (araTag(b) == tag) return;
    b.getProperties().set("composerAraTag", static_cast<int>(tag));
    b.repaint();
}
AraTag araTag(const juce::Button& b) { return static_cast<AraTag>(static_cast<int>(b.getProperties()["composerAraTag"])); }
void setSidechainOutline(juce::Button& b, bool on)
{
    if (static_cast<bool>(b.getProperties()["composerSidechain"]) == on) return;
    b.getProperties().set("composerSidechain", on);
    b.repaint();
}
void LookAndFeel::drawButtonText(juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    // A control hosted inside the button (D60's MONITOR glyph) keeps the caption clear of it.
    auto r = !b.findColour(juce::TextButton::buttonColourId).isTransparent() ? captionBody(b.getLocalBounds())
                                                                              : b.getLocalBounds();
    for (auto* child : b.getChildren()) if (child->isVisible()) r.setRight(juce::jmin(r.getRight(), child->getX()));
    // A host colour set on the button itself wins (a bypassed slot's disabled label, a mode's word,
    // an unlit segment's secondary); otherwise the label is text, or follows a lit fill's luminance
    // (dark on accent, light on peacock) so it never drops under 4.5:1.
    const auto id = b.getToggleState() ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId;
    const auto fillColour = b.findColour(juce::TextButton::buttonColourId);
    const bool customOpaqueFill = !b.getToggleState() && b.isColourSpecified(juce::TextButton::buttonColourId)
                               && !fillColour.isTransparent() && fillColour != colours::field;
    const auto ink = !b.isEnabled() ? colours::disabled : b.isColourSpecified(id) ? b.findColour(id)
                   : b.getToggleState() ? foregroundFor(b.findColour(juce::TextButton::buttonOnColourId))
                   : customOpaqueFill ? foregroundFor(fillColour) : colours::text;
    g.setFont(font());
    if (const auto tag = araTag(b); tag != AraTag::none)
    {
        // D123: the tag at the caption's left; an empty slot's "+" stays centred on the whole slot.
        const bool held = static_cast<bool>(b.getProperties()["composerQuarantine"]);
        const auto tagFont = font(metrics::small).boldened();
        const int tagWidth = juce::roundToInt(juce::GlyphArrangement::getStringWidth(tagFont, "ARA")) + 6;
        const auto chip = juce::Rectangle<int>(r.getX() + 3, r.getCentreY() - 6, tagWidth, 12);
        const auto chipFill = held ? colours::danger : tag == AraTag::loaded && b.isEnabled() ? colours::accent : colours::divider;
        g.setColour(chipFill);
        g.fillRoundedRectangle(chip.toFloat(), 2.0f);
        g.setColour(held || (tag == AraTag::loaded && b.isEnabled()) ? foregroundFor(chipFill) : colours::secondary);
        g.setFont(tagFont);
        g.drawText("ARA", chip, juce::Justification::centred, false);
        g.setFont(font());
        if (tag == AraTag::empty && !held)
        {
            g.setColour(ink);
            g.drawFittedText(b.getButtonText(), r.reduced(2, 0), juce::Justification::centred, 1);
            return;
        }
        auto label = r.withLeft(chip.getRight() + 4).withTrimmedRight(2);
        if (held)
        {
            const int side = juce::jlimit(8, 12, r.getHeight() - 6);
            drawIcon(g, Icon::warning, label.removeFromLeft(side).withSizeKeepingCentre(side, side).toFloat(), colours::danger);
            label.removeFromLeft(3);
        }
        g.setColour(held ? colours::danger : ink);
        g.drawFittedText(b.getButtonText(), label, juce::Justification::centredLeft, 1);
        return;
    }
    if (static_cast<bool>(b.getProperties()["composerQuarantine"]))
    {
        // D88: glyph and label read as one centred group, both in danger.
        const int side = juce::jlimit(8, 12, r.getHeight() - 6), gap = 4;
        const auto area = r.reduced(4, 0);
        const int label = juce::jmin(area.getWidth() - side - gap, juce::roundToInt(juce::GlyphArrangement::getStringWidth(font(), b.getButtonText())) + 1);
        auto group = area.withSizeKeepingCentre(side + gap + juce::jmax(0, label), area.getHeight());
        drawIcon(g, Icon::warning, group.removeFromLeft(side).withSizeKeepingCentre(side, side).toFloat(), colours::danger);
        group.removeFromLeft(gap);
        g.setColour(colours::danger);
        g.drawFittedText(b.getButtonText(), group, juce::Justification::centredLeft, 1, 1.0f);
        return;
    }
    drawMenuCaption(g, b.getButtonText(), r.reduced(4, 0), juce::Justification::centred, ink);
}
void paintCheckbox(juce::Graphics& g, juce::Rectangle<float> area, bool ticked, bool enabled, float hover)
{
    const auto box = area.reduced(1);
    g.setColour(colours::controlEdge.interpolatedWith(colours::secondary, hover));
    g.drawRoundedRectangle(box, 2, 1);
    if (!ticked) return;
    juce::Path p; p.startNewSubPath(box.getX() + 3, box.getCentreY());
    p.lineTo(box.getCentreX() - 1, box.getBottom() - 3); p.lineTo(box.getRight() - 2, box.getY() + 3);
    g.setColour(enabled ? colours::accent : colours::disabled); g.strokePath(p, juce::PathStrokeType(2));
}
void LookAndFeel::drawToggleButton(juce::Graphics& g, juce::ToggleButton& b, bool over, bool)
{
    auto r = b.getLocalBounds(); const auto side = juce::jmin(16, r.getHeight());
    paintCheckbox(g, r.removeFromLeft(side).withSizeKeepingCentre(side, side).toFloat(), b.getToggleState(), b.isEnabled(),
                  motion::shown(b, motion::State::hover, over));
    g.setFont(font()); g.setColour(b.isEnabled() ? colours::text : colours::disabled);
    g.drawFittedText(b.getButtonText(), r.reduced(5, 0), juce::Justification::centredLeft, 1);
    if (showsFocusRing(b)) { g.setColour(colours::accent); g.drawRoundedRectangle(controlBody(b.getLocalBounds()).toFloat().reduced(0.5f), metrics::controlRadius, 1); }
}
void LookAndFeel::drawComboBox(juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& b)
{
    paintControlBody(g, { w, h }, b.findColour(juce::ComboBox::backgroundColourId), b.isEnabled(), b.isMouseOver(true));
    if (showsFocusRing(b, true)) { g.setColour(colours::accent); g.drawRoundedRectangle(controlBody({ w, h }).toFloat().reduced(0.5f), metrics::controlRadius, 1); }
    const auto body = controlBody({ w, h });
    drawDisclosure(g, { (float) w - 22, body.getCentreY() - 8.0f, 16, 16 }, true, b.isEnabled() ? colours::secondary : colours::disabled);
}
void LookAndFeel::drawLinearSlider(juce::Graphics& g, int x, int y, int w, int h, float pos,
    float lo, float hi, juce::Slider::SliderStyle style, juce::Slider& s)
{
    if (style != juce::Slider::LinearVertical && style != juce::Slider::LinearHorizontal)
    {
        juce::LookAndFeel_V4::drawLinearSlider(g, x, y, w, h, pos, lo, hi, style, s); return;
    }
    if (w <= 0 || h <= 0) return;
    if (style == juce::Slider::LinearHorizontal && static_cast<bool>(s.getProperties()["composerValueSlider"]))
    {
        // D102 value slider: groove, peacock fill from its origin, flat round cap.
        const juce::Rectangle<float> slot((float) x, y + h * 0.5f - 3, (float) w, 6);
        g.setColour(colours::field);
        g.fillRoundedRectangle(slot, 3);
        g.setColour(colours::divider);
        g.drawRoundedRectangle(slot.reduced(0.5f), 3, 1.0f);
        const auto at = juce::jlimit((float) x, (float) (x + w), std::isfinite(pos) ? pos : (float) x);
        const bool bipolar = static_cast<bool>(s.getProperties()["composerBipolar"]);
        const auto origin = bipolar ? (float) x + (float) w * (float) s.valueToProportionOfLength(0.0) : (float) x;
        g.setColour(s.isEnabled() ? colours::peacock : colours::divider);
        g.fillRoundedRectangle(juce::Rectangle<float>(std::min(origin, at), slot.getY() + 1, std::abs(at - origin), slot.getHeight() - 2), 2);
        const auto cap = juce::Rectangle<float>(at - 6, y + h * 0.5f - 6, 12, 12);
        g.setColour(s.isEnabled() ? colours::accent : colours::disabled);
        g.fillEllipse(cap);
        if (showsFocusRing(s, true)) { g.setColour(colours::accent); g.drawEllipse(cap.expanded(1.5f), 1); }
        return;
    }
    const auto vertical = style == juce::Slider::LinearVertical;
    const juce::Rectangle<float> slot = vertical ? juce::Rectangle<float>(x + w * 0.5f - 3, (float) y, 6, (float) h)
                                                : juce::Rectangle<float>((float) x, y + h * 0.5f - 3, (float) w, 6);
    // The travel must read on both the window surface and a panel, which are different tones, so
    // the groove is a field fill inside a divider rim rather than a fill alone.
    g.setColour(colours::field);
    g.fillRoundedRectangle(slot, 3);
    g.setColour(colours::divider);
    g.drawRoundedRectangle(slot.reduced(0.5f), 3, 1.0f);
    const auto safePos = std::isfinite(pos) ? pos : (float) (vertical ? y + h : x);
    // A vertical fader cap is a flat block, sized to the travel inset of getSliderThumbRadius.
    auto thumb = vertical ? juce::Rectangle<float>(x + w * 0.5f - 11, juce::jlimit((float) y, (float) (y + h), safePos) - 20, 22, 40)
                          : juce::Rectangle<float>(juce::jlimit((float) x, (float) (x + w), safePos) - 13, y + h * 0.5f - 10, 26, 20);
    const auto fill = !s.isEnabled() ? colours::disabled
                    : s.isColourSpecified(juce::Slider::thumbColourId) ? s.findColour(juce::Slider::thumbColourId)
                    : colours::peacock;
    g.setColour(fill);
    g.fillRoundedRectangle(thumb, metrics::controlRadius);
    g.setColour(foregroundFor(fill));
    if (vertical) g.drawHorizontalLine(juce::roundToInt(thumb.getCentreY()), thumb.getX() + 3, thumb.getRight() - 3);
    else g.drawVerticalLine(juce::roundToInt(thumb.getCentreX()), thumb.getY() + 3, thumb.getBottom() - 3);
    if (showsFocusRing(s, true)) { g.setColour(colours::accent); g.drawRoundedRectangle(thumb.expanded(1), metrics::controlRadius, 1); }
}
namespace
{
// Every knob shares one body: a flat disc with room for its value arc.
juce::Rectangle<float> paintKnobBody(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour rim, juce::Colour fill = colours::field)
{
    const auto r = area.reduced(4);
    const auto d = juce::jmin(r.getWidth(), r.getHeight()); if (d <= 0) return {};
    const auto circle = r.withSizeKeepingCentre(d, d);
    g.setColour(fill); g.fillEllipse(circle);
    g.setColour(rim); g.drawEllipse(circle, 1);
    return circle;
}
}
void paintAutomationModeChip(juce::Graphics& g, juce::Rectangle<int> area, AutomationModeLook mode, bool writing, bool enabled, bool over, bool focused)
{
    if (area.isEmpty()) return;
    paintControlBody(g, area, over && enabled ? colours::field.brighter(0.10f) : colours::field, enabled, over);
    const auto caption = captionBody(area);
    area = controlBody(area);
    if (focused) { g.setColour(colours::accent); g.drawRect(area, 1); }
    const auto tone = !enabled ? colours::disabled
                    : mode == AutomationModeLook::read ? colours::secondary
                    : mode == AutomationModeLook::write ? colours::danger : colours::accent;
    const auto word = mode == AutomationModeLook::touch ? "Touch" : mode == AutomationModeLook::latch ? "Latch"
                    : mode == AutomationModeLook::write ? "Write" : "Read";
    auto r = caption.reduced(4, 0);
    // The mode word is ordinary small text (11 px), like every other chip caption.
    g.setFont(font(metrics::small));
    const auto text = juce::String(word) + juce::String::fromUTF8(" \xe2\x96\xbe");
    const int textWidth = menuCaptionWidth(g.getCurrentFont(), text);
    const bool dot = writing && enabled;
    // A little slack: the fitted text must not round itself into an ellipsis.
    const int total = textWidth + 4 + (dot ? 10 : 0);
    if (total < r.getWidth()) r = r.withSizeKeepingCentre(total, r.getHeight());
    if (dot)
    {
        g.setColour(colours::danger);
        g.fillEllipse(r.removeFromLeft(6).withSizeKeepingCentre(6, 6).toFloat());
        r.removeFromLeft(4);
    }
    drawMenuCaption(g, text, r, juce::Justification::centredLeft, tone);
}
void paintWidthKnob(juce::Graphics& g, juce::Rectangle<float> area, float width, bool enabled, bool hot, bool focused)
{
    const auto circle = paintKnobBody(g, area, focused || hot ? colours::accent : colours::divider);
    if (circle.isEmpty()) return;
    // The stereo image as a fan of sound rising from below the centre: closed to one upright ray at
    // mono, open to 60 degrees each side at full width, with two wavefronts across it. No pointer: the
    // fan itself is the value.
    const auto w = std::isfinite(width) ? juce::jlimit(0.0f, 1.0f, width) : 1.0f;
    const auto half = w * 1.05f;
    const auto d = circle.getWidth();
    const auto c = circle.getCentre().translated(0, d * 0.24f);
    const auto reach = d * 0.56f;
    const auto tone = enabled ? colours::accent.brighter(hot ? 0.15f : 0.0f) : colours::disabled;
    if (half > 0.01f)
    {
        juce::Path fan;
        fan.startNewSubPath(c);
        fan.addCentredArc(c.x, c.y, reach, reach, 0.0f, -half, half);
        fan.closeSubPath();
        g.setColour(tone.withAlpha(0.32f));
        g.fillPath(fan);
        for (const auto wave : { 0.5f, 0.8f })
        {
            juce::Path arc;
            arc.addCentredArc(c.x, c.y, reach * wave, reach * wave, 0.0f, -half, half, true);
            g.setColour(tone.withAlpha(0.55f));
            g.strokePath(arc, juce::PathStrokeType(1.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    }
    // The two edge rays are left and right; at mono they meet in a single line.
    g.setColour(tone);
    for (const auto side : { -1.0f, 1.0f })
    {
        const auto tip = c.getPointOnCircumference(reach, side * half);
        g.drawLine({ c, tip }, 1.5f);
        g.fillEllipse(juce::Rectangle<float>(3.0f, 3.0f).withCentre(tip));
    }
}
juce::Button* LookAndFeel::createSliderButton(juce::Slider&, bool isIncrement) { return new StepButton(isIncrement); }
void LookAndFeel::drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h, float value, float start, float end, juce::Slider& s)
{
    // A knob on a `field` surface (a rack node) asks for the darker `panel` body through its fill colour.
    const auto circle = paintKnobBody(g, juce::Rectangle<int>(x, y, w, h).toFloat(),
                                      showsFocusRing(s, true) ? colours::accent : s.isMouseOverOrDragging() ? colours::controlEdge : colours::divider,
                                      s.isColourSpecified(juce::Slider::rotarySliderFillColourId) ? s.findColour(juce::Slider::rotarySliderFillColourId) : colours::field);
    if (circle.isEmpty()) return;
    const auto d = circle.getWidth();
    const auto v = std::isfinite(value) ? juce::jlimit(0.0f, 1.0f, value) : 0.5f;
    const auto angle = start + (end - start) * v;
    const auto origin = s.getMinimum() < 0 && s.getMaximum() > 0
                      ? start + (end - start) * (float) s.valueToProportionOfLength(0) : start;
    if (angle != origin && s.isEnabled())
    {
        juce::Path arc;
        arc.addCentredArc(circle.getCentreX(), circle.getCentreY(), d * 0.5f, d * 0.5f, 0,
                          std::min(origin, angle), std::max(origin, angle), true);
        g.setColour(colours::accent);
        g.strokePath(arc, juce::PathStrokeType(2.0f));
    }
    const auto c = circle.getCentre(); const auto radius = d * 0.38f;
    g.setColour(s.isEnabled() ? colours::text : colours::disabled);
    g.drawLine(c.x, c.y, c.x + std::sin(angle) * radius, c.y - std::cos(angle) * radius, 1.5f);
}
juce::Font LookAndFeel::getMenuBarFont(juce::MenuBarComponent&, int, const juce::String&) { return font(); }
void LookAndFeel::drawMenuBarBackground(juce::Graphics& g, int width, int height, bool,
                                       juce::MenuBarComponent&)
{
    // The menu row belongs to the window surface: one flat band and one divider, no gradient.
    g.setColour(colours::background);
    g.fillRect(0, 0, width, height);
}
void LookAndFeel::drawMenuBarItem(juce::Graphics& g, int width, int height, int, const juce::String& itemText,
                                 bool isMouseOverItem, bool isMenuOpen, bool, juce::MenuBarComponent& bar)
{
    const auto r = juce::Rectangle<float>(0, 1, (float) width, (float) height - 2).reduced(1.0f, 0.0f);
    if (isMenuOpen) { g.setColour(colours::peacock); g.fillRoundedRectangle(r, 2.0f); }
    else if (isMouseOverItem && bar.isEnabled()) { g.setColour(colours::field); g.fillRoundedRectangle(r, 2.0f); }
    g.setColour(bar.isEnabled() ? (isMenuOpen ? foregroundFor(colours::peacock) : isMouseOverItem ? colours::text : colours::secondary) : colours::disabled);
    g.setFont(font());
    g.drawFittedText(itemText, 0, 0, width, height, juce::Justification::centred, 1);
}
namespace
{
constexpr int menuRow = 26, menuHeader = 22, menuSeparator = 9, menuPad = 6, menuTick = 16, menuArrow = 12;
}
bool isDestructiveMenuLabel(const juce::String& text)
{
    for (const auto* verb : { "Delete", "Remove", "Clear" })
        if (text.startsWith(verb) && (text.length() == juce::String(verb).length()
                                      || !juce::CharacterFunctions::isLetter(text[juce::String(verb).length()])))
            return true;
    return false;
}
juce::Font LookAndFeel::getPopupMenuFont() { return font(metrics::heading); }
void LookAndFeel::drawCallOutBoxBackground(juce::CallOutBox&, juce::Graphics& g, const juce::Path& path, juce::Image&)
{
    const bool light = isLightTheme();
    juce::DropShadow(juce::Colours::black.withAlpha(light ? 0.18f : 0.45f), 14, { 0, 4 }).drawForPath(g, path);
    // Dark themes keep `panel`: any lift reaches `field` and hides the controls inside.
    g.setColour(light ? colours::panel.interpolatedWith(juce::Colours::white, 0.65f) : colours::panel);
    g.fillPath(path);
    g.setColour(colours::text.withAlpha(light ? 0.26f : 0.22f));
    g.strokePath(path, juce::PathStrokeType(1.25f));
}
int LookAndFeel::getPopupMenuBorderSize() { return 4; }
void LookAndFeel::drawAlertBox(juce::Graphics& g, juce::AlertWindow& alert,
                               const juce::Rectangle<int>& textArea, juce::TextLayout& textLayout)
{
    // Match style::Dialog: sharp panel fill, 1 px divider border, no JUCE info/warning circle icon.
    const auto bounds = alert.getLocalBounds();
    g.setColour(colours::panel);
    g.fillRect(bounds);
    g.setColour(colours::divider);
    g.drawRect(bounds, 1);

    g.setColour(colours::text);
    textLayout.draw(g, textArea.toFloat());
}
juce::Font LookAndFeel::getAlertWindowTitleFont() { return font(metrics::heading).boldened(); }
juce::Font LookAndFeel::getAlertWindowMessageFont() { return font(metrics::body); }
juce::Font LookAndFeel::getAlertWindowFont() { return font(metrics::body); }
int LookAndFeel::getAlertWindowButtonHeight() { return metrics::controlHeight + 2; }
juce::Array<int> LookAndFeel::getWidthsForTextButtons(juce::AlertWindow&, const juce::Array<juce::TextButton*>& buttons)
{
    juce::Array<int> widths;
    const auto f = font(metrics::body);
    for (int i = 0; i < buttons.size(); ++i)
    {
        auto* b = buttons[i];
        if (i == 0 && b != nullptr)
        {
            b->setColour(juce::TextButton::buttonColourId, colours::peacock);
            b->setColour(juce::TextButton::textColourOffId, foregroundFor(colours::peacock));
        }
        const int w = b != nullptr ? juce::GlyphArrangement::getStringWidthInt(f, b->getButtonText()) + 24 : 76;
        widths.add(std::max(76, w));
    }
    return widths;
}
void LookAndFeel::drawProgressBar(juce::Graphics& g, juce::ProgressBar&, int width, int height,
                                  double progress, const juce::String& textToShow)
{
    const auto bounds = juce::Rectangle<int>(width, height).toFloat();
    g.setColour(colours::field);
    g.fillRoundedRectangle(bounds, metrics::controlRadius);
    if (progress >= 0.0 && progress <= 1.0)
    {
        const auto fill = bounds.withWidth(bounds.getWidth() * static_cast<float>(progress));
        if (fill.getWidth() > 0.5f)
        {
            g.setColour(colours::peacock);
            g.fillRoundedRectangle(fill, metrics::controlRadius);
        }
    }
    else
    {
        const float stripeW = std::max(36.0f, bounds.getWidth() * 0.28f);
        const float phase = static_cast<float>(std::fmod(juce::Time::getMillisecondCounterHiRes() * 0.0008, 1.0));
        const float x = -stripeW + phase * (bounds.getWidth() + stripeW);
        const juce::Graphics::ScopedSaveState saved(g);
        g.reduceClipRegion(bounds.toNearestInt());
        g.setColour(colours::peacock);
        g.fillRoundedRectangle({ x, bounds.getY(), stripeW, bounds.getHeight() }, metrics::controlRadius);
    }
    g.setColour(colours::divider);
    g.drawRoundedRectangle(bounds.reduced(0.5f), metrics::controlRadius, 1.0f);
    if (textToShow.isNotEmpty())
    {
        g.setColour(colours::text);
        g.setFont(font(metrics::small));
        g.drawText(textToShow, bounds.toNearestInt().reduced(6, 0), juce::Justification::centred, true);
    }
}
void LookAndFeel::preparePopupMenuWindow(juce::Component& window) { motion::fadeIn(window); }
void LookAndFeel::drawPopupMenuBackground(juce::Graphics& g, int width, int height)
{
    const auto bounds = juce::Rectangle<int>(width, height).toFloat();
    const float radius = juce::Desktop::canUseSemiTransparentWindows() ? 8.0f : 0.0f;
    g.setColour(colours::panel);
    g.fillRoundedRectangle(bounds, radius);
    g.setColour(colours::divider);
    g.drawRoundedRectangle(bounds.reduced(0.5f), radius, 1);
}
void LookAndFeel::getIdealPopupMenuItemSize(const juce::String& text, bool isSeparator, int, int& idealWidth, int& idealHeight)
{
    idealHeight = isSeparator ? menuSeparator : menuRow;
    idealWidth = isSeparator ? 50 : juce::GlyphArrangement::getStringWidthInt(getPopupMenuFont(), text) + menuPad + menuTick + menuArrow + 10;
}
void LookAndFeel::getIdealPopupMenuSectionHeaderSizeWithOptions(const juce::String& text, int, int& idealWidth, int& idealHeight,
                                                                 const juce::PopupMenu::Options&)
{
    idealHeight = menuHeader;
    idealWidth = juce::GlyphArrangement::getStringWidthInt(font(metrics::small).boldened(), text) + menuPad * 2;
}
void LookAndFeel::drawPopupMenuItem(juce::Graphics& g, const juce::Rectangle<int>& area, bool isSeparator, bool isActive,
                                    bool isHighlighted, bool isTicked, bool hasSubMenu, const juce::String& text,
                                    const juce::String& shortcutKeyText, const juce::Drawable* icon, const juce::Colour* textColour)
{
    if (isSeparator)
    {
        g.setColour(colours::divider);
        g.fillRect(area.getX(), area.getCentreY(), area.getWidth(), 1);
        return;
    }
    const bool hot = isHighlighted && isActive;
    if (hot) { g.setColour(colours::peacock); g.fillRoundedRectangle(area.toFloat(), 2.0f); }
    // Highlighted text stays `text`: danger on peacock would not reach the contrast floor.
    const auto own = textColour != nullptr ? *textColour : isDestructiveMenuLabel(text) ? colours::danger : colours::text;
    const auto onHighlight = foregroundFor(colours::peacock);
    const auto ink = !isActive ? colours::disabled : hot ? onHighlight : own;
    const auto quiet = !isActive ? colours::disabled : hot ? onHighlight : colours::secondary;
    auto r = area.withTrimmedLeft(menuPad);
    const auto tick = r.removeFromLeft(menuTick).toFloat();
    if (icon != nullptr) icon->drawWithin(g, tick.withSizeKeepingCentre(12, 12), juce::RectanglePlacement::centred, isActive ? 1.0f : 0.5f);
    else if (isTicked)
    {
        juce::Path p;
        p.startNewSubPath(tick.getX() + 2, tick.getCentreY());
        p.lineTo(tick.getX() + 5, tick.getCentreY() + 3);
        p.lineTo(tick.getX() + 10, tick.getCentreY() - 4);
        g.setColour(ink);
        g.strokePath(p, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    const auto arrow = r.removeFromRight(menuArrow).toFloat();
    if (hasSubMenu)
    {
        // A small solid ▸, 4 × 6 pixels.
        juce::Path p;
        p.addTriangle(arrow.getX() + 2, arrow.getCentreY() - 3, arrow.getX() + 2, arrow.getCentreY() + 3,
                      arrow.getX() + 6, arrow.getCentreY());
        g.setColour(quiet);
        g.fillPath(p);
    }
    r.removeFromRight(2);
    if (shortcutKeyText.isNotEmpty())
    {
        g.setFont(font(metrics::body));
        g.setColour(quiet);
        g.drawText(shortcutKeyText, r, juce::Justification::centredRight, false);
        r.removeFromRight(juce::GlyphArrangement::getStringWidthInt(font(metrics::body), shortcutKeyText) + 12);
    }
    g.setFont(getPopupMenuFont());
    g.setColour(ink);
    g.drawFittedText(text, r, juce::Justification::centredLeft, 1);
}
void LookAndFeel::drawPopupMenuSectionHeader(juce::Graphics& g, const juce::Rectangle<int>& area, const juce::String& name)
{
    g.setFont(font(metrics::small).boldened());
    g.setColour(colours::secondary);
    g.drawFittedText(name, area.withTrimmedLeft(menuPad).withTrimmedBottom(3), juce::Justification::bottomLeft, 1);
}
void LookAndFeel::drawTabButton(juce::TabBarButton& b, juce::Graphics& g, bool over, bool down)
{
    const auto r = b.getActiveArea().toFloat().reduced(0.5f);
    if (r.isEmpty()) return;
    const auto active = b.isFrontTab();
    const float hot = motion::shown(b, motion::State::hover, over || down), lit = motion::shown(b, motion::State::lit, active);
    g.setColour(colours::panel.interpolatedWith(colours::field, hot).interpolatedWith(colours::peacock, lit));
    g.fillRoundedRectangle(r, 2.0f);
    g.setColour(active ? foregroundFor(colours::peacock) : colours::secondary);
    g.setFont(font(metrics::small));
    g.drawFittedText(b.getButtonText(), b.getActiveArea().reduced(6, 0), juce::Justification::centred, 1);
    if (showsFocusRing(b, true))
    { g.setColour(colours::accent); g.drawRoundedRectangle(r, 2.0f, 1.0f); }
}
void LookAndFeel::drawScrollbar(juce::Graphics& g, juce::ScrollBar&, int x, int y, int w, int h,
                               bool vertical, int start, int size, bool over, bool down)
{
    g.setColour((over || down) ? colours::secondary : colours::barLine);
    if (size <= 0) return;
    const int thickness = juce::jlimit(1, 8, (vertical ? w : h) - 4);
    const auto r = vertical ? juce::Rectangle<int>(x + (w - thickness) / 2, start, thickness, size)
                            : juce::Rectangle<int>(start, y + (h - thickness) / 2, size, thickness);
    g.fillRoundedRectangle(r.toFloat(), thickness * 0.5f);
}

WorkspaceRects layoutWorkspace(juce::Rectangle<int> bounds, bool editorOpen)
{
    WorkspaceRects r;
    r.editorOpen = editorOpen;
    if (bounds.isEmpty()) return r;
    auto area = bounds.reduced(metrics::workspacePadding);
    if (area.isEmpty()) return r;
    r.transport = area.removeFromTop(juce::jmin(metrics::transportHeight, area.getHeight()));
    area.removeFromTop(juce::jmin(6, area.getHeight()));
    r.toolbar = area.removeFromTop(juce::jmin(metrics::toolTarget, area.getHeight()));
    area.removeFromTop(juce::jmin(8, area.getHeight()));
    r.status = area.removeFromBottom(juce::jmin(metrics::statusHeight, area.getHeight()));
    area.removeFromBottom(juce::jmin(4, area.getHeight()));
    if (editorOpen && area.getHeight() >= 320)
    {
        const auto wanted = juce::roundToInt((float) area.getHeight() * 0.42f);
        r.editor = area.removeFromBottom(juce::jlimit(160, area.getHeight() - 120, wanted));
        r.divider = area.removeFromBottom(6);
    }
    r.inspectorVisible = bounds.getWidth() >= metrics::minimumWindowWidth;
    if (r.inspectorVisible && area.getWidth() >= 720)
        r.inspector = area.removeFromLeft(juce::jmin(metrics::inspectorWidth, area.getWidth() / 2));
    r.arrangement = area;
    return r;
}

TrackHeaderRects layoutTrackHeader(juce::Rectangle<int> b, int depth)
{
    TrackHeaderRects r;
    if (b.isEmpty()) return r;
    r.stripe = b.withWidth(juce::jmin(metrics::stripe, b.getWidth()));
    r.density = b.getHeight() < 30 ? HeaderDensity::compact : HeaderDensity::full;
    if (b.getWidth() < metrics::minimumHeaderWidth)
    {
        r.compact = true;
        r.overflow = b.withTrimmedLeft(juce::jmax(0, b.getWidth() - 24));
        auto name = b.withTrimmedLeft(8).withTrimmedRight(r.overflow.getWidth());
        const auto inset = juce::jlimit(0, juce::jmax(0, name.getWidth() - 16), juce::jlimit(0, 100, depth) * metrics::nesting);
        r.name = name.withTrimmedLeft(inset).getIntersection(b); return r;
    }
    const auto side = r.density == HeaderDensity::compact ? juce::jmin(16, juce::jmax(0, b.getHeight() - 2))
                                                          : juce::jmin(20, juce::jmax(0, b.getHeight() - 4));
    const auto width = r.density == HeaderDensity::compact ? 16 : 20;
    for (auto [rect, offset] : { std::pair{ &r.mute, 8 }, { &r.solo, 32 }, { &r.record, 56 } })
        *rect = juce::Rectangle<int>(b.getX() + offset, b.getCentreY() - side / 2, width, side).getIntersection(b);
    const auto maxDepth = juce::jmax(0, (b.getWidth() - 112) / metrics::nesting);
    const auto inset = juce::jlimit(0, maxDepth, depth) * metrics::nesting;
    r.name = b.withTrimmedLeft(84 + inset).withTrimmedRight(6); return r;
}
HeaderControls layoutHeaderControls(juce::Rectangle<int> row, int nameLeft, HeaderRowKind kind, const HeaderColumns& columns, int listWidth)
{
    HeaderControls r;
    if (row.isEmpty()) return r;
    r.density = row.getHeight() < 30 ? HeaderDensity::compact : HeaderDensity::full;
    const bool large = row.getHeight() >= 70;
    constexpr int largeTopPadding = 8;
    r.line = large ? row.withTrimmedTop(largeTopPadding).withHeight(22) : row;
    const int decide = listWidth > 0 ? listWidth : row.getWidth();
    const bool roomy = decide >= 480;
    const int gap = roomy ? 4 : 2, pitch = roomy ? 28 : 22;
    struct Column { HeaderSlot slot; int width; bool present; int needs; };
    const std::array<Column, static_cast<size_t>(HeaderSlot::count)> order {{
        { HeaderSlot::solo, pitch, true, 0 },
        { HeaderSlot::mute, pitch, true, 0 },
        { HeaderSlot::freeze, pitch, false, 0 },
        { HeaderSlot::power, pitch, false, 0 },
        { HeaderSlot::monitor, pitch, columns.arm, 0 },
        { HeaderSlot::arm, pitch, columns.arm, 0 },
        { HeaderSlot::notes, pitch, columns.notes && columns.arm, 0 },
        { HeaderSlot::mode, 58, false, 300 },
        { HeaderSlot::automation, 32, columns.automation, 240 },
        { HeaderSlot::takes, 30, columns.takes, 280 },
        { HeaderSlot::macros, 30, false, 400 } }};
    // Which columns the list keeps at this width: whole columns, from the end, until the name fits.
    std::array<int, static_cast<size_t>(HeaderSlot::count)> x {};
    x.fill(-1);
    {
        int left = row.getRight(), budget = decide; // the name's room in the list's widest row
        bool firstPlaced = true;
        for (const auto& c : order)
        {
            if (!c.present) continue;
            if (c.needs > 0 && decide < c.needs) break;
            if (budget - c.width - gap - nameLeft < 72 && c.needs > 0) break;
            left -= c.width + (firstPlaced ? 0 : gap);
            budget -= c.width + (firstPlaced ? 0 : gap);
            firstPlaced = false;
            x[static_cast<size_t>(c.slot)] = left;
        }
        r.nameRight = juce::jmax(nameLeft, left - 4);
    }
    // Keep at least 20 px on every preset, with extra height on wide single-line headers.
    const int targetHeight = juce::jmin(roomy && !large ? metrics::controlHeight : 20, juce::jmax(0, row.getHeight() - 2));
    const int y = r.line.getCentreY() - targetHeight / 2;
    // What each row kind shows inside the shared columns; the others stay empty.
    const auto shows = [kind](HeaderSlot s)
    {
        switch (kind)
        {
            case HeaderRowKind::track:
                return s == HeaderSlot::solo || s == HeaderSlot::mute || s == HeaderSlot::monitor
                    || s == HeaderSlot::arm || s == HeaderSlot::notes || s == HeaderSlot::automation
                    || s == HeaderSlot::takes;
            case HeaderRowKind::routing:
                return s == HeaderSlot::solo || s == HeaderSlot::mute || s == HeaderSlot::automation;
            case HeaderRowKind::folder:
                return s == HeaderSlot::solo || s == HeaderSlot::mute || s == HeaderSlot::automation;
            case HeaderRowKind::master:
                return s == HeaderSlot::mute || s == HeaderSlot::automation;
        }
        return false;
    };
    for (const auto& c : order)
    {
        const auto idx = static_cast<size_t>(c.slot);
        if (x[idx] < 0 || !shows(c.slot)) continue;
        r.slots[idx] = juce::Rectangle<int>(x[idx], y, c.width, targetHeight).getIntersection(row);
    }
    if (kind == HeaderRowKind::master)
    {
        // MONO spans the arm and monitor columns (or sits beside M when the list has no arm column).
        const auto mute = r.slot(HeaderSlot::mute);
        const auto armX = x[static_cast<size_t>(HeaderSlot::arm)];
        const int right = mute.getX() - gap;
        const int left = (columns.arm && armX >= 0) ? armX : right - 44;
        r.mono = juce::Rectangle<int>(left, y, right - left, targetHeight).getIntersection(row);
        r.nameRight = juce::jmin(r.nameRight, r.mono.getX() - 4);
    }
    return r;
}

// Selected track/channel: a 1.5 px accent edge drawn inside the bounds, so touching strips keep two distinct edges.
void paintSelectionEdge(juce::Graphics& g, juce::Rectangle<int> b)
{ g.setColour(colours::accent.withAlpha(0.8f)); g.drawRect(b.toFloat(), 1.5f); }
void paintTrackHeader(juce::Graphics& g, juce::Rectangle<int> b, const juce::String& name,
                      juce::Colour colour, int depth, bool selected)
{
    juce::Graphics::ScopedSaveState state(g); g.reduceClipRegion(b);
    // Selected keeps the panel surface: a field fill would swallow the field-coloured controls on it.
    g.setColour(colours::panel); g.fillRect(b);
    const auto r = layoutTrackHeader(b, depth);
    g.setColour(colour); g.fillRect(r.stripe);
    g.setColour(colours::divider); g.fillRect(b.withY(b.getBottom() - 1).withHeight(1));
    if (selected) paintSelectionEdge(g, b);
    g.setColour(colours::text);
    g.setFont(font(r.density == HeaderDensity::compact ? metrics::small : metrics::heading).boldened());
    g.drawFittedText(name, r.name, juce::Justification::centredLeft, 1);
    if (r.compact) { g.setColour(colours::secondary); g.drawText("...", r.overflow, juce::Justification::centred); }
}
void paintFolderHeader(juce::Graphics& g, juce::Rectangle<int> b, const juce::String& name, bool collapsed)
{
    juce::Graphics::ScopedSaveState state(g); g.reduceClipRegion(b);
    g.setColour(colours::field); g.fillRect(b);
    drawDisclosure(g, { (float) b.getX() + 3, b.getCentreY() - 8.0f, 16, 16 }, !collapsed, colours::secondary);
    drawIcon(g, Icon::folder, { (float) b.getX() + 22, b.getCentreY() - 7.0f, 14, 14 }, colours::secondary);
    g.setColour(colours::text); g.setFont(font(metrics::heading).boldened());
    g.drawFittedText(name, b.withTrimmedLeft(44).withTrimmedRight(4), juce::Justification::centredLeft, 1);
}
std::optional<juce::Rectangle<float>> folderPartBounds(juce::Rectangle<float> area, const FolderPart& p,
    double viewStart, double viewLength, int rows)
{
    if (area.isEmpty() || rows <= 0 || p.childRow < 0 || p.childRow >= rows || !std::isfinite(viewStart)
        || !std::isfinite(viewLength) || viewLength <= 0 || !std::isfinite(viewStart + viewLength)
        || !std::isfinite(p.startBeat) || !std::isfinite(p.lengthBeats) || p.lengthBeats <= 0
        || !std::isfinite(p.startBeat + p.lengthBeats)) return {};
    const auto start = juce::jmax(viewStart, p.startBeat);
    const auto end = juce::jmin(viewStart + viewLength, p.startBeat + p.lengthBeats);
    if (end <= start) return {};
    const auto rowH = area.getHeight() / (float) rows;
    const auto left = area.getX() + (float) ((start - viewStart) / viewLength * area.getWidth());
    const auto right = area.getX() + (float) ((end - viewStart) / viewLength * area.getWidth());
    return juce::Rectangle<float>(left, area.getY() + rowH * p.childRow, juce::jmax(1.0f, right - left),
                                  juce::jmax(0.5f, rowH - 1)).getIntersection(area);
}
void paintFolderPreview(juce::Graphics& g, juce::Rectangle<float> area, std::span<const FolderPart> parts,
    double start, double length, int rows)
{
    juce::Graphics::ScopedSaveState state(g); g.reduceClipRegion(area.getSmallestIntegerContainer());
    for (const auto& part : parts)
        if (const auto r = folderPartBounds(area, part, start, length, rows))
        { g.setColour(part.colour.withMultipliedAlpha(0.75f)); g.fillRect(*r); }
}
void paintVoiceNumber(juce::Graphics& g, juce::Rectangle<float> area, int number, juce::Colour voice, bool outlined, bool picked)
{
    const float corner = std::min(3.0f, area.getHeight() * 0.5f);
    g.setColour(outlined ? colours::canvas : voice);
    g.fillRoundedRectangle(area, corner);
    if (outlined || picked)
    {
        g.setColour(outlined ? voice : colours::text);
        g.drawRoundedRectangle(area.reduced(0.75f), corner, 1.5f);
    }
    g.setColour(outlined ? voice : foregroundFor(voice));
    g.setFont(font(metrics::small).boldened());
    g.drawText(juce::String(number), area, juce::Justification::centred, false);
}
void paintRangeBar(juce::Graphics& g, juce::Rectangle<float> area, bool plays, bool over, bool target, const juce::String& label)
{
    const auto fill = plays ? colours::controlEdge.withAlpha(0.75f) : colours::field.withAlpha(0.6f);
    g.setColour(over || target ? fill.withAlpha(1.0f) : fill);
    g.fillRoundedRectangle(area, metrics::controlRadius);
    if (target)
    {
        g.setColour(colours::accent);
        g.drawRoundedRectangle(area.reduced(0.75f), metrics::controlRadius, 1.5f);
    }
    if (label.isEmpty()) return;
    g.setColour(colours::disabled);
    g.setFont(font(metrics::small));
    g.drawText(label, area.reduced(9.0f, 0.0f), juce::Justification::centredLeft, true);
}
void paintGroupRail(juce::Graphics& g, juce::Rectangle<int> b, juce::Colour c)
{
    if (b.isEmpty()) return;
    const auto rail = b.withWidth(juce::jmin(metrics::railWidth, b.getWidth()));
    g.setColour(c.withMultipliedAlpha(0.85f));
    g.fillRoundedRectangle(rail.toFloat().reduced(0.0f, 1.0f), 1.0f);
}

void paintRangeOverlay(juce::Graphics& g, juce::Rectangle<float> r, bool focused)
{
    if (r.isEmpty()) return;
    g.setColour(colours::accent.withAlpha(focused ? 0.16f : 0.10f));
    g.fillRect(r);
    g.setColour(colours::accent.withAlpha(focused ? 0.55f : 0.35f));
    g.drawRect(r, 1.0f);
}

void paintNote(juce::Graphics& g, juce::Rectangle<float> b, juce::Colour c, bool selected, const juce::String& label)
{
    paintNote(g, b, c, selected ? NoteState::selected : NoteState::normal, label);
}
void paintNote(juce::Graphics& g, juce::Rectangle<float> b, juce::Colour c, NoteState state,
               const juce::String& label)
{
    if (b.isEmpty()) return;
    auto fill = c;
    // Selection keeps the track colour and adds a white outline (composer, 2026-11-13): red belongs to
    // the out-of-scale rows and the danger marks, never to the selection.
    if (state == NoteState::hovered) fill = c.brighter(0.08f);
    else if (state == NoteState::muted) fill = c.withMultipliedAlpha(0.35f);
    else if (state == NoteState::recordingPreview) fill = colours::oxblood.withAlpha(0.9f);
    else if (state == NoteState::ghost) fill = c.withMultipliedAlpha(0.3f);
    g.setColour(fill); g.fillRoundedRectangle(b, (float) metrics::controlRadius);
    const auto fg = foregroundFor(fill);
    if (state == NoteState::recordingPreview)
    {
        g.setColour(colours::danger); g.drawRoundedRectangle(b.reduced(0.5f), metrics::controlRadius, 1);
    }
    else if (state == NoteState::ghost)
    {
        g.setColour(c.withAlpha(0.6f)); g.drawRoundedRectangle(b.reduced(0.5f), metrics::controlRadius, 1);
    }
    else if (state == NoteState::selected || state == NoteState::primary)
    {
        g.setColour(isLightTheme() ? colours::text : colours::capLight);
        g.drawRoundedRectangle(b.reduced(0.75f), metrics::controlRadius, 1.5f);
    }
    if (state == NoteState::primary && b.getWidth() > roll::handleWidth * 3.0f)
    {
        // Resize affordance: only the primary note shows it, at both ends, never a whole selection.
        // It stays between the rounded corners.
        g.setColour(fg);
        g.fillRect(b.withTrimmedRight(b.getWidth() - (float) roll::handleWidth).reduced(0, (float) metrics::controlRadius));
        g.fillRect(b.withTrimmedLeft(b.getWidth() - (float) roll::handleWidth).reduced(0, (float) metrics::controlRadius));
    }
    if (b.getWidth() >= 30 && b.getHeight() >= 14)
    {
        const auto labelAlpha = state == NoteState::muted ? 0.5f
                              : state == NoteState::ghost ? 0.45f : 1.0f;
        g.setColour(fg.withMultipliedAlpha(labelAlpha));
        g.setFont(font(metrics::small));
        // The label clears the primary note's resize handle on every note, so it never shifts on selection.
        g.drawText(label, b.withTrimmedLeft((float) roll::handleWidth + 3.0f).withTrimmedRight(3.0f),
                   juce::Justification::centredLeft);
    }
}
void paintFolderPreview(juce::Graphics& g, juce::Rectangle<float> area, std::span<const FolderPart> parts,
    double start, double length, int rows, int maxRows)
{
    if (maxRows <= 0 || rows <= maxRows) { paintFolderPreview(g, area, parts, start, length, rows); return; }
    juce::Graphics::ScopedSaveState state(g); g.reduceClipRegion(area.getSmallestIntegerContainer());
    for (const auto& part : parts)
    {
        auto band = part;
        band.childRow = juce::jlimit(0, maxRows - 1, part.childRow * maxRows / rows);
        if (const auto r = folderPartBounds(area, band, start, length, maxRows))
        { g.setColour(part.colour.withMultipliedAlpha(0.75f)); g.fillRect(*r); }
    }
}

void paintChannelBackground(juce::Graphics& g, juce::Rectangle<int> b, ChannelRole role, juce::Colour c, bool selected)
{
    // Selected keeps the panel surface: a field fill would swallow the field-coloured controls on it.
    g.setColour(colours::panel); g.fillRect(b);
    const auto tint = role == ChannelRole::fxReturn ? colours::tracks[3] : role == ChannelRole::bus ? colours::tracks[2]
                    : role == ChannelRole::master ? colours::secondary : c;
    // The strip takes its track's identity as the same faint wash the track header uses, never as a
    // coloured edge; a transparent colour leaves the neutral surface. No edge rule either: the strip
    // ends where its surface ends, and the gap behind it separates it from the arrangement.
    if (tint.getAlpha() > 0) { g.setColour(tint.withAlpha(role == ChannelRole::track ? trackWashAlpha : 0.10f)); g.fillRect(b); }
    if (selected) paintSelectionEdge(g, b);
}
void paintLevelMeter(juce::Graphics& g, juce::Rectangle<float> b, float peak)
{
    LevelMeterState state;
    state.peak = peak;
    state.clipped = std::isfinite(peak) && peak >= 0.97f;
    paintLevelMeter(g, b, state);
}
void paintLevelMeter(juce::Graphics& g, juce::Rectangle<float> b, LevelMeterState state)
{
    if (b.isEmpty()) return;
    const auto peak = std::isfinite(state.peak) ? juce::jlimit(0.0f, 1.0f, state.peak) : 0.0f;
    const auto hold = std::isfinite(state.hold) ? juce::jlimit(0.0f, 1.0f, state.hold) : 0.0f;
    g.setColour(colours::background); g.fillRect(b);
    g.setColour(colours::accent);
    g.fillRect(b.withTrimmedTop(b.getHeight() * (1.0f - peak)));
    if (hold > 0.0f)
    {
        g.setColour(colours::text);
        g.fillRect(b.withY(b.getY() + b.getHeight() * (1.0f - hold)).withHeight(1.0f));
    }
    if (state.clipped)
    {
        g.setColour(colours::danger);
        g.fillRect(b.withHeight(2.0f));
    }
}

void paintPerformance(juce::Graphics& g, juce::Rectangle<int> b, std::optional<float> cpu, std::optional<float> disk, int problems)
{
    if (problems > 0)
    {
        auto area = b.removeFromRight(PerformanceReadout::problemsWidth).reduced(4, 0);
        drawIcon(g, Icon::warning, area.removeFromLeft(14).withSizeKeepingCentre(14, 14).toFloat(), colours::danger);
        g.setColour(colours::danger);
        g.setFont(font(metrics::body).boldened());
        g.drawText(problems > 999 ? juce::String("999+") : juce::String(problems), area.withTrimmedLeft(4), juce::Justification::centredLeft);
    }
    g.setFont(font(metrics::small));
    const auto rowHeight = b.getHeight() / 2;
    for (const auto& [name, value] : { std::pair{ "CPU", cpu }, { "Disk", disk } })
    {
        auto row = b.removeFromTop(rowHeight);
        const bool valid = value && std::isfinite(*value);
        const auto fraction = valid ? juce::jlimit(0.0f, 1.0f, *value) : 0.0f;
        g.setColour(colours::secondary);
        g.drawText(juce::String(name) + (valid ? " " + juce::String(juce::roundToInt(fraction * 100)) + "%" : juce::String::fromUTF8(" \xe2\x80\x94")),
                   row.removeFromLeft(66), juce::Justification::centredLeft);
        auto bar = row.toFloat().reduced(2, juce::jmax(0.0f, row.getHeight() * 0.5f - 2));
        g.setColour(colours::field); g.fillRect(bar); g.setColour(colours::accent);
        if (valid) g.fillRect(bar.withWidth(bar.getWidth() * fraction));
    }
}

PerformanceReadout::PerformanceReadout() : juce::Button("Performance")
{
    setTitle("Performance");
    setMouseClickGrabsKeyboardFocus(false);
}
void PerformanceReadout::setValues(std::optional<float> cpu, std::optional<float> diskValue, int problems)
{
    const auto percent = [](std::optional<float> v) { return v && std::isfinite(*v) ? juce::roundToInt(juce::jlimit(0.0f, 1.0f, *v) * 100) : -1; };
    if (percent(cpu) == percent(load) && percent(diskValue) == percent(disk) && problems == count) return;
    load = cpu;
    disk = diskValue;
    count = problems;
    repaint();
}
void PerformanceReadout::paintButton(juce::Graphics& g, bool over, bool)
{
    const auto bounds = getLocalBounds().toFloat();
    if (showsFocusRing(*this) || over || count > 0)
    {
        g.setColour(showsFocusRing(*this) ? colours::accent : colours::controlEdge);
        g.drawRoundedRectangle(bounds.reduced(0.5f), metrics::controlRadius, 1);
    }
    paintPerformance(g, getLocalBounds().reduced(6, 1), load, disk, count);
}
}
