#pragma once
#include <tracktion_engine/tracktion_engine.h>
#include <atomic>
#include <map>
#include <optional>
#include <vector>

namespace composer
{
// D137: recording-latency corrections measured with a physical loopback (or typed by hand), kept per
// device, sample rate and buffer size in the application settings, and pushed to every Tracktion wave
// input of the device whenever the device, rate or buffer changes. A positive correction makes
// recordings land later. Message thread only, except LoopbackProbe's audio callback.
namespace recordingLatency
{
struct Correction
{
    int samples = 0;
    bool measured = false;
    juce::Time date;
    int spread = -1; // measured rows: the spread between impulses, in samples
};

// The rows Audio settings lists: the offered sizes among 64..1024, plus the normal and low-latency buffers.
juce::Array<int> rowSizes(const juce::Array<int>& available, int normal, int lowLatency);

inline constexpr int manualLimit = 2400; // ±50 ms at 48 kHz
inline constexpr float testLevel = 0.1f; // −20 dBFS

class Table
{
public:
    explicit Table(juce::File file);
    std::optional<Correction> get(const juce::String& device, double rate, int buffer) const;
    std::map<int, Correction> rows(const juce::String& device, double rate) const;
    bool hasAny(const juce::String& device, double rate) const { return !rows(device, rate).empty(); }
    void set(const juce::String& device, double rate, int buffer, const Correction&);
    void clear(const juce::String& device, double rate, int buffer);
    void reset(const juce::String& device, double rate);
    const juce::File& file() const { return storage; }

private:
    static juce::String key(const juce::String& device, double rate);
    void load();
    void save() const;
    juce::File storage;
    std::map<juce::String, std::map<int, Correction>> entries;
};

// The analysis of one capture: where each emitted impulse came back.
struct Analysis
{
    enum class Status { ok, noSignal, clipped, inverted, notRepeatable };
    Status status = Status::noSignal;
    int roundTrip = 0; // median offset, samples
    int spread = 0;
    int found = 0;
    juce::String reason() const;
};
Analysis analyse(const float* captured, int numSamples, const std::vector<int>& emitted, int window);

// The correction for a measured physical round trip: what Tracktion subtracts (the device's reported
// input and output latency) minus what the cable really took.
inline int correctionFor(int reportedInput, int reportedOutput, int roundTrip) { return reportedInput + reportedOutput - roundTrip; }

// Plays a train of single-sample impulses on one device output and records one device input, sample
// aligned in the device clock. Added to the device next to Tracktion's own callback; allocates nothing
// and takes no lock in the callback.
class LoopbackProbe final : public juce::AudioIODeviceCallback
{
public:
    LoopbackProbe(int outputChannel, int inputChannel, double sampleRate, double seconds = 2.8);
    const std::vector<int>& emitted() const { return impulses; }
    bool finished() const { return done.load(std::memory_order_acquire); }
    void stop() { stopped.store(true, std::memory_order_release); }
    const juce::AudioBuffer<float>& capture() const { return captured; }
    int captureLength() const { return written.load(std::memory_order_acquire); }
    bool channelsMissing() const { return missing.load(std::memory_order_acquire); }

    void audioDeviceIOCallbackWithContext(const float* const* inputs, int numInputs, float* const* outputs, int numOutputs,
                                          int numSamples, const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart(juce::AudioIODevice*) override;
    void audioDeviceStopped() override {}

private:
    int outputChannel, inputChannel, outputSlot = -1, inputSlot = -1;
    std::vector<int> impulses;
    juce::AudioBuffer<float> captured;
    std::atomic<int> written { 0 };
    std::atomic<bool> done { false }, stopped { false }, missing { false };
};

// Keeps the table, and applies the matching correction to every wave input of the current device.
class Corrections final : private juce::ChangeListener
{
public:
    Corrections(tracktion::Engine&, juce::File file);
    ~Corrections() override;
    Table& table() { return store; }
    // The current device's name, rate and buffer; empty name without a device.
    juce::String deviceName() const;
    double sampleRate() const;
    int bufferSize() const;
    // Re-applies the correction for the current device, rate and buffer (0 when none).
    void apply();
    // Tracktion's manual adjustment (ms) for the current device, rate and buffer (0 when none).
    double adjustmentMs() const;
    // Added on top of adjustmentMs() when pushing to wave inputs (e.g. Monitor FX compensation).
    std::function<double()> extraAdjustmentMs;
    std::optional<Correction> current() const;
    // A device with at least one correction at this rate but none for this buffer.
    bool uncalibratedBuffer() const;
    // D137: while a calibration switches buffers, the low-latency logic must not react.
    bool calibrating = false;

private:
    void changeListenerCallback(juce::ChangeBroadcaster*) override { if (!calibrating) apply(); }
    tracktion::Engine& engine;
    Table store;
};

// One calibration pass: for each buffer size, switches the device to it, plays the impulses on one output
// while recording one input, and analyses the capture; then restores the device's setup. Tracktion's own
// audio callback is detached for the whole pass, so nothing else plays and no monitoring can feed back.
// Message thread only.
class Calibration final : private juce::Timer, private juce::ChangeListener
{
public:
    struct Row
    {
        enum class State { waiting, measuring, measured, refused };
        int buffer = 0;
        State state = State::waiting;
        int correction = 0, spread = 0;
        juce::String refusal;
    };
    Calibration(tracktion::Engine&, Corrections&, int outputChannel, int inputChannel, const juce::Array<int>& buffers);
    ~Calibration() override;
    juce::Result start();
    // Silences the output at once, keeps nothing and restores the setup.
    void stop() { finish("Calibration stopped."); }
    bool running() const { return active; }
    bool finished() const { return !active && started; }
    const juce::String& error() const { return failure; }
    const std::vector<Row>& rows() const { return results; }
    int current() const { return index; }
    std::function<void()> onChange;

private:
    void timerCallback() override;
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    void next();
    void finish(const juce::String& message);
    tracktion::Engine& engine;
    Corrections& corrections;
    int outputChannel, inputChannel;
    std::vector<Row> results;
    std::unique_ptr<LoopbackProbe> probe;
    juce::AudioDeviceManager::AudioDeviceSetup original;
    juce::String deviceName;
    int index = -1;
    bool active = false, started = false, switching = false;
    juce::String failure;
};

// The device's enabled channels, for the calibration sheet: { channel index, name }.
std::vector<std::pair<int, juce::String>> activeChannels(juce::AudioIODevice&, bool inputs);
}
}
