#include "MidiFunctionsDrawer.h"

namespace composer
{
namespace
{
constexpr int gridValues[] { 1, 2, 4, 8, 16, 32, 64 };
constexpr int padX = 12, indent = 18, captionWidth = 64, rowHeight = 28, headerHeight = 28;

juce::String valueName(int v) { return "1/" + juce::String(v); }

int clampValue(int v) { return std::find(std::begin(gridValues), std::end(gridValues), v) != std::end(gridValues) ? v : 16; }
grid::Feel feelFrom(int f) { return f == 1 ? grid::Feel::triplet : f == 2 ? grid::Feel::dotted : grid::Feel::straight; }
int feelIndex(grid::Feel f) { return f == grid::Feel::triplet ? 1 : f == grid::Feel::dotted ? 2 : 0; }

// A chevron from the kit set; pointing left is the same glyph mirrored.
struct Chevron final : juce::Button
{
    Chevron(const juce::String& name, bool l) : juce::Button(name), left(l) { setTitle(name); }
    void paintButton(juce::Graphics& g, bool over, bool down) override
    {
        const auto r = getLocalBounds().toFloat().withSizeKeepingCentre(style::metrics::toolGlyph, style::metrics::toolGlyph);
        juce::Graphics::ScopedSaveState keep(g);
        if (left) g.addTransform(juce::AffineTransform::scale(-1.0f, 1.0f, r.getCentreX(), r.getCentreY()));
        style::drawIcon(g, style::Icon::chevronRight, r, over || down ? palette::text : palette::secondary);
    }
    bool left;
};
}

// ---- Settings -----------------------------------------------------------------------------------

juce::String MidiFunctionsDrawer::toJson(const Settings& s)
{
    auto* o = new juce::DynamicObject();
    const auto& q = s.quantize;
    o->setProperty("qValue", q.value); o->setProperty("qFeel", feelIndex(q.feel)); o->setProperty("qSnap", s.quantizeFollowsSnap);
    o->setProperty("qStrength", q.strength); o->setProperty("qSwing", q.swing); o->setProperty("qWindow", q.window);
    o->setProperty("qDead", q.deadZone); o->setProperty("qLength", static_cast<int>(q.length));
    o->setProperty("qFixed", q.fixedValue); o->setProperty("qFixedFeel", feelIndex(q.fixedFeel));
    const auto& h = s.humanize;
    o->setProperty("hTiming", h.timing); o->setProperty("hVelocity", h.velocity); o->setProperty("hCC", h.controllers);
    o->setProperty("hChords", h.keepChords); o->setProperty("hMs", h.timingMs); o->setProperty("hVel", h.velocityAmount);
    o->setProperty("hCCAmount", h.controllerAmount);
    o->setProperty("tSemi", s.transpose.semitones); o->setProperty("tOct", s.transpose.octaves); o->setProperty("tScale", s.transpose.inScale);
    const auto& n = s.noteOperator;
    o->setProperty("oGrid", n.byGrid); o->setProperty("oCount", n.count); o->setProperty("oValue", n.gridValue);
    o->setProperty("oFeel", feelIndex(n.gridFeel)); o->setProperty("oCurve", n.curve); o->setProperty("oGate", n.gate);
    o->setProperty("oVelStart", n.velocityStart); o->setProperty("oVelEnd", n.velocityEnd);
    o->setProperty("sUp", s.strum.up); o->setProperty("sMs", s.strum.ms);
    o->setProperty("pDir", static_cast<int>(s.scaleDirection));
    juce::String open;
    for (auto b : s.open) open << (b ? "1" : "0");
    o->setProperty("open", open); o->setProperty("collapsed", s.collapsed);
    return juce::JSON::toString(juce::var(o), true);
}

MidiFunctionsDrawer::Settings MidiFunctionsDrawer::fromJson(const juce::String& text)
{
    Settings s;
    const auto v = juce::JSON::parse(text);
    if (!v.isObject()) return s;
    // Values come from a file: every field is clamped to what the controls can hold.
    const auto num = [&v](const char* key, double fallback, double low, double high)
    { return v.hasProperty(key) ? std::clamp(static_cast<double>(v[key]), low, high) : fallback; };
    const auto flag = [&v](const char* key, bool fallback) { return v.hasProperty(key) ? static_cast<bool>(v[key]) : fallback; };
    auto& q = s.quantize;
    q.value = clampValue(static_cast<int>(num("qValue", 16, 1, 64)));
    q.feel = feelFrom(static_cast<int>(num("qFeel", 0, 0, 2)));
    s.quantizeFollowsSnap = flag("qSnap", true);
    q.strength = num("qStrength", 1, 0, 1); q.swing = num("qSwing", 0, 0, 1);
    q.window = num("qWindow", 1, 0, 1); q.deadZone = num("qDead", 0, 0, 1);
    q.length = static_cast<midifn::LengthMode>(static_cast<int>(num("qLength", 0, 0, 2)));
    q.fixedValue = clampValue(static_cast<int>(num("qFixed", 8, 1, 64)));
    q.fixedFeel = feelFrom(static_cast<int>(num("qFixedFeel", 0, 0, 2)));
    auto& h = s.humanize;
    h.timing = flag("hTiming", true); h.velocity = flag("hVelocity", true); h.controllers = flag("hCC", false);
    h.keepChords = flag("hChords", true); h.timingMs = num("hMs", 10, 0, 100);
    h.velocityAmount = static_cast<int>(num("hVel", 8, 0, 64)); h.controllerAmount = static_cast<int>(num("hCCAmount", 4, 0, 64));
    s.transpose.semitones = static_cast<int>(num("tSemi", 0, -48, 48));
    s.transpose.octaves = static_cast<int>(num("tOct", 0, -4, 4));
    s.transpose.inScale = flag("tScale", false);
    auto& n = s.noteOperator;
    n.byGrid = flag("oGrid", false); n.count = static_cast<int>(num("oCount", 4, 2, 64));
    n.gridValue = clampValue(static_cast<int>(num("oValue", 16, 1, 64)));
    n.gridFeel = feelFrom(static_cast<int>(num("oFeel", 0, 0, 2)));
    n.curve = num("oCurve", 0, -100, 100); n.gate = num("oGate", 1, 0.01, 1);
    n.velocityStart = num("oVelStart", 1, 0.01, 2); n.velocityEnd = num("oVelEnd", 1, 0.01, 2);
    s.strum.up = flag("sUp", true); s.strum.ms = num("sMs", 30, 0, 200);
    s.scaleDirection = static_cast<chord::ScaleDirection>(static_cast<int>(num("pDir", 0, 0, 2)));
    const auto open = v["open"].toString();
    for (size_t i = 0; i < s.open.size(); ++i) s.open[i] = static_cast<int>(i) < open.length() ? open[static_cast<int>(i)] == '1' : s.open[i];
    s.collapsed = flag("collapsed", false);
    return s;
}

// ---- Parts --------------------------------------------------------------------------------------

struct MidiFunctionsDrawer::SectionHeader final : juce::Button
{
    explicit SectionHeader(const juce::String& name) : juce::Button(name) { setTitle(name); }
    void paintButton(juce::Graphics& g, bool over, bool) override
    {
        style::drawDisclosure(g, juce::Rectangle<float>(16.0f, 16.0f).withCentre({ 6.0f, 14.0f }), open, over ? palette::text : palette::secondary);
        g.setColour(palette::text);
        g.setFont(style::font(style::metrics::small).boldened());
        g.drawText(getName(), 18, 0, getWidth() - 18, getHeight(), juce::Justification::centredLeft);
        if (previewing)
        {
            g.setColour(palette::accent);
            g.setFont(style::font(style::metrics::small).boldened());
            g.drawText("PREVIEW", getLocalBounds(), juce::Justification::centredRight);
        }
    }
    bool open = false, previewing = false;
};

// The Note operator's repeats for the current values, on a nominal one-beat note.
struct MidiFunctionsDrawer::CurveStrip final : juce::Component
{
    void paint(juce::Graphics& g) override
    {
        g.setColour(palette::canvas);
        g.fillRoundedRectangle(getLocalBounds().toFloat(), 2.0f);
        const auto repeats = midifn::split({ 0.0, 1.0, 60, 100 }, settings, 4.0);
        const auto w = static_cast<float>(getWidth() - 8), h = static_cast<float>(getHeight() - 8);
        g.setColour(palette::selection);
        for (const auto& r : repeats)
        {
            const auto height = std::max(2.0f, h * static_cast<float>(r.velocity) / 127.0f);
            g.fillRoundedRectangle(4.0f + w * static_cast<float>(r.start), 4.0f + h - height,
                                   std::max(2.0f, w * static_cast<float>(r.length)), height, 2.0f);
        }
    }
    midifn::OperatorSettings settings;
};

struct MidiFunctionsDrawer::Body final : juce::Component
{
    explicit Body(MidiFunctionsDrawer& o) : owner(o)
    {
        for (auto* c : std::initializer_list<juce::Component*> { &collapse, &quantizeHeader, &humanizeHeader, &transposeHeader, &operatorHeader, &strumHeader, &legatoHeader, &scaleHeader })
            addAndMakeVisible(c);
        quantizeHeader.onClick = [this] { toggle(0); };
        humanizeHeader.onClick = [this] { toggle(1); };
        transposeHeader.onClick = [this] { toggle(2); };
        operatorHeader.onClick = [this] { toggle(3); };
        strumHeader.onClick = [this] { toggle(4); };
        legatoHeader.onClick = [this] { toggle(5); };
        scaleHeader.onClick = [this] { toggle(6); };
        scaleHeader.setTooltip("Move out-of-scale notes onto the scale in force where each note starts");
        collapse.onClick = [this] { if (owner.onToggleCollapsed) owner.onToggleCollapsed(); };

        // Quantize.
        gridBox.addItem("Snap", 1);
        for (int i = 0; i < 7; ++i) gridBox.addItem(valueName(gridValues[i]), i + 2);
        gridBox.setTitle("Quantize grid");
        gridBox.onChange = [this]
        {
            auto& q = owner.value;
            const auto id = gridBox.getSelectedId();
            q.quantizeFollowsSnap = id == 1;
            if (id > 1) q.quantize.value = gridValues[id - 2];
            owner.changed(Function::quantize);
        };
        feelPair(gridTriplet, gridDotted, [this] { return &owner.value.quantize.feel; }, Function::quantize);
        percent(strength, "Strength", [this] { return &owner.value.quantize.strength; }, 100);
        percent(swing, "Swing", [this] { return &owner.value.quantize.swing; }, 0);
        percent(window, "Window", [this] { return &owner.value.quantize.window; }, 100);
        percent(deadZone, "Dead zone", [this] { return &owner.value.quantize.deadZone; }, 0);
        choices(lengthButtons, { "Keep", "End", "Fixed" }, [this](int i)
        { owner.value.quantize.length = static_cast<midifn::LengthMode>(i); owner.changed(Function::quantize); });
        for (int i = 0; i < 7; ++i)
        {
            fixedBox.addItem(valueName(gridValues[i]), i * 3 + 1);
            fixedBox.addItem(valueName(gridValues[i]) + "T", i * 3 + 2);
            fixedBox.addItem(valueName(gridValues[i]) + ".", i * 3 + 3);
        }
        fixedBox.setTitle("Fixed length");
        fixedBox.onChange = [this]
        {
            const auto index = fixedBox.getSelectedId() - 1;
            if (index < 0) return;
            owner.value.quantize.fixedValue = gridValues[index / 3];
            owner.value.quantize.fixedFeel = feelFrom(index % 3);
            owner.changed(Function::quantize);
        };

        // Humanize.
        check(timingCheck, [this] { return &owner.value.humanize.timing; });
        check(velocityCheck, [this] { return &owner.value.humanize.velocity; });
        check(ccCheck, [this] { return &owner.value.humanize.controllers; });
        check(chordsCheck, [this] { return &owner.value.humanize.keepChords; });
        number(timing, "Timing amount", 0, 100, [this](double v) { owner.value.humanize.timingMs = v; }, Function::humanize, 10);
        timing.textFromValueFunction = [](double v) { return juce::String::fromUTF8("\xc2\xb1 ") + juce::String(juce::roundToInt(v)) + " ms"; };
        number(velocity, "Velocity amount", 0, 64, [this](double v) { owner.value.humanize.velocityAmount = juce::roundToInt(v); }, Function::humanize, 8);
        velocity.textFromValueFunction = [](double v) { return juce::String::fromUTF8("\xc2\xb1 ") + juce::String(juce::roundToInt(v)); };
        number(controllers, "Controller amount", 0, 64, [this](double v) { owner.value.humanize.controllerAmount = juce::roundToInt(v); }, Function::humanize, 4);
        controllers.textFromValueFunction = velocity.textFromValueFunction;
        randomButton.setTitle("Random");
        randomButton.setTooltip("Draw new random offsets");
        randomButton.onClick = [this] { owner.randomSeed = juce::Random::getSystemRandom().nextInt64(); owner.changed(Function::humanize); };
        addAndMakeVisible(randomButton);

        // Transpose.
        choices(modeButtons, { "Chromatic", "In scale" }, [this](int i)
        { owner.value.transpose.inScale = i == 1; owner.changed(Function::transpose); });
        number(semitones, "Semitones", -48, 48, [this](double v) { owner.value.transpose.semitones = juce::roundToInt(v); }, Function::transpose, 0, true);
        semitones.textFromValueFunction = [](double v) { const auto i = juce::roundToInt(v); return (i > 0 ? "+" : "") + juce::String(i); };
        number(octaves, "Octaves", -4, 4, [this](double v) { owner.value.transpose.octaves = juce::roundToInt(v); }, Function::transpose, 0, true);
        octaves.textFromValueFunction = semitones.textFromValueFunction;

        // Note operator.
        choices(splitButtons, { "Count", "Grid" }, [this](int i)
        { owner.value.noteOperator.byGrid = i == 1; owner.changed(Function::noteOperator); });
        number(count, "Count", 2, 64, [this](double v) { owner.value.noteOperator.count = juce::roundToInt(v); }, Function::noteOperator, 4);
        for (int i = 0; i < 7; ++i) operatorGrid.addItem(valueName(gridValues[i]), i + 1);
        operatorGrid.setTitle("Split grid");
        operatorGrid.onChange = [this]
        {
            if (operatorGrid.getSelectedId() < 1) return;
            owner.value.noteOperator.gridValue = gridValues[operatorGrid.getSelectedId() - 1];
            owner.changed(Function::noteOperator);
        };
        feelPair(operatorTriplet, operatorDotted, [this] { return &owner.value.noteOperator.gridFeel; }, Function::noteOperator);
        number(curve, "Curve", -100, 100, [this](double v) { owner.value.noteOperator.curve = v; }, Function::noteOperator, 0, true);
        curve.textFromValueFunction = semitones.textFromValueFunction;
        number(gate, "Gate", 1, 100, [this](double v) { owner.value.noteOperator.gate = v / 100.0; }, Function::noteOperator, 100);
        gate.textFromValueFunction = [](double v) { return juce::String(juce::roundToInt(v)) + " %"; };
        number(velocityStart, "Velocity at the start", 1, 200, [this](double v) { owner.value.noteOperator.velocityStart = v / 100.0; }, Function::noteOperator, 100);
        number(velocityEnd, "Velocity at the end", 1, 200, [this](double v) { owner.value.noteOperator.velocityEnd = v / 100.0; }, Function::noteOperator, 100);
        velocityStart.textFromValueFunction = gate.textFromValueFunction;
        velocityEnd.textFromValueFunction = gate.textFromValueFunction;
        addAndMakeVisible(strip);

        // Scale quantize (D69 in the drawer, 2026-11-13).
        choices(scaleButtons, { "Nearest", "Up", "Down" }, [this](int i)
        { owner.value.scaleDirection = static_cast<chord::ScaleDirection>(i); owner.changed(Function::scaleQuantize); });

        // Strum.
        choices(directionButtons, { "Up", "Down" }, [this](int i) { owner.value.strum.up = i == 0; owner.changed(Function::strum); });
        number(perNote, "Milliseconds per note", 0, 200, [this](double v) { owner.value.strum.ms = v; }, Function::strum, 30);
        // Legato (D47): its overlap is the session's setting, reported through onLegatoOverlap.
        number(overlap, "Legato overlap (ticks)", 0, 960, [this](double v)
        {
            owner.legatoOverlap = juce::roundToInt(v);
            if (owner.onLegatoOverlap) owner.onLegatoOverlap(owner.legatoOverlap);
        }, Function::legato, 0);
        overlap.textFromValueFunction = [](double v) { return juce::String(juce::roundToInt(v)) + " tick"; };
        perNote.textFromValueFunction = [](double v) { return juce::String(juce::roundToInt(v)) + " ms"; };

        for (auto* c : std::initializer_list<juce::Component*> { &gridBox, &fixedBox, &operatorGrid })
            addAndMakeVisible(c);
        const Function functions[] { Function::quantize, Function::humanize, Function::transpose, Function::noteOperator, Function::strum,
                                     Function::legato, Function::scaleQuantize };
        for (size_t i = 0; i < 7; ++i)
        {
            const auto f = functions[i];
            apply[i].setButtonText("Apply");
            apply[i].setTitle("Apply " + ProjectSession::midiFunctionName(f));
            apply[i].onClick = [this, f] { if (owner.onApply) owner.onApply(f); };
            cancel[i].setButtonText("Cancel");
            cancel[i].setTitle("Cancel the " + ProjectSession::midiFunctionName(f) + " preview");
            cancel[i].onClick = [this] { if (owner.onCancel) owner.onCancel(); };
            addAndMakeVisible(apply[i]);
            addChildComponent(cancel[i]);
        }
    }

