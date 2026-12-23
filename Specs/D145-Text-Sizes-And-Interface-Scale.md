# D145 — Readable text sizes and an interface scale

Status: implemented; acceptance 4 (the composer's check on their display) is open.
[History and evidence](../Evidence/D145-Text-Sizes-And-Interface-Scale.md).

Mockup: [Text sizes and interface scale (D145)](https://claude.ai/artifact/5v4TkQDLPWt3WevHUDvqAL), source in `UI/Mockups/D145`.

Builds on [UI10](UI10-Component-Library.md) (typography tokens), [UI11](UI11-Interface-Fixes.md) (text is never squeezed),
[UI16](UI16-Appearance-Themes.md) (the Appearance page) and [D123](D123-ARA-Any-Plugin-Track-Slot.md) (embedded editors); they stay
true unless changed here.

## Goal

No text in Clef is too small to read at 100 %, and the composer can enlarge the whole interface without losing its proportions.

## Behaviour

**Text sizes**

1. **The smallest text is 11** (the kit's height, 9.3 pt in macOS terms). Everything drawn at 9, 9.5 or 10 becomes 11. 11, 12 and
   13 stay as they are.
2. The `caption` (10) and `tiny` (9) tokens go; `small` (11) is the floor. Sizes come from the kit's tokens, not from numbers in
   the code, wherever this task touches them.
3. Where 11 does not fit, the room grows and the text does not shrink: the Loop, Punch and Project rows go from 10 to 12 px. A
   text whose size follows the zoom (note names in the inline lanes) is hidden when its row is too low for 11.
4. Not text: letters that are part of a glyph (the "A" of automatic monitoring, the "!" marks), music engraving and the
   seven-segment counters keep their size.

**Interface scale**

5. **Values**: 100, 110, 125 and 150 %. Text, controls, tracks, timeline and every window of Clef grow together; at 100 % nothing
   differs from point 1. The default is 100 %.
6. **It applies at once**, without a restart and during playback, and is saved for this computer; projects are untouched and never
   become modified. The main window keeps its place and size on the screen, so it shows less at a larger scale. Other open
   windows of Clef grow, and stay inside their display.
7. **A value that does not fit** the display of the main window (its usable area divided by the scale is below the window's
   minimum, 1040 × 770) is unavailable, and the page says why. If the saved value does not fit at launch, the largest one
   that does is used and the saved value is kept.
8. **Plugin windows keep their own size**, wherever the plugin draws itself: in its window and in the ARA editor inside Clef. The
   editors of Clef's own effects (EQ, compressor, IR Loader) follow the scale.

Out of scope: text-only scaling, a scale per display or per window, values below 100 %, native menus and file dialogs.

## Interface

- **Settings, Appearance**: a second row, **Interface scale**, a four-way segmented control with its caption.
- **Commands** in the registry, Actions and Commands search, category View, no default keystroke: **Interface scale: 100 %**,
  **110 %**, **125 %**, **150 %**, **Increase interface scale**, **Decrease interface scale**. Unavailable at the ends and for a value that does not
  fit. 100 % is the reset.

## Implementation notes

- JUCE's `Desktop::setGlobalScaleFactor` scales every window and converts mouse, menus and displays. Third-party plugin windows
  override `getDesktopScaleFactor` to 1 and use their own size limits (JUCE's default ones would hold them in the left part of the
  screen); the embedded ARA editor takes the inverse transform. Clef's header bar above a plugin follows the scale.
- The preference sits beside `appearanceTheme` in the application settings.
- A test reads the sources and fails on a text size below 11 outside the exceptions of point 4.

## Acceptance

1. Automatic, sizes: the source check of the notes passes; the kit tests hold the new tokens; no caption is cut at the minimum window size.
2. Automatic, scale: values, limits, unknown or missing preference, persistence, availability on a small display, the main window's
   screen bounds unchanged, commands and Settings in step, the project not modified.
3. Snapshots of the real components match the mockup, at 100 % and at 150 %; the library's snapshots and `foundations.md` are updated.
4. By the composer, on their display: the small print is comfortable at 100 %; at 125 and 150 % drags, menus, call-outs and tooltips
   land where they should; a third-party plugin window, one that resizes itself and an ARA editor open whole at their own size.
