# T25 — UI Flicker and Plugin Editor Presentation

Status: Done. Scope approved and final behavior accepted by the user on 2026-11-18.

## Report

- A previous loop range flashes when the pointer is released after dragging a new range.
- The selected-track details sidebar and transport bar exhibit brief visual artifacts on pointer clicks and releases while playback is stopped, including button clicks.
- Opening the Pocket Strings VST3 editor briefly shows a black window before the original editor appears.
- The supplied `Playhead.clef` project has 15 instrument tracks and a saved loop range with looping off. It contains Glass Strings VST3 on Instrument 1 and Zebra2 CLAP on Instrument 2. Pocket Strings VST3 is installed separately and can be exercised on an unused track in a test copy.

## Agreed behavior

- Present a valid loop preview continuously from drag through release and session confirmation. Escape, invalid edits, and rejected session edits restore the last committed range. Keep the existing snapping and editing rules.
- Keep the selected-track details and transport bar visually stable through a loop edit and ordinary pointer clicks, including button press and release with playback stopped. Preserve their layout, controls, and status feedback.
- Present the original VST3 and CLAP editors without an intervening blank window. Keep the eframe window, worker isolation, and the existing editor controls and lifecycle. A failed open leaves the editor hidden and reports the failure through the existing path.

## Acceptance

- Draw, move, and resize a loop range. Observe the release frame and the update to the committed range. Verify continuity with audio disabled and enabled while stopped, and verify Escape and a rejected edit restore the committed range.
- Use a copy of `Playhead.clef` to observe selected-track details and transport at rest during pointer press and release, both on a button and where a click sends no session action. Repeat during a loop edit. Record the triggering action and whether any flash or shift remains.
- On macOS, open, close, and reopen Pocket Strings VST3. Compare the first open after worker startup with subsequent opens. Use Glass Strings VST3 and Zebra2 CLAP from the test project as controls for the shared lifecycle. Verify that a failed editor open surfaces the error without revealing an empty editor window.
- Record automated state or lifecycle coverage and visual observations in this specification.

## Evidence Archive

See [T25 history and verification](../evidence/T25-ui-flicker.md) for progress,
commands, results, failures and verification limits.
