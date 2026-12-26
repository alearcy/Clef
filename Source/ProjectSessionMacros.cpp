#include "ProjectSession.h"
#include "ProjectSessionRackHelpers.h"
#include "RandomColours.h"
#include "ArticulationValidation.h"
#include "RackModulatorNodes.h"
#include "MorphRender.h"
#include "OutputChannels.h"

namespace te = tracktion;

namespace composer
{
// D59.2 macros. Tracktion owns values, names and assignments; Composer keeps its own settings as
// extra properties on the same trees (macro kind, pin, learned CC; mapping values, curve, invert),
// so everything is saved, undone and later carried by a rack preset together.
namespace
{
const juce::Identifier kindID { "composerKind" }, pinnedID { "composerPinned" }, ccID { "composerCC" },
    channelID { "composerChannel" }, deviceID { "composerDevice" }, at0ID { "composerAt0" }, at100ID { "composerAt100" },
    curveID { "composerCurve" }, invertID { "composerInvert" }, exposedID { "composerExposed" },
    pinnedShownID { "composerPinnedMacrosShown" }, powerMacroID { "composerPowerMacro" }, powerAt0ID { "composerPowerAt0" },
    powerAt100ID { "composerPowerAt100" }, powerInvertID { "composerPowerInvert" };

te::MacroParameter* findMacro(te::RackType& rack, const juce::String& id)
{
    for (auto* macro : rack.getMacroParameters())
        if (macro->paramID == id) return macro;
    return nullptr;
}

te::MacroParameter::Assignment* assignmentOf(te::AutomatableParameter& parameter, te::MacroParameter& macro)
{
    for (auto* assignment : parameter.getAssignments())
        if (auto* found = dynamic_cast<te::MacroParameter::Assignment*>(assignment); found != nullptr && found->isForModifierSource(macro))
            return found;
    return nullptr;
}

// Every parameter of the rack's nodes a macro can drive, node by node in rack order.
template <typename Visit>
void forEachRackParameter(te::RackType& rack, Visit&& visit)
{
    for (auto* plugin : rack.getPlugins())
        for (auto* parameter : plugin->getAutomatableParameters())
            visit(*plugin, *parameter);
}

// Tracktion's assignment is a bend (-0.5..0.5, 0 linear) on an input range; Composer's curves are
// fixed points of it. Equal power sits close to the sine law; Step narrows the input to its midpoint.
void applyMapping(te::MacroParameter::Assignment& assignment, const ProjectSession::MacroMapping& mapping, juce::UndoManager* undo)
{
    const auto lo = static_cast<float>(mapping.invert ? mapping.at100 : mapping.at0);
    const auto hi = static_cast<float>(mapping.invert ? mapping.at0 : mapping.at100);
    float bend = 0.0f;
    switch (mapping.curve)
    {
        case ProjectSession::MacroCurve::exponential: bend = 0.45f; break;
        case ProjectSession::MacroCurve::logarithmic: bend = -0.45f; break;
        case ProjectSession::MacroCurve::equalPower: bend = -0.3f; break;
        default: break;
    }
    const bool step = mapping.curve == ProjectSession::MacroCurve::step;
    assignment.offset = lo;
    assignment.value = hi - lo;
    assignment.curve = bend;
    assignment.inputStart = step ? 0.499f : 0.0f;
    assignment.inputEnd = step ? 0.501f : 1.0f;
    auto state = assignment.state;
    state.setProperty(at0ID, mapping.at0, undo);
    state.setProperty(at100ID, mapping.at100, undo);
    state.setProperty(curveID, static_cast<int>(mapping.curve), undo);
    state.setProperty(invertID, mapping.invert, undo);
}

ProjectSession::MacroMapping mappingOf(te::Plugin& plugin, te::AutomatableParameter& parameter, te::MacroParameter::Assignment& assignment)
{
    ProjectSession::MacroMapping mapping;
    mapping.node = plugin.itemID.toString();
    mapping.parameter = parameter.paramID;
    mapping.label = plugin.getName() + juce::String::fromUTF8(" › ") + parameter.getParameterName();
    const auto& state = assignment.state;
    mapping.at0 = state.getProperty(at0ID, assignment.offset.get());
    mapping.at100 = state.getProperty(at100ID, assignment.offset.get() + assignment.value.get());
    mapping.curve = static_cast<ProjectSession::MacroCurve>(juce::jlimit(0, 4, static_cast<int>(state.getProperty(curveID, 0))));
    mapping.invert = state.getProperty(invertID, false);
    return mapping;
}

// A node's power follows a macro through properties on the node, since it has no parameter.
bool followsPower(te::Plugin& plugin, const te::MacroParameter& macro)
{
    return plugin.canBeDisabled() && plugin.state[powerMacroID].toString() == macro.paramID;
}

ProjectSession::MacroMapping powerMappingOf(te::Plugin& plugin)
{
    ProjectSession::MacroMapping mapping;
    mapping.node = plugin.itemID.toString();
    mapping.parameter = ProjectSession::nodePower;
    mapping.label = plugin.getName() + juce::String::fromUTF8(" › Power");
    mapping.at0 = plugin.state.getProperty(powerAt0ID, 0.0);
    mapping.at100 = plugin.state.getProperty(powerAt100ID, 1.0);
    mapping.invert = plugin.state.getProperty(powerInvertID, false);
    return mapping;
}

std::vector<te::Plugin*> powerTargets(te::RackType& rack, const te::MacroParameter& macro)
{
    std::vector<te::Plugin*> result;
    for (auto* plugin : rack.getPlugins())
        if (followsPower(*plugin, macro)) result.push_back(plugin);
    return result;
}

ProjectSession::Macro describeMacro(te::RackType& rack, te::MacroParameter& macro)
{
    ProjectSession::Macro result;
    result.id = macro.paramID;
    result.name = macro.macroName.get();
    result.kind = static_cast<ProjectSession::MacroKind>(juce::jlimit(0, 2, static_cast<int>(macro.state.getProperty(kindID, 0))));
    result.value = macro.getCurrentBaseValue(); // D59.4: a modulated macro sits at its base
    result.defaultValue = macro.getDefaultValue().value_or(0.0f);
    result.pinned = macro.state.getProperty(pinnedID, false);
    result.cc = macro.state.getProperty(ccID, -1);
    result.channel = macro.state.getProperty(channelID, 0);
    result.device = macro.state[deviceID].toString();
    forEachRackParameter(rack, [&](te::Plugin& plugin, te::AutomatableParameter& parameter)
    {
        if (auto* assignment = assignmentOf(parameter, macro)) result.mappings.push_back(mappingOf(plugin, parameter, *assignment));
    });
    for (auto* plugin : powerTargets(rack, macro)) result.mappings.push_back(powerMappingOf(*plugin));
    return result;
}

// The node of a power row: power rows follow the parameter rows, in describeMacro order.
te::Plugin* powerAt(te::RackType& rack, te::MacroParameter& macro, int index)
{
    int rows = 0;
    forEachRackParameter(rack, [&](te::Plugin&, te::AutomatableParameter& parameter) { if (assignmentOf(parameter, macro) != nullptr) ++rows; });
    const auto targets = powerTargets(rack, macro);
    return index >= rows && index - rows < static_cast<int>(targets.size()) ? targets[static_cast<size_t>(index - rows)] : nullptr;
}

// The parameter's assignment for one mapping row of a macro, in describeMacro order.
std::pair<te::AutomatableParameter*, te::MacroParameter::Assignment*> mappingAt(te::RackType& rack, te::MacroParameter& macro, int index)
{
    std::pair<te::AutomatableParameter*, te::MacroParameter::Assignment*> found {};
    int row = 0;
    forEachRackParameter(rack, [&](te::Plugin&, te::AutomatableParameter& parameter)
    {
        if (auto* assignment = assignmentOf(parameter, macro); assignment != nullptr && row++ == index) found = { &parameter, assignment };
    });
    return found;
}

// Power: on at or above half way between the mapped values at the two ends.
bool powerOn(te::Plugin& plugin, double macroValue)
{
    const auto mapping = powerMappingOf(plugin);
    const auto lo = mapping.invert ? mapping.at100 : mapping.at0, hi = mapping.invert ? mapping.at0 : mapping.at100;
    return lo + (hi - lo) * macroValue >= 0.5;
}

// `undo` null: a performance gesture (a controller) switches power without an undo step.
void followMacros(te::Edit& edit, te::MacroParameter& macro, juce::UndoManager* undo)
{
    const auto now = edit.getTransport().getPosition();
    for (auto parameter : te::getAllParametersBeingModifiedBy(edit, macro)) parameter->updateFromAutomationSources(now);
    // shortcut: follows only macro moves made through the session, not macro automation; hook D61's playback when it lands.
    const auto value = static_cast<double>(macro.getCurrentValue());
    for (auto type : edit.getRackList().getTypes())
        for (auto* plugin : powerTargets(*type, macro))
        {
            const bool on = powerOn(*plugin, value);
            if (plugin->isEnabled() != on) plugin->state.setProperty(te::IDs::enabled, on, undo);
        }
}

// Removes an assignment and leaves the target where the macro had put it.
void releaseTarget(te::AutomatableParameter& parameter, te::MacroParameter::Assignment& assignment)
{
    const auto effective = parameter.getCurrentValue();
    parameter.removeModifier(assignment);
    parameter.setParameter(effective, juce::sendNotificationSync);
}
}

std::vector<ProjectSession::Macro> ProjectSession::macros(const juce::String& rackID) const
{
    std::vector<Macro> result;
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    if (type == nullptr) return result;
    for (auto* macro : type->getMacroParameters()) result.push_back(describeMacro(*type, *macro));
    return result;
}

std::optional<ProjectSession::Macro> ProjectSession::macro(const juce::String& rackID, const juce::String& macroID) const
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    auto* found = type != nullptr ? findMacro(*type, macroID) : nullptr;
    if (found == nullptr) return std::nullopt;
    return describeMacro(*type, *found);
}

