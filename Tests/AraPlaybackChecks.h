#pragma once
#include "../Source/AraSourceRate.h"
// D87: ARA 2 parts through Melodyne, in the session model and rendered. Entering ARA keeps the part and disables
// its proxy; the part renders where it sits and follows a move; an edge stretch is done by the plugin; save and
// reopen restore the analysed notes; a copy is its own ARA part; Render ARA to audio and Remove ARA leave ARA and
// undo; an unavailable plugin leaves the part playing its original file with its ARA state kept.
// Skipped (exit 77), never passed, when Melodyne is not installed. Included after StretchPlaybackChecks.h.

namespace
{
te::Edit& araEdit() { return *te::Engine::getEngines()[0]->getActiveEdits().getEdits()[0]; }
te::WaveAudioClip* araClip(const juce::ValueTree& part)
{
    for (auto* track : te::getAudioTracks(araEdit()))
        for (auto* item : track->getClips())
            if (item->state == part) return dynamic_cast<te::WaveAudioClip*>(item);
    return nullptr;
}
void pumpFor(int milliseconds) { juce::MessageManager::getInstance()->runDispatchLoopUntil(milliseconds); }
// Waits for Melodyne's analysis of the part; returns the analysed note count and whether an analysis ran.
int araNotes(const juce::ValueTree& part, bool& analysed)
{
    auto* clip = araClip(part);
    check(clip != nullptr && clip->getARAProxy() != nullptr && clip->getARAProxy()->isValid(), "D87 the part has a live ARA proxy");
    auto proxy = clip->getARAProxy();
    analysed = false;
    const auto until = juce::Time::getMillisecondCounterHiRes() + 120000;
    for (;;)
    {
        analysed = analysed || proxy->isAnalysingContent();
        const auto sequence = proxy->getAnalysedMIDISequence();
        int notes = 0;
        for (int i = 0; i < sequence.getNumEvents(); ++i) notes += sequence.getEventPointer(i)->message.isNoteOn() ? 1 : 0;
        if (notes > 0 && !proxy->isAnalysingContent()) return notes;
        check(juce::Time::getMillisecondCounterHiRes() < until, "D87 Melodyne's analysis returns notes");
        pumpFor(50);
    }
}
double soundingFrom(const juce::AudioBuffer<float>& audio, double rate, float threshold)
{
    for (int i = 0; i < audio.getNumSamples(); ++i)
        if (std::abs(audio.getSample(0, i)) > threshold) return i / rate;
    return -1;
}
float largestDifference(const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b, double rate, double from, double to)
{
    float worst = 0;
    for (int i = static_cast<int>(from * rate); i < static_cast<int>(to * rate); ++i)
        worst = std::max(worst, std::abs(a.getSample(0, i) - b.getSample(0, i)));
    return worst;
}
void scanMelodyne(const juce::File& melodyne)
{
    auto& plugins = te::Engine::getEngines()[0]->getPluginManager();
    plugins.setUsesSeparateProcessForScanning(false);
    for (auto* format : plugins.pluginFormatManager.getFormats())
        if (format->getName() == "VST3")
        {
            juce::OwnedArray<juce::PluginDescription> found;
            plugins.knownPluginList.scanAndAddFile(melodyne.getFullPathName(), true, found, *format);
        }
}
}

