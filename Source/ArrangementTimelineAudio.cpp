#include "ArrangementTimeline.h"


namespace composer
{
void Arrangement::Timeline::paintWaveform(juce::Graphics& g, juce::Rectangle<float> area, const juce::File& file, double from, double to, juce::Colour ink, bool split,
                   float gain, bool flipped, std::function<double(double)> toFile, std::uint64_t map,
                   std::function<float(double)> curve, std::uint64_t curveKey)
{
    if (curve) map = (map ^ curveKey) * 1099511628211ull | 1ull;
    const auto scaled = [&curve, &toFile](waveform::ColumnPeaks peaks) -> waveform::ColumnPeaks
    {
        if (!curve) return peaks;
        return [peaks, curve = curve, toFile = toFile](double s, double e)
        {
            const auto [least, most] = peaks(s, e);
            const auto middle = (s + e) * 0.5;
            const auto k = curve(toFile ? toFile(middle) : middle);
            return std::pair { least * k, most * k };
        };
    };
    auto* thumb = thumbnailFor(file);
    const auto filePath = file.getFullPathName();
    const bool thumbReady = thumb != nullptr && thumb->getTotalLength() > 0;
    const auto cachedThumb = !thumbReady ? lastThumbnailState.find(filePath) : lastThumbnailState.end();
    if ((!thumbReady && cachedThumb == lastThumbnailState.end()) || to <= from || area.getHeight() < 2) return;
    if (thumbReady)
        lastThumbnailState[filePath] = { thumb->getHashCode(), thumb->getNumSamplesFinished(), thumb->getNumChannels() };
    const auto box = area.toNearestInt();
    const juce::Graphics::ScopedSaveState mirrored(g);
    // D72: a reversed part draws its file region right to left.
    if (flipped) g.addTransform(juce::AffineTransform::scale(-1.0f, 1.0f).translated(static_cast<float>(box.getX() * 2 + box.getWidth()), 0.0f));
    // D05 refinement: the waveform zoom scales the drawing only; peaks past the box are flattened at its edge.
    // D72: the part's gain scales it too, so the drawing shows the level it plays at.
    const auto zoom = static_cast<float>(owner.session.waveformZoom()) * gain;
    // Only the columns inside the clip are read and drawn.
    const auto visible = box.getIntersection(g.getClipBounds());
    if (visible.isEmpty()) return;
    const auto channels = thumbReady ? thumb->getNumChannels() : cachedThumb->second.channels;
    const bool halves = split && channels >= 2;
    auto upper = box, lower = box;
    if (halves) lower = upper.removeFromBottom(box.getHeight() / 2);
    g.setColour(ink);
    auto* reader = toFile ? nullptr : sampleReaders.readerFor(file);
    const auto samplesPerPixel = reader != nullptr ? (to - from) / area.getWidth() * reader->sampleRate : waveform::overviewSamplesPerPixel;
    if (reader != nullptr && samplesPerPixel < 1.0)
    {
        const auto zoomAt = curve ? zoom * curve((from + to) * 0.5) : zoom; // D77: one sample's width: the curve is level
        // D105: single samples, a line through them; a dot on each once they are 6 px apart.
        if (halves)
        {
            paintSampleLine(g, *reader, area.withTop(static_cast<float>(upper.getY())).withHeight(static_cast<float>(upper.getHeight())), visible, from, to, 0, 1, zoomAt, ink);
            paintSampleLine(g, *reader, area.withTop(static_cast<float>(lower.getY())).withHeight(static_cast<float>(lower.getHeight())), visible, from, to, 1, 2, zoomAt, ink);
        }
        else paintSampleLine(g, *reader, area, visible, from, to, 0, static_cast<int>(reader->numChannels), zoomAt, ink);
    }
    else
    {
        // From 1 to 256 samples per pixel the column peaks come from the file, so transients stay exact.
        const bool raw = thumbReady && reader != nullptr && samplesPerPixel < waveform::overviewSamplesPerPixel;
        const auto paint = [&](juce::Rectangle<int> into, int first, int last)
        {
            WaveformOutline of;
            of.file = filePath;
            of.thumbnail = thumbReady ? thumb->getHashCode() : cachedThumb->second.hash;
            of.loaded = thumbReady ? thumb->getNumSamplesFinished() : cachedThumb->second.loaded;
            of.map = map; of.first = first; of.last = last; of.from = from; of.to = to; of.zoom = zoom;
            if (!thumbReady)
            {
                fillKeptWaveform(g, into, visible, of, {}, false);
                return;
            }
            if (raw) waveform::fillSmooth(g, into, visible, from, to, zoom, scaled(rawPeaks(*reader, into, visible, from, to, first, last)), 2);
            else if (toFile)
            {
                auto peaks = waveform::thumbnailPeaks(*thumb, first, last);
                fillKeptWaveform(g, into, visible, of, scaled([peaks, toFile](double s, double e)
                {
                    const auto a = toFile(s), b = toFile(e);
                    return peaks(std::min(a, b), std::max(a, b) + 1.0e-5);
                }));
            }
            else fillKeptWaveform(g, into, visible, of, scaled(waveform::thumbnailPeaks(*thumb, first, last)));
        };
        if (halves) { paint(upper, 0, 1); paint(lower, 1, 2); }
        else paint(box, 0, channels);
    }
    if (halves)
    {
        // From the Big height upward each channel takes its own half, a faint seam between them.
        g.setColour(ink.withMultipliedAlpha(0.25f));
        g.fillRect(box.getX(), lower.getY(), box.getWidth(), 1);
    }
}

void Arrangement::Timeline::paintSampleLine(juce::Graphics& g, juce::AudioFormatReader& reader, juce::Rectangle<float> into, juce::Rectangle<int> visible,
                            double from, double to, int first, int last, float zoom, juce::Colour ink)
{
    if (into.getHeight() < 2 || into.getWidth() <= 0) return;
    const auto rate = reader.sampleRate;
    const auto pixelsPerSecond = into.getWidth() / (to - from);
    const auto pixelsPerSample = pixelsPerSecond / rate;
    const auto xOf = [&](juce::int64 sample) { return static_cast<float>(into.getX() + (sample / rate - from) * pixelsPerSecond); };
    // One sample past each visible edge, so the line runs off the clip instead of stopping short of it.
    const auto left = std::max(static_cast<double>(visible.getX()), static_cast<double>(into.getX()));
    const auto right = std::min(static_cast<double>(visible.getRight()), static_cast<double>(into.getRight()));
    const auto firstSample = std::max<juce::int64>(0, static_cast<juce::int64>(std::floor((from + (left - into.getX()) / pixelsPerSecond) * rate)) - 1);
    const auto lastSample = std::min<juce::int64>(reader.lengthInSamples - 1, static_cast<juce::int64>(std::ceil((from + (right - into.getX()) / pixelsPerSecond) * rate)) + 1);
    const auto mid = into.getCentreY(), half = into.getHeight() * 0.5f - 1.0f;
    g.setColour(ink.withMultipliedAlpha(0.37f));
    g.fillRect(juce::Rectangle<float>(static_cast<float>(left), mid - 0.25f, static_cast<float>(right - left), 0.5f));
    if (lastSample < firstSample) return;
    const auto count = static_cast<int>(lastSample - firstSample + 1);
    juce::AudioBuffer<float> buffer(static_cast<int>(reader.numChannels), count);
    buffer.clear();
    reader.read(&buffer, 0, count, firstSample, true, true);
    const auto channels = std::min(last, buffer.getNumChannels());
    const auto yOf = [&](int i)
    {
        float sum = 0.0f;
        for (int channel = first; channel < channels; ++channel) sum += buffer.getSample(channel, i);
        const auto value = juce::jlimit(-1.0f, 1.0f, sum / static_cast<float>(std::max(1, channels - first)) * zoom);
        return mid - value * half;
    };
    juce::Path line;
    for (int i = 0; i < count; ++i)
    {
        const juce::Point<float> point { xOf(firstSample + i), yOf(i) };
        if (i == 0) line.startNewSubPath(point); else line.lineTo(point);
    }
    g.setColour(ink);
    g.strokePath(line, juce::PathStrokeType(1.25f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    if (pixelsPerSample < 6.0) return;
    constexpr float radius = 2.25f;
    g.setColour(ink.withAlpha(std::min(1.0f, ink.getFloatAlpha() * 1.2f)));
    for (int i = 0; i < count; ++i)
        g.fillEllipse(xOf(firstSample + i) - radius, yOf(i) - radius, radius * 2, radius * 2);
}

void Arrangement::Timeline::fillKeptWaveform(juce::Graphics& g, juce::Rectangle<int> into, juce::Rectangle<int> visible, WaveformOutline of, const waveform::ColumnPeaks& peaksOf, bool allowCompute)
{
    auto columns = into.getHorizontalRange().getIntersectionWith(visible.getHorizontalRange());
    columns = columns.getIntersectionWith(g.getClipBounds().getHorizontalRange()); // a playhead strip fills only its own runs
    if (columns.isEmpty() || into.getHeight() < 2) return;
    // Each run of 128 columns is its own kept outline, filled inside its own columns: a 10-pixel repaint converts
    // and fills one short outline instead of the whole visible width, and a scroll traces only the runs it reveals.
    // An outline reaches two columns into its neighbours, so the curve between them is whole at the seam.
    constexpr int run = 128, overlap = 2;
    of.width = into.getWidth(); of.height = into.getHeight();
    const auto place = juce::AffineTransform::translation(static_cast<float>(into.getX()), static_cast<float>(into.getY()));
    for (int r = (columns.getStart() - into.getX()) / run, last = (columns.getEnd() - 1 - into.getX()) / run; r <= last; ++r)
    {
        of.columnsFrom = r * run;
        of.columnsTo = std::min(of.width, of.columnsFrom + run);
        auto& kept = waveformOutlines[of.hash()];
        kept.used = outlinePaint;
        if (!(kept.of == of) || kept.path.isEmpty())
        {
            if (!allowCompute) continue;
            kept.of = of;
            kept.path = waveform::smoothOutline({ 0, 0, of.width, of.height }, { std::max(0, of.columnsFrom - overlap), std::min(of.width, of.columnsTo + overlap) },
                                              of.from, of.to, of.zoom, peaksOf, 1);
        }
        const juce::Graphics::ScopedSaveState saved(g);
        g.reduceClipRegion(into.getX() + of.columnsFrom, into.getY() - 1, of.columnsTo - of.columnsFrom, into.getHeight() + 2);
        g.fillPath(kept.path, place);
    }
}

auto Arrangement::Timeline::partLook(const PartInfo& part, juce::Rectangle<float> rect, juce::Colour colour, bool selected) -> PartLook
{
    PartLook look { colour, colour, {}, selected, rect.getHeight() >= titleBandMinimum };
    // A missing or muted part takes the quieter tone: its content is not heard.
    if (selected) look.body = part.muted || part.missing ? style::colours::selectedPartMuted : style::colours::selectedPart;
    look.title = part.missing || part.muted ? palette::text : foregroundOn(look.band ? colour : look.body);
    return look;
}

void Arrangement::Timeline::paintPartBody(juce::Graphics& g, juce::Rectangle<float> rect, const PartLook& look)
{
    const juce::Graphics::ScopedSaveState saved(g);
    if (look.band) g.reduceClipRegion(rect.toNearestInt().withTop(juce::roundToInt(rect.getY() + titleBandHeight)));
    g.setColour(look.body);
    g.fillRoundedRectangle(rect, style::metrics::controlRadius);
}

void Arrangement::Timeline::paintAudioPart(juce::Graphics& g, const PartInfo& part, juce::Rectangle<float> rect, const PartLook& look)
{
    const auto colour = look.track;
    const auto gainInk = look.selected && !part.muted ? foregroundOn(look.body) : style::colours::capLight;
    const auto gainZero = look.selected && !part.muted ? foregroundOn(look.body) : palette::text;
    const auto titleFont = look.selected ? style::font(11.0f).boldened() : style::font(11.0f);
    const auto fades = [&] { overBandAndBody(g, rect, look, [&](juce::Colour on) { paintFades(g, part, rect, part.missing ? colour : on); }); };
    const juce::Graphics::ScopedSaveState saved(g);
    g.reduceClipRegion(rect.toNearestInt());
    // D70: the name starts 12 px in, clear of the corner handle, or just past a fade in or crossfade.
    const auto layout = fadeLayout(part, rect);
    const float rest = layout ? std::max(12.0f, (layout->overlapIn > 0 ? layout->overlapEnd : layout->fadeIn > 0 ? layout->inEnd : rect.getX()) - rect.getX() + 6.0f) : 12.0f;
    const float lead = stickyLead(rect, rest, part.name);
    const auto caption = captionArea(rect, lead, look.band);
    g.setFont(titleFont);
    if (part.missing)
    {
        // D05: no waveform; the warning glyph and "Not found" in danger, and what it does now.
        auto line = caption;
        style::drawIcon(g, style::Icon::warning, line.removeFromLeft(11).withSizeKeepingCentre(11, 11), palette::danger);
        line.removeFromLeft(4);
        g.setColour(palette::text);
        const int nameWidth = std::min(juce::roundToInt(line.getWidth()), juce::roundToInt(textWidth(g.getCurrentFont(), part.name)) + 2);
        g.drawText(part.name, line.removeFromLeft(static_cast<float>(nameWidth)).toNearestInt(), juce::Justification::centredLeft, true);
        g.setColour(palette::danger);
        g.drawText(juce::String::fromUTF8(" · Not found"), line.toNearestInt(), juce::Justification::centredLeft, true);
        if (rect.getHeight() >= 34)
        {
            g.setColour(palette::secondary);
            g.setFont(float(style::metrics::small));
            g.drawText(juce::String::fromUTF8("Plays silence · Relink Missing Audio…"),
                       juce::Rectangle<float>(rect.getX() + 7, rect.getBottom() - 15, rect.getWidth() - 14, 12).toNearestInt(),
                       juce::Justification::centredLeft, true);
        }
        fades();
        if (owner.session.showGainLines() && !owner.session.gainCurvePoints(part.identity).empty()) paintGainLine(g, part, rect, gainInk, gainZero); // D77: greyed
        return;
    }
    const auto ink = part.muted ? palette::text : foregroundOn(look.body);
    const auto view = slippedView(part.identity, stretchedView(part.identity, audioView(part.identity)));
    const bool takes = owner.session.isAudioTakePart(part.identity); // D76
    // A repaint that misses the caption row (a playhead strip lower down) or a recording overlay over it skips its text.
    if (!g.getClipBounds().toFloat().intersects(caption) || captionCoveredByRecording(part.track, caption)) {}
    else if (part.muted) paintMutedCaption(g, part.name, caption);
    else paintAudioCaption(g, part.name + (takes ? takesSuffix(part.identity) : modeSuffix(view)), caption, look.title, ink, view, rect.getY() + 17.0f);
    if (!view) return;
    if (takes)
    {
        paintAudioComp(g, part, rect, look, ink);
        fades();
        if (owner.session.showGainLines()) paintGainLine(g, part, rect, gainInk, gainZero); // D77
        return;
    }
    // D71: offsets and lengths are in the part's (stretched) time; the file's own seconds divide by the stretch.
    double from = view->offsetSeconds;
    if (trimmingPart.isValid() && part.identity == trimmingPart)
        from += owner.session.secondsAtBeat(part.start) - view->startSeconds;
    // D105: a rect clipped to the axis window draws only its own share of the part's seconds, through the tempo map.
    const auto firstBeat = std::max(part.start, beatOfX(rect.getX())), lastBeat = std::min(part.start + part.length, beatOfX(rect.getRight()));
    from += owner.session.secondsAtBeat(firstBeat) - owner.session.secondsAtBeat(part.start);
    const int row = rowOfTrack(part.track);
    const bool split = row >= 0 && height(row) >= trackHeight::presets[3];
    const auto area = previewBounds(rect);
    const auto partInk = ink.withAlpha(part.muted ? (look.selected ? 0.75f : 0.4f) : view->preparing ? 0.41f
                                       : look.selected && owner.session.showGainLines() ? 0.5f : 0.75f); // the gain line shares its ink
    const auto curve = gainScale(part);
    forEachTempoSpan(firstBeat, lastBeat, [&](float x0, float x1, double s0, double s1)
    {
        paintPartWaveform(g, area.withLeft(x0).withRight(x1), *view, from + s0, from + s1, partInk, split, curve);
    });
    paintStripPreview(g, part, rect, *view, split, look.accent());
    fades();
    if (owner.session.showGainLines()) paintGainLine(g, part, rect, gainInk, gainZero); // D77
}

void Arrangement::Timeline::paintAudioComp(juce::Graphics& g, const PartInfo& part, juce::Rectangle<float> rect, const PartLook& look, juce::Colour ink)
{
    const int row = rowOfTrack(part.track);
    const bool split = row >= 0 && height(row) >= trackHeight::presets[3];
    const auto area = previewBounds(rect);
    for (const auto& piece : owner.session.compAudio(part.identity))
    {
        forEachTempoSpan(piece.start, piece.end, [&](float x0, float x1, double s0, double s1)
        {
            paintWaveform(g, area.withLeft(x0).withRight(x1), piece.file, piece.fileOffset + s0, piece.fileOffset + s1,
                          ink.withAlpha(part.muted ? (look.selected ? 0.75f : 0.4f) : 0.75f), split, static_cast<float>(audioAnalysis::dbToGain(piece.gainDb)));
        });
    }
    paintCompMarks(g, part.identity, part.start, rect, ink);
    const auto solo = owner.session.soloTake(owner.session.trackIdentity(part.track));
    for (const auto& cut : solo ? std::vector<ProjectSession::CompCrossfade>() : owner.session.compCrossfades(part.identity))
    {
        const bool dragged = draggingFade && draggingFade->part == part.identity && std::abs(draggingFade->beat - cut.beat) < 1.0e-6;
        const bool hovered = dragged || (hoverFade && hoverFade->part == part.identity && std::abs(hoverFade->beat - cut.beat) < 1.0e-6);
        const double seconds = dragged ? fadePreview : cut.seconds;
        const auto [left, right] = fadeEdges(cut.beat, seconds);
        const float cx = xOfBeat(cut.beat);
        if (right - left < 8.0f)
        {
            // Narrower than the glyph: the X marks it (10 x 8, text ink) under the name row.
            const float top = rect.getHeight() >= 34 ? rect.getY() + 16.0f : rect.getY() + 2.0f;
            g.setColour(hovered ? look.accent() : ink.withAlpha(0.9f));
            g.drawLine(cx - 5, top, cx + 5, top + 8, 1.2f);
            g.drawLine(cx - 5, top + 8, cx + 5, top, 1.2f);
            continue;
        }
        const auto box = juce::Rectangle<float>::leftTopRightBottom(left, rect.getY() + 1, right, rect.getBottom() - 1);
        g.setColour(palette::background.withAlpha(0.25f));
        g.fillRect(box);
        juce::Path out, in;
        const int steps = 24;
        for (int i = 0; i <= steps; ++i)
        {
            const float alpha = static_cast<float>(i) / steps;
            const float gOut = cut.equalGain ? 1.0f - alpha : tracktion::AudioFadeCurve::alphaToGainForType(tracktion::AudioFadeCurve::convex, 1.0f - alpha);
            const float gIn = cut.equalGain ? alpha : tracktion::AudioFadeCurve::alphaToGainForType(tracktion::AudioFadeCurve::convex, alpha);
            const float px = box.getX() + alpha * box.getWidth();
            const float yOut = box.getBottom() - gOut * box.getHeight(), yIn = box.getBottom() - gIn * box.getHeight();
            if (i == 0) { out.startNewSubPath(px, yOut); in.startNewSubPath(px, yIn); }
            else { out.lineTo(px, yOut); in.lineTo(px, yIn); }
        }
        overBandAndBody(g, rect, look, [&](juce::Colour on)
        {
            g.setColour(part.muted ? ink : foregroundOn(on));
            g.strokePath(out, juce::PathStrokeType(1.5f));
            g.strokePath(in, juce::PathStrokeType(1.5f));
        });
        if (hovered)
        {
            g.setColour(look.accent());
            g.fillRect(box.getX() - 1, box.getY(), 2.0f, box.getHeight());
            g.fillRect(box.getRight() - 1, box.getY(), 2.0f, box.getHeight());
        }
        if (dragged)
        {
            g.setFont(style::font(style::metrics::small));
            // Inside the part: its painting is clipped to it.
            paintFadeChip(g, box.getRight() + 4, rect.getY() + 2.0f, "Crossfade " + juce::String(juce::roundToInt(seconds * 1000.0)) + " ms"
                          + juce::String::fromUTF8(" \xc2\xb7 ") + (cut.equalGain ? "Equal gain" : "Equal power"));
        }
    }
    if (solo && rect.getHeight() >= 34)
    {
        g.setFont(float(style::metrics::small));
        g.setColour(look.accent());
        g.drawText("Solo " + owner.session.takeLaneName(owner.session.trackIdentity(part.track), *solo),
                   juce::Rectangle<float>(rect.getX() + 7, rect.getBottom() - 14, rect.getWidth() - 14, 12).toNearestInt(), juce::Justification::centredRight, true);
    }
}

auto Arrangement::Timeline::compFadeAt(juce::Point<float> point) const -> std::optional<std::pair<CompFade, bool>>
{
    if (point.x < owner.viewport.getViewPositionX() + labelWidth) return std::nullopt;
    const int r = rowAt(point.y);
    if (r < 0 || rows[static_cast<size_t>(r)].track < 0) return std::nullopt;
    for (const auto& part : partsOn(rows[static_cast<size_t>(r)].track))
    {
        if (!owner.session.isAudioTakePart(part.identity)) continue;
        const auto rect = bounds(part);
        if (!rect.contains(point)) continue;
        for (const auto& cut : owner.session.compCrossfades(part.identity))
        {
            const auto [left, right] = fadeEdges(cut.beat, cut.seconds);
            const CompFade fade { part.identity, cut.beat, cut.seconds, cut.equalGain };
            if (right - left >= 8.0f && (std::abs(point.x - left) <= 4.0f || std::abs(point.x - right) <= 4.0f)) return std::pair { fade, true };
            if (std::abs(point.x - xOfBeat(cut.beat)) <= 6.0f) return std::pair { fade, false };
        }
    }
    return std::nullopt;
}

void Arrangement::Timeline::forEachTempoSpan(double fromBeat, double toBeat, const std::function<void(float, float, double, double)>& paint) const
{
    if (!(toBeat > fromBeat) || scale <= 0) return;
    constexpr double rampStep = 8.0, shortest = 2.0; // pixels
    const auto map = owner.session.tempoPoints();
    std::vector<double> cuts { fromBeat };
    const auto cutAt = [&](double beat)
    {
        // On a whole pixel, and never closer than `shortest` to the previous cut or the end.
        const auto snapped = beatOfX(std::round(xOfBeatExact(beat)));
        if ((snapped - cuts.back()) * scale >= shortest && (toBeat - snapped) * scale >= shortest) cuts.push_back(snapped);
    };
    for (size_t i = 0; i < map.size(); ++i)
    {
        const auto begin = map[i].beat, end = i + 1 < map.size() ? map[i + 1].beat : toBeat;
        if (end <= fromBeat) continue;
        if (begin >= toBeat) break;
        if (begin > fromBeat) cutAt(begin);
        // Seconds bend with the beats along a ramp or a curve: short linear pieces follow them.
        if (i + 1 < map.size() && std::abs(map[i].curve) < 1.0f)
            for (auto beat = std::max(begin, fromBeat) + rampStep / scale; beat < std::min(end, toBeat); beat += rampStep / scale) cutAt(beat);
    }
    cuts.push_back(toBeat);
    const auto origin = owner.session.secondsAtBeat(fromBeat);
    auto s0 = 0.0;
    for (size_t i = 0; i + 1 < cuts.size(); ++i)
    {
        const auto s1 = owner.session.secondsAtBeat(cuts[i + 1]) - origin;
        paint(static_cast<float>(xOfBeatExact(cuts[i])), static_cast<float>(xOfBeatExact(cuts[i + 1])), s0, s1);
        s0 = s1;
    }
}

void Arrangement::Timeline::paintPartWaveform(juce::Graphics& g, juce::Rectangle<float> area, const ProjectSession::AudioPartView& view, double from, double to,
                       juce::Colour ink, bool split, const std::pair<std::function<float(double)>, std::uint64_t>& curve)
{
    auto fileFrom = from / view.stretch, fileTo = to / view.stretch;
    if (view.reversed)
    {
        const auto whole = view.sourceSeconds / view.stretch;
        std::tie(fileFrom, fileTo) = std::pair { whole - fileTo, whole - fileFrom };
    }
    if (view.originalSeconds > 0)
    {
        // D73: from the original through the warp map (D75: and the stretch), at once, whichever copy is playing
        // meanwhile.
        const auto markers = view.warpMarkers;
        const auto length = view.originalSeconds;
        paintWaveform(g, area, view.originalFile, fileFrom, fileTo, ink, split, static_cast<float>(audioAnalysis::dbToGain(view.gainDb)), view.reversed,
                      [markers, length](double w) { return audioQuantise::sourceOf(markers, length, w); }, warpMapKey(markers, length),
                      curve.first, curve.second);
        return;
    }
    paintWaveform(g, area, view.file, fileFrom, fileTo, ink, split, static_cast<float>(audioAnalysis::dbToGain(view.gainDb)), view.reversed,
                  {}, 0, curve.first, curve.second);
}

void Arrangement::Timeline::paintStripPreview(juce::Graphics& g, const PartInfo& part, juce::Rectangle<float> rect, const ProjectSession::AudioPartView& view, bool split, juce::Colour threshold)
{
    if (!owner.stripPreview) return;
    const auto found = std::find_if(owner.stripPreview->parts.begin(), owner.stripPreview->parts.end(),
                                    [&](const auto& entry) { return entry.first == part.identity; });
    if (found == owner.stripPreview->parts.end()) return;
    const auto xAt = [&](double partSeconds)
    {
        return static_cast<float>(xOfBeatExact(owner.session.beatAtSeconds(view.startSeconds + partSeconds)));
    };
    const auto& kept = found->second;
    std::vector<juce::Range<double>> gone;
    double from = 0;
    for (const auto& piece : kept)
    {
        if (piece.getStart() > from) gone.push_back({ from, piece.getStart() });
        from = piece.getEnd();
    }
    if (from < view.lengthSeconds) gone.push_back({ from, view.lengthSeconds });
    if (kept.size() == 1 && audioAnalysis::keepsWhole(kept, view.lengthSeconds)) gone.clear();
    g.setColour(palette::canvas.withAlpha(0.6f));
    for (const auto& r : gone) g.fillRect(juce::Rectangle<float>::leftTopRightBottom(xAt(r.getStart()), rect.getY(), xAt(r.getEnd()), rect.getBottom()));
    g.setColour(style::colours::capLight);
    for (const auto& piece : kept)
        for (const auto t : { piece.getStart(), piece.getEnd() })
            if (t > 1.0e-6 && t < view.lengthSeconds - 1.0e-6) g.fillRect(xAt(t) - 0.5f, rect.getY(), 1.0f, rect.getHeight());
    // The threshold as the waveform draws it: the same zoom and gain, around each channel's centre.
    const auto area = previewBounds(rect);
    const auto level = static_cast<float>(audioAnalysis::dbToGain(owner.stripPreview->thresholdDb + view.gainDb) * owner.session.waveformZoom());
    auto* thumb = thumbnailFor(view.file);
    const bool halves = split && thumb != nullptr && thumb->getNumChannels() >= 2;
    g.setColour(threshold);
    for (int channel = 0; channel < (halves ? 2 : 1); ++channel)
    {
        const auto box = halves ? (channel == 0 ? area.withHeight(area.getHeight() / 2) : area.withTrimmedTop(area.getHeight() / 2)) : area;
        const auto half = std::min(box.getHeight() / 2, box.getHeight() / 2 * level);
        for (const auto y : { box.getCentreY() - half, box.getCentreY() + half })
            for (float x = rect.getX(); x < rect.getRight(); x += 7.0f)
                g.fillRect(x, y - 0.5f, std::min(4.0f, rect.getRight() - x), 1.0f);
    }
}

void Arrangement::Timeline::paintTrimmedAway(juce::Graphics& g, const PartInfo& part, juce::Colour colour)
{
    auto away = part;
    away.length = trimPreview - part.start;
    const auto rect = bounds(away);
    g.setColour(colour.withAlpha(0.22f));
    g.fillRoundedRectangle(rect, style::metrics::controlRadius);
    if (const auto view = audioView(part.identity))
    {
        const juce::Graphics::ScopedSaveState saved(g);
        g.reduceClipRegion(rect.toNearestInt());
        const auto from = view->offsetSeconds;
        const auto area = previewBounds(rect);
        forEachTempoSpan(part.start, trimPreview, [&](float x0, float x1, double s0, double s1)
        {
            paintPartWaveform(g, area.withLeft(x0).withRight(x1), *view, from + s0, from + s1, colour.withAlpha(0.55f), false);
        });
    }
    else if (!part.audio)
    {
        const juce::Graphics::ScopedSaveState saved(g);
        g.reduceClipRegion(rect.toNearestInt());
        g.setColour(colour.withAlpha(0.55f));
        for (const auto& mark : notePreview(owner.session.notesForStart(part.identity, part.start), away.length, previewBounds(rect)))
            g.fillRect(mark);
    }
}

auto Arrangement::Timeline::stretchEdgeAt(juce::Point<float> position) const -> std::optional<std::pair<PartInfo, bool>>
{
    // A D70 fade handle keeps its place in the band.
    if (position.y < bodyTop() || position.x < owner.viewport.getViewPositionX() + labelWidth || inlineAreaAt(position) || fadeHandleAt(position)) return {};
    const auto parts = owner.session.parts();
    for (auto it = parts.rbegin(); it != parts.rend(); ++it)
    {
        const auto rect = bounds(*it);
        if (position.y < rect.getY() || position.y > rect.getBottom()) continue;
        if (position.x >= rect.getRight() - 6.0f && position.x <= rect.getRight() + 3.0f) return std::make_pair(*it, false);
        if (position.x >= rect.getX() - 3.0f && position.x <= rect.getX() + 6.0f) return std::make_pair(*it, true);
    }
    return {};
}

void Arrangement::Timeline::modifierKeysChanged(const juce::ModifierKeys& mods)
{
    // D104: Shift pressed or released mid-slip snaps or frees the grabbed point at once.
    if (slipDrag) { slipDrag->shift = mods.isShiftDown(); updateSlip(); return; }
    if (stretchDrag || noteGesture != NoteGesture::none || automationEditor.active() || !isMouseOver(true)) return;
    const auto position = getMouseXYRelative().toFloat();
    if (updateStretchHover(position, mods)) return;
    // Control released: the pointer takes the cursor it has without it.
    pointAgain(position, mods);
}

void Arrangement::Timeline::pointAgain(juce::Point<float> position, juce::ModifierKeys mods)
{
    auto source = juce::Desktop::getInstance().getMainMouseSource();
    const auto now = juce::Time::getCurrentTime();
    mouseMove(juce::MouseEvent(source, position, mods, juce::MouseInputSource::defaultPressure, 0, 0, 0, 0, this, this,
                               now, position, now, 0, false));
}

void Arrangement::Timeline::armStretch(const PartInfo& part, bool fromLeft, const juce::MouseEvent& e)
{
    partKeyboardTarget = true;
    // Selecting refreshes the timeline and cancels gestures, so it comes first.
    if (!owner.session.isPartSelected(part.identity))
    {
        owner.session.selectPart(part.identity);
        if (owner.onChanged) owner.onChanged();
    }
    StretchDrag s;
    s.grabbed = part.identity;
    s.track = owner.session.trackIdentity(part.track);
    s.fromLeft = fromLeft;
    s.audio = part.audio;
    s.parts = owner.session.selectedArrangementParts();
    if (!contains(s.parts, part.identity)) s.parts = { part.identity };
    s.limits = owner.session.stretchLimits(s.parts, fromLeft);
    s.start = part.start;
    s.end = part.start + part.length;
    s.downX = e.position.x;
    s.screen = e.getScreenPosition();
    stretchDrag = s;
    stretchHover.reset();
    setMouseCursor(style::stretchCursor());
}

void Arrangement::Timeline::dragStretch(const juce::MouseEvent& e)
{
    auto& s = *stretchDrag;
    if (!s.started)
    {
        if (std::abs(e.position.x - s.downX) < stretchThreshold) return;
        s.started = true;
        if (s.limits.refusal.isNotEmpty() && owner.onError) owner.onError(s.limits.refusal);
    }
    if (s.limits.refusal.isNotEmpty()) return;
    auto& session = owner.session;
    auto edge = std::max(0.0, (s.fromLeft ? s.start : s.end) + (e.position.x - s.downX) / scale);
    const bool snap = s.audio ? e.mods.isCommandDown() : !e.mods.isAltDown();
    if (snap) edge = session.snapToGrid(edge, scale);
    else if (s.audio && atSampleDepth(edge)) edge = toWholeSample(edge); // D105
    s.snapped = snap && session.gridStep(edge, scale) > 0;
    s.snapBeat = edge;
    // The grabbed part's ratio, in seconds for audio (locked to real time), in beats for MIDI.
    double raw = 1;
    if (s.audio)
    {
        const auto from = session.secondsAtBeat(s.start), to = session.secondsAtBeat(s.end), at = session.secondsAtBeat(edge);
        raw = (s.fromLeft ? to - at : at - from) / (to - from);
    }
    else raw = (s.fromLeft ? s.end - edge : edge - s.start) / (s.end - s.start);
    s.ratio = std::clamp(raw, s.limits.low, s.limits.high);
    s.limited = raw < s.limits.low - 1.0e-9 || raw > s.limits.high + 1.0e-9;
    if (s.limited) s.snapped = false;
    double furthest = 0;
    for (const auto& identity : s.parts)
        if (const auto info = findPartInfo(identity))
        {
            const auto stretched = stretchedPart(*info);
            furthest = std::max(furthest, stretched.start + stretched.length);
        }
    if (const auto needed = furthest + 16 / scale; needed > axisEnd) { axisEnd = needed; owner.layoutAxis(owner.horizontalView()); }
    repaint();
}

void Arrangement::Timeline::finishStretch()
{
    const auto s = *stretchDrag;
    stretchDrag.reset();
    repaint();
    if (!s.started) return; // D112: Control-click no longer opens the part menu
    if (s.limits.refusal.isNotEmpty() || std::abs(s.ratio - 1.0) < 1.0e-6) return;
    const auto result = owner.session.stretchParts(s.parts, s.ratio, s.fromLeft);
    owner.apply(result);
    if (result.failed()) owner.refresh();
}

auto Arrangement::Timeline::stretchedView(const juce::ValueTree& identity, std::optional<ProjectSession::AudioPartView> view) const -> std::optional<ProjectSession::AudioPartView>
{
    if (!view || !stretching(identity)) return view;
    const auto r = stretchDrag->ratio;
    const auto end = view->startSeconds + view->lengthSeconds;
    view->lengthSeconds *= r;
    if (stretchDrag->fromLeft) view->startSeconds = end - view->lengthSeconds;
    view->offsetSeconds *= r;
    view->sourceSeconds *= r;
    view->stretch *= r;
    view->fadeInSeconds *= r;
    view->fadeOutSeconds *= r;
    view->preparing = false;
    return view;
}

auto Arrangement::Timeline::stretchedPart(PartInfo part) const -> PartInfo
{
    if (!stretching(part.identity)) return part;
    if (part.audio)
    {
        if (const auto view = stretchedView(part.identity, audioView(part.identity)))
        {
            part.start = owner.session.beatAtSeconds(view->startSeconds);
            part.length = owner.session.beatAtSeconds(view->startSeconds + view->lengthSeconds) - part.start;
        }
        return part;
    }
    const auto end = part.start + part.length;
    part.length *= stretchDrag->ratio;
    if (stretchDrag->fromLeft) part.start = end - part.length;
    return part;
}

void Arrangement::Timeline::paintStretchOrigin(juce::Graphics& g, const PartInfo& original, juce::Rectangle<float> rect, juce::Colour ink)
{
    const auto before = bounds(original);
    const auto x = stretchDrag->fromLeft ? before.getX() : before.getRight();
    if (x <= rect.getX() + 1.0f || x >= rect.getRight() - 1.0f) return;
    const juce::Graphics::ScopedSaveState saved(g);
    g.reduceClipRegion(rect.toNearestInt());
    g.setColour(ink.withAlpha(0.5f));
    for (float y = rect.getY(); y < rect.getBottom(); y += 6.0f)
        g.fillRect(x - 0.5f, y, 1.0f, std::min(3.0f, rect.getBottom() - y));
}

auto Arrangement::Timeline::slipBodyAt(juce::Point<float> position) const -> std::optional<PartInfo>
{
    if (position.y < bodyTop() || position.x < owner.viewport.getViewPositionX() + labelWidth || inlineAreaAt(position) || fadeHandleAt(position)) return {};
    const auto parts = owner.session.parts();
    for (auto it = parts.rbegin(); it != parts.rend(); ++it)
    {
        const auto rect = bounds(*it);
        if (!rect.expanded(3.0f, 0.0f).contains(position)) continue;
        if (position.x <= rect.getX() + 6.0f || position.x >= rect.getRight() - 6.0f) return {};
        return *it;
    }
    return {};
}

void Arrangement::Timeline::armSlip(const PartInfo& part, const juce::MouseEvent& e)
{
    partKeyboardTarget = true;
    SlipDrag s;
    s.grabbed = part.identity;
    s.audio = part.audio;
    // A selected part slips the whole selection; an unselected one slips alone and leaves the selection.
    s.parts = owner.session.isPartSelected(part.identity) ? owner.session.selectedArrangementParts() : std::vector<juce::ValueTree>();
    if (!contains(s.parts, part.identity)) s.parts = { part.identity };
    s.limits = owner.session.slipLimits(s.parts);
    s.grabBeat = beatAt(e.position.x);
    s.downX = s.lastX = e.position.x;
    slipDrag = s;
    slipHover = false;
    setMouseCursor(juce::MouseCursor::DraggingHandCursor);
}

void Arrangement::Timeline::dragSlip(const juce::MouseEvent& e)
{
    auto& s = *slipDrag;
    if (!s.started)
    {
        if (std::abs(e.position.x - s.downX) < stretchThreshold) return;
        s.started = true;
        if (s.limits.refusal.isNotEmpty() && owner.onError) owner.onError(s.limits.refusal);
    }
    s.lastX = e.position.x;
    s.shift = e.mods.isShiftDown();
    updateSlip();
}

void Arrangement::Timeline::updateSlip()
{
    auto& s = *slipDrag;
    if (!s.started || s.limits.refusal.isNotEmpty()) return;
    auto raw = (s.lastX - s.downX) / scale;
    s.snapped = false;
    if (s.shift)
    {
        const auto target = owner.session.snapToGrid(s.grabBeat + raw, scale);
        if (owner.session.gridStep(target, scale) > 0) { raw = target - s.grabBeat; s.snapped = true; s.snapBeat = target; }
    }
    else if (s.audio && atSampleDepth(s.grabBeat + raw)) raw = wholeSampleDelta(s.grabBeat, raw); // D105: whole samples
    s.beats = std::clamp(raw, s.limits.low, s.limits.high);
    s.limited = raw < s.limits.low - 1.0e-9 || raw > s.limits.high + 1.0e-9;
    if (s.limited) s.snapped = false;
    repaint();
}

void Arrangement::Timeline::finishSlip()
{
    const auto s = *slipDrag;
    slipDrag.reset();
    repaint();
    if (!s.started)
    {
        togglePart(s.grabbed);
        if (owner.onChanged) owner.onChanged();
        return;
    }
    if (s.limits.refusal.isNotEmpty() || std::abs(s.beats) < 1.0e-9) return;
    const auto result = owner.session.slipParts(s.parts, s.beats);
    owner.apply(result);
    if (result.failed()) owner.refresh();
}

juce::String Arrangement::Timeline::slipReadout() const
{
    if (!slipDrag || !slipping(slipDrag->grabbed)) return {};
    const auto& s = *slipDrag;
    const auto info = findPartInfo(s.grabbed);
    if (!info) return {};
    const auto sign = s.beats > 1.0e-9 ? juce::String("+") : s.beats < -1.0e-9 ? juce::String::fromUTF8("−") : juce::String();
    auto text = "Slip " + sign;
    if (s.audio)
    {
        const auto seconds = std::abs(s.beats) * owner.session.secondsPerBeatAt(owner.session.secondsAtBeat(info->start));
        text << juce::String(seconds, 3) << " s" << juce::String::fromUTF8(" · ") << sign;
    }
    text << barsLength(info->start, std::abs(s.beats));
    if (s.limited) text << juce::String::fromUTF8(" · limit");
    if (s.snapped) text << juce::String::fromUTF8(" · grid");
    return text;
}

void Arrangement::Timeline::paintSlipOverlay(juce::Graphics& g)
{
    if (!slipDrag || !slipping(slipDrag->grabbed)) return;
    const auto info = findPartInfo(slipDrag->grabbed);
    if (!info) return;
    const auto rect = bounds(*info);
    if (slipDrag->snapped)
    {
        g.setColour(palette::accent);
        g.fillRect(xOfBeat(slipDrag->snapBeat) - 0.5f, rect.getY() - 3.0f, 1.0f, rect.getHeight() + 6.0f);
    }
    g.setFont(style::font(style::metrics::small));
    paintFadeChip(g, rect.getX(), chipTop(rect, 21.0f), slipReadout());
}

bool Arrangement::Timeline::captionCoveredByRecording(int track, juce::Rectangle<float> caption) const
{
    if (const auto rec = owner.session.recordingPreview(); rec && rec->part.track == track && bounds(rec->part).intersects(caption))
        return true;
    for (const auto& rec : owner.session.audioRecordingPreviews())
        if (rec.part.track == track && bounds(rec.part).intersects(caption))
            return true;
    return false;
}

void Arrangement::Timeline::paintAudioRecording(juce::Graphics& g, const ProjectSession::AudioRecordingPreview& recording)
{
    const auto rect = bounds(recording.part);
    if (rect.isEmpty() || recording.thumbnail == nullptr) return;
    const juce::Graphics::ScopedSaveState saved(g);
    g.reduceClipRegion(rect.toNearestInt());
    g.setColour(palette::selection.withAlpha(0.35f));
    g.fillRoundedRectangle(rect, style::metrics::controlRadius);
    g.setColour(palette::danger);
    g.drawRoundedRectangle(rect.reduced(0.5f), style::metrics::controlRadius, 1);
    g.setFont(11.0f);
    g.drawText(juce::String::fromUTF8("Recording · ") + recording.part.name + ".wav", rect.reduced(5, 0).removeFromTop(16).toNearestInt(),
               juce::Justification::centredLeft);
    auto& thumb = *recording.thumbnail->thumb;
    const auto seconds = owner.session.secondsAtBeat(recording.part.start + recording.part.length) - owner.session.secondsAtBeat(recording.part.start);
    const auto area = previewBounds(rect);
    if (seconds <= 0 || area.getWidth() <= 0) return;
    // Each column reads a fixed stretch of the file from the part's start (through the tempo map), so the waveform
    // never shifts as the file grows; columns past what has been written stay empty until their audio arrives.
    const auto origin = owner.session.secondsAtBeat(recording.part.start);
    const auto beatsPerPixel = recording.part.length / area.getWidth();
    std::vector<double> edges { recording.fileStart };
    for (int x = 1; x <= static_cast<int>(area.getWidth()); ++x)
    {
        const auto edge = recording.fileStart + owner.session.secondsAtBeat(recording.part.start + beatsPerPixel * x) - origin;
        if (edge > thumb.getTotalLength()) break;
        edges.push_back(edge);
    }
    const int row = rowOfTrack(recording.part.track);
    const bool split = recording.channels > 1 && row >= 0 && height(row) >= trackHeight::presets[3];
    const auto lanes = split ? recording.channels : 1;
    const auto columns = static_cast<int>(edges.size()) - 1;
    if (columns <= 0) return;
    for (int lane = 0; lane < lanes; ++lane)
    {
        const auto band = area.withHeight(area.getHeight() / static_cast<float>(lanes)).withY(area.getY() + area.getHeight() * static_cast<float>(lane) / static_cast<float>(lanes));
        const auto mid = band.getCentreY(), half = band.getHeight() * 0.5f - 1.0f;
        juce::Path shape;
        std::vector<float> lows(static_cast<size_t>(columns));
        for (int x = 0; x < columns; ++x)
        {
            const auto t0 = edges[static_cast<size_t>(x)], t1 = edges[static_cast<size_t>(x) + 1];
            float lo = 0, hi = 0;
            for (int channel = split ? lane : 0; channel < (split ? lane + 1 : recording.channels); ++channel)
            {
                float clo = 0, chi = 0;
                thumb.getApproximateMinMax(t0, t1, channel, clo, chi);
                lo = std::min(lo, clo); hi = std::max(hi, chi);
            }
            const auto px = area.getX() + static_cast<float>(x) + 0.5f;
            const auto top = mid - std::max(0.25f, std::min(1.0f, hi) * half);
            if (x == 0) shape.startNewSubPath(px, top); else shape.lineTo(px, top);
            lows[static_cast<size_t>(x)] = mid + std::max(0.25f, std::min(1.0f, -lo) * half);
        }
        for (int x = columns - 1; x >= 0; --x) shape.lineTo(area.getX() + static_cast<float>(x) + 0.5f, lows[static_cast<size_t>(x)]);
        shape.closeSubPath();
        g.setColour(palette::danger.withAlpha(0.75f));
        g.fillPath(shape);
        if (split && lane > 0)
        {
            g.setColour(palette::danger.withAlpha(0.25f));
            g.fillRect(band.getX(), band.getY(), band.getWidth(), 1.0f);
        }
    }
}

float Arrangement::Timeline::stickyLead(juce::Rectangle<float> part, float rest, const juce::String& name) const
{
    const float hidden = static_cast<float>(owner.viewport.getViewPositionX() + labelWidth) + 7.0f - part.getX();
    const float last = part.getWidth() - 7.0f - textWidth(style::font(11.0f).boldened(), name) - 2.0f; // bold while selected
    return std::max(rest, std::min(hidden, last));
}

void Arrangement::Timeline::paintMutedCaption(juce::Graphics& g, const juce::String& name, juce::Rectangle<float> caption)
{
    const auto text = name + juce::String::fromUTF8(" · Muted");
    const auto width = std::min(std::max(0.0f, caption.getWidth() - 14.0f), textWidth(g.getCurrentFont(), text) + 2.0f);
    g.setColour(palette::text);
    drawCaption(g, text, caption.withWidth(width).toNearestInt());
    if (caption.getWidth() >= width + 14.0f)
        style::drawIcon(g, style::Icon::muted, { caption.getX() + width + 2.0f, caption.getCentreY() - 5.5f, 11.0f, 11.0f }, palette::text);
}

void Arrangement::Timeline::paintMutedBelow(juce::Graphics& g, juce::Rectangle<float> rect, int count, juce::Colour ink)
{
    const auto text = juce::String(count) + " muted below";
    const auto font = style::font(style::metrics::small);
    const auto box = juce::Rectangle<float>(rect.getX() + 4.0f, rect.getBottom() - 19.0f,
                                            textWidth(font, text) + 26.0f, 15.0f);
    if (rect.getHeight() < 34.0f || box.getRight() > rect.getRight() - 4.0f) return;
    g.setColour(palette::background.withAlpha(0.55f));
    g.fillRoundedRectangle(box, 2.0f);
    style::drawIcon(g, style::Icon::layers, box.withWidth(12.0f).withX(box.getX() + 4.0f).withSizeKeepingCentre(11.0f, 11.0f), ink.withAlpha(0.75f));
    g.setColour(ink.withAlpha(0.75f));
    g.setFont(font);
    drawCaption(g, text, box.withTrimmedLeft(19.0f).toNearestInt(), false);
}

void Arrangement::Timeline::paintAudioCaption(juce::Graphics& g, const juce::String& name, juce::Rectangle<float> caption, juce::Colour ink, juce::Colour barInk,
                       const std::optional<ProjectSession::AudioPartView>& view, float barY)
{
    g.setColour(ink);
    // After the name, in this order: D72's reversed glyph, D71's stretch ratio, D72's gain. Badges drop from the
    // right once fewer than 24 px of row would remain for the name, which ellipsises first.
    struct Badge { juce::String text; float width; bool problem = false; float alpha = 0.75f; };
    std::vector<Badge> badges;
    const auto font = g.getCurrentFont();
    // D87: an ARA part whose plugin is unavailable leads with it (dropped last): a `field` pill with the
    // D88 danger outline, the warning glyph and the plugin's name.
    const auto smallFont = style::font(style::metrics::small);
    if (view && view->araProblem.isNotEmpty())
        badges.push_back({ view->araPlugin, textWidth(smallFont, view->araPlugin) + 10.0f + 4.0f + 12.0f, true });
    if (view && view->reversed) badges.push_back({ {}, 11.0f });
    if (view && std::abs(view->stretch - 1.0) > 1.0e-6)
    {
        auto text = juce::String::fromUTF8("↔ ") + juce::String(juce::roundToInt(view->stretch * 100.0)) + " %";
        if (view->stretchMode == stretch::Mode::tape) text << juce::String::fromUTF8(" · ") << semitonesText(view->stretch); // D75
        badges.push_back({ text, textWidth(font, text) + 2.0f });
    }
    if (view && std::abs(view->gainDb) >= 0.05)
    {
        const auto text = gainText(view->gainDb);
        badges.push_back({ text, textWidth(font, text) + 2.0f });
    }
    // D87: the ARA plugin's name closes the row, as plain as the other badges; D123: a part that follows its
    // track's ARA slot has none (the track header names the plugin).
    if (view && view->araPlugin.isNotEmpty() && view->araProblem.isEmpty() && !view->araFollowsTrack)
        badges.push_back({ view->araPlugin, textWidth(font, view->araPlugin) + 2.0f });
    // A rendered part that can still return to the plugin's edits keeps the name, fainter.
    if (view && view->araRenderedFrom.isNotEmpty())
        badges.push_back({ view->araRenderedFrom, textWidth(font, view->araRenderedFrom) + 2.0f, false, 0.45f });
    const auto badgesWidth = [&badges] { float w = 0; for (const auto& b : badges) w += b.width + 6.0f; return w; };
    while (!badges.empty() && caption.getWidth() < badgesWidth() + 24.0f) badges.pop_back();
    if (badges.empty())
        drawCaption(g, name, caption.toNearestInt());
    else
    {
        const auto nameWidth = std::min(caption.getWidth() - badgesWidth(), textWidth(font, name) + 2.0f);
        drawCaption(g, name, caption.withWidth(nameWidth).toNearestInt());
        auto x = caption.getX() + nameWidth + 6.0f;
        for (const auto& b : badges)
        {
            const auto box = juce::Rectangle<float>(x, caption.getY(), b.width, caption.getHeight());
            if (b.problem)
            {
                auto pill = box.withSizeKeepingCentre(b.width, 14.0f);
                g.setColour(palette::field);
                g.fillRoundedRectangle(pill, 2.0f);
                g.setColour(palette::danger);
                g.drawRoundedRectangle(pill.reduced(0.75f), 2.0f, 1.5f);
                pill = pill.reduced(6.0f, 0.0f);
                style::drawIcon(g, style::Icon::warning, pill.removeFromLeft(10.0f).withSizeKeepingCentre(10, 10), palette::danger);
                pill.removeFromLeft(4.0f);
                g.setFont(smallFont);
                g.drawText(b.text, pill.toNearestInt(), juce::Justification::centredLeft, false);
                g.setFont(font);
                g.setColour(ink);
            }
            else if (b.text.isEmpty()) style::drawIcon(g, style::Icon::reverse, box.withSizeKeepingCentre(11, 11), ink.withAlpha(0.75f));
            else
            {
                g.setColour(ink.withAlpha(b.alpha));
                drawCaption(g, b.text, box.toNearestInt(), false);
            }
            x += b.width + 6.0f;
        }
    }
    if (view && (view->preparing || view->warpPending))
    {
        // The stretched (or warped) copy is being prepared: the previous copy plays meanwhile (D75), or the part
        // is silent when there is none.
        audioPreparing = true;
        const auto bar = juce::Rectangle<float>(caption.getX(), barY, std::max(0.0f, caption.getWidth() - 5.0f), 2.0f);
        g.setColour(barInk.withAlpha(0.22f));
        g.fillRoundedRectangle(bar, 1.0f);
        g.setColour(barInk);
        g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * view->prepared), 1.0f);
    }
}

juce::String Arrangement::Timeline::stretchReadout() const
{
    if (!stretchDrag || !stretching(stretchDrag->grabbed)) return {};
    const auto& s = *stretchDrag;
    const auto info = findPartInfo(s.grabbed);
    if (!info) return {};
    const auto part = stretchedPart(*info);
    const auto view = part.audio ? stretchedView(s.grabbed, audioView(s.grabbed)) : std::nullopt;
    auto text = "Stretch " + juce::String(juce::roundToInt((view ? view->stretch : s.ratio) * 100.0)) + " %";
    if (s.limited) text << juce::String::fromUTF8(" · limit");
    text << juce::String::fromUTF8(" · ") << (view ? juce::String(view->lengthSeconds, 3) + " s" : barsLength(part.start, part.length));
    if (s.snapped) text << juce::String::fromUTF8(" · grid");
    return text;
}

void Arrangement::Timeline::paintStretchOverlay(juce::Graphics& g)
{
    if (!stretchDrag || !stretching(stretchDrag->grabbed)) return;
    const auto& s = *stretchDrag;
    const auto info = findPartInfo(s.grabbed);
    if (!info) return;
    const auto part = stretchedPart(*info);
    const auto rect = bounds(part);
    if (s.snapped)
    {
        g.setColour(palette::accent);
        g.fillRect(xOfBeat(s.snapBeat) - 0.5f, rect.getY() - 3.0f, 1.0f, rect.getHeight() + 6.0f);
    }
    const auto text = stretchReadout();
    g.setFont(style::font(style::metrics::small));
    const auto width = juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), text) + 12.0f;
    paintFadeChip(g, s.fromLeft ? rect.getX() : rect.getRight() - width, chipTop(rect, 21.0f), text);
}

