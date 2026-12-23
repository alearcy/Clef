// D139: Clef EQ's editor (mockup UI/Mockups/D139/). The display draws the analyzer (pre or post), every
// band's own curve, the total curve and one numbered handle per band. A click on empty space adds a band
// there; dragging a handle moves frequency and gain; the wheel over a handle changes its Q; a
// double-click removes the band; a right-click offers the band types. Under the display, the selected
// band's node box: type and slope segments, then one row of knob cells as on the FX rack nodes.
#include "BuiltinEqPlugin.h"
#include "BuiltinFxUi.h"
#include <juce_dsp/juce_dsp.h>

namespace composer::builtinFx
{
namespace
{
const juce::StringArray typeLabels { "Bell", "Low shelf", "High shelf", "Low cut", "High cut", "Notch" };
constexpr double displayRangeDb = 24.0;
constexpr float handleRadius = 7.0f;

class EqDisplay final : public juce::Component
{
public:
    explicit EqDisplay(EqualizerPlugin& p) : plugin(p) { setOpaque(true); }

    std::function<void(int)> onSelect;
    int selected = -1;

    juce::Rectangle<float> plot() const { return getLocalBounds().toFloat().reduced(0.0f, 4.0f); }
    float yFor(double db) const
    {
        const auto area = plot();
        return area.getCentreY() - static_cast<float>(db / displayRangeDb) * area.getHeight() * 0.5f;
    }
    double dbFor(float y) const
    {
        const auto area = plot();
        return juce::jlimit(-eq::maximumGainDb, eq::maximumGainDb, (area.getCentreY() - y) / (area.getHeight() * 0.5f) * displayRangeDb);
    }

    juce::Point<float> handleOf(int band) const
    {
        const auto s = plugin.bandSettings(band);
        const auto y = eq::hasGain(s.type) ? yFor(s.gainDb) : yFor(plugin.responseDb(s.frequency));
        return { axis.xFor(s.frequency, plot()), y };
    }

    int bandAt(juce::Point<float> p) const
    {
        for (int i = eq::maximumBands; --i >= 0;)
            if (plugin.bandSettings(i).enabled && handleOf(i).getDistanceFrom(p) <= handleRadius + 3.0f) return i;
        return -1;
    }

    void updateSpectrum()
    {
        if (plugin.analyzerMode() == EqualizerPlugin::Analyzer::off) { spectrum.clear(); return; }
        const auto end = plugin.analyzerWritePosition();
        if (end == lastPosition) return; // transport stopped: keep the last picture
        lastPosition = end;
        std::array<float, fftSize * 2> buffer {};
        for (int i = 0; i < fftSize; ++i)
            buffer[static_cast<size_t>(i)] = plugin.analyzerSample(end - static_cast<std::uint32_t>(fftSize) + static_cast<std::uint32_t>(i));
        window.multiplyWithWindowingTable(buffer.data(), fftSize);
        fft.performFrequencyOnlyForwardTransform(buffer.data());
        const auto rate = plugin.currentSampleRate();
        const auto area = plot();
        constexpr int columns = 160;
        if (spectrum.size() != columns) spectrum.assign(columns, -120.0f);
        for (int c = 0; c < columns; ++c)
        {
            const auto hz = axis.low * std::pow(axis.high / axis.low, (c + 0.5) / columns);
            const auto bin = juce::jlimit(1, fftSize / 2 - 1, juce::roundToInt(hz / rate * fftSize));
            const auto magnitude = buffer[static_cast<size_t>(bin)] / (fftSize * 0.25f);
            const auto db = juce::Decibels::gainToDecibels(magnitude, -120.0f) + 4.5f * static_cast<float>(std::log2(hz / 1000.0)); // +4.5 dB/oct tilt
            auto& v = spectrum[static_cast<size_t>(c)];
            v = db > v ? db : v + (db - v) * 0.25f; // fast up, slow fall
        }
        juce::ignoreUnused(area);
    }

