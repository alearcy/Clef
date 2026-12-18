#pragma once
#include <tracktion_engine/tracktion_engine.h>
#include <functional>
#include <memory>

namespace composer
{
// D61: an automatable parameter moved by the host (fader, pan, width, a lane reset), as one undoable change.
// Tracktion writes a native parameter's value into its plugin's state through the edit's undo manager, and
// refuses such a write from inside an undo or redo. The two actions below bracket that write: the first puts
// the live parameter back on undo, after the state has been restored; the last reapplies it on redo.
// On undo and redo the live parameter takes the value the state was restored to, so Tracktion finds nothing to
// write back: while a curve plays, the parameter's base value follows the automation and differs from the stored one.
class ParameterAction : public juce::UndoableAction
{
public:
    static void perform(juce::UndoManager& history, tracktion::AutomatableParameter::Ptr parameter, const std::function<void()>& change)
    {
        if (parameter == nullptr) return;
        auto* plugin = parameter->getPlugin();
        auto state = plugin != nullptr ? plugin->state : juce::ValueTree();
        auto recorded = std::make_shared<Change>();
        juce::NamedValueSet before;
        for (int i = 0; i < state.getNumProperties(); ++i) before.set(state.getPropertyName(i), state.getProperty(state.getPropertyName(i)));
        history.perform(new ParameterAction(history, parameter, state, recorded, parameter->getCurrentBaseValue(), true));
        change();
        for (int i = 0; i < state.getNumProperties(); ++i)
        {
            const auto name = state.getPropertyName(i);
            if (!before.contains(name)) recorded->added.add(name);
            if (!before.contains(name) || before[name] != state.getProperty(name)) recorded->written.add(name);
        }
        // The change wrote one numeric property holding exactly the new parameter value: the attached value.
        if (recorded->written.size() == 1)
            if (const auto stored = state.getProperty(recorded->written.getFirst()); (stored.isDouble() || stored.isInt())
                && juce::approximatelyEqual(static_cast<float>(stored), parameter->getCurrentBaseValue()))
                recorded->attached = recorded->written.getFirst();
        history.perform(new ParameterAction(history, parameter, state, recorded, parameter->getCurrentBaseValue(), false));
    }
    bool perform() override
    {
        if (!history.isPerformingUndoRedo()) return true;
        // The property brought back by undo() goes again before the redone change creates it.
        if (first) { for (const auto& property : change->added) state.removeProperty(property, nullptr); }
        else followState(value);
        return true;
    }
    bool undo() override
    {
        if (!first) return true;
        // A property the change created is gone again; it comes back, outside the history, holding the old
        // value, so that following it writes nothing.
        for (const auto& property : change->added)
            if (!state.hasProperty(property)) state.setProperty(property, value, nullptr);
        followState(value);
        return true;
    }
    int getSizeInUnits() override { return 16; }

private:
    // What the change did to the plugin state: the properties it created, and every property it wrote.
    struct Change
    {
        juce::Array<juce::Identifier> added, written;
        juce::Identifier attached;
    };
    ParameterAction(juce::UndoManager& h, tracktion::AutomatableParameter::Ptr p, juce::ValueTree s,
                    std::shared_ptr<Change> c, float v, bool isFirst)
        : history(h), parameter(std::move(p)), state(std::move(s)), change(std::move(c)), value(v), first(isFirst) {}
    void apply(float target) { parameter->setParameter(target, juce::sendNotification); }
    // After undo or redo restored the state: the live parameter takes the restored attached value, so Tracktion
    // finds nothing to write back. Without an attached value it takes `fallback`, unless a curve owns the live
    // value: then the base captured at perform time may differ from the state, and setting it would make
    // Tracktion write the state from inside the undo or redo.
    void followState(float fallback)
    {
        if (change->attached.isValid() && state.hasProperty(change->attached)) apply(static_cast<float>(state.getProperty(change->attached)));
        else if (!parameter->isAutomationActive()) apply(fallback);
    }
    juce::UndoManager& history;
    tracktion::AutomatableParameter::Ptr parameter;
    juce::ValueTree state;
    std::shared_ptr<Change> change;
    float value = 0;
    bool first = false;
};
}
