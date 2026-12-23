#pragma once
// E11: sample-rate conversion of audio parts and loudness/peak metering, against the limits in
// Specs/E11-Conversion-And-Metering.md. Conversion: a part whose file has another rate, rendered offline at
// 44.1, 48, 88.2 and 96 kHz in both directions as Clef creates the part; tones (least-squares
// fit: gain and everything else), stopband tones, an impulse (position, both channels) and a constant (length).
// Metering: renderExport::measure on synthesised EBU Tech 3341/3342-style signals with analytic loudness and
// peaks. Results are printed for the evidence. Included after InvalidSamplesPlaybackChecks.h and the render helpers.

namespace
{
namespace e11
{
juce::File writeWave(const juce::File& file, double rate, const std::function<float(int, int)>& sample, int frames, int channels = 2)
{
    file.deleteFile();
    juce::AudioBuffer<float> audio(channels, frames);
    for (int c = 0; c < channels; ++c)
        for (int i = 0; i < frames; ++i) audio.setSample(c, i, sample(c, i));
    juce::WavAudioFormat format;
    std::unique_ptr<juce::OutputStream> stream(file.createOutputStream().release());
    auto writer = format.createWriterFor(stream, juce::AudioFormatWriterOptions().withSampleRate(rate).withNumChannels(channels)
        .withBitsPerSample(32).withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
    check(writer != nullptr && writer->writeFromAudioSampleBuffer(audio, 0, frames), "E11 a fixture file");
    return file;
}

// Least-squares fit of a·sin + b·cos + d at `hertz` over [from, to) of channel 0: the tone's amplitude and the
// RMS of what is left, relative to the tone, in dB.
std::pair<double, double> fitTone(const juce::AudioBuffer<float>& audio, double rate, double hertz, int from, int to)
{
    double ss = 0, cc = 0, sc = 0, s1 = 0, c1 = 0, n = 0, xs = 0, xc = 0, x1 = 0;
    const auto w = juce::MathConstants<double>::twoPi * hertz / rate;
    for (int i = from; i < to; ++i)
    {
        const double s = std::sin(w * i), c = std::cos(w * i), x = audio.getSample(0, i);
        ss += s * s; cc += c * c; sc += s * c; s1 += s; c1 += c; n += 1; xs += x * s; xc += x * c; x1 += x;
    }
    // Solve the 3x3 normal equations by Cramer's rule.
    const auto det3 = [](double a, double b, double c, double d, double e, double f, double g, double h, double k)
    { return a * (e * k - f * h) - b * (d * k - f * g) + c * (d * h - e * g); };
    const double det = det3(ss, sc, s1, sc, cc, c1, s1, c1, n);
    const double a = det3(xs, sc, s1, xc, cc, c1, x1, c1, n) / det;
    const double b = det3(ss, xs, s1, sc, xc, c1, s1, x1, n) / det;
    const double d = det3(ss, sc, xs, sc, cc, xc, s1, c1, x1) / det;
    double residual = 0;
    for (int i = from; i < to; ++i)
    {
        const double e = audio.getSample(0, i) - (a * std::sin(w * i) + b * std::cos(w * i) + d);
        residual += e * e;
    }
    const double amplitude = std::hypot(a, b);
    const double rms = std::sqrt(residual / (to - from));
    return { amplitude, amplitude > 0 ? 20.0 * std::log10(rms / (amplitude / std::sqrt(2.0))) : 0.0 };
}

double rmsOf(const juce::AudioBuffer<float>& audio, int from, int to)
{
    double sum = 0;
    for (int i = from; i < to; ++i) sum += static_cast<double>(audio.getSample(0, i)) * audio.getSample(0, i);
    return std::sqrt(sum / std::max(1, to - from));
}

struct Result
{
    double worstRipple = 0, worstResidual = -300, worstStopband = -300;
    int worstImpulse = 0, worstLength = 0;
    bool coherent = true;
};

// One part of `file`, as Clef creates it (default clip settings), alone on the test's audio track at time 0,
// rendered at `rate`.
te::AudioTrack* partTrack = nullptr;

juce::AudioBuffer<float> renderPart(te::Edit& edit, const juce::File& file, double rate, double seconds, te::TimeStretcher::Mode mode = te::TimeStretcher::disabled)
{
    auto* track = partTrack;
    for (auto* clip : track->getClips()) clip->removeFromParent();
    auto clip = track->insertWaveClip("E11", file, { { te::TimePosition(), te::TimeDuration::fromSeconds(seconds) }, {} }, false);
    check(clip != nullptr, "E11 a part");
    clip->setTimeStretchMode(mode);
    return renderBuffer(edit, rate, 512, seconds + 0.1);
}

Result measureConversion(te::Edit& edit, const juce::File& folder, double from, double to)
{
    Result r;
    const double seconds = 1.0;
    const auto frames = static_cast<int>(from * seconds);
    const auto window = std::pair(static_cast<int>(to * 0.2), static_cast<int>(to * 0.8));
    // Passband and in-band residual; the gain is relative to 1 kHz (the track's pan law is a constant).
    double reference = 0;
    for (const double hertz : { 1000.0, 100.0, 10000.0, 16000.0, 20000.0 })
    {
        const auto file = writeWave(folder.getChildFile("e11-tone-" + juce::String(from) + "-" + juce::String(hertz) + ".wav"), from, [&](int, int i)
            { return 0.5f * static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * hertz * i / from)); }, frames);
        const auto out = renderPart(edit, file, to, seconds);
        const auto [amplitude, residual] = fitTone(out, to, hertz, window.first, window.second);
        if (hertz == 1000.0) reference = amplitude;
        r.worstRipple = std::max(r.worstRipple, std::abs(20.0 * std::log10(amplitude / reference)));
        r.worstResidual = std::max(r.worstResidual, residual);
        bool same = true;
        for (int i = 0; i < out.getNumSamples() && same; ++i) same = out.getSample(0, i) == out.getSample(1, i);
        r.coherent = r.coherent && same;
    }
    // Stopband: tones above the target's audio band, within the source's, must vanish when downsampling.
    if (to < from)
        for (const double hertz : { 22500.0 + std::max(0.0, to / 2 - 22050.0), from / 2 * 0.9 })
        {
            if (hertz <= to / 2) continue;
            const auto file = writeWave(folder.getChildFile("e11-stop-" + juce::String(from) + "-" + juce::String(hertz) + ".wav"), from, [&](int, int i)
                { return 0.5f * static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * hertz * i / from)); }, frames);
            const auto out = renderPart(edit, file, to, seconds);
            r.worstStopband = std::max(r.worstStopband, 20.0 * std::log10(std::max(1.0e-15, rmsOf(out, window.first, window.second)) / (0.5 * reference / 0.5 / std::sqrt(2.0))));
        }
    // Impulse at 0.25 s, both channels.
    {
        const auto at = static_cast<int>(from * 0.25);
        const auto file = writeWave(folder.getChildFile("e11-impulse-" + juce::String(from) + ".wav"), from, [&](int, int i) { return i == at ? 0.5f : 0.0f; }, frames);
        const auto out = renderPart(edit, file, to, seconds);
        for (int c = 0; c < 2; ++c)
        {
            int peak = 0;
            for (int i = 1; i < out.getNumSamples(); ++i) if (std::abs(out.getSample(c, i)) > std::abs(out.getSample(c, peak))) peak = i;
            const auto expected = static_cast<int>(std::llround(0.25 * to));
            r.worstImpulse = std::max(r.worstImpulse, std::abs(peak - expected));
        }
    }
    // Length: a constant part of 0.5 s ends at half its level within a sample of 0.5 s at the target rate.
    {
        const auto file = writeWave(folder.getChildFile("e11-dc-" + juce::String(from) + ".wav"), from, [](int, int) { return 0.5f; }, static_cast<int>(from * 0.5));
        const auto out = renderPart(edit, file, to, 0.5);
        int last = -1;
        const auto half = 0.5f * std::abs(out.getSample(0, static_cast<int>(to * 0.25)));
        for (int i = 0; i < out.getNumSamples(); ++i) if (std::abs(out.getSample(0, i)) > half) last = i;
        r.worstLength = std::abs(last + 1 - static_cast<int>(std::llround(0.5 * to)));
    }
    return r;
}