auto Arrangement::Timeline::fadeView(const juce::ValueTree& identity) const -> std::optional<FadeTimes>
{
    const auto read = [this, &identity]() -> std::optional<FadeTimes>
    {
        const auto view = readFadeView(identity);
        if (!view) return std::nullopt;
        return FadeTimes { view->startSeconds, view->lengthSeconds, view->fadeInSeconds, view->fadeOutSeconds,
                           view->overlapInSeconds, view->overlapOutSeconds, view->fadeInShape, view->fadeOutShape };
    };
    if (!paintModel) return read();
    const auto id = identity[tracktion::IDs::id].toString();
    if (id.isEmpty()) return read();
    if (const auto found = paintModel->fades.find(id); found != paintModel->fades.end()) return found->second;
    return paintModel->fades.emplace(id, read()).first->second;
}

auto Arrangement::Timeline::fadeLayout(const PartInfo& part, juce::Rectangle<float> rect) const -> std::optional<FadeLayout>
{
    const auto view = fadeView(part.identity);
    if (!view) return {};
    FadeLayout l;
    l.rect = rect;
    l.fadeIn = view->fadeInSeconds; l.fadeOut = view->fadeOutSeconds;
    l.overlapIn = view->overlapInSeconds; l.overlapOut = view->overlapOutSeconds;
    l.inShape = view->fadeInShape; l.outShape = view->fadeOutShape;
    if (fadeDrag && contains(fadeDrag->parts, part.identity) && (fadeDrag->fadeIn ? l.overlapIn : l.overlapOut) <= 0)
        (fadeDrag->fadeIn ? l.fadeIn : l.fadeOut) = std::min(fadeDrag->preview, std::max(0.0, view->lengthSeconds - (fadeDrag->fadeIn ? l.fadeOut : l.fadeIn)));
    if (shapeDrag && contains(shapeDrag->parts, part.identity))
        (shapeDrag->edge == ProjectSession::FadeEdge::out ? l.outShape : l.inShape) = shapeDrag->choices[(size_t) shapeDrag->preview];
    // Seconds to pixels from the part's own start (its fade in) and end (its fade out), so a trim or resize
    // preview keeps each fade on its edge.
    const auto width = [&](double from, double seconds)
    {
        return (owner.session.beatAtSeconds(from + seconds) - owner.session.beatAtSeconds(from)) * scale;
    };
    const auto end = view->startSeconds + view->lengthSeconds;
    // D105: a clipped edge (far outside the window) is measured from the part's real start or end.
    const auto left = rect.getX() <= -farEdge + 0.5 ? xOfBeatExact(owner.session.beatAtSeconds(view->startSeconds)) : static_cast<double>(rect.getX());
    const auto right = rect.getRight() >= getWidth() + farEdge - 0.5 ? xOfBeatExact(owner.session.beatAtSeconds(end)) : static_cast<double>(rect.getRight());
    const auto safe = [this](double x) { return static_cast<float>(std::clamp(x, -farEdge, getWidth() + farEdge)); };
    l.inEnd = safe(left + width(view->startSeconds, l.fadeIn));
    l.overlapEnd = safe(left + width(view->startSeconds, l.overlapIn));
    l.outStart = safe(right - width(end - l.fadeOut, l.fadeOut));
    return l;
}

