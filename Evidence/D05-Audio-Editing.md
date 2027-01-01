# D05 — Audio editing · evidence

[Specification](../Specs/D05-Audio-Editing.md)

### Refinements: implementation and validation (2026-11-13)

- **Code:** `AudioFileList` (`Details` read with the caption, `detailLines()`, the panel in place of the path
  footer); `ProjectSession::waveformZoom`, `setWaveformZoom`, `waveformZoomStep` (`composerWaveformZoom`, saved
  and restored with the document view state); `ZoomScrollBars::setCorner`; `Arrangement` (the corner glyph,
  `showWaveformZoom`, `setWaveformZoom`, each channel area clipped while `AudioThumbnail::drawChannel` scales it);
  `WaveformZoomView` in `AudioImportViews.h`; four commands in `MainCommands.cpp` (`CommandChecks` counts 445).
- **Differences from board 4:** the converted-file note also shows for FLAC, which is converted too; the call-out's
  marks are ×1, ×2, ×4, ×8, ×16 at their real positions on the log scale (the board drew three).
- **Automated:** `rtk proxy cmake --build build-tracktion-matched -j8`; `rtk proxy ctest -j4` in
  `build-tracktion-matched`: 20/20 passed; `build-style-kit` 1/1.
  - `AudioEditingSession`: the steps ×1 … ×16, a value between steps, the clamps (×40, ×0.25, NaN), no undo step
    and no modified mark, saved as `composerWaveformZoom`, reopened at ×4, a document without the attribute opens
    at ×1.
  - `AudioEditingUI`: the glyph in the corner, its tooltip and state; command availability at ×1 and above; In,
    Out, Reset; the call-out's fader (live, log₂ travel, reset value), its readout, closing keeps the scale; the
    audio parts redraw larger and a missing part does not change. The details panel for a 24-bit WAV, a 32-bit
    float mono WAV, a 16-bit AIFF, another rate (the flag), a 6-channel WAV (the refusal), an AAC `.m4a` made by
    `afconvert` (compressed, the conversion note), a FLAC (24-bit, the note), a multi-selection's totals and the
    empty hint.
  - `AudioEditingPlayback`: the render at ×16 is sample-identical to the render at ×1.
- **Real-component snapshots:** `browser-audio-details.png`, `waveform-zoom.png`, `waveform-zoom-callout.png`
  compared with board 4.
- **App:** the Debug app built and launched with `open -n`; its process was verified. No gesture was driven by
  hand, and an MP3's details were not checked (no MP3 encoder on macOS; MP3 reads through the same Core Audio path
  as the AAC file).

## Implementation

- `Source/ProjectPackage.h`: package paths, `Audio/` references, the all-or-nothing save with migration,
  backup and rollback. `ProjectSession::save` writes through it; `open`, `openAsync`, the recent list, the
  startup chooser and the loading screen read `Project.xml` inside a package or a legacy flat file. The Edit's
  `filePathResolver` resolves `Audio/<file>` against the media root (the package, or the untitled folder).
