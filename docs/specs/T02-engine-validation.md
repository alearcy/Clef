# T02 — End-to-End Engine Validation

**Status:** Done — 2026-11-17.

## User-Requested Outcome

Validate the complete path:

**MIDI → external instrument with native editor and persisted state → latency-compensated routing → audio output and offline rendering.**

The purpose is to test whether a Clef-owned engine built using focused libraries can support the critical workflow. The prototype should provide evidence for T01 rather than assume that an architecture or library list is already proven.

## Established Direction and Research Input

The user has established VST3 and CLAP as joint first priorities, without a strict order between them, with AU later. Rust is preferred, not mandatory; a limited native bridge is acceptable where it provides a concrete advantage. These choices do not need to be asked again.

The [extended T01 evaluation](../evidence/reports/Engine%20ownership%20and%20library%20selection.md) supplies conditional library choices and compares Clef-owned responsibilities against Maolan reuse. Clack and either a Rust VST3 backend or SDK-backed bridge require real host services; they are not turnkey hosting. CPAL output and supporting libraries remain provisional. Partial VST3 source/build/runtime checks and a local correctness patch are now recorded in the candidate evaluation; the full prototype and T02 acceptance remain outstanding.

## Confirmed Test Inputs — 2026-11-16

- User-selected instruments: Pianoverse and ZebraHZ.
- MIDI sources: both a scheduled test sequence and a physical keyboard.
- Audio interface: Audient EVO. Exact EVO variant and output-channel labels will be recorded when the device is enumerated; do not guess them.
- MIDI interface: MIDIFACE, with a Studiologic SL88 keyboard. Exact MIDIFACE variant and input-port labels will be recorded during device setup.
- Initial live configuration: 48,000 Hz, requested buffer size 128 frames. Record the actual device configuration and callback sizes; do not silently substitute a different sample rate or buffer setting.
- Offline output: stereo WAV, 48,000 Hz, 24-bit PCM, including the sound tail. This does not prescribe the plugin processing sample representation.
- Plugin crash isolation is required: external plugins run in separate processes, outside the application/audio-device process.
- Local metadata inspection found Pianoverse VST3 1.0.11, ZebraHZ VST3 2.9.4, and ZebraHZ CLAP 2.9.4 in the standard system plugin directories. Versions are from bundle metadata, not runtime validation. No Pianoverse CLAP bundle was found in the inspected system/user VST3 and CLAP directories.
- Execution host reports macOS 26.6.2 on arm64. Selected VST3 loading/processing and assisted Pianoverse editor/content/state checks now have partial runtime evidence in the candidate report. CLAP, audio/MIDI connectivity, full GUI acceptance, and hardware behavior remain unverified.
- `rtk proxy system_profiler SPAudioDataType` returned an empty device list in this execution context; it did not confirm the interface model or connection state.

## Approved Validation Plan — 2026-11-16

The user approved this proposal on 2026-11-16 while requesting evaluation of `rust-vst3-host` as a VST3 alternative. Scope, process isolation, terminal-based control, test durations/tolerances, and the ten-second tail policy are approved. The user subsequently approved rust-vst3-host 0.11.1 at the reviewed pin plus the verified local patch in place of the standalone SDK bridge. This is provisional adoption for T02, not final T01 engine adoption. Component choices derive from the [T01 extended evaluation](../evidence/reports/Engine%20ownership%20and%20library%20selection.md); that research is not local runtime evidence.

### Provisional Foundations

- Validate a Clef-owned Rust processing core, with CPAL for audio output, midir for physical MIDI, Clack for CLAP hosting, and rust-vst3-host 0.11.1 at commit `6c64cdffc6740cce0b4c5b6916724697b0ef9ff8` plus the verified local state-restore patch for VST3. Use bounded inter-thread handoff where needed and hound for the bounded WAV artifact. Pin exact versions/revisions and check their integration constraints before implementation; report any material deviation for agreement.
- The approved VST3 library owns module/controller/editor/state/host services in its helper. Clef owns the audio device, bounded handoff, scheduling and routing. Its source is vendored to apply the verified patch reproducibly without relying on an unpublished remote fork; preserve the pin, license, patch and provenance record.
- Each loaded plugin instance runs in its own child process. Its native editor and main-thread plugin callbacks live in that process; the supervisor owns the audio device, routing, process lifetime, and failure reporting. CLAP and VST3 follow the same isolation requirement.
- Prepare buffers and IPC storage outside the audio callback. Audio processing must not wait indefinitely for a worker, perform control I/O, or reclaim plugin objects on the audio thread. Bound IPC payloads, validate sizes/offsets, and account for transport buffering in path latency. A missed deadline produces silence for the affected path and an observable counter; offline processing fails rather than silently skipping missing blocks.
- Share processing/event/routing semantics between live and offline drivers, while using each plugin format's required processing mode and lifecycle. Plugin processing uses floating-point audio; 24-bit quantization belongs to WAV output.

