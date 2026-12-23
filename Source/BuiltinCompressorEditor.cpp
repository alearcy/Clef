// D140: Clef Compressor's editor (mockup UI/Mockups/D139/). The display is a scrolling history of the last
// ten seconds: the key level as a `secondary` line on a −60…0 dB scale with the threshold dashed across it,
// and the gain reduction as a `solo` (yellow) fill hanging from the top on a 0…−24 dB scale, newest at the
// right. Under it, the node box with one row of knob cells as on the FX rack nodes.
#include "BuiltinCompressorPlugin.h"
#include "BuiltinFxUi.h"

namespace composer::builtinFx
{
namespace
{
constexpr float levelFloorDb = -60.0f, reductionFloorDb = -24.0f;

class HistoryDisplay final : public juce::Component
{
public:
    explicit HistoryDisplay(CompressorPlugin& p) : plugin(p) { setOpaque(true); }

    void paint(juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat().reduced(0.0f, 2.0f);
        g.fillAll(palette::canvas);
        g.setFont(style::font(style::metrics::small));
        // Level grid every 12 dB, labelled on the left; reduction scale on the right.
        for (float db = 0.0f; db >= levelFloorDb; db -= 12.0f)
        {
            const auto y = levelY(db, area);
            g.setColour(palette::grid);
            g.drawHorizontalLine(juce::roundToInt(y), area.getX(), area.getRight());
            g.setColour(palette::secondary);
            g.drawText(juce::String(juce::roundToInt(db)), 4, juce::roundToInt(y) - 12, 30, 12, juce::Justification::left, false);
        }
        const auto written = plugin.framesWritten();
        const int columns = juce::jmin(CompressorPlugin::historySize - 1, juce::roundToInt(area.getWidth() / step));
        juce::Path level, reduction;
        reduction.startNewSubPath(area.getRight(), area.getY());
        for (int c = 0; c < columns; ++c)
        {
            const auto age = static_cast<std::uint32_t>(c + 1);
            const auto f = written >= age ? plugin.frame(written - age) : CompressorPlugin::Frame { -150.0f, 0.0f };
            const auto x = area.getRight() - static_cast<float>(c) * step;
            const auto ly = levelY(f.inputDb, area);
            if (c == 0) level.startNewSubPath(x, ly); else level.lineTo(x, ly);
            reduction.lineTo(x, area.getY() + area.getHeight() * juce::jlimit(0.0f, 1.0f, f.reductionDb / reductionFloorDb));
        }
        reduction.lineTo(area.getRight() - static_cast<float>(columns - 1) * step, area.getY());
        reduction.closeSubPath();
        g.setColour(palette::secondary);
        g.strokePath(level, juce::PathStrokeType(1.0f));
        g.setColour(style::colours::solo.withAlpha(0.75f));
        g.fillPath(reduction);
        // Threshold, dashed.
        const auto ty = levelY(plugin.pThreshold->getCurrentValue(), area);
        const float dashes[] { 4.0f, 4.0f };
        g.setColour(palette::accent);
        g.drawDashedLine({ area.getX(), ty, area.getRight(), ty }, dashes, 2, 1.0f);
        g.setColour(palette::secondary);
        g.drawText("GR " + juce::String(juce::roundToInt(plugin.liveReductionDb())) + " dB", area.reduced(6.0f, 4.0f).removeFromTop(14.0f),
                   juce::Justification::right, false);
        g.drawText(juce::String::fromUTF8("Key level (grey) · gain reduction (yellow, from the top) · newest at the right"),
                   area.reduced(36.0f, 4.0f).removeFromBottom(14.0f), juce::Justification::left, false);
    }

private:
    static float levelY(float db, juce::Rectangle<float> area)
    {
        return juce::jmap(juce::jlimit(levelFloorDb, 0.0f, db), levelFloorDb, 0.0f, area.getBottom(), area.getY());
    }
    static constexpr float step = 2.0f; // pixels per 10 ms frame: 7 s across the display
    CompressorPlugin& plugin;
};

class CompressorEditor final : public tracktion::Plugin::EditorComponent, private juce::Timer
{
public:
    explicit CompressorEditor(CompressorPlugin& p)
        : plugin(p), display(p), bypass(p), autoMakeup(p.pAutoMakeup, "Auto makeup"), oversampling({ "Off", "2x", "4x" })
    {
        addAndMakeVisible(bypass);
        addAndMakeVisible(autoMakeup);
        autoMakeup.setTooltip("Gives back half of what the curve takes from a full-scale signal; Makeup adds to it");
        addAndMakeVisible(oversampling);
        oversampling.setSelected(plugin.oversamplingFactorLog2());
        oversampling.onSelect = [this](int i)
        {
            plugin.getUndoManager()->beginNewTransaction("Compressor oversampling");
            plugin.setOversampling(i);
            oversampling.setSelected(i);
        };
        oversamplingLabel.setText("Oversampling", juce::dontSendNotification);
        oversamplingLabel.setFont(style::font(11.0f));
        oversamplingLabel.setColour(juce::Label::textColourId, palette::secondary);
        oversamplingLabel.setJustificationType(juce::Justification::centredRight);
        addAndMakeVisible(oversamplingLabel);
        key.setFont(style::font(11.0f));
        key.setColour(juce::Label::textColourId, palette::secondary);
        key.setJustificationType(juce::Justification::centredRight);
        key.setTooltip("Choose the sidechain source in the window's header; the detector then listens to it");
        addAndMakeVisible(key);
        addAndMakeVisible(display);
        const auto add = [this](tracktion::AutomatableParameter::Ptr param, const juce::String& caption, double fallback)
        {
            knobs.push_back(std::make_unique<ParameterKnob>(param, caption, fallback));
            addAndMakeVisible(*knobs.back());
        };
        add(plugin.pThreshold, "Thresh", -18.0);
        add(plugin.pRatio, "Ratio", 4.0);
        add(plugin.pKnee, "Knee", 6.0);
        add(plugin.pAttack, "Attack", 10.0);
        add(plugin.pRelease, "Release", 150.0);
        add(plugin.pMakeup, "Makeup", 0.0);
        add(plugin.pMix, "Mix", 1.0);
        add(plugin.pHighPass, "SC HPF", 0.0);
        setSize(760, 300);
        startTimerHz(30);
    }

