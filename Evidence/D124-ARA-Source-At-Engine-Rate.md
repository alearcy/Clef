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