juce::Result ProjectSession::setMacroCount(const juce::String& rackID, int count)
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    if (type == nullptr) return juce::Result::fail("The rack no longer exists.");
    if (count < 1 || count > maximumMacros) return juce::Result::fail("A rack has 1 to 16 macros.");
    auto current = type->getMacroParameters();
    if (current.size() == count) return juce::Result::ok();
    for (int i = current.size() - 1; i >= count; --i)
        for (auto parameter : te::getAllParametersBeingModifiedBy(*edit, *current[i]))
            if (auto result = validateArticulationBase(*edit, *parameter, parameter->getCurrentValue()); result.failed()) return result;
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Macro count");
    auto& list = type->getMacroParameterListForWriting();
    for (int i = current.size(); i < count; ++i) list.createMacroParameter();
    // The highest macros go, with their mappings; their targets stay where the macro left them.
    for (int i = current.size() - 1; i >= count; --i)
    {
        auto macro = current[i];
        if (mapMacroID == macro->paramID) armMacroMap({}, {});
        for (auto parameter : te::getAllParametersBeingModifiedBy(*edit, *macro))
            if (auto* assignment = assignmentOf(*parameter, *macro)) releaseTarget(*parameter, *assignment);
        for (auto* plugin : powerTargets(*type, *macro)) plugin->state.removeProperty(powerMacroID, &history);
        list.removeMacroParameter(*macro);
    }
    history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}

juce::Result ProjectSession::setMacroValue(const juce::String& rackID, const juce::String& macroID, double value)
{
    if (macroID == morphMacro) return setMorph(rackID, value); // D59.4: the pinned morph
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    auto* macro = type != nullptr ? findMacro(*type, macroID) : nullptr;
    if (macro == nullptr) return juce::Result::fail("The macro no longer exists.");
    if (!std::isfinite(value)) return juce::Result::fail("Enter a number.");
    const auto clamped = juce::jlimit(0.0f, 1.0f, static_cast<float>(value));
    if (juce::approximatelyEqual(macro->getCurrentBaseValue(), clamped)) return juce::Result::ok();
    auto& history = edit->getUndoManager();
    if (!channelGesture) history.beginNewTransaction("Macro " + macro->macroName.get());
    macro->setParameter(clamped, juce::sendNotificationSync);
    followMacros(*edit, *macro, &edit->getUndoManager());
    if (!channelGesture) history.beginNewTransaction();
    ++macroRevision;
    modified = true;
    return juce::Result::ok();
}

juce::Result ProjectSession::resetMacro(const juce::String& rackID, const juce::String& macroID)
{
    if (macroID == morphMacro) return setMorph(rackID, 0.0);
    const auto found = macro(rackID, macroID);
    if (!found) return juce::Result::fail("The macro no longer exists.");
    return setMacroValue(rackID, macroID, found->defaultValue);
}

juce::Result ProjectSession::renameMacro(const juce::String& rackID, const juce::String& macroID, const juce::String& name)
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    auto* macro = type != nullptr ? findMacro(*type, macroID) : nullptr;
    if (macro == nullptr) return juce::Result::fail("The macro no longer exists.");
    const auto trimmed = name.trim();
    if (trimmed.isEmpty()) return juce::Result::fail("A macro needs a name.");
    if (trimmed == macro->macroName.get()) return juce::Result::ok();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Rename macro");
    macro->macroName = trimmed;
    history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}

juce::Result ProjectSession::setMacroKind(const juce::String& rackID, const juce::String& macroID, MacroKind kind)
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    auto* macro = type != nullptr ? findMacro(*type, macroID) : nullptr;
    if (macro == nullptr) return juce::Result::fail("The macro no longer exists.");
    if (static_cast<int>(macro->state.getProperty(kindID, 0)) == static_cast<int>(kind)) return juce::Result::ok();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Macro type");
    macro->state.setProperty(kindID, static_cast<int>(kind), &history);
    // A toggle or a button rests at an end: off unless it was past half way.
    if (kind != MacroKind::knob) macro->setParameter(kind == MacroKind::toggle && macro->getCurrentValue() >= 0.5f ? 1.0f : 0.0f, juce::sendNotificationSync);
    followMacros(*edit, *macro, &edit->getUndoManager());
    history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}

juce::Result ProjectSession::setMacroDefault(const juce::String& rackID, const juce::String& macroID, double value)
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    auto* macro = type != nullptr ? findMacro(*type, macroID) : nullptr;
    if (macro == nullptr) return juce::Result::fail("The macro no longer exists.");
    if (!std::isfinite(value)) return juce::Result::fail("Enter a number.");
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Macro default");
    macro->defaultValue = juce::jlimit(0.0f, 1.0f, static_cast<float>(value));
    history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}

juce::Result ProjectSession::setMacroPinned(const juce::String& rackID, const juce::String& macroID, bool pinned)
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    auto* macro = type != nullptr ? findMacro(*type, macroID) : nullptr;
    if (macro == nullptr) return juce::Result::fail("The macro no longer exists.");
    if (static_cast<bool>(macro->state.getProperty(pinnedID, false)) == pinned) return juce::Result::ok();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction(pinned ? "Pin macro" : "Unpin macro");
    macro->state.setProperty(pinnedID, pinned, &history);
    history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}

juce::String ProjectSession::macroMapping(const juce::String& rackID, const juce::String& node, const juce::String& parameterID) const
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    auto* plugin = type != nullptr ? findNode(*type, node) : nullptr;
    if (plugin != nullptr && parameterID == nodePower)
    {
        for (auto* macro : type->getMacroParameters())
            if (followsPower(*plugin, *macro)) return macro->macroName.get();
        return {};
    }
    auto parameter = plugin != nullptr ? plugin->getAutomatableParameterByID(parameterID) : nullptr;
    if (parameter == nullptr) return {};
    for (auto* macro : type->getMacroParameters())
        if (assignmentOf(*parameter, *macro) != nullptr) return macro->macroName.get();
    return {};
}

juce::Result ProjectSession::mapMacro(const juce::String& rackID, const juce::String& macroID, const juce::String& node, const juce::String& parameterID)
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    auto* macro = type != nullptr ? findMacro(*type, macroID) : nullptr;
    if (macro == nullptr) return juce::Result::fail("The macro no longer exists.");
    auto* plugin = findNode(*type, node);
    // D59.4: the morph sets the macros, so no macro may drive it.
    if (plugin != nullptr && isHidden(*plugin)) return juce::Result::fail("The morph moves the macros; a macro cannot map it.");
    if (plugin != nullptr && parameterID == nodePower)
    {
        if (!plugin->canBeDisabled()) return juce::Result::fail("That node cannot be bypassed.");
        if (followsPower(*plugin, *macro)) return juce::Result::ok();
        if (const auto other = macroMapping(rackID, node, parameterID); other.isNotEmpty())
            return juce::Result::fail(plugin->getName() + " power is already mapped to " + other + ".");
        auto& history = edit->getUndoManager();
        history.beginNewTransaction("Map macro");
        for (const auto& id : { powerAt0ID, powerAt100ID, powerInvertID }) plugin->state.removeProperty(id, &history);
        plugin->state.setProperty(powerMacroID, macroID, &history);
        followMacros(*edit, *macro, &history);
        history.beginNewTransaction();
        modified = true;
        return juce::Result::ok();
    }
    auto parameter = plugin != nullptr ? plugin->getAutomatableParameterByID(parameterID) : nullptr;
    if (parameter == nullptr) return juce::Result::fail("A macro maps parameters of its own rack's nodes.");
    if (assignmentOf(*parameter, *macro) != nullptr) return juce::Result::ok();
    if (const auto other = macroMapping(rackID, node, parameterID); other.isNotEmpty())
        return juce::Result::fail(parameter->getParameterName() + " is already mapped to " + other + ".");
    if (auto result = validateArticulationBase(*edit, *parameter, parameter->getValueRange().getStart()); result.failed()) return result;
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Map macro");
    // The base rests at the minimum, so the assignment alone sets the value between its two ends.
    parameter->setParameter(parameter->getValueRange().getStart(), juce::sendNotificationSync);
    auto added = parameter->addModifier(*macro, 1.0f, 0.0f, 0.0f);
    auto* assignment = dynamic_cast<te::MacroParameter::Assignment*>(added.get());
    if (assignment == nullptr) { history.undoCurrentTransactionOnly(); return juce::Result::fail("That parameter cannot follow a macro."); }
    applyMapping(*assignment, {}, &history);
    followMacros(*edit, *macro, &edit->getUndoManager());
    history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}

