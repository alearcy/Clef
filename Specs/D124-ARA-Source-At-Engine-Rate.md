# D124 — ARA parts read their audio at the engine's sample rate

Status: APPROVED 2026-12-12 ("Approvo"). Interviewed 2026-12-12. History: [Evidence/D124-ARA-Source-At-Engine-Rate.md](../Evidence/D124-ARA-Source-At-Engine-Rate.md).

Builds on [D87](D87-ARA-Support.md) and [D123](D123-ARA-Any-Plugin-Track-Slot.md); both stay true unless changed here.

## Why

RePitch resamples every source to the engine's rate inside `prepareToPlay`, on the message thread, and then crashes
in its own code (a project of 44.1 kHz files on a 48 kHz device: ~25 s of freeze, then `EXC_BAD_ACCESS`). With
sources already at the engine's rate it does not resample and does not crash.

## Behaviour

- When a part is set up in an ARA plugin (Edit with, the track slot, a part entering the slot, a project opening)
  and its audio file's sample rate differs from the engine's, Clef writes a copy of the file at the engine's rate
  and the part reads that copy for as long as it is in ARA. Same rate: nothing changes, no copy.
- The copy lives **inside the project**, in `Audio/`, named `<original name> <rate> Hz.wav`: 32-bit float WAV,
  same channels, the length in seconds of the original. It is kept like every other project audio file (saved,
  packaged, exported with the project).
- The copy goes into the project the original belongs to, also while that project is still opening over another one:
  never into the folder of the project it replaces.
- A plugin keeps the source it was given when an untitled project gets its first save; it goes on reading the same
  file inside the saved package.
- A plugin finds a part's edits by an ID made from its file's path. VocAlign loses a part whose ID changes, even when it is
  told the old one. So the IDs do not follow the project: its document keeps the folder it was in when they were first
  saved (`composerAraHome`, an absolute path) and they go on naming it after a first save, Save As, a move or a rename.
  A project saved before this keeps the IDs of the place it is in; one that has already moved is told the old IDs, as before.
- A source that cannot be read costs one wait of at most five seconds, not one per block the plugin asks for: some
  plugins (VocAlign) read the whole file on the message thread.
- The original stays the part's original: Remove ARA, Render ARA to audio and leaving the plugin go back to it
  as they do today (the same original reference the warp copies use). The part's name, position, length, stretch
  and gain do not change.
- A plugin throws a part's edits away when their source comes back at another rate. So a part remembers which file its
  plugin was given (`composerAraSourceRate`: the copy's rate, 0 for the original) and goes on reading that one, whatever
  the device's rate when the project opens. Remove ARA and entering a plugin again start afresh, at the device's rate.
- Projects saved before this was kept: the saved source ID says whether it was a copy; when the project moved since, the
  edits are taken as made on the original.
- RePitch is the exception, because it crashes on another rate: its parts always follow the engine, and a changed rate
  loses their edits.
- The copy is written on the message thread before the plugin opens, with a busy cursor; never on the audio
  thread. A file that cannot be converted (unreadable, no disk space) leaves the part out of ARA with the
  D87 notice and the reason; no crash, no half-written file (written to a temporary name, then renamed).
- The engine's rate is the open audio device's; with no device open (headless checks) nothing is converted.
- A part whose copy fails stays dormant (plays its original, D87 notice) with the reason "cannot read this file at
  <rate> Hz".
- A device that changes rate while the project is open is not followed live: the copies for the new rate are made
  the next time the project opens or the part is set up again, for parts without edits to keep.
- Melodyne and VocAlign handle other rates; a part new to them gets the copy too when the rates differ.

## Verification

- A file at 44.1 kHz on a 48 kHz engine enters ARA: the copy exists, is 48 kHz, has the original's duration, the
  part reads it; Remove ARA returns to the original; undo and redo keep both consistent; save and reopen.
- A file already at the engine's rate: no copy.
- A project opened over an untitled one at another rate: every copy made while it opens is in its own package and exists.
- After the first save of an untitled project a plugin's new reader finds the file in the package.
- Edits made on the original, and edits made on a copy, come back without a new analysis when the project opens at
  another device rate, also from an older document and from one that moved.
- A project that moved, one saved as another and an untitled one after its first save keep their parts' IDs and edits; a
  document without `composerAraHome` too keeps its edits.
- A failing conversion (read-only folder): the part stays out of ARA with a notice.
- Automated checks with Melodyne; RePitch checked by hand on the 44.1 kHz example project on a 48 kHz device: the
  project opens, no freeze, no crash.
