# E08 — Load test: history and evidence

- 2026-12-07: reprioritisation. The composer's sessions stay around 100 tracks, but Clef must scale to 500–1,000.
  Load test before the instrument host (D114), measured again after it. Fear stated: slow UI while editing and
  scrolling, endless loading; nothing slow observed today beyond the audio-part move and undo noted in `todo.txt`.
- 2026-12-07: interview. Reference machine: Mac mini M4 Pro, 24 GB, Audient EVO 16 at 48 kHz / 24 bit, buffer 256.
  Templates: one instance per track, mixed libraries and samplers (Kontakt, Spitfire, SINE, Opus). Proposals
  accepted: thresholds (no dropout in 10 minutes, 16 ms UI frames, open/save in seconds; usable at 1,000), a
  synthetic instrument with set CPU and memory at 100/250/500/1,000 tracks without disk streaming, the scenario
  list, a report with fixes as separate tasks, CI that prints and fails only on certain errors.
- 2026-12-07: spec approved ("Approvo").
- 2026-12-07: first local runs, RelWithDebInfo build (`build-release`), generated project, instrument 50 µs/block
  and 4 MB, `ProjectSessionTests --load-test <tracks> <seconds>`.
  - 100 tracks (30 s): build 26.5 s; save 0.17 s, checkpoint 0.18 s, open to playable 0.54 s, 950 MB.
    Audio blocks median 0.69 / p99 0.81 / max 1.97 ms, none over 5.33 ms; Tracktion CPU 13 %. MIDI recording while
    all play: 156 sent, 156 kept. Tab switch back to playing 0.41 s. UI paints, scroll, zoom, piano roll and mixer
    all under 16 ms. Slow: audio part move 0.36 s (window refresh), its undo 0.31 s model + 0.39 s refresh, track
    creation 0.33 s model + 0.10 s refresh, selecting a part on another track up to 0.33 s.
  - 250 tracks (60 s): build 360 s (parts 141 s, notes 212 s); save 0.45 s, checkpoint 0.42 s, open 1.1 s, 2.4 GB.
    Audio median 1.56 / p99 1.76 ms, none over budget; CPU 29 %; recording 157/157. Tab switch back 0.8–3.1 s.
    UI over 16 ms: window refresh 363 ms, arrangement refresh 36 ms, scroll median 15–16 ms (about half the steps
    over), zoom 201 ms, playhead tick p99 226 ms, mixer refresh 40 ms and scroll 23 ms, audio part move refresh
    1.55 s, its undo 1.17 s + 1.59 s, track creation 1.12 s + 0.44 s, part selection on another track up to 1.09 s.
    Piano roll and paints stay under 16 ms.
  - 500 and 1,000 tracks: not reachable. Track creation fails past about 400 tracks: Tracktion's default
    `EditLimits::maxNumTracks` is 400 (all tracks of the Edit) and Clef does not override
    `EngineBehaviour::getEditLimits()`. Same struct: 16 plugins per track, 4 master plugins.
  - Profile (`sample` during the 250 build): selection changes reach `setActiveTrack` →
    `refreshAutoMonitoringAfterSelection` → `updateMidiInputs`/`updateAudioInputs` → `Edit::timerCallback` →
    `TransportControl::ensureContextAllocated` → a full playback graph rebuild, most of it in the recursive walk of
    `ComposerTrackLatencyNode::prepareToPlay`. Edits, undo, track creation and tab switching pay the same rebuild;
    its cost grows faster than the track count.
- 2026-12-07: the composer keeps Tracktion's 400-track limit ("va bene 400 come imposto da tracktion"). Scales become
  100, 250 and 380; CI runs 100 only until the graph rebuild is fixed (F07, added to TASKS).