    void paint(juce::Graphics& g) override
    {
        const auto area = plot();
        g.fillAll(palette::canvas);
        // Grid: decades and their 2 and 5, and 6 dB lines.
        g.setFont(style::font(style::metrics::small));
        for (double hz : { 20.0, 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0, 20000.0 })
        {
            const auto x = axis.xFor(hz, area);
            g.setColour(palette::grid);
            g.drawVerticalLine(juce::roundToInt(x), area.getY(), area.getBottom());
            g.setColour(palette::secondary);
            g.drawText(hz >= 1000.0 ? juce::String(hz / 1000.0, 0) + "k" : juce::String(juce::roundToInt(hz)), juce::roundToInt(x) + 3,
                       juce::roundToInt(area.getBottom()) - 14, 30, 12, juce::Justification::left, false);
        }
        for (double db = -displayRangeDb; db <= displayRangeDb; db += 6.0)
        {
            const auto y = yFor(db);
            g.setColour(juce::approximatelyEqual(db, 0.0) ? palette::barLine : palette::grid);
            g.drawHorizontalLine(juce::roundToInt(y), area.getX(), area.getRight());
            if (!juce::approximatelyEqual(db, -displayRangeDb) && !juce::approximatelyEqual(db, displayRangeDb))
            {
                g.setColour(palette::secondary);
                g.drawText(juce::String(juce::roundToInt(db)), juce::roundToInt(area.getRight()) - 26, juce::roundToInt(y) - 12, 22, 12,
                           juce::Justification::right, false);
            }
        }
        // Analyzer: a quiet accent fill behind everything.
        if (!spectrum.empty())
        {
            juce::Path fill;
            fill.startNewSubPath(area.getX(), area.getBottom());
            const auto columns = static_cast<int>(spectrum.size());
            for (int c = 0; c < columns; ++c)
            {
                const auto x = area.getX() + area.getWidth() * (static_cast<float>(c) + 0.5f) / static_cast<float>(columns);
                const auto y = juce::jmap(juce::jlimit(-96.0f, 0.0f, spectrum[static_cast<size_t>(c)]), -96.0f, 0.0f, area.getBottom(), area.getY());
                fill.lineTo(x, y);
            }
            fill.lineTo(area.getRight(), area.getBottom());
            fill.closeSubPath();
            g.setColour(palette::accent.withAlpha(0.12f));
            g.fillPath(fill);
        }
        const auto rate = plugin.currentSampleRate();
        const auto curveOf = [&](auto&& response)
        {
            juce::Path path;
            for (int x = 0; x <= juce::roundToInt(area.getWidth()); x += 2)
            {
                const auto px = area.getX() + static_cast<float>(x);
                const auto y = juce::jlimit(area.getY() - 2.0f, area.getBottom() + 2.0f, yFor(response(axis.hzFor(px, area))));
                if (x == 0) path.startNewSubPath(px, y); else path.lineTo(px, y);
            }
            return path;
        };
        // Each band's own curve, the selected one brighter; a dynamic band's live gain as a second line.
        for (int i = 0; i < eq::maximumBands; ++i)
        {
            const auto s = plugin.bandSettings(i);
            if (!s.enabled) continue;
            g.setColour((i == selected ? palette::accent : palette::secondary).withAlpha(i == selected ? 0.55f : 0.25f));
            g.strokePath(curveOf([&](double hz) { return eq::bandResponseDb(s, s.gainDb, rate, hz); }), juce::PathStrokeType(1.0f));
            if (s.dynamic && eq::hasGain(s.type) && std::abs(plugin.liveDynamicDb(i)) > 0.05f)
            {
                const auto live = s.gainDb + plugin.liveDynamicDb(i);
                g.setColour(style::colours::solo.withAlpha(0.7f));
                g.strokePath(curveOf([&](double hz) { return eq::bandResponseDb(s, live, rate, hz); }), juce::PathStrokeType(1.0f));
            }
        }
        g.setColour(palette::text);
        g.strokePath(curveOf([&](double hz) { return plugin.responseDb(hz); }), juce::PathStrokeType(2.0f));
        for (int i = 0; i < eq::maximumBands; ++i)
        {
            if (!plugin.bandSettings(i).enabled) continue;
            const auto c = handleOf(i);
            const auto r = juce::Rectangle<float>(handleRadius * 2, handleRadius * 2).withCentre(c);
            g.setColour(i == selected ? palette::accent : palette::content);
            g.fillEllipse(r);
            g.setColour(palette::text);
            g.drawEllipse(r, 1.0f);
            g.setFont(style::font(style::metrics::small).boldened());
            g.setColour(style::foregroundFor(i == selected ? palette::accent : palette::content));
            g.drawText(juce::String(i + 1), r, juce::Justification::centred, false);
        }
        if (!plugin.anyBandOn())
        {
            g.setColour(palette::secondary);
            g.setFont(style::font(11.0f));
            g.drawText(juce::String::fromUTF8("Click to add a band  ·  wheel on a band changes Q  ·  double-click removes it"), area.reduced(8).removeFromTop(16),
                       juce::Justification::left, false);
        }
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        const auto p = e.position;
        dragged = bandAt(p);
        if (e.mods.isPopupMenu()) { if (dragged >= 0) showMenu(dragged); dragged = -1; return; }
        if (dragged < 0)
        {
            // A click on empty space switches on the first free band at the click's frequency and gain.
            for (int i = 0; i < eq::maximumBands; ++i)
                if (!plugin.bandSettings(i).enabled)
                {
                    auto& b = plugin.band(i);
                    plugin.getUndoManager()->beginNewTransaction("Add EQ band");
                    b.pType->setParameter(static_cast<float>(eq::BandType::bell), juce::sendNotificationSync);
                    b.pFrequency->setParameter(static_cast<float>(axis.hzFor(p.x, plot())), juce::sendNotificationSync);
                    b.pGain->setParameter(static_cast<float>(dbFor(p.y)), juce::sendNotificationSync);
                    b.pQ->setParameter(1.0f, juce::sendNotificationSync);
                    b.pDynamic->setParameter(0.0f, juce::sendNotificationSync);
                    b.pEnabled->setParameter(1.0f, juce::sendNotificationSync);
                    dragged = i;
                    break;
                }
            if (dragged < 0) return; // all eight bands in use
        }
        else plugin.getUndoManager()->beginNewTransaction("Move EQ band");
        select(dragged);
        auto& b = plugin.band(dragged);
        b.pFrequency->parameterChangeGestureBegin();
        b.pGain->parameterChangeGestureBegin();
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (dragged < 0) return;
        auto& b = plugin.band(dragged);
        // Shift moves finely, as every kit control does.
        const auto p = e.mods.isShiftDown() ? e.mouseDownPosition + (e.position - e.mouseDownPosition) * 0.2f : e.position;
        b.pFrequency->setParameter(static_cast<float>(axis.hzFor(p.x, plot())), juce::sendNotificationSync);
        if (eq::hasGain(plugin.bandSettings(dragged).type)) b.pGain->setParameter(static_cast<float>(dbFor(p.y)), juce::sendNotificationSync);
        repaint();
    }