juce::Result ProjectSession::setMacroMapping(const juce::String& rackID, const juce::String& macroID, int index, const MacroMapping& mapping)
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    auto* macro = type != nullptr ? findMacro(*type, macroID) : nullptr;
    if (macro == nullptr) return juce::Result::fail("The macro no longer exists.");
    const auto [parameter, assignment] = mappingAt(*type, *macro, index);
    auto* power = assignment == nullptr ? powerAt(*type, *macro, index) : nullptr;
    if (assignment == nullptr && power == nullptr) return juce::Result::fail("The mapping no longer exists.");
    if (!std::isfinite(mapping.at0) || !std::isfinite(mapping.at100)) return juce::Result::fail("Enter a number.");
    auto clean = mapping;
    clean.at0 = juce::jlimit(0.0, 1.0, mapping.at0);
    clean.at100 = juce::jlimit(0.0, 1.0, mapping.at100);
    auto& history = edit->getUndoManager();
    if (!channelGesture) history.beginNewTransaction("Edit macro mapping");
    if (power != nullptr)
    {
        power->state.setProperty(powerAt0ID, clean.at0, &history);
        power->state.setProperty(powerAt100ID, clean.at100, &history);
        power->state.setProperty(powerInvertID, clean.invert, &history);
    }
    else applyMapping(*assignment, clean, &history);
    followMacros(*edit, *macro, &edit->getUndoManager());
    if (!channelGesture) history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}

juce::Result ProjectSession::unmapMacro(const juce::String& rackID, const juce::String& macroID, int index)
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    auto* macro = type != nullptr ? findMacro(*type, macroID) : nullptr;
    if (macro == nullptr) return juce::Result::fail("The macro no longer exists.");
    const auto [parameter, assignment] = mappingAt(*type, *macro, index);
    auto* power = assignment == nullptr ? powerAt(*type, *macro, index) : nullptr;
    if (assignment == nullptr && power == nullptr) return juce::Result::fail("The mapping no longer exists.");
    auto& history = edit->getUndoManager();
    if (parameter != nullptr)
        if (auto result = validateArticulationBase(*edit, *parameter, parameter->getCurrentValue()); result.failed()) return result;
    history.beginNewTransaction("Remove macro mapping");
    // A released node keeps the power state the macro left it in.
    if (power != nullptr) for (const auto& id : { powerMacroID, powerAt0ID, powerAt100ID, powerInvertID }) power->state.removeProperty(id, &history);
    else releaseTarget(*parameter, *assignment);
    history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}

double ProjectSession::rackParameterNormalised(const juce::String& rackID, const juce::String& node, const juce::String& parameterID) const
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    auto* plugin = type != nullptr ? findNode(*type, node) : nullptr;
    if (plugin != nullptr && parameterID == nodePower) return plugin->isEnabled() ? 1.0 : 0.0;
    auto parameter = plugin != nullptr ? plugin->getAutomatableParameterByID(parameterID) : nullptr;
    if (parameter == nullptr) return 0.0;
    if (const auto view = modulationView(rackID, node, parameterID)) return view->base; // D59.4: the knob sits at its base
    return parameter->getCurrentNormalisedValue();
}

juce::Result ProjectSession::setRackParameterNormalised(const juce::String& rackID, const juce::String& node, const juce::String& parameterID, double value)
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    auto* plugin = type != nullptr ? findNode(*type, node) : nullptr;
    auto parameter = plugin != nullptr ? plugin->getAutomatableParameterByID(parameterID) : nullptr;
    if (parameter == nullptr) return juce::Result::fail("The parameter no longer exists.");
    return setRackNodeValue(rackID, node, parameterID, parameter->valueRange.convertFrom0to1(juce::jlimit(0.0f, 1.0f, static_cast<float>(value))));
}

juce::String ProjectSession::rackParameterText(const juce::String& rackID, const juce::String& node, const juce::String& parameterID, double normalised) const
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    auto* plugin = type != nullptr ? findNode(*type, node) : nullptr;
    if (plugin != nullptr && parameterID == nodePower) return normalised >= 0.5 ? "On" : "Off";
    auto parameter = plugin != nullptr ? plugin->getAutomatableParameterByID(parameterID) : nullptr;
    if (parameter == nullptr) return {};
    const auto value = parameter->valueRange.convertFrom0to1(juce::jlimit(0.0f, 1.0f, static_cast<float>(normalised)));
    auto text = parameter->valueToString(value).trim();
    const auto label = parameter->getLabel().trim();
    if (label.isNotEmpty() && !text.endsWithIgnoreCase(label)) text << " " << label;
    return text;
}

std::optional<double> ProjectSession::parseRackParameter(const juce::String& rackID, const juce::String& node, const juce::String& parameterID, const juce::String& text) const
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    auto* plugin = type != nullptr ? findNode(*type, node) : nullptr;
    auto parameter = plugin != nullptr ? plugin->getAutomatableParameterByID(parameterID) : nullptr;
    const auto trimmed = text.trim();
    if (plugin != nullptr && parameterID == nodePower)
    {
        if (trimmed.equalsIgnoreCase("on") || trimmed == "1") return 1.0;
        if (trimmed.equalsIgnoreCase("off") || trimmed == "0") return 0.0;
        return std::nullopt;
    }
    if (parameter == nullptr || trimmed.isEmpty()) return std::nullopt;
    if (trimmed.startsWithIgnoreCase("-inf") || trimmed.startsWith(juce::String::fromUTF8("−inf"))) return 0.0;
    const auto value = parameter->stringToValue(trimmed.replace(juce::String::fromUTF8("−"), "-"));
    if (!std::isfinite(value)) return std::nullopt;
    return parameter->valueRange.convertTo0to1(parameter->getValueRange().clipValue(value));
}

std::vector<ProjectSession::RackParameter> ProjectSession::rackParameters(const juce::String& rackID, const juce::String& node) const
{
    std::vector<RackParameter> result;
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    auto* plugin = type != nullptr ? findNode(*type, node) : nullptr;
    if (plugin == nullptr) return result;
    for (auto* parameter : plugin->getAutomatableParameters()) result.push_back({ parameter->paramID, parameter->getParameterName() });
    return result;
}

juce::StringArray ProjectSession::exposedParameters(const juce::String& rackID, const juce::String& node) const
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    auto* plugin = type != nullptr ? findNode(*type, node) : nullptr;
    if (plugin == nullptr) return {};
    return juce::StringArray::fromTokens(plugin->state[exposedID].toString(), "\n", {});
}

juce::Result ProjectSession::setExposedParameters(const juce::String& rackID, const juce::String& node, const juce::StringArray& ids)
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    auto* plugin = type != nullptr ? findNode(*type, node) : nullptr;
    if (plugin == nullptr) return juce::Result::fail("The node no longer exists.");
    juce::StringArray valid;
    for (const auto& id : ids)
        if (plugin->getAutomatableParameterByID(id) != nullptr) valid.addIfNotAlreadyThere(id);
    const auto joined = valid.joinIntoString("\n");
    if (joined == plugin->state[exposedID].toString()) return juce::Result::ok();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Node parameters");
    plugin->state.setProperty(exposedID, joined, &history);
    history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}

//==============================================================================
// Map mode: every parameter of the armed rack is watched; the first one touched by the host or a
// plugin window (not by automation or a macro) is mapped, on the message thread.
struct ProjectSession::MacroTouch : te::AutomatableParameter::Listener, juce::AsyncUpdater
{
    MacroTouch(ProjectSession& s, te::RackType& rack) : session(s)
    {
        forEachRackParameter(rack, [this](te::Plugin& plugin, te::AutomatableParameter& parameter)
        {
            parameter.addListener(this);
            watched.push_back({ &parameter, plugin.itemID.toString() });
        });
    }
    ~MacroTouch() override
    {
        cancelPendingUpdate();
        for (auto& [parameter, node] : watched) parameter->removeListener(this);
    }
    void curveHasChanged(te::AutomatableParameter&) override {}
    void parameterChangeGestureBegin(te::AutomatableParameter& parameter) override { touched(parameter); }
    void parameterChanged(te::AutomatableParameter& parameter, float) override { touched(parameter); }
    void touched(te::AutomatableParameter& parameter)
    {
        if (muted || session.channelGesture) return;
        for (auto& [candidate, node] : watched)
            if (candidate.get() == &parameter) { pending = { node, parameter.paramID }; triggerAsyncUpdate(); }
    }
    void handleAsyncUpdate() override
    {
        if (!pending) return;
        const auto [node, parameter] = *pending;
        pending.reset();
        if (session.macroMapping(session.mapRack, node, parameter).isNotEmpty()) return;
        const juce::ScopedValueSetter<bool> quiet(muted, true);
        const auto result = session.mapMacro(session.mapRack, session.mapMacroID, node, parameter);
        if (result.wasOk() && session.onMacrosChanged) session.onMacrosChanged();
    }
    ProjectSession& session;
    std::vector<std::pair<te::AutomatableParameter::Ptr, juce::String>> watched;
    std::optional<std::pair<juce::String, juce::String>> pending;
    bool muted = false;
};

void ProjectSession::armMacroMap(const juce::String& rackID, const juce::String& macroID)
{
    macroTouch.reset();
    mapRack.clear();
    mapMacroID.clear();
    auto type = edit && macroID.isNotEmpty() ? findRack(*edit, rackID) : nullptr;
    if (type == nullptr || findMacro(*type, macroID) == nullptr) return;
    mapRack = rackID;
    mapMacroID = macroID;
    macroTouch = std::make_shared<MacroTouch>(*this, *type);
}

