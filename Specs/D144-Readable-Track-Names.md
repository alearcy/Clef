# D144 — Track names that stay distinguishable when shortened

Status: IMPLEMENTED; the composer's check (acceptance 4) is open.
[History and evidence](../Evidence/D144-Readable-Track-Names.md).

Mockup: [Track names (D144)](https://claude.ai/artifact/BQL9DufDD66cEHSux7zS15), source in `UI/Mockups/D144`.

Builds on [D19](D19-Track-Controls.md) (header columns), [D101](D101-Track-Search-Band.md) (search highlight),
[UI10](UI10-Component-Library.md) (mixer strip) and [UI11](UI11-Interface-Fixes.md) (text is never squeezed); they stay
true unless changed here.

## Goal

Tracks such as "Violins I Legato", "Violins I Staccato" and "Violins II Legato" stay different at a glance in the track
headers and in the mixer. Today both cut the end of the name, where the difference usually is: about 110 px remain in a
320 px header, 72 px in a narrow one or in nested rows, and 74 px in a mixer strip.

## Behaviour

1. **A name that fits is never changed.** The rule depends only on the name, the font and the room, never on other tracks.
2. **Shortening**, each step only until the name fits:
   1. The instruments whose first letters collide take their usual abbreviation, in English and Italian: violins `Vln.`,
      violas `Vla.`, cellos (violoncello) `Vc.`, contrabasses `Cb.`, contrabassoons `Cbn.`.
   2. The longest word loses letters from its end and takes a full stop, down to three letters, again and again.
      Words of four letters or fewer stay whole.
   3. The full stops go, then the words shrink further, down to one letter.
   4. Only then the middle of the result is replaced by "…".
   Words with a digit ("1-2", "a4") and Roman numerals (I to XXXIX, in capitals) are never cut by steps 1 to 3.
3. **Headers.** Track, bus, FX return and folder names follow the rule on their one line.
4. **Mixer strips.** The name box is 36 px high instead of 22, on every strip, and the fader gives up the 14 px. A name
   that does not fit on one line breaks at a space into two; the break that loses the fewest letters wins, then the most
   even one. A number or numeral stays with the word before it ("Violins I / Legato") when there is another break. Each
   line then follows the rule. Folder bars follow it on one line; "BUS" stays whole after the name.
5. **The full name** is in the tooltip wherever a name is shortened, headers included (they have none today). Renaming, menus,
   accessibility titles, search and export always use the full name.
6. **Search highlight.** When the shown text still contains the match, the match is washed; otherwise the whole shown name is.

Out of scope: a hand-written short name, the channel strip, part names, the piano roll and the lists.

## Interface

No new command, setting or project data. `composer::style::shortenName` and `shortenNameLines` live in the kit; `ChannelNameLabel`
paints one or two lines. The shortened text is kept per name, font and width, so scrolling shapes nothing again.

## Acceptance

1. Automatic, rule: the examples above differ from each other at 72 px; numbers and numerals survive; a name that fits is
   unchanged; the result never exceeds the room; empty, one-word, bracketed, accented and very long names are safe.
2. Automatic, views: a header tooltip gives the full name only when shortened; strips have a 36 px name box; renaming
   shows and saves the full name; the search highlight follows point 6.
3. Snapshots of the real headers and mixer match the mockup (`UI/Library/snapshots/track-names-headers.png`, `track-names-mixer.png`).
4. By the composer: the tracks of a real template are told apart at a glance in both views.
