# D127 — Merge mono tracks to stereo, and tracks as audio input

Status: APPROVED 2026-12-16 ("approvo le proposte"), including the open-point defaults (offline resample, no pan law). [Mockup](https://claude.ai/artifact/FUmwBXaqi8d6JxzGhsZf5j) approved 2026-12-16. History: [Evidence](../Evidence/D127-Mono-Merge-And-Track-Input.md).
Builds on [D24](D24-Audio-Input.md) (audio input choice, monitoring), [D58](D58-Sidechain-Routing.md) (hidden summing bus, Pre/Post taps, cycle rule),
[D26](D26-FX-And-Bus-Tracks.md), [D82](D82-Bounce-In-Place.md) (offline render, new track), [D106](D106-Audio-Recording.md) (audio recording) and [D17](D17-Commands-And-Keybindings.md) (commands).

## Interview (2026-12-16)

Motivation: a cello recorded with two microphones in an X pair, stored as two mono tracks.

- **Merge**: result is a new stereo file on a new track; the two mono tracks stay, muted. Non-destructive.
- **Left/Right**: top track = L, bottom track = R (arrangement order); a Swap option exists.
- **Clips**: merged clip by clip, aligned in time; if the two tracks' clips do not line up, a warning is shown.
- **Track as input**: audio tracks can take other tracks' output as their input, for both live monitoring and recording (resampling). Goal: resampling and generating stems from one or more selected tracks.
- **Tap point**: Pre or Post fader, chosen per source, default Post. **Several sources** on one track are summed. **Cycles** are refused. Every change is one undo step.

## Behaviour

### 1. Merge Mono Tracks to Stereo
1. Available with exactly two selected audio tracks; otherwise unavailable. Both must be mono (every unmuted part plays a mono file) and have a part; a track that is not mono, is frozen or disabled, or has ARA or missing audio opens no dialog and says why in a call-out.
2. Creates one new stereo audio track directly below the lower source, named "<upper name> + <lower name>", colour and folder of the upper one.
3. For each pair of overlapping clips (same timeline position after alignment) one stereo file is written to the package's `Audio/` folder: L = upper track clip, R = lower track clip, project sample rate, 32-bit float. Clip gain, fades, stretch and reverse are printed (as D82). Non-overlapping portions of one clip with no partner are written with silence on the missing side and the dialog warns: "Clips do not line up on both tracks."
4. Both source tracks are muted (clips untouched); the new track has 0 dB, centre, no inserts. Undo removes the track in one step (the files stay in `Audio/`, as for Glue and Bounce, so redo works). The new track keeps the upper track's output; it goes below the upper track instead when the two are in different folders.
5. Swap L/R is an option in the confirmation dialog. Dialog remembers the last choice.
6. Commands (registry, Commands search, assignable keystroke, track context menu): "Merge Mono Tracks to Stereo".

### 2. Track outputs as audio input
1. In the audio track's **In** menu, a new section "Tracks" lists eligible sources: audio, instrument, bus and FX tracks (not master, folders, hidden-summing buses, the track itself, or any track that would form a cycle).
2. Each linked source has Pre/Post toggle (default Post) and on/off, as D58. Several sources are summed on a hidden summing bus (reuse the D58 mechanism, tagged for the receiving track's input).
   Track sources and an interface input exclude each other: linking the first track replaces the interface input, choosing an interface input removes the track sources. The header reads "In: N tracks" in the track colour.
3. The signal behaves as an interface input: it can be monitored (D24 monitoring, default off) and recorded (D106) on that track. Recording while the transport plays captures the source tracks as heard, with latency compensated so the file lines up with the timeline.
4. Mute/solo of a source do not change what it feeds (as D58).
5. **Resample / stems**: command "Resample Selected Tracks" prints the selected tracks (not the master) onto new audio tracks. The dialog chooses, and the project remembers:
   - **One stem per track** (default) or **Sum to one track**;
   - **Offline** (faster than real time, default) or **Online** (real time, for live hardware or plugins that cannot render offline);
   - **Tap point**: Post fader (default) or Pre fader (fader, pan and what follows them are not printed);
   - **Range**: first to last part, the loop, the selection (selected parts, first start to last end) or the range markers (one part each); only ranges that exist are offered. Until chosen it is the loop while looping, else first to last part;
   - **Tail**: 0 to 30 s, "None" at 0, default 2 s.
   Result is plain audio parts on new tracks "<source> Resample" below each source ("Resample" below the last for the sum); the sources are left unchanged. One undo step "Resample"; undo keeps the files in `Audio/` so redo works. Offline renders each source as a D80 stem. Online records temporary tracks fed by the sources, one pass per range, and then removes them from the history; it disarms other tracks for the pass, is refused while the chord lane is armed, and fails leaving nothing if the disk cannot keep up.
6. Commands: "Track Input: Sources…" (opens the menu for the selected audio track), "Resample Selected Tracks". Both in the registry with assignable keystrokes.
7. Saved in the project; deleting a source removes its link in the same undo step.

## Open points
- Offline vs online recording for Resample: the composer chooses in the dialog (mockup comment 2026-12-16); default offline, implemented after checking the D80 render path.
