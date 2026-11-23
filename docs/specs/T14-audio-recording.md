# T14 — Audio Tracks and Recording

- **Status** — Done 2026-11-23. Implemented 2026-11-22 (phases 1–7); the user's checks 1–8
  passed on 2026-11-23 after the fixes recorded in [Progress](#progress). Specification and
  written UI proposal approved by the user on 2026-11-22 (interview and Q1–Q6 the same day).
- **Priority** — P1.
- **Updated** — 2026-11-23
- **Task** — [T14](../../TASKS.md)
- **Roadmap** — [Post-T03 backlog](../planning/post-T03-backlog.md)
- **Depends on** — T05 timeline; T06 MIDI recording (transport, arm, count-in); T11 mixer;
  T41 project format (bit depth); T45 track-creation gestures; T46 docked rows.
- **UI proposal** — [T14-audio-recording.html](../UI/proposals/T14-audio-recording.html)
  (approved 2026-11-22)
- **Followed by** — T27 (comping and take lanes), T29 (ARA), T13 (export).

## Goal

Add audio tracks and audio recording: choose an input, monitor it, record to disk inside the
project, import existing audio files, draw waveforms, and keep media references safe across
save, reopen, missing files and relink. This task fixes where Clef keeps audio media.

## Interview decisions (2026-11-22)

- **Media storage (user):** the project becomes a **macOS package**: `Name.clef` is a folder
  that holds the project state and its media. Existing single-file projects open as today and
  are converted to a package on their first save (the old file is replaced).
- **Format (user):** recordings use the project's existing bit depth (T41 `ProjectFormat::bits`:
  16-bit, 24-bit or 32-bit float; default 24-bit), WAV, at the device sample rate. The transport
  readout becomes `<rate> kHz · <bits>-bit`.
- **Scope (user):** complete first delivery: audio tracks, input, arm, monitor, recording,
  waveform, import, missing media and relink, **punch in/out**, and **count-in in bars**.
- **Channels (user):** each audio track is mono or stereo, chosen at creation and changeable;
  a mono input is one device channel, a stereo input a channel pair.
- **Monitoring (user):** a per-track Monitor control with Off / On / Auto. Auto monitors while
  the track is armed and the transport is stopped, and while it records. Monitored input passes
  through the track's inserts and fader.
- **Count-in (user):** a pre-roll of 0, 1 or 2 bars before the record start, with the click,
  set from the transport.
- **Punch (user):** a Punch range in the locator band and a Punch toggle in the transport. With
  punch on, only the audio between punch in and punch out is written; nothing outside it is
  kept.
- **Overlap (user):** a new recording over an existing audio part becomes a new part on top;
  the covered piece of the older part becomes a muted part (D106) and stays in the project and
  the package, ready for T27.
- **Import (user):** WAV, AIFF, FLAC and MP3. Decoding uses **symphonia** (pure Rust,
  MPL-2.0). A file at another sample rate is converted at import with **rubato** (pure Rust,
  MIT). Decoding and conversion run off the callback.
- **Missing media (user):** the project opens; parts whose file is missing are marked and
  silent; a notice lists the missing files with Locate… to relink each one, and a relinked file
  is copied into the package.
- **Disk failure (user):** a write error or a full disk stops the recording; everything written
  up to the error becomes a valid part, and the user is told why it stopped. There is no length
  limit other than free disk space.
- **Waveform cache (user):** min/max peaks live in the package (`Peaks/`), are rebuildable, and
  are built in the background; a missing or stale cache leaves the waveform pending while
  playback and loading go on.
- **Creation gesture (user, T45 R3):** Cmd-double-click in the empty space below the arrangement
  tracks adds one audio track.

## Requirements

### Project package

R1. **Layout.** A saved project is a folder `Name.clef/` containing `Project` (today's binary
    project state, schema bumped), `Audio/` (media referenced by the project) and `Peaks/`
    (derived waveform cache). The app opens both a package and a legacy single `.clef` file.
R2. **Conversion.** Saving a project opened from a single file writes a package at the same path
    and replaces the file only after the package is complete; a failure leaves the original
    file untouched.
R3. **Atomic state.** The `Project` file is written atomically (temporary file and rename inside
    the package). Media files are immutable once committed: saving never rewrites them.
R4. **Save As.** Save As writes a new package and copies the referenced media into it.
R5. **Recovery.** Autosave and recovery (T04 `session/recovery.rs`) work with packages and never
    duplicate media; recovery state references the package's `Audio/` files.
R6. **Finder.** Finder shows `Name.clef` as a single document once the app bundle declares the
    document type as a package (T23 packaging). Until then a development build sees a folder;
    the open panel still accepts the package as one item.

### Media identity

R7. **References.** The project references each media file by a stable media ID and its path
    relative to the package. Recorded files are named `<track name> <NN>.wav`, unique inside
    `Audio/`; imported files keep their base name with a numeric suffix on collision.
R8. **No partial file published as complete.** A recording writes to a temporary file in
    `Audio/` and is renamed and referenced only when it is finalised (valid header and length).
    A temporary file left by a crash is never referenced silently: on the next open a notice
    reports the interrupted recording and offers Recover (finalise the readable audio and add
    it as a part at its original position and track, one undo step) or Discard (delete the
    file) (Q3). The temporary file carries the track, start position and format needed for
    this.
R9. **Unreferenced media.** Media no longer referenced (removed parts, undone recordings) stay
    in `Audio/` so undo can restore them. Cleanup is out of scope.

### Audio tracks

R10. **Kind.** A new track kind, Audio, beside Instrument and Bus, with channel format mono or
     stereo, an input (none, one device channel, or a channel pair), Monitor (Off/On/Auto),
     arm, inserts, sends, output, Mute, Solo, fader and pan as other channels (T11/T15).
R11. **Creation.** New Tracks offers Audio (count, mono/stereo); Cmd-double-click below the
     tracks adds one audio track in mono (Q1), selected as in T45.
R12. **Arm.** Audio tracks arm independently, any number at once (D106); a MIDI arm still
     replaces only the previous MIDI arm.
R13. **Input availability.** An input that the current device does not provide shows the
     `A!` badge (track header doc) and records nothing; the track stays usable for playback.
R14. **Format change.** Changing mono/stereo keeps existing parts: a mono part plays to both
     sides of a stereo track; a stereo part on a mono track is summed to mono, (L+R)/2 (Q2).

### Monitoring