- 2026-12-07: the real template is dropped from the acceptance: no Clef project or DP cue to export yet ("per ora
  basiamoci su dati di test"); real-use problems will be reported as they come.
- 2026-12-07: 380 tracks (60 s): build 1,095 s (parts 430 s, notes 653 s; a part selection on another track up to
  6.2 s); save 0.79 s, checkpoint 0.63 s, open to playable 1.9 s, 3.5 GB (4.5 GB peak resident). Audio median 2.34 /
  p99 2.56 / max 5.52 ms, 1 block of 11,250 over 5.33 ms; Tracktion CPU 45 %; recording 157/157. Tab switch back to
  playing 2.4–4.6 s. UI over 16 ms: window refresh 1.08 s with nothing changed, arrangement refresh 105 ms, mixer
  refresh 366 ms, zoom 575 ms, playhead tick median 17 ms (p99 550 ms), scroll median 15–18 ms, audio part move
  refresh 3.9 s, its undo 2.4 s + 3.7 s, track creation 1.8 s + 1.1 s. Paints, piano roll (9 ms) and note edits stay
  under 16 ms.
- 2026-12-07: profile of the window refresh (`E08_PROFILE=window-refresh`, 250 tracks, `sample` 15 s): every
  `MainComponent::refresh` runs `Arrangement::refresh` twice (`MainComponent.cpp:1796` and `:1804`); in each, about
  83 % of the time is `Timeline::Controls::refresh` → `ProjectSession::freezeRefusal` (`ProjectSessionFreeze.cpp:136`)
  → `AudioTrack::getInputTracks` → `findTrackForID` over every track, for every track: quadratic in the track count.
  It is separate from the graph rebuild and gets its own fix (F08).
- 2026-12-07: Debug build (`build-tracktion-matched`, -O0), `ctest -R LoadTest100`: passed in 580 s (the first try
  hit the 600 s timeout at its last step; timeout raised to 1,800 s). Build 299 s, open 7.7 s, audio median 1.5 ms
  (7 of 5,625 blocks over budget, unoptimised), recording 157/157. Assertions printed: the app's existing
  construction-time ones (`juce_String.cpp:314`, `juce_PopupMenu.cpp:1953`, `juce_MainMenu_mac.mm:731`, as in
  `AudioEditingUI`) and, at exit, leaked `CoreGraphicsPixelData`, `ImagePixelData` and `PathStrokeType`: the
  existing `--ui-performance` run reports the same leaks, so they come from the window itself, not from E08.
  `LoadTemplate` reports skipped without `CLEF_LOAD_TEMPLATE`.
- 2026-12-07: local acceptance met; the report is the entries above. Bottlenecks and decisions: F07 (full playback
  graph rebuild on selection, edits, undo and tab switch) and F08 (quadratic freeze check in every window refresh)
  added to TASKS; the 400-track limit kept. Audio at the limit: 1 block of 11,250 over budget at 380 tracks.
- 2026-12-07: F08 done (a localized fix, no spec). `ProjectSession::freezeRefusal` asks `takesInput`: one visit of
  the edit comparing each track's output destination ID, read live (Tracktion can resolve a destination again
  without a change to the edit's state, so a generation-keyed cache was tried and dropped), instead of
  `AudioTrack::getInputTracks()`. `MainComponent::refresh` calls `Arrangement::refresh(false)` and lets
  `updateTransport()` refresh the track headers once. Check added: `FreezePlayback` routes a track into another and
  back (refusal follows, agreeing with Tracktion). RelWithDebInfo, `--load-test`: 100 tracks window refresh 12 →
  5.4 ms, arrangement refresh 3.2 ms; 380 tracks window refresh 1.08 s → 23 ms, arrangement refresh 105 → 15 ms,
  mixer refresh 366 → 21 ms, zoom 575 → 93 ms, playhead tick median 17 → 33 ms (p99 550 → 129 ms), audio part move
  refresh 3.9 → 2.1 s (the rest is F07's graph rebuild). Still over 16 ms at 380: window refresh, zoom, playhead tick,
  mixer refresh. ctest (70, without the load tests) green.
- 2026-12-07: CI run 47841607198 green on a75489a (E08 + F08), merged into `main` with PR #26; E08 closed. The first run,
  47836785350, was cancelled because no macOS arm64 runner took the job.
- 2026-12-07: F07 (a localized fix, no spec). Profile (`E08_PROFILE=graph-rebuild`, 100 tracks): 71 % of a rebuild was
  regenerating every MIDI part's playback sequence with its D28 ramps, 21 % the per-track latency walk of
  `ComposerTrackLatencyNode::prepareToPlay`; at 380 tracks Tracktion's `CombiningNode::prepareToPlay` (a scan of the
  whole replaced graph per track) led. Changes: `Source/PlaybackSequenceCache.h` keeps each part's sequence until its
  own tree or the tempo sequence changes (message thread only); one pass per graph gives every channel's PDC wait;
  `Source/CombiningNodeLookup.h` indexes the replaced graph once (D21 patch in `cmake/TracktionMidiSafety.cmake`, a
  found node used only after confirming it is still in that graph). Checks added: the kept sequence equals a fresh
  one after CC, move, undo, tempo and unrelated edits (`ControllerLaneChecks.h`); a deleted part's held note is
  released after the rebuild (`TrackStatePlaybackTests.cpp`); both fail when the cache or the lookup is broken on
  purpose. New load-test lines: graph rebuild and part selection on another track; `E08_PROFILE` gains
  `graph-rebuild`, `tab-switch` and `part-move`.
  RelWithDebInfo, `--load-test <n> <s> 50 4`: 100 tracks: build 26.5 → 3.3 s, graph rebuild 13 ms, part selection on
  another track 0.08 ms, audio part move refresh 0.36 s → 18 ms, its undo 0.31 + 0.39 s → 14 + 18 ms, track creation
  0.33 s → 14 ms, 1 of 5,625 blocks over budget (7.3 ms). 380 tracks: build 1,095 → 160 s, graph rebuild 67 ms, part
  move refresh 3.9 → 0.44 s, undo 2.4 + 3.7 → 0.32 + 0.44 s, track creation 1.8 → 0.31 s, 4 of 11,250 blocks over
  budget. Tab switch back to playing 0.31 s (100) and 0.59 s (380), of which up to 200 ms is Tracktion's
  `DeviceManager::addContext` waiting for an audio callback the hosted test device does not give; the rest is
  mostly `refreshMidiChase`. ctest (70, without the load tests) green.
- 2026-12-07: the composer accepts F07 at this point ("chiudi"): fluid at 100 tracks, 0.3–0.45 s per edit at 380.
  What remains at 380 goes to `TECH_DEBT.md`, to be measured again after D114 changes the graph; 380 stays out of CI
  (160 s to build in RelWithDebInfo). Debug `ctest -R LoadTest100`: passed in 163 s (580 s before; build 71.5 s); its
  timeout goes from 1,800 to 900 s.
- 2026-12-07: CI run 47887293398 green on cede7d2 (F07), PR #28.
- 2026-12-09: the instrument host (D114) was built and measured against this baseline (RelWithDebInfo, host mode of
  the load test): audio stayed within budget, but an edit's refresh roughly doubled up to 90 linked tracks and jumped
  to about 250 ms at 100 (43 ms without host at the same 213 tracks), inside Tracktion's rack graph; no Tracktion or
  JUCE update changed that code. The composer withdrew D114 and D84 ("togliamo l'host dei VI"); the code, spec and
  evidence were removed. Kept from that work: the D59 rack undo/redo fixes (PluginCache and EditItem patches, with
  `RackUndoPlayback`) and three JUCE assertions in the window harness.
- 2026-12-09: CI run 48283852072 green on 165cec8 (D114/D84 withdrawal, D86 spec, harness assertion fixes), PR #29.
- 2026-12-09: CI run 48287183711 green on c67e4b9 (PR #29 after merging main with D59), PR #29.

## 2026-12-17 — LoadTest100 on 6b307a8 (kept from E13)

- 5,625 hosted blocks at 48 kHz/256 with synthetic instruments: median 0.854 ms, p99 1.265 ms, maximum 6.412 ms, one over 5.333 ms. All 157
  virtual notes were recorded. Hardware dropouts were not measured.
- E13 (qualification with a real 100-track template) was closed and deleted by the composer on 2026-12-28, not carried out.
