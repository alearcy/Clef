#pragma once
#include "ComposerTheme.h"
#include "RecordingLatency.h"
#include "Commands.h"
#include <ComposerStyle.h>
#include <functional>

namespace composer
{
namespace recordingLatencyView
{
inline juce::String day(juce::Time time)
{
    return juce::String(time.getDayOfMonth()) + " " + time.getMonthName(true) + " " + juce::String(time.getYear());
}
inline juce::String signedSamples(int samples) { return (samples > 0 ? "+" : "") + juce::String(samples); }
inline juce::String milliseconds(int samples, double rate)
{
    return rate > 0 ? juce::String(samples * 1000.0 / rate, 2) + " ms" : juce::String();
}
// The 11-px warning with its triangle, in `danger`.
inline void drawWarning(juce::Graphics& g, juce::Rectangle<int> area, const juce::String& text)
{
    g.setColour(palette::danger);
    const auto icon = area.removeFromLeft(14).withSizeKeepingCentre(14, 14).toFloat();
    juce::Path triangle;
    triangle.addTriangle(icon.getX() + 7, icon.getY() + 1.5f, icon.getRight() - 1, icon.getBottom() - 1.5f, icon.getX() + 1, icon.getBottom() - 1.5f);
    g.strokePath(triangle, juce::PathStrokeType(1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.drawLine(icon.getX() + 7, icon.getY() + 5.5f, icon.getX() + 7, icon.getY() + 8.7f, 1.4f);
    g.fillEllipse(icon.getX() + 6.3f, icon.getY() + 10.0f, 1.4f, 1.4f);
    area.removeFromLeft(6);
    g.setFont(style::font(style::metrics::small));
    g.drawText(text, area, juce::Justification::centredLeft, true);
}
inline const juce::String uncalibratedText { "Recording latency not calibrated for this buffer" };
}

// D137: Settings › Audio › Recording latency. One row per buffer size; the correction is typed in whole
// samples (empty clears it). Calibrate and Reset run their commands.
class RecordingLatencyTable final : public juce::Component
{
public:
    struct Row
    {
        int buffer = 0;
        bool inUse = false, lowLatency = false;
        std::optional<recordingLatency::Correction> correction;
    };
    struct State
    {
        juce::String device;
        double rate = 0;
        std::vector<Row> rows;
        bool uncalibrated = false, canCalibrate = false;
    };
    std::function<juce::Result(int buffer, std::optional<int> samples)> onEdit;
    std::function<void()> onCalibrate, onReset;

    RecordingLatencyTable()
    {
        setTitle("Recording latency");
        calibrate.setButtonText(juce::String::fromUTF8("Calibrate Recording Latency…"));
        reset.setButtonText(juce::String::fromUTF8("Reset…"));
        reset.setColour(juce::TextButton::textColourOffId, palette::danger);
        calibrate.onClick = [this] { if (onCalibrate) onCalibrate(); };
        reset.onClick = [this] { if (onReset) onReset(); };
        for (auto* button : { &calibrate, &reset }) addAndMakeVisible(*button);
    }
    void setState(State next)
    {
        const bool shape = rowsShape(next) != rowsShape(state);
        state = std::move(next);
        if (shape)
        {
            fields.clear();
            for (const auto& row : state.rows)
            {
                auto field = std::make_unique<juce::TextEditor>();
                field->setTitle("Recording latency correction at " + juce::String(row.buffer) + " samples");
                field->setJustification(juce::Justification::centredRight);
                field->setInputRestrictions(6, "-+0123456789");
                field->setSelectAllWhenFocused(true);
                const int buffer = row.buffer;
                auto* raw = field.get();
                field->onReturnKey = [this, raw, buffer] { commit(*raw, buffer); };
                field->onFocusLost = [this, raw, buffer] { commit(*raw, buffer); };
                field->onEscapeKey = [this] { setState(state); };
                addAndMakeVisible(*field);
                fields.push_back(std::move(field));
            }
        }
        for (size_t i = 0; i < state.rows.size(); ++i)
        {
            const auto& c = state.rows[i].correction;
            fields[i]->setText(c ? juce::String(c->samples) : juce::String(), juce::dontSendNotification);
            fields[i]->setColour(juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
            fields[i]->setTooltip("Whole samples, -2400 to 2400. Positive lands recordings later; empty removes the correction.");
        }
        calibrate.setEnabled(state.canCalibrate);
        updateTooltips();
        reset.setEnabled(std::any_of(state.rows.begin(), state.rows.end(), [](const Row& r) { return r.correction.has_value(); }));
        resized();
        repaint();
    }
    void setHints(const juce::String& calibrateKey, const juce::String& resetKey)
    {
        keys = { calibrateKey, resetKey };
        updateTooltips();
    }
    int preferredHeight() const { return 24 + 4 + 18 + (int) state.rows.size() * 26 + 4 + 34 + 8 + 24 + (state.uncalibrated ? 22 : 0); }
    juce::TextEditor* field(int index) { return juce::isPositiveAndBelow(index, (int) fields.size()) ? fields[(size_t) index].get() : nullptr; }
    juce::TextButton calibrate, reset;

    void resized() override
    {
        auto area = tableArea();
        area.removeFromTop(18);
        for (auto& field : fields)
        {
            auto row = area.removeFromTop(26);
            field->setBounds(row.withX(row.getX() + columns[0]).withWidth(64).withSizeKeepingCentre(64, 22));
        }
        area.removeFromTop(4 + 34 + 8);
        auto buttons = area.removeFromTop(24);
        calibrate.setBounds(buttons.removeFromLeft(220));
        buttons.removeFromLeft(8);
        reset.setBounds(buttons.removeFromLeft(96));
    }
    void paint(juce::Graphics& g) override
    {
        auto area = getLocalBounds();
        g.setColour(palette::text);
        g.setFont(style::font(style::metrics::heading).boldened());
        g.drawText("Recording latency", area.removeFromTop(24), juce::Justification::centredLeft, true);
        area.removeFromTop(4);
        g.setColour(palette::secondary);
        g.setFont(style::font());
        if (tableLeft() >= 168) g.drawText("Corrections", area.withWidth(160).withHeight(24), juce::Justification::centredLeft, true);
        auto table = tableArea();
        g.setFont(style::font(style::metrics::small));
        auto heads = table.removeFromTop(18);
        const char* const captions[] { "BUFFER", "CORRECTION", "SOURCE", "DATE", "SPREAD" };
        const int starts[] { 0, columns[0], columns[2], columns[3], columns[4] };
        for (int i = 0; i < 5; ++i) g.drawText(captions[i], heads.withTrimmedLeft(starts[i]).withWidth(i == 1 ? 180 : 110), juce::Justification::centredLeft, true);
        for (const auto& row : state.rows)
        {
            auto line = table.removeFromTop(26);
            const auto tag = row.inUse ? juce::String::fromUTF8(" · in use") : row.lowLatency ? juce::String::fromUTF8(" · low-latency") : juce::String();
            auto bufferCell = line.withWidth(columns[0] - 8);
            g.setColour(palette::text);
            g.setFont(row.inUse ? style::font().boldened() : style::font());
            const auto number = juce::String(row.buffer);
            const int numberWidth = juce::roundToInt(juce::TextLayout::getStringWidth(g.getCurrentFont(), number)) + 1;
            g.drawText(number, bufferCell.removeFromLeft(numberWidth), juce::Justification::centredLeft, false);
            g.setColour(palette::secondary);
            g.setFont(style::font());
            g.drawText(tag, bufferCell, juce::Justification::centredLeft, true);
            if (!row.correction)
            {
                g.setColour(palette::disabled);
                g.drawText("Not calibrated", line.withTrimmedLeft(columns[1]), juce::Justification::centredLeft, true);
                continue;
            }
            const auto& c = *row.correction;
            g.setColour(palette::secondary);
            g.drawText(juce::String::fromUTF8("samples · ") + recordingLatencyView::milliseconds(c.samples, state.rate),
                       line.withTrimmedLeft(columns[1]).withWidth(columns[2] - columns[1]), juce::Justification::centredLeft, true);
            g.setColour(palette::text);
            g.drawText(c.measured ? "Measured" : "Manual", line.withTrimmedLeft(columns[2]).withWidth(columns[3] - columns[2]), juce::Justification::centredLeft, true);
            g.setColour(palette::secondary);
            g.drawText(recordingLatencyView::day(c.date), line.withTrimmedLeft(columns[3]).withWidth(columns[4] - columns[3]), juce::Justification::centredLeft, true);
            g.setColour(c.measured ? palette::secondary : palette::disabled);
            g.drawText(c.measured ? juce::String(c.spread) + " samples" : juce::String::fromUTF8("—"), line.withTrimmedLeft(columns[4]), juce::Justification::centredLeft, true);
        }
        table.removeFromTop(4);
        g.setColour(palette::secondary);
        g.setFont(style::font(style::metrics::small));
        const auto rate = state.rate > 0 ? juce::String(state.rate / 1000.0, state.rate == std::floor(state.rate / 1000.0) * 1000.0 ? 0 : 1) + " kHz" : juce::String();
        g.drawFittedText("Applies to every input of " + (state.device.isEmpty() ? juce::String("the audio device") : state.device) + (rate.isEmpty() ? "" : " at " + rate)
                         + ", for recordings started from now on; existing clips are never moved. Type a value to set it by hand "
                           "(+ lands recordings later); clear it to remove the correction.",
                         table.removeFromTop(34), juce::Justification::topLeft, 2, 1.0f);
        table.removeFromTop(8 + 24);
        if (state.uncalibrated) recordingLatencyView::drawWarning(g, table.removeFromTop(22), recordingLatencyView::uncalibratedText);
    }

private:
    static juce::String rowsShape(const State& s)
    {
        juce::String shape;
        for (const auto& row : s.rows) shape << row.buffer << ",";
        return shape;
    }
    void updateTooltips()
    {
        calibrate.setTooltip(state.canCalibrate ? withShortcut("Calibrate Recording Latency", keys.first)
                                                : juce::String("Calibration needs an open audio device with an enabled input and output, and no recording."));
        reset.setTooltip(withShortcut("Reset Recording Latency", keys.second));
    }
    std::pair<juce::String, juce::String> keys;
    // Beside the 160-pixel label when the page is wide enough; under the heading, from the left edge, when it is not.
    int tableLeft() const { return juce::jlimit(0, 168, getWidth() - tableWidth); }
    juce::Rectangle<int> tableArea() const { return getLocalBounds().withTrimmedTop(28).withTrimmedLeft(tableLeft()).withWidth(std::min(tableWidth, getWidth())); }
    static constexpr int tableWidth = 560;
    void commit(juce::TextEditor& field, int buffer)
    {
        if (!onEdit) return;
        const auto text = field.getText().trim();
        std::optional<int> value;
        if (text.isNotEmpty()) value = text.getIntValue();
        for (const auto& row : state.rows)
            if (row.buffer == buffer && (row.correction ? std::optional<int>(row.correction->samples) : std::nullopt) == value) return;
        const auto result = onEdit(buffer, value);
        if (result.failed())
        {
            field.setColour(juce::TextEditor::outlineColourId, palette::danger);
            field.setTooltip(result.getErrorMessage());
            field.repaint();
        }
    }
    // x of correction field, of its unit text, of source, of date, of spread
    static constexpr int columns[] { 104, 176, 296, 380, 470 };
    State state;
    std::vector<std::unique_ptr<juce::TextEditor>> fields;
};

// D137: a caption over one line of text, the setup step's list of buffer sizes.
class CaptionedLine final : public juce::Component
{
public:
    CaptionedLine(juce::String captionText, juce::String lineText) : caption(std::move(captionText)), line(std::move(lineText)) {}
    void paint(juce::Graphics& g) override
    {
        auto area = getLocalBounds();
        g.setColour(palette::secondary);
        g.setFont(style::font(style::metrics::small));
        g.drawText(caption.toUpperCase(), area.removeFromTop(18), juce::Justification::centredLeft, true);
        g.setColour(palette::text);
        g.setFont(style::font());
        g.drawText(line, area.removeFromTop(24), juce::Justification::centredLeft, true);
    }
    static constexpr int height = 42;

private:
    juce::String caption, line;
};

// D137: the body of the calibration dialog while measuring and for the results: one line per buffer size.
class CalibrationRows final : public juce::Component
{
public:
    struct Line { int buffer = 0; juce::String value, now; bool refused = false, pending = false; };
    void setLines(std::vector<Line> next, bool results, juce::String heading = {})
    {
        lines = std::move(next);
        showResults = results;
        status = std::move(heading);
        repaint();
    }
    // Measuring: a status line over the rows; results: column captions over them.
    static int heightFor(size_t count, bool results) { return (results ? 18 : 24) + (int) count * 24; }
    void paint(juce::Graphics& g) override
    {
        auto area = getLocalBounds();
        if (!showResults)
        {
            g.setFont(style::font());
            g.setColour(palette::text);
            g.drawText(status, area.removeFromTop(24), juce::Justification::centredLeft, true);
        }
        g.setFont(style::font(style::metrics::small));
        g.setColour(palette::secondary);
        if (showResults)
        {
            auto heads = area.removeFromTop(18);
            g.drawText("BUFFER", heads.removeFromLeft(64), juce::Justification::centredLeft, true);
            g.drawText("NEW CORRECTION", heads.removeFromLeft(280), juce::Justification::centredLeft, true);
            g.drawText("NOW", heads, juce::Justification::centredLeft, true);
        }
        for (const auto& line : lines)
        {
            auto row = area.removeFromTop(24);
            g.setFont(style::font());
            g.setColour(palette::secondary);
            g.drawText(juce::String(line.buffer), row.removeFromLeft(64), juce::Justification::centredLeft, true);
            g.setColour(line.refused ? palette::danger : line.pending ? palette::disabled : palette::text);
            g.drawText(line.value, row.removeFromLeft(showResults ? 280 : row.getWidth()), juce::Justification::centredLeft, true);
            if (showResults)
            {
                g.setColour(palette::secondary);
                g.drawText(line.now, row, juce::Justification::centredLeft, true);
            }
        }
    }

private:
    std::vector<Line> lines;
    bool showResults = false;
    juce::String status;
};

// D137: the three steps of the calibration dialog, built here so the app and the checks show the same boxes.
namespace recordingLatencyView
{
inline juce::String rateText(double rate)
{
    const bool whole = std::abs(rate / 1000.0 - std::round(rate / 1000.0)) < 1.0e-6;
    return juce::String(rate / 1000.0, whole ? 0 : 1) + " kHz";
}
inline const juce::String calibrationTitle { "Calibrate Recording Latency" };
inline style::Dialog::Options setupOptions(const juce::StringArray& outputs, int output, const juce::StringArray& inputs, int input,
                                           double rate, const juce::Array<int>& buffers)
{
    juce::StringArray sizes;
    for (int size : buffers) sizes.add(juce::String(size));
    const auto dot = juce::String::fromUTF8(" · ");
    auto summary = std::make_shared<CaptionedLine>("Buffer sizes" + dot + rateText(rate),
                                                   sizes.joinIntoString(dot) + juce::String::fromUTF8(" — about ") + juce::String(buffers.size() * 3) + " s");
    return style::Dialog::Options().withTitle(calibrationTitle)
        .withMessage(juce::String::fromUTF8("Connect a cable from the output to the input below, turn the interface's direct monitoring off and keep "
                     "the input gain low. Clef plays short clicks at −20 dBFS on that output only, about 3 s for each buffer size, "
                     "then puts your settings back."))
        .withChoice("output", "Output", outputs, output).withChoice("input", "Input", inputs, input)
        .withContent(summary, CaptionedLine::height)
        .withButton(juce::String::fromUTF8("Start ↩"), 1).withButton("Cancel", 0);
}
inline std::vector<CalibrationRows::Line> progressLines(const std::vector<recordingLatency::Calibration::Row>& rows, juce::String& heading)
{
    using State = recordingLatency::Calibration::Row::State;
    std::vector<CalibrationRows::Line> lines;
    for (size_t i = 0; i < rows.size(); ++i)
    {
        const auto& row = rows[i];
        CalibrationRows::Line line { row.buffer };
        switch (row.state)
        {
            case State::waiting: line.value = "Waiting"; line.pending = true; break;
            case State::measuring:
                line.value = juce::String::fromUTF8("Measuring…");
                heading = "Measuring " + juce::String(row.buffer) + " samples (" + juce::String((int) i + 1) + " of " + juce::String((int) rows.size()) + juce::String::fromUTF8(")…");
                break;
            case State::measured: line.value = signedSamples(row.correction) + " samples"; break;
            case State::refused: line.value = row.refusal; line.refused = true; break;
        }
        lines.push_back(line);
    }
    return lines;
}
inline style::Dialog::Options measuringOptions(std::shared_ptr<CalibrationRows> body, size_t count)
{
    return style::Dialog::Options().withTitle(calibrationTitle)
        .withMessage("Stop silences the output at once and keeps nothing. A device disconnect or change ends the pass the same way.")
        .withContent(std::move(body), CalibrationRows::heightFor(count, false)).withButton("Stop", 0);
}
// One line per measured buffer: the new correction beside today's; a refused buffer keeps its value.
inline std::vector<CalibrationRows::Line> resultLines(const std::vector<recordingLatency::Calibration::Row>& rows, double rate,
                                                      const std::function<std::optional<recordingLatency::Correction>(int)>& existing)
{
    std::vector<CalibrationRows::Line> lines;
    for (const auto& row : rows)
    {
        CalibrationRows::Line line { row.buffer };
        const auto now = existing(row.buffer);
        line.now = now ? signedSamples(now->samples) + (now->measured ? "" : " (Manual)") : juce::String::fromUTF8("—");
        if (row.state == recordingLatency::Calibration::Row::State::measured)
            line.value = signedSamples(row.correction) + juce::String::fromUTF8(" samples · ") + milliseconds(row.correction, rate);
        else
        {
            line.value = row.refusal + juce::String::fromUTF8(" — keeps its value");
            line.refused = true;
        }
        lines.push_back(line);
    }
    return lines;
}
inline style::Dialog::Options resultsOptions(std::vector<CalibrationRows::Line> lines, int measured, const juce::String& inputName,
                                             const juce::String& device, double rate)
{
    const auto count = lines.size();
    auto body = std::make_shared<CalibrationRows>();
    body->setLines(std::move(lines), true);
    auto options = style::Dialog::Options().withTitle(calibrationTitle)
        .withMessage(juce::String(measured) + " of " + juce::String((int) count) + " buffer sizes measured on " + inputName + ". "
                     + (measured == 0 ? juce::String("Nothing is stored.")
                                      : "Apply stores them for every input of " + device + " at " + rateText(rate) + "; existing clips are not moved."))
        .withContent(body, CalibrationRows::heightFor(count, true));
    if (measured > 0) options = options.withButton(juce::String::fromUTF8("Apply ↩"), 1);
    return options.withButton(measured == 0 ? "Close" : "Cancel", 0);
}
}
}
