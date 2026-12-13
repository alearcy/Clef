---
name: Caption and heading
kind: component
kit: composer::style::paintSectionHeading, composer::style::font
status: mixed
source: [Source/ChannelStrip.cpp (pushHeading, caption), Source/RackEditor*, Source/SettingsPanel.h]
tokens: [text, secondary]
used-in: [channel-strip, fx-rack, settings, side-drawers, startup]
snapshot: snapshots/channel-strip.png
---

# Caption and heading

- **Section heading**: 11-px bold uppercase `secondary` with spacing above, no rule (channel strip
  sections, browser groups, menu section headers at 11 bold).
- **Caption**: 10–11 px `secondary` beside or above a field or field group ("Zones", "Low"), or the
  label column of a labelled row (70 pixels in the channel strip, 160 in settings).
- **Readout**: a value with its unit in `secondary` small text ("Latency: 128 smp / 2.90 ms").
- **Page heading**: 13 px bold `text`.


## Kit (UI10.4)
Section headings are painted by `paintSectionHeading` (the channel strip uses it). Captions stay `juce::Label`s in `secondary` small text; the channel strip's caption column is 62 pixels.

## Alignment
Captions, readouts and names are `juce::Label`s with a zero border (`setBorderSize({})`), so their text starts on the same left edge as the section headings and the controls; JUCE's default label border would indent them by a few pixels.
