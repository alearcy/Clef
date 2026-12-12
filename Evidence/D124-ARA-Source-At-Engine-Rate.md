# D124 evidence

## 2026-12-12 crash on opening Examples/Audio.composer

Composer's report: the project no longer opens; crash report attached (`EXC_BAD_ACCESS` on the message thread,
every frame inside RePitch: `juce::MessageQueue::runLoopCallback` of RePitch's own JUCE copy).

- Reproduced every time on a copy of the project, release and debug builds, ~28 s after launch (launch with the
  project argument). Not reproduced by the headless harness (it has no 48 kHz device).
- `sample` during the freeze: main thread in `ARANode::prepareToPlay` → `ExternalPlugin::initialise` → RePitch
  `CRePitchProcessing::CheckForChangeOfSamplingRate` → `CDocumentController::RecreateAllElementsFromRegions` →
  `CCopyAraAudioSource::CopyAudioSources` → `CAraSampleRateConverter::ConvertWithInterpolation`.
- Not the Tracktion region-update patch (PR 37): same crash with the patch forced off.
- Source files 44.1 kHz, device 48 kHz. The copy of the project with the nine Voce Giulia files converted to 48 kHz
  (afconvert) stays open for 75 s and more. Conclusion: RePitch's own resampling of many large sources triggers a
  crash inside the plugin; the cause inside the plugin is not known.
- Decisions (composer): fix by giving the plugin a source at the engine's rate; copies inside the project; the
  edits already made on the old sources do not matter (example files).

## 2026-12-12 implementation

- Tracktion reads the part's file in many places of its ARA host; the generated copy of `tracktion_ARAFileReader.cpp`
  and of its wrapper header asks `composerAraAudioFile` (Source/AraSourceRate.h) instead, which maps the original to
  the session's copy (`ProjectSession::ensureAraRateCopy`, windowed-sinc, first 100 input samples of latency dropped
  so the copy lines up with the original). The part's own source is never changed, so every D75 original-reference
  rule stays as it was.
- The first run of the ARA checks with the headless engine failed: the engine reports 44.1 kHz with no device, the
  test files are 48 kHz, so copies were made and Melodyne asserted "cannot restore audio source state because its
  current configuration does not match archived sample rate": the same message a project saved at another rate
  would give. Now no device open means no conversion.
- Not checked by me: RePitch on the 44.1 kHz example project on a 48 kHz device (the Mac session was locked).

## 2026-12-12 first app check

- With only the copy made when a part enters ARA (`ensureAraRateCopy`), Examples/Audio.composer still crashed at
  launch ~33 s in: Tracktion builds the playback graph and sets parts up in their plugin on its own while the project
  loads, before the session reconciles. The copy is now also made on the first ask for the file on the message
  thread, from the hook itself (memo keyed by rate and media folder).
- Release build, a clone of Examples/Audio.composer, 48 kHz device, 44.1 kHz files: the app stayed open for 2.5
  minutes (process CPU ~39 % at the end, RePitch busy; not judged). Before: crash at ~30 s, every run.