juce::Path Arrangement::Timeline::fadePath(juce::Rectangle<float> rect, float x0, float x1, FadeShape shape, bool rising, bool area)
{
    juce::Path path;
    // About one point every 2 px, at most 32: a slice's crossfade a few pixels wide needs no 33-point curve.
    const int steps = std::clamp(static_cast<int>(std::ceil(std::abs(x1 - x0) / 2.0f)), 2, 32);
    if (area) path.startNewSubPath(x0, rect.getY());
    for (int i = 0; i <= steps; ++i)
    {
        const auto a = static_cast<float>(i) / steps;
        const auto gain = tracktion::AudioFadeCurve::alphaToGainForType(shape, rising ? a : 1.0f - a);
        const juce::Point<float> point { x0 + a * (x1 - x0), rect.getBottom() - gain * rect.getHeight() };
        if (i == 0 && !area) path.startNewSubPath(point); else path.lineTo(point);
    }
    if (area) { path.lineTo(x1, rect.getY()); path.closeSubPath(); }
    return path;
}

void Arrangement::Timeline::paintFades(juce::Graphics& g, const PartInfo& part, juce::Rectangle<float> rect, juce::Colour colour)
{
    const auto layout = fadeLayout(part, rect);
    if (!layout) return;
    const auto& l = *layout;
    // A missing part keeps its fades, drawn in the track colour on its outline look.
    const auto ink = part.missing ? colour : foregroundOn(colour);
    const auto curve = [&](float x0, float x1, FadeShape shape, bool rising)
    {
        if (!part.missing)
        {
            g.setColour(palette::canvas.withAlpha(0.45f));
            g.fillPath(fadePath(rect, x0, x1, shape, rising, true));
        }
        g.setColour(ink);
        g.strokePath(fadePath(rect, x0, x1, shape, rising, false), juce::PathStrokeType(1.5f));
    };
    // An overlap at the start (a crossfade or a summed overlap) is drawn by paintOverlap, over both parts.
    if (l.overlapIn <= 0 && l.fadeIn > 0) curve(rect.getX(), l.inEnd, l.inShape, true);
    if (l.overlapOut <= 0 && l.fadeOut > 0) curve(l.outStart, rect.getRight(), l.outShape, false);
    const bool dragging = fadeDrag && contains(fadeDrag->parts, part.identity);
    if (rect.getWidth() < fadeMinimumWidth || !(dragging || hoverAudio == part.identity || owner.session.isPartSelected(part.identity))) return;
    const auto handle = [&](float centre, bool active)
    {
        auto box = juce::Rectangle<float>(fadeHandleSize, fadeHandleSize).withCentre({ centre, rect.getY() + 0.5f + fadeHandleSize / 2 });
        box.setX(std::clamp(box.getX(), rect.getX() + 0.5f, rect.getRight() - 0.5f - fadeHandleSize));
        g.setColour(active ? style::colours::capLight : ink);
        g.fillRect(box);
        g.setColour(active ? ink : style::colours::capLight);
        g.drawRect(box, 1.0f);
    };
    if (l.overlapIn <= 0) handle(l.handleInX(), dragging && fadeDrag->fadeIn);
    if (l.overlapOut <= 0) handle(l.handleOutX(), dragging && !fadeDrag->fadeIn);
}

