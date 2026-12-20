#pragma once
#include "SlipChecks.h"

namespace composer
{
// D105 sample zoom in the arrangement: the zoom reaches 384 000 px per beat, positions stay exact three hours in
// through the bounded axis window, the scroll bar spans the whole arrangement, the waveform draws the file's own
// samples (a line, dots from 6 px) and peaks, and audio edits land on whole samples while MIDI keeps its grid.
struct SampleZoomChecks
{
    using UI = AudioEditingUIChecks;
    static constexpr double endBeat = 21500; // just short of three hours at 120 bpm

    // 48 kHz mono, silent but for: ±0.8 alternating samples 1000–1039, a one-sample click at 24 000 and a ±1.0
    // block at 26 000–27 999 (the full-height reference beside the click).
    static juce::File writeProbe(const juce::File& file)
    {
        file.deleteFile();
        juce::AudioBuffer<float> audio(1, 48000);
        audio.clear();
        for (int i = 1000; i < 1040; ++i) audio.setSample(0, i, (i % 2 == 0) ? 0.8f : -0.8f);
        audio.setSample(0, 24000, 1.0f);
        for (int i = 26000; i < 28000; ++i) audio.setSample(0, i, (i % 2 == 0) ? 1.0f : -1.0f);
        std::unique_ptr<juce::OutputStream> stream(file.createOutputStream().release());
        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor(stream, juce::AudioFormatWriterOptions().withSampleRate(48000).withNumChannels(1).withBitsPerSample(32)
            .withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
        require(writer != nullptr && writer->writeFromAudioSampleBuffer(audio, 0, audio.getNumSamples()), "D105 probe written");
        return file;
    }
    static bool integral(double value) { return std::abs(value - std::round(value)) < 1.0e-4; }

    static void run(const juce::File& directory, const juce::File& renders)
    {
        const auto sources = directory.getChildFile("SampleZoomSources");
        sources.createDirectory();
        const auto probe = writeProbe(sources.getChildFile("Probe.wav"));
        MainComponent main(directory.getChildFile("SampleZoomUI"));
        main.setSize(1400, 900);
        auto& session = main.session;
        auto& view = main.arrangement;
        auto& timeline = view.timelineView();
        require(session.newComposition().wasOk(), "D105 fixture");
        const auto midiTrack = session.trackIdentity(0);
        require(session.addAudioTrack().wasOk() && session.setTrackColour(session.selectedTrackIdentity(), juce::Colour(0xff2e7d6e)).wasOk(), "D105 an audio track");
        const auto audioTrack = session.selectedTrackIdentity();
        require(session.setTrackHeights({ { audioTrack, trackHeight::normal } }).wasOk(), "D105 a Normal (76 px) row");
        main.importAudioFiles({ probe }, audioTrack, endBeat);
        UI::settle(main);
        require(session.addPart(UI::indexOf(session, midiTrack), endBeat - 8, 4).wasOk(), "D105 a MIDI part just before it");
        const auto rate = session.displaySampleRate();
        const auto audioPart = UI::audioOn(session, audioTrack).front();
        const auto startSeconds = session.audioPart(audioPart.identity)->startSeconds;
        require(integral(startSeconds * rate), "D105 the fixture part starts on a sample");
        main.refresh();

        // ---- Depth: the zoom stops at 384 000 px per beat; at 120 bpm and 48 kHz that is 16 px per sample ----
        view.zoom(1.0e9);
        require(std::abs(session.viewZoom().arrangementPixelsPerBeat - 384000) < 1.0e-6 && std::abs(view.timelineScale() - 384000) < 1.0e-6,
                "D105 the zoom stops at 384 000 px per beat");
        view.zoom(1.25);
        require(std::abs(view.timelineScale() - 384000) < 1.0e-6, "D105 Zoom In stops at the limit");
        const auto scale = view.timelineScale();
        const auto label = view.trackColumnWidth();
        const auto pxPerSample = scale * session.beatAtSeconds(1.0) / rate;
        require(pxPerSample > 15 && pxPerSample < 18, ("D105 about 16 px per sample: " + juce::String(pxPerSample)).toRawUTF8());

        // ---- Exact three hours in: the window keeps positions to well under a pixel ----
        const auto beatOfSample = [&](double sample) { return session.beatAtSeconds(startSeconds + sample / 48000.0); };
        const auto localX = [&](double beat) { return static_cast<double>(view.timelineX(beat)) - view.viewport.getViewPositionX(); };
        const auto showSample = [&](double sample, double atX) { view.scrollHorizontally(label + beatOfSample(sample) * scale - atX); };
        showSample(1000, 500);
        require(timeline.getWidth() <= 4194304 && timeline.getWidth() > 1000, "D105 the timeline is a bounded window of the arrangement");
        for (const auto sample : { 1000.0, 1001.0, 1020.0 })
        {
            const auto beat = beatOfSample(sample);
            const auto exact = label + beat * scale - view.horizontalView();
            require(std::abs(localX(beat) - exact) < 0.5, ("D105 a sample three hours in is drawn within half a pixel: " + juce::String(localX(beat) - exact)).toRawUTF8());
        }
        require(std::abs(localX(beatOfSample(1000)) - 500) < 1.0, "D105 the view shows the sample where it was asked");

        // ---- The waveform: a line through the samples, dots from 6 px apart ----
        UI::loadWaveforms(main);
        const auto rect = view.partBounds(audioPart);
        const auto snapshotAt = [&](double fromSample, int samples)
        {
            const auto x0 = juce::roundToInt(view.timelineX(beatOfSample(fromSample))) - 8;
            const auto x1 = juce::roundToInt(view.timelineX(beatOfSample(fromSample + samples))) + 8;
            const juce::Rectangle<int> area(x0, juce::roundToInt(rect.getY()), x1 - x0, juce::roundToInt(rect.getHeight()));
            return std::pair { timeline.createComponentSnapshot(area), area };
        };
        const auto partColour = juce::Colour(0xff2e7d6e);
        const auto bright = [&](const juce::Image& image, int x, int y)
        {
            if (!image.getBounds().contains(x, y)) return false;
            return image.getPixelAt(x, y).getBrightness() > partColour.getBrightness() + 0.25f;
        };
        // A dot: a filled 3 x 3 block near the column's peak (a bare line's apex is never 3 px wide).
        const auto dotAt = [&](const juce::Image& image, int x, int y)
        {
            for (int cy = y - 2; cy <= y + 2; ++cy)
            {
                bool full = true;
                for (int dx = -1; dx <= 1 && full; ++dx)
                    for (int dy = -1; dy <= 1 && full; ++dy) full = bright(image, x + dx, cy + dy);
                if (full) return true;
            }
            return false;
        };
        // The brightest y in a column (the line or a dot), relative to the part's centre: up is negative.
        const auto peakY = [&](const juce::Image& image, int x)
        {
            int best = -1;
            float most = -1;
            for (int y = 16; y < image.getHeight() - 2; ++y)
                if (const auto b = image.getPixelAt(x, y).getBrightness(); b > most) { most = b; best = y; }
            return best;
        };
        {
            showSample(1000, 400);
            auto [image, area] = snapshotAt(1000, 12);
            if (renders != juce::File()) { renders.createDirectory(); UI::write(image, renders.getChildFile("sample-zoom-dots.png")); }
            const auto centre = image.getHeight() / 2 + 6; // the waveform area sits under the 13-px caption
            for (int i = 1000; i < 1010; ++i)
            {
                const auto x = juce::roundToInt(view.timelineX(beatOfSample(i))) - area.getX();
                const auto y = peakY(image, x);
                require(i % 2 == 0 ? y < centre - 8 : y > centre + 8, ("D105 the line passes through sample " + juce::String(i) + " on its side of zero").toRawUTF8());
                require(dotAt(image, x, y), ("D105 a dot on sample " + juce::String(i) + " at 16 px").toRawUTF8());
            }
        }
        {
            view.zoom(0.25); // 4 px per sample: no dots
            showSample(1000, 400);
            auto [image, area] = snapshotAt(1000, 12);
            int dots = 0;
            for (int i = 1000; i < 1010; ++i)
            {
                const auto x = juce::roundToInt(view.timelineX(beatOfSample(i))) - area.getX();
                const auto y = peakY(image, x);
                if (dotAt(image, x, y)) ++dots;
            }
            require(dots == 0, ("D105 no dots below 6 px apart: " + juce::String(dots)).toRawUTF8());
        }

        // ---- File peaks between 1 and 256 samples per pixel: a single-sample click keeps its full height ----
        {
            view.zoom(1.0 / (4.0 * 100.0) * 1.0); // from 4 px per sample to 1/100: 100 samples per pixel
            require(scale / view.timelineScale() > 1000 && view.timelineScale() * session.beatAtSeconds(1.0) / rate < 1.0 / 50,
                    "D105 the view is at about 100 samples per pixel");
            showSample(24000, 500);
            UI::loadWaveforms(main);
            auto [image, area] = snapshotAt(23000, 6000);
            if (renders != juce::File()) UI::write(image, renders.getChildFile("sample-zoom-peaks.png"));
            const auto topOf = [&](int x)
            {
                for (int y = 14; y < image.getHeight(); ++y) if (bright(image, x, y)) return y;
                return image.getHeight();
            };
            const auto clickX = juce::roundToInt(view.timelineX(beatOfSample(24000))) - area.getX();
            const auto blockX = juce::roundToInt(view.timelineX(beatOfSample(27000))) - area.getX();
            // The smooth outline's curves run through the midpoints between columns, so a lone peak's apex sits a
            // pixel or two under a flat block's top; the overview's 3-column max would leave it at about 60 %.
            require(std::abs(topOf(clickX) - topOf(blockX)) <= 3,
                    ("D105 the click reaches the full-scale height: " + juce::String(topOf(clickX)) + " vs " + juce::String(topOf(blockX))).toRawUTF8());
        }

        // ---- Snap at sample depth: audio edits on whole samples, Alt free, MIDI on its grid ----
        view.zoom(1.0e9);
        const auto audioNow = [&]
        {
            for (const auto& p : session.parts()) if (p.audio) return p;
            require(false, "D105 the audio part");
            return PartInfo();
        };
        const auto onSample = [&](const PartInfo& p) { return integral(session.audioPart(p.identity)->startSeconds * rate); };
        const auto leftButton = juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier);
        const auto altButton = juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::altModifier);
        // Trim the left edge by 37.5 samples: it lands on a whole sample; with Alt it does not.
        for (const bool alt : { false, true })
        {
            showSample(0, label + 200);
            const auto r = view.partBounds(audioNow());
            const juce::Point<float> edge { r.getX() + 2.0f, r.getCentreY() };
            const auto delta = static_cast<float>(37.5 * pxPerSample);
            timeline.mouseDown(UI::event(timeline, edge, alt ? altButton : leftButton));
            timeline.mouseDrag(UI::event(timeline, edge.translated(delta, 0), alt ? altButton : leftButton));
            if (!alt) require(view.audioTrimReadout().contains("sample "), ("D105 the trim readout gives the sample: " + view.audioTrimReadout()).toRawUTF8());
            timeline.mouseUp(UI::event(timeline, edge.translated(delta, 0), alt ? juce::ModifierKeys(juce::ModifierKeys::altModifier) : juce::ModifierKeys()));
            require(onSample(audioNow()) != alt, alt ? "D105 an Alt trim stays where the pointer is" : "D105 a trim at sample depth lands on a whole sample");
            require(session.undo(), "D105 undo the trim");
        }
        // Move the part by 62.5 samples.
        {
            showSample(200, label + 300);
            const auto r = view.partBounds(audioNow());
            const juce::Point<float> body { static_cast<float>(view.viewport.getViewPositionX() + label + 300), r.getCentreY() + 10.0f };
            const auto delta = static_cast<float>(62.5 * pxPerSample);
            timeline.mouseDown(UI::event(timeline, body, leftButton));
            timeline.mouseDrag(UI::event(timeline, body.translated(delta * 0.5f, 0), leftButton));
            timeline.mouseDrag(UI::event(timeline, body.translated(delta, 0), leftButton));
            timeline.mouseUp(UI::event(timeline, body.translated(delta, 0), {}));
            const auto moved = audioNow();
            require(std::abs(moved.start - audioPart.start) > 1.0e-6 && onSample(moved), "D105 a move at sample depth lands on a whole sample");
            require(session.undo(), "D105 undo the move");
        }
        // Split between two samples with the scissors: on a whole sample; with Alt where the pointer is.
        view.setTool(Arrangement::Tool::cut);
        for (const bool alt : { false, true })
        {
            showSample(1000, 600);
            const auto r = view.partBounds(audioNow());
            const juce::Point<float> at { static_cast<float>(view.timelineX(beatOfSample(1010.5))), r.getCentreY() };
            timeline.mouseMove(UI::event(timeline, at, alt ? juce::ModifierKeys(juce::ModifierKeys::altModifier) : juce::ModifierKeys()));
            timeline.mouseDown(UI::event(timeline, at, alt ? altButton : leftButton));
            if (!alt && renders != juce::File())
                UI::write(timeline.createComponentSnapshot(juce::Rectangle<float>(at.x - 330, r.getY() - 26, 700, r.getHeight() + 30).getSmallestIntegerContainer()),
                          renders.getChildFile("sample-zoom-split.png"));
            timeline.mouseUp(UI::event(timeline, at, alt ? juce::ModifierKeys(juce::ModifierKeys::altModifier) : juce::ModifierKeys()));
            std::vector<PartInfo> pieces;
            for (const auto& p : session.parts()) if (p.audio) pieces.push_back(p);
            require(pieces.size() == 2, "D105 the scissors split the audio part");
            const auto second = pieces[0].start > pieces[1].start ? pieces[0] : pieces[1];
            require(onSample(second) != alt, alt ? "D105 an Alt split stays where the pointer is" : "D105 a split at sample depth lands on a whole sample");
            require(session.undo(), "D105 undo the split");
        }
        view.setTool(Arrangement::Tool::select);
        // A MIDI part keeps its grid at the same depth.
        {
            PartInfo midi;
            for (const auto& p : session.parts()) if (!p.audio) midi = p;
            view.scrollHorizontally(label + (midi.start + 1) * scale - 400);
            const auto r = view.partBounds(midi);
            const juce::Point<float> body { std::max(r.getX(), static_cast<float>(view.viewport.getViewPositionX() + label + 50)), r.getCentreY() };
            timeline.mouseDown(UI::event(timeline, body, leftButton));
            timeline.mouseDrag(UI::event(timeline, body.translated(400.5f, 0), leftButton));
            timeline.mouseDrag(UI::event(timeline, body.translated(801.0f, 0), leftButton));
            timeline.mouseUp(UI::event(timeline, body.translated(801.0f, 0), {}));
            PartInfo after;
            for (const auto& p : session.parts()) if (!p.audio) after = p;
            require(std::abs(after.start - session.snapToGrid(after.start, scale)) < 1.0e-9, "D105 a MIDI part move keeps its grid at sample depth");
        }

