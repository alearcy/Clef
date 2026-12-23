# D142 — A project document without leftover and repeated state

Status: DONE. Direction from the composer, 2026-12-23: keep the state inside `Project.xml` once leftovers and
copies are gone, unless that harms saving. [History and evidence](../Evidence/D142-Compact-Project-Document.md).

Builds on [D05](D05-Audio-Editing.md) (the package), [D87](D87-ARA-Support.md) (ARA edits) and
[D108](D108-Session-Recovery.md) (recovery copies); they stay true unless changed here.

## Behaviour

- **Leftover ARA edits are not saved.** A part that is not in ARA and names no ARA plugin keeps its old edits only for
  undo, which ends when the project closes. The open session keeps them, so undo still brings them back after a save.
  A rendered or sleeping part keeps its edits.
- **An ARA plugin no part names is not saved.** The project holds one document per ARA plugin; it goes with the last part
  that names the plugin, live, rendered or sleeping. The open session keeps it for undo. If any part in ARA does not say
  clearly which plugin it uses, every document stays.
- **Repeated state is saved once.** Equal values of 64 KB or more (ARA edits of the copies of a part, one impulse response
  on several tracks) are written once, in a `SHARED` element at the end of the document; each owner names the value it
  uses. Opening gives every owner its value back before the project is built: nothing else in the app knows about it.
- This holds for projects, templates and recovery copies. Presets are unchanged.
- **Compatibility.** Every project opens as before and shrinks on its next save. Only a document with a `SHARED` element is
  marked schema 4: older versions of Clef refuse it with "Unrecognised format" instead of opening it without those
  edits. All others stay at schema 3 and still open in older versions.
- A document that names a shared value it does not hold is damaged and is refused with a message.

## Implementation

`Source/DocumentState.h`: `compact` runs on the XML before it is written (`writeXmlDirect`, which the save, the recovery
worker and the templates use), `expand` after it is read (`readDocument`). Schema 4 exists only on disk.

## Resolved points

- State stays in `Project.xml` instead of separate files of the package. Without leftovers and copies the composer's
  114 MB project was 43 MB and its document written in 134 ms instead of 347 ms (now 11 MB, without the unused plugin); separate files would take 22 ms, or
  about 70 ms when a state changed, and add files that can go missing. To reconsider if projects grow (`TECH_DEBT.md`).

## Acceptance

1. Automatic: unused ARA plugins, equal and different large values, values under the threshold and leftover edits, saved and reopened; a
   template and a recovery copy too; without equal large values the document stays at schema 3.
2. Automatic: a missing or malformed shared value is refused, and the open project stays as it was.
3. Automatic (`needs-melodyne`): Remove ARA, save, undo brings the edits back; a rendered part returns to its plugin after
   reopening.
4. Measured on a copy of `Audio.clefproject`: below 45 MB, every part and its edits kept.
5. By hand, composer: the real project opens, its Melodyne edits play and can be edited, then save and reopen
   (no part of it is in RePitch any more).
