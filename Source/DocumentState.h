#pragma once
#include <juce_core/juce_core.h>
#include <algorithm>
#include <map>
#include <vector>

// D142: the project document holds no leftover and no repeated plugin state. `compact` runs on the XML about to be
// written, `expand` on the XML just read, so the open project always has every value in place.
namespace composer::documentState
{
inline constexpr int currentSchema = 3;
inline constexpr int sharedSchema = 4; // only on disk: older versions must refuse a document they would open without its edits
inline constexpr size_t sharedBytes = 64 * 1024;
inline constexpr const char* sharedTag = "SHARED";
inline constexpr const char* valueTag = "VALUE";
inline constexpr const char* usesAttribute = "composerShared"; // "attribute=index", separated by spaces

template <typename Visit>
void visitElements(juce::XmlElement& element, const Visit& visit)
{
    visit(element);
    for (auto* child : element.getChildIterator()) visitElements(*child, visit);
}

// The project keeps one document per ARA plugin, with the edits of its live and sleeping parts. Once no part names the plugin
// nothing can return to it: it goes. A part that is in ARA without saying clearly in which plugin keeps them all.
inline void dropUnusedAraDocuments(juce::XmlElement& document)
{
    auto* holder = document.getChildByName("ARADOCUMENT");
    if (holder == nullptr) return;
    juce::StringArray named; // "format-name-", as the documents' ids begin
    bool clear = true;
    visitElements(document, [&](const juce::XmlElement& element)
    {
        constexpr int ara = 5; // tracktion::TimeStretcher::ara
        if (!element.hasAttribute("araPluginDescription"))
        {
            if (element.hasTagName("AUDIOCLIP") && element.getIntAttribute("elastiqueMode") == ara) clear = false;
            return;
        }
        const auto plugin = juce::parseXML(element.getStringAttribute("araPluginDescription"));
        const auto format = plugin ? plugin->getStringAttribute("format") : juce::String();
        const auto name = plugin ? plugin->getStringAttribute("name") : juce::String();
        if (format.isEmpty() || name.isEmpty()) clear = false;
        else named.addIfNotAlreadyThere(format + "-" + name + "-");
    });
    if (!clear) return;
    for (auto* stored = holder->getChildByName("ARAPLUGIN"); stored != nullptr;)
    {
        auto* next = stored->getNextElementWithTagName("ARAPLUGIN");
        const auto id = stored->getStringAttribute("id");
        if (std::none_of(named.begin(), named.end(), [&](const juce::String& start) { return id.startsWith(start); }))
            holder->removeChildElement(stored, true);
        stored = next;
    }
}

inline void compact(juce::XmlElement& document)
{
    dropUnusedAraDocuments(document);
    struct Value { juce::String text; std::vector<std::pair<juce::XmlElement*, juce::String>> owners; };
    std::vector<Value> values;
    std::multimap<size_t, size_t> bySize; // only values of the same size are compared
    visitElements(document, [&](juce::XmlElement& element)
    {
        // A part outside ARA keeps the plugin's edits for undo alone; one that can return to them names its plugin.
        if (element.hasTagName("AUDIOCLIP") && !element.hasAttribute("araPluginDescription"))
            for (const auto* name : { "araArchive", "araArchiveSourceID", "araArchiveModID", "araDocumentArchiveID" })
                element.removeAttribute(name);
        for (int i = 0; i < element.getNumAttributes(); ++i)
        {
            const auto& text = element.getAttributeValue(i);
            const auto size = text.getNumBytesAsUTF8();
            if (size < sharedBytes) continue;
            const auto [first, last] = bySize.equal_range(size);
            auto found = first;
            while (found != last && values[found->second].text != text) ++found;
            if (found == last)
            {
                found = bySize.emplace(size, values.size());
                values.push_back({ text, {} });
            }
            values[found->second].owners.emplace_back(&element, element.getAttributeName(i));
        }
    });
    juce::XmlElement* shared = nullptr;
    for (const auto& value : values)
    {
        if (value.owners.size() < 2) continue;
        if (shared == nullptr) shared = document.createNewChildElement(sharedTag);
        const auto index = juce::String(shared->getNumChildElements());
        shared->createNewChildElement(valueTag)->setAttribute("data", value.text);
        for (const auto& [element, name] : value.owners)
        {
            element->removeAttribute(name);
            element->setAttribute(usesAttribute, (element->getStringAttribute(usesAttribute) + " " + name + "=" + index).trimStart());
        }
    }
    if (shared != nullptr) document.setAttribute("composerSchemaVersion", sharedSchema);
}

inline juce::Result expand(juce::XmlElement& document)
{
    if (document.getIntAttribute("composerSchemaVersion") != sharedSchema) return juce::Result::ok();
    const auto damaged = juce::Result::fail("The project is damaged: state shared by several parts or plugins is missing.");
    auto* shared = document.getChildByName(sharedTag);
    if (shared == nullptr) return damaged;
    std::vector<juce::String> values;
    for (const auto* value : shared->getChildWithTagNameIterator(valueTag)) values.push_back(value->getStringAttribute("data"));
    document.removeChildElement(shared, true);
    bool complete = true;
    visitElements(document, [&](juce::XmlElement& element)
    {
        if (!element.hasAttribute(usesAttribute)) return;
        for (const auto& use : juce::StringArray::fromTokens(element.getStringAttribute(usesAttribute), " ", {}))
        {
            const auto name = use.upToLastOccurrenceOf("=", false, false), index = use.fromLastOccurrenceOf("=", false, false);
            if (!juce::XmlElement::isValidXmlName(name) || index.isEmpty() || index.length() > 9 || !index.containsOnly("0123456789")
                || static_cast<size_t>(index.getIntValue()) >= values.size())
            {
                complete = false;
                return;
            }
            element.setAttribute(name, values[static_cast<size_t>(index.getIntValue())]);
        }
        element.removeAttribute(usesAttribute);
    });
    if (!complete) return damaged;
    document.setAttribute("composerSchemaVersion", currentSchema);
    return juce::Result::ok();
}
}