- `Source/AudioMedia.*`: probing (unlisted, unreadable, empty and more-than-stereo files are refused with a
  reason) and the `ImportJob` thread: copy or 32-bit float WAV conversion under a hidden temporary name,
  renamed when complete; reuse by size and content hash (a converted WAV records its source's hash); cancel
  removes what the job wrote.
- `Source/ProjectSessionAudio.cpp`: audio part views, the left trim, import and relink (polled by the window,
  finished on the message thread as one undo step), missing media, the real-time lock, the Browser folders.
  `parts()` lists audio parts (`PartInfo::audio`, `missing`); `selectedParts()` keeps the MIDI ones for the
  editor and the MIDI functions, `selectedArrangementParts()` and `activeArrangementPart()` serve the
  arrangement's part actions. Move, resize, split, copy, paste, duplicate, delete and rename take audio parts.
- Window: `Arrangement` (waveforms through `juce::AudioThumbnail`, missing state, trims, Finder and Browser
  drops with ghosts, the pending import and its call-out), `AudioImportViews.h`, `AudioFileList` (Browser ›
  Audio), the kit `NoticeBox` (D88's box, moved into the kit for its second user), File menu, track menu and
  empty-space menu rows, Finder's open-document requests (`anotherInstanceStarted`), the exported UTI and
  document type in `Info.plist` (`LSTypeIsPackage`, conforming to `com.apple.package`).
- Commands (eight, registry with assignable keys, no defaults): Import Audio…, Relink Missing Audio…, Cancel
  audio import, Browser: Audio, Browser: Add audio folder…, Remove audio folder, Rescan audio folder, Show
  audio folder in Finder.

## Validation (2026-11-13)

- **Automated:** `rtk proxy cmake --build build-tracktion-matched -j8`; `rtk proxy ctest -j4` in
  `build-tracktion-matched`: 20/20 passed; `build-style-kit` 1/1.
  - `AudioEditingSession` (`ProjectSessionTests --audio-editing`, fails on any JUCE assertion): import into the
    untitled folder, the pending item, no save while importing, one undo step, redo; first save makes the
    package and removes the untitled folder; reopen; a moved package keeps its parts online; duplicate reuse
    and `Temp mix 2.wav`; refused files with reasons (6 channels, not audio), nothing importable fails at once;
    FLAC to 32-bit float WAV at its own rate, sample-exact; a new track named after the file; reuse of a
    conversion; three files onto a MIDI track land on new audio tracks below in order, one undo; cancel leaves
    nothing; left trim moves start and offset, stops at the file's start; the end stops at the file's end;
    split keeps file positions; move onto a MIDI track, refusal on an FX track (drop and move); copy/paste onto
    a MIDI track keeps length and offset; duplicate follows in time; rename; delete; time lock through the
    tempo track, the BPM field and a meter change, and their undo; missing files listed once with parts and
    tracks; relink finds the other file by name, reports the shorter one, copies into the project; paste into
    another project refused; a legacy flat file opens, saves as a package with `-legacy`, reopens identically;
    a save that cannot create the package leaves the legacy file untouched.
  - `AudioEditingUI` (`ProjectSessionTests --audio-editing-ui [folder]`): imports through the window onto each
    target; the audio part menu (Copy, Rename, Duplicate, Delete, Paste); double-click opens no editor;
    Cmd-D and Backspace act on the selected audio part; the left trim band, its preview, readout and one-step
    undo; Finder drop ghosts on a track at the snapped beat with new-track rows; leaving clears them; a drop
    on an FX track is refused with its reason; the pending import's call-out and Cancel; the refused-files
    call-out; command availability (Relink while missing, Cancel only while importing); the missing-audio
    notice rows and Escape; Browser › Audio rows, captions, tooltip, drag description, search, folder target,
    Return import onto the selected track, removing the folder touches no file.
  - `AudioEditingPlayback` (`TransportTests --audio-editing`, fails on any JUCE assertion): a split off the
    grid renders sample-identically to the whole part (noise, 32-bit float); a left trim leaves the rest of
    the audio sample-identical; a 44.1 kHz impulse plays at 0.5 s in a 48 kHz render and the part is 1.0 s
    long; an imported reference renders in sync with a MIDI note through an instrument; after halving the
    tempo the MIDI note moves with its beat and the audio impulse stays at its sample.
  - Updated for the package format: tests that read a saved document raw now read `Project.xml`
    (`ArticulationDirectionChecks`, `AutomationChecks`, `FileImportChecks`, `MasterTrackChecks`,
    `QuarantineChecks`, `RackPerformanceChecks`, `TrackCreationChecks`, `TrackHeightChecks`, `TrackKindChecks`,
    `TrackRoutingChecks`, `ProjectSessionTests`, `ChromeAndToolsChecks`); `CommandChecks` counts 441 actions;
    the File menu and the empty-space menu list the new rows; `parts()` counts audio parts.
- **Real-component snapshots** (`UI/Library/snapshots/`): `audio-parts.png`, `audio-trim.png`, `audio-drop.png`,
  `audio-import-progress.png`, `audio-refused.png`, `audio-missing-notice.png`, `browser-audio.png`, compared
  with boards 1–3; the differences are listed above.
- **App:** the Debug app built with the merged `Info.plist` (`LSTypeIsPackage` true, `com.apple.package`) and
  launched with `open -n`; its process was verified. No gesture was driven by hand.
- **Listening / hardware and hand-driven GUI (user, 2026-11-13):** "Ho già verificato, chiudi D05" — covering
  the reference in sync with MIDI parts, an audio part on a MIDI track beside the instrument, the package in
  Finder, the native Open and Save dialogs, Finder and Browser drags, and the MP3 and M4A paths.

## Risks

- Persistence change: reviewed in this session (atomic `Project.xml`, migration rollback, the set-aside package
  trashed only after success, saving refused during an import, the job's files kept only when it completes).
  A second, independent review is still advisable before release.
- Save As copies the whole `Audio/` folder on the message thread: a large project blocks the window while it
  copies.
- The native dialogs and Finder treat the package as one file only through the exported UTI, which macOS
  registers from the installed app: an unregistered build shows the package as a folder.
- Tracktion's relative-path heuristics are bypassed: references resolve only through the session's resolver.
- Untitled media lives in the system temporary folder until the first save; a crash before then loses it.

## 2026-12-23 — projects above 64 MB

- The 64 MB limit of `documentXml::read` (added 2026-11-12 with the import safety checks) applied to opening and recovery,
  not to saving. A 91 MB project saved, was marked clean and could not be opened again. `Examples/Audio.clefproject`
  (114 MB, mostly ARA archives) was in that state, its data intact.
- Projects now have their own limit, 1024 MB, checked when saving too; presets keep 64 MB.
- `--file-imports` saves, recovers and reopens a 70 MB project: PASS. By hand, on a copy of `Audio.clefproject`: opened
  in 2.9 s with 834 parts, saved in 0.51 s, reopened with the same parts. A project over 1024 MB was refused and the
  previous document kept.

## 2027-01-01 — a loop named "… 78bpm" played late

- Report (0.2.2): an imported 78 BPM percussion loop sat on the grid but played out of time; still so after the track
  was excluded from the global transposition.
- Cause: Tracktion reads a tempo from the file name (or loop metadata) of a file of 1–60 s lasting whole bars and sets
  `autoTempo` on the new part. The part then played a Signalsmith copy whose latency Tracktion does not remove.
- Measured at 48 kHz with an impulse at sample 96000 in `Loop_78bpm.wav`, project at 78 BPM: heard at 101760, 5760
  samples (120 ms) late. With the fix: 96000, one sample, at 78 and 60 BPM and after reopening a project saved with
  the earlier flags (`TransportTests --audio-editing`).
- Fix: the generated `tracktion_ClipOwner.cpp` no longer sets `autoTempo`/`autoPitch` on audio parts;
  `ProjectSession::lockAudioToTime` clears them in opened projects and loaded track presets.
- Listening in the reported project (2027-01-01): accepted by the composer ("ora è a tempo").
