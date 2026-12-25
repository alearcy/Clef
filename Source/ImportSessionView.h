#pragma once
// D148: the body of the Import from Clef Session dialog: the source's tracks and folders to tick, and what comes
// with them. The owner puts it in the kit dialog, whose Import button (result 1) it enables. Message thread only.
#include "ProjectSession.h"
#include <ComposerStyle.h>

namespace composer
{
class ImportSessionView final : public juce::Component
{
public:
    static constexpr int rowHeight = 28, captionHeight = 16, optionHeight = 24, noteHeight = 32, visibleRows = 8;

    ImportSessionView(std::vector<ImportRow> source, const ImportChoice& remembered)
    {
        for (auto& row : source)
        {
            auto view = std::make_unique<Row>(std::move(row));
            view->include.onClick = [this, index = list.size()] { ticked(index); };
            rows.addAndMakeVisible(*view);
            list.push_back(std::move(view));
        }
        viewport.setViewedComponent(&rows, false);
        viewport.setScrollBarsShown(true, false);
        addAndMakeVisible(viewport);
        const bool values[] { remembered.parts, remembered.automation, remembered.mixer, remembered.inserts, remembered.sends };
        const char* names[] { "Parts", "Automation", "Mixer settings", "Inserts", "Sends" };
        for (int i = 0; i < 5; ++i)
        {
            options[i].setButtonText(names[i]);
            options[i].setToggleState(values[i], juce::dontSendNotification);
            options[i].setWantsKeyboardFocus(false);
            addAndMakeVisible(options[i]);
        }
    }

    int preferredHeight() const
    {
        return captionHeight + 4 + listHeight() + 16 + captionHeight + 4 + 2 * optionHeight + 8 + noteHeight;
    }
    ImportChoice choice() const
    {
        ImportChoice result;
        for (const auto& row : list)
            if (row->include.getToggleState()) result.rows.insert(row->entry.id);
        result.parts = options[0].getToggleState();
        result.automation = options[1].getToggleState();
        result.mixer = options[2].getToggleState();
        result.inserts = options[3].getToggleState();
        result.sends = options[4].getToggleState();
        return result;
    }
    // Ticks a row as a click does.
    void tick(const juce::String& id, bool on)
    {
        for (size_t i = 0; i < list.size(); ++i)
            if (list[i]->entry.id == id)
            {
                list[i]->include.setToggleState(on, juce::dontSendNotification);
                ticked(i);
            }
    }
    void updateButton()
    {
        if (auto* dialog = style::Dialog::containing(this))
            if (auto* button = dialog->button(1))
                button->setEnabled(std::any_of(list.begin(), list.end(), [](const auto& row) { return row->include.getToggleState(); }));
    }

    void paint(juce::Graphics& g) override
    {
        g.setColour(style::colours::secondary);
        g.setFont(style::font(style::metrics::small));
        g.drawText("TRACKS", 0, 0, getWidth(), captionHeight, juce::Justification::centredLeft);
        g.drawText("INCLUDE", 0, includeTop(), getWidth(), captionHeight, juce::Justification::centredLeft);
        g.drawFittedText(juce::String::fromUTF8("Parts keep their bar and beat and follow this project\xe2\x80\x99s tempo. "
                                                "FX tracks needed by sends are added automatically."),
                         0, getHeight() - noteHeight, getWidth(), noteHeight, juce::Justification::topLeft, 2, 1.0f);
        g.setColour(style::colours::canvas);
        g.fillRect(viewport.getBounds());
    }

    void resized() override
    {
        viewport.setBounds(0, captionHeight + 4, getWidth(), listHeight());
        const auto contentHeight = (int) list.size() * rowHeight;
        rows.setSize(viewport.getWidth() - (contentHeight > viewport.getHeight() ? viewport.getScrollBarThickness() : 0), contentHeight);
        for (size_t i = 0; i < list.size(); ++i) list[i]->setBounds(0, (int) i * rowHeight, rows.getWidth(), rowHeight);
        const auto top = includeTop() + captionHeight + 4;
        for (int i = 0; i < 5; ++i)
            options[i].setBounds((i % 3) * getWidth() / 3, top + (i / 3) * optionHeight, getWidth() / 3, optionHeight);
    }

private:
    struct Row final : juce::Component
    {
        explicit Row(ImportRow row) : entry(std::move(row))
        {
            include.setTitle("Import " + entry.name);
            include.setWantsKeyboardFocus(false);
            addAndMakeVisible(include);
        }
        int left() const { return 6 + entry.depth * style::metrics::nesting; }
        void resized() override { include.setBounds(left(), 2, 24, getHeight() - 4); }
        void mouseUp(const juce::MouseEvent& event) override
        {
            // The name ticks the row too.
            if (!event.mouseWasDraggedSinceMouseDown()) include.triggerClick();
        }
        void paint(juce::Graphics& g) override
        {
            g.setColour(style::colours::divider);
            g.fillRect(0, getHeight() - 1, getWidth(), 1);
            g.setColour(entry.colour);
            g.fillRect(left() + 30, 6, style::metrics::stripe, getHeight() - 12);
            g.setColour(include.getToggleState() ? style::colours::text : style::colours::secondary);
            g.setFont(style::font());
            g.drawText(entry.name, left() + 41, 0, getWidth() - left() - 41 - 64, getHeight(), juce::Justification::centredLeft);
            g.setColour(style::colours::secondary);
            g.setFont(style::font(style::metrics::small));
            g.drawText(entry.kind, getWidth() - 64, 0, 56, getHeight(), juce::Justification::centredRight);
        }
        ImportRow entry;
        juce::ToggleButton include;
    };

    int listHeight() const { return juce::jlimit(1, visibleRows, (int) list.size()) * rowHeight; }
    int includeTop() const { return captionHeight + 4 + listHeight() + 16; }
    // A folder brings its children: ticking it, or unticking it, carries to the rows nested under it.
    void ticked(size_t index)
    {
        const bool on = list[index]->include.getToggleState();
        for (size_t i = index + 1; i < list.size() && list[i]->entry.depth > list[index]->entry.depth; ++i)
            list[i]->include.setToggleState(on, juce::dontSendNotification);
        rows.repaint();
        for (const auto& row : list) row->repaint();
        updateButton();
    }

    juce::Component rows;
    std::vector<std::unique_ptr<Row>> list;
    juce::Viewport viewport;
    juce::ToggleButton options[5];
};
}