    void toggle(size_t section)
    {
        owner.value.open[section] = !owner.value.open[section];
        if (owner.onSettingsChanged) owner.onSettingsChanged();
        refresh(); // the headers' chevrons and the Cancel buttons follow the new open state
    }
    void choices(juce::OwnedArray<juce::TextButton>& list, const juce::StringArray& names, std::function<void(int)> pick)
    {
        for (int i = 0; i < names.size(); ++i)
        {
            auto* b = list.add(new juce::TextButton(names[i]));
            b->setTitle(names[i]);
            b->onClick = [pick, i] { pick(i); };
            addAndMakeVisible(b);
        }
    }
    void feelPair(style::GlyphToggle& triplet, style::GlyphToggle& dotted, std::function<grid::Feel*()> target, Function f)
    {
        triplet.onClick = [this, target, f] { auto* feel = target(); *feel = *feel == grid::Feel::triplet ? grid::Feel::straight : grid::Feel::triplet; owner.changed(f); };
        dotted.onClick = [this, target, f] { auto* feel = target(); *feel = *feel == grid::Feel::dotted ? grid::Feel::straight : grid::Feel::dotted; owner.changed(f); };
        addAndMakeVisible(triplet);
        addAndMakeVisible(dotted);
    }
    void number(juce::Slider& slider, const juce::String& name, double low, double high, std::function<void(double)> set, Function f,
                double defaultValue = 0, bool bipolar = false)
    {
        slider.setRange(low, high, 1);
        // Composer, mockup review 2026-11-13: sliders, not − + steppers.
        style::makeValueSlider(slider, defaultValue, bipolar);
        slider.setTitle(name);
        slider.onValueChange = [this, &slider, set, f] { set(slider.getValue()); owner.changed(f); };
        addAndMakeVisible(slider);
    }
    void percent(juce::Slider& slider, const juce::String& name, std::function<double*()> target, double defaultValue)
    {
        number(slider, name, 0, 100, [target](double v) { *target() = v / 100.0; }, Function::quantize, defaultValue);
        slider.textFromValueFunction = [](double v) { return juce::String(juce::roundToInt(v)) + " %"; };
    }
    void check(juce::ToggleButton& box, std::function<bool*()> target)
    {
        box.onClick = [this, &box, target] { *target() = box.getToggleState(); owner.changed(Function::humanize); };
        addAndMakeVisible(box);
    }

