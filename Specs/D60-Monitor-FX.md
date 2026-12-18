# D60 — Monitor FX

Status: DONE 2026-10-31, accepted by the user.

## Interview (2026-10-31, refined over four rounds of feedback)

- **Goal**: listening-only processing: speaker/headphone correction, reference metering, headphone
  crossfeed or simulation, a temporary safety limiter. Never rendered: export, bounce, freeze and
  any offline render never contain it.
- **Model**: one chain per physical stereo output pair of the current device. While **Monitor is
  on**, every enabled pair receives the master through its own chain (an empty chain passes it
  dry); there is no per-pair switch, since an idle chain costs no CPU. **Monitor off** (the REAPER
  "Monitoring FX bypass" behaviour) simply removes the feature: the master plays on its own route
  as if Monitor FX did not exist. Monitor starts off, so existing routing is unchanged until the
  composer turns it on. Each plugin has its own bypass; there is no "bypass all plugins".
- **Signals**: everything that leaves on the master's output pair: playback, live input monitoring,
  metronome and count-in, audition and preview. Tracks routed straight to another pair keep
  sounding; the master is added to them. The master's own pair is replaced by its chain's output.
- **Storage**: machine state in the app settings, not the `.composer` file; outside the project
  history. Keyed by device name + pair; a pair missing on the current device keeps its chain,
  shown as "unavailable", and comes back with its plugin state when the device returns.
- **Pairs**: named "Outputs 1-2" until renamed; double-click renames, Enter commits, Escape
  cancels, Tab commits and moves to the next pair (Shift+Tab the previous). Only pairs with an
  enabled channel are listed; an odd last channel gets no chain.
- **Slots**: as track inserts: VST3/AU picker, power-glyph bypass
  (`ChannelStrip::PowerButton::paintGlyph`), click opens the editor, right-click for insert before,
  move earlier/later and remove, drag reorder with an accent drop line (new here; track inserts only
  have Move earlier/later).
- **UI**: `MONITOR FX` at the right end of the transport bar opens the panel docked right (the
  playlist's place, exclusive with it) and is lit while Monitor is on; at its right end, inside the button, the power glyph
  switches Monitor on and off. The panel has no bypass of its own.
- **Plugin windows**: as track plugin windows (F03), in front of the project, forwarding unhandled
  keys so Space and the transport shortcuts keep working (`Source/PluginWindow.h`).
- **Latency**: out of PDC. Shown per pair; the largest pair latency while Monitor is on drives
  recording compensation and the playhead display.
- **REAPER reference** (strings in its binary): Monitoring FX live on the master track; "Monitoring
  FX: Toggle bypass"; "Play metronome through Monitor FX".

## Engine

- One `juce::AudioProcessor` installed with `DeviceManager::setGlobalOutputAudioProcessor`. That
  hook runs only in the live device callback, after all contexts and the click, so offline render
  paths never reach it. Per block it copies the master's pair, clears it, then adds each pair's
  chain output onto that pair.
- Hosted `juce::AudioPluginInstance`s from the engine's plugin manager, stereo in/out, prepared at
  the device rate and block size; a format change pauses processing while they are re-prepared.
- Edits build a snapshot on the message thread and hand it to the callback without a lock; the audio
  thread never allocates, waits or frees ([F14](F14-Monitor-FX-Publication.md)).
- A 2 Hz timer republishes when the master's output pair changes (route edit, undo, document).
- Latency drives Tracktion's MIDI manual adjustment (`-latency`) and wave-input record adjustment
  (`+latency`), re-applied on every publish and at record start, and
  `ProjectSession::displayPositionInBeats`, used only by playhead drawing and position readouts.

## Commands

Through the shared registry, with assignable keystrokes, Actions list and Commands search:
**Show Monitor FX panel** and **Bypass Monitor** (on/off; View menu; tooltips show live bindings).

## Acceptance

1. Monitor on: every pair plays the master through its chain; off: only the master's route plays.
2. A slot bypass restores that pair's dry signal.
3. Monitor follows the master to another pair.
4. An offline render is bit-identical with and without Monitor FX.
5. Chains, names, slot bypass, plugin state and Monitor on/off survive a restart; opening a project
   changes nothing and leaves it unmodified; edits never enter undo.
6. A missing pair shows as unavailable and returns with its state.
7. A slot reporting latency shows it, and recorded takes shift by that amount.
8. Pairs rename with double-click, Tab moves to the next; slots reorder by dragging.

## Acceptance (2026-10-31)

The user confirmed "perfetto" and asked to close the task. This is manual acceptance; listening,
real plugins and hardware remain unrecorded.

## Evidence

[History and evidence](../Evidence/D60-Monitor-FX.md).
