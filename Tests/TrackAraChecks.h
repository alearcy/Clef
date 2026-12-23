#pragma once
#include "../Source/AraSourceRate.h"
// D123: ARA with any plugin, on a part or on a whole track. The plugin list holds every scanned VST3 ARA factory;
// the track's ARA slot puts its plain parts in the plugin and leaves own plugins alone, in one undo step; parts
// that land on the track later enter; a part keeps its plugin when it leaves; Remove ARA excludes a part; Follow
// track ARA brings parts back; Remove track ARA renders or removes the followers; save and reopen keep it all.
// Skipped (exit 77), never passed, when Melodyne is not installed. Included after AraPlaybackChecks.h.

int checkTrackAra()
{
    const juce::File melodyne("/Library/Audio/Plug-Ins/VST3/Melodyne.vst3");
    if (!melodyne.exists()) { std::cout << "SKIP: D123 track ARA (Melodyne is not installed)\n"; return 77; }
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("D123Ara-" + juce::Uuid().toString());
    folder.createDirectory();
    const double rate = 48000;
    {
        composer::ProjectSession session(folder.getChildFile("Settings"));
        check(session.addAudioTrack().wasOk(), "D123 an audio track");
        const auto first = session.selectedTrackIdentity();
        const int firstIndex = session.selectedTrackIndex();
        check(session.trackAra(first).id.isEmpty() && !session.canSetTrackAra(first, "none"), "D123 no slot and no plugin before a scan");

        // ---- Every installed VST3 ARA factory is offered ----
        scanMelodyne(melodyne);
        juce::StringArray others;
        for (const auto* path : { "/Library/Audio/Plug-Ins/VST3/VocAlign.vst3", "/Library/Audio/Plug-Ins/VST3/RePitch.vst3" })
            if (juce::File(path).exists()) { scanMelodyne(juce::File(path)); others.add(juce::File(path).getFileNameWithoutExtension()); }
        juce::String plugin, other, name, otherName;
        // The second plugin is VocAlign: RePitch (2.x) never destroys one host audio reader it asked for, so its
        // parts leave a reader behind at shutdown (Evidence/D123); RePitch is still offered and checked as listed.
        for (const auto& p : session.araPlugins())
        {
            if (p.name.containsIgnoreCase("Melodyne")) { plugin = p.id; name = p.name; }
            else if (other.isEmpty() && p.name.containsIgnoreCase("VocAlign")) { other = p.id; otherName = p.name; }
        }
        if (plugin.isEmpty()) { std::cout << "SKIP: D123 track ARA (Melodyne has no ARA extension here)\n"; folder.deleteRecursively(); return 77; }
        for (const auto& wanted : others)
        {
            bool listed = false;
            for (const auto& p : session.araPlugins()) listed |= p.name.containsIgnoreCase(wanted);
            check(listed, ("D123 " + wanted + " is offered as an ARA plugin").toRawUTF8());
        }
        for (const auto& p : session.araPlugins()) std::cout << "D123 ARA plugin: " << p.name << "\n";
        // Parts that leave ARA prepare their stretched copy; the test waits so no reader outlives the engine.
        const auto settleAudio = [&] { for (const auto& p : session.parts()) if (p.audio) waitForStretch(session, p.identity); };
        // Without a second plugin the "own plugin" cases use Melodyne itself.
        if (other.isEmpty()) { other = plugin; otherName = name; }

        // ---- Three parts: A, B plain, C with its own plugin ----
        const auto import = [&](const juce::String& file, double beat)
        {
            check(session.importAudio({ writeToneWave(folder.getChildFile(file), rate, 1.0, 330, 0.5f) }, first, beat).wasOk(), "D123 import a part");
            finishImport(session);
            juce::ValueTree found;
            for (const auto& p : session.parts()) if (p.audio && p.name.startsWith(file.upToLastOccurrenceOf(".", false, false))) found = p.identity;
            check(found.isValid(), "D123 the imported part is found");
            return found;
        };
        const auto a = import("a.wav", 0), b = import("b.wav", 4), c = import("c.wav", 8);
        check(session.editWithAra({ c }, other).wasOk() && session.isAraPart(c), "D123 C has its own plugin");
        check(!session.trackAraSwitchesPlugin(first, plugin) && session.canSetTrackAra(first, plugin), "D123 the slot can be set");
        check(session.setTrackAra(first, plugin).wasOk(), "D123 Set Track ARA Plugin");
        {
            const auto slot = session.trackAra(first);
            check(slot.id == plugin && slot.name == name && slot.problem.isEmpty() && slot.followers == 2 && slot.own == 1, "D123 the slot holds Melodyne, two followers, one own");
            check(session.audioPart(a)->araFollowsTrack && session.audioPart(b)->araFollowsTrack && !session.audioPart(c)->araFollowsTrack
                  && session.audioPart(c)->araPlugin == otherName, "D123 A and B follow; C keeps its own plugin");
            check(araClip(a)->getARAProxy() != nullptr && araClip(a)->getARAProxy()->isValid() && !araClip(a)->canUseProxy(), "D123 a follower is live in ARA without a proxy");
        }
        check(session.undo() && session.trackAra(first).id.isEmpty() && !session.isAraPart(a) && !session.isAraPart(b) && session.isAraPart(c),
              "D123 setting the slot is one undo step");
        settleAudio();
        check(session.redo() && session.trackAra(first).id == plugin && session.isAraPart(a) && session.audioPart(b)->araFollowsTrack, "D123 redo sets it again");

        // ---- Parts landing on the track enter it ----
        const auto d = import("d.wav", 12);
        session.settleTrackAra();
        check(session.isAraPart(d) && session.audioPart(d)->araFollowsTrack && session.audioPart(d)->araPlugin == name, "D123 an imported part enters the track's plugin");
        check(session.splitParts({ d }, { 12.0 + 1.0 }, false).wasOk(), "D123 split a follower");
        session.settleTrackAra();
        for (const auto& p : session.parts())
            if (p.audio && p.track == firstIndex && p.start >= 12.0) check(session.isAraPart(p.identity) && session.audioPart(p.identity)->araFollowsTrack, "D123 both pieces follow");
        check(session.undo(), "D123 undo the split");
        check(session.undo() && !session.isAraPart(d), "D123 undo the import takes its entry with it");
        settleAudio();

        // ---- A part keeps its plugin when it leaves; a plain part entering a slot track enters ----
        check(session.addAudioTrack().wasOk(), "D123 a second audio track");
        const int secondIndex = session.selectedTrackIndex();
        check(session.movePart(a, secondIndex, 0).wasOk(), "D123 move A to a track without a slot");
        session.settleTrackAra();
        check(session.isAraPart(a) && !session.audioPart(a)->araFollowsTrack && session.audioPart(a)->araPlugin == name, "D123 A keeps Melodyne as its own plugin");
        check(session.movePart(a, firstIndex, 0).wasOk(), "D123 move A back");
        session.settleTrackAra();
        check(session.audioPart(a)->araFollowsTrack, "D123 back on a Melodyne slot, A follows it again");

        // ---- Remove ARA excludes a part; Follow track ARA brings it back ----
        check(session.removeAra({ b }).wasOk() && !session.isAraPart(b), "D123 Remove ARA on B");
        settleAudio();
        check(session.movePart(b, firstIndex, 5).wasOk(), "D123 move B within the track");
        session.settleTrackAra();
        check(!session.isAraPart(b) && session.canFollowTrackAra({ b }) && !session.followTrackAraDiscards({ b }), "D123 B stays out of the slot");
        check(session.followTrackAra({ b }).wasOk() && session.isAraPart(b) && session.audioPart(b)->araFollowsTrack, "D123 Follow track ARA returns B");
        if (other != plugin)
        {
            check(session.followTrackAraDiscards({ c }), "D123 following discards C's own plugin");
            check(session.followTrackAra({ c }).wasOk() && session.audioPart(c)->araFollowsTrack && session.audioPart(c)->araPlugin == name, "D123 C follows Melodyne");
            check(session.undo() && !session.audioPart(c)->araFollowsTrack && session.audioPart(c)->araPlugin == otherName, "D123 undo gives C its own plugin back");
            // Changing the slot to C's own plugin makes C a follower: the track and its part never show the same plugin twice.
            check(session.trackAraSwitchesPlugin(first, other) && session.setTrackAra(first, other).wasOk(), "D123 change the slot to the second plugin");
            check(session.audioPart(a)->araPlugin == otherName && session.audioPart(a)->araFollowsTrack && session.audioPart(c)->araFollowsTrack
                      && session.audioPart(c)->araPlugin == otherName,
                  "D123 followers switch; C, already in that plugin, follows the slot and keeps its edits");
            check(session.undo() && session.trackAra(first).id == plugin && session.audioPart(a)->araPlugin == name
                      && !session.audioPart(c)->araFollowsTrack && session.audioPart(c)->araPlugin == otherName,
                  "D123 undo the change: C is its own again");
        }

        // ---- D124: a file at another rate than the engine's is read through a copy at the engine's rate ----
        {
            session.araRateForTests = 48000;
            const auto sibling = [](const juce::File& file) { return file.getSiblingFile(file.getFileNameWithoutExtension() + " 48000 Hz.wav"); };
            check(!sibling(session.audioOriginalFile(a)).existsAsFile(), "D124 a file already at the engine's rate gets no copy");
            const auto odd = writeToneWave(folder.getChildFile("odd.wav"), 44100, 1.0, 330, 0.5f);
            check(session.importAudio({ odd }, first, 48).wasOk(), "D124 import a 44.1 kHz file");
            finishImport(session);
            session.settleTrackAra();
            juce::ValueTree oddPart;
            for (const auto& p : session.parts()) if (p.audio && p.name.startsWith("odd")) oddPart = p.identity;
            check(oddPart.isValid() && session.isAraPart(oddPart) && session.audioPart(oddPart)->araFollowsTrack, "D124 the 44.1 kHz part follows the slot");
            const auto original = session.audioOriginalFile(oddPart);
            const auto copy = sibling(original);
            check(copy.existsAsFile(), "D124 the copy at 48 kHz is in the project's Audio folder");
            juce::AudioFormatManager formats;
            formats.registerBasicFormats();
            std::unique_ptr<juce::AudioFormatReader> before(formats.createReaderFor(original)), after(formats.createReaderFor(copy));
            check(before && after && std::abs(before->sampleRate - 44100) < 0.5 && std::abs(after->sampleRate - 48000) < 0.5
                      && std::abs(after->lengthInSamples - 48000) <= 2,
                  "D124 the original stays at 44.1 kHz, the copy is 48 kHz and as long");
            if (before && after)
            {
                const auto rms = [](juce::AudioFormatReader& r)
                {
                    juce::AudioBuffer<float> buffer(static_cast<int>(r.numChannels), static_cast<int>(r.lengthInSamples));
                    r.read(&buffer, 0, buffer.getNumSamples(), 0, true, true);
                    return buffer.getRMSLevel(0, 0, buffer.getNumSamples());
                };
                check(std::abs(rms(*after) - rms(*before)) < 0.03 * rms(*before), "D124 the copy has the original's level");
            }
            check(session.removeAra({ oddPart }).wasOk() && !session.isAraPart(oddPart) && original.existsAsFile(), "D124 Remove ARA leaves the original");
            // A copy that cannot be written leaves the part out of ARA, with no half file behind.
            const auto blocked = original.getSiblingFile("odd2 48000 Hz.wav");
            check(blocked.createDirectory() && blocked.getChildFile("stay").create().wasOk(), "D124 a directory that cannot be replaced sits where the next copy goes");
            const auto odd2 = writeToneWave(folder.getChildFile("odd2.wav"), 44100, 1.0, 349, 0.5f);
            check(session.importAudio({ odd2 }, first, 56).wasOk(), "D124 import a second 44.1 kHz file");
            finishImport(session);
            session.settleTrackAra();
            juce::ValueTree oddTwo;
            for (const auto& p : session.parts()) if (p.audio && p.name.startsWith("odd2")) oddTwo = p.identity;
            check(oddTwo.isValid() && session.audioPart(oddTwo)->araProblem == "cannot read this file at 48000 Hz",
                  "D124 a copy that cannot be written leaves the part dormant, with the reason");
            check(original.getSiblingFile("odd2 48000 Hz.part").existsAsFile() == false, "D124 no half-written file is left");
            blocked.deleteRecursively();
            check(session.removeAra({ oddTwo }).wasOk(), "D124 Remove ARA takes the dormant part out");
            session.araRateForTests = 0;
        }

        // ---- Save and reopen ----
        const auto document = folder.getChildFile("TrackAra.composer");
        const auto untitledSource = session.audioOriginalFile(a); // the file Melodyne was given, in the untitled folder
        check(composerAraReadableFile(te::AudioFile(*te::Engine::getEngines()[0], untitledSource)).getFile() == untitledSource, "D124 a file still in place is read there");
        check(session.save(document).wasOk(), "D123 save");
        {
            const auto now = composerAraReadableFile(te::AudioFile(*te::Engine::getEngines()[0], untitledSource)).getFile();
            check(!untitledSource.existsAsFile() && now.existsAsFile() && now.isAChildOf(document), "D124 after the first save a plugin's reader follows the file into the package");
        }
        check(session.open(document).wasOk(), "D123 reopen");
        {
            // A project opens from an untitled one, at another rate: its copies are its own, never in the folder that goes away.
            session.araRateForTests = 44100;
            const auto other44 = folder.getChildFile("AtAnotherRate.composer");
            check(session.newComposition().wasOk() && session.addAudioTrack().wasOk(), "D124 a project to open at another rate");
            check(session.importAudio({ folder.getChildFile("a.wav") }, session.selectedTrackIdentity(), 0).wasOk(), "D124 import a 48 kHz file into it");
            finishImport(session);
            for (const auto& p : session.parts()) if (p.audio) check(session.editWithAra({ p.identity }, plugin).wasOk(), "D124 its part enters Melodyne");
            check(session.save(other44).wasOk() && session.newComposition().wasOk(), "D124 save it and start an untitled project");
            // The copy is gone from the package, so opening has to write it again.
            check(other44.getChildFile("Audio").getChildFile("a 44100 Hz.wav").deleteFile(), "D124 the part's copy was in its project");
            std::vector<juce::File> copies;
            const auto ask = composer::araSource::atEngineRate;
            composer::araSource::atEngineRate = [&copies, ask](const juce::File& original)
            {
                const auto file = ask(original);
                if (file != original) copies.push_back(file);
                return file;
            };
            check(session.open(other44).wasOk(), "D124 open the project over the untitled one");
            composer::araSource::atEngineRate = ask;
            check(!copies.empty(), "D124 the opened project's ARA parts read copies at the engine's rate");
            for (const auto& copy : copies) check(copy.isAChildOf(other44) && copy.existsAsFile(), "D124 each copy made while opening is in the opened project");
            session.araRateForTests = 0;
            check(session.open(document).wasOk(), "D124 back to the first project, at its files' rate");
        }
        {
            const auto track = session.trackIdentity(firstIndex);
            const auto slot = session.trackAra(track);
            check(slot.id == plugin && slot.followers == 2 && slot.own == 1, "D123 the slot and its followers come back");
        }

        // ---- Remove track ARA: Remove all, then (after undo) Render all ----
        const auto track = session.trackIdentity(firstIndex);
        std::vector<juce::ValueTree> followers, own;
        for (const auto& p : session.parts())
            if (p.audio && p.track == firstIndex && session.isAraPart(p.identity)) (session.audioPart(p.identity)->araFollowsTrack ? followers : own).push_back(p.identity);
        check(session.removeTrackAra(track, false).wasOk() && session.trackAra(track).id.isEmpty(), "D123 Remove all empties the slot");
        for (const auto& p : followers) check(!session.isAraPart(p), "D123 a follower returns to its original audio");
        for (const auto& p : own) check(session.isAraPart(p), "D123 a part with its own plugin keeps it");
        settleAudio();
        check(session.undo() && session.trackAra(track).id == plugin, "D123 undo Remove all");
        for (const auto& p : followers) check(session.isAraPart(p) && session.audioPart(p)->araFollowsTrack, "D123 undo restores the followers");
        check(session.canRenderTrackAra(track) && session.removeTrackAra(track, true).wasOk() && session.trackAra(track).id.isEmpty(), "D123 Render all empties the slot");
        for (const auto& p : followers) check(!session.isAraPart(p) && session.audioPart(p)->araRenderedFrom == name, "D123 each follower is rendered");
        settleAudio();
        check(session.undo() && session.trackAra(track).id == plugin, "D123 undo Render all");
        for (const auto& p : followers) check(session.isAraPart(p), "D123 undo restores the followers in ARA");
        renderBuffer(araEdit(), rate, 512, 1.0);
        settleAudio();
    }
    folder.deleteRecursively();
    std::cout << "PASS: D123 track ARA\n";
    return 0;
}
