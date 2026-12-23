# D124 evidence

## 2026-12-12 crash on opening Examples/Audio.composer

Composer's report: the project no longer opens; crash report attached (`EXC_BAD_ACCESS` on the message thread,
every frame inside RePitch: `juce::MessageQueue::runLoopCallback` of RePitch's own JUCE copy).

- Reproduced every time on a copy of the project, release and debug builds, ~28 s after launch (launch with the
  project argument). Not reproduced by the headless harness (it has no 48 kHz device).
- `sample` during the freeze: main thread in `ARANode::prepareToPlay` → `ExternalPlugin::initialise` → RePitch
  `CRePitchProcessing::CheckForChangeOfSamplingRate` → `CDocumentController::RecreateAllElementsFromRegions` →
  `CCopyAraAudioSource::CopyAudioSources` → `CAraSampleRateConverter::ConvertWithInterpolation`.
- Not the Tracktion region-update patch (PR 37): same crash with the patch forced off.
- Source files 44.1 kHz, device 48 kHz. The copy of the project with the nine Voce Giulia files converted to 48 kHz
  (afconvert) stays open for 75 s and more. Conclusion: RePitch's own resampling of many large sources triggers a
  crash inside the plugin; the cause inside the plugin is not known.
- Decisions (composer): fix by giving the plugin a source at the engine's rate; copies inside the project; the
  edits already made on the old sources do not matter (example files).

## 2026-12-12 implementation

- Tracktion reads the part's file in many places of its ARA host; the generated copy of `tracktion_ARAFileReader.cpp`
  and of its wrapper header asks `composerAraAudioFile` (Source/AraSourceRate.h) instead, which maps the original to
  the session's copy (`ProjectSession::ensureAraRateCopy`, windowed-sinc, first 100 input samples of latency dropped
  so the copy lines up with the original). The part's own source is never changed, so every D75 original-reference
  rule stays as it was.
- The first run of the ARA checks with the headless engine failed: the engine reports 44.1 kHz with no device, the
  test files are 48 kHz, so copies were made and Melodyne asserted "cannot restore audio source state because its
  current configuration does not match archived sample rate": the same message a project saved at another rate
  would give. Now no device open means no conversion.
- Not checked by me: RePitch on the 44.1 kHz example project on a 48 kHz device (the Mac session was locked).

## 2026-12-12 first app check

- With only the copy made when a part enters ARA (`ensureAraRateCopy`), Examples/Audio.composer still crashed at
  launch ~33 s in: Tracktion builds the playback graph and sets parts up in their plugin on its own while the project
  loads, before the session reconciles. The copy is now also made on the first ask for the file on the message
  thread, from the hook itself (memo keyed by rate and media folder).
- Release build, a clone of Examples/Audio.composer, 48 kHz device, 44.1 kHz files: the app stayed open for 2.5
  minutes (process CPU ~39 % at the end, RePitch busy; not judged). Before: crash at ~30 s, every run.

## 2026-12-23 — VocAlign loading forever

Report: "sto cercando di editare una parte nella quale era applicato Vocalign ARA che rimane il loading senza fare nulla"
(copy of the Audio example, 44.1 kHz file, 48 kHz device).

- Seen in the stuck Clef (`sample`, `lldb`): the message thread in VocAlign's callback, `NodeReader::readAudioSamples`,
  waiting in `AudioFileCache` 5 s for each block of 4096 samples. The source was
  `Session Recovery/Work-…/Audio/… 48000 Hz.wav`, in a folder that no longer existed.
- Cause: while a project opens, Tracktion sets its ARA parts up before the session adopts it, so `mediaRoot()` was still
  the untitled project's folder. The copy was written there and deleted a moment later. The first save of an untitled
  project removed the plugin's source the same way.
- Fix: the copy goes beside its original in the package (`makeAraRateCopy`); a new reader follows the untitled folder into
  the package (`araSource::movedFolders`); after a failed read the next ones do not wait (`cmake/TracktionMidiSafety.cmake`).
- Checks: `TransportTests --track-ara` covers opening over an untitled project and the first save; with the first part of
  the fix taken out it fails on "each copy made while opening is in the opened project". On a disposable copy of the
  project with the real plugins at 48 kHz: the source is in the project, all 2770 blocks of 4096 read in 9 ms, none failed.
