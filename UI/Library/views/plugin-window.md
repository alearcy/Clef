---
name: Plugin window
kind: view
status: app-local
source: [Source/PluginWindow.h, Source/EngineHost.cpp (InstrumentWindow, HeaderedEditor), Source/SidechainHeader.h]
components: [power-button, menu-button]
snapshot: snapshots/plugin-window-header.png
---

# Plugin window

A plugin's own editor is never restyled. Only a plugin with a sidechain input gets a 28-pixel `panel`
header bar above it (D58): a [power button](../components/power-button.md) for the sidechain, then a
`field` selector "Sidechain: <sources>" (or "Sidechain: none") opening the source menu (channels
with Pre-fader and Enabled toggles, Input submenu, None). Each change is one undo step.

The window of a third-party plugin stays at the plugin's own size at any [interface scale](../foundations.md) (D145); only the header
bar follows the scale. The editors of Clef's own effects follow it whole.
