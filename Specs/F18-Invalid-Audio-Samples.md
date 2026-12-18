# F18 — Contain invalid plugin output and measure denormal cost

Extends [D07](D07-Audio-Output.md), [D26](D26-FX-And-Bus-Tracks.md) and [D60](D60-Monitor-FX.md). [Evidence](../Evidence/F18-Invalid-Audio-Samples.md).

## Scope and behaviour

Inject NaN, positive and negative infinity, subnormal decays and large finite float samples into an isolated synthetic chain. Identify existing protection in Tracktion, JUCE, the master, feedback paths, Monitor FX and offline processing. Apply the smallest missing protection at the relevant boundary. Preserve legitimate float headroom.

Prevent invalid samples reaching hardware, contaminating healthy routes or being published as a successful delivery. Report faults off the callback without repeated UI floods. Never send deliberately invalid signals to physical devices.

## Acceptance

Verify finite results, unaffected parallel channels, recovery on subsequent valid blocks, and explicit failure or warning for compromised renders. Compare long near-silence tails and CPU distributions with denormals enabled and suppressed. Prove no new callback allocation, wait or numerical change for normal samples.

## Existing protection and what was added

- Tracktion zeroed NaN at every plugin node's output (`TRACKTION_SANITISE_PLUGIN_OUTPUT`) but let ±infinity through; a stateful stage downstream (any filter, reverb or limiter on a bus or the master) then turned it into NaN in its own state, so its output was zeroed for good and healthy tracks through it fell silent, across later renders too. Tracktion's audio and pool threads run with flush-to-zero.
- `Source/AudioGuard.h`: non-finite samples (NaN, ±infinity) become 0; finite samples, however large, pass unchanged (legitimate float headroom; the hardware clips them as before). The audio thread only increments an atomic count and stores the source's identity.
- Applied at: every plugin node's output (the Tracktion sanitiser line, replaced in the generated `ComposerPluginNode.cpp` by `cmake/TracktionMidiSafety.cmake`); each Monitor FX route after its chain; the device output, in the global output processor that runs on every live callback whether Monitor is on or off.
- Offline: `renderExport::measure` counts and ignores non-finite samples (the loudness meter never sees them), `finish` delivers them as silence, and the render summary warns "<file> had N invalid samples (NaN or infinity), delivered as silence".
- Reporting: `ProjectSession::takeInvalidAudioNotice` (polled by the app timer) names the plugin and its track, or the audio output, at most once every five seconds.

`InvalidSamplesPlaybackChecks.h` (ctest `InvalidSamplesPlayback`) and `MonitorFxPublicationTests` (ctest `MonitorFxPublication`) cover the acceptance below.

## Open

- CPU of a long near-silence tail with denormals: measured on Apple Silicon only (no material penalty); an Intel Mac was not measured.
