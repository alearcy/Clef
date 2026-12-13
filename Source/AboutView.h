#pragma once
// D125: the body of the About and Licenses dialogs (Window menu): read-only, scrollable text in the kit's colours.
// The owner puts it in the kit dialog. Message thread only.
#include "LicenseNotices.h"
#include <ComposerStyle.h>

namespace composer
{
class AboutView final : public juce::Component
{
public:
    enum class Page { about, licenses };

    static constexpr int aboutHeight = 150, licensesHeight = 340;

    explicit AboutView(Page page)
    {
        text.setMultiLine(true, true);
        text.setReadOnly(true);
        text.setCaretVisible(false);
        text.setScrollbarsShown(true);
        text.setPopupMenuEnabled(false);
        text.setFont(style::font(style::metrics::body));
        text.setColour(juce::TextEditor::backgroundColourId, style::colours::field);
        text.setColour(juce::TextEditor::textColourId, style::colours::text);
        text.setColour(juce::TextEditor::outlineColourId, style::colours::divider);
        text.setColour(juce::TextEditor::focusedOutlineColourId, style::colours::divider);
        text.setColour(juce::TextEditor::highlightColourId, style::colours::peacock);
        text.setText(page == Page::about ? aboutText() : licenseNotices::licenses(), false);
        text.setTitle(page == Page::about ? "About Clef" : "Licenses");
        addAndMakeVisible(text);
    }

    static juce::String version()
    {
        const auto* app = juce::JUCEApplicationBase::getInstance();
        return app != nullptr ? app->getApplicationVersion() : juce::String();
    }

    static juce::String aboutText()
    {
        return juce::String("Clef ") + version()
            + juce::String::fromUTF8("\nA macOS DAW for film, neo-classical and orchestral composers.\n\n"
                                     "Copyright \xc2\xa9 Alessandro Arcidiaco. Free software under the GNU Affero General Public License, version 3.\n"
                                     "Built with JUCE and Tracktion Engine. Source code: https://github.com/alearcy/composer-daw\n\n"
                                     "The licences of Clef and of every library it uses are in Window \xe2\x80\xba Licenses.");
    }

    void resized() override { text.setBounds(getLocalBounds()); }

private:
    juce::TextEditor text;
};
}
