# F11 — Keep master MONO out of deliveries

Extends [D29](D29-Master-Track.md), [D60](D60-Monitor-FX.md) and [D80](D80-Render-Mixdown-Stems.md). [Evidence](../Evidence/F11-Mono-Monitoring.md).

## Contract

Master MONO is an audition switch. Preserve its (L+R)/2 fold, shared click-free ramp, folded master meter, shortcut, undo, project state and existing projects. Keep intentional width, pan, track mono and insert processing in the mix. Exclude the audition fold from mixdown, stems, freeze, bounce and glue in every mode. A separate mono export option is outside this fix.

Trace MasterMonoPlugin and the track-owned master chain. The fold must work when Monitor FX is off. Check master output selection, multiple monitor pairs and their latency. Avoid changing the document, visible switch, undo history or live monitoring during export. Review audio-thread ownership together with F13.

## Acceptance

Render a hard-left tone, decorrelated stereo and opposite-polarity L/R with MONO on and off. Deterministic float exports must null to numerical precision with unchanged channel count and timing. Verify live fold and meter, stereo restoration, saved MONO on reopen, Render Again, cancellation and errors. Run Transport, RenderPlayback, FreezePlayback and BouncePlayback. Listen through the actual device with Monitor FX both enabled and disabled.
