# D72 — Strip silence, normalise, reverse · evidence

[Specification](../Specs/D72-Strip-Silence-Normalise-Reverse.md)

## Implementation

- **Analysis** (`Source/AudioAnalysis.*`): `Region` (a part's file seconds, stretch, reversed), `measure` (sample
  peak, Tracktion's `LoudnessMeter` integrated loudness, one peak per millisecond of the file in playing order),
  `Job` (a `juce::Thread` measuring every region; the message thread polls `done()` and reads the results after an
  acquire; destroying it cancels and joins), `normaliseGains` and `keptRanges` (pure), the call-outs' settings in
  the engine's properties file.
- **Session** (`Source/ProjectSessionAudioProcess.cpp`): `canProcessAudioParts`, `reverseAudioParts` (Tracktion's
  `isReversed`, offset mirrored to `maximum − offset − length`), `audioAnalysisRegions` (the original file's region,
  mirrored for a reversed part), `setAudioPartGains` / `resetAudioPartGain` / `canResetAudioPartGain` (the clip
  level's `dbGain`, clamped to −100 … +24 dB), `stripSilence` (Tracktion splits at every piece edge, the silent
  segments are removed, the pieces' fades written through D70's writer, `reconcileCrossfades`, the pieces
  selected), `applicationSettings`. `AudioPartView` adds `reversed` and `gainDb`; a reversed part is `preparing`
  until Tracktion's reversed render exists (its render job gives the fraction).
- **Window**: `Source/AudioProcessViews.h` (`AudioProcessView`, `NormaliseView`, `StripSilenceView`);
  `Arrangement::showNormalise`, `showStripSilence`, `launchAudioProcess`, `audioPartTooltip`, the strip preview
  state; the timeline's `paintPartWaveform` (reverse, gain), `paintStripPreview`, the caption's three badges and
  `getTooltip`. Kit: `Icon::reverse`.
- **Commands** (four, category Arrangement, unbound, in the audio part menu with live bindings): Reverse,
  Normalise…, Reset Part Gain, Strip Silence… (`CommandChecks` counts 465).
- **UI Library**: `views/arrangement.md` (D72 section), `components/callout.md`, `components/icons.md`; the
  value-slider rule in `foundations.md`, `components/fader.md`, `components/text-field.md`.

## Validation (2026-11-14)

Debug build with the paired `.dependencies/tracktion_engine/modules/juce` checkout.

- `rtk proxy cmake --build build-tracktion-matched -j8` succeeded; `rtk proxy ctest -j4 --output-on-failure` in
  `build-tracktion-matched` passed 29/29, including the three new tests. The window tests print the same JUCE
  assertions as before D72 (`juce_String.cpp:314`, `juce_PopupMenu.cpp:1953`, `juce_MainMenu_mac.mm:731`).
  `build-style-kit` built and passed 1/1 (the new glyph inside its target).
- `AudioProcessSession` (`ProjectSessionTests --audio-process`, `Tests/AudioProcessChecks.h`): the gains (Peak and
  Loudness, each and together, the +24 dB clamp, silence) and kept pieces (rolls, minimum silence between pieces and
  at the edges, a stretched part, joined rolls, nothing above the threshold) as pure functions; the measurement of a
  six-second file (peak, 1 ms windows, three phrases, a trimmed and a reversed region, digital silence) and of a
  997 Hz tone (−9.0 LUFS ± 0.2); the job and its cancellation; Reverse (offset 1 → 2 s, fades kept, the reversed copy
  prepared, one undo step, on a stretched part); gains (set, clamp, undo, Reset Part Gain); save and reopen; Strip
  silence (three pieces in place, the new edges' fades, the gain kept, selected, one undo step, the part's own fades
  at its edges, a silent part removed, no silence unchanged, a reversed part's pieces reversed with one phrase each).
- `AudioProcessPlayback` (`TransportTests --audio-process`): a rising ramp renders as the original backwards
  (< 0.001) and, reversed back, sample-identical; Normalise Peak raises the render by the gain and the part peaks
  at −1.0 dBFS; Loudness raises the render's integrated loudness by the gain and the part reads −23 LUFS; Reset Part
  Gain renders the original; Strip silence renders the original inside each piece and silence between them.
- `AudioProcessUI` (`ProjectSessionTests --audio-process-ui`): Commands search, availability (a MIDI selection, while
  a call-out is open), the menu's four rows in order with a live binding, Reverse through the registry, the
  preparing state, the tooltip, Reset Part Gain; Normalise (analysing, Peak and Each part, the target's text and
  typed value, Loudness Together with one gain, Return applies, the values remembered, one undo step); Strip Silence
  (the preview's three pieces and count line, typed ms and s and the log travel, a threshold above the audio removes
  the part, Escape clears the preview, Return strips into three selected pieces, one undo step).
- **Real-component snapshots** (`ProjectSessionTests --audio-process-ui UI/Library/snapshots`): `audio-reverse.png`,
  `audio-gain-badges.png`, `normalise-analysing.png`, `normalise-callout.png`, `strip-silence-callout.png`,
  `strip-silence-preview.png`, compared with boards 1–4.
- **App**: the Debug app built and launched with `open -n`; its process was verified. No gesture was driven by hand
  and nothing was listened to yet.

## 2026-12-25 — crash when a reversed copy is cancelled

- Found by `Stems` (D146), which undoes reversed parts: `--stems` alone crashed 8 of 8 times at commit `de814d5`. The crash
  reports show a thread of Tracktion's background pool running a render job that is already freed. Arcy: "Sì, correggilo".
- Cause: `RenderManager::Job` tested `isRunning()` and then dropped its last reference. A cancelled job that was still queued
  was "not running", and a pool thread could pick it before it was deleted. A job cancelled before its start message was
  queued all the same, and `addJob` cleared its stop flag.
- Fix, in the generated `ComposerRenderManager.cpp`: the job is taken off the pool under the pool's own lock, or, while it runs,
  tried again 50 ms later; a job already cancelled is not queued.
- `ProjectSessionTests --audio-process` has a new check with every pool thread held: a job dropped before it starts, while
  queued, while running and after it completed. It fails on the old engine ("a cancelled job leaves the pool before it is
  deleted") and passes on the new one.
- `--stems` after the fix: 25 of 25 passed, 9 alone and 16 four at a time.
- ThreadSanitizer: `--audio-process` and `--stems` passed, no report.
- Release `ctest -j4`: 116 of 117, then `NodePlayerQueue`, `PartGainLifetime` and `PlaylistTiming` alone, all passed. The one
  failure, `AudioDiagnostics`, was its own check on a busy Mac ([D135](D135-Audio-Diagnostics.md)); corrected, it passed.
  Not run: `LoadTemplate` (real device). Not tried by hand in the app.
