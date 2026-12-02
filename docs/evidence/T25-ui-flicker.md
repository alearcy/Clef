# T25 — History and Verification

Historical record from [T25-ui-flicker.md](../specs/T25-ui-flicker.md), archived by P02 on 2026-11-29.
Read the specification for current requirements, decisions and status; earlier checkpoints may be superseded.

## Initial findings

- `Viewport::loop_band` takes the gesture on release before choosing the range to paint. The paint falls back to the committed timeline. `App::timeline_surface` submits the new range after that paint, and the UI receives the authoritative session view asynchronously.
- `App::main_surface` renders the transport before the timeline, then renders selected-track details. A loop edit can change `busy` inside the timeline render, exposing different command states in the same pass. The upper audio row can also add and remove its working indicator. These candidates cover edits sent to the session. Reproduce with a click that sends no session action and with a button that does to determine whether a shared presentation issue is involved.
- The worker requests visibility after attachment, but attachment alone provides no evidence that a plugin's view has presented content. The pinned eframe integration can also show its root viewport during its first render independently of Clef's visibility request. Establish when the black frame occurs to identify the responsible path.

## Implementation and verification

- The loop band paints the new range on release and uses the submitted range until the session acknowledges it. The session remains authoritative and a failed submission displays the previously committed range.
- The main workspace paints before dispatching actions triggered in its controls. Pending operations shorter than 100 ms keep the current button and track-details appearance. Longer operations show the existing working feedback. Commands continue to obey the session busy gate. Unchanged session snapshots and repeated native title commands no longer request idle redraws.
- The worker applies the viewport geometry while hidden. A later frame lays out the embedded view and flushes its layer transaction before requesting visibility and focus. Close, hide, and error cleanup cancel a queued reveal.
- Automated coverage checks the actual egui locator shapes at release and during session acknowledgment, and verifies that the backend suppresses unchanged idle updates while acknowledging no-op commands.
- macOS smoke checks used a temporary copy of Playhead with Pocket Strings added to Instrument 3. The host returned successful editor open/close states for Pocket Strings VST3 and open states for Glass Strings VST3 and Zebra2 CLAP. Clicks and a transport toggle returned stable final frames. The desktop tool samples settled frames and did not commit its synthetic drag, so it could not establish the absence of brief sidebar/transport or plugin flashes, or verify the physical drag. These remain visual acceptance items.

## Follow-up after user testing

- The user confirmed the loop range works without artifacts. Pressing a button still briefly changes the appearance of other buttons.
- The previous delay covered session actions shorter than 100 ms. Longer actions still dimmed otherwise available buttons, and the audio transport acknowledgment could dim its controls immediately. The workspace now evaluates button appearance against project state and command eligibility. Transient session and audio transport waits gate dispatch while preserving unrelated button appearance. The delayed working indicator still signals longer session actions.
- An egui frame regression compares the actual paint of unrelated workspace and transport buttons before and during each wait, and checks that the corresponding commands are still gated.
- The user confirmed that only Stop still changed brightness. Stop now follows the playback phase and an unacknowledged Play request. Pending settings and locate commands keep it dimmed while playback is stopped. The engine regression covers settings acknowledgment, cancellation before Play is acknowledged, and confirmed playback. The frame regression includes Stop.

## Final acceptance

- The final build passed 63 automated tests with nine native cases ignored. Formatting, build, and Clippy passed.
- The user explicitly confirmed all three visual checks on 2026-11-18: the loop range stays stable on release, unrelated buttons keep their brightness including Stop, and Pocket Strings VST3 opens and reopens without a black flash. The earlier desktop smoke checks established editor lifecycle and settled UI state.
- The [UI contract](../UI/contract.md#interaction-frame-regressions) carries forward the checks for future changes.