- By hand, the composer in the rebuilt app on the copy of Audio: "VocAlign ora funziona".
- Not covered automatically: the shortened wait after a failed read.
- The same session showed 3 driver dropouts and 14 blocks over budget, the worst 5928 ms. They came from `sample`, run
  twice on that Clef while checking it (13:02:55 and 13:03:28): it pauses the whole process. The same project opened with
  a simulated 48 kHz / 512 device and the real plugins: 0 late blocks of about 1,800 in two openings; with `sample`
  started 2 s into the opening, one block of 3725 ms. On the EVO 16, opened again without `sample` (13:26:30 to 13:29:00):
  13,975 blocks, 0 driver dropouts, 0 overruns, worst block 4.5 ms.

## 2026-12-23 — grey notes, and edits lost at another rate

Report, with Melodyne open on "Voce Giulia" (44.1 kHz file, 48 kHz device): "aprendo editor melodyne applicato alla parte
selezionata, tutte le note sono grigie".

- Two causes. (1) The saved edits had been made on the 44.1 kHz original; D124 gave Melodyne the 48 kHz copy, so it
  dropped them and analysed again. (2) The new analysis is polyphonic because Melodyne's own preference says so
  (`MUAnalyzerParameterDefaultSetPrefKey` = `…analyzerParameterSet.polyphonic`), and the installed edition is assistant,
  which shows polyphonic notes grey and does not edit them (Celemony's manual). Clef does not choose the algorithm.
- The check of the same morning (D87, "Slow opening and lost edits") had missed (1): it ran with no device, so nothing
  was converted.
- A clone of Examples/Audio.clefproject with the real plugins, notes of parts 2330/2495/2533/2496 (overlapping notes):
  no conversion 86/43/43/91 (0); at 48 kHz before the fix 221/121/121/240 (146/79/79/172), analysed again; at 48 and at
  96 kHz after the fix 86/43/43/91 (0), no analysis. 25 s of the same voice analysed afresh overlap at both rates.
- Of the projects on this Mac with ARA parts, none but the D142 test copy held a rate copy, so the rule for older
  documents is right for all of them; Violoncello JW is 48 kHz throughout.
- By hand, the composer in the rebuilt app: the Melodyne edits of Voce Giulia are back ("Sì, ci sono").
- Known limit: an older document whose edits were made on a copy, and that moved or was saved only once, is read as if
  made on the original and analysed again.

## 2026-12-23 — VocAlign loses its part when the project moves

- Seen in VocAlign's own data (readable XML inside its archive): "Audio prova D142" lists the part "Voce Giulia Raw".
  Opened in its place (writes to it blocked) VocAlign gives the part back; opened from a clone in another folder it does not.
- Cause: a part's ARA IDs are a hash of its file's full path, so they change when the project moves, and with its first save.
  Clef tells the plugins which ID was which. Melodyne follows; VocAlign 7.0.33 drops the part, also when the host says it in
  one call holding only VocAlign's own parts (tried in a private build), so the host's calls were not the reason.
- Fix: the IDs stay the same (`composerAraHash`, `Source/AraSourceRate.h`).
- A clone of the project with the real plugins at 48 kHz, its document naming its first folder: saved in a new place, moved
  and saved again, VocAlign still lists the part; Melodyne 86/43/43/91/16 notes, no new analysis.
- Automatic, with Melodyne (`AraPlayback`): the IDs after a move, a Save As and a first save, and the edits with them. VocAlign
  itself is not in the automatic checks.
- Not known: whether a finished alignment came back or was lost with its part; no project here holds one.
- Release suite 112/112 (not run: `LoadTemplate`, `TranscriptionWeights`); the 10 ARA, import and recovery tests in Debug: PASS.
- By hand, composer, after saving and reopening in place: "Ci sono entrambi" (VocAlign and Melodyne). The saved file lists
  the captured part and no alignment (`<alignments/>` is empty), so a finished alignment is still not checked. No project
  saved as another was found on disk: Save As is checked only automatically. In that session on the EVO 16 (14:20:30 to
  14:49:50): 164,854 blocks, 0 driver dropouts, 0 overruns, worst block 9.2 ms.
