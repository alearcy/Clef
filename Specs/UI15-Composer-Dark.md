# UI15 — Composer Dark refresh

## Approved design

[Selected details at 2×](../UI/Mockups/UI15-Composer-Dark.png) · [Evidence](../Evidence/UI15-Composer-Dark.md)

### Workspace spacing proposal

Align the project tab, transport and channel strip at the workspace's 12 px
left margin. Use 12 px between the tab row and transport, the transport and
body, and the channel strip and track column. Keep control spacing unchanged.

Extend [UI10](UI10-Component-Library.md) and [UI14](UI14-Smooth-Rendering.md).
Keep the dark palette, track colours, state meanings and editing density.
Review Clef's surfaces together, starting with the shared kit. Native dialogs and
third-party plugin content keep their own appearance.

- Align controls on common baselines. Use small gaps within a group, wider gaps
  between groups, softer corners and a clear active view. Keep the primary
  seven-segment position display visible. Preserve the digital time and
  format displays. Use labelled view and drawer selectors where space
  permits and icons with the same names and hints elsewhere. Move the
  view switch and Mixer together to the status row when they would
  collide with the counter. Keep tools reachable
  beside the inspector and drawers, including during step entry.
- Give track names, values, fields and captions a consistent hierarchy. Never
  stretch text to fit. Retain the compact track presets and align state buttons.
- Use the kit's common cap, index, groove and focus treatment for matching
  faders in the mixer and inspector. Keep compact lane and parameter sliders
  distinct. Check knobs, lamps, slots, fields and menus across views.
- Enlarge toolbar glyphs and zoom targets. Use a simple bar waveform at the
  scroll corner with a clearly visible active tint. Retain all gestures,
  commands, tooltips, focus and keyboard behaviour.
- Retain JUCE's Metal-backed CoreGraphics path on macOS and its fallback when
  Metal is unavailable. Leave audio, project data and third-party code alone.

## Acceptance

Check real component renders against the proposal, including narrow and wide
windows, the sequencer, editors, mixer, rack, drawers and dialogs. Test for
overlaps at supported widths and check the zoom corner at 1×. Run kit and app
checks, build the app and record renderer evidence separately from snapshots.
Confirm readability and interaction on the composer's display. CI must pass
on the revision merged into main.