//==============================================================================
// Macro MIDI: one listener per physical input. Learning takes the next controller; otherwise
// controllers that some macro learned are queued for the message thread.
struct ProjectSession::MacroMidi : juce::AsyncUpdater
{
    struct Ear : te::PhysicalMidiInputDevice::Listener
    {
        Ear(MacroMidi& o, te::PhysicalMidiInputDevice& d) : owner(o), device(&d), name(d.getName()) {}
        void handleIncomingMidiMessage(const juce::MidiMessage& m) override
        {
            if (!m.isController()) return;
            {
                const juce::SpinLock::ScopedLockType lock(owner.lock);
                if (owner.queue.size() >= 256) return;
                owner.queue.push_back({ name, m.getChannel(), m.getControllerNumber(), m.getControllerValue() });
            }
            owner.triggerAsyncUpdate();
        }
        MacroMidi& owner;
        te::PhysicalMidiInputDevice* device;
        juce::String name;
    };
    struct Event { juce::String device; int channel, controller, value; };
    explicit MacroMidi(ProjectSession& s) : session(s) { queue.reserve(256); }
    ~MacroMidi() override { cancelPendingUpdate(); detach(); }
    void sync()
    {
        const auto devices = session.engine->getDeviceManager().getMidiInDevices();
        // A vanished device must never be touched again: only current device objects are detached.
        std::erase_if(ears, [&](const auto& ear)
        {
            return std::none_of(devices.begin(), devices.end(), [&](const auto& d) { return d.get() == ear->device; });
        });
        for (const auto& device : devices)
            if (auto* physical = dynamic_cast<te::PhysicalMidiInputDevice*>(device.get()))
                if (std::none_of(ears.begin(), ears.end(), [&](const auto& ear) { return ear->device == physical; }))
                {
                    ears.push_back(std::make_unique<Ear>(*this, *physical));
                    physical->addListener(ears.back().get());
                }
    }
    void detach()
    {
        for (const auto& device : session.engine->getDeviceManager().getMidiInDevices())
            for (const auto& ear : ears)
                if (ear->device == device.get()) ear->device->removeListener(ear.get());
        ears.clear();
    }
    void handleAsyncUpdate() override
    {
        std::vector<Event> events;
        { const juce::SpinLock::ScopedLockType lock(this->lock); events.swap(queue); queue.reserve(256); }
        for (const auto& event : events) session.receiveMacroController(event.device, event.channel, event.controller, event.value);
    }
    ProjectSession& session;
    std::vector<std::unique_ptr<Ear>> ears;
    juce::SpinLock lock;
    std::vector<Event> queue;
    juce::String learnRack, learnMacro;
};

void ProjectSession::syncMacroMidi()
{
    if (!macroMidi) macroMidi = std::make_shared<MacroMidi>(*this);
    macroMidi->sync();
}

void ProjectSession::releaseMacroListeners()
{
    macroTouch.reset();
    macroMidi.reset();
}

void ProjectSession::learnMacroMidi(const juce::String& rackID, const juce::String& macroID)
{
    syncMacroMidi();
    macroMidi->learnRack = rackID;
    macroMidi->learnMacro = macroID;
}

juce::String ProjectSession::learningMacro() const { return macroMidi ? macroMidi->learnMacro : juce::String(); }

juce::Result ProjectSession::clearMacroMidi(const juce::String& rackID, const juce::String& macroID)
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    auto* macro = type != nullptr ? findMacro(*type, macroID) : nullptr;
    if (macro == nullptr) return juce::Result::fail("The macro no longer exists.");
    if (macroMidi && macroMidi->learnMacro == macroID) macroMidi->learnMacro.clear();
    if (static_cast<int>(macro->state.getProperty(ccID, -1)) < 0) return juce::Result::ok();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Clear macro MIDI");
    for (const auto& id : { ccID, channelID, deviceID }) macro->state.removeProperty(id, &history);
    history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}

void ProjectSession::receiveMacroController(const juce::String& device, int channel, int controller, int value)
{
    if (!edit) return;
    bool changed = false;
    if (macroMidi && macroMidi->learnMacro.isNotEmpty())
    {
        auto type = findRack(*edit, macroMidi->learnRack);
        if (auto* macro = type != nullptr ? findMacro(*type, macroMidi->learnMacro) : nullptr)
        {
            auto& history = edit->getUndoManager();
            history.beginNewTransaction("Learn macro MIDI");
            macro->state.setProperty(ccID, controller, &history);
            macro->state.setProperty(channelID, channel, &history);
            macro->state.setProperty(deviceID, device, &history);
            history.beginNewTransaction();
            modified = true;
        }
        macroMidi->learnMacro.clear();
        if (onMacrosChanged) onMacrosChanged();
        return;
    }
    for (auto type : edit->getRackList().getTypes())
        for (auto* macro : type->getMacroParameters())
        {
            const auto& state = macro->state;
            if (static_cast<int>(state.getProperty(ccID, -1)) != controller || static_cast<int>(state.getProperty(channelID, 0)) != channel) continue;
            if (state[deviceID].toString().isNotEmpty() && state[deviceID].toString() != device) continue;
            // A controller move is a performance gesture, not an edit: no undo step.
            // The tree takes the value first without the undo manager, so setParameter finds it unchanged.
            macro->value.setValue(value / 127.0f, nullptr);
            macro->setParameter(value / 127.0f, juce::sendNotificationSync);
            followMacros(*edit, *macro, nullptr);
            changed = true;
        }
    if (changed) ++macroRevision;
}

juce::String ProjectSession::macroValueText(const juce::String& rackID, const Macro& macro) const
{
    if (macro.id == morphMacro) return juce::String(juce::roundToInt(macro.value * 100.0)) + " %";
    if (macro.mappings.size() == 1)
    {
        const auto& target = macro.mappings.front();
        const auto text = rackParameterText(rackID, target.node, target.parameter, rackParameterNormalised(rackID, target.node, target.parameter));
        if (text.isNotEmpty()) return text;
    }
    return juce::String(juce::roundToInt(macro.value * 100.0)) + " %";
}

void ProjectSession::syncMacrosFromState()
{
    if (!edit) return;
    // D59.4: the morph rejoins its stored value too; the macros were restored with it.
    for (auto type : edit->getRackList().getTypes())
        if (auto* morph = morphOf(*type); morph != nullptr && !juce::approximatelyEqual(morph->morphValue.get(), morph->morph->getCurrentBaseValue()))
        {
            morph->morph->setParameter(morph->morphValue.get(), juce::sendNotificationSync);
            morph->applied = morph->morph->getCurrentValue();
        }
    for (auto type : edit->getRackList().getTypes())
        for (auto* macro : type->getMacroParameters())
            if (!juce::approximatelyEqual(macro->value.get(), macro->getCurrentBaseValue()))
            {
                // The undo already restored the power switches, so no new undo step either.
                macro->setParameter(macro->value.get(), juce::sendNotificationSync);
                followMacros(*edit, *macro, nullptr);
                ++macroRevision;
            }
}

std::vector<std::pair<juce::String, ProjectSession::Macro>> ProjectSession::pinnedMacros(const juce::ValueTree& track) const
{
    std::vector<std::pair<juce::String, Macro>> result;
    for (const auto& rack : racks(track))
    {
        for (auto& macro : macros(rack.id))
            if (macro.pinned) result.push_back({ rack.id, macro });
        // D59.4: a pinned morph sits after the rack's macros, as a knob.
        if (const auto s = snapshots(rack.id); s.pinned)
        {
            Macro morph;
            morph.id = morphMacro;
            morph.name = "Morph";
            morph.value = s.morph;
            morph.pinned = true;
            result.push_back({ rack.id, morph });
        }
    }
    return result;
}

bool ProjectSession::hasPinnedMacros(const juce::ValueTree& identity) const
{
    auto* track = resolveTrack(identity);
    if (track == nullptr) return false;
    for (auto* instance : trackRacks(*track))
    {
        for (auto* macro : instance->type->getMacroParameters())
            if (static_cast<bool>(macro->state.getProperty(pinnedID, false))) return true;
        for (auto* plugin : instance->type->getPlugins())
            if (plugin->getPluginType() == rackNode::morphType && static_cast<bool>(plugin->state.getProperty(pinnedID, false))) return true;
    }
    return false;
}

bool ProjectSession::pinnedMacrosShown(const juce::ValueTree& identity) const
{
    auto* track = resolveTrack(identity);
    return track == nullptr || static_cast<bool>(track->state.getProperty(pinnedShownID, true));
}

juce::Result ProjectSession::setPinnedMacrosShown(const juce::ValueTree& identity, bool shown)
{
    auto* track = resolveTrack(identity);
    if (track == nullptr) return juce::Result::fail("Track no longer exists.");
    if (pinnedMacrosShown(identity) == shown) return juce::Result::ok();
    // A view setting: saved with the document, not an undo step.
    track->state.setProperty(pinnedShownID, shown, nullptr);
    modified = true;
    return juce::Result::ok();
}

//==============================================================================
void ProjectSession::dropMacroModulations()
{
    if (!edit) return;
    for (auto* type : edit->getRackList().getTypes())
        if (auto* macros = type->getMacroParameterList())
        {
            auto list = macros->state.getChildWithName(te::IDs::MODIFIERASSIGNMENTS);
            for (int i = list.getNumChildren(); --i >= 0;)
                if (list.getChild(i).hasType(modulation::assignmentType)) list.removeChild(i, nullptr);
        }
}

