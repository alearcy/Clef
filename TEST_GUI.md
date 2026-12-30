# Provare la GUI

## Bounce in place (D82)

1. Selezionare una o più parti (MIDI con strumento, o audio) e premere **⌃B** (anche: menu della parte, Edit › Bounce in Place…, Commands). Si apre la finestra "Bounce in Place": a destra il conteggio ("3 parts on 2 tracks"), Destination, Signal con la didascalia, Tail, Cancel e Bounce ↩.
2. **New track · Post-insert**, Bounce: compare il riquadro "Bouncing 1 of N" con una riga per parte (Esc annulla: nessun file, nessuna modifica). Alla fine sotto la traccia c'è "<nome> Bounce", traccia audio con una parte audio per ogni parte, selezionate; le parti sorgente sono mutate (tratteggiate, "· Muted"), la traccia no. La riga di stato dice "Bounced N parts to M new tracks." **Ascolto**: identico a prima; fader, pan e mandate sono copiati sulla nuova traccia, gli insert no (sono nel file).
3. **Instrument** con New track: la nuova traccia ha anche le copie degli insert. **Post-fader**: compare "Sends are not copied.", la nuova traccia parte a 0 dB al centro, senza insert né mandate.
4. Coda: con uno strumento con release o un riverbero in insert, Tail a 4 s. La parte audio è più lunga della sorgente quanto dura la coda udibile (una coda silenziosa non allunga la parte); le code che si sovrappongono alla parte seguente si sommano, senza crossfade.
5. **Replace part**: Post-insert e Post-fader sono grigi (il tooltip dice perché), Instrument è acceso. Bounce: la parte MIDI diventa audio sulla stessa traccia, stesso nome e colore; insert, fader e mandate continuano ad agire. La coda si ferma dove inizia la parte successiva (trascinare il bordo destro la recupera). **Ascolto**: identico. Un solo Annulla riporta il MIDI.
6. **Bounce in Place Again** (menu della parte, Edit, Commands; grigio prima del primo bounce del progetto): rifà il bounce con le ultime scelte, senza finestra. Riaprire la finestra: propone le ultime scelte, anche dopo salva e riapri.
7. Menu contestuale di una traccia (anche con più tracce selezionate) › Bounce in Place…: il conteggio riguarda tutte le parti delle tracce selezionate, qualunque parte sia selezionata. Con una traccia congelata o una MIDI senza strumento nella selezione: riga rossa "Skipped: Harp (frozen) · Choir (no instrument)" e il resto viene fatto.
8. Rifiuti senza finestra, con il call-out: solo tracce congelate ("Track is frozen. Unfreeze to edit."), solo MIDI senza strumento ("… has no instrument to bounce.").
9. Sotto un transpose globale: dopo il bounce l'altezza è quella di prima (una volta sola) e la parte segue ancora il transpose.

## Colla (D79)

1. Riga strumenti dell'arrangiamento: dopo le forbici c'è il tubetto di colla (tasto **J**; tooltip "Glue tool  (J)"). Il puntatore diventa il tubetto, con la punta sulla goccia.
2. Su una traccia MIDI con tre parti (una staccata): premere sulla prima e trascinare sopra la seconda. Le parti toccate hanno il bordo bianco, la banda colorata copre dall'inizio della prima alla fine dell'ultima, il chip dice "→ 1 MIDI part". Al rilascio: una parte sola, note al loro posto (anche sovrapposte), automazione di regione spostata; un solo Annulla torna indietro.
3. Un click su una parte senza trascinare la unisce alla successiva della stessa traccia; sull'ultima parte non fa nulla.
4. Trascinare attraverso più tracce: ogni traccia si incolla per conto suo; una traccia con una sola parte toccata mostra "1 part crossed · nothing to glue" e resta com'è.
5. Parti audio con gain, gain line, fade, stretch o reverse, e un vuoto tra loro: **Glue Parts** (⌘J, anche nel menu della parte e in Edit). In basso compare la riga "Rendering … · 1 of 1 track" con barra e percentuale; poi una sola parte audio, file "… Glue.wav" nella cartella Audio del progetto. **Ascolto**: suona identica a prima, con insert e fader della traccia applicati una volta sola (non doppi).
6. Durante il render premere **Esc** (o Cancel): nessun file nuovo, nessun passo di annullamento, parti intatte.
7. Una parte audio che fa crossfade con una vicina non incollata: dopo la colla il crossfade resta (fade sul bordo della nuova parte), senza buco di volume.
8. Su una traccia MIDI con strumento e una parte audio: selezionare una parte MIDI e una audio, ⌘J. Compare "Glue <traccia> to audio?" con Cancel e "Glue to Audio ↩". Cancel non cambia nulla. Glue to Audio: una parte audio con lo strumento renderizzato più l'audio. **Ascolto**: stesso suono e stesso tempo di prima, coda tagliata alla fine dell'ultima parte; provare anche uno strumento con latenza (sampler con look-ahead).
9. **Sotto un transpose** (es. +3 dalla battuta 1): incollare parti audio, e una parte MIDI con una audio. **Ascolto**: dopo la colla suonano alla stessa altezza di prima (+3 una volta sola, non +6). Poi spostare o togliere il transpose: la parte incollata lo segue.
10. Rifiuti nella riga di stato, senza cambiare nulla: durante la registrazione, file mancante, parte in ARA, traccia ibrida senza strumento o con strumento in quarantena.