        // ---- The scroll bar spans the whole arrangement; a window move keeps the beat under the pointer ----
        view.scrollHorizontally(0);
        require(view.horizontalView() == 0 && std::abs(view.timelineX(0) - view.viewport.getViewPositionX() - label) < 0.5, "D105 the view reaches the start");
        view.scrollHorizontally(1.0e15);
        // The arrangement ends 16 beats past its last part, as before D105; at full depth the view shows that end.
        const auto last = endBeat + session.beatAtSeconds(1.0) + 16;
        require(std::abs(localX(last) - view.viewport.getMaximumVisibleWidth()) < 1.0, "D105 the view reaches the end at full depth");
        showSample(1000, 500);
        const auto beatAt500 = (view.horizontalView() + 500 - label) / scale;
        view.scrollHorizontally(view.horizontalView() + 3.0e6);
        view.scrollHorizontally(view.horizontalView() - 3.0e6);
        require(std::abs((view.horizontalView() + 500 - label) / scale - beatAt500) < 0.5 / scale && std::abs(localX(beatAt500) - 500) < 0.5,
                "D105 scrolling across a window move keeps the beat under a fixed x");
        std::cout << "PASS: D105 sample zoom (depth, exact positions, samples and peaks, sample snap, scroll range)\n";
    }
};
}
