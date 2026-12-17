# F18 — Contain invalid plugin output and measure denormal cost

Extends [D07](D07-Audio-Output.md), [D26](D26-FX-And-Bus-Tracks.md) and [D60](D60-Monitor-FX.md).

## Scope and behaviour

Inject NaN, positive and negative infinity, subnormal decays and large finite float samples into an isolated synthetic chain. Identify existing protection in Tracktion, JUCE, the master, feedback paths, Monitor FX and offline processing. Apply the smallest missing protection at the relevant boundary. Preserve legitimate float headroom.

Prevent invalid samples reaching hardware, contaminating healthy routes or being published as a successful delivery. Report faults off the callback without repeated UI floods. Never send deliberately invalid signals to physical devices.

## Acceptance

Verify finite results, unaffected parallel channels, recovery on subsequent valid blocks, and explicit failure or warning for compromised renders. Compare long near-silence tails and CPU distributions with denormals enabled and suppressed. Prove no new callback allocation, wait or numerical change for normal samples.
