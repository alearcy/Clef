# D152 — Overlap shadow on the top part's cut edge

Status: IMPLEMENTED 2026-12-28 — spec and mockup (`UI/Mockups/D152/OverlapShadow.html`) approved by composer; automated checks and real-component snapshot (`UI/Library/snapshots/part-overlap-shadow.png`) pass; composer check in running app pending.
[History and evidence](../Evidence/D152-Part-Overlap-Shadow.md).
Builds on [D03](D03-Arrangement.md) (arrangement parts), [D70](D70-Fades-And-Crossfades.md) (audio crossfades),
[D79](D79-Glue-Tool.md) (Glue tool) and [UI09](UI09-Soft-Shadows.md) (soft shadows).

## Goal

When two parts overlap on the same track — especially two MIDI parts or two non-crossfaded audio parts that share the
track's colour — the boundary where the top part starts or ends over the lower part is hard to spot at a glance. A
subtle directional shadow cast from the top part's cut edge onto the exposed part underneath makes the layering
immediately readable so the composer can see where each part begins and ends and decide whether to trim or glue them.

## Behaviour

1. **Applies to overlapping parts on the same track.** MIDI–MIDI, audio–audio (without an active crossfade on that
   edge) and mixed MIDI–audio overlaps all follow the same rule.
2. **Paint order defines top and bottom.** Parts keep their existing arrangement paint order (muted parts first, then
   active parts in Tracktion order; lifted parts during a move drag already carry `paintLiftShadow` and are excluded
   from the static overlap shadow).
3. **Cut edges that cast a shadow.** Given a lower part $A$ spanning $[a_0, a_1]$ and a higher part $B$ spanning
   $[b_0, b_1]$ on the same track with strict overlap ($\min(a_1, b_1) > \max(a_0, b_0) + \varepsilon$):
   - **Left cut edge** ($a_0 < b_0 - \varepsilon$ and $b_0 < a_1 - \varepsilon$): $B$'s left edge casts a shadow to
     the **left** onto the exposed portion of $A$.
   - **Right cut edge** ($a_0 < b_1 - \varepsilon$ and $b_1 < a_1 - \varepsilon$): $B$'s right edge casts a shadow to
     the **right** onto the exposed portion of $A$.
   - Adjacent parts that merely touch ($a_1 = b_0$) have no overlap and cast no shadow.
   - A part completely buried under $B$ ($a_0 \ge b_0$ and $a_1 \le b_1$) has no exposed edge beside $B$ and receives
     no shadow (muted buried pieces keep D106's "N muted below" badge).
4. **Audio crossfades (D70) take precedence.** If $B$'s left edge carries an active D70 crossfade (`crossfadeOn()`),
   D70 already paints the crossfade X and shaded overlap, so the overlap shadow is omitted on that edge. If the
   crossfade is removed (summing overlap), the overlap shadow appears normally.
5. **Live during trim and resize.** While trimming or resizing a part in the arrangement, the overlap shadow updates
   live from the preview bounds so the composer sees the overlap appear and disappear as the edge crosses another part.
6. **No document, playback or command changes.** Pure visual cue in the arrangement timeline; no schema change, no new
   command, no audio-thread impact.

## Visual proposal (UI Library)

- **Kit primitive (`ComposerStyleKit`):** `composer::style::paintOverlapEdgeShadow(juce::Graphics&, juce::Rectangle<float> lowerPartBounds, float edgeX, bool castLeft)`
  (documented in `UI/Library/components/shadows.md` and `UI/Library/views/arrangement.md`).
- **Geometry:**
  - Cast width: `10 px` (clamped to the exposed width of the lower part on that side of the cut edge, never wider than
    the exposed stretch).
  - Clipped strictly to the lower part's rounded rectangle (`controlRadius`), so the shadow never spills onto the empty
    canvas above/below or past the lower part's outer edge.
  - Painted directly after the lower part and before the top part, so the top part sits crisply over the cast edge.
- **Tone (theme-aware, calm workstation contrast):**
  - Horizontal linear gradient from the cut edge fading smoothly to transparent over `castArea`:
    - Dark themes: `black` at `42 %` → `0 %`, plus a `1 px` hairline at the cut edge in `black` at `55 %`.
    - Light themes: `black` at `24 %` → `0 %`, plus a `1 px` hairline at the cut edge in `black` at `30 %`.
  - Works on every track colour, selected parts (`selectedPart` light blue body) and compact rows without hiding notes,
    waveforms or title captions.

## Invariants

- Purely visual; never alters Tracktion clip order, playback, hit-testing, selection, fades or glue semantics.
- Zero heap allocations or offscreen image blur per part; uses a direct linear gradient and clip region so painting
  scales cleanly to 100+ tracks (D10 scale).
- Never bleeds outside the lower part's bounds onto the timeline canvas.

## Acceptance

- **Automated (`ComposerStyleTests` + `ProjectSessionTests` / arrangement UI checks):**
  - `paintOverlapEdgeShadow` darkens pixels adjacent to the cut edge and fades smoothly to unchanged pixels beyond
    10 px, in both dark and light themes.
  - Two overlapping MIDI parts on the same track darken the exposed pixels of the lower part directly left of the top
    part's start (and directly right of the top part's end when the top part ends inside the lower part), while leaving
    the canvas outside the part untouched.
  - Adjacent (non-overlapping) MIDI parts cast no shadow.
  - Overlapping audio parts with an active D70 crossfade do not cast the overlap shadow on the crossfaded edge; with
    fades removed, they do.
- **Visual snapshot & composer acceptance:**
  - Render real-component snapshot (`UI/Library/snapshots/part-overlap-shadow.png`) showing MIDI–MIDI overlap (left
    cut, right cut / nested overlap), touching parts (no shadow), and audio crossfade vs summing overlap, in both dark
    and light themes, and verify in the running app.