void Arrangement::Timeline::paintOverlap(juce::Graphics& g, const PartInfo& part, juce::Rectangle<float> rect, juce::Colour colour)
{
    const auto layout = fadeLayout(part, rect);
    if (!layout || layout->overlapIn <= 0) return;
    const auto& l = *layout;
    const juce::Graphics::ScopedSaveState saved(g);
    g.reduceClipRegion(rect.toNearestInt());
    const auto ink = part.missing ? colour : foregroundOn(colour);
    if (l.crossfadeOn())
    {
        g.setColour(palette::canvas.withAlpha(0.18f));
        g.fillRect(rect.withRight(l.overlapEnd));
        // Both curves in one stroke; an X narrower than 2 px would only blur into the line that ends it.
        if (l.overlapEnd - rect.getX() >= 2.0f)
        {
            auto cross = fadePath(rect, rect.getX(), l.overlapEnd, l.inShape, false, false);
            cross.addPath(fadePath(rect, rect.getX(), l.overlapEnd, l.inShape, true, false));
            g.setColour(ink);
            g.strokePath(cross, juce::PathStrokeType(1.5f));
        }
        g.setColour(ink.withAlpha(0.5f));
        g.fillRect(l.overlapEnd - 0.5f, rect.getY(), 1.0f, rect.getHeight());
        return;
    }
    g.setColour(ink.withAlpha(0.5f));
    for (float y = rect.getY(); y < rect.getBottom(); y += 6.0f)
        g.fillRect(l.overlapEnd - 0.5f, y, 1.0f, std::min(3.0f, rect.getBottom() - y));
}