## Freeze (D81)

1. Su una traccia con parti (MIDI con strumento, audio o ibrida) il pulsante con il fiocco sta tra monitor e M, uguale a M e S. Bus, FX, cartelle e master non lo hanno. Su una traccia vuota è grigio e il tooltip dice perché.
2. Click sul fiocco: compare il riquadro "Freezing 1 of 1" (Esc o File › Cancel Render annulla). Alla fine il fiocco è acceso (verde, glifo scuro), le parti sono attenuate, arm e monitor sono grigi. La traccia suona come prima: fader, pan, mandate, mute e solo funzionano.
3. Con più tracce selezionate il click su una di esse le congela tutte, una riga per traccia nel riquadro; un solo Annulla le scongela tutte.
4. Click su una parte congelata: non si seleziona e compare "Track is frozen. Unfreeze to edit.". Doppio click, trascinamento, forbici e gomma non fanno nulla.
5. Channel strip, INSERTS: la riga "FREEZE POINT" sta dopo l'ultimo insert; trascinarla tra gli insert (la barra verde mostra dove cade), anche subito sotto Plugin. Con la traccia congelata gli slot sopra il punto sono piatti con "· frozen" e non si aprono; quelli sotto restano attivi; la linea diventa continua e non si sposta.
6. Mixer: lo stesso pulsante nella riga di M e S.
7. Monitor attività: dopo il freeze di una traccia con una libreria campionata la memoria dell'app scende; dopo Unfreeze risale e lo strumento ha lo stesso suono e le stesse impostazioni.
8. Cambiare il tempo (o la trasposizione globale, o gli accordi seguiti dalla traccia): al rilascio compare "… no longer matches the project" con Later, Unfreeze, Refreeze now. Later lascia un "!" rosso sul pulsante; Commands › Refreeze Stale Tracks lo rifà. Annullare la modifica toglie il "!".
9. Salvare, chiudere, riaprire: la traccia è ancora congelata e i suoi plugin non vengono caricati (apertura più rapida). File › Render con una traccia congelata non ricarica nulla.
10. Chiudere il progetto, cancellare il file in `<progetto>.clefproject/Frozen/`, riaprire: avviso "1 frozen track was unfrozen" e la traccia suona di nuovo dal vivo.
11. Settings › Render › Freeze tail: slider 0–30 s; vale dal prossimo freeze (code di riverbero non tagliate).

## Render (D80)

