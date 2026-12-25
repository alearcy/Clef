# D149 — Track icons

Status: spec and [mockup](https://claude.ai/artifact/XSieM4gdLbQtewZJnZjJF7) approved 2026-12-25 (source in `UI/Mockups/D149`);
implemented, acceptance 1 and 2 met, 3 open: the composer's check. History: [evidence](../Evidence/D149-Track-Icons.md).

Builds on [D100](D100-MIDI-And-Audio-Tracks.md) (kind glyph), [UI10](UI10-Component-Library.md) (mixer strip),
[D109](D109-Dual-Channel-Strip.md) (channel strip) and [D17](D17-Commands-And-Keybindings.md); they stay true unless
changed here.

## Goal

Recognise a track at a glance by a monochrome icon the composer picks from a built-in set: every orchestral instrument
alone and as an ensemble, modern instruments, voices, world instruments, film, studio and general symbols.

## Behaviour

1. **The set.** 137 original drawings in 12 families, 88 of them also as an ensemble: two copies, the rear one lighter
   and cut away around the front one. No third-party artwork, no photos, no user images.
   Orchestral instruments, guitars and voices are solid silhouettes with the details cut out. Traits that must stay
   recognisable: sound holes and pointed corners on the violin family; a slender flute and piccolo; a conical French horn
   bell; six tuning keys and a small body on the electric guitar, four keys in line and a large body on the bass guitar;
   the string section is a violin beside a cello.
2. **Who has an icon.** MIDI and audio tracks and folders. FX returns, buses and the master have none.
3. **No icon by default.** Nothing is assigned automatically: new tracks and existing projects look as they do today.
4. **Look.** `secondary`, never the track colour. A folder's icon takes the colour of today's folder glyph.
5. **Track headers.** The icon replaces the MIDI or audio glyph, at its size and place, so the name loses no room; the
   icon's tooltip says the icon and the kind ("Violin Ensemble, MIDI track"). Without an icon the kind glyph stays.
   A folder's icon replaces the folder glyph, at 16 px; the disclosure arrow stays. With headers (or folders) off, a
   double-click there renames as before.
6. **Mixer.** 20 px, centred above the name box. While Mixer icons are on every strip keeps the row (28 px, taken
   from the fader), so faders stay aligned; a track without an icon shows its kind glyph (18 px), FX, bus and master leave it empty.
7. **Channel strip.** 20 px before the selected channel's name, only when it has an icon.
8. **Where icons are shown.** Settings › Appearance › Track icons: Track headers, Folders, Mixer, Channel strip, all on
   by default. An application setting, applied at once. Off: that surface is exactly as today.
9. **Choosing.** A callout with search, families and the grid, each instrument followed by its ensemble. It opens at the
   icon by double-click on it (header, mixer or channel strip; on the glyph when there is no icon), from the context menu or from the command. A click applies and closes; Escape or a click
   outside changes nothing. Arrow keys move, Return applies. Search matches English and Italian, singular and plural.
   From Name and No Icon are buttons in the callout.
10. **Several tracks.** Every action works on all the selected tracks as one undo step.
11. **Icon from name.** On command only. It reads English and Italian names and the usual abbreviations (Vln., Vla.,
    Vc., Cb., Fl., Ob., Cl., Fg., Hn., Cor., Tpt., Tbn.). The longest match wins ("Bass Clarinet" is not a bass). A plural
    or a range ("Horns 1-4", "Flauti") gives the ensemble; a singular, or the word "solo", gives the single instrument. It
    replaces an icon chosen by hand. A general word gives way to an instrument ("Cello Texture" is a cello); symbols such as
   the star are chosen, never recognised. A name it does not recognise is left alone and counted in the status line.
12. **Persistence.** The icon is saved in the project and follows the track or folder through templates, track
    presets and Import from Clef Session. A project with an icon this version does not know opens normally, shows the
    kind glyph and keeps the value.

## Commands

Choose Track Icon…, Track Icon from Name, Remove Track Icon: registry commands (Actions, search, assignable, no default
binding), after the colour entries in the track and folder context menus, with plural names for several tracks.

## Interface

The drawings are vector path data generated from `UI/Mockups/D149/icons.json` into their own source file in
`UI/ComposerStyleKit`, with the English and Italian names of `make_kit.py` (not into `ComposerStyle.cpp`, which is near the size limit), with one `drawTrackIcon`. Paths are
parsed once. The project stores a stable text identifier ("violin", "violin.ensemble") through the edit's undo manager.

## Out of scope

User images or photos, coloured icons, automatic assignment, icons on parts, FX, buses or the master, an MCP tool.

## Acceptance

1. Automatic: every icon draws inside its square and has a unique identifier; set, clear, several tracks, one undo; save
   and reopen; unknown identifier kept; template, preset and import; the name table in both languages with
   collisions (bass, corno and corno inglese); search; the four settings; commands registered and in the menus.
2. Snapshots of the real headers, mixer, channel strip, picker and settings match the mockup, in the three themes.
3. By the composer: the icons of a real template are recognised at a glance in the headers and the mixer.