R15. **Modes.** Off: no input reaches the track. On: input always reaches the track. Auto:
     input reaches the track while it is armed and the transport is stopped or recording, and
     playback of its parts is heard otherwise.
R16. **Path.** Monitored input passes through the track's inserts, fader, pan, sends and output.
     The header and mixer show the monitor state (lit while monitoring).
R17. **Latency report.** The track or transport surface reports the round-trip latency the
     monitored signal has (device input + output buffer and plugin latency) in milliseconds.

### Recording

R18. **Start.** Record with at least one armed audio track and a ready device starts capture on
     every armed audio track (and the armed MIDI track per T06) at the record start, after the
     count-in.
R19. **Count-in.** The transport offers count-in 0, 1 or 2 bars (replacing today's on/off; a
     legacy `true` reads as 1 bar). The click plays during the count-in using the current meter.
R20. **Punch.** The locator band gains the Punch range; the transport gains the Punch toggle.
     With punch on, playback starts at the record start and only the samples inside punch in to
     punch out are written; outside it the track plays its existing parts (and monitors per
     Auto rules). Punch combined with loop recording is out of scope: with both on, Record
     follows punch and plays linearly.
R20a. **Loop recording (Q4).** With loop on and punch off, recording continues across loop
     wraps into one continuous file. Each pass becomes an audio part over the loop range that
     references its stretch of the file; the last pass is on top and the earlier passes are
     muted parts (D106), kept for T27. The recording region draws the current pass (D106). One
     undo step removes all passes of the take. A pass stopped before the loop end becomes a
     part up to the stop position.
R21. **Alignment.** Recorded samples are placed at their musical position compensated by the
     device's reported input latency, so a recorded click lines up with the grid within one
     sample of the reported latency.
R22. **Overlap.** The finished recording is a new audio part on top; covered pieces of older
     parts become muted parts (D106), not deleted. One undo step removes the new part and
     restores the older parts.
R23. **Stop and failure.** Stop finalises every take. A write error or full disk stops capture
     on all tracks, finalises what was written, commits those parts, and shows a notice with
     the reason. Device loss during capture behaves the same.
R24. **Realtime path.** The callback copies input into preallocated bounded ring buffers; a
     writer thread drains them to disk. If a writer falls behind and a buffer overruns, the
     take stops as in R23 with an overrun reason; the callback never blocks, allocates or does
     I/O.

### Playback

R25. **Streaming.** Audio parts play from disk through background readers that prefetch into
     bounded buffers ahead of the playhead; seeks and loop wraps request new reads. A late read
     produces silence for that part and is counted, never a stall of the callback.
R26. **Sample rate at playback (Q5).** Media at a rate other than the device rate is not
     resampled in real time: those parts are marked unavailable and silent, and a notice
     offers to change the device rate or to convert the project's media to the device rate.
     Conversion runs offline in the background with rubato, writes new files into `Audio/`,
     repoints the references in one undo step, and keeps the originals (R9). New recordings
     use the device rate.

### Part editing

R26a. **Part grammar (Q6).** Audio parts use the T09 part grammar that does not change media:
     move, trim either edge, split, duplicate, copy/paste, delete and Mute Part, each one undo
     step and non-destructive (the file is unchanged; a part is a window into its file, and a
     trim cannot extend past the file). Fades and crossfades (D70) stay out of scope.

### Import

R27. **Sources.** Import… and drag-and-drop of WAV, AIFF, FLAC and MP3 onto an audio track or
     the empty space below the tracks (new audio track matching the file's channel count, mono
     or stereo; more than two channels is refused with a message).
R28. **Conversion.** Every import is decoded with symphonia and written as WAV into `Audio/` at
     the project bit depth and the device sample rate, converted with rubato when the rates
     differ. The import runs in the background with progress; the part appears when its file
     is complete. A failed import adds nothing.

### Waveforms

R29. **Peaks.** Per-channel min/max peaks at several resolutions, built in the background from
     the media and stored in `Peaks/`, keyed by media ID and a content signature; the display
     picks the resolution for the zoom. A missing or stale cache is rebuilt; meanwhile the part
     draws as pending.
R30. **Display.** Waveforms, the live recording region and muted parts follow the arrangement
     doc (D106, waveform zoom).

### Missing media

R31. **Open.** Opening a project with missing files succeeds; their parts draw as missing and
     play silence. A notice lists the missing files with Locate… per file.
R32. **Relink.** Locate… accepts a file with the same channel count and length; it is copied
     into `Audio/` (converted per R28 if needed) and the parts that reference it play again.
     A mismatched file is refused with the reason.

### Transport readout

R33. The sample-rate readout becomes `<rate> kHz · <bits>-bit` (T41 carry-over).

## Out of scope

Comping and take lanes (T27); warp and time-stretch; ARA (T29); fades and crossfades (D70) and
any content editing beyond R26a; punch combined with loop recording; real-time sample-rate
conversion; cloud media; media cleanup; formats with more than two channels.

## Open questions — resolved 2026-11-22 (user)

- **Q1** — A gesture-created audio track is mono (R11).
- **Q2** — A stereo part on a mono track is summed to mono (R14).
- **Q3** — An interrupted recording found on open is offered for Recover or Discard (R8).
- **Q4** — Loop recording is in scope: one file, one part per pass, the last on top (R20a).
- **Q5** — Rate mismatch marks parts unavailable with a notice offering offline conversion
  (R26).
- **Q6** — Audio parts use the non-destructive T09 part grammar, without fades (R26a).

## UI proposal

Status: written and **approved by the user on 2026-11-22**. Mockup:
[T14-audio-recording.html](../UI/proposals/T14-audio-recording.html) (seven states, switch at the
top). It composes existing primitives only; the one new visual is the Monitor Auto state (U3).

### Already designed — reused as written

