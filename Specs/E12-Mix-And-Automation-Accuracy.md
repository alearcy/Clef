# E12 — Measure summing, automation timing and stereo coherence

Extends [D61](D61-Automation-Lanes.md), [D77](D77-Gain-Trim-Automation.md) and [D80](D80-Render-Mixdown-Stems.md).

## Scope and behaviour

Build deterministic sessions at small, 100 and near-limit track counts. Compare float mixdown against a double-precision reference and top-level stem sums through a neutral master. Include coherent and cancelling tones, varied gains, silence, bus returns, sidechains and latency changes. Exclude duplicate nested stems and separate nonlinear effects from null tests.

Render identical gain, pan, width, mute and plugin automation with multiple block sizes at 44.1/48/96 kHz. Include breakpoints within blocks, seeks, loops and tempo changes. Distinguish intended smoothing and plugin limits from block-dependent timing errors.

## Acceptance

Record worst absolute and relative residuals, RMS, onset error in samples, stereo imbalance and any clicks. For silent references use absolute residuals. Retain the D80 −90 dB relative residual on its deterministic fixture. Compare offline, paced and captured hosted output after latency alignment. Add repeatable regression cases for divergences before considering any change of mix precision.