auto Arrangement::Timeline::fadeHandleAt(juce::Point<float> position) const -> std::optional<FadeHit>
{
    if (position.y < bodyTop()) return {};
    const auto parts = owner.session.parts();
    for (auto it = parts.rbegin(); it != parts.rend(); ++it)
    {
        if (!it->audio) continue;
        const auto rect = bounds(*it);
        if (rect.getWidth() < fadeMinimumWidth || position.y < rect.getY() - 2.0f || position.y > rect.getY() + fadeHandleZone
            || position.x < rect.getX() - 3.0f || position.x > rect.getRight() + 3.0f) continue;
        const auto l = fadeLayout(*it, rect);
        if (!l) continue;
        const auto in = l->overlapIn <= 0 ? std::abs(position.x - l->handleInX()) : 1.0e9f;
        const auto out = l->overlapOut <= 0 ? std::abs(position.x - l->handleOutX()) : 1.0e9f;
        if (std::min(in, out) <= 5.0f) return FadeHit { *it, in <= out };
    }
    return {};
}

auto Arrangement::Timeline::fadeShapeAt(juce::Point<float> position) const -> std::optional<ShapeHit>
{
    // In an overlap both parts are under the pointer, in either order: the crossfade (on the later part) wins.
    std::optional<ShapeHit> fade;
    for (const auto& part : owner.session.parts())
    {
        if (!part.audio || !bounds(part).expanded(0, 2).contains(position)) continue;
        if (auto hit = fadeShapeOn(part, position))
        {
            if (hit->edge == ProjectSession::FadeEdge::crossfade) return hit;
            fade = hit;
        }
    }
    return fade;
}