// D59.4 modulation: COMPOSERMOD assignments on the targets' modifier states (Source/Modulation.h).
namespace
{
namespace mod = composer::modulation;

// A mod target: a parameter of a node shown in the graph (not a macro, not the hidden morph).
te::AutomatableParameter* modulationTarget(te::RackType& rack, const juce::String& node, const juce::String& parameter)
{
    auto* plugin = findNode(rack, node);
    return plugin != nullptr && !isHidden(*plugin) ? plugin->getAutomatableParameterByID(parameter).get() : nullptr;
}

rackNode::ModulatorNode* modulatorIn(te::RackType& rack, const juce::String& id)
{
    return dynamic_cast<rackNode::ModulatorNode*>(findNode(rack, id));
}

juce::ValueTree modulationOf(te::AutomatableParameter& target, const te::EditItemID& source)
{
    for (auto child : target.parentState.getChildWithName(te::IDs::MODIFIERASSIGNMENTS))
        if (child.hasType(mod::assignmentType) && child[te::IDs::paramID].toString() == target.paramID
            && te::EditItemID::fromProperty(child, te::IDs::source) == source)
            return child;
    return {};
}

// Every modulatable control of a rack with its node's ID.
template <typename Visit>
void forEachModulatable(te::RackType& rack, Visit&& visit)
{
    for (auto* plugin : rack.getPlugins())
        if (!isHidden(*plugin))
            for (auto* parameter : plugin->getAutomatableParameters()) visit(plugin->itemID.toString(), *parameter);
}

// What a modulator currently adds to a parameter, normalised.
double modulationNow(te::RackType& rack, te::AutomatableParameter& target, bool span, bool low)
{
    double total = 0.0;
    for (auto child : target.parentState.getChildWithName(te::IDs::MODIFIERASSIGNMENTS))
    {
        if (!child.hasType(mod::assignmentType) || child[te::IDs::paramID].toString() != target.paramID) continue;
        auto* source = modulatorIn(rack, te::EditItemID::fromProperty(child, te::IDs::source).toString());
        if (source == nullptr || !source->modulationOn()) continue;
        const auto amount = static_cast<float>(child.getProperty(te::IDs::value, 0.0));
        const int curve = child.getProperty(mod::curveProperty, 0);
        const bool invert = child.getProperty(mod::invertProperty, false);
        if (!span) { total += mod::contribution(source->modulationValue(), source->modulationBipolar(), amount, curve, invert); continue; }
        // The swing: the contribution at the source's two extremes.
        const auto a = mod::contribution(source->modulationBipolar() ? -1.0f : 0.0f, source->modulationBipolar(), amount, curve, invert);
        const auto b = mod::contribution(1.0f, source->modulationBipolar(), amount, curve, invert);
        total += low ? std::min(a, b) : std::max(a, b);
    }
    return total;
}

// Nodes reached from a node through mod cables (source -> target node): a new cable may not let its
// target reach its source. Macros and the morph take no mod cables, so they close no loop.
bool reaches(te::RackType& rack, const juce::String& from, const juce::String& goal)
{
    std::multimap<juce::String, juce::String> edges;
    forEachModulatable(rack, [&](const juce::String& owner, te::AutomatableParameter& parameter)
    {
        for (auto child : parameter.parentState.getChildWithName(te::IDs::MODIFIERASSIGNMENTS))
            if (child[te::IDs::paramID].toString() == parameter.paramID && child.hasType(mod::assignmentType))
                edges.insert({ te::EditItemID::fromProperty(child, te::IDs::source).toString(), owner });
    });
    std::set<juce::String> seen;
    std::vector<juce::String> open { from };
    while (!open.empty())
    {
        const auto here = open.back();
        open.pop_back();
        if (here == goal) return true;
        if (!seen.insert(here).second) continue;
        const auto [first, last] = edges.equal_range(here);
        for (auto it = first; it != last; ++it) open.push_back(it->second);
    }
    return false;
}
}

std::vector<ProjectSession::Modulation> ProjectSession::modulations(const juce::String& rackID) const
{
    std::vector<Modulation> result;
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    if (type == nullptr) return result;
    forEachModulatable(*type, [&](const juce::String& owner, te::AutomatableParameter& parameter)
    {
        for (auto child : parameter.parentState.getChildWithName(te::IDs::MODIFIERASSIGNMENTS))
        {
            if (!child.hasType(mod::assignmentType) || child[te::IDs::paramID].toString() != parameter.paramID) continue;
            auto* source = modulatorIn(*type, te::EditItemID::fromProperty(child, te::IDs::source).toString());
            if (source == nullptr) continue;
            Modulation m;
            m.source = source->itemID.toString();
            m.sourceName = source->getName();
            m.node = owner;
            m.parameter = parameter.paramID;
            m.label = findNode(*type, owner)->getName() + juce::String::fromUTF8(" › ") + parameter.getParameterName();
            m.amount = child.getProperty(te::IDs::value, 0.5);
            m.curve = static_cast<MacroCurve>(juce::jlimit(0, 4, static_cast<int>(child.getProperty(mod::curveProperty, 0))));
            m.invert = child.getProperty(mod::invertProperty, false);
            result.push_back(m);
        }
    });
    return result;
}

bool ProjectSession::canModulate(const juce::String& rackID, const juce::String& source, const juce::String& node, const juce::String& parameter) const
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    if (type == nullptr || modulatorIn(*type, source) == nullptr) return false;
    if (node == source || parameter == nodePower || modulationTarget(*type, node, parameter) == nullptr) return false;
    return !reaches(*type, node, source);
}

juce::Result ProjectSession::modulate(const juce::String& rackID, const juce::String& source, const juce::String& node, const juce::String& parameter)
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    if (type == nullptr) return juce::Result::fail("The rack no longer exists.");
    auto* modulator = modulatorIn(*type, source);
    auto* target = modulationTarget(*type, node, parameter);
    if (modulator == nullptr || target == nullptr) return juce::Result::fail("That control cannot be modulated.");
    if (modulationOf(*target, modulator->itemID).isValid()) return juce::Result::ok();
    if (!canModulate(rackID, source, node, parameter)) return juce::Result::fail("That cable would close a modulation loop.");
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Modulate " + target->getParameterName());
    auto list = target->parentState.getOrCreateChildWithName(te::IDs::MODIFIERASSIGNMENTS, &history);
    list.appendChild(te::createValueTree(mod::assignmentType, te::IDs::source, modulator->itemID, te::IDs::paramID, target->paramID,
                                         te::IDs::value, 0.5f), &history);
    history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}

juce::Result ProjectSession::setModulation(const juce::String& rackID, const Modulation& change)
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    auto* modulator = type != nullptr ? modulatorIn(*type, change.source) : nullptr;
    auto* target = type != nullptr ? modulationTarget(*type, change.node, change.parameter) : nullptr;
    auto state = modulator != nullptr && target != nullptr ? modulationOf(*target, modulator->itemID) : juce::ValueTree();
    if (!state.isValid()) return juce::Result::fail("The modulation no longer exists.");
    if (!std::isfinite(change.amount)) return juce::Result::fail("Enter a number.");
    const auto amount = juce::jlimit(-1.0f, 1.0f, static_cast<float>(change.amount));
    const int curve = static_cast<int>(change.curve);
    if (juce::approximatelyEqual(static_cast<float>(state.getProperty(te::IDs::value, 0.0)), amount)
        && static_cast<int>(state.getProperty(mod::curveProperty, 0)) == curve && static_cast<bool>(state.getProperty(mod::invertProperty, false)) == change.invert)
        return juce::Result::ok();
    auto& history = edit->getUndoManager();
    if (!channelGesture) history.beginNewTransaction("Modulation amount");
    state.setProperty(te::IDs::value, amount, &history);
    state.setProperty(mod::curveProperty, curve, &history);
    state.setProperty(mod::invertProperty, change.invert, &history);
    if (!channelGesture) history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}

juce::Result ProjectSession::unmodulate(const juce::String& rackID, const juce::String& source, const juce::String& node, const juce::String& parameter)
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    auto* modulator = type != nullptr ? modulatorIn(*type, source) : nullptr;
    auto* target = type != nullptr ? modulationTarget(*type, node, parameter) : nullptr;
    auto state = modulator != nullptr && target != nullptr ? modulationOf(*target, modulator->itemID) : juce::ValueTree();
    if (!state.isValid()) return juce::Result::fail("The modulation no longer exists.");
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Remove modulation");
    state.getParent().removeChild(state, &history);
    history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}

std::optional<ProjectSession::ModulationView> ProjectSession::modulationView(const juce::String& rackID, const juce::String& node, const juce::String& parameter) const
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    auto* target = type != nullptr ? modulationTarget(*type, node, parameter) : nullptr;
    if (target == nullptr) return std::nullopt;
    bool any = false;
    for (auto child : target->parentState.getChildWithName(te::IDs::MODIFIERASSIGNMENTS))
        any = any || (child.hasType(mod::assignmentType) && child[te::IDs::paramID].toString() == target->paramID);
    if (!any) return std::nullopt;
    ModulationView view;
    view.live = target->getCurrentNormalisedValue();
    // Tracktion keeps the base apart from what modifiers add. A macro-mapped control's base sits at its
    // minimum (D59.2), so there the base is the live value less what the modulators add now.
    // shortcut: that subtraction jitters while the LFO moves and drifts while the sum is clamped; record
    // each source's last contribution if mapped and modulated controls become common.
    bool mapped = false;
    for (auto child : target->parentState.getChildWithName(te::IDs::MODIFIERASSIGNMENTS))
        mapped = mapped || (child.hasType(te::IDs::MACRO) && child[te::IDs::paramID].toString() == target->paramID);
    view.base = mapped ? juce::jlimit(0.0, 1.0, view.live - modulationNow(*type, *target, false, false))
                       : static_cast<double>(target->getValueRange().getLength() > 0.0f
                             ? (target->getCurrentBaseValue() - target->getValueRange().getStart()) / target->getValueRange().getLength() : 0.0f);
    view.low = juce::jlimit(0.0, 1.0, view.base + modulationNow(*type, *target, true, true));
    view.high = juce::jlimit(0.0, 1.0, view.base + modulationNow(*type, *target, true, false));
    return view;
}

