#pragma once
#include "ProjectSession.h"
#include "BuiltinEqPlugin.h"
#include "BuiltinCompressorPlugin.h"
#include "BuiltinIrLoaderPlugin.h"
#include "BuiltinFxUi.h"
#include "EqCurveView.h"

// D139-D141: Clef's own effects in a real session: listed with the plugins, loaded into insert slots like a
// VST3, their state saved, the EQ curve and the gain reduction the strips read, the sidechain input the
// window header offers, and an impulse response copied into the project.
namespace composer
{
struct BuiltinFxChecks
{
static te::Edit& liveEdit() { return *te::Engine::getEngines()[0]->getActiveEdits().getEdits()[0]; }

template <typename Type>
static Type* pluginAt(ProjectSession& session, int slot, const juce::ValueTree& track)
{
    return dynamic_cast<Type*>(liveEdit().getPluginCache().getPluginFor(session.effectPluginState(slot, track)).get());
}

static void run(const juce::File& directory)
{
    ProjectSession session(directory.getChildFile("BuiltinFx"));
    require(session.addTrack().wasOk(), "Built-in effects fixture: a track");
    const auto track = session.trackIdentity(0);

    // Listed among the effects, under the maker and format "Clef".
    juce::StringArray names;
    for (const auto& d : session.effects()) if (d.pluginFormatName == builtinFx::formatName) names.add(d.name);
    require(names == juce::StringArray { "Clef EQ", "Clef Compressor", "Clef IR Loader" }, "The three Clef effects are listed with the plugins");

    // Loaded into insert slots like any effect.
    for (const auto& d : builtinFx::descriptions()) require(session.loadEffect(d, track).wasOk(), "A Clef effect loads into an insert slot");
    require(session.effectNames(track) == juce::StringArray { "Clef EQ", "Clef Compressor", "Clef IR Loader" }, "The inserts name the Clef effects");
    auto* eq = pluginAt<builtinFx::EqualizerPlugin>(session, 0, track);
    auto* compressor = pluginAt<builtinFx::CompressorPlugin>(session, 1, track);
    auto* ir = pluginAt<builtinFx::IrLoaderPlugin>(session, 2, track);
    require(eq != nullptr && compressor != nullptr && ir != nullptr, "Each slot holds its Clef plugin");

    // D139: the strips' curve is flat until a band is on, then shows the band.
    auto curve = session.eqCurve(track, 64);
    require(curve.present && !curve.active && curve.slot == 0, "A fresh Clef EQ shows a flat curve");
    EqCurveView view(session);
    view.setSize(72, EqCurveView::height);
    const auto draws = [&]
    {
        view.setTrack(track); // reads the curve
        const auto image = view.createComponentSnapshot(view.getLocalBounds());
        for (int y = 0; y < image.getHeight(); ++y)
            for (int x = 0; x < image.getWidth(); ++x) if (image.getPixelAt(x, y).getAlpha() > 0) return true;
        return false;
    };
    require(!draws(), "A flat Clef EQ draws no line across the strip");
    auto& band = eq->band(0);
    band.pFrequency->setParameter(1000.0f, juce::sendNotificationSync);
    band.pGain->setParameter(6.0f, juce::sendNotificationSync);
    band.pEnabled->setParameter(1.0f, juce::sendNotificationSync);
    curve = session.eqCurve(track, 64);
    const auto peak = *std::max_element(curve.db.begin(), curve.db.end());
    require(curve.active && peak > 5.5f && peak < 6.2f, "The curve shows a +6 dB bell");
    require(draws(), "A Clef EQ with a bell draws its curve");
    require(eq->state.getProperty("band1Gain").toString().getFloatValue() == 6.0f, "The band is saved in the plugin state");

    // D140: the gain reduction column reads 0 with no signal; the compressor offers a sidechain input.
    require(session.gainReductionDb(track) == 0.0f, "No signal, no gain reduction");
    require(session.sidechainInputs(compressor->state) == juce::StringArray { "Sidechain" }, "Clef Compressor exposes a sidechain input");
    require(session.sidechainInputs(eq->state) == juce::StringArray { "Sidechain" }, "Clef EQ exposes a sidechain input");

    // D141: an impulse response is read, stored in the project and its overview drawn.
    const auto wav = directory.getChildFile("BuiltinFxIR.wav");
    {
        juce::AudioBuffer<float> impulse(2, 4800);
        impulse.clear();
        for (int i = 0; i < 4800; ++i) impulse.setSample(0, i, std::exp(-i / 800.0f) * (i % 7 == 0 ? 1.0f : -0.5f));
        impulse.copyFrom(1, 0, impulse, 0, 0, 4800);
        juce::WavAudioFormat format;
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream>(wav);
        auto writer = format.createWriterFor(stream, juce::AudioFormatWriterOptions {}.withSampleRate(48000.0).withNumChannels(2).withBitsPerSample(24));
        require(writer != nullptr && writer->writeFromAudioSampleBuffer(impulse, 0, 4800), "Fixture: an impulse response file");
    }
    require(ir->loadFile(wav).wasOk(), "Clef IR Loader reads a WAV file");
    require(ir->hasResponse() && ir->responseName() == "BuiltinFxIR" && std::abs(ir->responseLengthSeconds() - 0.1) < 1e-6,
            "The response is loaded with its name and length");
    require(ir->state.getProperty("irData").toString().length() > 1000, "The response is copied into the project");
    require(ir->overview()[0] > 0.9f, "The waveform overview starts at the peak");
    wav.deleteFile();
    require(ir->hasResponse(), "The copy survives the original file");
    require(ir->loadFile(directory.getChildFile("missing.wav")).failed(), "A missing file is refused with a reason");

    // Pre-delay in milliseconds, or a note value at the project tempo (read on the message thread).
    ir->pPreDelay->setParameter(30.0f, juce::sendNotificationSync);
    require(std::abs(ir->preDelayMs() - 30.0) < 1e-3, "Pre-delay in milliseconds follows the knob");
    ir->pPreDelaySync->setParameter(1.0f, juce::sendNotificationSync);
    ir->pPreDelayNote->setParameter(10.0f, juce::sendNotificationSync);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(400);
    const auto bpm = ir->edit.tempoSequence.getTempoAt(ir->edit.getTransport().getPosition()).getBpm();
    require(ir->pPreDelayNote->valueToString(10.0f) == "1/4" && std::abs(ir->preDelayMs() - 60000.0 / bpm) < 0.5,
        "A synced pre-delay is a quarter note at the project tempo");

    // Values read in whole numbers; a Q or a ratio below 10 keeps one decimal.
    require(eq->outputParam->valueToString(6.04f) == "6 dB" && ir->pLength->valueToString(2.5f) == "2500 ms"
            && ir->pLowCut->valueToString(2500.0f) == "2500 Hz" && compressor->pRatio->valueToString(1.5f) == "1.5:1",
        "Effect values are whole numbers");

    // The editors' power button bypasses the effect like the insert slot does.
    builtinFx::BypassButton bypass(*ir);
    require(bypass.getToggleState() && !session.effectBypassed(2, track), "The power button is lit while the effect runs");
    bypass.onClick();
    require(!bypass.getToggleState() && session.effectBypassed(2, track), "The power button bypasses the effect");
    bypass.onClick();
    require(!session.effectBypassed(2, track), "And turns it back on");
}
};
}