1. **File › Render…** (⌥⌘R) apre la finestra "Render — <progetto>" con le impostazioni dell'ultimo render (o il primo preset). A sinistra le sorgenti: Master mix, tracce, bus, FX e cartelle con il triangolo; una traccia muta è grigia con la M rossa e parte senza spunta. **Selected tracks** spunta le tracce selezionate nell'arrangiamento, **None** toglie le stem.
2. Range: Project, Loop, Selection (con parti selezionate), Markers (con marker di range; i marker a punto non contano). Il pulsante non disponibile è grigio e il tooltip spiega perché; la didascalia mostra i tempi o i nomi dei cue. Il bottone in basso dice "Render N files" e cambia con sorgenti e range.
3. Formato: WAV, AIFF, FLAC, MP3 (grigio senza LAME; il percorso si imposta in Settings › Render). FLAC non permette 32-bit float. Dither attivo solo a 16 e 24 bit. Normalise: Peak con target e True peak, LUFS con target e ceiling, "One gain for all stems". Numeri sempre con slider (doppio click sul valore per scriverlo).
4. Nome: il campo accetta token; i pulsanti `$project`… li inseriscono al cursore; sotto l'anteprima dei primi file. **Choose…** cambia cartella (di default `Renders/` accanto al progetto).
5. **Save** salva un preset con nome (stesso nome = sostituisce); il menu Preset lo riapplica. Salvare e riaprire il progetto: preset e ultime impostazioni restano.
6. **Render**: la finestra si chiude, compare il riquadro "Rendering N of M" con barra totale, file fatti (✓), quello in corso con la sua barra e quelli in attesa. **Esc** o Cancel: i file finiti restano, quello parziale sparisce, la riga di stato dice "Render cancelled · N files finished.". Durante il render l'unico comando attivo è **File › Cancel Render**.
7. Fine: riepilogo con numero di file, durata, dimensione, formato e avvisi (picchi sopra 0 dBFS). **Reveal in Finder** apre la cartella (anche da solo se l'opzione è attiva). Con "Import as new tracks" (un solo range) i file arrivano come nuove tracce audio all'inizio del range; un Annulla le toglie.
8. **File › Render Again** rifà l'ultimo render senza finestra. Se i file esistono chiede una volta: Cancel, Keep both (aggiunge " 2"), Replace all.
9. **Ascolto**: il Master mix suona come la riproduzione, senza Monitor FX anche se attivo. Le stem di traccia sono il solo canale (insert, fader, pan, automazione), senza mandate e senza master; la stem di un bus contiene le tracce che ci arrivano; la stem di una cartella somma i suoi canali. Una traccia muta spuntata a mano esce lo stesso; il solo non cambia nulla.
10. **Import in un'altra DAW o NLE**: le stem di un range hanno tutte la stessa lunghezza (range più coda) e partono allo stesso istante; allineate a zero devono coincidere con il mix (con master neutro e senza insert sul master).
11. Real time: stessa durata del brano, non si sente; i file sono uguali a quelli offline.
12. MP3: al posto della profondità compaiono 128 · 192 · 256 · 320 kb/s. Dopo l'ultimo file il riquadro mostra "Finishing N of M" invece di restare fermo al 100 %.
13. Cliccare il pulsante S di una traccia (e toglierlo), poi Render; durante il render e sul riepilogo premere Return o Spazio: nessuna traccia va in solo, Return chiude il riepilogo.

## ARA con Melodyne (D87)

Prima volta soltanto: Settings › Plugins, togliere Melodyne dall'elenco e rifare la scansione VST3 (la scansione fatta prima di D87 non registra l'estensione ARA; finché non si rifà, "Edit with ARA Plugin" resta grigio).

1. Importare una voce o uno strumento solista su una traccia audio. Tasto destro sulla parte › **Edit with Melodyne**: sulla parte compare "Melodyne" dopo il nome, il pannello inferiore si apre con l'editor di Melodyne e le note analizzate; intestazione con nome del plugin, traccia e parte.
2. Play: il cursore di Melodyne segue il trasporto; Spazio fa Play/Stop anche con il fuoco dentro Melodyne. Trascinare l'altezza di una nota: si sente subito in riproduzione.
3. Ascolto del gain: alzare una nota con lo strumento ampiezza di Melodyne, è più forte delle vicine; poi Normalise o il gain della parte abbassano tutte le note insieme e la differenza resta.
4. Pulsante detach nell'intestazione: l'editor passa in una finestra plugin e l'icona mostra la freccia che rientra; chiuderla (o ripremere il pulsante) lo riporta nel pannello. Selezionare una parte MIDI: torna il piano roll con la sua altezza di prima.
5. Mettere in ARA una seconda parte e selezionarla: la vista di Melodyne passa a quella parte.
6. Control-drag sul bordo della parte ARA (stretch): niente barra di preparazione, la parte suona allungata da Melodyne.
7. Copia, duplica e taglia (T) una parte con modifiche di Melodyne: ogni pezzo conserva le modifiche. Annulla e Ripeti funzionano un passo alla volta.
8. **Reverse** su una parte ARA: compare "Render ARA edits first?" sopra l'editor (Melodyne si nasconde finché la domanda è aperta); Escape annulla, "Render and Reverse" scrive un nuovo file "… ARA.wav" e inverte.
9. **Render ARA to Audio**: durante il render compare il riquadro "Rendering ARA to audio…" con la barra; poi la parte suona come prima da un file nuovo e il nome "Melodyne" resta, più tenue. **Edit with Melodyne** sulla stessa parte la riporta in Melodyne con tutte le modifiche, anche dopo salva/riapri e dopo averla accorciata o allungata; se nel frattempo è stata invertita va prima invertita di nuovo. **Remove ARA** su una parte renderizzata dimentica le modifiche e tiene il file renderizzato; su una parte ARA torna al file originale.
10. Salvare, chiudere e riaprire: le parti ARA tornano con le note e le modifiche, senza nuova analisi.
11. Plugin non disponibile: tasto destro su una parte ARA › **Quarantine plugin**: tutte le parti di Melodyne suonano l'audio originale, mostrano il badge rosso con il nome del plugin, il pannello mostra l'avviso con Remove ARA. Tasto destro › **Release plugin from quarantine**: le parti tornano in Melodyne con le modifiche.
12. Commands (lente): "ara" mostra Edit with Melodyne, Render ARA to Audio, Remove ARA; in Settings › Keyboard shortcuts si può assegnare un tasto e i menu lo mostrano.