auto Arrangement::Timeline::fadeShapeOn(const PartInfo& part, juce::Point<float> position) const -> std::optional<ShapeHit>
{
    if (position.y < bodyTop()) return {};
    const auto rect = bounds(part);
    const auto l = fadeLayout(part, rect);
    if (!l) return {};
    const auto near = [&](float x0, float x1, FadeShape shape, bool rising)
    {
        if (x1 - x0 < 1.0f || position.x < x0 || position.x > x1) return false;
        const auto a = juce::jlimit(0.0f, 1.0f, (position.x - x0) / (x1 - x0));
        const auto gain = tracktion::AudioFadeCurve::alphaToGainForType(shape, rising ? a : 1.0f - a);
        return std::abs(position.y - (rect.getBottom() - gain * rect.getHeight())) <= 8.0f || position.y <= rect.getY() + fadeHandleZone;
    };
    using Edge = ProjectSession::FadeEdge;
    if (l->crossfadeOn() && (near(rect.getX(), l->overlapEnd, l->inShape, true) || near(rect.getX(), l->overlapEnd, l->inShape, false)))
        return ShapeHit { part, Edge::crossfade };
    if (l->overlapIn <= 0 && l->fadeIn > 0 && near(rect.getX(), l->inEnd, l->inShape, true)) return ShapeHit { part, Edge::in };
    if (l->overlapOut <= 0 && l->fadeOut > 0 && near(l->outStart, rect.getRight(), l->outShape, false)) return ShapeHit { part, Edge::out };
    return {};
}