//==============================================================================
// D59.4 snapshots and morph.
namespace
{
// What one macro does between the two snapshots.
struct MorphSpan
{
    te::MacroParameter* macro;
    float start, end;
    bool stepped; // toggle, momentary: they switch half way
    float at(float morph) const { return stepped ? (morph < 0.5f ? start : end) : start + (end - start) * morph; }
};

std::vector<MorphSpan> morphSpans(te::RackType& rack, const rackNode::MorphNode& morph)
{
    std::vector<MorphSpan> spans;
    const auto a = morph.snapshot(false), b = morph.snapshot(true);
    for (auto* macro : rack.getMacroParameters())
    {
        const auto from = a.find(macro->paramID), to = b.find(macro->paramID);
        if (from == a.end() && to == b.end()) continue;
        spans.push_back({ macro, from != a.end() ? from->second : macro->getCurrentBaseValue(), to != b.end() ? to->second : macro->getCurrentBaseValue(),
                          static_cast<int>(macro->state.getProperty(kindID, 0)) != 0 });
    }
    return spans;
}

// The macros between A and B at `at`; `undo` null for a performance move (automation, mod cable).
void applyMorph(te::Edit& edit, te::RackType& rack, rackNode::MorphNode& morph, float at, juce::UndoManager* undo)
{
    morph.applied = at;
    for (const auto& span : morphSpans(rack, morph))
    {
        const auto value = span.at(at);
        if (juce::approximatelyEqual(span.macro->getCurrentBaseValue(), value)) continue;
        span.macro->setParameter(value, juce::sendNotificationSync);
        followMacros(edit, *span.macro, undo);
    }
}

// The macro's automation as the morph's curve describes it. A knob is linear in the morph, so the segments keep
// their shape; a stepped macro switches where the curve crosses half way (every segment is monotonic).
std::vector<te::AutomationCurve::AutomationPoint> morphedCurve(const te::AutomationCurve& morph, const MorphSpan& span)
{
    std::vector<te::AutomationCurve::AutomationPoint> points;
    const int count = morph.getNumPoints();
    if (!span.stepped)
    {
        for (int i = 0; i < count; ++i)
            points.emplace_back(morph.getPointPosition(i), span.at(morph.getPointValue(i)), morph.getPointCurve(i));
        return points;
    }
    points.emplace_back(morph.getPointPosition(0), span.at(morph.getPointValue(0)), 0.0f);
    for (int i = 1; i < count; ++i)
    {
        const auto before = morph.getPointValue(i - 1), after = morph.getPointValue(i);
        if ((before < 0.5f) == (after < 0.5f)) continue;
        double from = morph.getPointTime(i - 1).inSeconds(), to = morph.getPointTime(i).inSeconds();
        while (to - from > 1.0e-6)
        {
            const auto middle = (from + to) * 0.5;
            const bool crossed = (morph.getValueAt(te::TimePosition::fromSeconds(middle), before) < 0.5f) != (before < 0.5f);
            (crossed ? to : from) = middle;
        }
        points.emplace_back(te::TimePosition::fromSeconds(to), span.at(before), 0.0f);
        points.emplace_back(te::TimePosition::fromSeconds(to), span.at(after), 0.0f);
    }
    return points;
}
}

MorphRender::MorphRender(ProjectSession& session, te::Edit& owner, te::TimeRange rendered) : edit(owner)
{
    JUCE_ASSERT_MESSAGE_THREAD
    session.followMorphs(); // the macros stand where the playhead is before their values are noted
    if (!edit.getAutomationRecordManager().isReadingAutomation()) return;
    for (auto type : edit.getRackList().getTypes())
    {
        auto* morph = morphOf(*type);
        if (morph == nullptr) continue;
        const auto& curve = morph->morph->getCurve();
        if (curve.getNumPoints() == 0 || curve.bypass.get()) continue;
        // The curve's extremes within the range lie at its ends or on a point.
        const auto valueAt = [&](te::TimePosition time) { return curve.getValueAt(time, 0.0f); };
        const auto first = valueAt(rendered.getStart());
        auto low = std::min(first, valueAt(rendered.getEnd())), high = std::max(first, valueAt(rendered.getEnd()));
        for (int i = 0; i < curve.getNumPoints(); ++i)
            if (rendered.contains(curve.getPointTime(i)))
            {
                low = std::min(low, curve.getPointValue(i));
                high = std::max(high, curve.getPointValue(i));
            }
        for (const auto& span : morphSpans(*type, *morph))
        {
            auto& own = span.macro->getCurve();
            if (own.getNumPoints() > 0 && !own.bypass.get()) continue; // the macro's own automation wins, as in playback
            for (auto* plugin : powerTargets(*type, *span.macro))
            {
                if (const bool on = powerOn(*plugin, span.at(first)); plugin->isEnabled() != on) power.set(plugin->state, te::IDs::enabled, on);
                if (powerOn(*plugin, span.at(low)) != powerOn(*plugin, span.at(high))) switching.addIfNotAlreadyThere(type->rackName.get());
            }
            if (own.getNumPoints() > 0) continue; // bypassed by the user: left alone
            written.push_back({ span.macro, span.macro, span.macro->getCurrentBaseValue(), own.state.getParent().isValid() });
            const auto points = morphedCurve(curve, span);
            for (size_t i = 0; i + 1 < points.size(); ++i) own.state.appendChild(points[i].toValueTree(), nullptr);
            own.addPoint(points.back().time, points.back().value, points.back().curve, nullptr); // also attaches the curve to its rack
            span.macro->updateStream();
        }
    }
}

MorphRender::~MorphRender()
{
    const auto now = edit.getTransport().getPosition();
    for (auto& item : written)
    {
        auto& curve = item.macro->getCurve();
        curve.clear(nullptr);
        if (!item.attached) curve.parentState.removeChild(curve.state, nullptr);
        item.macro->updateStream();
        item.macro->value.setValue(item.base, nullptr); // no undo step: the render only borrowed the macro
        item.macro->setParameter(item.base, juce::sendNotificationSync);
        for (auto parameter : te::getAllParametersBeingModifiedBy(edit, *item.macro)) parameter->updateFromAutomationSources(now);
    }
}

ProjectSession::Snapshots ProjectSession::snapshots(const juce::String& rackID) const
{
    Snapshots result;
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    auto* morph = type != nullptr ? morphOf(*type) : nullptr;
    if (morph == nullptr) return result;
    result.node = morph->itemID.toString();
    result.storedA = morph->stored(false);
    result.storedB = morph->stored(true);
    result.pinned = morph->state.getProperty(pinnedID, false);
    result.morph = morph->morph->getCurrentBaseValue();
    return result;
}

juce::Result ProjectSession::storeSnapshot(const juce::String& rackID, bool b)
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    if (type == nullptr) return juce::Result::fail("The rack no longer exists.");
    auto& history = edit->getUndoManager();
    history.beginNewTransaction(b ? "Store snapshot B" : "Store snapshot A");
    auto* morph = morphOf(*type);
    if (morph == nullptr)
    {
        stop();
        auto plugin = edit->getPluginCache().createNewPlugin(te::createValueTree(te::IDs::PLUGIN, te::IDs::type, rackNode::morphType));
        if (plugin == nullptr || !type->addPlugin(plugin, { 0.5f, 0.0f }, false))
            return juce::Result::fail("The snapshots could not be created.");
        morph = dynamic_cast<rackNode::MorphNode*>(plugin.get());
    }
    juce::StringArray values;
    for (auto* macro : type->getMacroParameters()) values.add(macro->paramID + "=" + juce::String(macro->getCurrentBaseValue(), 5));
    morph->state.setProperty(rackNode::MorphNode::snapshotID(b), values.joinIntoString(";"), &history);
    // Stored where the morph stands at that end, so the next move starts from what was just kept.
    if (morph->morph->getCurrentBaseValue() == (b ? 1.0f : 0.0f)) morph->applied = b ? 1.0f : 0.0f;
    history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}

juce::Result ProjectSession::setMorph(const juce::String& rackID, double value)
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    auto* morph = type != nullptr ? morphOf(*type) : nullptr;
    if (morph == nullptr) return juce::Result::fail("Store snapshot A or B first.");
    if (!std::isfinite(value)) return juce::Result::fail("Enter a number.");
    const auto at = juce::jlimit(0.0f, 1.0f, static_cast<float>(value));
    if (juce::approximatelyEqual(morph->morph->getCurrentBaseValue(), at) && juce::approximatelyEqual(morph->applied, at)) return juce::Result::ok();
    auto& history = edit->getUndoManager();
    if (!channelGesture) history.beginNewTransaction("Morph");
    morph->morph->setParameter(at, juce::sendNotificationSync);
    applyMorph(*edit, *type, *morph, at, &history);
    if (!channelGesture) history.beginNewTransaction();
    ++macroRevision;
    modified = true;
    return juce::Result::ok();
}

