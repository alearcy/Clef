#include "ComposerStyleTrackIcons.h"
#include <map>
#include <optional>

namespace composer::style
{
namespace
{
// stack: the second instrument stands up and to the right of the first; side: up and to the left, for the instruments
// drawn on the rising diagonal, which would otherwise cover each other.
enum class Ensemble { none, stack, side };
struct Drawing
{
    const char* id; const char* name; const char* family;
    const char* one; const char* several; // ",name,name," in lower case
    bool general;    // gives way to an instrument in the same track name
    bool recognised; // false: searched only
    Ensemble ensemble;
    float halo;      // the gap cut into the rear copy around the front one, on the 20 x 20 grid
    const char* stroked; const char* filled;
};
const Drawing drawings[] {
#include "ComposerStyleTrackIconData.inc"
};
constexpr const char* ensembleSuffix = ".ensemble";
constexpr float gridSize = 20.0f, lineWidth = 1.25f, ensembleScale = 0.82f, ensembleOffset = 3.6f, rearOpacity = 0.62f;

struct Art { juce::Path stroked, filled, line; };
const Art& artOf(const Drawing& drawing)
{
    static std::map<const Drawing*, Art> parsed;
    auto& art = parsed[&drawing];
    if (art.line.isEmpty() && art.filled.isEmpty())
    {
        art.stroked = juce::Drawable::parseSVGPath(drawing.stroked);
        art.filled = juce::Drawable::parseSVGPath(drawing.filled);
        // Extra accuracy: the outline is made once on the small grid, then enlarged.
        juce::PathStrokeType(lineWidth, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)
            .createStrokedPath(art.line, art.stroked, {}, 8.0f);
    }
    return art;
}
void fill(juce::Graphics& g, const Art& art, const juce::AffineTransform& place)
{
    g.fillPath(art.line, place);
    g.fillPath(art.filled, place);
}
juce::AffineTransform copyOf(Ensemble ensemble, bool front)
{
    const bool side = ensemble == Ensemble::side;
    const float x = side == front ? ensembleOffset : 0.0f, y = front ? ensembleOffset : 0.0f;
    return juce::AffineTransform::scale(ensembleScale).translated(x, y);
}
// The rear copy with the front one and its gap cut away, as an alpha image of `pixels` by `pixels`. The set is finite and
// icons are drawn at a few sizes, so the images are kept.
const juce::Image& rearOf(const Drawing& drawing, int pixels)
{
    static std::map<std::pair<const Drawing*, int>, juce::Image> made;
    auto& image = made[{ &drawing, pixels }];
    if (image.isValid()) return image;
    const auto& art = artOf(drawing);
    const juce::SoftwareImageType software;
    juce::Image rear(juce::Image::SingleChannel, pixels, pixels, true, software), gap(juce::Image::SingleChannel, pixels, pixels, true, software);
    const auto toPixels = juce::AffineTransform::scale(static_cast<float>(pixels) / gridSize);
    {
        juce::Graphics g(rear);
        g.setColour(juce::Colours::white);
        fill(g, art, copyOf(drawing.ensemble, false).followedBy(toPixels));
    }
    {
        juce::Graphics g(gap);
        g.setColour(juce::Colours::white);
        const auto place = copyOf(drawing.ensemble, true).followedBy(toPixels);
        g.fillPath(art.stroked, place);
        g.strokePath(art.stroked, juce::PathStrokeType(drawing.halo + 1.2f), place);
        g.fillPath(art.filled, place);
        g.strokePath(art.filled, juce::PathStrokeType(drawing.halo), place);
    }
    {
        juce::Image::BitmapData target(rear, juce::Image::BitmapData::readWrite), cut(gap, juce::Image::BitmapData::readOnly);
        for (int y = 0; y < pixels; ++y)
            for (int x = 0; x < pixels; ++x)
            {
                auto& alpha = *target.getPixelPointer(x, y);
                alpha = static_cast<juce::uint8>(juce::roundToInt(alpha * (255 - *cut.getPixelPointer(x, y)) / 255.0f * rearOpacity));
            }
    }
    image = juce::NativeImageType().convert(rear);
    return image;
}
const Drawing* drawingOf(const juce::String& id, bool& ensemble)
{
    ensemble = id.endsWith(ensembleSuffix);
    const auto base = ensemble ? id.dropLastCharacters(static_cast<int>(juce::String(ensembleSuffix).length())) : id;
    for (const auto& drawing : drawings)
        if (base == drawing.id) return ensemble && drawing.ensemble == Ensemble::none ? nullptr : &drawing;
    return nullptr;
}

struct Word { juce::String text, before; }; // `before`: what separates it from the previous word
std::vector<Word> wordsOf(const juce::String& name)
{
    std::vector<Word> words;
    juce::String current, gap;
    const auto finish = [&] { if (current.isNotEmpty()) { words.push_back({ current, gap }); current.clear(); gap.clear(); } };
    const auto lower = name.toLowerCase();
    for (auto p = lower.getCharPointer(); !p.isEmpty();)
    {
        const auto c = p.getAndAdvance();
        if (!juce::CharacterFunctions::isLetterOrDigit(c)) { finish(); gap += juce::String::charToString(c); continue; }
        // "Vln1" is "Vln 1".
        if (current.isNotEmpty() && juce::CharacterFunctions::isDigit(c) != juce::CharacterFunctions::isDigit(current.getLastCharacter())) finish();
        current += juce::String::charToString(c);
    }
    finish();
    return words;
}
bool isDesk(const juce::String& word)
{
    return (word.length() <= 2 && word.containsOnly("0123456789")) || (word.length() <= 4 && word.containsOnly("ivx"));
}
// "1-4", "1+2", "I/II", "1, 2", "1 e 2", "1 to 4": more than one player.
bool namesRange(const std::vector<Word>& words)
{
    static const juce::StringArray joins { "e", "and", "to", "a" };
    for (size_t i = 1; i < words.size(); ++i)
    {
        if (!isDesk(words[i].text)) continue;
        if (isDesk(words[i - 1].text) && words[i].before.containsAnyOf(juce::String::fromUTF8("-–+&/,"))) return true;
        if (i > 1 && joins.contains(words[i - 1].text) && isDesk(words[i - 2].text)) return true;
    }
    return false;
}
}

namespace trackIcon
{
const std::vector<Item>& all()
{
    static const auto items = []
    {
        std::vector<Item> result;
        for (const auto& drawing : drawings)
        {
            const auto words = juce::String(drawing.name).toLowerCase() + drawing.one + drawing.several + juce::String(drawing.family).toLowerCase();
            result.push_back({ drawing.id, drawing.name, drawing.family, words });
            if (drawing.ensemble != Ensemble::none)
                result.push_back({ juce::String(drawing.id) + ensembleSuffix, juce::String(drawing.name) + " Ensemble", drawing.family, words + ",ensemble" });
        }
        return result;
    }();
    return items;
}
juce::StringArray families()
{
    juce::StringArray result;
    for (const auto& drawing : drawings) result.addIfNotAlreadyThere(drawing.family);
    return result;
}
const Item* find(const juce::String& id)
{
    if (id.isEmpty()) return nullptr;
    for (const auto& item : all()) if (item.id == id) return &item;
    return nullptr;
}
bool matches(const Item& item, const juce::String& query)
{
    for (const auto& word : juce::StringArray::fromTokens(query.toLowerCase(), " ", {}))
        if (word.isNotEmpty() && !item.words.contains(word)) return false;
    return true;
}
juce::String fromName(const juce::String& trackName)
{
    const auto words = wordsOf(trackName);
    const Drawing* best = nullptr;
    size_t bestLength = 0;
    bool plural = false;
    // More words first ("Bass Clarinet" is not a bass), then an instrument over a general word ("Cello Texture"), then
    // the first in the name.
    for (size_t start = 0; start < words.size(); ++start)
    {
        juce::String phrase;
        for (size_t length = 1; length <= 4 && start + length <= words.size(); ++length)
        {
            phrase += (length > 1 ? " " : "") + words[start + length - 1].text;
            const auto key = "," + phrase + ",";
            for (const auto& drawing : drawings)
            {
                if (!drawing.recognised) continue;
                const bool several = juce::String(drawing.several).contains(key);
                if (!several && !juce::String(drawing.one).contains(key)) continue;
                if (best != nullptr && (length < bestLength || (length == bestLength && (drawing.general || !best->general)))) continue;
                best = &drawing; bestLength = length; plural = several;
            }
        }
    }
    if (best == nullptr) return {};
    static const juce::StringArray group { "section", "sections", "ensemble", "ens", "sezione", "tutti" };
    bool solo = false, section = false;
    for (const auto& word : words) { solo = solo || word.text == "solo"; section = section || group.contains(word.text); }
    const bool ensemble = best->ensemble != Ensemble::none && !solo && (plural || section || namesRange(words));
    return juce::String(best->id) + (ensemble ? ensembleSuffix : "");
}
}

bool drawTrackIcon(juce::Graphics& g, const juce::String& id, juce::Rectangle<float> area, juce::Colour colour)
{
    bool ensemble = false;
    const auto* drawing = drawingOf(id, ensemble);
    if (drawing == nullptr) return false;
    const float size = std::min(area.getWidth(), area.getHeight());
    if (size <= 0.0f) return true;
    const auto square = area.withSizeKeepingCentre(size, size);
    const auto place = juce::AffineTransform::scale(size / gridSize).translated(square.getPosition());
    g.setColour(colour);
    if (!ensemble) { fill(g, artOf(*drawing), place); return true; }
    const int pixels = juce::jlimit(8, 512, juce::roundToInt(size * g.getInternalContext().getPhysicalPixelScaleFactor()));
    g.drawImage(rearOf(*drawing, pixels), square, juce::RectanglePlacement::stretchToFit, true);
    fill(g, artOf(*drawing), copyOf(drawing->ensemble, true).followedBy(place));
    return true;
}
}