    void mouseUp(const juce::MouseEvent&) override
    {
        if (dragged < 0) return;
        auto& b = plugin.band(dragged);
        b.pFrequency->parameterChangeGestureEnd();
        b.pGain->parameterChangeGestureEnd();
        dragged = -1;
    }

    void mouseDoubleClick(const juce::MouseEvent& e) override
    {
        if (const int band = bandAt(e.position); band >= 0) removeBand(band);
    }

    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        int band = bandAt(e.position);
        if (band < 0) band = selected;
        if (band < 0 || !plugin.bandSettings(band).enabled) return;
        auto& q = plugin.band(band).pQ;
        const auto factor = std::pow(2.0, (wheel.deltaY != 0.0f ? wheel.deltaY : wheel.deltaX) * (wheel.isReversed ? -1.0 : 1.0) * 2.0);
        q->setParameter(static_cast<float>(juce::jlimit(eq::minimumQ, eq::maximumQ, q->getCurrentValue() * factor)), juce::sendNotificationSync);
        select(band);
        repaint();
    }

    void select(int band)
    {
        if (selected == band) return;
        selected = band;
        if (onSelect) onSelect(band);
        repaint();
    }

    void removeBand(int band)
    {
        plugin.getUndoManager()->beginNewTransaction("Remove EQ band");
        plugin.band(band).pEnabled->setParameter(0.0f, juce::sendNotificationSync);
        if (selected == band) select(-1);
        repaint();
    }

    void showMenu(int band)
    {
        juce::PopupMenu menu;
        const auto current = static_cast<int>(plugin.bandSettings(band).type);
        for (int t = 0; t < typeLabels.size(); ++t) menu.addItem(t + 1, typeLabels[t], true, t == current);
        menu.addSeparator();
        menu.addItem(100, "Remove band");
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMousePosition(),
            [safe = juce::Component::SafePointer<EqDisplay>(this), band](int choice)
            {
                if (safe == nullptr || choice == 0) return;
                if (choice == 100) { safe->removeBand(band); return; }
                safe->plugin.getUndoManager()->beginNewTransaction("EQ band type");
                safe->plugin.band(band).pType->setParameter(static_cast<float>(choice - 1), juce::sendNotificationSync);
                safe->select(band);
                if (safe->onSelect) safe->onSelect(band);
                safe->repaint();
            });
    }

private:
    static constexpr int fftOrder = 12, fftSize = 1 << fftOrder;
    EqualizerPlugin& plugin;
    FrequencyAxis axis;
    int dragged = -1;
    juce::dsp::FFT fft { fftOrder };
    juce::dsp::WindowingFunction<float> window { static_cast<size_t>(fftSize), juce::dsp::WindowingFunction<float>::hann };
    std::vector<float> spectrum;
    std::uint32_t lastPosition = 0;
};