### Test Matrix and Control Surface

- Mandatory instrument cases: Pianoverse VST3 1.0.11, ZebraHZ VST3 2.9.4, and ZebraHZ CLAP 2.9.4, subject to confirming the actual loaded binary versions and native compatibility.
- Run each instrument separately, with one selected stereo output and one MIDIFACE input; accept channel-voice input on all MIDI channels and preserve channel identity. Exercise notes, velocity, sustain pedal, pitch bend, and modulation. This does not establish MPE or MIDI 2.0 coverage.
- Use a command-line validation runner plus original plugin editors hosted through egui/eframe windows. The user reaffirmed egui as the UI foundation and rejected direct native macOS application UI construction; do not use the current AppKit window draft as the implementation direction. Provide commands to select device/port/plugin, start/stop a fixed sequence or live MIDI, open/close the editor, save/recreate/restore state, render, and explicitly restart a failed worker. No complete DAW surface is proposed for this task; egui/eframe supplies the host window around the original editor. A later product UI task will require its own approved proposal.
- Load explicit plugin paths in workers; a general plugin browser/scanner is outside this gate. Missing content, authorization dialogs, unsupported architecture, unavailable hardware, and load failures must be reported as blockers, not counted as passes.

### Approved Acceptance Criteria

1. **Scheduled MIDI and transport:** use a fixed 16-bar sequence at 100 BPM in 4/4, with a playback start at bar 3, sample-offset events across block boundaries, repeated notes, chords, sustain, pitch bend, and modulation. Automated checks establish exact event offsets and ordering using a deterministic test processor. Stop, worker replacement, and input overflow must not leave held notes or sustain when playback resumes. Plugin-dependent sound termination is checked manually.
2. **Native editors and state:** for each mandatory instrument, open/close/reopen its original editor ten times during playback and exercise resizing if supported. Change a preset and an observable parameter, save state, destroy the worker, create a fresh worker, and restore. Confirm preset/parameter restoration and audible behavior; do not require bit-identical output from nondeterministic instruments. No crash, stuck editor, or application hang is acceptable.
3. **Routing and PDC:** split a deterministic impulse source into two reconverging stereo paths with unequal declared latency (0 and 257 samples). After compensation, the two arrivals must coincide at the same sample; compare live-core and offline output within an absolute tolerance of 1e-6 for this fixture. Include IPC buffering in cumulative latency. Reject cycles and incompatible channel connections without replacing the last valid routing plan. The test processor is a fixture, not a new product effect.
4. **Reported latency and restart:** exercise format-specific plugin-reported latency and restart notifications with a controllable test plugin for each format, including a latency change while playback is active. Reconfigure off the audio callback and resume without stale delay alignment or stuck notes. Record the transition gap; this first gate does not promise a gapless latency change. Real instrument tests alone cannot establish this behavior if they report no latency or never change it.
5. **Live output and hardware MIDI:** test at 48 kHz with a requested 128-frame buffer through Audient EVO. For each instrument, run the scheduled sequence repeatedly for ten minutes and play the SL88 via MIDIFACE for five minutes, including chords and sustain. After loading/warm-up, require zero detected worker deadline misses or output errors, no stuck notes, and no audible dropout reported by the user. Record actual callback sizes and all observable counters. Software timestamps do not establish physical key-to-speaker latency; this gate has no numerical hardware latency claim.
6. **Crash/hang isolation:** deliberately terminate a worker and separately simulate an unresponsive worker. The supervisor must remain responsive and replace the affected output with silence, report the failure within two seconds, and never block the audio callback waiting for recovery. Restart is explicit and uses the last successfully saved state; report unsaved plugin edits as lost. Do not automatically reload a repeatedly failing plugin. Use controlled fixtures rather than intentionally destabilizing commercial plugins.
7. **Offline export:** render the scheduled range to stereo WAV at 48 kHz/24-bit PCM, trim compensated leading latency, and append a proposed fixed ten-second tail. Listen to the ending for each selected preset; if the tail is still audible at the boundary, record failure and agree on a longer tail before acceptance. This is a bounded prototype tail policy, not automatic silence detection. Verify format, exact expected frame count, successful finalization, and file readability. Reject clipping rather than normalize silently; report cancellation/write failures and never publish a partial file as a successful render or overwrite an existing file without explicit choice.
8. **Live/offline consistency:** deterministic fixtures use identical event positions and compensated alignment with the tolerance above before integer WAV conversion. For actual instruments, compare presets, note timing, pitch, duration, and audible tails; do not assert numerical equivalence unless the instrument is demonstrated deterministic. Record any plugin that rejects offline mode as an unresolved failure, not an automatic real-time-render fallback.