juce::Result ProjectSession::setMorphPinned(const juce::String& rackID, bool pinned)
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    auto* morph = type != nullptr ? morphOf(*type) : nullptr;
    if (morph == nullptr) return juce::Result::fail("Store snapshot A or B first.");
    if (static_cast<bool>(morph->state.getProperty(pinnedID, false)) == pinned) return juce::Result::ok();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction(pinned ? "Pin morph" : "Unpin morph");
    morph->state.setProperty(pinnedID, pinned, &history);
    history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}

void ProjectSession::followMorphs()
{
    if (!edit) return;
    const auto now = edit->getTransport().getPosition();
    bool moved = false;
    for (auto type : edit->getRackList().getTypes())
        if (auto* morph = morphOf(*type))
        {
            // The morph's own node never plays, so its automation and mod cables are read here.
            if (morph->morph->isAutomationActive()) morph->morph->updateFromAutomationSources(now);
            const auto at = morph->morph->getCurrentValue();
            if (morph->applied < 0.0f) { morph->applied = at; continue; } // just loaded: the macros are as saved
            if (std::abs(at - morph->applied) < 1.0e-4f) continue;
            applyMorph(*edit, *type, *morph, at, nullptr);
            moved = true;
        }
    if (moved) ++macroRevision;
}

//==============================================================================
// D59.5 rack presets and templates.
namespace
{
const juce::Identifier presetKindID { "kind" }, presetVersionID { "version" };

// Template nodes take IDs from 1 up; every load remaps them, as it does a saved preset's.
struct TemplateRack
{
    TemplateRack(const juce::String& name, bool instrument) : instrument(instrument)
    {
        rack = newRackTree(name, ProjectSession::newRackMacros, [this] { return nextID(); });
    }
    te::EditItemID nextID() { return te::EditItemID::fromRawID(next++); }
    te::EditItemID node(const juce::String& type, juce::Point<float> at, const juce::String& caption = {})
    {
        const auto id = nextID();
        auto plugin = te::createValueTree(te::IDs::PLUGIN, te::IDs::type, type);
        id.writeID(plugin, nullptr);
        if (caption.isNotEmpty()) plugin.setProperty(rackNode::captionID, caption, nullptr);
        auto instance = te::createValueTree(te::IDs::PLUGININSTANCE, te::IDs::x, at.x, te::IDs::y, at.y);
        instance.appendChild(plugin, nullptr);
        rack.appendChild(instance, nullptr);
        return id;
    }
    // Channel pins: 0 MIDI, then audio from 1. An invalid ID is the rack's In or Out.
    void cable(te::EditItemID source, int sourcePin, te::EditItemID dest, int destPin)
    {
        rack.appendChild(te::createValueTree(te::IDs::CONNECTION, te::IDs::src, source, te::IDs::dst, dest,
                                             te::IDs::srcPin, sourcePin, te::IDs::dstPin, destPin), nullptr);
    }
    void stereo(te::EditItemID source, int sourceFirst, te::EditItemID dest, int destFirst)
    {
        cable(source, sourceFirst, dest, destFirst);
        cable(source, sourceFirst + 1, dest, destFirst + 1);
    }
    juce::ValueTree preset() const
    {
        juce::ValueTree result(ProjectSession::rackPresetType);
        result.setProperty(presetVersionID, 1, nullptr);
        result.setProperty(presetKindID, instrument ? "instrument" : "effect", nullptr);
        result.appendChild(rack, nullptr);
        return result;
    }
    juce::ValueTree rack;
    bool instrument;
    uint64_t next = 1;
};

// A plugin's cables, so a node taking its place can be cabled the same way.
struct HeldCable { bool outgoing; te::EditItemID other; int ownPin, otherPin; };
std::vector<HeldCable> cablesAt(te::RackType& rack, te::EditItemID node)
{
    std::vector<HeldCable> held;
    for (const auto* connection : rack.getConnections())
    {
        if (connection->sourceID.get() == node) held.push_back({ true, connection->destID.get(), connection->sourcePin.get(), connection->destPin.get() });
        else if (connection->destID.get() == node) held.push_back({ false, connection->sourceID.get(), connection->destPin.get(), connection->sourcePin.get() });
    }
    return held;
}

// The track whose Plugin slot holds this rack, if one does.
te::AudioTrack* findOwner(te::Edit& edit, te::RackType& rack)
{
    for (auto* track : te::getAudioTracks(edit))
        if (auto* instance = instrumentRackOf(*track); instance != nullptr && te::EditItemID::fromProperty(instance->state, te::IDs::rackType) == rack.itemID) return track;
    return nullptr;
}

// Re-cables `held` onto `node`, skipping pins it does not have.
void recable(te::RackType& rack, te::EditItemID node, const std::vector<HeldCable>& held)
{
    for (const auto& cable : held)
    {
        if (cable.outgoing && rack.isConnectionLegal(node, cable.ownPin, cable.other, cable.otherPin))
            rack.addConnection(node, cable.ownPin, cable.other, cable.otherPin);
        else if (!cable.outgoing && rack.isConnectionLegal(cable.other, cable.otherPin, node, cable.ownPin))
            rack.addConnection(cable.other, cable.otherPin, node, cable.ownPin);
    }
}
}

// D59.5: Composer's own references inside a rack follow Tracktion's ID map: a split outlet's parent, a
// node power's macro and the snapshots' macro values. D94 runs it over whole track presets too.
void remapRackReferences(juce::ValueTree tree, const te::EditItemID::IDMap& map)
{
    const auto mapped = [&map](const juce::String& id)
    {
        const auto found = map.find(te::EditItemID::fromString(id));
        return found != map.end() ? found->second.toString() : id;
    };
    if (tree.hasProperty(rackNode::outletOfID)) tree.setProperty(rackNode::outletOfID, mapped(tree[rackNode::outletOfID].toString()), nullptr);
    // D150: an output channel's instrument track and node.
    for (const auto& link : { outputChannel::instrumentID, outputChannel::nodeID })
        if (tree.hasProperty(link)) tree.setProperty(link, mapped(tree[link].toString()), nullptr);
    // D151: a link to an instrument that did not come along leads nowhere, never to a track that has the same number here.
    for (const auto& link : { rackNode::linkTrackID, rackNode::linkInstrumentID })
        if (tree.hasProperty(link))
        {
            const auto found = map.find(te::EditItemID::fromString(tree[link].toString()));
            tree.setProperty(link, found != map.end() ? found->second.toString() : juce::String(), nullptr);
        }
    if (tree.hasProperty(powerMacroID)) tree.setProperty(powerMacroID, mapped(tree[powerMacroID].toString()), nullptr);
    for (const bool b : { false, true })
    {
        const auto key = rackNode::MorphNode::snapshotID(b);
        if (!tree.hasProperty(key)) continue;
        juce::StringArray values;
        for (const auto& token : juce::StringArray::fromTokens(tree[key].toString(), ";", {}))
            values.add(mapped(token.upToFirstOccurrenceOf("=", false, false)) + token.fromFirstOccurrenceOf("=", true, false));
        tree.setProperty(key, values.joinIntoString(";"), nullptr);
    }
    for (auto child : tree) remapRackReferences(child, map);
}

// D59.5: a preset's rack with every ID new. Tracktion remaps IDs and the references it knows (cables,
// assignments, mod sources); Composer's own references follow the same map.
juce::ValueTree remappedRackTree(te::Edit& edit, const juce::ValueTree& presetRack)
{
    auto rack = presetRack.createCopy();
    te::EditItemID::IDMap map;
    te::EditItemID::remapIDs(rack, nullptr, edit, &map);
    remapRackReferences(rack, map);
    directions::OwnerTokens renewed;
    directions::renewOwnerTokens(rack, renewed);
    return rack;
}

juce::ValueTree ProjectSession::rackPreset(const juce::String& rackID) const
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    if (type == nullptr) return {};
    type->flushStateToValueTree();
    juce::ValueTree preset(rackPresetType);
    preset.setProperty(presetVersionID, 1, nullptr);
    preset.setProperty(presetKindID, isInstrumentRack(*edit, *type) ? "instrument" : "effect", nullptr);
    auto copy = type->state.createCopy();
    // D150: a rack preset holds the rack alone, so the Rack Out inputs of its output channels stay behind.
    for (int i = copy.getNumChildren(), outputs = type->getOutputNames().size(); --i >= 0;)
    {
        const auto child = copy.getChild(i);
        if (child.hasType(te::IDs::OUTPUT)) { if (outputs-- > 3) copy.removeChild(i, nullptr); }
        else if (child.hasType(te::IDs::CONNECTION) && !te::EditItemID::fromProperty(child, te::IDs::dst).isValid() && static_cast<int>(child[te::IDs::dstPin]) > 2)
            copy.removeChild(i, nullptr);
    }
    preset.appendChild(copy, nullptr);
    return preset;
}

bool ProjectSession::presetIsInstrument(const juce::ValueTree& preset) { return preset[presetKindID].toString() == "instrument"; }

juce::StringArray ProjectSession::rackTemplates()
{
    return { juce::String::fromUTF8("Multiband compressor · 3 bands"), "M/S EQ", "Parallel compression", "Strings layer" };
}