class EqEditor final : public tracktion::Plugin::EditorComponent, private juce::Timer
{
public:
    explicit EqEditor(EqualizerPlugin& p)
        : plugin(p), display(p), bypass(p), autoGain(p.autoGainParam, "Auto gain"), analyzer({ "Off", "Pre", "Post" }), externalKey("External key"),
          types(typeLabels), slopes({ "12", "24", "48" }), output(p.outputParam, "Output", 0.0)
    {
        addAndMakeVisible(bypass);
        addAndMakeVisible(autoGain);
        autoGain.setTooltip("Compensates the curve's average gain, so bypass compares at the same level");
        addAndMakeVisible(analyzer);
        analyzer.setSelected(static_cast<int>(plugin.analyzerMode()));
        analyzer.onSelect = [this](int i) { plugin.setAnalyzerMode(static_cast<EqualizerPlugin::Analyzer>(i)); analyzer.setSelected(i); };
        addAndMakeVisible(externalKey);
        externalKey.setClickingTogglesState(false);
        externalKey.setColour(juce::TextButton::buttonOnColourId, style::colours::peacock);
        externalKey.setTooltip("Dynamic bands listen to the sidechain input instead of the track");
        externalKey.onClick = [this] { plugin.setExternalKey(!plugin.externalKey()); externalKey.setToggleState(plugin.externalKey(), juce::dontSendNotification); };
        externalKey.setToggleState(plugin.externalKey(), juce::dontSendNotification);
        addAndMakeVisible(display);
        display.onSelect = [this](int chosen) { rebuildBand(chosen); };
        addChildComponent(types);
        types.onSelect = [this](int t)
        {
            if (band < 0) return;
            plugin.getUndoManager()->beginNewTransaction("EQ band type");
            plugin.band(band).pType->setParameter(static_cast<float>(t), juce::sendNotificationSync);
            rebuildBand(band);
        };
        addChildComponent(slopes);
        slopes.onSelect = [this](int s)
        {
            if (band < 0) return;
            plugin.getUndoManager()->beginNewTransaction("EQ cut slope");
            plugin.band(band).pSlope->setParameter(static_cast<float>(s), juce::sendNotificationSync);
            slopes.setSelected(s);
            display.repaint();
        };
        addAndMakeVisible(output);
        setSize(760, 470);
        startTimerHz(30);
        for (int i = 0; i < eq::maximumBands; ++i)
            if (plugin.bandSettings(i).enabled) { display.selected = i; rebuildBand(i); break; }
    }

    bool allowWindowResizing() override { return false; }
    juce::ComponentBoundsConstrainer* getBoundsConstrainer() override { return nullptr; }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(palette::surface);
        // The selected band's node box: a field box with a divider edge and 2 px corners, as on the FX rack.
        g.setColour(palette::field);
        g.fillRoundedRectangle(nodeBox.toFloat(), 2.0f);
        g.setColour(palette::divider);
        g.drawRoundedRectangle(nodeBox.toFloat().reduced(0.5f), 2.0f, 1.0f);
        g.setFont(style::font(12.0f).boldened());
        g.setColour(palette::text);
        const auto title = nodeBox.reduced(8, 6).removeFromTop(16);
        if (band < 0)
        {
            g.setFont(style::font(11.0f));
            g.setColour(palette::secondary);
            g.drawText("No band selected. Click the curve to add one.", title, juce::Justification::left, false);
            return;
        }
        const auto s = plugin.bandSettings(band);
        g.drawText("Band " + juce::String(band + 1), title, juce::Justification::left, false);
        g.setFont(style::font(11.0f));
        g.setColour(palette::secondary);
        g.drawText(typeLabels[static_cast<int>(s.type)] + juce::String::fromUTF8(" · ") + plugin.band(band).pFrequency->getCurrentValueAsString(),
                   title.withTrimmedLeft(56), juce::Justification::left, false);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(10);
        auto top = area.removeFromTop(24);
        bypass.setBounds(top.removeFromLeft(24));
        top.removeFromLeft(8);
        autoGain.setBounds(top.removeFromLeft(84));
        top.removeFromLeft(8);
        analyzer.setBounds(top.removeFromLeft(150));
        top.removeFromLeft(8);
        externalKey.setBounds(top.removeFromLeft(100));
        area.removeFromTop(8);
        display.setBounds(area.removeFromTop(250));
        area.removeFromTop(8);
        nodeBox = area;
        auto inner = area.reduced(8, 6);
        inner.removeFromTop(20);
        auto row = inner.removeFromTop(24);
        types.setBounds(row.removeFromLeft(420));
        row.removeFromLeft(8);
        slopes.setBounds(row.removeFromLeft(110));
        inner.removeFromTop(10);
        auto knobs = inner.removeFromTop(cellHeight);
        output.setBounds(knobs.removeFromRight(cellWidth));
        for (auto& k : bandKnobs)
        {
            k->setBounds(knobs.removeFromLeft(cellWidth));
            if (k.get() == qKnob) { knobs.removeFromLeft(10); if (dynamicToggle) dynamicToggle->setBounds(knobs.removeFromLeft(76).withHeight(24)); knobs.removeFromLeft(8); }
        }
    }

