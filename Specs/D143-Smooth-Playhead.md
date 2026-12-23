# D143 — A smooth playhead and continuous scrolling

Status: approved 2026-12-23, implemented; the composer's check on the 144 Hz monitor is open. [History and evidence](../Evidence/D143-Smooth-Playhead.md).

Builds on [D04](D04-Transport.md) (moving playhead), [D121](D121-Editor-In-Place.md) (one ruler for Sequencer and
Editor), [D125](D125-Project-Overview-Footer.md) (following yields to a manual pan) and
[UI14](UI14-Smooth-Rendering.md) (frame budget); they stay true unless changed here.

## Goal

The playhead glides at the display's rate (144 Hz on the composer's monitor) instead of stepping, and the view can
scroll continuously under it instead of jumping a page at a time.

## Causes found

- The views read the position on a 30 Hz timer.
- Tracktion refreshes the position they read at 50 Hz, and the live position behind it moves once per audio block.
  Reading it more often is not enough: it would still advance in uneven steps.

## Behaviour

1. **Smooth playhead.** While the transport runs, the playhead of the arrangement and its lanes, the piano roll, the audio
   editor and the project overview moves on every display frame, evenly at any buffer size. It never
   runs more than 50 ms past the last position the engine reported (one audio block, when a block is longer), and never
   steps back except at a locate or a loop wrap, which show at once. Stopped, it sits exactly on the transport position.
2. **Scroll mode.** "Follow playhead" stays the on/off switch. A second setting chooses how it follows: **Page** (today's
   behaviour, the default) or **Continuous**. It is saved for this computer and holds in the Sequencer, the piano roll and
   the audio editor, during playback and recording.
3. **Continuous.** The playhead advances normally up to the centre of the visible time area, then stays still there, on
   one pixel, while the music scrolls. At the start of the project the view cannot scroll further left, so the
   playhead travels to the centre first. Past the last part the timeline grows, as it does for pages.
4. **Playhead away from the centre** (Play or a locate while it is right of the centre or out of view): the view
   glides to centre it over `slow` (250 ms); with Reduce Motion it lands at once. A playhead left of the centre and in view travels to it, as from the start.
5. **Manual scroll.** Any scroll by hand pauses the following, also with the playhead still in view. It resumes
   without a jump when the playhead reaches the centre, or at the next Play or locate. A zoom does not pause it: the
   playhead stays centred. While recording a scroll does not pause it (as today).
6. **Drags.** While a mouse button is held on the music the view does not scroll by itself; on release it follows
   again as in point 4, unless a manual scroll had paused it.
7. **Loop.** While the playhead is inside an active loop that is wholly visible, the view stays still and the playhead moves
   in it. A loop wider than the view scrolls, and the view returns to its start at every pass. A project that fits in the view
   does not scroll either, until the playhead leaves it.
8. **Audio editor.** It has its own time axis, which Page never moved and still does not. In Continuous it follows while
   the playhead is in the parts it shows, and waits otherwise.
9. **Page mode** keeps its rules: where it jumps, when a manual scroll pauses it and when it resumes.

## Interface

No new component. Settings › General, under "Follow playhead": a row **Scrolling** with the kit's segmented control,
*Page | Continuous*, disabled while Follow playhead is off, caption "Page jumps when the playhead leaves the view; Continuous keeps it at the
centre and scrolls the music". Command **Continuous scrolling** (View category, no default key, available
while Follow playhead is on; the status row says on or off), so it is in Actions, Commands search and the keyboard shortcuts.

## Implementation

- `Source/PlayheadMotion.h`, plain and tested without a device. `PlayheadClock`: from the frame's timestamp and the engine's audible
  position it returns the position to draw. It runs with the frame clock, corrects gently towards the engine,
  and lands at once on a jump. `ScrollFollow` decides where the
  view goes. Message thread only; the audio thread is untouched.
- `ProjectSession::playheadSeconds` reads the engine's live audible position (`EditPlaybackContext::getAudibleTimelineTime`, an atomic),
  less the Monitor FX latency as now, only for the picture. Edits, recording and locates keep the transport's position.
- `MainComponent`'s existing per-frame callback (`readoutFrames`) moves the playheads and the view (`MainComponentPlayhead.cpp`). The 30 Hz timer
  keeps what does not need every frame: sounding keys, automation values, recording previews, status.
- The two settings are read once and kept in the engine host, for every open project.
- At the centre the playhead is drawn at the beat of a whole pixel, as the view scrolls by whole pixels, so it does not
  tremble in any view.

## Acceptance

1. Automatic, clock: with blocks of 64 to 2048 samples and 60, 120 and 144 Hz frames, steps are even, never backwards,
   and stay within 50 ms of the engine; a locate, a loop wrap, a start, a stop and a stalled device behave as in point 1.
2. Automatic, view: centre, start of the project, growth past the end, manual scroll pause and resume, zoom, drag, short and
   wide loops, recording, Page unchanged, the setting saved and the command registered.
3. Headless, `Audio.clefproject` at 2560×1440: a playing frame, playhead only and scrolling, has a median under 6.9 ms.
4. By the composer on the 144 Hz monitor: the playhead glides; continuous scrolling is fluid in the Sequencer and in the
   Editor, with no tremble, and without new audio dropouts.
