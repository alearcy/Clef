#include "../Examples/StyleGallery.h"
#include "../Source/ComposerStyleChannel.h"
#include "../Source/ComposerStyleTrackIcons.h"
#include <cmath>
#include <iostream>
#include <limits>

using namespace composer::style;
static int failures = 0;
static void check(bool ok, const char* message)
{
    if (!ok) { std::cerr << "FAIL: " << message << '\n'; ++failures; }
}
static void check(bool ok, const juce::String& message) { check(ok, message.toRawUTF8()); }
static double luminance(juce::Colour c)
{
    const auto linear = [](double s) { return s <= 0.04045 ? s / 12.92 : std::pow((s + 0.055) / 1.055, 2.4); };
    return 0.2126 * linear(c.getFloatRed()) + 0.7152 * linear(c.getFloatGreen()) + 0.0722 * linear(c.getFloatBlue());
}
static double contrast(juce::Colour a, juce::Colour b)
{
    const auto x = luminance(a), y = luminance(b);
    return (juce::jmax(x, y) + 0.05) / (juce::jmin(x, y) + 0.05);
}
static std::array<double, 3> labOf(juce::Colour c)
{
    const auto lin = [](double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
    const auto r = lin(c.getFloatRed()), g = lin(c.getFloatGreen()), b = lin(c.getFloatBlue());
    const auto x = (0.4124 * r + 0.3576 * g + 0.1805 * b) / 0.95047;
    const auto y = 0.2126 * r + 0.7152 * g + 0.0722 * b;
    const auto z = (0.0193 * r + 0.1192 * g + 0.9505 * b) / 1.08883;
    const auto f = [](double t) { return t > 0.008856 ? std::cbrt(t) : 7.787 * t + 16.0 / 116.0; };
    const auto fx = f(x), fy = f(y), fz = f(z);
    return { 116.0 * fy - 16.0, 500.0 * (fx - fy), 200.0 * (fy - fz) };
}
// juce::Image compares object identity, not pixels; the checks need real pixel equality.
static bool samePixels(const juce::Image& a, const juce::Image& b)
{
    if (a.getWidth() != b.getWidth() || a.getHeight() != b.getHeight()) return false;
    for (int y = 0; y < a.getHeight(); ++y)
        for (int x = 0; x < a.getWidth(); ++x)
            if (a.getPixelAt(x, y) != b.getPixelAt(x, y)) return false;
    return true;
}
int main(int argc, char** argv)
{
    if (argc != 3) return 2;
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::Rectangle<int> row { 12, 20, 240, 32 };
    const auto root = layoutTrackHeader(row, 0), child = layoutTrackHeader(row, 1), nested = layoutTrackHeader(row, 2);
    check(root.mute == child.mute && root.solo == nested.solo && root.record == nested.record, "Nesting must not move control columns");
    check(child.name.getX() - root.name.getX() == 16 && nested.name.getX() - child.name.getX() == 16, "Folder indentation must be exactly 16 logical pixels");
    check(layoutTrackHeader(row, -9).name == root.name, "Negative depth clamps to root");
    {
        // UI10.5: one baseline, fixed columns shared by the list, at every height and kind.
        HeaderColumns list; list.arm = true; list.takes = true; list.macros = true; list.notes = true;
        const auto at = [&](int w, int h, HeaderRowKind k) { return layoutHeaderControls({ 0, 0, w, h }, 6, k, list); };
        const auto micro = at(320, 24, HeaderRowKind::track), normal = at(320, 48, HeaderRowKind::track),
                   large = at(320, 80, HeaderRowKind::track), folder = at(320, 32, HeaderRowKind::folder),
                   master = at(320, 48, HeaderRowKind::master), bus = at(320, 48, HeaderRowKind::routing);
        for (const auto s : { HeaderSlot::solo, HeaderSlot::mute, HeaderSlot::monitor, HeaderSlot::arm, HeaderSlot::notes })
            check(micro.slot(s).getCentreX() == normal.slot(s).getCentreX() && normal.slot(s).getCentreX() == large.slot(s).getCentreX(),
                  "Header columns keep their centres at every row height");
        check(folder.slot(HeaderSlot::mute) == normal.slot(HeaderSlot::mute).withY(folder.slot(HeaderSlot::mute).getY())
              && folder.slot(HeaderSlot::arm).isEmpty() && bus.slot(HeaderSlot::arm).isEmpty()
              && bus.slot(HeaderSlot::mute).getX() == normal.slot(HeaderSlot::mute).getX(),
              "Folders and routing rows keep the mute column and leave arm empty");
        check(micro.density == HeaderDensity::compact && micro.slot(HeaderSlot::mute).getHeight() == 20
              && micro.slot(HeaderSlot::mute).getCentreY() == 12 && normal.slot(HeaderSlot::mute).getHeight() == 20,
              "Compact rows keep centred 20-pixel targets");
        check(large.line.getY() == 8 && large.slot(HeaderSlot::mute).getY() >= large.line.getY()
              && large.slot(HeaderSlot::mute).getBottom() <= large.line.getBottom()
              && large.routes.isEmpty() && normal.routes.isEmpty(),
              "Large rows pad the name line from the top divider, keep controls on it and omit route slots from headers");
        check(!normal.slot(HeaderSlot::notes).isEmpty() && !normal.slot(HeaderSlot::automation).isEmpty()
              && !normal.slot(HeaderSlot::takes).isEmpty() && normal.nameRight - 6 >= 72,
              "At 320 pixels inline edit, A n and T n stay visible and the name keeps 72 pixels");
        check(normal.slot(HeaderSlot::freeze).isEmpty() && normal.slot(HeaderSlot::power).isEmpty()
              && normal.slot(HeaderSlot::mode).isEmpty() && normal.slot(HeaderSlot::macros).isEmpty(),
              "Track headers omit freeze, disable, mode and macros");
        const auto narrow = at(220, 48, HeaderRowKind::track);
        check(narrow.slot(HeaderSlot::automation).isEmpty() && !narrow.slot(HeaderSlot::notes).isEmpty()
              && narrow.slot(HeaderSlot::mute).getX() == normal.slot(HeaderSlot::mute).getX() - 100,
              "A narrow header drops optional chips and keeps M/S/monitor/arm/inline-edit right-aligned");
        const auto nested = layoutHeaderControls({ 0, 0, 296, 48 }, 6, HeaderRowKind::track, list, 320);
        check(!nested.slot(HeaderSlot::automation).isEmpty() && nested.slot(HeaderSlot::mute).getRight() == 296 - (320 - normal.slot(HeaderSlot::mute).getRight()),
              "A nested row keeps the list's columns although its indent makes it narrower");
        const auto wide = at(480, 48, HeaderRowKind::track);
        check(!wide.slot(HeaderSlot::takes).isEmpty() && !wide.slot(HeaderSlot::notes).isEmpty(),
              "A wide header shows inline edit and takes");
        check(!master.mono.isEmpty() && master.mono.getX() == normal.slot(HeaderSlot::arm).getX()
              && master.mono.getRight() == normal.slot(HeaderSlot::mute).getX() - 2 && master.slot(HeaderSlot::solo).isEmpty()
              && master.slot(HeaderSlot::mute) == normal.slot(HeaderSlot::mute),
              "The master's MONO spans the arm and monitor columns and M still lines up");
    }
    check(row.contains(layoutTrackHeader(row, std::numeric_limits<int>::max()).name), "Extreme nesting stays in the header");
    for (int width : { 1, 20, 90, 159, 160, 600 })
    {
        const juce::Rectangle<int> b { 0, 0, width, 24 };
        const auto r = layoutTrackHeader(b, 100000);
        check(r.compact == (width < metrics::minimumHeaderWidth), "Narrow headers expose overflow instead of overlapping controls");
        for (const auto area : { r.mute, r.solo, r.record, r.name, r.overflow })
            check(area.isEmpty() || b.contains(area), "Header geometry must stay within bounds");
    }
    const juce::Rectangle<float> overview { 50, 30, 320, 20 };
    auto part = FolderPart { 2, 4, 1, colours::peacock };
    auto bounds = folderPartBounds(overview, part, 0, 8, 2);
    check(bounds && std::abs(bounds->getX() - 130) < 0.01f && std::abs(bounds->getWidth() - 160) < 0.01f,
          "Folder preview must match the part start and length");
    part.startBeat = -2;
    bounds = folderPartBounds(overview, part, 0, 8, 2);
    check(bounds && bounds->getX() == 50 && bounds->getWidth() == 80, "Part crossing the viewport left edge is clipped correctly");
    part.startBeat = 7; part.lengthBeats = 4;
    bounds = folderPartBounds(overview, part, 0, 8, 2);
    check(bounds && bounds->getRight() == overview.getRight(), "Part crossing the right edge is clipped correctly");
    part.startBeat = 9;
    check(!folderPartBounds(overview, part, 0, 8, 2), "Offscreen parts are not painted");
    part.startBeat = std::numeric_limits<double>::quiet_NaN();
    check(!folderPartBounds(overview, part, 0, 8, 2), "Nonfinite part data is rejected");
    check(!folderPartBounds(overview, FolderPart{}, 0, 0, 0), "Empty/invalid views are safe");
    check(contrast(colours::text, colours::panel) >= 4.5 && contrast(colours::secondary, colours::background) >= 4.5,
          "Primary and secondary labels meet 4.5:1 contrast");
    check(contrast(colours::accent, colours::panel) >= 3, "Active glyphs have sufficient contrast");
    // UI10 contrast pass: lit chips, disabled labels and the control edge stay readable.
    check(contrast(colours::text, colours::peacock) >= 4.5, "Text on a lit peacock fill meets 4.5:1");
    check(contrast(colours::danger, colours::field) >= 4.5 && contrast(colours::secondary, colours::field) >= 4.5,
          "Danger and secondary text stay readable on a field");
    check(contrast(colours::disabled, colours::field) >= 3.5 && contrast(colours::secondary, colours::field) > 1.5 * contrast(colours::disabled, colours::field),
          "Disabled stays readable on a field and clearly below secondary");
    check(contrast(colours::controlEdge, colours::panel) >= 1.8 && contrast(colours::controlEdge, colours::field) >= 1.5,
          "The control edge separates a field control from its surface");
    {
        LookAndFeel look;
        juce::TextButton button("Rack 3"); button.setSize(80, 20); button.setLookAndFeel(&look);
        const auto edgeLift = [&button] {
            auto image = juce::Image(juce::Image::ARGB, 80, 20, true);
            { juce::Graphics g(image); g.fillAll(colours::panel); button.paintEntireComponent(g, false); }
            const auto rim = juce::jmax(image.getPixelAt(40, 0).getPerceivedBrightness(), image.getPixelAt(40, 1).getPerceivedBrightness());
            return rim - image.getPixelAt(40, 4).getPerceivedBrightness();
        };
        check(std::abs(edgeLift()) < 0.001f, "An idle button has no bevel");
        {
            auto image = juce::Image(juce::Image::ARGB, 80, 20, true);
            { juce::Graphics g(image); g.fillAll(colours::panel); button.paintEntireComponent(g, false); }
            check(image.getPixelAt(40, 18) == colours::panel,
                  "A flat button leaves clear space below its body");
        }
        {
            // UI17: the control edge appears on hover only.
            auto rest = juce::Image(juce::Image::ARGB, 80, 20, true), hover = juce::Image(juce::Image::ARGB, 80, 20, true),
                 fieldImage = juce::Image(juce::Image::ARGB, 80, 20, true);
            { juce::Graphics g(rest); g.fillAll(colours::panel); paintControlBody(g, { 80, 20 }, colours::field, true, false); }
            { juce::Graphics g(hover); g.fillAll(colours::panel); paintControlBody(g, { 80, 20 }, colours::field, true, true); }
            juce::TextEditor editor;
            editor.setColour(juce::TextEditor::backgroundColourId, colours::field);
            { juce::Graphics g(fieldImage); g.fillAll(colours::panel); look.fillTextEditorBackground(g, 80, 20, editor); }
            const auto side = [](const juce::Image& i) { return juce::jmax(i.getPixelAt(0, 9).getPerceivedBrightness(), i.getPixelAt(1, 9).getPerceivedBrightness()); };

            check(side(hover) > side(rest) + 0.01f,
                  "Hover adds the control edge to a flat control");
            check(fieldImage.getPixelAt(40, 0) == colours::field && fieldImage.getPixelAt(40, 17) == colours::field,
                  "A field has uniform fill at both edges");
            check(samePixels(rest, fieldImage)
                  && fieldImage.getPixelAt(40, 19) == colours::panel, "Buttons and fields share one body height");
            auto lit = juce::Image(juce::Image::ARGB, 80, 20, true);
            { juce::Graphics g(lit); g.fillAll(colours::panel); paintControlBody(g, { 80, 20 }, colours::peacock, true, false, true); }
            check(lit.getPixelAt(40, 18) == colours::panel
                  && lit.getPixelAt(40, 0) == lit.getPixelAt(40, 8), "A lit button stays flat");
        }
        button.setToggleState(true, juce::dontSendNotification);
        check(edgeLift() < 0.01f, "A lit button sits flat, without top light or edge");
        button.setColour(juce::TextButton::buttonOnColourId, colours::accent);
        {
            auto image = juce::Image(juce::Image::ARGB, 80, 20, true);
            { juce::Graphics g(image); g.fillAll(colours::panel); button.paintEntireComponent(g, false); }
            int dark = 0, light = 0;
            for (int y = 4; y < 16; ++y)
                for (int x = 4; x < 76; ++x)
                {
                    const auto b = image.getPixelAt(x, y).getPerceivedBrightness();
                    if (b < 0.25f) ++dark;
                    if (b > 0.85f) ++light;
                }
            check(dark > 20 && light == 0, "A lit accent button writes its label dark, not light");
        }
        button.setLookAndFeel(nullptr);
        // UI10 Fix 6: the monitor glyph's audio badge paints in its corner and clears again.
        TrackStateButton monitor(TrackStateButton::Kind::monitor); monitor.setSize(22, 20); monitor.setLookAndFeel(&look);
        const auto render = [&monitor] {
            auto image = juce::Image(juce::Image::ARGB, 22, 20, true);
            { juce::Graphics g(image); g.fillAll(colours::panel); monitor.paintEntireComponent(g, false); }
            return image;
        };
        const auto bare = render();
        monitor.setBadge("A", colours::accent);
        const auto marked = render();
        int changed = 0, accentish = 0;
        for (int y = 0; y < 20; ++y) for (int x = 0; x < 22; ++x)
            if (marked.getPixelAt(x, y) != bare.getPixelAt(x, y))
            {
                ++changed;
                if (x >= 12 && y >= 10 && marked.getPixelAt(x, y).getGreen() > marked.getPixelAt(x, y).getRed() + 20) ++accentish;
            }
        monitor.setBadge({}, colours::accent);
        check(changed > 4 && accentish > 2 && render().getPixelAt(18, 16) == bare.getPixelAt(18, 16),
              "The monitor badge paints an accent mark in its corner and clears");
        monitor.setLookAndFeel(nullptr);
    }
    for (const auto c : colours::tracks)
        check(contrast(foregroundFor(c), c) >= 4.5, "Every track colour gets a readable note label");

    ToolButton tool(Icon::select, "Select"); tool.setSize(28, 28);
    tool.setToggleState(true, juce::dontSendNotification);
    juce::Image iconImage(juce::Image::ARGB, 28, 28, true);
    { juce::Graphics g(iconImage); g.fillAll(colours::background); tool.paintEntireComponent(g, true); }
    bool hasAccent = false;
    for (int y = 0; y < 28; ++y) for (int x = 0; x < 28; ++x)
    {
        const auto pixel = iconImage.getPixelAt(x, y);
        hasAccent = hasAccent || pixel == colours::accent;
        if (y >= 25 || x == 0 || x == 27 || y == 0)
            check(pixel == colours::background, "Tool state must not paint a border or underline");
    }
    check(hasAccent, "Active tool state is conveyed by glyph colour");
    // Transport lamps: a supplied lamp colour replaces the accent, and a lit lamp survives being
    // disabled, because play and record are disabled exactly while their state is the message.
    ToolButton lamp(Icon::record, "Record"); lamp.setSize(28, 28);
    lamp.setActiveColour(colours::danger);
    lamp.setToggleState(true, juce::dontSendNotification);
    lamp.setEnabled(false);
    juce::Image lampImage(juce::Image::ARGB, 28, 28, true);
    { juce::Graphics g(lampImage); g.fillAll(colours::background); lamp.paintEntireComponent(g, true); }
    bool hasLamp = false, hasDisabledGrey = false;
    for (int y = 0; y < 28; ++y) for (int x = 0; x < 28; ++x)
    {
        const auto pixel = lampImage.getPixelAt(x, y);
        hasLamp = hasLamp || pixel == colours::danger;
        hasDisabledGrey = hasDisabledGrey || pixel == colours::disabled;
    }
    check(lamp.getActiveColour() == colours::danger && hasLamp && !hasDisabledGrey,
          "A lit transport lamp paints its own colour and is not dimmed while disabled");
    ToolButton unlit(Icon::record, "Record"); unlit.setSize(28, 28); unlit.setEnabled(false);
    juce::Image unlitImage(juce::Image::ARGB, 28, 28, true);
    { juce::Graphics g(unlitImage); g.fillAll(colours::background); unlit.paintEntireComponent(g, true); }
    bool hasUnlitGrey = false;
    for (int y = 0; y < 28; ++y) for (int x = 0; x < 28; ++x)
        hasUnlitGrey = hasUnlitGrey || unlitImage.getPixelAt(x, y) == colours::disabled;
    check(unlit.getActiveColour() == colours::accent && hasUnlitGrey,
          "An unlit disabled transport glyph stays grey");
    check(tool.getTitle() == "Select" && !tool.getTooltip().isEmpty(), "Icon-only tool retains accessible name and tooltip");

    // UI10: the shared channel controls. A helper renders one control on the panel surface and
    // counts the pixels of a colour.
    LookAndFeel widgetLook;
    const auto render = [&](juce::Component& c, int w, int h)
    {
        c.setSize(w, h);
        c.setLookAndFeel(&widgetLook);
        juce::Image image(juce::Image::ARGB, w, h, true);
        { juce::Graphics g(image); g.fillAll(colours::panel); c.paintEntireComponent(g, true); }
        c.setLookAndFeel(nullptr);
        return image;
    };
    const auto count = [](const juce::Image& image, juce::Colour colour)
    {
        int n = 0;
        for (int y = 0; y < image.getHeight(); ++y) for (int x = 0; x < image.getWidth(); ++x)
        {
            // Antialiased strokes rarely cover a whole pixel: a near match counts.
            const auto p = image.getPixelAt(x, y);
            if (std::abs(p.getRed() - colour.getRed()) <= 24 && std::abs(p.getGreen() - colour.getGreen()) <= 24
                && std::abs(p.getBlue() - colour.getBlue()) <= 24) ++n;
        }
        return n;
    };
    {
        // Arm and monitor: the glyph is the lamp. No filled tile, so mute and solo stay the only filled lamps.
        TrackStateButton arm(TrackStateButton::Kind::record);
        arm.setToggleState(true, juce::dontSendNotification);
        const auto armed = render(arm, 22, 20);
        check(count(armed, colours::danger) > 20 && count(armed, colours::oxblood) == 0
              && armed.getPixelAt(1, 1) == colours::panel && armed.getPixelAt(20, 18) == colours::panel,
              "An armed track glyph lights danger without a filled tile");
        TrackStateButton monitor(TrackStateButton::Kind::monitor);
        monitor.setToggleState(true, juce::dontSendNotification);
        const auto monitoring = render(monitor, 22, 20);
        check(count(monitoring, colours::accent) > 10 && monitoring.getPixelAt(1, 1) == colours::panel,
              "Monitoring lights the speaker glyph accent without a tile");
        check(TrackStateButton::glyphColour(TrackStateButton::Kind::record, false, true) == colours::text
              && TrackStateButton::glyphColour(TrackStateButton::Kind::notes, true, true) == colours::accent,
              "Unlit track glyphs are text, lit notes and monitor accent");
        MuteSoloButton mute(false), solo(true);
        mute.setToggleState(true, juce::dontSendNotification); solo.setToggleState(true, juce::dontSendNotification);
        check(count(render(mute, 22, 20), colours::oxblood) > 200 && count(render(solo, 22, 20), colours::solo) > 200,
              "Mute and solo are the filled oxblood and yellow lamps");
        PowerButton power("Insert power");
        power.setToggleState(true, juce::dontSendNotification);
        const auto on = render(power, 26, 26);
        power.setToggleState(false, juce::dontSendNotification);
        const auto off = render(power, 26, 26);
        check(count(on, colours::accent) > 10 && count(off, colours::accent) == 0 && count(off, colours::secondary) > 10,
              "Power glyph: accent while on, secondary while bypassed");
        {
            // The startup damask is barely there: canvas everywhere, the ornament only a few levels above it.
            juce::Image backdrop(juce::Image::ARGB, 240, 240, true);
            { juce::Graphics g(backdrop); paintStartupBackdrop(g, backdrop.getBounds()); }
            int inked = 0, maxDelta = 0;
            for (int y = 0; y < backdrop.getHeight(); ++y) for (int x = 0; x < backdrop.getWidth(); ++x)
            {
                const auto delta = backdrop.getPixelAt(x, y).getGreen() - colours::canvas.getGreen();
                maxDelta = std::max(maxDelta, std::abs(delta)); inked += delta > 0 ? 1 : 0;
            }
            check(inked > 200 && maxDelta <= 6 && backdrop.getPixelAt(0, 120) .getAlpha() == 255,
                  "Startup damask: an ornament on canvas, never more than a few levels above it");
        }
        StepButton plus(true);
        const auto step = render(plus, 22, 24);
        int inked = 0;
        for (int y = 0; y < step.getHeight(); ++y) for (int x = 0; x < step.getWidth(); ++x)
            inked += step.getPixelAt(x, y).getBrightness() > colours::panel.getBrightness() + 0.2f ? 1 : 0;
        check(inked > 10 && step.getPixelAt(2, 2) == colours::panel,
              "Stepper +/- is a bare secondary glyph, not a filled button");
        TapButton tap("Send placement");
        tap.setPreFader(true);
        check(tap.getToggleState() && tap.getTooltip().startsWith("Pre-fader") && count(render(tap, 22, 22), colours::accent) > 5,
              "Pre-fader tap lights accent and says so");
        SegmentedControl segments({ "Tracks", "Racks", "Plugins" });
        int picked = -1;
        segments.onSelect = [&picked](int i) { picked = i; };
        segments.setSelected(1);
        segments.segment(2).onClick();
        check(segments.segment(1).getToggleState() && !segments.segment(0).getToggleState() && picked == 2
              && segments.getSelected() == 1, "Segments light only the selected value and report clicks to the host");
        const auto row = render(segments, 240, 24);
        check(count(row, colours::peacock) > 500, "The lit segment is peacock");
        check(segments.segment(1).getX() - segments.segment(0).getRight() == SegmentedControl::segmentGap
              && count(row, colours::field) > 500 && row.getPixelAt(segments.segment(1).getX() - 2, 12) == colours::panel,
              "Segments are flat field buttons with a gap, not a well");
        TextToggle editor("EDITOR", colours::secondary, metrics::small);
        const auto rest = render(editor, 70, 24);
        editor.setToggleState(true, juce::dontSendNotification);
        const auto lit = render(editor, 70, 24);
        // Antialiased accent text blends towards peacock on its edges; a tile would cover ~1600 pixels.
        check(count(lit, colours::accent) > 5 * juce::jmax(1, count(rest, colours::accent)) && count(lit, colours::peacock) < 100,
              "A text toggle lights its text accent and never paints a tile");
        juce::Image stereo(juce::Image::ARGB, meterWidth + 2, 42, true);
        {
            juce::Graphics g(stereo);
            paintStereoMeter(g, { 1, 1, meterWidth, 40 }, { 0.75f }, { 0.25f });
        }
        check(stereo.getPixelAt(0, 20) == colours::divider && stereo.getPixelAt(3, 20) == colours::accent
              && stereo.getPixelAt(10, 20) == colours::background && stereo.getPixelAt(10, 36) == colours::accent,
              "The common stereo meter frames two independent channels");
        juce::TextButton fitX, fitY, snap, value, stepEntry;
        ToolRow tools(10, 4, 378, fitX, fitY);
        tools.group({ { snap, 36 }, { value, 112 } });
        tools.group({ { stepEntry, 160 } });
        check(snap.getY() == value.getY() && value.getRight() < fitX.getX() && fitX.getRight() < fitY.getX()
              && stepEntry.getY() > snap.getBottom() && stepEntry.getX() == snap.getX() && stepEntry.getBottom() < 4 + tools.height(),
              "A narrow tool row wraps whole groups and reserves the fits");
        TextToggle view("SEQUENCER", colours::secondary, metrics::body, Icon::sequencer);
        view.setToggleState(true, juce::dontSendNotification);
        for (int w : { metrics::toolTarget, 110 })
        {
            const auto selected = render(view, w, 26);
            check(count(selected, colours::peacock) > w * 12 && count(selected, colours::text) > 10,
                  "Both compact and labelled navigation show a legible active view");
        }
        juce::TextButton coloured("Replace");
        coloured.setColour(juce::TextButton::textColourOffId, colours::danger);
        check(count(render(coloured, 90, 24), colours::danger) > 5, "A button's own text colour is honoured");
        juce::Image heading(juce::Image::ARGB, 120, 16, true);
        { juce::Graphics g(heading); g.fillAll(colours::panel); paintSectionHeading(g, { 0, 0, 120, 16 }, "Track"); }
        bool ruled = false;
        for (int y = 0; y < 16; ++y)
        {
            int marked = 0;
            for (int x = 0; x < 120; ++x) if (heading.getPixelAt(x, y) != colours::panel) ++marked;
            ruled = ruled || marked > 90; // a rule would mark the whole width
        }
        check(count(heading, colours::secondary) > 5 && !ruled,
              "A section heading is secondary text with no rule");
        bool sends = false; int toggles = 0;
        ToggleMenuItem sendsRow("Mixer: show sends", {}, [&sends] { return sends; }, [&] { sends = !sends; ++toggles; });
        check(!sendsRow.isTriggeredAutomatically(), "A toggle row never closes its menu by itself");
        sendsRow.keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
        sendsRow.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey));
        sendsRow.keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
        check(sends && toggles == 3, "Return and Space toggle the row in place, as often as pressed");
        ToggleMenuItem unavailable("Mixer: show trim", {}, [] { return false; }, [&] { ++toggles; }, false);
        unavailable.keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
        check(toggles == 3, "A disabled toggle row does nothing");
        int headerWidth = 0, headerHeight = 0, rowWidth = 0, rowHeight = 0;
        widgetLook.getIdealPopupMenuSectionHeaderSizeWithOptions("Timeline rows", 26, headerWidth, headerHeight, juce::PopupMenu::Options());
        widgetLook.getIdealPopupMenuItemSize("Timeline rows", false, 26, rowWidth, rowHeight);
        check(headerHeight == 22 && headerHeight < rowHeight && headerWidth <= rowWidth,
              "A menu section header is a compact caption row, never taller or wider than an item");
    }
    // D102: the value slider: peacock fill from the minimum, or from zero when bipolar.
    {
        LookAndFeel sliderLook;
        juce::Slider unipolar, bipolar;
        for (auto* s : { &unipolar, &bipolar }) { s->setLookAndFeel(&sliderLook); s->setSize(160, 24); }
        unipolar.setRange(0, 100, 1); makeValueSlider(unipolar, 100); unipolar.setValue(80, juce::dontSendNotification);
        bipolar.setRange(-48, 48, 1); makeValueSlider(bipolar, 0, true); bipolar.setValue(24, juce::dontSendNotification);
        juce::Label* valueBox = nullptr;
        for (auto* child : unipolar.getChildren()) if (auto* l = dynamic_cast<juce::Label*>(child)) valueBox = l;
        check(valueBox != nullptr && valueBox->findColour(juce::Label::backgroundColourId).isTransparent()
                  && valueBox->getWidth() == valueSliderTextWidth, "The value is plain text beside the travel");
        check(!valueBox->isEditableOnSingleClick() && unipolar.getVelocityModeIsSwappable()
                  && unipolar.getVelocitySensitivity() < 0.5, "A single click never edits; ⇧-drag is the fine mode");
        check(valueBox->isEditableOnDoubleClick(), "A double-click on the value types it");
        check(unipolar.getTextBoxPosition() == juce::Slider::TextBoxRight && unipolar.isDoubleClickReturnEnabled()
                  && unipolar.getDoubleClickReturnValue() == 100, "A value slider: value box right, double-click resets");
        const auto u = unipolar.createComponentSnapshot(unipolar.getLocalBounds(), true, 1.0f);
        const auto b = bipolar.createComponentSnapshot(bipolar.getLocalBounds(), true, 1.0f);
        check(u.getPixelAt(16, 12) == colours::peacock && b.getPixelAt(16, 12) != colours::peacock,
              "Unipolar fills from the minimum; bipolar does not fill below zero");
        for (auto* s : { &unipolar, &bipolar }) s->setLookAndFeel(nullptr);
    }
    // D102: the feel glyph toggles: a flat field body at rest, a peacock body while lit.
    {
        GlyphToggle feel(Icon::triplet, "Triplet");
        feel.setSize(24, 22);
        const auto rest = feel.createComponentSnapshot(feel.getLocalBounds(), true, 1.0f);
        feel.setToggleState(true, juce::dontSendNotification);
        const auto lit = feel.createComponentSnapshot(feel.getLocalBounds(), true, 1.0f);
        check(feel.getTitle() == "Triplet" && feel.getTooltip() == "Triplet", "A glyph toggle names itself for accessibility");
        check(lit.getPixelAt(3, 10) == colours::peacock && rest.getPixelAt(3, 10) == colours::field,
              "A lit glyph toggle is peacock, at rest field");
    }
    // Chrome glyphs: each icon paints inside its target and leaves the border untouched, so no
    // transport or settings control becomes a tile.
    for (const auto icon : { Icon::rewind, Icon::loop, Icon::metronome, Icon::punch, Icon::minus, Icon::fitWidth, Icon::fitHeight, Icon::settings, Icon::play, Icon::stop, Icon::record, Icon::marker, Icon::arrangement, Icon::chain, Icon::chainBroken, Icon::sendPre, Icon::sendPost, Icon::shape, Icon::capture, Icon::search, Icon::warning, Icon::chord, Icon::triplet, Icon::dotted, Icon::trackMidi, Icon::trackAudio, Icon::reverse, Icon::muted, Icon::layers, Icon::glue, Icon::range,
                             Icon::sequencer, Icon::editor, Icon::racks, Icon::mixer, Icon::assistant, Icon::folder, Icon::visibility })
    {
        juce::Image glyphImage(juce::Image::ARGB, metrics::toolTarget, metrics::toolTarget, true);
        {
            juce::Graphics g(glyphImage);
            g.fillAll(colours::background);
            drawIcon(g, icon, glyphImage.getBounds().toFloat().withSizeKeepingCentre(16, 16), colours::text);
        }
        int painted = 0;
        bool cornerClear = true;
        for (int y = 0; y < glyphImage.getHeight(); ++y) for (int x = 0; x < glyphImage.getWidth(); ++x)
        {
            const auto pixel = glyphImage.getPixelAt(x, y);
            if (pixel != colours::background) ++painted;
            if ((x == 0 && y == 0) || (x == glyphImage.getWidth() - 1 && y == glyphImage.getHeight() - 1))
                cornerClear = cornerClear && pixel == colours::background;
        }
        check(painted > 12 && cornerClear, "Chrome glyph paints inside its 16-pixel box without a tile");
    }
    {
        juce::Image rangeImg(juce::Image::ARGB, 20, 20, true);
        {
            juce::Graphics g(rangeImg);
            g.fillAll(colours::background);
            drawIcon(g, Icon::range, rangeImg.getBounds().toFloat(), colours::text);
        }
        check(rangeImg.getPixelAt(10, 10) != colours::background
              && rangeImg.getPixelAt(10, 3) != colours::background
              && rangeImg.getPixelAt(10, 17) != colours::background
              && rangeImg.getPixelAt(3, 10) == colours::background
              && rangeImg.getPixelAt(17, 10) == colours::background,
              "Range icon draws a single centred vertical I-beam without side bars or fill");
    }
    {
        juce::Image bar(juce::Image::ARGB, 200, metrics::transportHeight, true);
        {
            juce::Graphics g(bar);
            g.fillAll(colours::canvas);
            paintTransportBar(g, { 0, 0, 200, metrics::transportHeight });
        }
        check(bar.getPixelAt(100, metrics::transportHeight / 2) == colours::panel
              && bar.getPixelAt(100, 1) == bar.getPixelAt(100, metrics::transportHeight / 2),
              "Transport panel is flat up to its edge");
        juce::Image none(juce::Image::ARGB, 8, 8, true);
        juce::Graphics emptyGraphics(none);
        paintTransportBar(emptyGraphics, {});
        check(none.getPixelAt(4, 4) != colours::panel, "An empty transport rectangle paints nothing");
    }
    {
        // Flat in-window menu bar: no V4 gradient, and the open item is an accent tile.
        LookAndFeel kitStyle;
        struct EmptyMenuModel final : juce::MenuBarModel
        {
            juce::StringArray getMenuBarNames() override { return {}; }
            juce::PopupMenu getMenuForIndex(int, const juce::String&) override { return {}; }
            void menuItemSelected(int, int) override {}
        } emptyModel;
        juce::MenuBarComponent menuBarComponent(&emptyModel);
        menuBarComponent.setLookAndFeel(&kitStyle);
        menuBarComponent.setSize(200, metrics::menuBarHeight);
        juce::Image menuImage(juce::Image::ARGB, 200, metrics::menuBarHeight, true);
        {
            juce::Graphics g(menuImage);
            g.fillAll(colours::canvas);
            kitStyle.drawMenuBarBackground(g, 200, metrics::menuBarHeight, false, menuBarComponent);
            kitStyle.drawMenuBarItem(g, 60, metrics::menuBarHeight, 0, "File", false, true, true, menuBarComponent);
        }
        check(menuImage.getPixelAt(150, 4) == colours::background && menuImage.getPixelAt(150, metrics::menuBarHeight - 4) == colours::background,
              "In-window menu bar is one flat band, not a gradient");
        check(menuImage.getPixelAt(8, metrics::menuBarHeight / 2) == colours::peacock,
              "An open menu item is an accent tile");
        check(kitStyle.getMenuBarFont(menuBarComponent, 0, "File").getHeight() == (float) metrics::body,
              "Menu bar text uses the kit body size");
        menuBarComponent.setLookAndFeel(nullptr);
    }

    // Piano roll -------------------------------------------------------------
    check(isBlackKey(61) && isBlackKey(63) && isBlackKey(66) && isBlackKey(68) && isBlackKey(70)
          && !isBlackKey(60) && !isBlackKey(62) && !isBlackKey(64) && !isBlackKey(65) && !isBlackKey(67)
          && !isBlackKey(69) && !isBlackKey(71), "Black-key pitch classes are exact");
    check(pitchName(60) == "C4" && pitchName(61) == "C#4" && pitchName(0) == "C-1" && pitchName(127) == "G9",
          "Pitch names use MIDI octave numbering");
    const juce::Rectangle<int> keybed { 0, 0, 56, 24 };
    const auto topRow = pitchRowBounds(keybed, 61, 60, 61, 12), bottomRow = pitchRowBounds(keybed, 60, 60, 61, 12);
    check(topRow && bottomRow && topRow->getY() == 0 && bottomRow->getY() == 12 && bottomRow->getHeight() == 12,
          "Higher pitches are painted above lower pitches");
    check(!pitchRowBounds(keybed, 59, 60, 61, 12) && !pitchRowBounds(keybed, 62, 60, 61, 12),
          "Pitches outside the visible range have no row");
    check(!pitchRowBounds(keybed, 60, 60, 61, 0) && !pitchRowBounds({}, 60, 60, 61, 12),
          "Degenerate keybed geometry is rejected");

    const auto wide = rollGridLevels(40.0, 4.0, 0.25);
    check(wide.bars && wide.beats && wide.subdivision && std::abs(wide.subdivisionBeats - 0.25) < 1e-9,
          "A comfortable zoom shows bars, beats and the requested subdivision");
    const auto medium = rollGridLevels(8.0, 4.0, 0.25);
    check(medium.bars && medium.beats && !medium.subdivision && medium.subdivisionBeats == 0,
          "A dense subdivision is suppressed before it aliases");
    const auto far = rollGridLevels(2.0, 4.0, 0.25);
    check(far.bars && !far.beats && !far.subdivision, "Bar lines survive extreme zoom-out; beats do not");
    const auto broken = rollGridLevels(std::numeric_limits<double>::quiet_NaN(), 4.0, 0.25);
    check(broken.bars && !broken.beats && !broken.subdivision, "Invalid zoom renders bar lines only");

    const auto stacked = layoutLaneStack({ 0, 0, 200, 300 }, std::array<int, 2> { 64, 64 }, 72);
    check(stacked.controllers.size() == 2 && stacked.velocity.getHeight() == 72
          && stacked.velocity.getY() == 0, "Velocity opens the lane stack");
    check(!stacked.overflow && !stacked.controllers[0].intersects(stacked.controllers[1])
          && stacked.controllers[0].getY() >= stacked.velocity.getBottom()
          && stacked.controllers[1].getY() >= stacked.controllers[0].getBottom(),
          "Controller lanes follow velocity downwards in add order without overlapping");
    check(stacked.gutters.size() == 2 && stacked.gutters[0].getY() + stacked.gutters[0].getHeight()
          == stacked.controllers[0].getY() && stacked.velocityGutter.getY() == stacked.velocity.getBottom(),
          "Each lane exposes a resize gutter above it, and velocity exposes the first gutter");
    const auto clamped = layoutLaneStack({ 0, 0, 200, 400 }, std::array<int, 2> { 5, 9999 }, 40);
    check(clamped.controllers[0].getHeight() == roll::laneMinimumHeight
          && clamped.controllers[1].getHeight() == roll::laneMaximumHeight, "Lane heights stay inside their range");
    const auto crushed = layoutLaneStack({ 0, 0, 200, 120 }, std::array<int, 3> { 64, 64, 64 }, 72);
    check(crushed.overflow && crushed.controllers.size() == 3, "An overfull lane stack reports overflow for the host to scroll");
    const auto emptyStack = layoutLaneStack({ 0, 0, 200, 200 }, std::span<const int> {}, 72);
    check(emptyStack.controllers.empty() && emptyStack.velocity.getHeight() == 72, "A roll without controller lanes still has velocity");
    check(layoutLaneStack({}, std::array<int, 1> { 64 }, 72).controllers.empty(), "Empty lane areas are safe");

    const auto removeHeader = layoutLaneHeader({ 0, 0, 120, 64 }, true);
    const auto plainHeader = layoutLaneHeader({ 0, 0, 56, 64 }, false);
    const auto minExpandedHeader = layoutLaneHeader({ 0, 0, 120, 40 }, true);
    check(!removeHeader.remove.isEmpty() && !removeHeader.compact && plainHeader.remove.isEmpty()
          && plainHeader.compact, "Lane headers expose remove only when removable and compact when narrow");
    for (const auto& r : { removeHeader.collapse, removeHeader.name, removeHeader.remove, plainHeader.collapse, plainHeader.name })
        check(juce::Rectangle<int>(0, 0, 120, 64).contains(r), "Lane header geometry stays inside its bounds");
    // Expanded headers keep the top/bottom scale labels (0..12 and h-12..h) aligned with plotted max/min without overlapping remove.
    const auto topLanePos = controllerLanePosition({ 0, 0, 240, 64 }, 0, 1.0f, 0, 8);
    const auto bottomLanePos = controllerLanePosition({ 0, 0, 240, 64 }, 0, 0.0f, 0, 8);
    check(std::abs(topLanePos.y - 6.0f) < 0.01f && std::abs(bottomLanePos.y - 58.0f) < 0.01f,
          "Controller lane max/min align vertically with the header's 12 px top/bottom scale labels");
    check(!minExpandedHeader.remove.intersects(juce::Rectangle<int> { 0, 0, 120, 12 })
          && !minExpandedHeader.remove.intersects(juce::Rectangle<int> { 0, 28, 120, 12 }),
          "Expanded lane header remove target clears top and bottom scale labels even at minimum height");

    {
        // The close target the host hit-tests is the one the contract paints: a removable lane shows
        // it in its header, a view-only lane does not.
        const juce::Rectangle<int> area { 0, 0, 120, 64 };
        const auto renderHeader = [area](bool removable)
        {
            juce::Image image(juce::Image::ARGB, area.getWidth(), area.getHeight(), true);
            juce::Graphics g(image);
            g.fillAll(colours::canvas);
            paintLaneHeader(g, area, "Modulation CC1", "127", "0", false, true, removable, colours::tracks[0]);
            return image;
        };
        const auto withRemove = renderHeader(true), viewOnly = renderHeader(false);
        int changed = 0;
        for (int y = removeHeader.remove.getY(); y < removeHeader.remove.getBottom(); ++y)
            for (int x = removeHeader.remove.getX(); x < removeHeader.remove.getRight(); ++x)
                if (withRemove.getPixelAt(x, y) != viewOnly.getPixelAt(x, y)) ++changed;
        check(changed > 20, "A removable lane paints its close target in the header");
    }

    check(controllerName(1) == "Modulation" && controllerName(11) == "Expression"
          && controllerName(64) == "Sustain" && controllerName(74) == "Brightness"
          && controllerName(102) == "CC 102" && controllerName(-1) == "CC ?",
          "Controller catalogue names known and unknown controllers");
    check(isSwitchController(64) && isSwitchController(69) && !isSwitchController(63)
          && !isSwitchController(70), "Switch controllers are the pedal range");

    const auto renderNote = [](NoteState state)
    {
        juce::Image image(juce::Image::ARGB, 64, 16, true);
        juce::Graphics g(image);
        g.fillAll(colours::canvas);
        paintNote(g, { 1, 1, 60, 14 }, colours::tracks[0], state);
        return image;
    };
    const auto noteStatesDiffer = [&renderNote](NoteState state, NoteState other)
    { return !samePixels(renderNote(state), renderNote(other)); };
    check(noteStatesDiffer(NoteState::hovered, NoteState::normal)
          && noteStatesDiffer(NoteState::selected, NoteState::normal)
          && noteStatesDiffer(NoteState::primary, NoteState::selected)
          && noteStatesDiffer(NoteState::muted, NoteState::normal)
          && noteStatesDiffer(NoteState::recordingPreview, NoteState::normal)
          && noteStatesDiffer(NoteState::ghost, NoteState::normal)
          && noteStatesDiffer(NoteState::ghost, NoteState::muted),
          "Every note state is visually distinct, including primary versus multi-selection and the insertion ghost");
    check(renderNote(NoteState::selected).getPixelAt(32, 8) == colours::tracks[0]
              && renderNote(NoteState::selected).getPixelAt(32, 1) == colours::capLight,
          "A selected note keeps its track colour inside a white outline (composer, 2026-11-13)");

    // The keybed is a piano keyboard drawn over the semitone rows: seven equal white keys per octave,
    // narrower black keys laid over them, and the deck anchored on the C row.
    const juce::Rectangle<int> octaveArea { 0, 0, 56, 144 };
    const auto keyOf = [&octaveArea](int pitch) { return keybedKeyBounds(octaveArea, pitch, 60, 71, 12); };
    const std::array<int, 7> whites { 60, 62, 64, 65, 67, 69, 71 };
    bool whiteUniform = true, deckContinuous = true;
    for (size_t i = 0; i < whites.size(); ++i)
    {
        const auto r = keyOf(whites[i]);
        whiteUniform = whiteUniform && r && std::abs(r->getHeight() - 144.0f / 7.0f) <= 1.0f
            && std::abs(r->getWidth() - 56.0f) < 0.01f;
        if (i > 0)
            deckContinuous = deckContinuous && r && keyOf(whites[i - 1])
                && std::abs(r->getBottom() - keyOf(whites[i - 1])->getY()) < 0.01f;
    }
    check(whiteUniform, "White keys are seven equal keys per octave, each the full keybed width");
    check(deckContinuous, "The white-key deck is continuous: neighbours share an edge");
    const auto cKey = keyOf(60);
    const auto cRow = pitchRowBounds(octaveArea, 60, 60, 71, 12);
    check(cKey && cRow && std::abs(cKey->getBottom() - (float) cRow->getBottom()) < 0.01f
          && std::abs(keyOf(71)->getY() - (cKey->getBottom() - 144.0f)) < 0.01f,
          "The deck is anchored on the C row and covers one whole octave");
    bool blackOk = true;
    for (const auto pitch : { 61, 63, 66, 68, 70 })
    {
        const auto r = keyOf(pitch);
        const auto row = pitchRowBounds(octaveArea, pitch, 60, 71, 12);
        blackOk = blackOk && r && row && std::abs(r->getHeight() - 15.0f) < 0.01f
            && std::abs(r->getWidth() - 56.0f * 0.57f) < 0.01f
            && std::abs(r->getCentreY() - (float) row->getCentreY()) < 0.6f;
    }
    check(blackOk, "Black keys are narrower, 1.25 rows tall and centred on their own semitone row");

    juce::Image octaveImage(juce::Image::ARGB, 56, 144, true);
    { juce::Graphics g(octaveImage); paintKeybed(g, octaveArea, 60, 71, 12); }
    // Right of the black keys the deck is exposed for the whole octave, one line per white key edge;
    // that pair of facts is what makes the white keys equal and the black keys recessed.
    bool deckPixels = true, keyLines = true;
    for (const auto y : { 10, 30, 51, 71, 92, 112, 133 }) deckPixels = deckPixels && octaveImage.getPixelAt(53, y) == colours::capLight;
    for (const auto y : { 20, 40, 61, 81, 102, 122, 143 }) keyLines = keyLines && octaveImage.getPixelAt(53, y) != colours::capLight;
    bool blackPixels = true;
    for (const auto pitch : { 61, 63, 66, 68, 70 })
        blackPixels = blackPixels && octaveImage.getPixelAt(2, juce::roundToInt(keyOf(pitch)->getCentreY())) == colours::background;
    check(deckPixels && keyLines, "The white-key deck is light across the keybed with one line per key edge");
    check(blackPixels, "Black keys paint dark and stay narrower than the deck");
    // Only the C key carries a name; the sample stays right of the black keys, which overlap a white
    // key's top and bottom few pixels.
    const auto labelInk = [&octaveImage](int pitch)
    {
        const auto r = keybedKeyBounds({ 0, 0, 56, 144 }, pitch, 60, 71, 12);
        int ink = 0;
        for (int y = juce::roundToInt(r->getY()) + 1; y < juce::roundToInt(r->getBottom()) - 1; ++y)
            for (int x = 34; x < 51; ++x)
                // Text ink only: the black keys' faint UI09 shadow also tints the white deck.
                ink += octaveImage.getPixelAt(x, y).getPerceivedBrightness() < 0.5f ? 1 : 0;
        return ink;
    };
    bool onlyCLabelled = true;
    for (const auto pitch : { 62, 64, 65, 67, 69, 71 }) onlyCLabelled = onlyCLabelled && labelInk(pitch) == 0;
    check(labelInk(60) > 0 && onlyCLabelled, "Only C keys carry a note name");

    // Sounding keys take the supplied colour and keep their key geometry and width. The samples sit in
    // the band of a white key that no black key overlaps.
    std::array<bool, 128> sounding {};
    sounding[60] = true; sounding[61] = true;
    juce::Image soundingImage(juce::Image::ARGB, 56, 144, true);
    { juce::Graphics g(soundingImage); paintKeybed(g, octaveArea, 60, 71, 12, sounding, colours::tracks[0]); }
    check(soundingImage.getPixelAt(2, 140) == colours::tracks[0]
          && soundingImage.getPixelAt(2, juce::roundToInt(keyOf(61)->getCentreY())) == colours::tracks[0]
          && soundingImage.getPixelAt(2, 114) == colours::capLight
          && soundingImage.getPixelAt(2, juce::roundToInt(keyOf(63)->getCentreY())) == colours::background
          && soundingImage.getPixelAt(53, 121) == colours::capLight
          && soundingImage.getPixelAt(53, 143) != colours::tracks[0],
          "Sounding black and white keys take the sounding colour without losing key geometry");
    // An offset area must place every key from its own left edge, not from the graphics origin.
    juce::Image offsetImage(juce::Image::ARGB, 80, 144, true);
    { juce::Graphics g(offsetImage); g.fillAll(colours::canvas); paintKeybed(g, { 12, 0, 56, 144 }, 60, 71, 12); }
    const auto offsetKey = keybedKeyBounds({ 12, 0, 56, 144 }, 68, 60, 71, 12);
    const auto offsetCentre = juce::roundToInt(offsetKey->getCentreY());
    check(offsetImage.getPixelAt(2, 30) == colours::canvas && offsetImage.getPixelAt(11, 30) == colours::canvas
          && offsetImage.getPixelAt(14, offsetCentre) == colours::background
          && offsetImage.getPixelAt(55, offsetCentre) == colours::capLight
          && offsetImage.getPixelAt(66, offsetCentre) == colours::capLight,
          "Keybed honours an offset area");
    // The pitch under the pointer gets its own weaker cue: it is neither the plain deck nor the
    // sounding fill, so a pointer read can never be mistaken for a sounding key.
    std::array<bool, 128> hoverSounding {};
    hoverSounding[60] = true;
    juce::Image hoverBlackImage(juce::Image::ARGB, 56, 144, true);
    { juce::Graphics g(hoverBlackImage); paintKeybed(g, octaveArea, 60, 71, 12, {}, colours::tracks[0], 61); }
    juce::Image hoverWhiteImage(juce::Image::ARGB, 56, 144, true);
    { juce::Graphics g(hoverWhiteImage); paintKeybed(g, octaveArea, 60, 71, 12, {}, colours::tracks[0], 69); }
    juce::Image hoverSoundingImage(juce::Image::ARGB, 56, 144, true);
    { juce::Graphics g(hoverSoundingImage); paintKeybed(g, octaveArea, 60, 71, 12, hoverSounding, colours::tracks[0], 60); }
    // The samples stay on the band a black key cannot reach, except the black key's own centre.
    const juce::Point<int> blackPixel(2, juce::roundToInt(keyOf(61)->getCentreY()));
    const juce::Point<int> whitePixel(53, juce::roundToInt(keyOf(69)->getCentreY()));
    check(hoverBlackImage.getPixelAt(blackPixel.x, blackPixel.y) != colours::background
          && hoverBlackImage.getPixelAt(whitePixel.x, whitePixel.y) == colours::capLight
          && hoverWhiteImage.getPixelAt(whitePixel.x, whitePixel.y) != colours::capLight
          && hoverWhiteImage.getPixelAt(2, 140) == colours::capLight
          && hoverSoundingImage.getPixelAt(53, 140) != colours::tracks[0]
          && hoverSoundingImage.getPixelAt(53, 140) != colours::capLight,
          "The hovered pitch takes an accent cue over the deck and over a sounding fill");
    // The cue is the key body itself: no outline ring, so the edge and the interior read the same.
    const auto hoveredKey = keyOf(69);
    const auto hoverRow = juce::roundToInt(hoveredKey->getCentreY());
    check(hoverWhiteImage.getPixelAt(1, hoverRow) == hoverWhiteImage.getPixelAt(30, hoverRow),
          "The hover cue is a solid fill without a border");

    // D06.3 Fold: folded rows keep the pitch-class tint and seal a closed gap; the folded keybed is
    // one key per row, dark keys 57 % wide; the scale mark is an accent strip at the right edge.
    {
        const std::vector<int> folded { 64, 61, 60 };
        juce::Image rows(juce::Image::ARGB, 40, 36, true);
        { juce::Graphics g(rows); paintPitchRows(g, { 0, 0, 40, 36 }, folded, 12); }
        check(rows.getPixelAt(20, 6) != colours::canvas && rows.getPixelAt(20, 18) == colours::canvas
              && rows.getPixelAt(20, 12) == colours::background.darker(0.6f),
              "Folded rows keep the tint and seal the gap between E and C#");
        // 8-pixel rows carry no names, so the samples read the key bodies alone.
        juce::Image keys(juce::Image::ARGB, 56, 24, true);
        { juce::Graphics g(keys); paintKeyRows(g, { 0, 0, 56, 24 }, folded, 8, {}, colours::tracks[0]); paintScaleMark(g, { 0, 16, 56, 8 }); }
        check(keys.getPixelAt(10, 12) == colours::background && keys.getPixelAt(45, 12) == colours::capLight
              && keys.getPixelAt(10, 4) == colours::capLight && keys.getPixelAt(53, 20) == colours::accent,
              "A folded keybed: one key per row, dark keys partial, the scale mark at the edge");
    }
    // Rows carry the pitch class, because the keys cannot follow the semitones: a white key's row is
    // the lighter surface and a black key's row stays on the canvas.
    const juce::Rectangle<int> rowsArea { 0, 0, 40, 156 };
    juce::Image rowsImage(juce::Image::ARGB, 40, 156, true);
    { juce::Graphics g(rowsImage); paintPitchRows(g, rowsArea, 59, 71, 12); }
    const auto rowOf = [&rowsArea](int pitch) { return pitchRowBounds(rowsArea, pitch, 59, 71, 12); };
    const auto rowPixel = [&rowsImage, &rowOf](int pitch)
    { return rowsImage.getPixelAt(20, rowOf(pitch)->getCentreY()); };
    const auto rowTopPixel = [&rowsImage, &rowOf](int pitch) { return rowsImage.getPixelAt(20, rowOf(pitch)->getY()); };
    const auto whiteRow = colours::canvas.overlaidWith(colours::field.withAlpha(0.6f));
    const auto near = [](juce::Colour a, juce::Colour b)
    {
        const auto d = [](juce::uint8 x, juce::uint8 y) { return std::abs(int(x) - int(y)); };
        return d(a.getRed(), b.getRed()) <= 2 && d(a.getGreen(), b.getGreen()) <= 2 && d(a.getBlue(), b.getBlue()) <= 2;
    };
    check(near(rowPixel(62), whiteRow) && rowPixel(62) == rowPixel(64) && rowPixel(61) == colours::canvas
          && rowPixel(63) == colours::canvas && luminance(whiteRow) > luminance(colours::canvas),
          "White-key rows are the lighter surface and black-key rows stay on the canvas");
    // F-E and C-B are the two places where white rows meet, so each carries a seal on the START of the
    // row below (E row for F-E, B row for C-B); C-B is the octave edge and takes the darker one.
    const auto octaveSeal = rowTopPixel(59), eSeal = rowTopPixel(64);
    check(octaveSeal == colours::background.darker(0.6f) && eSeal == colours::canvas
          && octaveSeal != rowPixel(59) && eSeal != rowPixel(64)
          && luminance(octaveSeal) < luminance(eSeal) && luminance(eSeal) < luminance(rowPixel(64)),
          "Both adjacent white pairs are sealed, the octave line at C-B darker than the one at F-E");
    check(rowTopPixel(60) == rowPixel(60) && rowTopPixel(61) == rowPixel(61),
          "The seal never lands on the C#-C edge: only F-E and C-B are sealed");

    juce::Image gridImage(juce::Image::ARGB, 400, 40, true);
    { juce::Graphics g(gridImage); g.fillAll(colours::canvas); paintRollGrid(g, { 0, 0, 400, 40 }, 0, 50, 4, 0.25); }
    check(gridImage.getPixelAt(0, 20) == colours::barLine && gridImage.getPixelAt(2, 20) == colours::canvas,
          "Grid painting drops aliasing subdivisions and keeps bar lines");

    const auto renderController = [](std::span<const ControllerPoint> data, ControllerShape shape)
    {
        juce::Image image(juce::Image::ARGB, 240, 64, true);
        juce::Graphics g(image);
        g.fillAll(colours::canvas);
        ControllerLaneStyle style; style.shape = shape;
        paintControllerLane(g, { 0, 0, 240, 64 }, data, style, 0, 8);
        return image;
    };
    const auto emptyLane = renderController({}, ControllerShape::continuous);
    const std::array<ControllerPoint, 3> points {{ { 0, 0.0f, false }, { 2, 0.5f, true }, { 6, 1.0f, false } }};
    const auto curveLane = renderController(points, ControllerShape::continuous);
    const auto stepsLane = renderController(points, ControllerShape::steps);
    bool emptyStateTextPainted = false;
    for (int y = 0; y < 64; ++y)
        for (int x = 0; x < 90; ++x)
            emptyStateTextPainted = emptyStateTextPainted || emptyLane.getPixelAt(x, y) != curveLane.getPixelAt(x, y);
    check(emptyStateTextPainted, "A controller lane without data renders an explicit empty state");
    check(!samePixels(curveLane, emptyLane) && !samePixels(stepsLane, curveLane),
          "Continuous and switch controller lanes render differently from empty and from each other");
    // D28 follow-up: a bent segment paints its quadratic, a handle paints a ring, and a segment whose two
    // points both lie outside the view still crosses it.
    std::array<ControllerPoint, 2> straight {{ { 1, 0.0f, false }, { 7, 1.0f, false } }};
    auto bentPoints = straight;
    bentPoints[0].controlBeat = 7; bentPoints[0].controlValue = 0.0f;
    const auto straightLane = renderController(straight, ControllerShape::continuous);
    check(!samePixels(renderController(bentPoints, ControllerShape::continuous), straightLane),
          "A bent controller segment paints its curve, not the straight join");
    {
        juce::Image withHandle(juce::Image::ARGB, 240, 64, true);
        juce::Graphics g(withHandle);
        g.fillAll(colours::canvas);
        ControllerLaneStyle style;
        const std::array<ControllerBendHandle, 1> handle {{ { 4, 0.5f, false } }};
        paintControllerLane(g, { 0, 0, 240, 64 }, straight, style, 0, 8, handle);
        const auto centre = controllerLanePosition({ 0, 0, 240, 64 }, 4, 0.5f, 0, 8);
        check(!samePixels(withHandle, straightLane) && withHandle.getPixelAt(juce::roundToInt(centre.x), juce::roundToInt(centre.y)) == colours::canvas,
              "A bend handle paints a hollow ring at the position hosts hit-test");
    }
    const std::array<ControllerPoint, 2> crossing {{ { -4, 0.0f, false }, { 12, 1.0f, false } }};
    check(!samePixels(renderController(crossing, ControllerShape::continuous), emptyLane),
          "A segment crossing the view with both points outside it is painted");
    const std::array<ControllerPoint, 1> badPoint {{ std::numeric_limits<double>::quiet_NaN(), 4.0f, false }};
    check(samePixels(renderController(badPoint, ControllerShape::continuous), emptyLane),
          "A non-finite controller point is rejected and leaves the empty state");
    const auto renderVelocity = [](std::span<const VelocityBar> bars)
    {
        juce::Image image(juce::Image::ARGB, 240, 72, true);
        juce::Graphics g(image);
        g.fillAll(colours::canvas);
        paintVelocityLane(g, { 0, 0, 240, 72 }, bars, colours::tracks[0], 0, 8);
        return image;
    };
    const std::array<VelocityBar, 1> validBar {{ { 1, 0.5f, false } }};
    const std::array<VelocityBar, 2> mixedBars {{ { 1, 0.5f, false },
                                                  { std::numeric_limits<double>::quiet_NaN(), 0.8f, false } }};
    const auto validOnly = renderVelocity(validBar);
    check(!samePixels(validOnly, renderVelocity({})), "Velocity bars paint at the note position");
    check(samePixels(renderVelocity(mixedBars), validOnly),
          "A non-finite velocity is skipped instead of painting a stray bar");

    // Workspace, density and palette separation ---------------------------------
    for (const auto height : { 24, 30, 38, 76, 152 })
    {
        const juce::Rectangle<int> header { 0, 0, 240, height };
        const auto r = layoutTrackHeader(header, 1);
        const auto controls = juce::Rectangle<int>::leftTopRightBottom(
            juce::jmin(r.mute.getX(), r.solo.getX(), r.record.getX()), header.getY(),
            juce::jmax(r.mute.getRight(), r.solo.getRight(), r.record.getRight()), header.getBottom());
        check(header.contains(controls) && !controls.intersects(r.name)
              && r.mute.getHeight() <= height - 2,
              "Header controls stay inside every track-height preset and never overlap the name");
        check(r.density == (height < 30 ? HeaderDensity::compact : HeaderDensity::full),
              "Header density follows the row height");
    }
    for (const auto bounds : { juce::Rectangle<int>(0, 0, 1024, 640), juce::Rectangle<int>(0, 0, 1440, 900),
                               juce::Rectangle<int>(0, 0, 900, 600), juce::Rectangle<int>(0, 0, 300, 200),
                               juce::Rectangle<int>() })
        for (const bool open : { false, true })
        {
            const auto w = layoutWorkspace(bounds, open);
            for (const auto& r : { w.transport, w.toolbar, w.inspector, w.arrangement, w.divider, w.editor, w.status })
                check(r.isEmpty() || bounds.contains(r), "Workspace rectangles stay inside the window");
            check(w.editorOpen == open && w.inspectorVisible == (bounds.getWidth() >= metrics::minimumWindowWidth),
                  "Workspace reports its inspector and editor state");
            if (!w.editor.isEmpty() && !w.divider.isEmpty())
                check(w.divider.getBottom() == w.editor.getY() && w.editor.getBottom() <= w.status.getY(),
                      "The editor sits under its divider and above the status line");
            if (!w.inspector.isEmpty())
                check(w.inspector.getRight() <= w.arrangement.getX(), "The inspector stays left of the arrangement");
        }

    double closestTrackPair = 1.0e9;
    for (size_t i = 0; i < colours::tracks.size(); ++i)
        for (size_t j = i + 1; j < colours::tracks.size(); ++j)
        {
            const auto a = labOf(colours::tracks[i]), b = labOf(colours::tracks[j]);
            closestTrackPair = juce::jmin(closestTrackPair, std::sqrt((a[0] - b[0]) * (a[0] - b[0])
                + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2])));
        }
    check(closestTrackPair >= 18.0, "Adjacent track colours stay measurably apart (CIELAB >= 18)");
    // D154: the voices of an orchestration, told apart as notes on the canvas and as numbers with dark text.
    double closestVoicePair = 1.0e9;
    for (size_t i = 0; i < colours::voices.size(); ++i)
    {
        for (size_t j = i + 1; j < colours::voices.size(); ++j)
        {
            const auto a = labOf(colours::voices[i]), b = labOf(colours::voices[j]);
            closestVoicePair = juce::jmin(closestVoicePair, std::sqrt((a[0] - b[0]) * (a[0] - b[0])
                + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2])));
        }
        check(contrast(colours::voices[i], colours::canvas) >= 4.5, "Every voice colour carries dark text and shows on the canvas");
    }
    check(closestVoicePair >= 18.0, "Voice colours stay measurably apart (CIELAB >= 18)");
    {
        const auto painted = [](auto&& paint) { juce::Image image(juce::Image::ARGB, 80, 24, true); juce::Graphics g(image); g.fillAll(colours::canvas); paint(g); return image; };
        const auto number = [&](bool outlined, bool picked) { return painted([&](juce::Graphics& g) { paintVoiceNumber(g, { 4, 4, 16, 16 }, 1, colours::voices[0], outlined, picked); }); };
        check(number(false, false).getPixelAt(7, 12) == colours::voices[0] && number(true, false).getPixelAt(7, 12) != colours::voices[0],
              "A voice number is filled, hollow when a note is out of range");
        check(number(false, true).getPixelAt(12, 4) != number(false, false).getPixelAt(12, 4), "The picked voice has a light edge");
        const auto range = [&](bool plays, bool over, bool target) { return painted([&](juce::Graphics& g) { paintRangeBar(g, { 4, 2, 72, 20 }, plays, over, target); }).getPixelAt(40, 12); };
        check(range(true, false, false) != range(false, false, false) && range(false, false, true) != range(false, false, false), "A range bar shows its player and a drop");
        const auto value = [&](double at, bool enabled)
        {
            ValueBar bar("Level");
            bar.setRange(0, 100, 1);
            bar.setSize(80, 24);
            bar.setValue(at, juce::dontSendNotification);
            bar.setEnabled(enabled);
            return painted([&](juce::Graphics& g) { bar.paint(g); });
        };
        check(value(50, true).getPixelAt(20, 2) == colours::peacock && value(50, true).getPixelAt(60, 2) == colours::field && value(0, true).getPixelAt(4, 12) == colours::field
                  && value(50, false).getPixelAt(20, 2) != colours::peacock, "A value bar fills up to its value, dimmed when it is off");
        ValueBar named("Level");
        named.setInstead("Custom");
        check(named.valueText() == "Custom" && named.getTitle() == "Level", "Its text can be replaced, and it has a name for VoiceOver");
    }
    for (const auto c : colours::tracks)
        check(contrast(c, colours::canvas) >= 2.6, "Every track colour stays visible against the timeline canvas");

    juce::Image meterImage(juce::Image::ARGB, 8, 100, true);
    {
        juce::Graphics g(meterImage);
        LevelMeterState state; state.peak = 0.5f; state.hold = 0.75f; state.clipped = true;
        paintLevelMeter(g, { 0, 0, 8, 100 }, state);
    }
    check(meterImage.getPixelAt(4, 1) == colours::danger, "A clipped meter shows its clip segment");
    bool holdPainted = false;
    for (int y = 0; y < 100; ++y) holdPainted = holdPainted || meterImage.getPixelAt(4, y) == colours::text;
    check(holdPainted, "A meter paints its hold tick");
    juce::Image railImage(juce::Image::ARGB, 60, 40, true);
    { juce::Graphics g(railImage); g.fillAll(colours::canvas); paintGroupRail(g, { 0, 0, 60, 40 }, colours::tracks[2]); }
    check(railImage.getPixelAt(0, 20) != colours::canvas && railImage.getPixelAt(6, 20) == colours::canvas,
          "A group rail is a narrow left rule, not a fill");
    juce::Image overlayImage(juce::Image::ARGB, 40, 20, true);
    { juce::Graphics g(overlayImage); g.fillAll(colours::canvas); paintRangeOverlay(g, { 4.0f, 2.0f, 30.0f, 16.0f }, true); }
    check(overlayImage.getPixelAt(20, 10) != colours::canvas && overlayImage.getPixelAt(1, 10) == colours::canvas,
          "A range overlay tints only its own rectangle");
    const auto darker = [](juce::Colour a, juce::Colour b) { return a.getPerceivedBrightness() < b.getPerceivedBrightness(); };
    juce::Image liftImage(juce::Image::ARGB, 60, 40, true);
    {
        juce::Graphics g(liftImage); g.fillAll(colours::panel);
        juce::Path lifted; lifted.addRoundedRectangle(15.0f, 10.0f, 30.0f, 12.0f, 2.0f);
        paintLiftShadow(g, lifted);
    }
    check(darker(liftImage.getPixelAt(30, 25), colours::panel) && liftImage.getPixelAt(2, 2) == colours::panel,
          "A lift shadow darkens just below the shape and fades out");
    // D152: overlap edge shadow darkens immediately beside the cut edge on the cast side, fades by 10 px,
    // and never leaks outside the lower part's bounds in either dark or light theme.
    for (const auto theme : { Theme::dark, Theme::light })
    {
        setTheme(theme);
        const auto partFill = colours::tracks[1];
        const juce::Rectangle<float> lower(10.0f, 8.0f, 60.0f, 24.0f);
        for (const bool castLeft : { true, false })
        {
            juce::Image overlapImg(juce::Image::ARGB, 90, 40, true);
            {
                juce::Graphics g(overlapImg);
                g.fillAll(colours::canvas);
                g.setColour(partFill);
                g.fillRoundedRectangle(lower, metrics::controlRadius);
                paintOverlapEdgeShadow(g, lower, 40.0f, castLeft);
            }
            const int nearX = castLeft ? 38 : 41;
            const int farX = castLeft ? 22 : 58;
            const int oppositeX = castLeft ? 43 : 36;
            check(darker(overlapImg.getPixelAt(nearX, 20), partFill), "D152: shadow darkens beside the cut edge");
            check(overlapImg.getPixelAt(farX, 20) == partFill, "D152: shadow fades out beyond 10 px");
            check(overlapImg.getPixelAt(oppositeX, 20) == partFill, "D152: shadow casts only on the exposed side");
            check(overlapImg.getPixelAt(nearX, 4) == colours::canvas && overlapImg.getPixelAt(nearX, 36) == colours::canvas,
                  "D152: shadow clips strictly to the lower part bounds");
        }
    }
    setTheme(Theme::dark);
    const auto renderWidth = [](float width)
    {
        juce::Image image(juce::Image::ARGB, 44, 44, true);
        juce::Graphics g(image); g.fillAll(colours::panel);
        paintWidthKnob(g, { 0.0f, 0.0f, 44.0f, 44.0f }, width, true, false, false);
        return image;
    };
    const auto monoKnob = renderWidth(0.0f), wideKnob = renderWidth(1.0f);
    // A point up and to the right of the centre is inside the open fan and outside the mono ray.
    check(monoKnob.getPixelAt(26, 13) != wideKnob.getPixelAt(26, 13) && !samePixels(monoKnob, renderWidth(0.5f)),
          "The width fan opens with the stereo width");
    check(wideKnob.getPixelAt(20, 42) == colours::panel && wideKnob.getPixelAt(20, 43) == colours::panel,
          "The knob leaves a clean margin");
    for (auto theme : { Theme::light, Theme::grey, Theme::dark })
    {
        setTheme(theme);
        juce::Image chrome(juce::Image::ARGB, 120, 80, true);
        juce::Graphics g(chrome);
        g.fillAll(colours::background);
        paintTransportBar(g, { 10, 10, 100, 46 });
        for (int y = 56; y < 68; ++y)
            for (int x = 0; x < 120; ++x)
                check(chrome.getPixelAt(x, y) == colours::background, "No transport shadow in the workspace gap");
        LookAndFeel menuLook;
        juce::Slider pan(juce::Slider::Rotary, juce::Slider::NoTextBox);
        pan.setRange(-1, 1);
        const auto arcPixels = [&](float proportion)
        {
            juce::Image dial(juce::Image::ARGB, 44, 44, true);
            juce::Graphics dg(dial);
            menuLook.drawRotarySlider(dg, 0, 0, 44, 44, proportion, 1.0f, 6.0f, pan);
            int ink = 0;
            for (int y = 0; y < dial.getHeight(); ++y)
                for (int x = 0; x < dial.getWidth(); ++x)
                    if (dial.getPixelAt(x, y) == colours::accent) ++ink;
            return ink;
        };
        check(arcPixels(0.5f) == 0 && arcPixels(0.15f) > 10 && arcPixels(0.85f) > 10,
              "Pan arcs start at centre in both directions");
        const auto counter = [](const juce::String& value)
        {
            juce::Image image(juce::Image::ARGB, 112, 24, true);
            juce::Graphics cg(image);
            paintSegmentDisplay(cg, image.getBounds(), value, colours::text);
            return image;
        };
        const auto ones = counter("8:11:11.111"), eights = counter("8:88:88.888");
        // The leading digit must stay still as the lower positions change.
        int leadingInk = 0;
        for (int x = 0; x < 112; ++x)
        {
            bool hasInk = false;
            for (int y = 0; y < 24; ++y)
            {
                if (ones.getPixelAt(x, y).getAlpha() == 0) continue;
                hasInk = true;
                ++leadingInk;
                check(ones.getPixelAt(x, y) == eights.getPixelAt(x, y), "Digital transport digits do not jitter");
            }
            if (!hasInk && leadingInk > 0) break;
        }
        check(leadingInk > 10, "The leading digit is visible");
        FormatDisplay device;
        for (const int width : { FormatDisplay::wideWidth, FormatDisplay::compactWidth })
        {
            device.setFormat(44100, 16);
            const auto first = render(device, width, 24);
            device.setFormat(192000, 32);
            const auto second = render(device, width, 24);
            check(!samePixels(first, second) && count(second, colours::text) > 40,
                  "Digital device readout updates in both layouts");
        }
        juce::Image popup(juce::Image::ARGB, 80, 60, true);
        juce::Graphics pg(popup);
        menuLook.drawPopupMenuBackground(pg, 80, 60);
        check(popup.getPixelAt(40, 30) == colours::panel && popup.getPixelAt(40, 0) == colours::divider
              && (!juce::Desktop::canUseSemiTransparentWindows() || popup.getPixelAt(0, 0).isTransparent()),
              "Popup has a panel surface, fine edge and rounded transparent corners where supported");
    }

    const std::array<FolderPart, 6> manyParts {{ { 0, 1, 0, colours::peacock }, { 2, 1, 1, colours::tracks[1] },
        { 4, 1, 2, colours::tracks[2] }, { 6, 1, 3, colours::tracks[3] }, { 1, 1, 4, colours::tracks[4] },
        { 3, 1, 5, colours::tracks[8] } }};
    const auto renderFolder = [&](int maxRows)
    {
        juce::Image image(juce::Image::ARGB, 240, 48, true);
        juce::Graphics g(image); g.fillAll(colours::field);
        paintFolderPreview(g, { 0, 0, 240, 48 }, manyParts, 0, 8, 6, maxRows);
        return image;
    };
    int paintedBands = 0;
    {
        const auto steady = renderFolder(6);
        for (int row = 0; row < 6; ++row)
            if (steady.getPixelAt(200, row * 8 + 3) != colours::field) ++paintedBands;
    }
    check(paintedBands <= 6 && !samePixels(renderFolder(3), renderFolder(6)),
          "A tall folder merges child rows into bands instead of drawing unreadable slivers");

    const auto file = juce::File(juce::String::fromUTF8(argv[1])).getChildFile("tokens.json");
    juce::var tokens;
    check(juce::JSON::parse(file.loadFileAsString(), tokens).wasOk(), "Portable tokens parse");
    const std::array<std::pair<const char*, juce::Colour>, 26> palette {{
        { "background", colours::background }, { "panel", colours::panel }, { "canvas", colours::canvas },
        { "field", colours::field }, { "text", colours::text }, { "secondary", colours::secondary },
        { "disabled", colours::disabled }, { "accent", colours::accent }, { "peacock", colours::peacock },
        { "oxblood", colours::oxblood }, { "danger", colours::danger }, { "solo", colours::solo },
        { "divider", colours::divider },
        { "grid", colours::grid }, { "barLine", colours::barLine }, { "cap", colours::cap },
        { "capLight", colours::capLight }, { "capDark", colours::capDark },
        { "globalHeader", colours::globalHeader }, { "globalLane", colours::globalLane }, { "automationHeader", colours::automationHeader }, { "automationLane", colours::automationLane }, { "automationOutside", colours::automationOutside },
        { "outOfScale", colours::outOfScale },
        { "sidechain", colours::sidechain }, { "midi", colours::midi }
    }};
    for (const auto& [name, c] : palette)
        check(juce::Colour::fromString("ff" + tokens["colours"][name].toString().substring(1)) == c, "Portable palette matches compiled JUCE tokens");
    // UI13: motion tokens and the helper's contract.
    check((int) tokens["motion"]["fast"] == motion::fast && (int) tokens["motion"]["base"] == motion::base
          && (int) tokens["motion"]["slow"] == motion::slow, "Portable motion durations match C++");
    check(motion::easeOut(0.0f) == 0.0f && std::abs(motion::easeOut(1.0f) - 1.0f) < 1.0e-4f && motion::easeOut(0.25f) > 0.5f,
          "Ease-out starts fast and lands on 1");
    check(motion::easeIn(0.25f) < 0.25f && std::abs(motion::easeIn(1.0f) - 1.0f) < 1.0e-4f, "Ease-in starts slow and lands on 1");
    {
        juce::Component offscreen;
        int frames = 0;
        motion::Tween t(offscreen, [&frames] { ++frames; });
        t.set(1.0f, motion::slow);
        check(t.value() == 1.0f && !t.moving() && frames == 1, "Off screen a transition lands at once (renders and snapshots)");
        juce::TextButton b;
        b.setBounds(0, 0, 40, 20);
        check(motion::shown(b, motion::State::hover, true) == 1.0f, "Off screen a hover state is shown in full at once");
    }
    {
        // D147: the translucent light crosses, rests and starts again; none without motion.
        juce::Component host;
        motion::Sheen light(host, 1600.0, 1600.0);
        light.updateAt(0.0);
        check(!light.running() && !light.phase(), "A light that was not started shows nothing");
        light.setRunning(true);
        check(light.running() && !light.phase(), "Off screen no frame runs, so snapshots show no light");
        light.updateAt(1000.0);
        if (motion::reduceMotion())
            check(!light.phase(), "Reduce Motion shows no moving light");
        else
        {
            check(light.phase() == 0.0f, "The light starts at the edge on its first frame");
            light.updateAt(1008.0);
            check(light.phase() == 0.0f, "A 120 Hz display draws every other frame");
            light.updateAt(1800.0);
            check(light.phase() == 0.5f, "Half the crossing time is half the way");
            light.updateAt(2700.0);
            check(!light.phase(), "The light rests after it has crossed");
            light.updateAt(1000.0 + 3200.0 + 400.0);
            check(light.phase() == 0.25f, "After the rest it crosses again");
            motion::setEnabled(false);
            light.updateAt(5000.0);
            check(!light.phase(), "With motion off there is no light");
            motion::setEnabled(true);
        }
        light.setRunning(false);
        check(!light.running() && !light.phase(), "A stopped light is gone at once");

        juce::Image canvas(juce::Image::ARGB, 200, 40, true);
        {
            juce::Graphics g(canvas);
            paintSheen(g, canvas.getBounds().toFloat(), 4.0f, 0.5f, juce::Colours::white.withAlpha(0.3f), 0.35f);
        }
        const auto middle = canvas.getPixelAt(100, 20).getAlpha();
        check(middle > 60 && middle < 90, "The light keeps its translucency at its centre");
        check(canvas.getPixelAt(20, 20).getAlpha() == 0 && canvas.getPixelAt(180, 20).getAlpha() == 0, "The light is only its band");
    }
    {
        juce::Component window;
        window.setBounds(0, 0, 40, 40);
        window.addToDesktop(0);
        int frames = 0;
        motion::Tween t(window, [&frames] { ++frames; });
        const bool reduced = motion::reduceMotion();
        t.set(10.0f, motion::slow);
        if (!reduced)
        {
            t.updateAt(1000.0);
            t.updateAt(1000.0 + motion::slow / 2.0);
            const float half = t.value();
            check(half > 5.0f && half < 10.0f, "Half way through, an ease-out is past the midpoint");
            t.set(0.0f, motion::slow);
            check(t.value() == half && t.target() == 0.0f, "A new target retargets from the current value, no jump");
            t.updateAt(2000.0);
            t.updateAt(2000.0 + motion::slow);
            check(t.value() == 0.0f && !t.moving(), "A transition reaches its exact final value");
        }
        motion::setEnabled(false);
        t.set(4.0f, motion::slow);
        check(t.value() == 4.0f, "With motion off every transition is instant");
        motion::setEnabled(true);
        check(motion::duration(motion::slow) == (reduced ? 0 : motion::slow)
              && motion::duration(motion::fast, motion::Kind::colour) == motion::fast,
              "Reduce Motion stops moves and keeps fast colour fades");
        window.removeFromDesktop();
    }
    for (const auto& [name, number] : std::array<std::pair<const char*, int>, 26> {{

        { "body", metrics::body }, { "small", metrics::small }, { "heading", metrics::heading },
        { "toolGlyph", metrics::toolGlyph }, { "controlRadius", metrics::controlRadius }, { "panelRadius", metrics::panelRadius }, { "sectionGap", metrics::sectionGap },
        { "toolTarget", metrics::toolTarget }, { "controlHeight", metrics::controlHeight },
        { "nesting", metrics::nesting }, { "stripe", metrics::stripe }, { "channelWidth", metrics::channelWidth },
        { "channelGap", metrics::channelGap }, { "minimumHeaderWidth", metrics::minimumHeaderWidth },
        { "folderHeight", metrics::folderHeight }, { "transportHeight", metrics::transportHeight },
        { "menuBarHeight", metrics::menuBarHeight },
        { "inspectorWidth", metrics::inspectorWidth }, { "statusHeight", metrics::statusHeight },
        { "tabHeight", metrics::tabHeight }, { "workspacePadding", metrics::workspacePadding },
        { "minimumWindowWidth", metrics::minimumWindowWidth }, { "minimumWindowHeight", metrics::minimumWindowHeight },
        { "railWidth", metrics::railWidth }
    }})
        check((int) tokens["metrics"][name] == number, "Portable metrics match C++");
    for (const auto& [name, number] : std::array<std::pair<const char*, int>, 15> {{
        { "keybedWidth", roll::keybedWidth }, { "rulerHeight", roll::rulerHeight },
        { "pitchRowDefault", roll::pitchRowDefault }, { "pitchRowMinimum", roll::pitchRowMinimum },
        { "pitchRowMaximum", roll::pitchRowMaximum },
        { "handleWidth", roll::handleWidth }, { "playheadWidth", roll::playheadWidth },
        { "velocityLaneHeight", roll::velocityLaneHeight }, { "controllerLaneHeight", roll::controllerLaneHeight },
        { "laneMinimumHeight", roll::laneMinimumHeight }, { "laneMaximumHeight", roll::laneMaximumHeight },
        { "laneGutterHeight", roll::laneGutterHeight }, { "laneHeaderButton", roll::laneHeaderButton },
        { "velocityBarWidth", roll::velocityBarWidth }, { "minimumGridPixels", roll::minimumGridPixels }
    }})
        check((int) tokens["metrics"][name] == number, "Portable roll metrics match C++");
    const auto* tracks = tokens["tracks"].getArray();
    check(tracks != nullptr && tracks->size() == (int) colours::tracks.size(), "Portable track palette has nine colours");
    if (tracks && tracks->size() == (int) colours::tracks.size())
        for (size_t i = 0; i < colours::tracks.size(); ++i)
            check(juce::Colour::fromString("ff" + (*tracks)[(int) i]["colour"].toString().substring(1)) == colours::tracks[i], "Track palette matches C++");
    const auto* voices = tokens["voices"].getArray();
    check(voices != nullptr && voices->size() == (int) colours::voices.size(), "Portable voice palette has eight colours");
    if (voices && voices->size() == (int) colours::voices.size())
        for (size_t i = 0; i < colours::voices.size(); ++i)
            check(juce::Colour::fromString("ff" + (*voices)[(int) i].toString().substring(1)) == colours::voices[i], "Voice palette matches C++");

    const auto uiDirectory = file.getParentDirectory().getParentDirectory();
    // UI10: the library's foundations restate every palette colour and metric; they must match the C++.
    const auto foundations = uiDirectory.getChildFile("Library/foundations.md").loadFileAsString();
    check(foundations.startsWith("---\n"), "Library foundations exist with frontmatter");
    for (const auto& [name, c] : palette)
        check(foundations.containsIgnoreCase("| " + juce::String(name) + " |")
              && foundations.containsIgnoreCase("#" + c.toDisplayString(false)), "Library palette matches C++");
    for (const auto& c : colours::tracks)
        check(foundations.containsIgnoreCase("#" + c.toDisplayString(false)), "Library track palette matches C++");
    for (const auto& c : colours::voices)
        check(foundations.containsIgnoreCase("#" + c.toDisplayString(false)), "Library voice palette matches C++");
    const auto metricRow = [&foundations](const juce::String& name, int value)
    {
        for (const auto& line : juce::StringArray::fromLines(foundations))
            if (line.startsWith("| " + name + " |"))
                return line.fromFirstOccurrenceOf(name + " |", false, false).trim().upToFirstOccurrenceOf(" ", false, false)
                       == juce::String(value);
        return false;
    };
    for (const auto& [name, value] : std::array<std::pair<const char*, int>, 21> {{
        { "toolGlyph", metrics::toolGlyph }, { "controlRadius", metrics::controlRadius }, { "panelRadius", metrics::panelRadius }, { "sectionGap", metrics::sectionGap },
        { "toolTarget", metrics::toolTarget }, { "controlHeight", metrics::controlHeight }, { "nesting", metrics::nesting },
        { "stripe", metrics::stripe }, { "channelWidth", metrics::channelWidth }, { "channelGap", metrics::channelGap },
        { "minimumHeaderWidth", metrics::minimumHeaderWidth }, { "folderHeight", metrics::folderHeight },
        { "transportHeight", metrics::transportHeight }, { "menuBarHeight", metrics::menuBarHeight },
        { "inspectorWidth", metrics::inspectorWidth }, { "statusHeight", metrics::statusHeight },
        { "tabHeight", metrics::tabHeight }, { "workspacePadding", metrics::workspacePadding },
        { "minimumWindowWidth", metrics::minimumWindowWidth }, { "minimumWindowHeight", metrics::minimumWindowHeight },
        { "railWidth", metrics::railWidth }
    }})
        check(metricRow(name, value), "Library metrics match C++");
    for (const auto& [name, value] : std::array<std::pair<const char*, int>, 9> {{
        { "keybedWidth", roll::keybedWidth }, { "rulerHeight", roll::rulerHeight },
        { "handleWidth", roll::handleWidth }, { "playheadWidth", roll::playheadWidth },
        { "velocityLaneHeight", roll::velocityLaneHeight }, { "controllerLaneHeight", roll::controllerLaneHeight },
        { "laneGutterHeight", roll::laneGutterHeight }, { "laneHeaderButton", roll::laneHeaderButton },
        { "velocityBarWidth", roll::velocityBarWidth }
    }})
        check(metricRow(name, value), "Library roll metrics match C++");
    check(metricRow("minimumGridPixels", roll::minimumGridPixels), "Library grid density matches C++");

    // A linear slider's travel is a control edge, and it must read on both chrome surfaces: on the
    // window background and inside a panel. A single fill alone disappears on one of the two.
    LookAndFeel look;
    const auto travelImage = [&look](juce::Slider::SliderStyle style, juce::Colour surface, int w, int h)
    {
        juce::Slider slider(style, juce::Slider::NoTextBox);
        slider.setRange(-14.0, 0.0, 0.5);
        slider.setValue(-6.0, juce::dontSendNotification);
        slider.setSize(w, h);
        slider.setLookAndFeel(&look);
        juce::Image image(juce::Image::ARGB, w, h, true);
        {
            juce::Graphics g(image);
            g.fillAll(surface);
            slider.paintEntireComponent(g, false);
        }
        slider.setLookAndFeel(nullptr);
        return image;
    };
    const auto travelReads = [](const juce::Image& image)
    {
        int groove = 0, rim = 0;
        for (int y = 0; y < image.getHeight(); ++y)
            for (int x = 0; x < image.getWidth(); ++x)
            {
                const auto pixel = image.getPixelAt(x, y);
                if (pixel == colours::field) ++groove;
                if (pixel == colours::divider) ++rim;
            }
        return groove > 100 && rim > 100;
    };
    const auto horizontalOnBackground = travelImage(juce::Slider::LinearHorizontal, colours::background, 240, 26);
    const auto horizontalOnPanel = travelImage(juce::Slider::LinearHorizontal, colours::panel, 240, 26);
    const auto verticalOnPanel = travelImage(juce::Slider::LinearVertical, colours::panel, 26, 180);
    check(travelReads(horizontalOnBackground) && travelReads(horizontalOnPanel) && travelReads(verticalOnPanel),
          "Slider travel paints a flat field groove with a divider rim on every surface");
    check(count(verticalOnPanel, colours::peacock) > 700 && count(horizontalOnPanel, colours::peacock) > 400,
          "Both fader orientations use a solid cap");
    example::Gallery gallery;
    const auto image = gallery.createComponentSnapshot(gallery.getLocalBounds(), true, 1.0f);
    const auto output = juce::File(juce::String::fromUTF8(argv[2])).getChildFile("ComposerStylePreview.png");
    auto stream = output.createOutputStream();
    check(stream != nullptr, "Preview output opens");
    if (stream)
    {
        stream->setPosition(0); stream->truncate();
        check(juce::PNGImageFormat().writeImageToStream(image, *stream), "Native JUCE gallery renders to PNG");
    }
    const auto travelFile = juce::File(juce::String::fromUTF8(argv[2])).getChildFile("slider-travel.png");
    {
        juce::Image sheet(juce::Image::ARGB, 620, 420, true);
        {
            juce::Graphics g(sheet);
            g.fillAll(colours::background);
            g.drawImage(horizontalOnBackground, juce::Rectangle<float>(20, 20, 480, 52));
            g.setColour(colours::panel);
            g.fillRect(0, 90, 620, 330);
            g.drawImage(horizontalOnPanel, juce::Rectangle<float>(20, 110, 480, 52));
            g.drawImage(verticalOnPanel, juce::Rectangle<float>(540, 180, 52, 220));
        }
        juce::MemoryOutputStream travelStream;
        check(juce::PNGImageFormat().writeImageToStream(sheet, travelStream)
              && travelFile.replaceWithData(travelStream.getData(), travelStream.getDataSize()),
              "Render the slider travel on both surfaces");
    }
    {
        LookAndFeel look;
        const auto regular = look.getTypefaceForFont(font(13.0f)), bold = look.getTypefaceForFont(font(13.0f).boldened());
        std::cout << "Kit typeface: " << regular->getName() << " " << regular->getStyle() << " / " << bold->getName() << " " << bold->getStyle() << "\n";
        check(regular != nullptr && regular->getName() != "Lucida Grande" && regular->getName() == juce::Typeface::findSystemTypeface()->getName(),
              "The kit's sans is the system UI typeface");
        // Ink, not advance: the synthetic bold keeps the advances and thickens the strokes.
        juce::LookAndFeel::setDefaultLookAndFeel(&look);
        const auto ink = [](juce::Font f)
        {
            juce::Image image(juce::Image::ARGB, 120, 24, true);
            { juce::Graphics g(image); g.setColour(juce::Colours::white); g.setFont(f); g.drawText("Legato pass", 0, 0, 120, 24, juce::Justification::centredLeft); }
            double sum = 0;
            for (int y = 0; y < 24; ++y) for (int x = 0; x < 120; ++x) sum += image.getPixelAt(x, y).getFloatAlpha();
            return sum;
        };
        const auto plain = ink(font(13.0f)), heavy = ink(font(13.0f).boldened());
        juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
        check(bold != nullptr && bold->getName() == regular->getName() && heavy > plain * 1.1, "Bold text is the system typeface, emboldened");
    }
    check(isDestructiveMenuLabel("Delete take") && isDestructiveMenuLabel("Remove insert") && isDestructiveMenuLabel("Clear MIDI (CC 64)")
              && isDestructiveMenuLabel("Delete") && isDestructiveMenuLabel(juce::String::fromUTF8("Delete…")),
          "Delete, Remove and Clear entries are destructive");
    check(!isDestructiveMenuLabel("Deleted notes") && !isDestructiveMenuLabel("Reset Track Colour") && !isDestructiveMenuLabel("Use whole take")
              && !isDestructiveMenuLabel("Removal"),
          "Other entries are not destructive");
    {
        // The part menu of the D66 board, painted by the kit's menu functions as PopupMenu lays it out.
        LookAndFeel look;
        juce::LookAndFeel::setDefaultLookAndFeel(&look);
        juce::Typeface::clearTypefaceCache();
        check(look.getPopupMenuFont().getHeight() == 13.0f
              && look.getPopupMenuFont().getTypefacePtr()->getName() == juce::Typeface::findSystemTypeface()->getName(),
              "Popup rows use the 13 px system face in the rendered menu");
        {
            juce::Slider slider;
            makeValueSlider(slider, 10.0, false);
            std::unique_ptr<juce::Label> value(look.createSliderTextBox(slider));
            const auto room = slider.getTextBoxWidth() - look.getLabelBorderSize(*value).getLeftAndRight();
            check(value->getFont().getHeight() == 12.0f
                  && juce::GlyphArrangement::getStringWidthInt(value->getFont(), juce::String::fromUTF8("± 100 ms")) <= room,
                  "Humanize displays the full timing range with its unit");
        }
        struct Row { juce::String text, key; bool separator = false, sub = false, tick = false, hot = false, enabled = true; };
        const std::vector<Row> rows { { juce::String::fromUTF8("Rename…"), juce::String::fromUTF8("⌘R") }, { juce::String::fromUTF8("Colour…") }, { "Split at playhead", "S" }, { "Duplicate", juce::String::fromUTF8("⌘D") },
            { {}, {}, true }, { "Takes", {}, false, true, false, true }, { {}, {}, true }, { "Show take lanes", {}, false, false, true },
            { "Flatten comp", {}, false, false, false, false, false }, { {}, {}, true }, { "Delete", juce::String::fromUTF8("⌫") } };
        const int border = look.getPopupMenuBorderSize();
        int width = 0, height = 0;
        for (const auto& row : rows)
        {
            int w = 0, h = 0;
            look.getIdealPopupMenuItemSize(row.key.isEmpty() ? row.text : row.text + "   " + row.key, row.separator, 0, w, h);
            width = std::max(width, w);
            height += h;
        }
        check(width > 0 && height == 8 * 26 + 3 * 9, "Menu rows are 26 pixels, separators 9");
        juce::Image sheet(juce::Image::ARGB, width + 2 * border + 40, height + 2 * border + 40, true);
        {
            juce::Graphics g(sheet);
            g.fillAll(colours::background);
            g.setOrigin(20, 20);
            look.drawPopupMenuBackground(g, width + 2 * border, height + 2 * border);
            int y = border;
            for (const auto& row : rows)
            {
                int w = 0, h = 0;
                look.getIdealPopupMenuItemSize(row.text, row.separator, 0, w, h);
                look.drawPopupMenuItem(g, { border, y, width, h }, row.separator, row.enabled, row.hot, row.tick, row.sub,
                                       row.text, row.key, nullptr, nullptr);
                y += h;
            }
        }
        // The Delete row's label is danger; the highlighted Takes row is peacock.
        const auto deleteY = 20 + border + 8 * 26 + 3 * 9 - 13;
        bool danger = false;
        for (int x = 20 + border + 22; x < 20 + border + 60; ++x)
            danger |= sheet.getPixelAt(x, deleteY).getRed() > 150 && sheet.getPixelAt(x, deleteY).getGreen() < 150;
        check(danger, "A destructive entry paints its label in danger");
        check(sheet.getPixelAt(20 + border + width / 2, 20 + border + 4 * 26 + 9 + 13) == colours::peacock, "The highlighted row is peacock");
        juce::MemoryOutputStream menuStream;
        const auto menuFile = juce::File(juce::String::fromUTF8(argv[2])).getChildFile("context-menu.png");
        check(juce::PNGImageFormat().writeImageToStream(sheet, menuStream) && menuFile.replaceWithData(menuStream.getData(), menuStream.getDataSize()),
              "Render the context menu");
        juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
        juce::Typeface::clearTypefaceCache();
    }
    // UI16: appearance themes — parsing fallback, contrast floors, token parity, live switching and snapshots.
    {
        check(parseTheme({}) == Theme::dark && parseTheme("unknown") == Theme::dark
              && parseTheme("dark") == Theme::dark && parseTheme("light") == Theme::light
              && parseTheme("grey") == Theme::grey && parseTheme("gray") == Theme::grey,
              "UI16: theme parser handles all choices and falls back to Composer Dark");
        for (const auto theme : { Theme::dark, Theme::light, Theme::grey })
        {
            const auto& p = paletteFor(theme);
            check(contrast(p.text, p.panel) >= 4.5 && contrast(p.text, p.background) >= 4.5 && contrast(p.text, p.field) >= 4.5,
                  "UI16: primary text meets 4.5:1 on every surface");
            check(contrast(p.secondary, p.background) >= 4.5 && contrast(p.secondary, p.panel) >= 4.5 && contrast(p.secondary, p.field) >= 4.5,
                  "UI16: secondary text meets 4.5:1 on every surface");
            check(contrast(p.accent, p.panel) >= 3.0 && contrast(p.accent, p.field) >= 3.0,
                  "UI16: accent meets 3:1 contrast");
            check(contrast(foregroundFor(p.peacock), p.peacock) >= 4.5,
                  "UI16: foreground on peacock meets 4.5:1");
            check(contrast(p.danger, p.field) >= 4.5 && contrast(p.danger, p.panel) >= 4.5,
                  "UI16: danger meets 4.5:1 on panel and field");
            check(contrast(p.disabled, p.field) >= 3.5 && contrast(p.secondary, p.field) > 1.5 * contrast(p.disabled, p.field),
                  "UI16: disabled stays readable and clearly below secondary");
            check(contrast(p.controlEdge, p.panel) >= 1.8 && contrast(p.controlEdge, p.field) >= 1.5,
                  "UI16: control edge separates fields from their surface");
        }
        for (const auto& [key, theme] : { std::pair { "light", Theme::light }, std::pair { "grey", Theme::grey } })
        {
            const auto& p = paletteFor(theme);
            const auto& t = tokens["themes"][key]["colours"];
            const std::array<std::pair<const char*, juce::Colour>, 27> roles {{
                { "background", p.background }, { "panel", p.panel }, { "canvas", p.canvas }, { "field", p.field },
                { "text", p.text }, { "secondary", p.secondary }, { "disabled", p.disabled }, { "accent", p.accent },
                { "peacock", p.peacock }, { "oxblood", p.oxblood }, { "danger", p.danger }, { "solo", p.solo },
                { "divider", p.divider }, { "grid", p.grid }, { "barLine", p.barLine }, { "cap", p.cap },
                { "capLight", p.capLight }, { "capDark", p.capDark }, { "globalHeader", p.globalHeader },
                { "globalLane", p.globalLane }, { "automationHeader", p.automationHeader },
                { "automationLane", p.automationLane }, { "automationOutside", p.automationOutside },
                { "outOfScale", p.outOfScale }, { "sidechain", p.sidechain }, { "midi", p.midi }, { "create", p.create }
            }};
            for (const auto& [name, c] : roles)
                check(juce::Colour::fromString("ff" + t[name].toString().substring(1)) == c, "UI16: portable theme tokens match C++");
        }
        LookAndFeel dynamicLook;
        ToolButton tool(Icon::play, "Play");
        tool.setActiveColour(colours::accent);
        tool.setRestColour(colours::create);
        MuteSoloButton mute(false);
        SegmentedControl segments({ "Dark", "Light", "Grey" });
        juce::TextEditor editor;
        editor.setLookAndFeel(&dynamicLook);
        editor.setText("Tempo", false);
        editor.setTextToShowWhenEmpty("Search", colours::disabled);
        setTheme(Theme::light);
        check(currentTheme() == Theme::light && colours::background == paletteFor(Theme::light).background
              && dynamicLook.findColour(juce::ResizableWindow::backgroundColourId) == paletteFor(Theme::light).background
              && tool.getActiveColour() == paletteFor(Theme::light).accent,
              "UI16: switching to Composer Light updates live palette, LookAndFeel and dynamic controls");
        refreshComponentTheme(mute, Theme::dark, Theme::light);
        refreshComponentTheme(segments, Theme::dark, Theme::light);
        refreshComponentTheme(editor, Theme::dark, Theme::light);
        check(mute.findColour(juce::TextButton::buttonOnColourId) == paletteFor(Theme::light).oxblood
              && segments.segment(0).findColour(juce::TextButton::buttonOnColourId) == paletteFor(Theme::light).peacock
              && segments.segment(0).findColour(juce::TextButton::textColourOnId) == foregroundFor(paletteFor(Theme::light).peacock),
              "UI16: existing buttons and segmented controls refresh their stored colours on theme switch");
        // Piano roll on Composer Light: black keys stay dark and white pitch rows stay lighter than black pitch rows.
        {
            juce::Image kb(juce::Image::ARGB, 56, 144, true);
            { juce::Graphics g(kb); paintKeybed(g, kb.getBounds(), 60, 71, 12); }
            const auto cs = keybedKeyBounds(kb.getBounds(), 61, 60, 71, 12);
            check(cs && kb.getPixelAt(10, juce::roundToInt(cs->getCentreY())).getPerceivedBrightness() < 0.25f,
                  "UI16: black piano keys stay dark on Composer Light");
            juce::Image rows(juce::Image::ARGB, 80, 24, true);
            { juce::Graphics g(rows); paintPitchRows(g, rows.getBounds(), 60, 61, 12); }
            check(rows.getPixelAt(20, 18).getPerceivedBrightness() > rows.getPixelAt(20, 6).getPerceivedBrightness(),
                  "UI16: white pitch rows stay lighter than black pitch rows on Composer Light");
        }
        // Render real-component gallery snapshots for Composer Light and Composer Grey.
        for (const auto& [theme, filename] : { std::pair { Theme::light, "ComposerStylePreview-light.png" },
                                               std::pair { Theme::grey, "ComposerStylePreview-grey.png" } })
        {
            setTheme(theme);
            example::Gallery themedGallery;
            const auto snap = themedGallery.createComponentSnapshot(themedGallery.getLocalBounds(), true, 1.0f);
            juce::MemoryOutputStream out;
            const auto dest = juce::File(juce::String::fromUTF8(argv[2])).getChildFile(filename);
            check(juce::PNGImageFormat().writeImageToStream(snap, out) && dest.replaceWithData(out.getData(), out.getDataSize()),
                  "UI16: themed gallery renders to PNG");
        }
        editor.setLookAndFeel(nullptr);
        setTheme(Theme::dark);
        check(currentTheme() == Theme::dark && colours::background == paletteFor(Theme::dark).background,
              "UI16: switching back to Composer Dark restores default palette");
    }
    // ChannelNameLabel: text is optically centred vertically and horizontally inside both
    // inspector (18 px controlBody) and mixer (22 px) name boxes.
    {
        struct Case { const char* text; int width; int labelH; int boxH; juce::BorderSize<int> border; };
        const Case cases[] {
            { "Traccia 2", 90, 20, 18, { 0, 4, 2, 4 } },
            { "Master", 90, 20, 18, { 0, 4, 2, 4 } },
            { "Piano", 78, 22, 22, { 0, 4, 0, 4 } },
            { "Violini I", 78, 22, 22, { 0, 4, 0, 4 } },
            { "Contrabbassi", 78, 22, 22, { 0, 4, 0, 4 } },
        };
        for (const auto& c : cases)
        {
            ChannelNameLabel label;
            label.setText(c.text, juce::dontSendNotification);
            label.setBorderSize(c.border);
            label.setColour(juce::Label::textColourId, juce::Colours::black);
            label.setSize(c.width, c.labelH);
            juce::Image img(juce::Image::ARGB, c.width, c.labelH, true);
            {
                juce::Graphics g(img);
                g.fillAll(juce::Colours::white);
                label.paint(g);
            }
            int minY = c.boxH, maxY = -1, minX = c.width, maxX = -1;
            for (int y = 0; y < c.boxH; ++y)
                for (int x = 0; x < c.width; ++x)
                    if (img.getPixelAt(x, y).getPerceivedBrightness() < 0.65f)
                    {
                        minY = juce::jmin(minY, y); maxY = juce::jmax(maxY, y);
                        minX = juce::jmin(minX, x); maxX = juce::jmax(maxX, x);
                    }
            const int topGap = minY, botGap = (c.boxH - 1) - maxY;
            const int leftGap = minX, rightGap = (c.width - 1) - maxX;
            check(maxY >= minY && std::abs(topGap - botGap) <= 1 && std::abs(leftGap - rightGap) <= 1,
                  "ChannelNameLabel: resting text is optically centred in the name box");
        }
    }
    // D144: names shortened to their room stay different and keep their numbers.
    {
        const auto bold = font(metrics::heading).boldened();
        const auto width = [&](const juce::String& s) { return juce::GlyphArrangement::getStringWidth(bold, s); };
        const auto shorten = [&](const juce::String& s, float room) { return shortenName(bold, s, room); };
        const juce::StringArray names { "Violins I Legato", "Violins I Staccato", "Violins II Legato", "Violins II Staccato", "Violas Legato",
                                        "Violoncelli Legato", "Contrabbassi Legato", "Contrabassoon Legato", "Horns 1-2 Sustain", "Horns 3-4 Sustain" };
        juce::StringArray seen;
        for (const auto& name : names)
        {
            const auto shown = shorten(name, 72.0f);
            std::cout << "  D144 " << name << " -> " << shown << " | " << shortenNameLines(bold, name, 74.0f, 2).joinIntoString(" / ") << "\n";
            check(width(shown) <= 72.0f && !seen.contains(shown), "D144: names that differ stay different at 72 px");
            seen.add(shown);
        }
        check(shorten(names[8], 72.0f).contains("1-2") && shorten(names[9], 72.0f).contains("3-4") && shorten(names[2], 72.0f).contains("II"),
              "D144: numbers and Roman numerals are never cut");
        check(shorten("Violins I Legato", 72.0f).startsWith("Vln. I ") && shorten("violas legato", 72.0f).startsWith("Vla. "),
              "D144: the instruments that collide take their usual abbreviation");
        check(shorten("Violins I Legato", 400.0f) == "Violins I Legato" && shorten("  Odd  spacing ", 400.0f) == "  Odd  spacing ",
              "D144: a name that fits is unchanged");
        check(shorten({}, 72.0f).isEmpty() && shorten("Piano", 0.0f).isEmpty(), "D144: no name and no room");
        const juce::StringArray odd { "Glockenspiel", "Solo Cello (close mic)", juce::String::fromUTF8("Fl\xc3\xbbtes tr\xc3\xa8s \xc3\xa9loign\xc3\xa9""es"), "((((((((((((((((((((((((",
                                      "12345678901234567890123", juce::String::repeatedString("Orchestra 1-2 ", 40), "I II III IV V VI VII VIII IX X XI XII" };
        for (const auto& name : odd)
            for (const float room : { 10.0f, 40.0f, 72.0f, 120.0f })
            {
                check(width(shorten(name, room)) <= room, "D144: a shortened name never exceeds its room");
                const auto lines = shortenNameLines(bold, name, room, 2);
                check(lines.size() >= 1 && lines.size() <= 2, "D144: one or two lines");
                for (const auto& line : lines) check(width(line) <= room, "D144: a line never exceeds its room");
            }
        check(shortenNameLines(bold, "Violins I Staccato", 74.0f, 2) == juce::StringArray { "Violins I", "Staccato" }
                  && shortenNameLines(bold, "Violins I Legato", 74.0f, 2) == juce::StringArray { "Violins I", "Legato" }
                  && shortenNameLines(bold, "Violoncelli 12", 74.0f, 2) == juce::StringArray { "Violoncelli", "12" }
                  && shortenNameLines(bold, "Piano", 74.0f, 2) == juce::StringArray { "Piano" },
              "D144: two lines break at the space that loses the least, and a name that fits keeps one");
        ChannelNameLabel label;
        label.setText("Violins I Staccato", juce::dontSendNotification);
        label.setBorderSize({ 0, 4, 0, 4 });
        label.setShortenedLines(2);
        label.setSize(82, 36);
        check(label.shownLines().size() == 2 && label.getText() == "Violins I Staccato"
                  && label.getLocalBounds().toFloat().contains(label.lineArea(0, 2).getUnion(label.lineArea(1, 2))),
              "D144: the mixer's label shows two lines inside its box and keeps the full name");
    }
    // D149: the track icons.
    {
        const auto& icons = trackIcon::all();
        check(icons.size() == 225 && trackIcon::families().size() == 12, "D149: 137 drawings and 88 ensembles in 12 families");
        juce::StringArray ids;
        for (const auto& icon : icons)
        {
            check(!ids.contains(icon.id) && trackIcon::find(icon.id) == &icon && icon.name.isNotEmpty(), "D149: every identifier is unique: " + icon.id);
            ids.add(icon.id);
            juce::Image image(juce::Image::ARGB, 80, 80, true, juce::SoftwareImageType());
            { juce::Graphics g(image); check(drawTrackIcon(g, icon.id, { 20, 20, 40, 40 }, juce::Colours::black), "D149: draws " + icon.id); }
            int inside = 0, outside = 0;
            for (int y = 0; y < 80; ++y)
                for (int x = 0; x < 80; ++x)
                    if (image.getPixelAt(x, y).getAlpha() > 24)
                        ++(juce::Rectangle<int>(20, 20, 40, 40).contains(x, y) ? inside : outside);
            check(inside > 60 && outside == 0, "D149: " + icon.id + " stays inside its square (" + juce::String(inside) + ", " + juce::String(outside) + ")");
        }
        juce::Image blank(juce::Image::ARGB, 40, 40, true, juce::SoftwareImageType());
        juce::Graphics g(blank);
        check(!drawTrackIcon(g, "theremin", { 0, 0, 40, 40 }, juce::Colours::black) && !drawTrackIcon(g, {}, { 0, 0, 40, 40 }, juce::Colours::black)
                  && !drawTrackIcon(g, "star.ensemble", { 0, 0, 40, 40 }, juce::Colours::black) && trackIcon::find("theremin") == nullptr,
              "D149: an identifier this version does not know draws nothing");
        const auto finds = [&](const char* query, const char* id) { return trackIcon::matches(*trackIcon::find(id), query); };
        check(finds("viole", "viola.ensemble") && finds("Chitarra", "electricGuitar") && finds("horn ens", "horn.ensemble") && finds("", "star")
                  && finds("stella", "star") && finds("brass", "tuba") && !finds("viole", "violin") && !finds("horn ens", "horn"),
              "D149: search in English and Italian, singular and plural");
        const std::pair<const char*, const char*> names[] {
            { "Violin", "violin" }, { "Violins I Legato", "violin.ensemble" }, { "Vln. II", "violin" }, { "Vlns. II", "violin.ensemble" }, { "Violini II", "violin.ensemble" },
            { "Vla. 1-2", "viola.ensemble" }, { "Viole pizz", "viola.ensemble" }, { "Solo Cello", "cello" }, { "Celli", "cello.ensemble" }, { "Vc.", "cello" },
            { "Bass", "doubleBass" }, { "Basses", "doubleBass.ensemble" }, { "Contrabbassi", "doubleBass.ensemble" }, { "Bass Clarinet", "bassClarinet" }, { "Bass Drum", "bassDrum" },
            { "Bass Guitar", "bassGuitar" }, { "Basso elettrico", "bassGuitar" }, { "Synth Bass", "synthBass" }, { "Bass Trombones", "bassTrombone.ensemble" },
            { "Corno", "horn" }, { "Corni 1-4", "horn.ensemble" }, { "Corno inglese", "englishHorn" }, { "Cor Anglais", "englishHorn" }, { "Horns 1-4 Sustain", "horn.ensemble" }, { "Hn. 1+2", "horn.ensemble" }, { "Cor. I/II", "horn.ensemble" },
            { "Flauti", "flute.ensemble" }, { "Fl. 1", "flute" }, { "Flauto dolce", "recorder" }, { "Pan Flute", "panFlute" }, { "Ob. 1, 2", "oboe.ensemble" }, { "Cl1", "clarinet" }, { "Fg.", "bassoon" }, { "Controfagotto", "contrabassoon" },
            { "Tpt. 1 e 2", "trumpet.ensemble" }, { "Tbn.", "trombone" }, { "Timpani", "timpani" }, { "Violin Section", "violin.ensemble" }, { "Solo Violins", "violin" }, { "Cello Texture", "cello" }, { "Modular Drone", "modularSynth" },
            { "Strings", "strings" }, { "Archi", "strings" }, { "Coro", "choir" }, { "Drums", "drumKit" }, { "Piano", "grandPiano" }, { "Chitarra classica", "classicalGuitar" }, { "Cinematic Strings Violas", "viola.ensemble" },
            { "Audio 3", "" }, { "MIDI 1", "" }, { "Night Sun", "" }, { "", "" }, { "1-4", "" }, { "Violante", "" } };
        for (const auto& [name, id] : names)
            check(trackIcon::fromName(name) == id, "D149: \"" + juce::String(name) + "\" gives " + (*id != 0 ? id : "no icon") + ", not " + trackIcon::fromName(name));
        if (argc > 2)
        {
            // The whole set at the header's and the mixer's sizes, to look at beside the approved board.
            juce::Image sheet(juce::Image::ARGB, 24 * 44, 10 * 44, true);
            juce::Graphics s(sheet);
            s.fillAll(colours::panel);
            for (size_t i = 0; i < icons.size(); ++i)
                drawTrackIcon(s, icons[i].id, juce::Rectangle<float>(32, 32).withPosition(6.0f + 44.0f * static_cast<float>(i % 24), 6.0f + 44.0f * static_cast<float>(i / 24)), colours::text);
            juce::FileOutputStream out(juce::File(argv[2]).getChildFile("track-icons.png"));
            if (out.openedOk()) { out.setPosition(0); out.truncate(); juce::PNGImageFormat().writeImageToStream(sheet, out); }
        }
    }
    std::cout << (failures == 0 ? "PASS" : "FAIL") << ": geometry, preview mapping, contrast, tool state, token parity and native render\n";
    return failures == 0 ? 0 : 1;
}
