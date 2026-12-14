# UI16 — Appearance themes (Evidence)

Spec: [Specs/UI16-Appearance-Themes.md](../Specs/UI16-Appearance-Themes.md)

## 2026-12-13 — Implementation and automated verification

### Summary of changes
- Added `composer::style::Theme` (`dark`, `light`, `grey`), `Palette`, `DynamicColour`, `paletteFor`, `parseTheme`, `setTheme`, `refreshComponentTheme`, and theme listeners in `UI/ComposerStyleKit/Source/ComposerStyleTheme.h/.cpp`.
- Converted `composer::style::colours::*` and `composer::palette::*` from static `const juce::Colour` copies to live `const juce::Colour&` references bound to the active palette, while preserving existing UI15 local modifications.
- Updated `ComposerStyleKit` controls and painters (`LookAndFeel::refreshColours()`, `ToolButton`, `TextToggle`, `TrackStateButton`, `MuteSoloButton`, `DisableButton`, `FreezeButton`, `SegmentedControl`, `NoticeBox`, `Dialog`, `GlyphToggle`, `PowerButton`, `ModChip`, `paintControlBody`, `paintRecessedCues`, `paintKeybed`, `paintKeyRows`, `paintPitchRows`, `paintNote`, `damaskTile`) for dynamic theme switching and light-theme legibility (dark black keys, light white-key pitch rows, `foregroundFor(peacock)` contrast on lit controls/menus/tabs, crisp selected-note outline).
- Added live open-window and component colour remapping in `style::setTheme()` / `refreshComponentTheme()` (updating open `ResizableWindow` backgrounds, `Component` colour overrides matching previous theme roles, and `TextEditor` text/placeholder runs without touching track colours).
- Added application-level preference persistence (`appearanceTheme` in `PropertiesFile`, independent of projects, unknown/missing values falling back to `Composer Dark`), restored on launch in `EngineHost` and applied to the main window in `App.cpp`.
- Added **Appearance** category in Settings (`Source/MainComponentSettings.cpp`) with a **Theme** three-way `SegmentedControl` and live theme sync, plus `ThemedKeyMappingEditor` for the Keyboard shortcuts page.
- Registered three commands in the shared registry (`Source/Commands.h`, `Source/MainCommands.cpp`): `themeComposerDark`, `themeComposerLight`, `themeComposerGrey` (`Appearance: Composer Dark / Light / Grey`).
- Updated `UI/ComposerStyleKit/tokens.json`, `UI/Library/foundations.md`, and `UI/Library/views/settings.md` in lockstep with the C++ tokens.

### Automated checks
- `cmake --build build-style-kit --parallel && ctest --test-dir build-style-kit --output-on-failure` — **PASS** (1/1 `ComposerStyle`, 6.96 s). Covers all three themes' WCAG contrast floors, `tokens.json` parity for Dark/Light/Grey, `parseTheme` fallback, live palette/`LookAndFeel`/control switching, Light piano-roll black keys and white pitch rows, and PNG gallery renders (`ComposerStylePreview.png`, `ComposerStylePreview-light.png`, `ComposerStylePreview-grey.png`).
- `cmake --build build-tracktion-matched --target ClefApp --parallel 4` — **PASS** (`Clef.app` built cleanly).
- `cmake --build build-tracktion-matched --target ProjectSessionTests --parallel 4` + `ctest --test-dir build-tracktion-matched -R "^ProjectSession$" --output-on-failure` (run outside sandbox for CoreAudio/CoreMIDI) — **PASS** (1/1 `ProjectSession`, 60.90 s). Covers UI16 Settings search/category (`Appearance/Theme`), command discovery (`Commands::search`), user-assignable shortcut dispatch, live update of open main + Settings windows, non-dirtying of projects and preservation of track colours, preference fallback on unknown values, and persistence across relaunch.

### Real-component snapshots inspected
- `build-style-kit/ComposerStylePreview-light.png`
- `build-style-kit/ComposerStylePreview-grey.png`

### Remaining manual / release gates
- Live GUI readability and interaction check across all three themes on the composer's display (`Clef.app` launched).
- CI green run (`gh workflow run CI --ref <branch>`) before merging into `main`.
