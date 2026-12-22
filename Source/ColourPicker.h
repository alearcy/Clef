#pragma once
#include "ComposerTheme.h"
#include <functional>
#include <memory>
#include <vector>

namespace composer
{
// UI10: the one colour chooser (tracks, folders, markers, blocks, lanes, articulation rows): a
// preview, then OK applies once (onApply) and Cancel or Escape discards (onCancel). Never a fixed
// swatch list: the swatch row under the selector holds only the composer's own favourites ("+" saves the
// shown colour, a click previews a favourite, right-click removes it); onFavouritesChanged stores them.
// It lives in the app because JUCE's ColourSelector belongs to juce_gui_extra, which the style kit does not link.
class ColourPicker final : public juce::Component, private juce::ChangeListener
{
public:
    static constexpr int swatchSize = 20, swatchGap = 4, maximumFavourites = 16;

    ColourPicker(const juce::String& what, juce::Colour initial, std::vector<juce::Colour> favouriteColours = {})
        : selector(juce::ColourSelector::showColourAtTop | juce::ColourSelector::editableColour
                 | juce::ColourSelector::showSliders | juce::ColourSelector::showColourspace),
          favourites(std::move(favouriteColours))
    {
        selector.setCurrentColour(initial, juce::dontSendNotification);
        addAndMakeVisible(selector);
        addAndMakeVisible(okButton);
        addAndMakeVisible(cancelButton);
        addAndMakeVisible(saveButton);
        selector.setTitle(what + " colour picker. Preview here; OK applies one undoable change, Cancel or Escape discards it.");
        okButton.setTitle("Apply " + what.toLowerCase() + " colour");
        cancelButton.setTitle("Cancel " + what.toLowerCase() + " colour change");
        saveButton.setTitle("Save colour to favourites");
        saveButton.setTooltip("Save the shown colour to the favourites, for every project");
        okButton.onClick = [this] { if (onApply) onApply(selector.getCurrentColour()); };
        cancelButton.onClick = [this] { if (onCancel) onCancel(); };
        saveButton.onClick = [this] { addFavourite(selector.getCurrentColour()); };
        selector.addChangeListener(this);
        rebuildSwatches();
    }
    ~ColourPicker() override { selector.removeChangeListener(this); }
    std::function<void(juce::Colour)> onApply;
    std::function<void()> onCancel;
    std::function<void(const std::vector<juce::Colour>&)> onFavouritesChanged;

    juce::Colour currentColour() const { return selector.getCurrentColour(); }
    const std::vector<juce::Colour>& favouriteColours() const { return favourites; }
    void addFavourite(juce::Colour colour)
    {
        if (contains(colour) || static_cast<int>(favourites.size()) >= maximumFavourites) return;
        favourites.push_back(colour);
        favouritesChanged();
    }
    void removeFavourite(int index)
    {
        if (!juce::isPositiveAndBelow(index, static_cast<int>(favourites.size()))) return;
        favourites.erase(favourites.begin() + index);
        favouritesChanged();
    }
    void chooseFavourite(int index)
    {
        if (!juce::isPositiveAndBelow(index, static_cast<int>(favourites.size()))) return;
        // Silent: with a synchronous notification JUCE's red slider writes back the new red with the old green
        // and blue before those two sliders have moved.
        selector.setCurrentColour(favourites[static_cast<size_t>(index)], juce::dontSendNotification);
        syncSaveButton();
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(8);
        auto buttons = area.removeFromBottom(40).reduced(0, 4);
        auto row = area.removeFromBottom(swatchSize + 8).withTrimmedTop(8);
        selector.setBounds(area);
        cancelButton.setBounds(buttons.removeFromRight(86));
        buttons.removeFromRight(8);
        okButton.setBounds(buttons.removeFromRight(86));
        saveButton.setBounds(row.removeFromLeft(swatchSize).withHeight(swatchSize));
        row.removeFromLeft(swatchGap * 2);
        for (auto& swatch : swatches)
        {
            swatch->setBounds(row.removeFromLeft(swatchSize).withHeight(swatchSize));
            row.removeFromLeft(swatchGap);
        }
    }

private:
    class Swatch final : public juce::Button
    {
    public:
        Swatch(ColourPicker& p, int i, juce::Colour c) : juce::Button("Favourite colour"), picker(p), index(i), colour(c)
        {
            setTitle("Favourite colour " + c.toDisplayString(false));
            setTooltip("#" + c.toDisplayString(false) + ". Click to preview it, right-click to remove it from the favourites");
            setWantsKeyboardFocus(false);
        }
        void paintButton(juce::Graphics& g, bool over, bool) override
        {
            const auto r = getLocalBounds().toFloat().reduced(1.0f);
            g.setColour(colour);
            g.fillRoundedRectangle(r, 3.0f);
            const bool shown = picker.selector.getCurrentColour() == colour;
            g.setColour(shown ? palette::accent : over ? palette::text : palette::divider);
            g.drawRoundedRectangle(r, 3.0f, shown ? 2.0f : 1.0f);
        }
        void clicked(const juce::ModifierKeys& mods) override
        {
            if (mods.isPopupMenu()) picker.removeFavourite(index);
            else picker.chooseFavourite(index);
        }
    private:
        ColourPicker& picker;
        const int index;
        const juce::Colour colour;
    };

    void changeListenerCallback(juce::ChangeBroadcaster*) override { syncSaveButton(); }
    bool contains(juce::Colour colour) const { return std::find(favourites.begin(), favourites.end(), colour) != favourites.end(); }
    void favouritesChanged()
    {
        if (onFavouritesChanged) onFavouritesChanged(favourites);
        juce::Component::SafePointer<ColourPicker> safe(this);
        // A swatch may be the one being clicked: rebuild once its click has returned.
        juce::MessageManager::callAsync([safe] { if (safe) safe->rebuildSwatches(); });
    }
    void rebuildSwatches()
    {
        swatches.clear();
        for (size_t i = 0; i < favourites.size(); ++i)
        {
            swatches.push_back(std::make_unique<Swatch>(*this, static_cast<int>(i), favourites[i]));
            addAndMakeVisible(*swatches.back());
        }
        syncSaveButton();
        resized();
    }
    void syncSaveButton()
    {
        saveButton.setEnabled(!contains(selector.getCurrentColour()) && static_cast<int>(favourites.size()) < maximumFavourites);
        for (auto& swatch : swatches) swatch->repaint();
    }

    juce::ColourSelector selector;
    std::vector<juce::Colour> favourites;
    std::vector<std::unique_ptr<Swatch>> swatches;
    juce::TextButton okButton { "OK" }, cancelButton { "Cancel" }, saveButton { "+" };
};
}