## Quarantena dei plugin (D88, stadio A)

1. Tasto destro su uno slot insert con un plugin caricato › **Quarantine plugin**: lo slot diventa grigio con contorno e triangolo rossi e nome in rosso, il power è spento e non cliccabile, l'audio passa come se l'effetto non ci fosse. Sullo slot dello strumento (FX 1) la traccia tace. Stesso aspetto sulla strip del mixer e, per un plugin dentro un rack, sul nodo.
2. Il tooltip dello slot e il clic sinistro dicono il motivo; nessuna finestra del plugin si apre.
3. Salvare, chiudere e riaprire il progetto: compare il pannello "N plugins are quarantined" con plugin, posizione e motivo. Invio o Continue lo chiude; "Show quarantined plugins…" apre Settings › Plugins.
4. Settings › Plugins › Quarantined plugins: selezionare la riga, **Release**: lo slot torna caricato con preset e parametri di prima. **Retry** fa lo stesso solo se il plugin si carica davvero.
5. La quarantena vale per tutti i progetti: un altro progetto che usa lo stesso plugin lo apre in quarantena finché non viene rilasciato.
6. Commands (lente): cercare "quarantine" mostra i quattro comandi; in Settings › Keyboard shortcuts si può assegnare un tasto e il menu dello slot lo mostra.
7. Da provare con un plugin che fallisce davvero, se disponibile: un plugin installato che non si carica finisce in quarantena da solo ("Failed to load") e la riga di stato lo dice; un plugin non più installato resta "(missing)".

## Richieste 10–16 del 2026-11-11 (D99)

1. **Count-in**: chip COUNT dopo il metronomo; scegliere 1 bar. Rec: si sente solo il click per una battuta, poi parte la registrazione dal playhead. Con "Also on Play" anche Play conta (non con il loop attivo). Stop durante il count-in lascia il playhead al punto di partenza.
2. **Settings › General › Follow playhead**: in play l'arrangiamento e il piano roll girano pagina quando il playhead esce dalla vista; spento, restano fermi.
3. **Settings › General › Open plugin on load**: caricare un instrument o un effetto apre subito la sua finestra; spento, serve il doppio click sullo slot.
4. Il pulsante Commands è una lente subito a sinistra di MONITOR FX.
5. Menu contestuale traccia MIDI: "Show Take Lanes" sempre presente (grigio sotto due take) e "New Take".
6. Menu File: New, Open, Save, Save as, Close (⌘W). Close chiede di salvare e mostra il chooser.
7. Selezionare una parte, Takes: New take (Commands o menu traccia): la parte diventa muta, si aprono le take lane con una take vuota; le note disegnate vanno nella nuova take; un Annulla ripristina.

## Settings, avvio e correzioni del 2026-11-09 (D96, D97)