void Arrangement::Timeline::beginFadeDrag(const FadeHit& hit, float x)
{
    partKeyboardTarget = true;
    const auto parts = gestureParts(hit.part, hit.fadeIn ? Align::start : Align::end);
    selectGestureParts(hit.part, parts);
    if (owner.onChanged) owner.onChanged();
    const auto view = audioView(hit.part.identity);
    if (!view) return;
    // Armed after the selection's refresh, which cancels gestures.
    FadeDrag drag;
    drag.part = hit.part.identity;
    drag.parts = parts;
    drag.fadeIn = hit.fadeIn;
    drag.original = drag.preview = hit.fadeIn ? view->fadeInSeconds : view->fadeOutSeconds;
    drag.limit = std::max(0.0, view->lengthSeconds - (hit.fadeIn ? view->fadeOutSeconds : view->fadeInSeconds));
    drag.start = view->startSeconds;
    drag.end = view->startSeconds + view->lengthSeconds;
    drag.downX = x;
    if (const auto layout = fadeLayout(hit.part, bounds(hit.part))) drag.originX = hit.fadeIn ? layout->inEnd : layout->outStart;
    fadeDrag = drag;
    setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
    repaint();
}

void Arrangement::Timeline::beginShapeDrag(const ShapeHit& hit, float y)
{
    using Edge = ProjectSession::FadeEdge;
    partKeyboardTarget = true;
    // A crossfade belongs to its own pair of parts.
    const auto parts = hit.edge == Edge::crossfade ? std::vector<juce::ValueTree> { hit.part.identity }
                                                   : gestureParts(hit.part, hit.edge == Edge::in ? Align::start : Align::end);
    selectGestureParts(hit.part, parts);
    if (owner.onChanged) owner.onChanged();
    const auto view = audioView(hit.part.identity);
    if (!view) return;
    ShapeDrag drag;
    drag.part = hit.part.identity;
    drag.parts = parts;
    drag.edge = hit.edge;
    drag.choices = hit.edge == Edge::crossfade ? std::vector<FadeShape> { FadeShape::convex, FadeShape::linear }
                                               : std::vector<FadeShape> { FadeShape::linear, FadeShape::convex, FadeShape::concave, FadeShape::sCurve };
    auto current = hit.edge == Edge::out ? view->fadeOutShape : view->fadeInShape;
    if (hit.edge == Edge::crossfade && current != FadeShape::linear) current = FadeShape::convex;
    const auto found = std::find(drag.choices.begin(), drag.choices.end(), current);
    drag.original = drag.preview = found == drag.choices.end() ? 0 : static_cast<int>(found - drag.choices.begin());
    drag.downY = y;
    shapeDrag = drag;
    setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
    repaint();
}

void Arrangement::Timeline::dragFade(const juce::MouseEvent& e)
{
    if (fadeDrag)
    {
        // Free by default (audio parts are in real time); Cmd snaps the fade's end to the grid.
        auto beat = beatAt(fadeDrag->originX + e.position.x - fadeDrag->downX);
        fadeDrag->snapBeat.reset();
        if (e.mods.isCommandDown()) fadeDrag->snapBeat = beat = owner.session.snapToGrid(beat, scale);
        else if (atSampleDepth(beat)) beat = toWholeSample(beat); // D105
        const auto at = owner.session.secondsAtBeat(beat);
        fadeDrag->preview = std::clamp(fadeDrag->fadeIn ? at - fadeDrag->start : fadeDrag->end - at, 0.0, fadeDrag->limit);
    }
    if (shapeDrag)
    {
        // Each 12 px up is the next shape, down the previous, around the list.
        const int count = static_cast<int>(shapeDrag->choices.size());
        const int steps = juce::roundToInt((shapeDrag->downY - e.position.y) / 12.0f);
        shapeDrag->preview = ((shapeDrag->original + steps) % count + count) % count;
    }
    repaint();
}

void Arrangement::Timeline::endFadeGesture()
{
    using Edge = ProjectSession::FadeEdge;
    if (fadeDrag)
    {
        const auto drag = *std::exchange(fadeDrag, std::nullopt);
        repaint();
        if (std::abs(drag.preview - drag.original) > 1.0e-9) owner.apply(owner.session.setAudioFades(drag.parts, drag.fadeIn, drag.preview));
    }
    if (shapeDrag)
    {
        const auto drag = *std::exchange(shapeDrag, std::nullopt);
        repaint();
        if (drag.preview == drag.original) return;
        const auto shape = drag.choices[(size_t) drag.preview];
        owner.apply(drag.edge == Edge::crossfade ? owner.session.setCrossfadeShape(drag.part, shape)
                                                 : owner.session.setAudioFadeShape(drag.parts, drag.edge, shape));
    }
}

void Arrangement::Timeline::updateFadeHover(juce::Point<float> position)
{
    juce::ValueTree audio, crossfade;
    if (position.y >= bodyTop())
    {
        if (const auto part = partAt(position); part && part->audio) audio = part->identity;
        for (const auto& part : owner.session.parts())
            if (part.audio && bounds(part).contains(position))
                if (const auto l = fadeLayout(part, bounds(part)); l && l->crossfadeOn() && position.x <= l->overlapEnd) crossfade = part.identity;
    }
    if (audio != hoverAudio || crossfade != hoverCrossfade)
    {
        hoverAudio = audio;
        hoverCrossfade = crossfade;
        repaint();
    }
}

void Arrangement::Timeline::paintFadeChip(juce::Graphics& g, float x, float y, const juce::String& text)
{
    g.setFont(style::font(style::metrics::small));
    const int w = juce::roundToInt(juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), text)) + 12;
    const auto chip = juce::Rectangle<float>(std::max(x, static_cast<float>(owner.viewport.getViewPositionX() + labelWidth)), y, static_cast<float>(w), 18.0f);
    g.setColour(palette::content);
    g.fillRoundedRectangle(chip, 2.0f);
    g.setColour(foregroundOn(palette::content));
    g.drawText(text, chip.toNearestInt(), juce::Justification::centred, false);
}

auto Arrangement::Timeline::shapeChip() const -> std::optional<ShapeChip>
{
    if (!shapeDrag) return {};
    const auto part = findPartInfo(shapeDrag->part);
    const auto layout = part ? fadeLayout(*part, bounds(*part)) : std::nullopt;
    if (!layout) return {};
    using Edge = ProjectSession::FadeEdge;
    const auto shape = shapeDrag->choices[(size_t) shapeDrag->preview];
    const auto label = (shapeDrag->edge == Edge::crossfade ? juce::String("Crossfade") : shapeDrag->edge == Edge::in ? juce::String("Fade in") : juce::String("Fade out"))
                     + juce::String::fromUTF8(" · ") + shapeName(shapeDrag->edge, shape);
    const auto slots = static_cast<float>(shapeDrag->choices.size()) * 18.0f;
    const auto width = 3.0f + slots + 4.0f + juce::GlyphArrangement::getStringWidth(style::font(style::metrics::small), label) + 6.0f;
    const auto x = shapeDrag->edge == Edge::out ? layout->outStart : layout->rect.getX() + 6.0f;
    return ShapeChip { { std::max(x, static_cast<float>(owner.viewport.getViewPositionX() + labelWidth)), chipTop(layout->rect, 24.0f), width, 22.0f },
                       shape, label };
}

void Arrangement::Timeline::paintFadeOverlay(juce::Graphics& g)
{
    const auto find = [&](const juce::ValueTree& identity) { return findPartInfo(identity); };
    if (fadeDrag)
    {
        const auto part = find(fadeDrag->part);
        const auto layout = part ? fadeLayout(*part, bounds(*part)) : std::nullopt;
        if (!layout) return;
        if (fadeDrag->snapBeat)
        {
            g.setColour(palette::accent);
            g.fillRect(xOfBeat(*fadeDrag->snapBeat) - 0.5f, layout->rect.getY() - 3.0f, 1.0f, layout->rect.getHeight() + 6.0f);
        }
        const auto text = juce::String(fadeDrag->fadeIn ? "Fade in " : "Fade out ") + juce::String(fadeDrag->preview, 3) + " s"
                        + (fadeDrag->snapBeat ? juce::String::fromUTF8(" · grid") : juce::String());
        paintFadeChip(g, (fadeDrag->fadeIn ? layout->inEnd : layout->outStart) - 22.0f, chipTop(layout->rect, 21.0f), text);
        return;
    }
    if (const auto chip = shapeChip())
    {
        const auto box = chip->box;
        style::paintLiftShadow(g, [&] { juce::Path p; p.addRoundedRectangle(box, 2.0f); return p; }());
        g.setColour(palette::field);
        g.fillRoundedRectangle(box, 2.0f);
        g.setColour(palette::divider);
        g.drawRoundedRectangle(box.reduced(0.5f), 2.0f, 1.0f);
        auto slot = juce::Rectangle<float>(box.getX() + 3.0f, box.getY() + 3.0f, 16.0f, 16.0f);
        for (const auto choice : shapeDrag->choices)
        {
            if (choice == chip->shape) { g.setColour(palette::content); g.fillRoundedRectangle(slot, 2.0f); }
            g.setColour(palette::text);
            g.strokePath(fadePath(slot.reduced(2.0f), slot.getX() + 2.0f, slot.getRight() - 2.0f, choice, true, false), juce::PathStrokeType(1.2f));
            slot.translate(18.0f, 0.0f);
        }
        g.setFont(style::font(style::metrics::small));
        g.setColour(palette::text);
        g.drawText(chip->label, juce::Rectangle<float>(slot.getX() + 2.0f, box.getY(), box.getRight() - slot.getX() - 2.0f, box.getHeight()).toNearestInt(),
                   juce::Justification::centredLeft, false);
        return;
    }
    if (hoverCrossfade.isValid() && !trimmingPart.isValid() && !resizingPart.isValid())
        if (const auto part = find(hoverCrossfade))
            if (const auto layout = fadeLayout(*part, bounds(*part)); layout && layout->crossfadeOn())
                paintFadeChip(g, layout->rect.getX() - 24.0f, chipTop(layout->rect, 21.0f),
                              juce::String::fromUTF8("Crossfade · ") + shapeName(ProjectSession::FadeEdge::crossfade, layout->inShape)
                              + juce::String::fromUTF8(" · ") + juce::String(layout->overlapIn, 3) + " s");
}

auto Arrangement::Timeline::partStartAt(juce::Point<float> position) const -> std::optional<PartInfo>
{
    if (position.y < bodyTop()) return {};
    const auto parts = owner.session.parts();
    for (auto it = parts.rbegin(); it != parts.rend(); ++it)
    {
        const auto rect = bounds(*it);
        if (position.y < rect.getY() || position.y > rect.getBottom()) continue;
        if (position.x >= rect.getX() - 3.0f && position.x <= rect.getX() + 6.0f && rect.getWidth() > 14.0f) return *it;
    }
    return {};
}

