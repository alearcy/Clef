# T14 — History and Verification

Historical record from [T14-audio-recording.md](../specs/T14-audio-recording.md), archived by P02 on 2026-11-29.
Read the specification for current requirements, decisions and status; earlier checkpoints may be superseded.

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
  - Rename Project in the File menu is its own record: [T47](../specs/T47-rename-project.md).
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
