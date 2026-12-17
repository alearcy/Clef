// D128: the library → node rows mapping.
#include "ArticulationNodeRows.h"
#include <iostream>
#include <stdexcept>

using namespace composer::articulationmap;

namespace
{
void require(bool condition, const juce::String& message)
{
    if (!condition) throw std::runtime_error(message.toStdString());
}

Map css() { return *load(juce::File(CLEF_FIXTURE_DIR).getChildFile("css-articulation-map.json")).map; }

const NodeRow* row(const NodeRows& r, const char* name)
{ for (const auto& x : r.rows) if (x.name == name) return &x; return nullptr; }

void mapping()
{
    const auto built = buildRows(css());
    require(built.rows.size() >= 4, "One row per articulation of the file");
    const auto* legato = row(built, "Legato");
    require(legato != nullptr && legato->sends.startsWith("C0"), "A keyswitch becomes a note send");
    require(legato->sends.contains("CC64:") && legato->sends.contains("V30"), "requires and keyswitch velocity are appended");
    require(legato->zones.size() == 3 && legato->zones[0].advanceMs == 333.0 && legato->zones[2].low == 101, "Velocity zones keep their range, advance is positive");
    const auto* staccato = row(built, "Staccato");
    require(staccato != nullptr && staccato->advanceMs == 60.0 && staccato->zones.empty(), "A fixed delay is a positive advance");
    require(!staccato->sends.contains("V"), "No velocity token when the library gives none");
    const auto* sustain = row(built, "Sustain");
    require(sustain != nullptr && sustain->advanceMs == 0.0, "A delay that is null is 0");
    require(built.warnings.isEmpty(), "The CSS file maps without warnings");
}

void parsesInTheNode()
{
    // Every row's Sends text uses only the node grammar's tokens: notes, CC a:b, PC n, V n.
    for (const auto& r : buildRows(css()).rows)
        for (const auto& token : juce::StringArray::fromTokens(r.sends, ",", {}))
        {
            const auto t = token.trim();
            require(t.isNotEmpty() && (juce::String("ABCDEFG").containsChar(t[0]) || t.startsWith("CC") || t.startsWith("PC") || t.startsWith("V")),
                    "Sends token " + t);
        }
}

void limits()
{
    auto m = css();
    auto& stac = *m.articulations[static_cast<size_t>(Articulation::staccato)];
    stac.delay.ms = -900.0;
    stac.delay.firstNoteOfPhraseMs = -20.0;
    stac.trigger.type = Trigger::Type::channel; stac.trigger.channel = 2;
    const auto built = buildRows(m);
    const auto* s = row(built, "Staccato");
    require(s->advanceMs == 500.0, "Advance is clamped to the node's 500 ms");
    require(s->firstNoteMs && *s->firstNoteMs == 20.0, "First-note advance is kept");
    require(s->sends.isEmpty() && built.warnings.size() == 1, "A channel-only trigger warns and leaves Sends empty");
}

void zoneText()
{
    const auto z = parseZones("0-50:333, 51-100:200 ,101-127:0");
    require(z && z->size() == 3 && (*z)[1].low == 51 && (*z)[0].advanceMs == 333.0, "Zones parse");
    require(formatZones(*z) == "0-50:333, 51-100:200, 101-127:0" && parseZones(formatZones(*z)) == z, "Zones round-trip");
    require(parseZones("") && parseZones("")->empty(), "Empty is no zones");
    require(!parseZones("0-50:333,40-60:1") && !parseZones("60-50:1") && !parseZones("0-50:501") && !parseZones("0-128:1") && !parseZones("0:1") && !parseZones("a-b:c"), "Bad zones refused");
    const auto row = buildRows(css()).rows[1];
    require(parseZones(formatZones(row.zones)) == row.zones, "A library's zones survive the text");
}

void sameAsLoaded()
{
    const auto m = css();
    auto rows = buildRows(m).rows;
    require(matchesLibrary(rows, m), "Rows just loaded match the library");
    rows[0].name = "Changed";
    require(!matchesLibrary(rows, m), "An edited row no longer matches");
}
}

int main()
{
    try { mapping(); parsesInTheNode(); limits(); zoneText(); sameAsLoaded(); }
    catch (const std::exception& e) { std::cerr << "FAILED: " << e.what() << "\n"; return 1; }
    std::cout << "ArticulationNodeRowsTests passed\n";
    return 0;
}