private:
    void rebuildBand(int index)
    {
        band = index;
        bandKnobs.clear();
        dynamicToggle.reset();
        qKnob = nullptr;
        if (band >= 0)
        {
            auto& b = plugin.band(band);
            const auto s = plugin.bandSettings(band);
            const auto add = [this](tracktion::AutomatableParameter::Ptr p, const juce::String& caption, double fallback)
            {
                bandKnobs.push_back(std::make_unique<ParameterKnob>(p, caption, fallback));
                addAndMakeVisible(*bandKnobs.back());
                return bandKnobs.back().get();
            };
            add(b.pFrequency, "Freq", s.frequency);
            add(b.pGain, "Gain", 0.0)->setDimmed(!eq::hasGain(s.type));
            qKnob = add(b.pQ, "Q", 0.7071);
            dynamicToggle = std::make_unique<ParameterToggle>(b.pDynamic, "Dynamic");
            dynamicToggle->setEnabled(eq::hasGain(s.type));
            addAndMakeVisible(*dynamicToggle);
            const bool dynamic = s.dynamic && eq::hasGain(s.type);
            add(b.pThreshold, "Thresh", -24.0)->setDimmed(!dynamic);
            add(b.pRange, "Range", -6.0)->setDimmed(!dynamic);
            add(b.pAttack, "Attack", 10.0)->setDimmed(!dynamic);
            add(b.pRelease, "Release", 120.0)->setDimmed(!dynamic);
            types.setSelected(static_cast<int>(s.type));
            const bool cut = s.type == eq::BandType::lowCut || s.type == eq::BandType::highCut;
            slopes.setVisible(cut);
            slopes.setSelected(juce::jlimit(0, 2, juce::roundToInt(b.pSlope->getCurrentValue())));
        }
        else slopes.setVisible(false);
        types.setVisible(band >= 0);
        display.selected = band;
        lastSettings = band >= 0 ? plugin.bandSettings(band) : eq::BandSettings {};
        resized();
        repaint();
        display.repaint();
    }

    void timerCallback() override
    {
        display.updateSpectrum();
        for (auto& k : bandKnobs) k->refresh();
        output.refresh();
        bypass.refresh();
        autoGain.refresh();
        if (dynamicToggle) dynamicToggle->refresh();
        if (band >= 0)
        {
            const auto now = plugin.bandSettings(band);
            if (!now.enabled) { rebuildBand(-1); return; }
            // Type or Dynamic changed elsewhere (automation, undo): the row's dimming follows.
            if (now.type != lastSettings.type || now.dynamic != lastSettings.dynamic) { rebuildBand(band); return; }
            if (!(now == lastSettings)) { lastSettings = now; repaint(); }
        }
        display.repaint();
    }

    EqualizerPlugin& plugin;
    EqDisplay display;
    BypassButton bypass;
    ParameterToggle autoGain;
    style::SegmentedControl analyzer;
    juce::TextButton externalKey;
    style::SegmentedControl types, slopes;
    ParameterKnob output;
    std::vector<std::unique_ptr<ParameterKnob>> bandKnobs;
    std::unique_ptr<ParameterToggle> dynamicToggle;
    ParameterKnob* qKnob = nullptr;
    juce::Rectangle<int> nodeBox;
    eq::BandSettings lastSettings;
    int band = -1;
};
}

std::unique_ptr<tracktion::Plugin::EditorComponent> EqualizerPlugin::createEditor() { return std::make_unique<EqEditor>(*this); }
}