juce::ValueTree ProjectSession::rackTemplate(const juce::String& name)
{
    const auto names = rackTemplates();
    const te::EditItemID io; // the rack's In or Out
    if (name == names[0])
    {
        TemplateRack rack("Multiband Comp 3", false);
        const auto split = rack.node(rackNode::crossoverType, { 0.25f, 0.5f });
        rack.stereo(io, 1, split, 1);
        int band = 0;
        for (const auto* caption : { "Low", "Mid", "High" })
        {
            const auto empty = rack.node(rackNode::emptyType, { 0.6f, 0.2f + 0.3f * static_cast<float>(band) }, caption);
            rack.stereo(split, 1 + band * 2, empty, 1);
            rack.stereo(empty, 1, io, 1);
            ++band;
        }
        return rack.preset();
    }
    if (name == names[1])
    {
        TemplateRack rack("M/S EQ", false);
        const auto encode = rack.node(rackNode::msEncodeType, { 0.2f, 0.5f });
        const auto mid = rack.node(rackNode::emptyType, { 0.5f, 0.3f }, "Mid");
        const auto side = rack.node(rackNode::emptyType, { 0.5f, 0.7f }, "Side");
        const auto decode = rack.node(rackNode::msDecodeType, { 0.8f, 0.5f });
        rack.stereo(io, 1, encode, 1);
        rack.stereo(encode, 1, mid, 1);
        rack.stereo(encode, 3, side, 1);
        rack.stereo(mid, 1, decode, 1);
        rack.stereo(side, 1, decode, 3);
        rack.stereo(decode, 1, io, 1);
        return rack.preset();
    }
    if (name == names[2])
    {
        TemplateRack rack("Parallel Comp", false);
        const auto wet = rack.node(rackNode::emptyType, { 0.4f, 0.65f }, "Compressor");
        const auto mix = rack.node(rackNode::mixType, { 0.75f, 0.4f });
        rack.stereo(io, 1, mix, 1);
        rack.stereo(io, 1, wet, 1);
        rack.stereo(wet, 1, mix, 3);
        rack.stereo(mix, 1, io, 1);
        return rack.preset();
    }
    if (name == names[3])
    {
        TemplateRack rack("Strings Layer", true);
        int layer = 0;
        for (const auto* caption : { "Violins", "Violas", "Cellos" })
        {
            const auto empty = rack.node(rackNode::emptyType, { 0.5f, 0.2f + 0.3f * static_cast<float>(layer++) }, caption);
            rack.cable(io, 0, empty, 0);
            rack.stereo(empty, 1, io, 1);
        }
        return rack.preset();
    }
    return {};
}

bool ProjectSession::rackIsEmpty(const juce::String& rackID) const
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    if (type == nullptr) return false;
    for (auto* plugin : type->getPlugins())
        if (!isHidden(*plugin)) return false;
    return true;
}

juce::Result ProjectSession::replaceRackNode(const juce::String& rackID, const juce::String& id, const juce::PluginDescription& description)
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    if (type == nullptr) return juce::Result::fail("The rack no longer exists.");
    te::Plugin::Ptr old = findNode(*type, id);
    auto* external = dynamic_cast<te::ExternalPlugin*>(old.get());
    if (old == nullptr || !(old->getPluginType() == rackNode::emptyType || (external != nullptr && external->isMissing())))
        return juce::Result::fail("Only an Empty node or a missing plugin can be replaced.");
    if (description.pluginFormatName != "VST3" && description.pluginFormatName != "AudioUnit")
        return juce::Result::fail("Choose a VST3 or Audio Unit plugin.");
    if (description.isInstrument && !isInstrumentRack(*edit, *type))
        return juce::Result::fail("Instruments go in an instrument rack, in the Plugin slot.");
    stop();
    engine->getPluginManager().knownPluginList.addType(description);
    auto plugin = edit->getPluginCache().createNewPlugin(te::ExternalPlugin::xmlTypeName, description);
    if (plugin == nullptr) return juce::Result::fail("Plugin creation failed; the rack is unchanged.");
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Replace rack node");
    plugin->initialiseFully();
    const auto at = type->getPluginPosition(old);
    const auto held = cablesAt(*type, old->itemID);
    old->windowState->closeWindowExplicitly();
    deleteNode(*type, *old);
    if (!type->addPlugin(plugin, at, false)) { history.undoCurrentTransactionOnly(); return juce::Result::fail("The plugin cannot live in a rack."); }
    recable(*type, plugin->itemID, held);
    // D150: the instrument that takes a missing one's place takes its output channels too.
    if (auto* owner = findOwner(*edit, *type); owner != nullptr && plugin->isSynth()) { adoptOutputs(*owner, *type, *plugin); adoptLinks(*owner, plugin.get()); }
    reconcileOutputs();
    history.beginNewTransaction();
    modified = true;
    showOnLoad(*plugin);
    return juce::Result::ok();
}

juce::Result ProjectSession::placeOnEmptyNode(const juce::String& rackID, const juce::String& emptyID, const juce::String& pluginID)
{
    auto type = edit ? findRack(*edit, rackID) : nullptr;
    if (type == nullptr) return juce::Result::fail("The rack no longer exists.");
    te::Plugin::Ptr empty = findNode(*type, emptyID);
    te::Plugin::Ptr plugin = findNode(*type, pluginID);
    if (empty == nullptr || empty->getPluginType() != rackNode::emptyType) return juce::Result::fail("Drop the plugin on an Empty node.");
    if (plugin == nullptr || dynamic_cast<te::ExternalPlugin*>(plugin.get()) == nullptr) return juce::Result::fail("Only a plugin node takes an Empty node's place.");
    stop();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Place plugin on Empty node");
    const auto at = type->getPluginPosition(empty);
    const auto held = cablesAt(*type, empty->itemID);
    // The plugin leaves its old cables behind: it now stands where the Empty stood.
    for (const auto& cable : cablesAt(*type, plugin->itemID))
    {
        if (cable.outgoing) type->removeConnection(plugin->itemID, cable.ownPin, cable.other, cable.otherPin);
        else type->removeConnection(cable.other, cable.otherPin, plugin->itemID, cable.ownPin);
    }
    deleteNode(*type, *empty);
    type->setPluginPosition(type->getPlugins().indexOf(plugin.get()), at);
    recable(*type, plugin->itemID, held);
    history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}

juce::File ProjectSession::rackLibraryRoot() const
{
    return rackLibrary != juce::File() ? rackLibrary
                                       : juce::File::getSpecialLocation(juce::File::userMusicDirectory).getChildFile("Composer DAW").getChildFile("Racks");
}

void ProjectSession::setRackLibraryRoot(const juce::File& root) { rackLibrary = root; }

juce::File ProjectSession::trackLibraryRoot() const
{
    return trackLibrary != juce::File() ? trackLibrary
                                        : juce::File::getSpecialLocation(juce::File::userMusicDirectory).getChildFile("Composer DAW").getChildFile("Tracks");
}

void ProjectSession::setTrackLibraryRoot(const juce::File& root) { trackLibrary = root; }

ProjectSession::BrowserView ProjectSession::browserView() const
{
    auto& properties = engine->getPropertyStorage().getPropertiesFile();
    BrowserView view;
    view.width = juce::jlimit(200, 400, properties.getIntValue("browserWidth", view.width));
    view.segment = juce::jlimit(0, 3, properties.getIntValue("browserSegment", view.segment));
    return view;
}

void ProjectSession::setBrowserView(BrowserView view)
{
    auto& properties = engine->getPropertyStorage().getPropertiesFile();
    properties.setValue("browserWidth", juce::jlimit(200, 400, view.width));
    properties.setValue("browserSegment", juce::jlimit(0, 3, view.segment));
}

juce::StringArray ProjectSession::favouritePlugins() const
{
    return juce::StringArray::fromLines(engine->getPropertyStorage().getPropertiesFile().getValue("browserFavourites"));
}

juce::StringArray ProjectSession::recentPlugins() const
{
    return juce::StringArray::fromLines(engine->getPropertyStorage().getPropertiesFile().getValue("pluginRecent"));
}

void ProjectSession::noteRecentPlugin(const juce::PluginDescription& plugin)
{
    auto list = recentPlugins();
    const auto id = plugin.createIdentifierString();
    list.removeString(id);
    list.insert(0, id);
    list.removeEmptyStrings();
    while (list.size() > 8) list.remove(list.size() - 1);
    engine->getPropertyStorage().getPropertiesFile().setValue("pluginRecent", list.joinIntoString("\n"));
}

juce::String ProjectSession::preferredPluginFormat() const
{
   #if JUCE_MAC
    const juce::String fallback = "AudioUnit";
   #else
    const juce::String fallback = "VST3";
   #endif
    const auto value = engine->getPropertyStorage().getPropertiesFile().getValue("pluginPreferredFormat", fallback);
    return value == "VST3" || value == "AudioUnit" ? value : fallback;
}

void ProjectSession::setPreferredPluginFormat(const juce::String& format)
{
    engine->getPropertyStorage().getPropertiesFile().setValue("pluginPreferredFormat", format == "VST3" ? "VST3" : "AudioUnit");
}

void ProjectSession::setFavouritePlugin(const juce::PluginDescription& plugin, bool favourite)
{
    auto list = favouritePlugins();
    const auto id = plugin.createIdentifierString();
    list.removeString(id);
    if (favourite) list.add(id);
    list.removeEmptyStrings();
    engine->getPropertyStorage().getPropertiesFile().setValue("browserFavourites", list.joinIntoString("\n"));
}
}
