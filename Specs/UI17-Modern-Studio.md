# UI17 — Modern Studio

[Approved proposal B](../UI/Mockups/UI17-Modern-Studio.png) · [Evidence](../Evidence/UI17-Modern-Studio.md)

Extend [UI15](UI15-Composer-Dark.md) and [UI16](UI16-Appearance-Themes.md).
Use the same geometry in Light, Dark and Grey. Preserve theme identities, track
colours, commands, focus, editing gestures, hit areas and responsive layout.
The screenshot guides styling. The actual controls, labels and musical data
remain authoritative.

## Design

- Keep 12 logical pixels at the workspace edges, below the transport and
  between Inspector and Sequencer. The entire gap stays clear of shadows.
  Use 8 px panel insets and 4–6 px control spacing, retaining compact layouts
  where necessary to keep targets accessible at minimum width.
- Use flat panels and fields, restrained 4 px control corners (parts and notes
  use the same radius, `controlRadius`), quiet idle
  tools and filled active states. Retain hover, disabled and focus cues.
  Reserve elevation for overlays and dragged items. Round popup menus to 8 px.
- Join the active project tab directly to the transport on macOS. Move the
  top margin above the tab. Use one panel fill, rounded top corners and
  curved shoulders. Keep inactive tabs on the workspace and preserve recording cues.
- Give the transport, Inspector, side drawers and global timeline 6 px outer
  corners. Keep adjoining internal lanes square. Group rulers, tempo, chords
  and arrangement on a distinct surface above a 6 px gap before track search.
- Use seven-segment numerals for both positions, sample rate and bit depth
  directly on the flat transport. Keep units in the system font.
  Keep sample precision, recording colour, editing and compact format support.
- Use flat faders with a contrasting index and role colour, rotary controls
  with a value arc and radial pointer, and the dedicated stereo width fan.
  Preserve the clip geometry and keep subdivisions subordinate to beats.

- Use the system sans throughout Clef. Panel titles and track names use 13 px
  bold, popup rows 13 regular, buttons and values 12 regular, captions 11,
  section names 11 bold, secondary details 10 and compact indicators 9.
  Preserve native macOS menus, score typography and digital displays.
- Keep the piano keyboard and its shadows unchanged. Separate Velocity and CC
  lanes, round the lower editor corners and show full Humanize values including
  the sign and unit up to ± 100 ms.

## Acceptance

Verify spacing, flat surfaces, counters, slider states, menus and theme changes
in automatic tests. Compare real components to B in the three themes and
check narrow and wide layouts. Include the real project tab host in the
comparison and repeat the capture after corrections. Build Clef, confirm legibility and interaction
on the composer's display and require green CI on the revision merged into main.
