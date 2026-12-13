# D125 — About and Licenses

## Status

Implemented 2026-12-13, requested directly by the composer (no interview). Automated checks: CI. The GUI check below
remains the composer's acceptance.

## Goal

The application names its version and its licence, and lists the licence of every library it is built from, as free
software requires.

## Behaviour

1. **Window › About Clef** and **Window › Licenses** are registry commands (Actions list, Commands search,
   assignable keystroke, no default binding). **About Clef** is also the first row of the application menu's
   settings group (`settingsMenu`).
2. Each opens the kit [dialog](../UI/Library/components/dialog.md) over the window, with a read-only, scrollable text
   body and one **Close** button. See [About](../UI/Library/views/about.md).
3. About: name, version (`CLEF_VERSION`, from the CMake project version), one-line description, copyright, the
   licence of Clef and the source URL.
4. Licenses: Clef's own licence, then for each dependency pinned in `cmake/fetch-dependencies.sh` and shipped in
   the app (JUCE, Tracktion Engine, Verovio with Leipzig, Bravura, ARA SDK, melatonin_blur) its name, URL, copyright
   and licence. The text is `Source/LicenseNotices.h`; adding a shipped dependency means adding its notice there.
5. Clef itself is AGPL-3.0-or-later (`LICENSE.md`): JUCE is AGPLv3 and Tracktion Engine GPLv3 when used without a
   commercial licence, so the combined work must be distributed under a compatible licence with its source.

## Not in scope

Full licence texts in the app (they are in `LICENSE.md` and the app bundle), an update check.