int checkAraPlayback()
{
    const juce::File melodyne("/Library/Audio/Plug-Ins/VST3/Melodyne.vst3");
    if (!melodyne.exists()) { std::cout << "SKIP: D87 ARA (Melodyne is not installed)\n"; return 77; }
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("D87Ara-" + juce::Uuid().toString());
    folder.createDirectory();
    const double rate = 48000, hertz = 440;
    {
        composer::ProjectSession session(folder.getChildFile("Settings"));
        check(session.addAudioTrack().wasOk(), "D87 an audio track");
        check(session.importAudio({ writeToneWave(folder.getChildFile("voice.wav"), rate, 2.0, hertz, 0.5f) }, session.selectedTrackIdentity(), 0).wasOk(), "D87 import the tone");
        finishImport(session);
        const auto part = onlyAudioPart(session);
        check(session.araPlugins().empty() && !session.canEditWithAra({ part }, "none"), "D87 no ARA plugin scanned: the command is unavailable");
        scanMelodyne(melodyne);
        juce::String plugin, name;
        for (const auto& p : session.araPlugins()) if (p.name.containsIgnoreCase("Melodyne")) { plugin = p.id; name = p.name; }
        if (plugin.isEmpty()) { std::cout << "SKIP: D87 ARA (Melodyne has no ARA extension here)\n"; folder.deleteRecursively(); return 77; }

        // ---- Entering ARA keeps the part, disables its proxy and is one undo step ----
        check(session.movePart(part, session.parts().front().track, 2).wasOk(), "D87 the part starts at 1 s");
        check(session.setAudioFade(part, true, 0.1).wasOk() && session.setAudioFade(part, false, 0.2).wasOk()
              && session.setAudioPartGains({ { part, -6.0 } }).wasOk(), "D87 fades and a gain on the part");
        const auto before = *session.audioPart(part);
        check(session.canEditWithAra({ part }, plugin) && !session.canRenderAra({ part }) && !session.canRemoveAra({ part }), "D87 availability before ARA");
        check(session.editWithAra({ part }, plugin).wasOk(), "D87 Edit with Melodyne");
        const auto sameAs = [&](const composer::ProjectSession::AudioPartView& v, const composer::ProjectSession::AudioPartView& w)
        {
            return std::abs(v.startSeconds - w.startSeconds) < 1.0e-9 && std::abs(v.lengthSeconds - w.lengthSeconds) < 1.0e-9
                && std::abs(v.offsetSeconds - w.offsetSeconds) < 1.0e-9 && std::abs(v.fadeInSeconds - w.fadeInSeconds) < 1.0e-9
                && std::abs(v.fadeOutSeconds - w.fadeOutSeconds) < 1.0e-9 && std::abs(v.gainDb - w.gainDb) < 1.0e-6;
        };
        {
            const auto view = *session.audioPart(part);
            check(sameAs(view, before) && view.reference == before.reference, "D87 entering ARA keeps position, length, offset, fades and gain");
            check(view.araPlugin == name && view.araProblem.isEmpty() && session.isAraPart(part), "D87 the part names its ARA plugin");
            check(araClip(part)->isUsingARA() && !araClip(part)->canUseProxy() && !araClip(part)->usesTimeStretchedProxy(), "D87 an ARA part never uses a proxy");
            check(!session.canEditWithAra({ part }, plugin) && session.canRenderAra({ part }) && session.canRemoveAra({ part }), "D87 availability in ARA");
        }
        check(session.undo() && !session.isAraPart(part) && araClip(part)->canUseProxy() && sameAs(*session.audioPart(part), before), "D87 entering is one undo step");
        check(session.redo() && session.isAraPart(part) && !araClip(part)->canUseProxy() && session.audioPart(part)->araProblem.isEmpty(), "D87 redo enters ARA again");
        check(session.reverseAudioParts({ part }).failed(), "D87 Reverse asks for a render on an ARA part");
        check(session.setAudioPartGains({ { part, 0.0 } }).wasOk() && session.setAudioFade(part, true, 0).wasOk() && session.setAudioFade(part, false, 0).wasOk(), "D87 gain and fades stay editable");

        // ---- The plugin plays the part where it sits, and follows a move ----
        bool analysed = false;
        const auto notes = araNotes(part, analysed);
        std::cout << "D87 Melodyne analysed " << notes << " note(s)\n";
        {
            const auto audio = renderBuffer(araEdit(), rate, 512, 5.0);
            check(std::abs(soundingFrom(audio, rate, 0.05f) - 1.0) < 0.05 && std::abs(soundingUntil(audio, rate, 0.05f) - 3.0) < 0.05
                  && std::abs(frequencyOf(audio, rate, 1.4, 2.6) - hertz) < hertz * 0.01, "D87 the ARA part renders 440 Hz from 1 s to 3 s");
        }
        check(session.movePart(part, session.parts().front().track, 4).wasOk(), "D87 move the part to 2 s");
        {
            const auto audio = renderBuffer(araEdit(), rate, 512, 5.0);
            check(std::abs(soundingFrom(audio, rate, 0.05f) - 2.0) < 0.05 && std::abs(soundingUntil(audio, rate, 0.05f) - 4.0) < 0.05, "D87 the signal moves with the part");
        }

        // ---- Edge stretch: the plugin stretches, no proxy ----
        check(session.stretchParts({ part }, 1.5, false).wasOk(), "D87 stretch the ARA part to 150 %");
        {
            const auto view = *session.audioPart(part);
            check(std::abs(view.stretch - 1.5) < 1.0e-6 && !view.preparing && !araClip(part)->usesTimeStretchedProxy(), "D87 no proxy is prepared for an ARA stretch");
            const auto audio = renderBuffer(araEdit(), rate, 512, 6.0);
            const auto message = "D87 the stretched ARA part sounds from " + juce::String(soundingFrom(audio, rate, 0.05f), 3) + " s to "
                               + juce::String(soundingUntil(audio, rate, 0.05f), 3) + " s at " + juce::String(frequencyOf(audio, rate, 2.6, 4.4), 1) + " Hz";
            check(std::abs(soundingFrom(audio, rate, 0.05f) - 2.0) < 0.06 && std::abs(soundingUntil(audio, rate, 0.05f) - 5.0) < 0.06
                  && std::abs(frequencyOf(audio, rate, 2.6, 4.4) - hertz) < hertz * 0.01, message.toRawUTF8());
        }

        // ---- Save and reopen: the plugin, the notes, no new analysis ----
        const auto document = folder.getChildFile("Ara.composer");
        check(session.save(document).wasOk() && session.open(document).wasOk(), "D87 save and reopen");
        const auto reopened = onlyAudioPart(session);
        {
            const auto view = *session.audioPart(reopened);
            check(view.araPlugin == name && view.araProblem.isEmpty() && std::abs(view.stretch - 1.5) < 1.0e-6 && !araClip(reopened)->canUseProxy(), "D87 the reopened part is in ARA");
            check(araNotes(reopened, analysed) == notes && !analysed, "D87 the analysed notes come back without a new analysis");
        }
        const auto araRender = renderBuffer(araEdit(), rate, 512, 6.0);

        // ---- A copy is its own ARA part ----
        check(session.duplicatePart(reopened).wasOk(), "D87 duplicate the ARA part");
        {
            juce::ValueTree copy;
            for (const auto& p : session.parts()) if (p.audio && p.identity != reopened) copy = p.identity;
            check(copy.isValid() && session.isAraPart(copy) && session.araEditorPlugin(copy) != nullptr
                  && session.araEditorPlugin(copy) != session.araEditorPlugin(reopened), "D87 the copy is a live ARA part with its own instance");
            check(araNotes(copy, analysed) == notes, "D87 the copy has the notes");
            check(session.undo(), "D87 undo the duplicate");
        }

        // ---- Two ARA parts: one leaves, the other stays live; undo and redo stay whole ----
        const auto audioParts = [&] { int n = 0; for (const auto& p : session.parts()) n += p.audio ? 1 : 0; return n; };
        check(session.duplicatePart(reopened).wasOk(), "D87 a second ARA part");
        {
            juce::ValueTree copy;
            for (const auto& p : session.parts()) if (p.audio && p.identity != reopened) copy = p.identity;
            check(araClip(copy)->getARAProxy() != nullptr && araNotes(copy, analysed) == notes, "D87 the copy is live at once");
            check(session.removeAra({ copy }).wasOk() && !session.isAraPart(copy) && session.isAraPart(reopened), "D87 one of two ARA parts leaves");
            waitForStretch(session, copy);
            renderBuffer(araEdit(), rate, 512, 1.0);
            check(session.araEditorPlugin(reopened) != nullptr && araNotes(reopened, analysed) == notes, "D87 the other part stays live with its notes");
            check(session.undo() && session.isAraPart(copy) && araClip(copy)->getARAProxy() != nullptr && session.canRedo(), "D87 undo restores ARA and keeps the redo history");
            check(session.redo() && !session.isAraPart(copy) && session.undo() && session.isAraPart(copy), "D87 redo removes ARA again; undo restores it");
            check(session.undo() && audioParts() == 1 && session.canRedo(), "D87 the next undo is the duplicate: setting ARA up adds no undo step");
        }
        // ---- Split: both pieces are ARA parts with the plugin's edits ----
        check(session.splitParts({ reopened }, { session.beatAtSeconds(3.5) }, false).wasOk() && audioParts() == 2, "D87 split the ARA part");
        for (const auto& p : session.parts())
            if (p.audio) check(session.isAraPart(p.identity) && araClip(p.identity)->getARAProxy() != nullptr && araNotes(p.identity, analysed) == notes, "D87 each piece is a live ARA part with the notes");
        check(session.undo() && audioParts() == 1 && session.isAraPart(reopened) && araNotes(reopened, analysed) == notes, "D87 undo the split");

        // ---- Render ARA to audio ----
        const auto original = session.audioPart(reopened)->reference;
        check(session.renderAra({ reopened }).wasOk(), "D87 Render ARA to Audio");
        {
            const auto view = *session.audioPart(reopened);
            check(!session.isAraPart(reopened) && view.araPlugin.isEmpty() && view.reference != original && view.reference.startsWith("Audio/")
                  && document.getChildFile(view.reference).existsAsFile() && std::abs(view.stretch - 1.0) < 1.0e-6 && std::abs(view.offsetSeconds) < 1.0e-9
                  && std::abs(view.startSeconds - 2.0) < 1.0e-6 && std::abs(view.lengthSeconds - 3.0) < 1.0e-6 && araClip(reopened)->canUseProxy(),
                  "D87 the part is a normal part on a new file in the package, same place and length");
            const auto audio = renderBuffer(araEdit(), rate, 512, 6.0);
            const auto difference = largestDifference(audio, araRender, rate, 2.05, 4.95);
            check(difference < 0.02f, ("D87 the rendered file matches the ARA render (largest difference " + juce::String(difference, 4) + ")").toRawUTF8());
        }
        // The render is not for ever: the part remembers its plugin, and Edit with it again returns to the edits.
        check(session.audioPart(reopened)->araRenderedFrom == name && session.canEditWithAra({ reopened }, plugin) && session.canRemoveAra({ reopened })
              && !session.canRenderAra({ reopened }), "D87 the rendered part can return to its plugin");
        check(session.editWithAra({ reopened }, plugin).wasOk() && session.isAraPart(reopened) && session.audioPart(reopened)->reference == original
              && session.audioPart(reopened)->araRenderedFrom.isEmpty() && std::abs(session.audioPart(reopened)->stretch - 1.5) < 1.0e-6
              && std::abs(session.audioPart(reopened)->lengthSeconds - 3.0) < 1.0e-6, "D87 Edit with Melodyne on a rendered part returns it to ARA as it was");
        check(araNotes(reopened, analysed) == notes && largestDifference(renderBuffer(araEdit(), rate, 512, 6.0), araRender, rate, 2.05, 4.95) < 0.02f,
              "D87 the returned part has its notes and renders as before the render");
        check(session.undo() && !session.isAraPart(reopened) && session.audioPart(reopened)->araRenderedFrom == name, "D87 undo the return");
        // The rendered part is a normal part: Reverse works on it (the "Render and Reverse" path).
        check(session.reverseAudioParts({ reopened }).wasOk(), "D87 reverse the rendered part");
        {
            const auto until = juce::Time::getMillisecondCounterHiRes() + 30000;
            while (session.audioPart(reopened)->preparing && juce::Time::getMillisecondCounterHiRes() < until) pumpFor(20);
            const auto view = *session.audioPart(reopened);
            const auto audio = renderBuffer(araEdit(), rate, 512, 6.0);
            const auto message = "D87 the rendered part plays reversed (preparing " + juce::String(static_cast<int>(view.preparing)) + ", sounds from "
                               + juce::String(soundingFrom(audio, rate, 0.05f), 3) + " s to " + juce::String(soundingUntil(audio, rate, 0.05f), 3) + " s)";
            check(!view.preparing && view.reversed && std::abs(soundingFrom(audio, rate, 0.05f) - 2.0) < 0.06 && std::abs(soundingUntil(audio, rate, 0.05f) - 5.0) < 0.06, message.toRawUTF8());
        }
        check(session.editWithAra({ reopened }, plugin).failed() && !session.isAraPart(reopened), "D87 a reversed rendered part is reversed back before it returns");
        check(session.undo() && !session.audioPart(reopened)->reversed, "D87 undo the reverse");
        check(session.undo() && session.isAraPart(reopened) && session.audioPart(reopened)->reference == original
              && session.audioPart(reopened)->araProblem.isEmpty() && std::abs(session.audioPart(reopened)->stretch - 1.5) < 1.0e-6, "D87 undo restores the ARA part");
        check(araNotes(reopened, analysed) == notes, "D87 the restored part has its notes");
        check(largestDifference(renderBuffer(araEdit(), rate, 512, 6.0), araRender, rate, 2.05, 4.95) < 0.02f, "D87 the restored part renders as before");

        // ---- Remove ARA ----
        // D75: a stretched plain part plays a copy prepared from its original (at once when that copy exists).
        check(session.removeAra({ reopened }).wasOk() && !session.isAraPart(reopened) && composer::ProjectSession::originalReferenceOf(*araClip(reopened)) == original
              && araClip(reopened)->canUseProxy() && std::abs(session.audioPart(reopened)->stretch - 1.5) < 1.0e-6, "D87 Remove ARA returns a normal part on the original file");
        waitForStretch(session, reopened);
        check(std::abs(soundingUntil(renderBuffer(araEdit(), rate, 512, 6.0), rate, 0.05f) - 5.0) < 0.06, "D87 the part plays stretched through the DAW again");
        // D142: the document leaves out the edits kept for undo; the open session still has them.
        check(session.save(document).wasOk() && !document.getChildFile("Project.xml").loadFileAsString().contains("araArchive="), "D142 a part that left ARA is saved without its edits");
        check(session.undo() && session.isAraPart(reopened) && session.audioPart(reopened)->araProblem.isEmpty(), "D87 undo restores ARA");
        check(araNotes(reopened, analysed) == notes, "D87 the notes are back after undoing Remove ARA");

        // ---- The plugin is unavailable: the original file plays, the part is flagged, the state is kept ----
        check(session.save(document).wasOk(), "D87 save the ARA project");
        auto& plugins = te::Engine::getEngines()[0]->getPluginManager();
        for (const auto& description : plugins.getARACompatiblePlugDescriptions()) plugins.knownPluginList.removeType(description);
        check(session.araPlugins().empty() && session.open(document).wasOk(), "D87 the project opens without the plugin");
        const auto orphan = onlyAudioPart(session);
        {
            const auto view = *session.audioPart(orphan);
            check(session.isAraPart(orphan) && view.araPlugin == name && view.araProblem == "is not installed", "D87 the part is flagged with its plugin's name");
            check(!session.canRenderAra({ orphan }) && session.canRemoveAra({ orphan }) && session.araEditorPlugin(orphan) == nullptr, "D87 only Remove ARA is available");
            waitForStretch(session, orphan);
            const auto audio = renderBuffer(araEdit(), rate, 512, 6.0);
            const auto message = "D87 the part plays its original file (sounds from " + juce::String(soundingFrom(audio, rate, 0.05f), 3) + " s to "
                               + juce::String(soundingUntil(audio, rate, 0.05f), 3) + " s, stretch " + juce::String(view.stretch, 3) + ")";
            // The DAW's own stretcher fades its first 150 ms in (as in D71), so only the end and the pitch are exact.
            check(std::abs(soundingFrom(audio, rate, 0.05f) - 2.0) < 0.25 && std::abs(soundingUntil(audio, rate, 0.05f) - 5.0) < 0.06
                  && std::abs(frequencyOf(audio, rate, 2.6, 4.4) - hertz) < hertz * 0.01, message.toRawUTF8());
        }
        check(session.save(document).wasOk(), "D87 save without the plugin");
        {
            const auto xml = document.getChildFile("Project.xml").loadFileAsString();
            check(xml.contains("ARAPLUGIN") && xml.contains("araPluginDescription"), "D87 the save keeps the ARA document and the part's plugin");
        }
        scanMelodyne(melodyne);
        session.reconcileAra();
        check(session.audioPart(orphan)->araProblem.isEmpty() && session.araEditorPlugin(orphan) != nullptr && !araClip(orphan)->canUseProxy(), "D87 the part is live again when the plugin is back");
        check(araNotes(orphan, analysed) == notes, "D87 its notes are back with the plugin");
        check(largestDifference(renderBuffer(araEdit(), rate, 512, 6.0), araRender, rate, 2.05, 4.95) < 0.02f, "D87 it renders through the plugin as before");

        // ---- A render kept across save and reopen, stretched since, returns to the plugin's edits ----
        check(session.renderAra({ orphan }).wasOk() && session.stretchParts({ orphan }, 1.2, false).wasOk(), "D87 render, then stretch the rendered part to 120 %");
        check(session.save(document).wasOk() && session.open(document).wasOk(), "D87 save and reopen with a rendered part");
        const auto kept = onlyAudioPart(session);
        check(!session.isAraPart(kept) && session.audioPart(kept)->araRenderedFrom == name, "D87 the reopened part still names its plugin");
        check(session.editWithAra({ kept }, plugin).wasOk() && session.isAraPart(kept) && std::abs(session.audioPart(kept)->stretch - 1.8) < 1.0e-6
              && std::abs(session.audioPart(kept)->lengthSeconds - 3.6) < 1.0e-6 && session.audioPart(kept)->reference == session.audioPart(kept)->reference.replace(" ARA", ""),
              "D87 it returns to ARA on its original file, with the stretch made since");
        check(araNotes(kept, analysed) == notes, "D87 with its notes");
        {
            const auto audio = renderBuffer(araEdit(), rate, 512, 7.0);
            check(std::abs(soundingFrom(audio, rate, 0.05f) - 2.0) < 0.06 && std::abs(soundingUntil(audio, rate, 0.05f) - 5.6) < 0.06
                  && std::abs(frequencyOf(audio, rate, 2.6, 5.0) - hertz) < hertz * 0.01, "D87 and plays through the plugin at the new length");
        }
        // Remove ARA on a rendered part discards the way back and keeps the rendered file.
        check(session.renderAra({ kept }).wasOk(), "D87 render again");
        const auto renderedFile = session.audioPart(kept)->reference;
        check(session.removeAra({ kept }).wasOk() && session.audioPart(kept)->araRenderedFrom.isEmpty() && session.audioPart(kept)->reference == renderedFile
              && !session.canRemoveAra({ kept }), "D87 Remove ARA on a rendered part keeps the file and forgets the plugin");
        check(session.undo() && session.audioPart(kept)->araRenderedFrom == name, "D87 undo brings the way back again");

        // ---- Two pieces of one file keep their edits when the project moves and when the plugin was away for a while ----
        check(session.editWithAra({ kept }, plugin).wasOk() && session.splitParts({ kept }, { session.beatAtSeconds(3.5) }, false).wasOk() && audioParts() == 2, "D87 two ARA pieces");
        const auto bothRestored = [&](const juce::String& when)
        {
            check(audioParts() == 2, ("D87 two pieces " + when).toRawUTF8());
            for (const auto& p : session.parts())
                if (p.audio)
                {
                    const int found = araNotes(p.identity, analysed);
                    check(session.isAraPart(p.identity) && found == notes && !analysed,
                          ("D87 each piece has its edits, without a new analysis, " + when + " (" + juce::String(found) + " notes, analysed " + juce::String(static_cast<int>(analysed)) + ")").toRawUTF8());
                }
        };
        check(session.save(document).wasOk() && session.open(document).wasOk(), "D87 save and reopen two pieces");
        bothRestored("after reopening");
        const auto moved = folder.getChildFile("Moved.composer");
        check(session.save(document).wasOk() && document.copyDirectoryTo(moved) && session.open(moved).wasOk(), "D87 open the project from another place");
        bothRestored("after the project moved");
        check(session.save(moved).wasOk(), "D87 save the moved project");
        // VocAlign loses a part whose ID changes, even when it is told the old one: a project that moves keeps its IDs.
        const auto savedIds = [](const juce::File& project)
        {
            juce::StringArray ids;
            const std::function<void(const juce::XmlElement&)> visit = [&](const juce::XmlElement& element)
            {
                if (element.hasAttribute("araModID")) ids.add(element.getStringAttribute("araSourceID") + " " + element.getStringAttribute("araModID"));
                for (const auto* child : element.getChildIterator()) visit(*child);
            };
            if (const auto xml = juce::parseXML(project.getChildFile("Project.xml"))) visit(*xml);
            return ids;
        };
        check(savedIds(moved).size() == 2 && savedIds(moved) == savedIds(document), "D124 a project that moved keeps its parts' IDs");
        for (const auto& description : plugins.getARACompatiblePlugDescriptions()) plugins.knownPluginList.removeType(description);
        check(session.open(moved).wasOk() && session.save(moved).wasOk(), "D87 open and save without the plugin");
        scanMelodyne(melodyne);
        session.reconcileAra();
        bothRestored("when the plugin is back in the same session");
        // Saved asleep, opened with the plugin.
        for (const auto& description : plugins.getARACompatiblePlugDescriptions()) plugins.knownPluginList.removeType(description);
        check(session.save(moved).wasOk() && session.open(moved).wasOk() && session.save(moved).wasOk(), "D87 save asleep");
        scanMelodyne(melodyne);
        check(session.open(moved).wasOk(), "D87 open a project saved asleep");
        bothRestored("after opening a project saved asleep");
        check(session.save(moved).wasOk() && session.open(moved).wasOk(), "D87 save awake and reopen");
        bothRestored("after the next save");

        // ---- D124: edits keep the file they were made on, whatever the device's rate when the project opens ----
        const auto withoutHome = [](const juce::String& text) // as saved before the IDs named the project's first folder
        {
            const juce::String start(" composerAraHome=\"");
            return text.replace(start + text.fromFirstOccurrenceOf(start, false, false).upToFirstOccurrenceOf("\"", false, false) + "\"", "");
        };
        const auto forgetRate = [&withoutHome](const juce::File& project) // as saved before the rate was kept
        {
            const auto xml = project.getChildFile("Project.xml");
            const auto text = xml.loadFileAsString();
            juce::String older = text;
            for (const auto* value : { "0", "44100" }) older = older.replace(" composerAraSourceRate=\"" + juce::String(value) + "\"", "");
            older = withoutHome(older);
            check(older != text && !older.contains("composerAraSourceRate") && !older.contains("composerAraHome") && xml.replaceWithText(older), "D124 an older document");
        };
        session.araRateForTests = 44100;
        check(session.open(moved).wasOk(), "D124 open at another device rate");
        bothRestored("at another device rate");
        check(session.save(moved).wasOk(), "D124 save at another device rate");
        forgetRate(moved);
        check(session.open(moved).wasOk(), "D124 open an older document at another device rate");
        bothRestored("in an older document at another device rate");
        const auto elsewhere = folder.getChildFile("Elsewhere.composer");
        forgetRate(moved.getChildFile("Project.xml").existsAsFile() && session.save(moved).wasOk() ? moved : juce::File());
        check(moved.copyDirectoryTo(elsewhere) && session.open(elsewhere).wasOk(), "D124 open an older document that moved, at another device rate");
        bothRestored("in an older document that moved, at another device rate");

        // Edits made on a copy stay on that copy.
        check(session.newComposition().wasOk() && session.addAudioTrack().wasOk(), "D124 a project at another device rate");
        check(session.importAudio({ folder.getChildFile("voice.wav") }, session.selectedTrackIdentity(), 0).wasOk(), "D124 import the tone");
        finishImport(session);
        check(session.editWithAra({ onlyAudioPart(session) }, plugin).wasOk(), "D124 a new part enters Melodyne");
        const int onCopy = araNotes(onlyAudioPart(session), analysed);
        const auto copied = folder.getChildFile("OnCopy.composer");
        check(session.save(copied).wasOk() && copied.getChildFile("Audio").getChildFile("voice 44100 Hz.wav").existsAsFile(), "D124 it reads a copy at the device's rate");
        session.araRateForTests = 0;
        check(session.open(copied).wasOk() && araNotes(onlyAudioPart(session), analysed) == onCopy && !analysed, "D124 its edits come back at the file's own rate");
        // The first save moved an untitled project; saving it as another, and again, moves an open one.
        const auto firstIds = savedIds(copied);
        const auto savedAs = folder.getChildFile("SavedAs.composer");
        check(session.save(savedAs).wasOk() && session.save(savedAs).wasOk() && firstIds.size() == 1 && savedIds(savedAs) == firstIds, "D124 a project saved as another keeps its parts' IDs");
        check(session.open(savedAs).wasOk() && araNotes(onlyAudioPart(session), analysed) == onCopy && !analysed, "D124 and its edits");
        check(session.open(copied).wasOk() && session.save(copied).wasOk() && savedIds(copied) == firstIds, "D124 the first save keeps the IDs of the untitled project");
        // Without its first folder a document's IDs name the place it is in, as they always did.
        const auto copiedXml = copied.getChildFile("Project.xml");
        check(copiedXml.replaceWithText(withoutHome(copiedXml.loadFileAsString())) && session.open(copied).wasOk()
              && araNotes(onlyAudioPart(session), analysed) == onCopy && !analysed, "D124 a document without its first folder keeps its edits");
        check(session.save(copied).wasOk(), "D124 save it in its place: older documents name the copy by its path");
        forgetRate(copied);
        check(session.open(copied).wasOk() && araNotes(onlyAudioPart(session), analysed) == onCopy && !analysed, "D124 also from an older document");
        // Leaving and entering again starts afresh, on the file for the device's rate.
        check(session.removeAra({ onlyAudioPart(session) }).wasOk(), "D124 Remove ARA");
        waitForStretch(session, onlyAudioPart(session));
        check(session.editWithAra({ onlyAudioPart(session) }, plugin).wasOk()
              && composerAraAudioFile(*araClip(onlyAudioPart(session))).getFile() == session.audioOriginalFile(onlyAudioPart(session)), "D124 a part entering again reads the file for the device's rate");
    }
    folder.deleteRecursively();
    std::cout << "PASS: D87 ARA parts through Melodyne\n";
    return 0;
}
