# UI16 — Appearance themes

## Approved behaviour and design

Extend [UI15](UI15-Composer-Dark.md) and [D96](D96-Settings-Window.md) with three
application-wide appearance choices:

- **Composer Dark**: the existing petrol-tinted appearance; the default for existing and new users.
- **Composer Light**: neutral light-grey backgrounds and panels, dark text, and restrained petrol
accents. Editing grids remain distinct from their surrounding surfaces.
- **Composer Grey**: neutral charcoal backgrounds and panels, light text, and petrol accents so selected and active controls stay clearly distinct from disabled states.

The three themes share the same layout, controls, typography and visual hierarchy. The following
colour anchors communicate the approved proposal; refine the remaining roles for legibility and the existing
contrast requirements during implementation:

| Role | Composer Light | Composer Grey |
| --- | --- | --- |
| Window background | `#E4E6E6` | `#181A1B` |
| Panel | `#F1F2F2` | `#242627` |
| Editing canvas | `#EAEBEB` | `#1C1E1F` |
| Control field | `#D5DADA` | `#303334` |
| Primary text | `#202829` | `#E5E7E7` |
| Accent | `#286C64` | `#78B5AA` |

Retain distinct functional colours and meanings for recording, mute, solo, routing, track colours,
notes and selection. Adapt their presentation where needed for readability on each background;
do not alter saved project colours. Native window chrome, native dialogs and third-party plugin
editors retain their own appearance.

Add an **Appearance** category to Settings with a **Theme** choice using the existing library
controls. Applying a choice updates open Clef surfaces immediately. Save the choice as an application
preference, independent of projects, and restore it on launch; an unknown or missing value falls
back to Composer Dark. Expose each theme choice through the shared command registry, Actions and
Commands search, with user-assignable shortcuts and the normal context and live-binding behaviour.

## Acceptance

- The three choices apply across Clef's own windows and surfaces, including arrangement, piano roll,
  mixer, racks, dialogs and Settings, without restarting; the selected choice survives relaunch.
- Existing projects, track colours and project dirty state are unaffected by changing appearance.
- Colours, state cues, focus, disabled controls and text remain distinguishable and meet the
  applicable contrast requirements in the UI library. Check all themes against real-component
  snapshots and confirm readability and interaction on the composer's display.
- Verify preference fallback, command discovery and bindings, theme switching and persistence with
  appropriate automated checks, and build the app. Record GUI checks separately. CI must pass on
  the revision merged into main.

Evidence and verification history: [Evidence/UI16-Appearance-Themes.md](../Evidence/UI16-Appearance-Themes.md).