    // The controls show the settings and the preview state.
    void refresh()
    {
        const auto& s = owner.value;
        const auto& q = s.quantize;
        gridBox.changeItemText(1, owner.snapName);
        gridBox.setSelectedId(s.quantizeFollowsSnap ? 1 : 2 + static_cast<int>(std::find(std::begin(gridValues), std::end(gridValues), q.value) - std::begin(gridValues)),
                              juce::dontSendNotification);
        gridTriplet.setToggleState(q.feel == grid::Feel::triplet, juce::dontSendNotification);
        gridDotted.setToggleState(q.feel == grid::Feel::dotted, juce::dontSendNotification);
        gridTriplet.setEnabled(!s.quantizeFollowsSnap);
        gridDotted.setEnabled(!s.quantizeFollowsSnap);
        strength.setValue(q.strength * 100, juce::dontSendNotification);
        swing.setValue(q.swing * 100, juce::dontSendNotification);
        window.setValue(q.window * 100, juce::dontSendNotification);
        deadZone.setValue(q.deadZone * 100, juce::dontSendNotification);
        for (int i = 0; i < lengthButtons.size(); ++i) lengthButtons[i]->setToggleState(static_cast<int>(q.length) == i, juce::dontSendNotification);
        const auto fixedIndex = static_cast<int>(std::find(std::begin(gridValues), std::end(gridValues), q.fixedValue) - std::begin(gridValues));
        fixedBox.setSelectedId(fixedIndex * 3 + feelIndex(q.fixedFeel) + 1, juce::dontSendNotification);
        fixedBox.setEnabled(q.length == midifn::LengthMode::fixed);

        const auto& h = s.humanize;
        timingCheck.setToggleState(h.timing, juce::dontSendNotification);
        velocityCheck.setToggleState(h.velocity, juce::dontSendNotification);
        ccCheck.setToggleState(h.controllers, juce::dontSendNotification);
        chordsCheck.setToggleState(h.keepChords, juce::dontSendNotification);
        timing.setValue(h.timingMs, juce::dontSendNotification);
        velocity.setValue(h.velocityAmount, juce::dontSendNotification);
        controllers.setValue(h.controllerAmount, juce::dontSendNotification);
        timing.setEnabled(h.timing); velocity.setEnabled(h.velocity); controllers.setEnabled(h.controllers);
        chordsCheck.setEnabled(h.timing);

        modeButtons[0]->setToggleState(!s.transpose.inScale, juce::dontSendNotification);
        modeButtons[1]->setToggleState(s.transpose.inScale, juce::dontSendNotification);
        semitones.setValue(s.transpose.semitones, juce::dontSendNotification);
        octaves.setValue(s.transpose.octaves, juce::dontSendNotification);

        const auto& n = s.noteOperator;
        splitButtons[0]->setToggleState(!n.byGrid, juce::dontSendNotification);
        splitButtons[1]->setToggleState(n.byGrid, juce::dontSendNotification);
        count.setValue(n.count, juce::dontSendNotification);
        operatorGrid.setSelectedId(1 + static_cast<int>(std::find(std::begin(gridValues), std::end(gridValues), n.gridValue) - std::begin(gridValues)),
                                   juce::dontSendNotification);
        operatorTriplet.setToggleState(n.gridFeel == grid::Feel::triplet, juce::dontSendNotification);
        operatorDotted.setToggleState(n.gridFeel == grid::Feel::dotted, juce::dontSendNotification);
        curve.setValue(n.curve, juce::dontSendNotification);
        gate.setValue(n.gate * 100, juce::dontSendNotification);
        velocityStart.setValue(n.velocityStart * 100, juce::dontSendNotification);
        velocityEnd.setValue(n.velocityEnd * 100, juce::dontSendNotification);
        strip.settings = n;
        strip.repaint();
        // A formatter set after the first value only shows once the text is rebuilt.
        directionButtons[0]->setToggleState(s.strum.up, juce::dontSendNotification);
        directionButtons[1]->setToggleState(!s.strum.up, juce::dontSendNotification);
        perNote.setValue(s.strum.ms, juce::dontSendNotification);
        for (int i = 0; i < scaleButtons.size(); ++i)
            scaleButtons[i]->setToggleState(static_cast<int>(s.scaleDirection) == i, juce::dontSendNotification);
        overlap.setValue(owner.legatoOverlap, juce::dontSendNotification);
        for (auto* slider : { &strength, &swing, &window, &deadZone, &timing, &velocity, &controllers, &semitones, &octaves,
                              &count, &curve, &gate, &velocityStart, &velocityEnd, &perNote, &overlap })
            slider->updateText();

        const Function functions[] { Function::quantize, Function::humanize, Function::transpose, Function::noteOperator, Function::strum,
                                     Function::legato, Function::scaleQuantize };
        SectionHeader* headers[] { &quantizeHeader, &humanizeHeader, &transposeHeader, &operatorHeader, &strumHeader, &legatoHeader, &scaleHeader };
        for (size_t i = 0; i < 7; ++i)
        {
            const bool mine = owner.pending == functions[i];
            headers[i]->open = s.open[i];
            headers[i]->previewing = mine;
            headers[i]->repaint();
            apply[i].setToggleState(mine, juce::dontSendNotification);
            apply[i].setEnabled(owner.targetAny && (!owner.pending || mine));
            cancel[i].setVisible(mine && s.open[i]);
        }
        layout();
    }