// A part that is not stretched is only converted, whatever stretch algorithm is chosen for it: a stretcher at 1:1
// returns the same sound, but costs a whole block's time at the start of the part and at every jump.
void checkUnstretchedPart(te::Edit& edit, const juce::File& folder)
{
    juce::Random random(11);
    const auto file = writeWave(folder.getChildFile("e11-unstretched.wav"), 44100, [&](int, int) { return random.nextFloat() - 0.5f; }, 44100);
    const auto plain = renderPart(edit, file, 48000, 1.0), withMode = renderPart(edit, file, 48000, 1.0, te::TimeStretcher::signalsmithDefault);
    check(plain.getMagnitude(0, plain.getNumSamples()) > 0.1f && plain.getNumSamples() == withMode.getNumSamples(), "E11 the unstretched part plays");
    float worst = 0;
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < plain.getNumSamples(); ++i) worst = std::max(worst, std::abs(plain.getSample(c, i) - withMode.getSample(c, i)));
    std::cout << "E11 unstretched part with a stretch algorithm: largest difference " << worst << "\n";
    check(worst == 0.0f, "E11 a part that is not stretched does not go through the stretcher");
}

// Loudness and peaks of synthesised signals against analytic values.
void checkMetering(const juce::File& folder)
{
    const double rate = 48000;
    const auto sine = [&](double dbfs, double hertz) { return [=](int, int i) { return static_cast<float>(juce::Decibels::decibelsToGain(dbfs) * std::sin(juce::MathConstants<double>::twoPi * hertz * i / rate)); }; };
    struct Segment { double seconds, dbfs; };
    const auto sequence = [&](std::vector<Segment> parts)
    {
        std::vector<std::pair<int, double>> bounds;
        int total = 0;
        for (const auto& p : parts) { total += static_cast<int>(p.seconds * rate); bounds.push_back({ total, p.dbfs }); }
        return std::pair(total, [bounds](int, int i)
        {
            for (const auto& [end, dbfs] : bounds)
                if (i < end) return dbfs <= -200 ? 0.0f : static_cast<float>(juce::Decibels::decibelsToGain(dbfs) * std::sin(juce::MathConstants<double>::twoPi * 1000.0 * i / 48000.0));
            return 0.0f;
        });
    };
    struct Case { juce::String name; double expectedLufs; std::vector<Segment> parts; };
    const std::vector<Case> cases {
        { "3341-1 stereo 1 kHz -23 dBFS 20 s", -23, { { 20, -23 } } },
        { "3341-2 stereo 1 kHz -33 dBFS 20 s", -33, { { 20, -33 } } },
        { "3341-3 -36/-23/-36 dBFS 10/60/10 s", -23, { { 10, -36 }, { 60, -23 }, { 10, -36 } } },
        { "3341-4 -72/-36/-23/-36/-72 dBFS 10/10/60/10/10 s", -23, { { 10, -72 }, { 10, -36 }, { 60, -23 }, { 10, -36 }, { 10, -72 } } },
        { "long silence then -23 dBFS (60 s + 20 s)", -23, { { 60, -300 }, { 20, -23 } } },
    };
    for (const auto& c : cases)
    {
        const auto [frames, sample] = sequence(c.parts);
        const auto m = rx::measure(writeWave(folder.getChildFile("e11-lufs.wav"), rate, sample, frames));
        check(m.has_value(), "E11 measure");
        const auto error = m->integratedLufs - c.expectedLufs;
        std::cout << "E11 LUFS " << c.name << ": " << m->integratedLufs << " (error " << error << " LU)\n";
        check(std::abs(error) <= 0.1, ("E11 integrated loudness within 0.1 LU: " + c.name).toRawUTF8());
    }
    // Peaks: a quarter-rate sine at 45 degrees has its samples 3.01 dB under its crest.
    {
        const double amplitude = 0.5;
        const auto m = rx::measure(writeWave(folder.getChildFile("e11-tp.wav"), rate, [&](int, int i)
            { return static_cast<float>(amplitude * std::sin(juce::MathConstants<double>::halfPi * i + juce::MathConstants<double>::pi / 4)); }, static_cast<int>(rate * 2)));
        const auto crest = juce::Decibels::gainToDecibels(amplitude), samples = juce::Decibels::gainToDecibels(amplitude * std::sqrt(0.5));
        std::cout << "E11 peaks fs/4 at 45 deg: sample " << m->samplePeakDb << " (expected " << samples << "), true " << m->truePeakDb << " (expected " << crest << ")\n";
        check(std::abs(m->samplePeakDb - samples) <= 0.01, "E11 sample peak within 0.01 dB");
        check(m->truePeakDb - crest <= 0.2 && m->truePeakDb - crest >= -0.4, "E11 true peak within -0.4/+0.2 dB of the crest");
    }
    {
        // 997 Hz at -6 dBFS: true peak and sample peak both at the crest (within the oversampling's error).
        const auto m = rx::measure(writeWave(folder.getChildFile("e11-997.wav"), rate, sine(-6, 997), static_cast<int>(rate * 2)));
        std::cout << "E11 peaks 997 Hz -6 dBFS: sample " << m->samplePeakDb << ", true " << m->truePeakDb << "\n";
        check(std::abs(m->samplePeakDb + 6) <= 0.01 && m->truePeakDb + 6 <= 0.2 && m->truePeakDb + 6 >= -0.4, "E11 997 Hz peaks");
    }
    // Silence and a file shorter than one gating block: the silence floor, so normalisation leaves them alone.
    for (const double seconds : { 2.0, 0.3 })
    {
        const bool silent = seconds > 1;
        const auto m = rx::measure(writeWave(folder.getChildFile("e11-short.wav"), rate, silent ? std::function<float(int, int)>([](int, int) { return 0.0f; }) : sine(-23, 1000),
                                              static_cast<int>(rate * seconds)));
        std::cout << "E11 " << (silent ? "silence 2 s" : "0.3 s tone") << ": LUFS " << m->integratedLufs << "\n";
        rx::Settings s;
        s.normalise = rx::Normalise::lufs;
        s.lufsTarget = -16;
        const auto gain = rx::gainsFor(s, { *m }, 0)[0];
        check(m->integratedLufs <= te::LoudnessMeter::silenceFloorDb + 1.0f && gain == 0.0,
              ("E11 no loudness, no gain: " + juce::String(silent ? "silence" : "0.3 s") + " gain " + juce::String(gain)).toRawUTF8());
    }
    // A delivered file reaching a LUFS target, and one held back by the true-peak ceiling, measured after delivery.
    {
        const auto source = writeWave(folder.getChildFile("e11-norm.wav"), rate, sine(-30, 1000), static_cast<int>(rate * 10));
        const auto before = *rx::measure(source);
        for (const auto [target, ceiling] : { std::pair(-16.0, -1.0), std::pair(-6.0, -9.0) })
        {
            rx::Settings s;
            s.normalise = rx::Normalise::lufs;
            s.lufsTarget = target;
            s.ceiling = ceiling;
            s.bitDepth = 24;
            const auto gain = rx::gainsFor(s, { before }, 0)[0];
            const auto out = folder.getChildFile("e11-delivered.wav");
            check(rx::finish(source, out, s, gain, {}, 1).wasOk(), "E11 deliver");
            const auto after = *rx::measure(out);
            const bool limited = before.truePeakDb + (target - before.integratedLufs) > ceiling;
            std::cout << "E11 delivered target " << target << " ceiling " << ceiling << ": " << after.integratedLufs << " LUFS, true peak " << after.truePeakDb << "\n";
            if (limited) check(std::abs(after.truePeakDb - ceiling) <= 0.1 && after.truePeakDb <= ceiling + 0.05, "E11 held at the true-peak ceiling");
            else check(std::abs(after.integratedLufs - target) <= 0.1, "E11 the delivered file reaches the target");
        }
    }
    std::cout << "E11 metering PASS\n";
}
}
}

