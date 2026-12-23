#include "ComposerStyle.h"

#include <array>
#include <map>
#include <unordered_map>

namespace composer::style
{
namespace
{
// Widths of one font. A line is shaped only when the sum of its characters says it may fit.
class NameRuler
{
public:
    NameRuler(const juce::Font& f, float room) : font(f), width(room) {}
    float measure(const juce::String& text) const { return juce::GlyphArrangement::getStringWidth(font, text); }
    bool fits(const juce::String& text)
    {
        constexpr float kerning = 4.0f; // how much narrower than its characters a shaped line may be
        float sum = 0.0f;
        for (auto p = text.getCharPointer(); !p.isEmpty();)
        {
            const auto c = p.getAndAdvance();
            auto found = advances.find(c);
            if (found == advances.end()) found = advances.emplace(c, measure(juce::String::charToString(c))).first;
            if ((sum += found->second) > width + kerning) return false;
        }
        return measure(text) <= width;
    }

private:
    juce::Font font;
    float width;
    std::map<juce::juce_wchar, float> advances;
};

// I to XXXIX in capitals: "Violins II" keeps its numeral.
bool isRomanNumeral(const juce::String& word)
{
    if (word.isEmpty() || !word.containsOnly("IVX")) return false;
    static constexpr std::array<const char*, 10> units { "", "I", "II", "III", "IV", "V", "VI", "VII", "VIII", "IX" };
    for (int tens = 0; tens < 4; ++tens)
        for (const auto* unit : units)
            if (word == juce::String::repeatedString("X", tens) + unit) return true;
    return false;
}

bool isNumber(const juce::String& word) { return word.containsAnyOf("0123456789") || isRomanNumeral(word); }

// The usual abbreviation of the instruments whose first letters are the same.
juce::String instrumentAbbreviation(const juce::String& word)
{
    struct Entry { const char* names; const char* abbreviation; };
    static constexpr std::array<Entry, 5> entries {{
        { "violin violins violino violini", "Vln." },
        { "viola violas viole", "Vla." },
        { "violoncello violoncellos violoncelli", "Vc." },
        { "contrabass contrabasses contrabasso contrabassi contrabbasso contrabbassi", "Cb." },
        { "contrabassoon contrabassoons controfagotto controfagotti", "Cbn." } }};
    for (const auto& entry : entries)
        if (juce::StringArray::fromTokens(entry.names, false).contains(word, true)) return entry.abbreviation;
    return {};
}

struct Word
{
    juce::String lead, core, trail; // "(close)" keeps its brackets
    juce::String abbreviation;      // replaces the core when set
    int kept = 0;                   // letters of the core still shown
    bool fixed = false;             // a number or a numeral: never cut
};

constexpr int shortestAbbreviation = 3, shortestCutWord = 5;

std::vector<Word> wordsOf(const juce::String& name)
{
    std::vector<Word> words;
    for (const auto& token : juce::StringArray::fromTokens(name, " \t", {}))
    {
        if (token.isEmpty()) continue;
        int first = 0, last = token.length();
        while (first < last && !juce::CharacterFunctions::isLetterOrDigit(token[first])) ++first;
        while (last > first && !juce::CharacterFunctions::isLetterOrDigit(token[last - 1])) --last;
        Word word;
        word.lead = token.substring(0, first);
        word.core = token.substring(first, last);
        word.trail = token.substring(last);
        word.kept = word.core.length();
        word.fixed = isNumber(word.core);
        words.push_back(std::move(word));
    }
    return words;
}

juce::String shownName(const std::vector<Word>& words, bool stops)
{
    juce::StringArray shown;
    for (const auto& word : words)
    {
        auto core = word.core;
        if (word.abbreviation.isNotEmpty()) core = stops ? word.abbreviation : word.abbreviation.trimCharactersAtEnd(".");
        else if (word.kept < word.core.length()) core = word.core.substring(0, word.kept) + (stops ? "." : "");
        shown.add(word.lead + core + word.trail);
    }
    return shown.joinIntoString(" ");
}

juce::String shortened(NameRuler& ruler, const juce::String& name)
{
    if (ruler.fits(name)) return name;
    auto words = wordsOf(name);
    for (auto& word : words)
        if (word.abbreviation = instrumentAbbreviation(word.core); word.abbreviation.isNotEmpty())
            if (const auto shown = shownName(words, true); ruler.fits(shown)) return shown;
    bool stops = true;
    // Takes one letter at a time from the word that shows most, down to `least`.
    const auto cut = [&](int least)
    {
        for (;;)
        {
            Word* longest = nullptr;
            for (auto& word : words)
            {
                const bool whole = word.kept == word.core.length();
                if (word.fixed || word.abbreviation.isNotEmpty() || word.kept <= least || (stops && whole && word.kept < shortestCutWord)) continue;
                if (longest == nullptr || word.kept > longest->kept) longest = &word;
            }
            if (longest == nullptr) return false;
            // The first cut makes room for the full stop as well.
            longest->kept -= stops && longest->kept == longest->core.length() ? 2 : 1;
            if (ruler.fits(shownName(words, stops))) return true;
        }
    };
    if (cut(shortestAbbreviation)) return shownName(words, true);
    stops = false;
    if (ruler.fits(shownName(words, stops)) || cut(1)) return shownName(words, stops);
    // Nothing left to abbreviate: the middle goes.
    const auto text = shownName(words, stops);
    const auto dots = juce::String::charToString(0x2026);
    for (int head = (text.length() + 1) / 2, tail = text.length() - head; head + tail > 0;)
    {
        const auto shown = text.substring(0, head).trimEnd() + dots + text.substring(text.length() - tail).trimStart();
        if (ruler.fits(shown)) return shown;
        --(head >= tail ? head : tail);
    }
    return ruler.fits(dots) ? dots : juce::String();
}

juce::StringArray shortenedLines(const juce::Font& font, const juce::String& name, float width, int maximumLines)
{
    NameRuler ruler(font, width);
    if (maximumLines < 2 || ruler.fits(name)) return { shortened(ruler, name) };
    auto tokens = juce::StringArray::fromTokens(name, " \t", {});
    tokens.removeEmptyStrings();
    if (tokens.size() < 2) return { shortened(ruler, name) };
    // A number stays with the word before it ("Violins I / Legato"), unless there is no other place to break.
    bool elsewhere = false;
    for (int split = 1; split < tokens.size(); ++split) elsewhere = elsewhere || !isNumber(tokens[split]);
    juce::StringArray best;
    int fewestLost = 0;
    float mostEven = 0.0f;
    for (int split = 1; split < tokens.size(); ++split)
    {
        if (elsewhere && isNumber(tokens[split])) continue;
        const std::array<juce::String, 2> whole { tokens.joinIntoString(" ", 0, split), tokens.joinIntoString(" ", split) };
        const juce::StringArray lines { shortened(ruler, whole[0]), shortened(ruler, whole[1]) };
        int lost = 0;
        for (int i = 0; i < 2; ++i)
            if (const auto& full = whole[static_cast<size_t>(i)]; lines[i] != full) lost += full.length() - lines[i].length() + 1;
        const float uneven = std::abs(ruler.measure(lines[0]) - ruler.measure(lines[1]));
        if (best.isEmpty() || lost < fewestLost || (lost == fewestLost && uneven < mostEven))
        {
            best = lines;
            fewestLost = lost;
            mostEven = uneven;
        }
    }
    return best;
}
}

juce::StringArray shortenNameLines(const juce::Font& font, const juce::String& name, float width, int maximumLines)
{
    JUCE_ASSERT_MESSAGE_THREAD
    // Headers and strips repaint on every scroll step: a name is worked out once per font and room.
    static std::unordered_map<juce::String, juce::StringArray> known;
    const auto key = font.toString() + "\n" + juce::String(width) + "\n" + juce::String(maximumLines) + "\n" + name;
    if (const auto found = known.find(key); found != known.end()) return found->second;
    if (known.size() > 4096) known.clear();
    return known.emplace(key, shortenedLines(font, name, width, maximumLines)).first->second;
}

juce::String shortenName(const juce::Font& font, const juce::String& name, float width)
{
    return shortenNameLines(font, name, width, 1)[0];
}
}