    bool allowWindowResizing() override { return false; }
    juce::ComponentBoundsConstrainer* getBoundsConstrainer() override { return nullptr; }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(palette::surface);
        g.setColour(palette::field);
        g.fillRoundedRectangle(nodeBox.toFloat(), 2.0f);
        g.setColour(palette::divider);
        g.drawRoundedRectangle(nodeBox.toFloat().reduced(0.5f), 2.0f, 1.0f);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(10);
        auto top = area.removeFromTop(24);
        bypass.setBounds(top.removeFromLeft(24));
        top.removeFromLeft(8);
        autoMakeup.setBounds(top.removeFromLeft(100));
        top.removeFromLeft(16);
        oversamplingLabel.setBounds(top.removeFromLeft(80));
        top.removeFromLeft(6);
        oversampling.setBounds(top.removeFromLeft(130));
        key.setBounds(top);
        area.removeFromTop(8);
        display.setBounds(area.removeFromTop(150));
        area.removeFromTop(8);
        nodeBox = area;
        auto row = area.reduced(8, 8);
        for (auto& k : knobs) k->setBounds(row.removeFromLeft(cellWidth).withHeight(cellHeight));
    }

private:
    void timerCallback() override
    {
        for (auto& k : knobs) k->refresh();
        autoMakeup.refresh();
        bypass.refresh();
        if (oversampling.getSelected() != plugin.oversamplingFactorLog2()) oversampling.setSelected(plugin.oversamplingFactorLog2());
        key.setText(plugin.keyedExternally() ? "Key: sidechain" : "Key: track", juce::dontSendNotification);
        display.repaint();
    }

    CompressorPlugin& plugin;
    HistoryDisplay display;
    BypassButton bypass;
    ParameterToggle autoMakeup;
    style::SegmentedControl oversampling;
    juce::Label oversamplingLabel, key;
    std::vector<std::unique_ptr<ParameterKnob>> knobs;
    juce::Rectangle<int> nodeBox;
};
}

std::unique_ptr<tracktion::Plugin::EditorComponent> CompressorPlugin::createEditor() { return std::make_unique<CompressorEditor>(*this); }
}