### Remaining Setup and VST3 Decision

- Approved VST3 amendment: user-suggested [rust-vst3-host](https://github.com/HelgeSverre/rust-vst3-host) at commit `6c64cdffc6740cce0b4c5b6916724697b0ef9ff8` plus the [verified local state-restore patch](../../patches/vst3-host/README.md), replacing the standalone SDK bridge for T02. Fresh-worker AA Y7 realtime restoration now passes the no-editor smoke check. Preparation/runtime deadline separation remains an implementation requirement. Preserve the approved callback, isolation, recovery, and export requirements when assessing reuse. See the [candidate evaluation](../evidence/reports/T02%20rust-vst3-host%20evaluation.md).
- Pianoverse test content is Grand Piano Y7 / AA Y7, selected explicitly by the user. Confirm a ZebraHZ preset, the EVO output pair, and MIDIFACE input port during setup. These labels need not be invented to approve the test design, but must be recorded before running hardware acceptance.
- If the approved component pins cannot support the proposed isolated native-editor path on this host, document the concrete blocker and revisit the provisional foundation rather than silently replacing it.

## Boundaries

- No complete arrangement editor, mixer, internal plugin suite, arpeggiator or M/S implementation is implied.
- Use fitting existing components before implementing their low-level responsibilities.
- Process isolation is user-approved. The particular IPC design, provisional dependencies, and final engine foundation are not yet adopted.
- Provisional component agreement is required before implementation; final T01 adoption can follow the prototype results, avoiding a circular dependency.
- Follow the repository UI guidance if the agreed prototype introduces UI.
- Generate and consult Graphify for the introduced application source, and refresh it after development changes.

## Current Decisions and Verification Boundaries

The final VST3 backend is the SDK-backed bridge, superseding the provisional Rust host.
SL88 uses **MIDIFACE 2x2 Midi In 1**; enumerate before reuse because indices are transient.
The earlier In 2 trial is failed evidence and does not establish physical acceptance.

The user approved replacing the VST3 backend with the narrow SDK-backed C ABI bridge
proposed in [backend reassessment](../evidence/reports/T02%20VST3%20backend%20reassessment.md),
after full-sequence concurrent editor diagnostics still measured 514.69 ms stalls.
The SDK pins, separate main/audio ownership, eframe embedding, exception and size
boundaries, restart coordination and validation gates in that proposal are agreed.
Rust scheduling, CPAL/midir, Clack, graph/PDC, process isolation and every T02
acceptance criterion remain in scope. This supersedes the provisional selection of
rust-vst3-host for production VST3 hosting; retain its deterministic fixture and
historical evidence while validating the replacement.

The live driver is being added with a four-block (512-sample) transport lead,
preallocated output packets and a lock-free SPSC handoff. The device callback only
copies frames and updates atomic counters; stale packets are discarded against the
output sample cursor. MIDI timestamps use a monotonic host clock, late events clamp
to the next unrendered block and are counted; overflow triggers sustain/note cleanup.
Each live session owns new queues, preventing packets from earlier sessions from
reaching a replacement worker. IPC, graph processing, allocation, lifecycle and
logging run outside the device callback. These are implementation invariants, not
yet evidence that live/hardware acceptance passes.

## Evidence Archive

See [T02 history and verification](../evidence/T02-engine-validation.md) for progress,
commands, results, failures and verification limits.