| Surface | Source |
| --- | --- |
| Audio part, waveform, stereo seam, waveform zoom | [arrangement](../UI/views/arrangement.md#audio-parts-d05) D05 |
| Missing part ("· Not found", "Plays silence · Relink Missing Audio…") | arrangement D05 |
| File drop ghosts, pending import, import call-out, refused-files call-out | arrangement D05 |
| Missing audio on open (notice box: FILE, PARTS, LAST LOCATION; Later / Relink…) | arrangement D05, [notice box](../UI/components/notice-box.md) |
| Recording region, muted part, "N muted below" | [arrangement](../UI/views/arrangement.md#audio-recording-and-muted-parts-d106) D106 |
| Recording stopped by the disk (stopped form) | notice box D106 |
| Audio arm, kind glyph `trackAudio`, `A!` badge, header columns | [track header](../UI/views/track-header.md) D100/D106 |
| Punch row in the locator band (`danger` 60 % on / 25 % off) | [timeline rulers](../UI/views/timeline-rulers.md) D90 |
| Sample rate and bit depth readout (R33) | [transport bar](../UI/views/transport-bar.md#clef-t41-round-3) — already implemented by T41 |

**Relink (reconciles R31–R32 with D05):** the notice's primary Relink… walks the missing files
one at a time in the open panel (its title names the file); a part's menu offers Relink Missing
Audio… for its own file. Later closes the notice; the status row keeps its one-line form.

### New or changed surfaces

**U1 — Audio track header.**

```text
header row (audio)
  stripe · trackAudio glyph · name                 [arm] [monitor] [M] [S] | meter
  detail line (rows ≥ 44): "In 1 · Mono" | "In 1–2 · Stereo" | "No input"
```

The monitor column sits between arm and Mute (T41 carry-over), only when any track is an audio
track; MIDI headers leave it empty. Arm follows D106 (independent audio arms).

**U2 — Audio channel inspector (left column, TRACK block).**

```text
TRACK
  name
  AUDIO INPUT
    Input     [ In 1–2 ▾ ]              menu button: No input, mono channels, stereo pairs
    Format    ( Mono | Stereo )         segmented control
    Monitor   ( Off | Auto | On )       segmented control
    "Monitor latency 7.4 ms"            secondary caption (device in + out + plugins)
```

The input menu lists only inputs matching the format (mono: `In 1` … `In n`; stereo: `In 1–2`,
`In 3–4`, …); an unavailable saved input shows its name with " · Unavailable" in `danger`.
Changing Format keeps the input if a match exists, else selects the first. The latency caption is
hidden while audio is off. The same Input, Format and Monitor commands are in the track context
menu (Input section: Audio Input ▸, Format ▸; Play and Record: Audio Monitoring ▸ Off/Auto/On).

**U3 — Monitor control states.** The speaker [track state button](../UI/components/track-state-button.md):
Off `secondary`; On `accent`; **Auto** the speaker with a small `A` at its lower right, `secondary`
while not monitoring and `accent` while Auto is monitoring (armed and stopped, or recording).
Click toggles Off ↔ On (from Auto it goes to Off); Auto is chosen in the inspector or the menu.
The tooltip names the mode and whether it is monitoring now.

**U4 — Transport: count-in and Punch.**

```text
… Record · REC Merge ▾ · Punch · Loop · Metronome · [Count-in 2 Bars ▾] · BPM …
```

The "1 Bar" toggle becomes a [menu button](../UI/components/menu-button.md): `Count-in Off`,
`1 Bar`, `2 Bars`; it reads "No Count-in" in `secondary` when off and the bar count in `text`
otherwise. Punch is a new tool-button glyph (`punch`: a bracket pair around a dot) lit `danger`
while on, placed before Loop; Record keeps its lamp. Below 860 points both move to Transport
Settings, as Metronome and count-in do today. Punch In / Punch Out / Set Punch to Selection are
registry commands; the Punch row in the locator band is dragged like the Loop row.

**U5 — New Tracks… with Audio.**

```text
New Tracks
  Kind     ( Instrument | Audio | Bus )
  Count    [ 1 ]
  Name     [ Audio ]
  Audio:   Format ( Mono | Stereo )   Input [ Next free ▾ ]
                                   Cancel   [ Add Tracks ↩ ]
```

"Next free" assigns consecutive unused inputs to the new tracks (In 1, In 2, … or In 1–2, In 3–4,
…), then No input. Cmd-double-click below the tracks adds one mono audio track with the next
free input (R11).

**U6 — Interrupted recording (R8).** The notice box, columns TRACK · FILE · LENGTH, heading
"A recording was interrupted", body "Clef found audio from a recording that did not finish.
Recover adds it as a part where it was recorded; Discard deletes it.", secondary Discard,
primary Recover ↩. Escape or Later-style dismissal keeps the file and asks again on next open.

**U7 — Sample-rate mismatch (R26).** The notice box, columns FILE · RATE · PARTS, heading
"N audio files do not match 48 kHz", body "These parts play silence at the device rate. Convert
copies them at 48 kHz; the originals stay in the project.", secondary Later, primary
Convert ↩. Unavailable parts draw as the D05 missing part with " · 44.1 kHz" instead of
" · Not found" and the second line "Plays silence · Convert Audio…". Conversion progress uses the
import call-out (D05 `ImportProgressView`) titled "Converting audio", with Cancel (Escape)
keeping the files already converted.

**U8 — Import refusal reasons.** The refused-files call-out reasons for T14: "More than two
channels", "Unsupported format", "Could not read the file", "Not enough disk space".

### Out of scope for this proposal

The audio editor (lower panel), fades and crossfades (D70), take lanes and comping (T27), the
Browser Audio panel, input groups (Configure Audio Input Groups…), Capture MIDI.

### Acceptance (UI)

Gallery cases and goldens for U3 (four monitor states), U4 (count-in menu, Punch on/off), the
audio header (U1) and the inspector block (U2); surface snapshots at 1024 and 760 points for:
session with audio tracks, recording with punch, New Tracks Audio, and the U6/U7 notices.

## Phase 5 decisions (2026-11-22)

- **Input device (user):** the input device is chosen from a list in Audio/MIDI Settings, beside
  the output device, global with the per-project override that the output already has (T39).
  The list starts with "Same as output". Any input device may be paired with any output device
  (for example an Audient interface in and the Mac mini's output).
- **Clock drift (user):** when input and output are different devices, Clef aligns their
  clocks automatically with a rubato asynchronous resampler that follows the measured drift,
  off the device callbacks; this adds a few milliseconds to that path only. The same device
  needs no correction.
- **Monitoring latency (user, hybrid):** an audio track with no inserts monitors on a
  low-latency path inside the output callback (device buffers only); a track with inserts
  monitors through its inserts on the render-ahead path, with the higher latency shown in the
  inspector (R17).

## Implementation plan (2026-11-22)

T14 lands in phases; each phase is verified before the next starts and records its evidence
under [Progress](#progress).

| Phase | Scope | Requirements |
| --- | --- | --- |
| 1 | Project package: read both forms, save as package, convert legacy files, picker, recents, recovery checkpoints stay single state files | R1–R6 |
| 2 | Media model: Audio track kind, media table, audio parts, schema bump, Save As copies media, missing detection | R7, R9–R11, R14, R31 (model) |
| 3 | Engine playback: disk streaming readers, audio parts in the mix, mono/stereo, unavailable rate | R25, R26 |
| 4 | Import (symphonia, rubato), peaks cache, waveform drawing, refusal reasons | R27–R30, U8 |
| 5a | Input device list and capture (`audio-io`), drift correction, low-latency monitoring path | R13, R15–R16 |
| 5b | Monitoring through inserts, latency readout, audio header and inspector | R12, R16–R17, U1–U3 |
| 6 | Recording: capture and writer, count-in bars, punch, loop recording, overlap, failure, interrupted-recording recovery | R8, R18–R24, R20a, U4, U6 |
| 7 | Audio part grammar, relink, rate conversion, New Tracks Audio and the gesture, docs and snapshots | R26a, R32, U5, U7 |

## Progress

- 2026-11-22 — Specification and UI proposal approved. Phase 1 started.
- 2026-11-22 — **Phase 1 (project package) implemented.**
  - `clef_model::project`: `Project::save_package` (new package, in-place state replace, legacy
    file conversion through a staging package swapped in only when complete), `state_path`,
    `is_package`, and `Project::read` for both forms. `Project::save` stays the single-file
    writer, used by recovery checkpoints (R5: checkpoints never copy media) and by the view
    save on leave, which rewrites the state where it is and never converts.
  - `clef_session`: Save writes packages; Open, the save lock, the file stamp, recents probe
    and read-only checks address the state file inside a package.
  - UI: the file picker lists `*.clef` packages as one item ([window](../UI/views/window.md#clef-t14-project-packages)).
  - Not yet covered: R4 media copy on Save As (lands with the media model in phase 2); R6
    Finder package display waits for the T23 app bundle declaration.
  - Evidence (automated): `package_saves_new_replaces_state_and_converts_a_single_file`,
    `refused_save_keeps_the_single_file` (model);
    `save_writes_a_package_and_converts_an_opened_single_file`, updated
    `external_changes_and_competing_save_locks_preserve_disk_and_dirty_state` (session).
    `cargo test --locked`: 306 passed, 0 failed, 30 ignored; clippy `-D warnings` and
    `fmt --check` clean. The swap's rename-failure rollback is not exercised by a test (no
    fault injection); GUI open/save of a package not yet checked by hand.
- 2026-11-22 — **Phase 2 (media model) implemented.**
  - Schema version 9. `TrackKind::Audio(AudioTrack)` carries the channel format (mono/stereo),
    the first input channel (`None` is No input) and Monitor; an audio track holds no
    instrument, state or take lanes (validated). `Track::is_source` (instrument or audio)
    replaces `is_instrument` wherever the meaning is "a track that feeds buses and Master"
    (engine mixer, outputs and sends, arrangement rows, mixer strips); `is_instrument` is now
    strictly the Instrument kind (MIDI clips, instrument loads).
  - New `clef_model::audio`: the media table (`Media`: ID, file name in `Audio/`, channels,
    rate, frames) and per-track `AudioPart`s (media, start tick, offset and length in frames,
    muted, name; later parts on top). Validation: unique project-wide IDs below `next_id`,
    plain unique file names, 1–2 channels, parts inside their file and on audio tracks only.
  - `save_package(path, replace, media_from)` copies the referenced media present in the open
    package when saving elsewhere (R4); missing files stay missing.
  - Session: New Tracks accepts the Audio kind ("Audio n" names); instrument loads are refused
    on non-instrument tracks; removing an audio track keeps its parts in the undo slot;
    `missing_media` lists media absent from the package after open, recovery and save (R31).
  - Decision: a new audio track's Monitor defaults to Auto.
  - Not yet covered: audio tracks show the instrument header and menu until phase 5; R7 file
    naming is applied where files are created (phases 4 and 6).
  - Evidence (automated): `audio_tracks_and_parts_round_trip_and_audio_tracks_hold_no_instrument`,
    `save_as_copies_the_referenced_media_from_the_open_package`, `audio::tests` (3) (model);
    `audio_tracks_are_sources_without_instruments_and_removal_undoes_their_parts`,
    `save_as_copies_media_and_open_reports_missing_files` (session). `cargo test --locked`:
    313 passed, 0 failed, 30 ignored; clippy `-D warnings` and `fmt --check` clean.
- 2026-11-22 — **Phase 3 (disk playback) implemented.**
  - New `clef_engine::disk`. Each audio track's unmuted parts are painted in order onto the
    song's sample timeline (a later part covers what is under it, even when it plays silence;
    muted parts play nothing) into a flat plan, prepared off the audio threads at the engine
    rate and swapped in by revision (`Plans`). A reader thread per track renders the plan for
    the device positions its broker will ask for, using the published transport projection
    (loops and seeks included), up to 256 blocks (about 0.7 s at 48 kHz) ahead through a
    bounded `rtrb` ring, decoding WAV with `hound` (already a dependency) through a 16 384-frame
    window per file. Mono tracks sum to (L+R)/2 on both sides; mono files play on both sides of
    stereo tracks (R14).
  - `Engine::attach_audio` / `detach_audio`: an audio track is a broker like an instrument
    track, sharing the slot claim (`Engine::claim`, extracted from `attach`), insert chain,
    trim, latency alignment and packet queue; its source has no latency of its own. The broker
    never waits on the reader: a block not ready plays silence and counts in
    `TrackStats::disk_late` (R25). `Engine::set_audio` publishes the plans; the callback's
    transport hold now also counts audio plans. The device callback is otherwise unchanged.
  - Session: `apply` syncs the audio tracks after every action (brokers attached or detached
    while audio runs, plans republished; an unchanged plan keeps its revision), and audio start
    syncs them too; stop detaches them before the engine goes away. Media missing from the
    package (R31) or at another rate than the device (`unavailable_media`, R26) resolve to no
    file and play silence. `hound` added as a session dev-dependency (lockfile edge only).
  - Not yet covered: a seek or Play starts the reader at that point, so the first block after
    it may be late (one observed); the R26 notice and conversion are phase 7.
  - Evidence (automated): `disk::tests` — `later_parts_cover_earlier_ones_and_muted_parts_play_nothing`,
    `an_unavailable_part_still_covers_what_is_under_it`,
    `the_reader_streams_file_frames_at_the_projected_song_position` (real WAV through the
    reader thread and ring). `cargo test --locked`: 316 passed, 0 failed, 31 ignored; clippy
    `-D warnings` and `fmt --check` clean.
  - Evidence (hardware, this Mac's default output): `native_t14_audio_track_plays_its_part_from_disk`
    (ignored by default; run with `--ignored`) — a stereo 24-bit WAV at 0.5 full scale in a
    saved package plays on Play with track peak 0.5 and 1 late block. Not listened to by a
    person yet.
- 2026-11-22 — Phases 1–3 committed (`92ebd99`). Phase 4 split into 4a (import and peaks
  back end) and 4b (arrangement drawing, Import… and drops, progress and refusal call-outs).
- 2026-11-22 — **Phase 4a (import and peaks back end) implemented.**
  - Dependencies agreed in the interview, pinned: `symphonia =0.6.1` (MPL-2.0; features wav,
    aiff, pcm, flac, mp3 only) and `rubato =5.1.0` (MIT/Apache-2.0; FFT resampler), both in
    `clef-engine`, used on background threads only.
  - New `clef_engine::media`: `import` decodes the whole file, converts its rate with rubato's
    synchronous `Fft::process_all` when it differs from the device rate, and writes a WAV at
    the project bit depth through a hidden temporary sibling renamed into place only when
    complete (R28). Refusals carry the U8 reasons ("More than two channels", "Unsupported
    format", "Could not read the file", "Not enough disk space"). `Peaks`: per-channel min/max at
    256, 4 096 and 65 536-frame blocks, stored as `Peaks/<file>.peaks` with a signature of the
    media (length and modification time); a stale or damaged cache reads as absent (R29).
  - Session: `Action::ImportAudio { files, track, at }` and `CancelImport`. File names follow
    R7 (base name, numeric suffix on collision with the media table or the folder). The import
    runs on a background thread with per-file progress in `view.import`; when it finishes, the
    first file goes onto the target audio track and the others onto new audio tracks below it
    (mono or stereo from the file), all as one undo step (`Edit::Audio`, which also carries the
    tracks it added); `view.import_report` lists imported and refused files.
  - Decision (user, 2026-11-22): importing into a project that is not yet a package (never
    saved, or a single file from an earlier build) asks to save first. The UI shows the notice
    box question form, "Save the project to import audio?" with Cancel and Save As… (Save… for
    a single-file project, which converts it); once the save succeeds the import continues.
    The session itself still refuses an import without a package.
  - Known limits: the whole file is decoded and converted in memory (a 10-minute stereo file
    at 48 kHz holds about 230 MB while it imports); MP3 decoding is enabled but not tested with
    a real file (macOS has no MP3 encoder to make a fixture).
  - Evidence (automated): `media::tests` — 44.1 kHz stereo → 48 kHz 24-bit with peaks, refusal
    reasons with nothing published, peaks round trip and stale signature, and AIFF and FLAC
    files made by `/usr/bin/afconvert` decoding to the expected length;
    `import_converts_onto_a_new_audio_track_reports_refusals_and_undoes_in_one_step` (session).
    `cargo test --locked`: 321 passed, 0 failed, 31 ignored; clippy `-D warnings` and
    `fmt --check` clean.
- 2026-11-22 — **Phase 4b (arrangement drawing and import UI) implemented.**
  - `Viewport::audio_parts` draws audio parts (waveform from peaks, pending, missing, unavailable
    rate, muted; D05/D106); `Icon::Warning` and `Icon::Muted` added. Peaks load off the UI
    thread (`ui::waveforms`, through `clef_session::load_peaks`, which rebuilds and stores a
    stale or missing cache). `Timeline::tick_at_nanos` and `tick_after_frames` place a part's
    end on the tempo map.
  - Import Audio… (Track menu), file drops onto the window, the save question for projects that
    are not packages (continues after the save through `pending_after_save`), the "Importing
    Audio" progress window after 0.5 s with Cancel Import, and the refused-files notice.
  - Audio rows no longer take MIDI clip gestures: their lanes draw parts only until phase 7.
  - Not yet: part selection and editing (phase 7), the "N muted below" badge, drop ghosts and
    lane highlight while files are dragged, the import call-out anchored to the timeline (a tool
    window stands in), audio track headers (phase 5). Waveform columns convert ticks through
    `Timeline::nanos`, which walks the tempo map per column; T19 owns any caching.
  - Evidence (GUI render): gallery stage `t14`, case `audio-parts`, at 1024 and 760 points
    (`docs/UI/snapshots/egui/t14-audio-parts-*.png`), checked by eye: waveform on a stereo part,
    missing and 44.1 kHz parts in the D05 form. Accessibility names pass the gallery's unnamed
    node check.
  - Evidence (automated): `import_picker_lists_audio_files_and_an_unsaved_project_asks_to_save_first`
    (UI). `cargo test --locked`: 322 passed, 0 failed, 31 ignored; clippy `-D warnings` and
    `fmt --check` clean. Not yet exercised by hand in the running app.
- 2026-11-22 — Phase 4 committed (`060388a`).
- 2026-11-22 — **Phase 5a (input device, capture, low-latency monitoring) implemented.**
  - `AudioSettings.input` (empty is "Same as output"), chosen in Audio/MIDI Settings from the
    input devices `clef_audio_io::Devices::inputs` lists (name and input channel count), global
    or per project like the output. `audio-io` gains `input_by_id`, `input_channels` and
    `input_stream`.
  - New `clef_engine::input`: the input callback pushes interleaved samples into a bounded ring
    (overruns counted, no allocation). The same device feeds the output callback's ring
    directly; a separate device goes through a worker that resamples with rubato's `Async` sinc
    resampler (64-tap, 128-frame chunks) and nudges the ratio (at most ±0.5 %) to hold the
    output-side ring at twice the output buffer. `LiveInput::take` reads one callback's frames
    (zero-filled and counted when late; a ring grown past twice its target drops the oldest
    audio).
  - Engine: `Configuration.input`; a capture failure leaves audio running and reports
    `input_error`. The output callback reads the input once per callback and adds the monitored
    input channel (or pair) to an audio track's samples before its fader, pan, sends and
    routing (`TrackStats.monitor`, set by `Engine::set_monitor`).
  - Session: `Action::SetAudioTrack` changes input, format and monitoring as one undo step each
    ("Change Audio Input", "Change Audio Format", "Change Audio Monitoring"). After every action
    the session sends each audio track's monitor state: Off never, On always, Auto while armed
    and stopped or recording; only tracks without inserts monitor (the low-latency half of the
    hybrid decision). `view.unavailable_inputs` lists tracks whose input the device lacks (R13).
  - Not yet: monitoring through inserts and the latency readout, arming audio tracks, the
    header and inspector controls (phase 5b). Until then audio tracks can only be configured
    through the session action.
  - Evidence (automated): `input::tests` (late input zero-filled, oversized ring trimmed),
    `audio_track_settings_change_as_one_undo_step_each`. `cargo test --locked`: 325 passed,
    0 failed, 33 ignored; clippy `-D warnings` and `fmt --check` clean.
  - Evidence (hardware): `native_t14_lists_input_devices` lists this Mac's inputs (Audient
    EVO16, 24 channels); `native_t14_captures_from_the_input_device` captures 2 s from the
    Audient with 0 underruns on the same-device path and on the drift-corrected path. The test
    drains with a sleep loop slower than real time, so the corrector sat at its 0.995 limit:
    drift correction against a real output clock is not yet verified, nor is monitoring by ear.
- 2026-11-22 — Phase 5a committed (`f574a45`).
- 2026-11-22 — **Phase 5b (monitoring through inserts, latency, arm, header and inspector)
  implemented.**
  - `input::History`: the recent input on the output clock (4 s), written by the capture (or
    the drift corrector) and read by any number of threads without locks; reads refuse frames
    not yet written or already overwritten. Phase 6's recording writer reads it too.
  - Audio brokers monitor through inserts (`TrackStats.monitor_inserts`): the input is read from
    the history at a fixed distance from the device position (re-anchored when a read fails),
    added before the inserts, trim and alignment delay (R16, hybrid decision).
    `Engine::monitor_latency` gives input age, output latency and buffer, plus the lead, two
    blocks and the graph latency through inserts (R17).
  - Session: `Action::ArmAudio` (independent audio arms, D106; pruned when tracks go away);
    Auto monitoring follows the audio arm; `view.monitoring` holds each monitoring track's
    latency in tenths of a millisecond; `view.input_channels`.
  - UI: audio header detail, monitor column and button, audio arm (U1, U3); the inspector's
    Audio Input block (U2). Docs: track header, channel strip.
  - Not yet: the channel strip shows the instrument Plugin slot for audio tracks; the track
    context menu still offers Choose Instrument (refused by the session); the latency readout
    updates on each action, not continuously.
  - Evidence (GUI render): gallery `t14/audio-parts` at 1024 and 760 points now shows an armed
    stereo track with Auto monitoring and its latency, a mono track monitoring On, and an
    unavailable input; checked by eye.
  - Evidence (automated): `history_reads_written_frames_and_refuses_unwritten_or_lapped_ones`,
    `audio_tracks_arm_independently_and_removal_disarms`. `cargo test --locked`: 327 passed,
    0 failed, 33 ignored; clippy `-D warnings` and `fmt --check` clean. Monitoring has not been
    listened to (neither path).
- 2026-11-22 — **Open items closed (user: "fix everything, then go on; my audio tests at the
  end of the task").**
  - Audio tracks: the channel strip has no Plugin slot (inserts start at the first effect) and
    neither the header menu nor the Instrument command offers Choose Instrument.
  - The monitor latency readout refreshes at the 1-second diagnostics cadence.
  - Drift correction against the real output, hardware test
    `native_t14_drift_correction_holds_a_separate_input_against_the_real_output`: this Mac's
    default output is the Audient EVO16, so the separate input was ZoomAudioDevice; the ratio
    settled from 0.99897 to 0.99981 over 5 s with 0 underruns; monitor latency 768 frames
    (16 ms) at 48 kHz / 256.
  - Package conversion rollback: `a_failed_swap_restores_the_single_file_and_leaves_no_leftovers`
    injects a failure at the final swap (a test-only failpoint) and proves the single file is
    restored with no staging package or legacy copy left.
  - MP3: `aiff_flac_and_mp3_fixtures_decode_like_the_wav` now also decodes an MP3 made by LAME
    (installed here; the case is skipped without it) to within one MP3 frame of the source.
  - Assigned elsewhere: the first late block after Play or a locate (phase 6); the "N muted
    below" badge, drop ghosts and lane highlight, and the import call-out anchored to the
    timeline (phase 7); whole-file import memory and per-column tempo mapping (T19); Finder
    package display (T23).
  - `cargo test --locked`: 328 passed, 0 failed, 34 ignored; clippy and fmt clean.
- 2026-11-22 — Phase 5 committed (`0bc1bbf`).
- 2026-11-22 — **Phase 6 (recording) implemented.**
  - Timeline: `count_in` is now bars (0–2; a legacy `true` reads as 1) and the click counts
    every bar, accenting each downbeat (R19); `punch` and `punch_range` (R20). Transport actions
    `SetCountIn`, `TogglePunch`, `SetPunchRange`.
  - New `clef_engine::take`: one writer thread per take reads the input history and writes one
    WAV per armed audio track at the project bit depth. Each input frame goes to the song
    position heard when it was captured: an offset from the output callback's anchor (rendered
    position, input frames written, device output latency) and the input's age (R21). Frames
    before the record window (count-in), outside the punch range, or after the stop are not
    written; loop recording keeps one file with one segment per pass (R20a). Files are written
    as `.recording-<track>-<nonce>.wav` beside a JSON sidecar (track, file, channels, rate,
    start) and renamed to "<track name> NN.wav" when finished (R7, R8). A full disk, a write
    error or an overrun stops the take with what was written (R23, R24).
  - Session: Record starts with MIDI and/or audio arms (`begin_transport_record` without a MIDI
    capture); an audio take needs a package, a running input and an available input on every
    armed track. The finished take becomes media and parts as one undo step ("Record Audio"):
    each part starts on the first tick at or after its first frame and skips the frames before
    it, so it plays exactly where it was recorded; covered pieces of older parts become muted
    parts (R22); earlier loop passes are muted under the last (R20a). A stopped take shows the
    D106 stopped notice (Track, File, Kept). Audio stopping mid-take (device loss) keeps what
    was written. Interrupted recordings are listed on open with Recover (repairs the WAV
    header for the readable frames and adds the part where it was recorded, or on a new audio
    track when its track is gone) or Discard (U6).
  - First block after Play: the disk broker now waits a bounded 3 ms for the first block of a
    new transport generation (it is a worker, never the device callback); the playback
    hardware test now reports 0 late blocks (was 1).
  - UI: Punch glyph and command, count-in menu, Punch row in the locator band (U4); the audio
    recording region (D106) from the first recorded frame to the playhead; the save question
    before recording audio; the stopped and interrupted notices. The second counter yields
    below 1040 points to keep the transport on one row; 129 gallery snapshots regenerated.
  - Not yet: the recording region draws no incoming waveform (D106 asks for one); the
    stopped notice's "Recording stopped at bar N" uses the last written frame.
  - Evidence (automated): `take::tests` (heard-position alignment with punch, loop passes,
    interrupted recovery with a repaired header), `audio_take::tests` (tick placement, muted
    cover), `count_in_reads_legacy_on_off_and_bars`,
    `count_in_bars_and_punch_change_the_timeline_and_reject_invalid_values`.
    `cargo test --locked`: 335 passed, 0 failed, 35 ignored; clippy and fmt clean.
  - Evidence (hardware): `native_t14_records_an_armed_audio_track_from_the_input` recorded 1.50 s
    from the Audient EVO16 into "Mic 01.wav" as one part at bar 1 with the "Record Audio" undo
    step. Alignment against a played click (R21) is part of the user's end-of-task checks.
- 2026-11-22 — Phase 6 committed (`1b44412`).
- 2026-11-22 — **Phase 7 (part editing, relink, conversion, New Tracks, polish) implemented.**
  - `clef_model::audio::PartEdit` (Move, Trim, Split, Duplicate, Paste, Delete, Mute, Rename),
    applied through a tick/frame `Grid`; moved and new parts go on top; a refused edit leaves
    the parts unchanged. Session `Action::EditAudioParts`, one undo step each.
  - R32 `Action::RelinkMedia`: the chosen file is decoded (converted to the media's rate when
    needed) into the missing file's name; another channel count or a length off by more than
    one frame is refused and nothing stays behind.
  - U7 `Action::ConvertMedia`: a background job (the import job, shared) writes each media at
    another rate as "<name> 48k.wav" (or the device rate), then repoints the media and scales
    its parts' offsets and lengths, as one undo step ("Convert Audio"); originals stay.
  - U5 `Action::AddAudioTracks` with Next free inputs; New Tracks offers Audio with Format and
    Input; Cmd-double-click adds one mono audio track (the T45 test now expects that).
  - UI: `audio_parts` (selection, drags with ghosts, trims, part menu, keys), Rename Part
    dialog, Relink picker mode (walks the missing files), missing-audio and rate notices,
    "Converting Audio" window, D106 "N muted below" badge (`Icon::Layers`), drop-target
    feedback, the import window anchored over the timeline, the live waveform in the recording
    region (the take writer publishes 256-frame peaks per track), and a status row that names
    audio recording. Drawing helpers live in `primitives::timeline`.
  - Gallery stage `t14` now has seven cases (parts, recording, New Tracks Audio, missing,
    rate, interrupted, stopped) at 1024 and 760 points, checked by eye; every control is named.
  - Not covered: drop ghosts as long as each dropped file (the outline, start bar and badge are
    drawn); renaming in place (a small Rename Part window is used); `nanos`-per-column waveform
    mapping and whole-file import memory stay with T19; Finder package display with T23.
  - Evidence (automated): `split_duplicate_move_mute_and_delete`,
    `trims_keep_the_file_in_place_and_refuse_to_pass_its_ends` (model);
    `audio_part_edits_are_one_undo_step_and_new_tracks_take_the_next_free_inputs`,
    `relink_accepts_a_matching_file_and_conversion_moves_media_to_the_device_rate` (session);
    `import_picker_lists_audio_files_and_an_unsaved_project_asks_to_save_first`,
    `t45_double_click_modifiers_choose_the_new_track_kind` (UI). `cargo test --locked`:
    339 passed, 0 failed, 35 ignored; clippy `-D warnings` and `fmt --check` clean.
  - Evidence (hardware, all `native_t14_*` rerun at the end): input list; capture 0 underruns
    on both paths; playback peak 0.5 with 0 late blocks; a 1.50 s recording from the Audient;
    drift ratio settling to 0.99999 against the real output with 0 underruns; monitor latency
    1 052 frames (21.9 ms) at 48 kHz / 256.

- User check feedback (2026-11-23), fixed:
  - Bug: Record stayed disabled after the save it had asked for. Saving takes its snapshot by
    stopping audio and did not restart it, so Record saw "Audio is off". Save now restarts
    audio when it was running (a failed restart is reported in the save message; a failed
    save leaves the restart to the automatic start). Applies to every save.
  - R4a (decision, user): Record with armed audio tracks no longer asks to save. An open
    project is saved in place (a single file becomes a package); an untitled one is saved as
    the next free `~/Music/Clef/Untitled N.clef` (folder created as needed); recording starts
    once the save succeeds. A read-only or recovered project, or crashed tracks needing
    consent, still go through the question or Save As. Import keeps its question.
  - Evidence (automated): `record_with_armed_audio_saves_without_asking_then_records` (UI);
    hardware `native_t14_records_an_armed_audio_track_from_the_input` now starts audio and arms
    before the first save, then records without restarting audio by hand (passed).
  - The model round-trip test now reads a local fixture's state file when the fixture was
    saved as a package. `cargo test --locked`: 340 passed, 0 failed, 35 ignored; clippy and
    fmt clean.

- User check feedback (2026-11-23, second round):
  - R20a (decision, user): while an audio take runs, each recorded track plays nothing where
    the take writes — from the record position on (from the loop start in loop recording), or
    across the punch range with Punch on. Count-in and the stretch before punch-in still play
    the old parts; other tracks play normally. Applies whatever the record mode. The track's
    disk plan carries the range (`TrackParts::silence`) and is republished when the take
    starts and when it is committed.
  - Rename Project in the File menu is its own record: [T47](T47-rename-project.md).
  - Evidence (automated): `a_running_recording_silences_the_parts_it_writes_over` (engine);
    hardware `native_t14_records_an_armed_audio_track_from_the_input` checks the recorded track
    and its silent range (passed). `cargo test --locked`: 342 passed, 0 failed, 35 ignored;
    clippy and fmt clean. Listening check pending (record over an existing part).

- R4a revised (user, 2026-11-23, third round): the automatic `~/Music/Clef/Untitled N.clef`
  save is withdrawn. An untitled project asks once (the save question, then Save As…) so the
  user picks its place; once it is a package Record never asks again. A saved single-file
  project is still converted in place without a question; read-only or recovered projects ask.
  Evidence: `record_with_armed_audio_asks_only_for_an_untitled_project` (UI); `cargo test
  --locked` 342 passed, 0 failed, 35 ignored (one rerun: the plugin-host timing test
  `outstanding_blocks_are_bounded_and_only_a_sustained_stall_fails` failed once under load and
  passed 3/3 alone and in the full rerun).

- Record modes (user, 2026-11-23, fourth round): audio keeps "new take on top, covered pieces
  muted below" in every mode; Merge, Replace and New take stay MIDI-only. To say so the
  transport chip is renamed **MIDI REC** and the menus, commands and edit-history labels say
  *MIDI Record Mode*; below 860 points the chip drops the mode name. Evidence:
  `record_controls_and_clips_fit_both_workspace_widths` now checks the widest mode (New take)
  at 760 and 1024 points; gallery snapshots regenerated at both widths; `cargo test --locked`
  342 passed, 0 failed, 35 ignored.

- Bug (user, 2026-11-23): with Punch on, the drawn recording region kept growing past
  punch-out although the take stops writing there. The region now ends at punch-out, as it
  starts at punch-in. Evidence: `the_recording_region_stops_at_punch_out` (session).

- Bug (user check 8, 2026-11-23): after a forced quit and Recover, the recovered project's
  audio parts drew no waveforms. The session resolved media from the saved path or, for a
  recovered copy, the package it came from (R5), but the arrangement derived the package from
  the saved path only, which a recovered copy does not have. Both now use one
  `Snapshot::media_package`. Evidence: `recovered_package_project_keeps_resolving_its_media`
  (session); `cargo test --locked` 346 passed, 0 failed, 35 ignored; clippy and fmt clean.
  User re-check of check 8 pending.

- Check 8, interrupted recording (user, 2026-11-23): a forced quit while recording into a just
  saved package left `.recording-*.wav` and its sidecar in `Audio/`; relaunching showed no
  project recovery (nothing unsaved, so no journal), and opening the project offered Recover,
  which added the take correctly (R8). GUI: passed.

- Bug (user check 7, 2026-11-23, after completion): Relink could not reach a renamed file
  inside the project, because the picker showed `*.clef` packages as single project items and
  hid them when looking for audio. The Import and Relink pickers now open packages as folders,
  and Relink starts in the package's `Audio/` folder with the missing file's name filled in.
  Evidence: `import_picker_lists_audio_files_and_an_unsaved_project_asks_to_save_first` now
  lists a package; `relink_opens_in_the_package_audio_folder` (UI); `cargo test --locked` 349
  passed, 0 failed, 35 ignored; clippy and fmt clean. Rate conversion (check 7) passed. GUI:
  the user confirmed the relink in the app (2026-11-23).

- Completion (user, 2026-11-23): after a forced quit with unsaved changes, Recover at launch
  shows the recovered copy's waveforms; scrolling a 4-minute imported part to its end no
  longer quits Clef. All user checks passed; T14 is done.

- Bug (user, 2026-11-23): with a 4-minute imported file, Fit Width ignored the audio part and
  the horizontal scroll stopped before the part's end; both measured the arrangement by its
  MIDI clips only. Both now use `Project::content_end`, which also covers audio parts.
  Evidence: `content_end_covers_audio_parts_past_the_last_clip` (model); `cargo test --locked`
  347 passed, 0 failed, 35 ignored; clippy and fmt clean. The time zoom floor of the arrangement
  and piano roll then moved from 8 to 1 point per quarter (user, 2026-11-23), so Fit Width
  shows about 13 minutes at 120 BPM on a 1600-point lane; saved views stay valid. Evidence:
  `fit_width_shows_a_four_minute_song_whole` (UI); `cargo test --locked` 348 passed, 0 failed,
  35 ignored. GUI: the user confirmed the zoom in the app (2026-11-23). Open: an unexpected quit after scrolling to the end left no crash report and did not
  reproduce headless (scrolling a 4-minute part to its end at every zoom draws in ~3 ms per
  frame), so a run from a terminal is needed to capture it.

## User checks at the end of the task

Agreed 2026-11-22: the user runs these by hand once the task is implemented.

1. **Monitoring by ear**: an audio track without inserts on Monitor On (low-latency path), then
   with an insert (through-inserts path); compare the latency shown in the inspector.
2. **Recording alignment (R21)**: record a click played from Clef back through the Audient's
   input; the recorded part's transients should sit on the grid.
3. **Punch and count-in**: record with Punch on and a 2-bar count-in; only the punch range is
   written and the count-in clicks two bars.
4. **Loop recording**: three passes over a loop; the last plays, the earlier ones are muted
   underneath ("N muted below").
5. **Separate input and output**: Audient in, Mac mini out (Audio/MIDI Settings → Audio input);
   record and play back a long take and listen for drift.
6. **Import and editing**: drop WAV/AIFF/FLAC/MP3 files, then move, trim, split, duplicate,
   copy/paste and mute parts; undo each step.
7. **Missing, relink and conversion**: rename a file in `Audio/`, reopen, relink it; switch the
   device to 44.1 kHz and convert.
8. **Crash recovery**: quit Clef forcibly while recording; reopen and Recover.

## Verification intent

- Automated: package save/open/convert/Save As round trips; atomic state write; media IDs and
  relative paths; missing and relinked files; deterministic capture through an offline device
  driver (known input → exact file contents and part position, including latency
  compensation); punch boundaries to the sample; count-in bars; overlap and undo; writer
  failure and overrun finalisation; import of each format and rate conversion; peaks rebuild
  and invalidation; realtime-safety checks on the callback path.
- GUI: recording region, monitor states, missing-media notice, import progress.
- Hardware/listening: real interface recording, monitoring latency, long take.

## Approval gate

Implementation starts after the user approves this specification and the written UI proposal.

## Carried over from T41 (2026-11-21)

- **Track Monitor control** — defined here (R15–R16), placed between arm and Mute in the
  header ([track header](../UI/views/track-header.md)).
- **Recording bit depth in the transport** — R33.
