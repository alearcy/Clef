#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <optional>

namespace composer::viewTrigger
{
enum class Kind { note = 0, cc = 1, program = 2 };

// D153: a learned MIDI trigger for recalling a saved visibility view (slots 1-10).
// Supports Note On, CC rising edge (>= 64), and Program Change on one channel of one MIDI input device.
struct Trigger
{
    juce::String device;
    int channel = 1, number = 0;
    Kind kind = Kind::note;
    bool operator==(const Trigger&) const = default;

    int pack() const
    {
        return (static_cast<int>(kind) << 11) | ((channel - 1) << 7) | (number & 127);
    }

    static bool matchesPacked(int packed, const juce::MidiMessage& m, int& lastCc)
    {
        if (packed < 0 || m.getChannel() != ((packed >> 7) & 15) + 1) return false;
        const int number = packed & 127;
        const auto k = static_cast<Kind>((packed >> 11) & 3);
        if (k == Kind::note) return m.isNoteOn() && m.getNoteNumber() == number;
        if (k == Kind::cc)
        {
            if (!m.isController() || m.getControllerNumber() != number) return false;
            const int value = m.getControllerValue();
            const bool rising = lastCc < 64 && value >= 64;
            lastCc = value;
            return rising;
        }
        return m.isProgramChange() && m.getProgramChangeNumber() == number;
    }

    static std::optional<Trigger> capture(const juce::String& deviceName, const juce::MidiMessage& m)
    {
        if (deviceName.isEmpty() || m.getChannel() < 1 || m.getChannel() > 16) return std::nullopt;
        if (m.isNoteOn()) return Trigger { deviceName, m.getChannel(), m.getNoteNumber(), Kind::note };
        if (m.isController() && m.getControllerValue() >= 64)
            return Trigger { deviceName, m.getChannel(), m.getControllerNumber(), Kind::cc };
        if (m.isProgramChange()) return Trigger { deviceName, m.getChannel(), m.getProgramChangeNumber(), Kind::program };
        return std::nullopt;
    }

    juce::String shortLabel() const
    {
        if (kind == Kind::cc) return "CC " + juce::String(number);
        if (kind == Kind::program) return "PC " + juce::String(number);
        return juce::MidiMessage::getMidiNoteName(number, true, true, 3);
    }

    juce::String describe() const
    {
        return device + ", ch " + juce::String(channel) + ", " + shortLabel();
    }

    juce::String toString() const
    {
        const juce::String kindText = kind == Kind::cc ? "cc" : kind == Kind::program ? "pc" : "note";
        return juce::StringArray { device, juce::String(channel), juce::String(number), kindText }.joinIntoString("\n");
    }

    static std::optional<Trigger> fromString(const juce::String& text)
    {
        const auto parts = juce::StringArray::fromLines(text);
        if (parts.size() != 4 || parts[0].isEmpty()) return std::nullopt;
        const int ch = parts[1].getIntValue(), num = parts[2].getIntValue();
        if (ch < 1 || ch > 16 || num < 0 || num > 127) return std::nullopt;
        const auto k = parts[3] == "cc" ? Kind::cc : parts[3] == "pc" ? Kind::program : parts[3] == "note" ? Kind::note : static_cast<Kind>(-1);
        if (static_cast<int>(k) < 0) return std::nullopt;
        return Trigger { parts[0], ch, num, k };
    }
};
}