    void layout()
    {
        captions.clear();
        const int width = getWidth() > 0 ? getWidth() : expandedWidth;
        const int left = padX + indent, control = left + captionWidth + 8, controlWidth = width - padX - control;
        int y = 10;
        collapse.setBounds(width - padX - 22, y, 22, 22);
        y += 24 + 18; // title and target line
        const auto row = [&](const juce::String& caption) { captions.push_back({ { left, y, captionWidth, rowHeight }, caption }); const int top = y; y += rowHeight; return top + 3; };
        const auto spread = [&](juce::OwnedArray<juce::TextButton>& list, int top, int x, int w)
        {
            // Keep equal widths when possible. Longer choices such as Nearest can borrow
            // the unused space beside shorter labels without shrinking the type.
            const auto required = [](juce::TextButton* b)
            { return juce::GlyphArrangement::getStringWidthInt(style::font(), b->getButtonText()) + 6; };
            int available = w - 4 * (list.size() - 1);
            int spare = available;
            for (auto* b : list) spare -= required(b);
            const int each = available / list.size();
            const bool equal = std::all_of(list.begin(), list.end(), [&](auto* b) { return required(b) <= each; });
            for (int i = 0; i < list.size(); ++i)
            {
                auto* b = list[i];
                const int width = equal ? each : required(b) + spare / list.size();
                const int actual = i + 1 == list.size() ? available : width;
                b->setBounds(x, top, actual, 22);
                x += actual + 4;
                available -= actual;
            }
        };
        const auto stepper = [&](juce::Slider& s, int top) { s.setBounds(control - 4, top - 1, controlWidth + 4, 24); };
        const auto buttons = [&](size_t i)
        {
            y += 6;
            const int w = (controlWidth - 6) / 2;
            cancel[i].setBounds(control, y, w, 24);
            apply[i].setBounds(control + w + 6, y, w, 24);
            y += 24 + 10;
        };
        const auto header = [&](SectionHeader& h) { h.setBounds(padX, y, width - 2 * padX, headerHeight); y += headerHeight; };
        const auto show = [](std::initializer_list<juce::Component*> list, bool visible) { for (auto* c : list) c->setVisible(visible); };

        header(quantizeHeader);
        const bool q = owner.value.open[0];
        show({ &gridBox, &gridTriplet, &gridDotted, &strength, &swing, &window, &deadZone, &fixedBox, &apply[0] }, q);
        for (auto* b : lengthButtons) b->setVisible(q);
        if (q)
        {
            gridBox.setBounds(control, row("Grid"), controlWidth, 22);
            const int feelY = row({});
            gridTriplet.setBounds(control, feelY, 24, 22);
            gridDotted.setBounds(control + 28, feelY, 24, 22);
            stepper(strength, row("Strength"));
            stepper(swing, row("Swing"));
            stepper(window, row("Window"));
            stepper(deadZone, row("Dead zone"));
            spread(lengthButtons, row("Length"), control, controlWidth);
            fixedBox.setBounds(control, row({}), controlWidth, 22);
            buttons(0);
        }
        header(humanizeHeader);
        const bool h = owner.value.open[1];
        show({ &timingCheck, &velocityCheck, &ccCheck, &chordsCheck, &timing, &velocity, &controllers, &randomButton, &apply[1] }, h);
        if (h)
        {
            const auto checked = [&](juce::ToggleButton& box, juce::Slider& amount)
            {
                const int top = y + 3;
                box.setBounds(left, top, captionWidth + 4, 22);
                stepper(amount, top);
                y += rowHeight;
            };
            checked(timingCheck, timing);
            checked(velocityCheck, velocity);
            checked(ccCheck, controllers);
            chordsCheck.setBounds(left, y + 3, width - padX - left, 22);
            y += rowHeight;
            y += 6;
            const int w = (width - padX - left - 6) / 2;
            randomButton.setBounds(left, y, w, 24);
            apply[1].setBounds(left + w + 6, y, w, 24);
            cancel[1].setBounds(left, y + 30, w, 24);
            y += 24 + (cancel[1].isVisible() ? 30 : 0) + 10;
        }
        header(transposeHeader);
        const bool t = owner.value.open[2];
        show({ &semitones, &octaves, &apply[2] }, t);
        for (auto* b : modeButtons) b->setVisible(t);
        if (t)
        {
            spread(modeButtons, row("Mode"), control, controlWidth);
            stepper(semitones, row(owner.value.transpose.inScale ? "Degrees" : "Semitones"));
            stepper(octaves, row("Octaves"));
            buttons(2);
        }
        header(scaleHeader);
        const bool sq = owner.value.open[6];
        show({ &apply[6] }, sq);
        for (auto* b : scaleButtons) b->setVisible(sq);
        if (sq)
        {
            spread(scaleButtons, row("Move to"), control, controlWidth);
            if (owner.scaleReadout.isNotEmpty())
            {
                captions.push_back({ { left, y, width - padX - left, rowHeight - 6 }, owner.scaleReadout });
                y += rowHeight - 6;
            }
            buttons(6);
        }
        header(operatorHeader);
        const bool o = owner.value.open[3];
        const bool byGrid = owner.value.noteOperator.byGrid;
        show({ &count, &curve, &strip, &gate, &velocityStart, &velocityEnd, &apply[3] }, o);
        show({ &count, &curve }, o && !byGrid);
        show({ &operatorGrid, &operatorTriplet, &operatorDotted }, o && byGrid);
        for (auto* b : splitButtons) b->setVisible(o);
        if (o)
        {
            spread(splitButtons, row("Split by"), control, controlWidth);
            if (byGrid)
            {
                operatorGrid.setBounds(control, row("Grid"), controlWidth, 22);
                const int feelY = row({});
                operatorTriplet.setBounds(control, feelY, 24, 22);
                operatorDotted.setBounds(control + 28, feelY, 24, 22);
            }
            else
            {
                stepper(count, row("Count"));
                stepper(curve, row("Curve"));
            }
            strip.setBounds(left, y + 2, width - padX - left, 40);
            y += 46;
            stepper(gate, row("Gate"));
            stepper(velocityStart, row("Velocity"));
            stepper(velocityEnd, row(juce::String::fromUTF8("\xe2\x86\x92")));
            buttons(3);
        }
        header(strumHeader);
        const bool st = owner.value.open[4];
        show({ &perNote, &apply[4] }, st);
        for (auto* b : directionButtons) b->setVisible(st);
        if (st)
        {
            spread(directionButtons, row("Direction"), control, controlWidth);
            stepper(perNote, row("Per note"));
            buttons(4);
        }
        header(legatoHeader);
        const bool lg = owner.value.open[5];
        show({ &overlap, &apply[5] }, lg);
        if (lg)
        {
            stepper(overlap, row("Overlap"));
            buttons(5);
        }
        y += 10;
        if (getHeight() != y) setSize(width, y);
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        g.setColour(palette::text);
        g.setFont(style::font(style::metrics::heading).boldened());
        g.drawText("MIDI functions", padX, 10, getWidth() - 2 * padX - 24, 22, juce::Justification::centredLeft);
        g.setColour(owner.targetAny ? palette::accent : palette::secondary);
        g.setFont(style::font(11.0f));
        g.drawText(owner.targetText, padX, 32, getWidth() - 2 * padX, 16, juce::Justification::centredLeft, true);
        g.setColour(palette::secondary);
        for (const auto& [area, caption] : captions)
            g.drawText(caption, area, juce::Justification::centredLeft, true);
    }

