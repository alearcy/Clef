#pragma once
#include <juce_core/juce_core.h>

namespace composer::documentXml
{
inline constexpr int maximumDepth = 256;
// A project carries the state of its plugins, its ARA edits and its impulse responses as text, so it grows far
// larger than a preset. Saving refuses what opening would refuse. Both stay below JUCE's 2 GB string size.
inline constexpr juce::int64 maximumPresetBytes = 64 * 1024 * 1024, maximumProjectBytes = 1024 * 1024 * 1024;

inline juce::String limitText(juce::int64 maximumBytes) { return juce::String(maximumBytes / (1024 * 1024)) + " MB"; }

// Documents, previews and presets share this policy before JUCE's recursive XML parser runs.
inline juce::Result read(const juce::File& file, std::unique_ptr<juce::XmlElement>& xml, juce::int64 maximumBytes)
{
    xml.reset();
    if (!file.existsAsFile()) return juce::Result::fail("The document or preset is missing.");
    const auto tooLarge = [&] { return juce::Result::fail("The document or preset is larger than the " + limitText(maximumBytes) + " limit."); };
    if (file.getSize() > maximumBytes) return tooLarge();
    juce::FileInputStream stream(file);
    if (!stream.openedOk()) return stream.getStatus();
    juce::MemoryBlock bytes;
    stream.readIntoMemoryBlock(bytes, static_cast<ssize_t>(maximumBytes + 1));
    if (stream.getStatus().failed()) return stream.getStatus();
    if (static_cast<juce::int64>(bytes.getSize()) > maximumBytes) return tooLarge();
    const auto text = juce::String::createStringFromData(bytes.getData(), static_cast<int>(bytes.getSize()));
    bytes.reset(); // a large project is not held twice while it is parsed
    auto p = text.getCharPointer();
    const auto malformed = [] { return juce::Result::fail("Invalid XML document or preset."); };
    const auto skip = [&p](const char* ending, int length)
    {
        const auto offset = p.indexOf(juce::CharPointer_ASCII(ending));
        if (offset < 0) return false;
        p += offset + length;
        return true;
    };
    int depth = 0;
    while (!p.isEmpty())
    {
        if (p.getAndAdvance() != '<') continue;
        if (p.compareUpTo(juce::CharPointer_ASCII("!--"), 3) == 0)
        {
            p += 3;
            if (!skip("-->", 3)) return malformed();
            continue;
        }
        if (p.compareUpTo(juce::CharPointer_ASCII("![CDATA["), 8) == 0)
        {
            p += 8;
            if (!skip("]]>", 3)) return malformed();
            continue;
        }
        if (*p == '!') return juce::Result::fail("DTD and custom XML declarations are not supported in documents or presets.");
        if (*p == '?')
        {
            ++p;
            if (!skip("?>", 2)) return malformed();
            continue;
        }
        const bool closing = *p == '/';
        juce::juce_wchar previous = 0;
        while (!p.isEmpty() && *p != '>')
        {
            previous = p.getAndAdvance();
            if (previous == '\'' || previous == '"')
            {
                const auto quote = previous;
                while (!p.isEmpty() && *p != quote) ++p;
                if (p.isEmpty()) return malformed();
                ++p;
            }
        }
        if (p.isEmpty()) return malformed();
        ++p;
        if (closing)
        {
            if (--depth < 0) return malformed();
        }
        else
        {
            if (++depth > maximumDepth) return juce::Result::fail("XML nesting exceeds the document/preset limit of 256 elements.");
            if (previous == '/') --depth;
        }
    }
    if (depth != 0) return malformed();
    xml = juce::parseXML(text);
    return xml != nullptr ? juce::Result::ok() : malformed();
}
}
