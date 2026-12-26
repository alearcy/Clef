---
name: Freeze
kind: view
status: app-local
source: [Source/ProjectSessionFreeze.cpp, Source/FreezeNode.h, Source/MainComponentRender.cpp (freezeTracks, pollFreezes), Source/Arrangement*.cpp, Source/ChannelStrip.cpp, Source/Mixer.cpp]
components: [freeze-button, notice-box, callout, slot-button, icons]
snapshot: snapshots/freeze-headers.png
snapshots: [snapshots/freeze-point-live.png, snapshots/freeze-point-frozen.png, snapshots/freeze-stale-question.png, snapshots/freeze-missing-notice.png]
---

# Freeze (D81)

Approved boards: https://claude.ai/artifact/CbXZB1zBiXYCMbFjWc4yMP (1 arrangement, 2 insert list and mixer strip,
3 progress, questions and commands).

- **Button**: the [freeze button](../components/freeze-button.md) in [track headers](track-header.md) and
  [mixer strips](mixer.md).
- **Frozen track**: attenuated, inert parts in the [arrangement](arrangement.md); arm and monitor disabled; fader,
  pan, sends, the inserts after the freeze point, mute, solo and routing stay live.
- **Freeze point** and frozen slots: [channel strip](channel-strip.md).
- **Progress**: the [render](render.md) card, one row per track; Escape or Cancel Render cancels.
- **Out of date**: asked once per change with the [notice box](../components/notice-box.md)'s three-way question;
  "Later" leaves the "!" on the buttons and `Refreeze Stale Tracks` available.
- **Missing file on open**: the notice box's stopped form, once.
- **Commands**: Freeze Track, Unfreeze Track, Toggle Freeze, Refreeze Stale Tracks, Move Freeze Point Earlier,
  Move Freeze Point Later; category Track, no default key, in Actions and Commands search.
- **Settings**: Freeze tail, in [Settings › Render](settings.md).

## Differences from the boards, resolved
- A frozen part is not selected and its editor does not open (the board's spec said the piano roll opens
  read-only): every edit path goes through the selection, so an inert part is the lock.
- The out-of-date question lists the track names in its body, without the board's "Frozen at 96 bpm" rows (the
  question form has no rows).
- Frozen slots keep a disabled power glyph instead of hiding it, and end their label with "· frozen".

## Instrument with outputs (D150)
Snapshot `snapshots/instrument-outputs-freeze.png`. Freezing any channel of the group freezes all of it: the card says "Freezing Strings and 3
outputs" and has a row per channel, which advance together because they are one pass.

## Linked MIDI tracks (D151)
Snapshot `snapshots/linked-tracks-freeze.png`. They freeze with their instrument, from any track of the group: the card says "Freezing Strings, 3 outputs and 4 linked tracks". Rows are only for
the tracks that make a file. While frozen the linked tracks are locked and their slots end in "· frozen".