1. Menu dell'app: c'è solo **Settings…** (⌘,). Si apre sulla categoria usata l'ultima volta; scrivere "latency" lascia Audio (3) e Plugins (1); un risultato apre la sua pagina; Escape svuota la ricerca, un secondo Escape chiude. Audio settings (⌘⌥,), Configure keyboard shortcuts e Discover plugins aprono la stessa finestra sulla loro pagina.
2. **File > Nuovo**: nessuna traccia, nessuna parte.
3. Salvare un documento con plugin, chiudere e riaprire l'app: compare "Opening last session" con nome, percorso e plugin, poi la sessione. Con Settings › Startup spento, o con il file spostato, si apre una sessione vuota e la riga di stato spiega perché.
4. Piano roll: la rotella sui tasti del keybed scorre in verticale (⌘-rotella zooma). La velocity lane ha lo stesso fondo scuro delle lane CC. Una lane CC continua con un solo punto disegna una linea piatta fino al bordo destro.
5. Legato: selezionare più note (anche l'ultima della selezione) e premere Legato: ogni nota selezionata che ha una nota successiva nella parte si allunga fino a lei più l'overlap.
6. Colori casuali: menu della traccia › Random Track Colour(s) sulle tracce selezionate; menu della lane di automazione › Random colours; nell'Articulation Split, menu del colore di una riga › Random colours for all rows. Un solo Annulla per ciascuno.
7. Ricerca plugin: nei menu FX 1, Audio effects (anche prima/dopo uno slot), New FX send, Monitor FX e Add node del rack la prima voce "Search…" apre la lista con filtro.

## Ombre morbide (UI09)

1. Trascinate una o più note nel piano roll e una o più parti nell'arrangement: appena si spostano devono "sollevarsi" con un'ombra morbida sotto e passare sopra le altre; un semplice clic, un resize o il disegno non mostrano ombra.
2. Fader e manopole hanno sempre la loro ombra, anche fermi; l'ombra della manopola del pan non è tagliata sotto.
3. Sotto la barra di trasporto c'è una sfumatura scura breve nel margine, mai una linea; a destra del channel strip nessuna ombra.
4. La manopola Width ha la stessa dimensione e ombra del pan, senza stanghetta: un ventaglio che si apre da una sola linea (0%) a 60° per lato (100%) e scorre morbido al doppio clic o cambiando traccia.
5. I tasti neri del keybed proiettano un'ombra leggera sui bianchi.
6. Paint con lunghezza nota 1/4 e griglia 1/16: le note sono da 1/4, una dopo l'altra, senza sovrapposizioni.
7. Il channel strip non ha bordi colorati; con un colore traccia personalizzato ha la stessa tinta tenue della header.
8. Scroll, zoom e playback restano fluidi durante il drag.

## Chrome, menu e trasporto (UI07)

1. In alto: barra dei menu **File** / **Edit**, poi la barra di trasporto disegnata con le icone back-to-start, play, stop, record, loop, e l'ingranaggio dei settings all'estrema destra. A destra dei menu il nome del documento con `*` quando ci sono modifiche.
2. **File**: Nuovo, Apri, Salva, Salva come, separatore, Importa MIDI, Esporta MIDI. **Edit**: Annulla, Ripeti, separatore, Copia, Incolla, Duplica, Elimina. Le voci devono mostrare le scorciatoie correnti e disattivarsi quando l'azione non è disponibile (per esempio Annulla senza storia, Incolla senza appunti). Se rimappate una scorciatoia da **Keyboard...**, il menu deve mostrare la nuova combinazione.
3. **Ingranaggio**: contiene **Audio settings** e **Configure keyboard shortcuts**. È l'unico punto per queste due superfici.
4. Trasporto: play/stop, back-to-start, record e loop sono solo icone senza etichette; il passaggio del mouse deve mostrare nome e scorciatoia. Il loop deve accendersi in accento e ripetere la parte selezionata (o l'intero arrangiamento se nessuna parte è selezionata). Verificare che dopo Nuovo/Apri il loop sia spento.
5. Barra comandi: **Commands...** a destra dei menu apre la ricerca azioni; ogni strumento e ogni comando dei menu deve comparire nella ricerca.

## Piano roll

1. Aprire `Clef.app` e poi `Examples/PianoRoll.composer` con **File > Apri**.
2. I quattro strumenti sono le prime icone della riga dell'editor: **Select**, **Draw**, **Paint**, **Erase**, nella stessa sequenza del sequencer. Scegliendo Draw/Paint/Erase il puntatore del mouse diventa matita/pennello/gomma (con la punta come punto di clic); **Select** riporta la freccia, il bordo destro di una nota mostra ancora il cursore di ridimensionamento e il righello la mano. Con **Draw**, fare clic nella griglia per inserire una nota; trascinare il corpo per cambiare tempo/altezza, il bordo destro per la durata.
3. Con **Paint**, trascinare orizzontalmente: deve comparire una nota per cella di snap. Un solo Annulla deve togliere l'intera striscia dipinta.
4. Con **Erase**, cliccare o trascinare sulle note: vengono segnate e cancellate al rilascio; un solo Annulla le riporta.
5. Con **Select**, provare il riquadro di selezione. Maiusc+clic aggiunge o toglie una nota; Cmd+A seleziona tutte le note quando il piano roll ha il focus. Il riquadro resta da confermare nell'uso manuale: la simulazione CUA non ha dato una prova conclusiva di questo gesto nella build finale.
6. Provare **Snap**, **Durata**, zoom +/-, **Duplica**, **Elimina**. Cmd+Z annulla, Cmd+Maiusc+Z ripete, Cmd+D duplica. Fare prima clic nel piano roll per dare il focus all'editor.
7. Tab scorre le note.
8. **File > Salva come** per una propria copia `.clefproject`, poi chiudere e riaprire con **Apri**. Provare **File > Nuovo** o la chiusura dopo una modifica: **Annulla** deve lasciare la composizione aperta, **Salva** deve salvare prima di proseguire.

## Progetto e arrangiamento D03

1. Aprire `Examples/Arrangement-D03.composer`: due tracce, due parti, sette note. La seconda parte inizia al quarto 17 (battuta 5). **Parte da editare** sceglie la parte mostrata nel piano roll; i valori delle note restano relativi alla parte.
2. Nel sequencer ci sono solo i quattro strumenti (Select, Draw, Paint, Erase): niente selettori **Parte da editare** / **Traccia**, niente campo **Inizio**, e niente pulsanti `+ Traccia`, `+ Parte`, `Duplica parte`, `Elimina parte`, `Track...`, `+` sotto le tracce. La parte si sceglie cliccandola (o doppio clic per aprirla nel piano roll), la traccia cliccandone l'intestazione. Creare una traccia da **Commands...** ("Add track"), dal menu contestuale dell'intestazione o con doppio clic sulla colonna vuota; creare una parte con **Draw** o con il menu contestuale della timeline.
3. **Paint** nel sequencer: trascinare sulla timeline vuota e verificare che le parti vengano create contigue e allineate alla battuta, con un solo Annulla per l'intera striscia. **Erase**: trascinare sulle parti e verificare che vengano segnate e cancellate al rilascio, con un solo Annulla.
4. Con **Select** trascinare la parte nella timeline: verificare spostamento sulla stessa traccia, su un'altra traccia e undo/redo. Il trascinamento nella timeline usa snap al quarto e una sola transazione al rilascio: questo gesto va ancora confermato manualmente, la simulazione CUA e rimasta inconclusiva.
5. **Duplica** ed **Elimina** sono nel menu contestuale della parte, in **Edit** e nei comandi; la duplicazione crea una copia indipendente subito dopo l'originale e l'eliminazione è annullabile. Modificare le note della copia e controllare che l'originale resti invariato.
6. Salvare una propria copia `.clefproject`, riaprirla e controllare tracce, parti, note e posizioni.
7. **File > Esporta MIDI** salva l'intero arrangiamento. **File > Importa MIDI** apre un nuovo progetto, con richiesta di salvataggio se quello corrente e modificato. Provare anche `Examples/Arrangement-D03.mid`. I confini delle clip restano nel progetto `.clefproject`; il MIDI conserva eventi e posizioni musicali. Importare puo suddividere una traccia in piu tracce per canale.
8. Provare errori senza perdere il lavoro: file MIDI malformato, note senza note-off, metro diverso da 4/4, note sovrapposte dello stesso pitch/canale nella stessa traccia, destinazione non scrivibile. Formati supportati: 0/1 PPQ, tempo 20–300 BPM; export formato 1, risoluzione 9600 tick per quarto. I metadati testuali oltre al nome traccia non sono importati.

Prova CUA del 24 ottobre 2026: nuova traccia/parte e note, cambio parte, movimento numerico sulla stessa traccia, undo/redo, duplicazione, eliminazione, salvataggio e riapertura, esportazione MIDI e reimportazione come progetto non salvato osservati. Errore di sovrapposizione osservato senza scrittura del MIDI. Revisione visiva della finestra standard; dimensione minima, trascinamento delle clip e selezione a riquadro restano prove manuali.

La riproduzione non è ancora disponibile. Trasporto, editing audio, progressioni di accordi e routing restano task successivi. VoiceOver completo e usabilità musicale richiedono ancora prove manuali. Il segnalatore di modifiche è conservativo e può restare acceso dopo undo fino al prossimo salvataggio.

Per segnalare un problema sono utili: gesto o scorciatoia, valori prima/dopo, risultato atteso, risultato osservato e l'eventuale file di progetto di prova.


## D04 — Transport and MIDI output

Follow the [D04 manual acceptance procedure](Specs/D04-Transport.md#manual-acceptance-procedure). Select a MIDI destination connected to an external instrument or software synthesizer; the app contains no synthesizer. GUI actions, listening and physical timing remain pending.

## D08 — Hosted instruments and hybrid tracks

Follow the [D08 manual acceptance procedure](Specs/D08-Hybrid-Instruments.md#manual-acceptance). Select a track using Traccia or a timeline row before changing Instrument or Track MIDI; empty tracks are supported. The installed-instrument lifecycle probes do not establish audible sound, physical routing or user acceptance.

## Moving playhead

Follow the [D04 playhead checks](Specs/D04-Transport.md#moving-playhead--2026-10-25): both views follow the same transport, with a local origin for offset MIDI parts. Verify Stop/Start/seek, zoom/scroll, part changes and dragging during playback.

Click either ruler to move the shared playhead; playback stops before seeking. Follow the [ruler checks](Specs/D04-Transport.md#ruler-click-seeking--2026-10-25), including offset parts, zoom/scroll and click behavior outside the rulers.


## D15 — MIDI recording (user-owned acceptance)

GUI tests are reserved for the user, as requested on 2026-10-25. Follow the [D15 acceptance steps](Specs/D15-MIDI-Recording.md#user-acceptance) and report GUI behaviour and listening separately. Automated software MIDI results are recorded in that specification.

## D26 — FX returns and buses

Follow the [D26 manual acceptance procedure](Specs/D26-FX-And-Bus-Tracks.md#manual-acceptance). Create an FX return and a bus, route two tracks into the bus and send both to the FX return, load an external effect, then check dry/wet, pre/post fader, mute/solo propagation, cycle rejection and disconnect-then-delete. Audible routing and latency remain unverified by automation.

## D27 — Folders and bus folders

Follow the [D27 manual acceptance procedure](Specs/D27-Track-Folders.md#manual-acceptance). Group channels in a visual folder, collapse/expand, save and reopen, then convert the folder to a bus and back. Conversion lists the output changes and refuses when a member route or the bus contents changed; remove-folder and delete-folder are separate actions.

Drag fix round: with playback running, toggle a track's monitoring control and confirm the transport keeps playing. Select several channels, right-click one and choose *Group in folder* / *Move to folder* and confirm every selected channel joins. Drag a channel header between rows to reorder it, drag it under a folder header to join the folder, and drag it out to a position below the folder to leave it; each drop is one undo step. Then convert a folder with a nested folder to a bus and confirm every contained channel (including the nested one) feeds the folder bus.

## UI07 — Chrome, menu, barra di trasporto e strumenti

Procedura completa in [UI07](Specs/UI07-Workspace-Chrome.md): barra menu File/Edit, ingranaggio dei settings (Audio settings, keyboard shortcuts), barra di trasporto disegnata con back-to-start/play/stop/record/loop, loop della parte selezionata, quattro strumenti Select/Draw/Paint/Erase in sequencer e piano roll con Paint ed Erase reali in una sola transazione per striscia, e rimozione dei pulsanti duplicati. Le prove automatiche, le build e i render sono in quella specifica; gesti, ascolto e VoiceOver restano da provare a mano.

## F03 — Window, session and transport

Follow the [F03 manual acceptance procedure](Specs/F03-Window-Session-Transport-Polish.md#manual-acceptance). It covers the launch size of the project window, the editor panel across a reopen, the save-then-quit check, plugin windows that stay in front without taking the transport away, the second Stop press and the play-start caret beside Play.

## D59.1 — FX Racks

Select a track, press **FX Racks** in the status row (or *Toggle FX racks* in Commands) and click **+ New rack**: a box with In and Out appears and the track's inserts list it. Right-click the graph to add Crossover, M/S Encode, M/S Decode, Gain and Mix; drag nodes, drag from an output pin to an input pin to make a cable, click a cable or a node and press Delete; undo each step. Turn a node's power glyph off and see it dim. Change the Crossover's band count and its split knobs, move the Gain fader. Add a VST3/AU effect from *Plugin* and double-click it for its window. Click the rack's insert slot in the mixer: the tab opens on that box. Save, reopen, compare. Listening: split a string section with the Crossover into three compressors and back to Out; an M/S pair with EQs on Mid and Side. See [D59](Specs/D59-FX-Composer.md).

## D59.4 review 3 — FX Racks tab, folding, board 9 nodes

Open **FX Racks** on a track: the panel opens at the tallest the window allows; drag the divider, switch to Mixer and back: each keeps its own height, and so does a saved and reopened project. Add three racks: the newest fills the tab, the others are 32 px spines in chain order with **+ New rack** always at the end. Click a spine: it opens and the other folds; Shift-click a spine: two racks share the width. Try *FX Racks: Fold or unfold rack*, *Focus next rack*, *Focus previous rack* from Commands. On a node, **▾** folds it to one line (power, name, ▸, pins on the edges, tooltip on each pin); **▸** or a double-click on it opens it; *Fold all* / *Unfold all*; undo must not touch folds. With an LFO cabled to a folded node, the "~" chip sits on its header and opens the callout; drag the LFO's hollow pin over a folded node and hold: it opens, drop on a knob, it folds again. The same folds show in the detached window (⧉). Board 9: LFO glyph shapes, one Rate knob (Sync through 1/8, 1/8 T, 1/8 ·; Hz continuous), Retrig and Snap menus; Pump's Rate or Note on the trigger row, Lookahead knob; Arpeggiator in two rows with Rate among the knobs, Order dimmed outside Notes. Listening: the LFO and Arpeggiator rates heard against the grid. See [D59](Specs/D59-FX-Composer.md).

## D110 — Project templates and track presets

Follow [D110](Specs/D110-Project-Templates-And-Track-Presets.md). Save a project with **File › Save as Template…** twice, once with Include parts off and once on; in the chooser's Templates segment check both rows ("Structure only", "Includes parts") and their plugins. Set one as default (context menu), press Cmd-N: the panel opens on Templates with it selected, Escape keeps the document, Return creates an untitled project that asks for a path on Save and copies its audio. Try File › New from Template, New from Default Template, Edit Template… (title "Template: name", Save writes back, Save As leaves template mode). Rename, move and trash a template and a category; trash the default and see the status notice. In the track band's "+" and the empty-space menus of the arrangement and the mixer open **New from Track Preset** and recall a preset; run *Tracks: New from Track Preset…* from Commands. Compare the chooser, the Save dialog and the menus with the approved boards.

## D120 — Printed score and parts

Follow [D120](Specs/D120-Printed-Score.md). On a project with piano, B♭ clarinet, horn in F and strings open **File ›
Score Layout…**. Fill the texts, tick and untick instruments, select two tracks and **Merge**, then **Split**; reorder
by dragging and with ▲▼. Change paper, margins, staff size, bars per system; right-click a bar and add a system and a
page break, then remove them from the Page tab. Switch to a part (transposed, multiple rests) and to a transposed
score; try markers, chords, timecode and the loop range. **Export PDF…** into a folder twice (it asks before
replacing) and **Print…** one part on paper. Save, reopen: the layout is as left, the notes unchanged. Run the three
commands from Commands search and assign a keystroke to one. Judge the printed pages: no collisions, nothing a player
could not read.

## D150 — Instrument output channels

Follow [D150](Specs/D150-Instrument-Output-Channels.md). Load Kontakt with an instrument whose microphones go to separate outputs. From the
Plugin slot's menu open **Instrument Outputs…**, tick two or three outputs and close: the channels appear beside the instrument in the mixer and
under it in the arrangement. Check that each microphone plays on its own channel and nothing is heard twice. Close and open the group from the
mixer's bar and from the arrow in the header. Mute and solo the instrument, then one channel. Add an effect and a volume curve to a channel.
Freeze from a channel, play, unfreeze. Export stems and compare their sum with the mix. Try Bounce in Place: it is refused and leads to Render.
In Kontakt's output section change the number of outputs (Batch Configuration), open the list again: it shows the new
ones, and the existing channels keep the output with the same number. Load an instrument with fewer outputs and come back. Choose **Remove instrument rack** in the slot:
the rack and its channels go together, and one undo brings them back. Save, reopen, compare. Run the three commands from Commands search.

## D151 — Linked MIDI tracks

Follow [D151](Specs/D151-Linked-MIDI-Tracks.md). Load Kontakt on one MIDI track with instruments on channels 1, 2, 3 and 4. From the slot of another
MIDI track choose **Play Another Track's Instrument…**, pick Kontakt and a channel: play it live, then record a part. From the Kontakt track choose
**Add Linked MIDI Tracks…** and add three. Move them into folders and check that the notes still reach their channels. Put an Articulation Split on one
linked track and play its articulations. Change a channel while it plays: no note hangs. Mute Kontakt: every linked track is silent, their own M stays
off. Solo a linked track: only its notes play. Freeze from a linked track, play, compare, unfreeze. Try Bounce in Place on one: it leads to Render.
Link a track that has effects and sends, then unlink it: they are back. Delete the Kontakt track: the linked tracks say so and are silent; undo brings
them back. Save, reopen, compare. Run the four commands from Commands search and assign a keystroke to one.

## D155 — Note preview

Follow [D155](Specs/D155-Note-Preview.md). With an instrument loaded, open a part in the Editor. Hold a note: it sounds until released. Select a chord
and press one of its notes: the chord sounds. Drag up and down: each new pitch sounds and none hangs. Draw a note, paint a few. Open parts of two
tracks, select notes of both and press one: each plays its own instrument. Click the speaker above the keybed: notes and keys are silent, the chord
lane still sounds. Quit and reopen: the switch is as left. Hide the articulation lanes: the speaker stays. Assign a keystroke to **Toggle note preview**.