    MidiFunctionsDrawer& owner;
    Chevron collapse { "Collapse MIDI functions", true };
    SectionHeader quantizeHeader { "Quantize" }, humanizeHeader { "Humanize" }, transposeHeader { "Transpose" }, operatorHeader { "Note operator" },
        strumHeader { "Strum" }, legatoHeader { "Legato" }, scaleHeader { "Scale quantize" };
    juce::ComboBox gridBox, fixedBox, operatorGrid;
    style::GlyphToggle gridTriplet { style::Icon::triplet, "Triplet" }, gridDotted { style::Icon::dotted, "Dotted" },
        operatorTriplet { style::Icon::triplet, "Triplet" }, operatorDotted { style::Icon::dotted, "Dotted" };
    juce::Slider strength, swing, window, deadZone, timing, velocity, controllers, semitones, octaves, count, curve, gate, velocityStart, velocityEnd, perNote, overlap;
    juce::OwnedArray<juce::TextButton> lengthButtons, modeButtons, splitButtons, directionButtons, scaleButtons;
    juce::ToggleButton timingCheck { "Timing" }, velocityCheck { "Velocity" }, ccCheck { "CC" }, chordsCheck { "Keep chords together" };
    juce::TextButton randomButton { "Random" };
    std::array<juce::TextButton, 7> apply, cancel;
    CurveStrip strip;
    std::vector<std::pair<juce::Rectangle<int>, juce::String>> captions;
};

// ---- Drawer -------------------------------------------------------------------------------------

MidiFunctionsDrawer::MidiFunctionsDrawer() : body(std::make_unique<Body>(*this))
{
    setTitle("MIDI functions");
    setWantsKeyboardFocus(true);
    viewport.setViewedComponent(body.get(), false);
    viewport.setScrollBarsShown(true, false);
    addAndMakeVisible(viewport);
    expandButton = std::make_unique<Chevron>("Expand MIDI functions", false);
    expandButton->setTooltip("Expand MIDI functions");
    expandButton->onClick = [this] { if (onToggleCollapsed) onToggleCollapsed(); };
    addChildComponent(*expandButton);
    refreshControls();
    settle();
}

MidiFunctionsDrawer::~MidiFunctionsDrawer() = default;

void MidiFunctionsDrawer::setSettings(const Settings& s)
{
    value = s;
    if (!pending) settle();
    refreshControls();
    resized();
}
void MidiFunctionsDrawer::settle()
{
    settled = value;
    settledSeed = randomSeed;
    settledOverlap = legatoOverlap;
}
void MidiFunctionsDrawer::restore(Function f)
{
    switch (f)
    {
        case Function::quantize: value.quantize = settled.quantize; value.quantizeFollowsSnap = settled.quantizeFollowsSnap; break;
        case Function::humanize: value.humanize = settled.humanize; randomSeed = settledSeed; break;
        case Function::transpose: value.transpose = settled.transpose; break;
        case Function::noteOperator: value.noteOperator = settled.noteOperator; break;
        case Function::strum: value.strum = settled.strum; break;
        case Function::scaleQuantize: value.scaleDirection = settled.scaleDirection; break;
        case Function::legato:
            if (legatoOverlap != settledOverlap)
            {
                legatoOverlap = settledOverlap;
                if (onLegatoOverlap) onLegatoOverlap(legatoOverlap);
            }
            break;
    }
    if (onSettingsChanged) onSettingsChanged();
    refreshControls();
}
void MidiFunctionsDrawer::setTarget(const juce::String& text, bool any)
{
    if (targetText == text && targetAny == any) return;
    targetText = text; targetAny = any;
    refreshControls();
}
void MidiFunctionsDrawer::setPreview(std::optional<Function> f)
{
    if (!f) settle(); // with no preview pending, the values shown are the ones a later Cancel returns to
    if (pending == f) return;
    pending = f;
    refreshControls();
}
void MidiFunctionsDrawer::setScaleReadout(const juce::String& text)
{
    if (scaleReadout == text) return;
    scaleReadout = text;
    refreshControls();
}
void MidiFunctionsDrawer::setSnapName(const juce::String& name)
{
    if (snapName == name) return;
    snapName = name;
    refreshControls();
}
void MidiFunctionsDrawer::setLegatoOverlap(int ticks)
{
    ticks = std::clamp(ticks, 0, 960);
    if (legatoOverlap == ticks) return;
    legatoOverlap = ticks;
    if (!pending) settledOverlap = ticks;
    refreshControls();
}
void MidiFunctionsDrawer::setCollapseHint(const juce::String& tooltip)
{
    body->collapse.setTooltip(tooltip);
    expandButton->setTooltip(tooltip.replace("Collapse", "Expand"));
}
void MidiFunctionsDrawer::changed(Function f)
{
    if (onSettingsChanged) onSettingsChanged();
    refreshControls();
    if (onChanged) onChanged(f);
}
void MidiFunctionsDrawer::refreshControls() { body->refresh(); repaint(); }
juce::Slider& MidiFunctionsDrawer::strengthControl() { return body->strength; }
juce::Button& MidiFunctionsDrawer::applyButton(size_t i) { return body->apply[i]; }
juce::Button& MidiFunctionsDrawer::cancelButton(size_t i) { return body->cancel[i]; }
bool MidiFunctionsDrawer::toggleSection(size_t i)
{
    SectionHeader* headers[] { &body->quantizeHeader, &body->humanizeHeader, &body->transposeHeader, &body->operatorHeader, &body->strumHeader, &body->legatoHeader,
                                 &body->scaleHeader };
    headers[i]->onClick();
    return value.open[i];
}
bool MidiFunctionsDrawer::sectionShownOpen(size_t i) const
{
    const SectionHeader* headers[] { &body->quantizeHeader, &body->humanizeHeader, &body->transposeHeader, &body->operatorHeader, &body->strumHeader, &body->legatoHeader,
                                 &body->scaleHeader };
    return headers[i]->open;
}

void MidiFunctionsDrawer::paint(juce::Graphics& g)
{
    g.fillAll(palette::surface);
    if (!value.collapsed) return;
    // The rail: the expand chevron (a child) and a vertical caption.
    juce::Graphics::ScopedSaveState keep(g);
    g.addTransform(juce::AffineTransform::rotation(-juce::MathConstants<float>::halfPi, 12.0f, 120.0f));
    g.setColour(palette::secondary);
    g.setFont(style::font(style::metrics::small).boldened());
    g.drawText("MIDI FUNCTIONS", -48, 113, 120, 14, juce::Justification::centred);
}

void MidiFunctionsDrawer::resized()
{
    viewport.setVisible(!value.collapsed);
    expandButton->setVisible(value.collapsed);
    expandButton->setBounds(1, 6, 22, 22);
    if (value.collapsed) return;
    viewport.setBounds(getLocalBounds());
    body->setSize(getWidth() - (body->getHeight() > getHeight() ? viewport.getScrollBarThickness() : 0), std::max(1, body->getHeight()));
    body->layout();
}

void MidiFunctionsDrawer::mouseUp(const juce::MouseEvent&)
{
    if (value.collapsed && onToggleCollapsed) onToggleCollapsed();
}

bool MidiFunctionsDrawer::keyPressed(const juce::KeyPress& key)
{
    if (!pending) return false;
    if (key == juce::KeyPress::returnKey) { if (onApply) onApply(*pending); return true; }
    if (key == juce::KeyPress::escapeKey) { if (onCancel) onCancel(); return true; }
    return false;
}
}
