---
name: Articulation band
kind: view
status: app-local
source: [Source/PianoRollArticulations.h]
snapshot: snapshots/articulation-band.png
---

# Articulation band (D63)

Between the locator band (or, D78, the piano roll's Transpose row when shown) and the note grid. A 24-pixel `panel` header with fold chevron, rack/Split
name and the current articulation in `secondary`, starting at the grid's left edge (D155: the key column holds the
[note preview](piano-roll.md) switch); 4 pixels under it, one 20-pixel row per
articulation of the track's single Articulation Split, names 11-px `secondary` in the fixed caption
column (grows up to half the roll width); 8 pixels before the note grid. With no articulations, a single 24-pixel message
replaces the rows and their padding. Held spans in the track (or
row) colour, configured defaults subdued, explicit starts with a grip, selection oxblood with an
`accent` edge. A direction whose abstract articulation the Split lacks (D129) plays Sustain and draws in
`danger`, with a tooltip naming the missing articulation and the row that plays. Draw inserts, Select moves, Erase deletes; snaps to note attacks of the active part,
Alt free, Escape cancels. Rows scroll within a bounded height. Visual reference:
`UI/Mockups/D63-Articulation-Lanes.html`.