void Arrangement::Timeline::updateAudioDrop(juce::Point<float> at, bool free)
{
    audioDrop.active = true;
    audioDrop.at = at;
    audioDrop.refusal.clear();
    audioDrop.row = -1;
    audioDrop.track = {};
    const int row = rowAt(at.y);
    const juce::String what = audioDrop.midi ? "MIDI" : "audio";
    if (audioDrop.mixed) audioDrop.refusal = "Drop MIDI and audio files separately.";
    else if (audioDrop.items.empty())
        audioDrop.refusal = audioDrop.files.size() > 1 ? juce::String("None of these files can be imported")
                          : audioDrop.midi ? audioDrop.midiError : juce::String("Not an audio file that can be imported");
    else if (row >= 0)
    {
        const auto& data = rows[static_cast<size_t>(row)];
        if (data.track < 0 || data.automationLane() || data.takeLane() || data.laneOf >= 0 || data.addLane)
            audioDrop.refusal = data.isFolder ? "Folders don't hold " + what + " parts." : "Drop " + what + " on a track.";
        else
        {
            const auto track = owner.session.trackIdentity(data.track);
            const auto role = owner.session.role(track);
            if (role == ProjectSession::TrackRole::hybrid && audioDrop.midi && trackKind::isAudio(track))
                audioDrop.refusal = trackKind::midiPartRefusal;
            else if (!audioDrop.midi && owner.session.isLinkedTrack(track)) audioDrop.refusal = ProjectSession::linkedAudioMessage; // D151
            else if (role == ProjectSession::TrackRole::hybrid) { audioDrop.row = row; audioDrop.track = track; }
            else audioDrop.refusal = role == ProjectSession::TrackRole::fx ? "FX tracks don't hold " + what + " parts."
                                   : role == ProjectSession::TrackRole::bus ? "Bus tracks don't hold " + what + " parts."
                                   : "The master doesn't hold " + what + " parts.";
        }
    }
    else if (at.y < bodyTop()) audioDrop.refusal = "Drop " + what + " on a track or below the tracks.";
    const auto beat = beatAt(at.x);
    audioDrop.beat = std::max(0.0, free ? beat : owner.session.snapToGrid(beat, scale));
    repaint();
}

void Arrangement::Timeline::paintGhostHeader(juce::Graphics& g, juce::Rectangle<float> row, bool midi)
{
    const auto header = row.withWidth(static_cast<float>(labelWidth)).reduced(12, 6);
    g.setColour(palette::background);
    g.fillRect(row);
    juce::Path outline;
    outline.addRoundedRectangle(header, 2.0f);
    juce::Path dashed;
    const float dashes[] { 4.0f, 3.0f };
    juce::PathStrokeType(1.0f).createDashedStroke(dashed, outline, dashes, 2);
    g.setColour(palette::barLine);
    g.fillPath(dashed);
    auto line = header.reduced(8, 0);
    style::drawIcon(g, midi ? style::Icon::trackMidi : style::Icon::trackAudio, line.removeFromLeft(14).withSizeKeepingCentre(14, 14), palette::secondary);
    line.removeFromLeft(6);
    g.setColour(palette::secondary);
    g.setFont(style::font(style::metrics::small));
    g.drawText(midi ? "New MIDI track" : "New audio track", line.toNearestInt(), juce::Justification::centredLeft, true);
}

void Arrangement::Timeline::paintGhostPart(juce::Graphics& g, juce::Rectangle<float> rect, const juce::String& name, const juce::String& detail,
                    juce::Colour edge, std::optional<float> progress)
{
    g.setColour(edge.withAlpha(progress ? 0.30f : 0.10f));
    g.fillRoundedRectangle(rect, style::metrics::controlRadius);
    if (progress)
    {
        g.setColour(edge.withAlpha(0.55f));
        g.fillRoundedRectangle(rect.withWidth(rect.getWidth() * juce::jlimit(0.0f, 1.0f, *progress)), style::metrics::controlRadius);
        g.setColour(edge);
        g.drawRoundedRectangle(rect.reduced(0.5f), style::metrics::controlRadius, 1.0f);
    }
    else
    {
        juce::Path outline, dashed;
        outline.addRoundedRectangle(rect.reduced(0.5f), style::metrics::controlRadius);
        const float dashes[] { 4.0f, 3.0f };
        juce::PathStrokeType(1.0f).createDashedStroke(dashed, outline, dashes, 2);
        g.setColour(edge);
        g.fillPath(dashed);
    }
    const juce::Graphics::ScopedSaveState saved(g);
    g.reduceClipRegion(rect.toNearestInt());
    g.setFont(11.0f);
    g.setColour(palette::text);
    auto caption = juce::Rectangle<float>(rect.getX() + 7, rect.getY() + 2, std::max(0.0f, rect.getWidth() - 14), 13);
    const int nameWidth = std::min(juce::roundToInt(caption.getWidth()), juce::roundToInt(juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), name)) + 2);
    g.drawText(name, caption.removeFromLeft(static_cast<float>(nameWidth)).toNearestInt(), juce::Justification::centredLeft, true);
    g.setColour(palette::secondary);
    g.drawText(juce::String::fromUTF8(" · ") + detail, caption.toNearestInt(), juce::Justification::centredLeft, true);
}

void Arrangement::Timeline::paintAudioDrop(juce::Graphics& g)
{
    if (!audioDrop.active) return;
    if (audioDrop.refusal.isNotEmpty())
    {
        // No ghost: the reason sits beside the pointer, in danger, as the status line will say it.
        g.setFont(style::font(style::metrics::small));
        const int w = juce::roundToInt(juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), audioDrop.refusal)) + 16;
        const auto chip = juce::Rectangle<float>(audioDrop.at.x + 14, audioDrop.at.y + 8, static_cast<float>(w), 20.0f);
        g.setColour(palette::field);
        g.fillRoundedRectangle(chip, 2.0f);
        g.setColour(palette::danger);
        g.drawText(audioDrop.refusal, chip.toNearestInt(), juce::Justification::centred, false);
        return;
    }
    const int count = static_cast<int>(audioDrop.items.size());
    for (int k = 0; k < count; ++k)
    {
        const auto row = ghostRow(audioDrop.row, k);
        if (audioDrop.row < 0 || k > 0) paintGhostHeader(g, row, audioDrop.midi);
        else
        {
            g.setColour(palette::accent);
            g.drawRect(row.withTrimmedLeft(static_cast<float>(labelWidth)).reduced(0.75f), 1.5f);
        }
        const auto& [name, length] = audioDrop.items[static_cast<size_t>(k)];
        if (!audioDrop.midi) { paintGhostPart(g, ghostPart(row, audioDrop.beat, length), name, lengthText(length), palette::accent); continue; }
        // D119: a MIDI part ends with the bar that holds its last event.
        const auto bars = owner.session.barsInRange(audioDrop.beat, audioDrop.beat + length + 1.0e-9);
        const auto end = bars.empty() ? audioDrop.beat + length : bars.back().start + bars.back().length;
        const auto count_ = static_cast<int>(bars.size());
        paintGhostPart(g, { xOfBeat(audioDrop.beat), row.getY() + 3, static_cast<float>(std::max(6.0, (end - audioDrop.beat) * scale)), row.getHeight() - 6 },
                       name, juce::String(count_) + (count_ == 1 ? " bar" : " bars"), palette::accent);
    }
    const auto first = ghostRow(audioDrop.row, 0), last = ghostRow(audioDrop.row, count - 1);
    g.setColour(palette::accent);
    g.fillRect(juce::Rectangle<float>(xOfBeat(audioDrop.beat) - 1, first.getY(), 2.0f, last.getBottom() - first.getY()));
    if (count > 1)
    {
        // The drag badge: how many files, where they start.
        const auto bars = owner.session.barsInRange(audioDrop.beat, audioDrop.beat + 1.0e-6);
        const auto label = juce::String(count) + juce::String::fromUTF8(audioDrop.midi ? " parts · bar " : " files · bar ") + juce::String(bars.empty() ? 1 : bars.front().number);
        g.setFont(style::font(style::metrics::small));
        const int w = juce::roundToInt(juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), label)) + 16;
        const auto chip = juce::Rectangle<float>(audioDrop.at.x + 14, audioDrop.at.y + 8, static_cast<float>(w), 20.0f);
        g.setColour(palette::field);
        g.fillRoundedRectangle(chip, 2.0f);
        g.setColour(palette::text);
        g.drawText(label, chip.toNearestInt(), juce::Justification::centred, false);
    }
}

void Arrangement::Timeline::paintPendingImport(juce::Graphics& g)
{
    const auto pending = owner.session.pendingImport();
    if (!pending || pending->relink) return;
    const int targetTrack = pending->track.isValid() ? [&] { for (int i = 0; i < owner.session.trackNames().size(); ++i)
                                                               if (owner.session.trackIdentity(i) == pending->track) return i;
                                                           return -1; }() : -1;
    const int targetRow = targetTrack >= 0 ? rowOfTrack(targetTrack) : -1;
    for (const auto& item : pending->items)
    {
        const auto row = ghostRow(targetRow, targetRow >= 0 ? item.row : item.row - 1);
        if (!(targetRow >= 0 && item.row == 0)) paintGhostHeader(g, row);
        const auto colour = targetRow >= 0 && item.row == 0 ? owner.session.trackColour(pending->track) : defaultTrackColour;
        paintGhostPart(g, ghostPart(row, pending->startBeat, item.seconds), item.name, ImportProgressView::stageText(item), colour, item.progress);
    }
}

void Arrangement::Timeline::layoutPendingImport()
{
    const auto pending = owner.session.pendingImport();
    auto& importProgress = owner.importProgress;
    const bool show = pending && juce::Time::getMillisecondCounterHiRes() - pending->startedMs >= ImportProgressView::showAfterMs;
    if (!pending) { importProgress.setVisible(false); pendingAnchor = {}; return; }
    const int targetTrack = [&] { for (int i = 0; i < owner.session.trackNames().size(); ++i)
                                      if (owner.session.trackIdentity(i) == pending->track) return i;
                                  return -1; }();
    const int targetRow = pending->track.isValid() && targetTrack >= 0 ? rowOfTrack(targetTrack) : -1;
    const auto first = pending->items.empty() ? 0.0 : pending->items.front().seconds;
    pendingAnchor = pending->relink ? juce::Rectangle<float>(static_cast<float>(owner.viewport.getViewPositionX() + labelWidth + 40),
                                                              static_cast<float>(bodyTop() + 8), 200, 1)
                                    : ghostPart(ghostRow(targetRow, 0), pending->startBeat, first);
    importProgress.show(*pending);
    // In the arrangement's coordinates, kept inside the visible timeline; the arrow follows the part.
    const auto anchor = owner.getLocalArea(this, pendingAnchor.toNearestInt());
    const auto visible = owner.getLocalArea(&owner.viewport, owner.viewport.getLocalBounds()).withTrimmedLeft(labelWidth);
    const int x = juce::jlimit(visible.getX() + 4, std::max(visible.getX() + 4, visible.getRight() - ImportProgressView::width - 8), anchor.getX() - 32);
    const int y = juce::jlimit(visible.getY(), std::max(visible.getY(), visible.getBottom() - importProgress.getHeight()), anchor.getBottom() + 2);
    importProgress.setTopLeftPosition(x, y);
    importProgress.arrowX = static_cast<float>(juce::jlimit(anchor.getX(), anchor.getRight(), anchor.getX() + 8) - x);
    if (show && !importProgress.isVisible()) { importProgress.setVisible(true); importProgress.toFront(false); }
}
}