void checkConversionMetering()
{
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("E11-" + juce::Uuid().toString());
    folder.createDirectory();
    e11::checkMetering(folder);
    composer::ProjectSession session(folder.getChildFile("Settings"));
    check(session.addAudioTrack().wasOk(), "E11 an audio track");
    auto& edit = freezeEdit();
    for (auto* track : te::getAudioTracks(edit)) if (track->state == session.selectedTrackIdentity()) e11::partTrack = track;
    check(e11::partTrack != nullptr, "E11 the part's track");
    e11::checkUnstretchedPart(edit, folder);
    const std::vector<double> rates { 44100, 48000, 88200, 96000 };
    for (const auto from : rates)
        for (const auto to : rates)
        {
            if (from == to) continue;
            const auto r = e11::measureConversion(edit, folder, from, to);
            const auto name = juce::String(from) + " -> " + juce::String(to);
            std::cout << "E11 SRC " << name << ": ripple " << r.worstRipple << " dB, residual " << r.worstResidual << " dB, stopband "
                      << (to < from ? juce::String(r.worstStopband, 1) : juce::String("n/a")) << " dB, impulse " << r.worstImpulse << ", length "
                      << r.worstLength << ", coherent " << r.coherent << "\n";
            check(r.worstRipple <= 0.1, ("E11 passband within 0.1 dB to 20 kHz: " + name).toRawUTF8());
            check(r.worstResidual <= -90.0, ("E11 residual 90 dB under the tone: " + name).toRawUTF8());
            check(to > from || r.worstStopband <= -90.0, ("E11 stopband 90 dB down: " + name).toRawUTF8());
            check(r.worstImpulse <= 1 && r.worstLength <= 1 && r.coherent, ("E11 position, length and channels: " + name).toRawUTF8());
        }
    // Cost, printed for the evidence: 20 s of a stereo part rendered at 48 kHz, from a 48 kHz and a 44.1 kHz file.
    for (const double from : { 48000.0, 44100.0 })
    {
        const auto file = e11::writeWave(folder.getChildFile("e11-cost-" + juce::String(from) + ".wav"), from, [&](int, int i)
            { return 0.5f * static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * 1000.0 * i / from)); }, static_cast<int>(from * 20));
        const auto start = juce::Time::getMillisecondCounterHiRes();
        e11::renderPart(edit, file, 48000, 20);
        std::cout << "E11 cost 20 s part " << from << " -> 48000: " << juce::Time::getMillisecondCounterHiRes() - start << " ms\n";
    }
    std::cout << "E11 conversion PASS\n";
    folder.deleteRecursively();
}
