#include "ProjectSession.h"
#include "ProjectPackage.h"

// D73 audio quantise. Transients (detected and hand-placed) and warp markers live in the part's state, in the
// seconds of its original file. A warped or stretched part (D75) references a copy of that file rendered through
// its plan — markers, edge stretch and stretch mode (audioQuantise::renderStretch) — named by the plan, written
// in Audio/ under a hidden name and renamed when complete; until then the previous copy keeps playing. Slice splits
// the parts and moves the pieces, closing gaps with a warp. Message thread only; every edit is one undo step.
namespace composer
{
namespace te = tracktion;

namespace
{
const juce::Identifier transientsType { "COMPOSER_TRANSIENTS" }, warpType { "COMPOSER_WARP" };
const juce::Identifier transientType { "T" }, suppressedType { "X" }, markerType { "M" };
const juce::Identifier secondsId { "s" }, warpId { "w" }, handId { "hand" }, originalId { "original" };
// A marker's kind (audioQuantise::MarkerKind) and the warp's format: a warp written since markers are the transients
// (feedback 6) carries `markersId`; an earlier one is adopted once (adoptEarlierWarp).
const juce::Identifier kindId { "k" }, markersId { "markers" };
// D75: a warp written by Slice to close a gap (lengthenByWarp); a later edit of the markers drops it.
const juce::Identifier gapWarpId { "gap" };
// The detected transients are properties of the part, written without undo (they derive from the file): a child
// written without undo would shift the indices the undo history removes children by.
// Each detected candidate is "seconds:peak"; one without a peak (an earlier detection) is always above the threshold.
// The threshold (dB) and the guide flag are the user's: written with undo.
const juce::Identifier detectedId { "composerTransients" }, thresholdId { "composerTransientThreshold" }, guideId { "composerGuide" };
// Parsing the stored text is costly and every paint asks for it (a Slice copies it into each piece), so the parsed
// list is kept per text buffer. The cache holds a copy of each text, so a buffer it knows can never be freed and
// reused by another text: the same address is the same text. Message thread only.
const std::vector<audioQuantise::Onset>& detectedOf(const juce::ValueTree& state)
{
    JUCE_ASSERT_MESSAGE_THREAD
    static std::map<const void*, std::pair<juce::String, std::vector<audioQuantise::Onset>>> parsed;
    const auto text = state[detectedId].toString();
    const void* key = text.getCharPointer().getAddress();
    if (const auto it = parsed.find(key); it != parsed.end()) return it->second.second;
    if (parsed.size() > 256) parsed.clear();
    std::vector<audioQuantise::Onset> result;
    for (const auto& token : juce::StringArray::fromTokens(text, " ", {}))
        if (token.isNotEmpty())
            result.push_back({ token.upToFirstOccurrenceOf(":", false, false).getDoubleValue(),
                               token.containsChar(':') ? token.fromFirstOccurrenceOf(":", false, false).getFloatValue() : 1.0f });
    return parsed.emplace(key, std::make_pair(text, std::move(result))).first->second.second;
}
double thresholdOf(const juce::ValueTree& state)
{
    return std::clamp(static_cast<double>(state.getProperty(thresholdId, audioQuantise::defaultThresholdDb)), audioQuantise::minimumThresholdDb, 0.0);
}
bool aboveThreshold(const audioQuantise::Onset& onset, double thresholdDb)
{
    return juce::Decibels::gainToDecibels(onset.peak, -200.0f) >= thresholdDb - 1.0e-6;
}
constexpr double sameTransient = 0.002; // seconds: closer than this is the same attack
constexpr double edgeMargin = 0.0005;

// The part's transients from its state alone: hand-placed ones, then the detected ones that no hand edit removed
// or replaced, at or above the threshold (below it with `ignored`).
std::vector<ProjectSession::Transient> transientsOfState(const juce::ValueTree& state, bool ignored)
{
    std::vector<ProjectSession::Transient> result;
    std::vector<double> edited;
    for (const auto child : state.getChildWithName(transientsType))
    {
        edited.push_back(child[secondsId]);
        if (child.hasType(transientType) && !ignored) result.push_back({ child[secondsId], true });
    }
    const auto threshold = thresholdOf(state);
    for (const auto& onset : detectedOf(state))
        if (std::none_of(edited.begin(), edited.end(), [s = onset.seconds](double e) { return std::abs(e - s) < sameTransient; }))
            if (aboveThreshold(onset, threshold) != ignored) result.push_back({ onset.seconds, false, onset.peak });
    std::sort(result.begin(), result.end(), [](const ProjectSession::Transient& a, const ProjectSession::Transient& b) { return a.seconds < b.seconds; });
    return result;
}
bool isActive(const std::vector<ProjectSession::Transient>& active, double source)
{
    return std::any_of(active.begin(), active.end(), [source](const ProjectSession::Transient& t) { return std::abs(t.seconds - source) < sameTransient; });
}

// The part's source follows its markers without undo: it moves to a warped copy only once that copy exists (until
// then the previous one keeps playing). `playingId` is the copy the session put there, `fromId` its original; a
// source changed by anything else (relink, ARA render) is the part's original again.
const juce::Identifier playingId { "composerWarpPlaying" }, fromId { "composerWarpOriginal" };
juce::String originalReference(const te::WaveAudioClip& wave)
{
    const auto source = wave.state[te::IDs::source].toString();
    if (wave.state.hasProperty(fromId) && wave.state[playingId].toString() == source) return wave.state[fromId].toString();
    const auto warp = wave.state.getChildWithName(warpType);
    return warp.isValid() ? warp[originalId].toString() : source;
}
// Every stored marker, the inactive ones too (they pull again when their transient comes back).
std::vector<audioQuantise::Marker> storedMarkersOf(const te::WaveAudioClip& wave)
{
    std::vector<audioQuantise::Marker> markers;
    for (const auto child : wave.state.getChildWithName(warpType))
        if (child.hasType(markerType))
            markers.push_back({ child[secondsId], child[warpId], static_cast<audioQuantise::MarkerKind>(static_cast<int>(child.getProperty(kindId, 0))) });
    return markers;
}
// The markers that pull: edges, guided ones, and own ones whose transient is active.
std::vector<audioQuantise::Marker> markersOf(const te::WaveAudioClip& wave)
{
    auto markers = storedMarkersOf(wave);
    if (std::none_of(markers.begin(), markers.end(), [](const audioQuantise::Marker& m) { return m.kind == audioQuantise::MarkerKind::own; })) return markers;
    const auto active = transientsOfState(wave.state, false);
    markers.erase(std::remove_if(markers.begin(), markers.end(), [&active](const audioQuantise::Marker& m)
                                 { return m.kind == audioQuantise::MarkerKind::own && !isActive(active, m.source); }), markers.end());
    return markers;
}
struct Mapping
{
    double offset = 0, stretch = 1, length = 0;
    bool reversed = false;
    std::vector<audioQuantise::Marker> markers;
    double warpOfPart(double part) const
    {
        const auto x = (offset + part) / stretch;
        return reversed ? length - x : x;
    }
    double partOfWarp(double warp) const { return (reversed ? length - warp : warp) * stretch - offset; }
    double sourceOfPart(double part) const { return audioQuantise::sourceOf(markers, length, warpOfPart(part)); }
    double partOfSource(double source) const { return partOfWarp(audioQuantise::warpOf(markers, length, source)); }
};
juce::String warpedName(const juce::String& original, const juce::String& key)
{
    const auto stem = juce::File::createLegalFileName(original.fromLastOccurrenceOf("/", false, false).upToLastOccurrenceOf(".", false, false));
    return (stem.isNotEmpty() ? stem : juce::String("Part")) + " warp " + key + ".wav";
}
// A name warpedName could have written: "<stem> warp <hex key>.wav", or a render's hidden "." name left by a crash.
bool isWarpCopyName(const juce::String& name)
{
    const auto copy = name.startsWithChar('.') && name.endsWith(".rendering") ? name.substring(1).dropLastCharacters(10) : name;
    if (!copy.endsWith(".wav")) return false;
    const auto key = copy.dropLastCharacters(4).fromLastOccurrenceOf(" warp ", false, false);
    return copy.contains(" warp ") && key.isNotEmpty() && key.length() <= 16 && key.containsOnly("0123456789abcdef");
}
void collectWarpStrings(const juce::ValueTree& tree, std::set<juce::String>& into)
{
    for (int i = 0; i < tree.getNumProperties(); ++i)
        if (const auto& value = tree[tree.getPropertyName(i)]; value.isString())
        {
            const auto text = value.toString();
            if (text.contains(" warp ")) into.insert(text);
        }
    for (const auto& child : tree) collectWarpStrings(child, into);
}
}

//==============================================================================
// Warp renders and transient detections, each on its own thread; the timer collects them on the message thread.
struct ProjectSession::AudioQuantiseJobs final : private juce::Timer
{
    explicit AudioQuantiseJobs(ProjectSession& owner) : session(owner) {}
    ~AudioQuantiseJobs() override { stopTimer(); }

    struct Render final : juce::Thread
    {
        Render(juce::File s, juce::File h, audioQuantise::Plan p, audioQuantise::Base b)
            : juce::Thread("D73 warp render"), source(std::move(s)), hidden(std::move(h)), plan(std::move(p)), base(std::move(b)) { startThread(); }
        ~Render() override { cancel.store(true); stopThread(-1); if (!succeeded) hidden.deleteFile(); }
        void run() override { succeeded = audioQuantise::renderStretch(source, hidden, plan, cancel, progress, base); finished.store(true); }
        juce::File source, hidden;
        audioQuantise::Plan plan;
        audioQuantise::Base base;
        std::atomic<bool> cancel { false }, finished { false };
        std::atomic<float> progress { 0 };
        bool succeeded = false;
    };
    struct Detection final : juce::Thread
    {
        Detection(juce::File f, bool r) : juce::Thread("D73 transients"), file(std::move(f)), reversed(r) { startThread(); }
        ~Detection() override { cancel.store(true); stopThread(-1); }
        void run() override { onsets = audioQuantise::detectOnsets(file, reversed, cancel); finished.store(true); }
        juce::File file;
        bool reversed;
        std::vector<audioQuantise::Onset> onsets;
        std::atomic<bool> cancel { false }, finished { false };
    };

    void render(const juce::String& reference, const juce::File& source, const juce::File& target, const audioQuantise::Plan& plan,
                const audioQuantise::Base& base)
    {
        if (renders.count(reference) || failed.count(reference)) return;
        const auto hidden = target.getSiblingFile("." + target.getFileName() + ".rendering");
        renders[reference] = std::make_unique<Render>(source, hidden, plan, base);
        startTimer(30);
    }
    void detect(const juce::String& part, const juce::File& file, bool reversed)
    {
        detections[part] = std::make_unique<Detection>(file, reversed);
        startTimer(30);
    }
    void clear() { stopTimer(); renders.clear(); detections.clear(); }

    void timerCallback() override
    {
        auto* edit = session.edit.get();
        if (!edit) { clear(); return; }
        const auto referenced = [&](const juce::String& reference)
        {
            for (auto* track : te::getAudioTracks(*edit))
                for (auto* clip : track->getClips())
                    if (auto* wave = dynamic_cast<te::WaveAudioClip*>(clip); wave && session.expectedWarpReference(*wave) == reference) return true;
            return false;
        };
        for (auto it = renders.begin(); it != renders.end();)
        {
            auto& job = *it->second;
            // A preview moved on (or the edit was undone): nobody plays this file any more.
            if (!job.finished.load() && !referenced(it->first)) { it = renders.erase(it); continue; }
            if (!job.finished.load()) { ++it; continue; }
            const auto target = projectPackage::resolve(session.mediaRoot(), it->first);
            const auto ok = job.succeeded && job.hidden.moveFileTo(target);
            if (!ok) { job.hidden.deleteFile(); failed.insert(it->first); }
            job.succeeded = ok; // the destructor must not delete the moved file
            const auto reference = it->first;
            it = renders.erase(it);
            session.mediaPresence.clear();
            // Every part waiting for this copy plays it now; one already pointing at it (a copy rendered again)
            // is refreshed, as Tracktion cached the missing file as invalid.
            if (ok)
            {
                edit->engine.getAudioFileManager().forceFileUpdate(te::AudioFile(edit->engine, target));
                bool restart = false;
                for (auto* track : te::getAudioTracks(*edit))
                    for (auto* clip : track->getClips())
                        if (auto* wave = dynamic_cast<te::WaveAudioClip*>(clip))
                        {
                            if (wave->state[te::IDs::source].toString() == reference) { wave->sourceMediaChanged(); restart = true; }
                            else session.syncWarp(*wave);
                        }
                if (restart) edit->restartPlayback();
            }
            ++completed;
        }
        for (auto it = detections.begin(); it != detections.end();)
        {
            if (!it->second->finished.load()) { ++it; continue; }
            const auto id = te::EditItemID::fromString(it->first);
            if (auto* wave = dynamic_cast<te::WaveAudioClip*>(te::findClipForID(*edit, id)))
            {
                adoptDetection(*wave, *it->second);
                session.syncWarp(*wave); // D75: a Rhythmic part waits for its attacks before it renders
            }
            it = detections.erase(it);
            ++completed;
        }
        if (renders.empty() && detections.empty()) stopTimer();
    }
    // The detected transients replace the earlier detected ones; hand-placed and hand-removed ones stay.
    static void adoptDetection(te::WaveAudioClip& wave, const Detection& job)
    {
        juce::String text;
        for (const auto& onset : job.onsets) text << juce::String(onset.seconds, 9) << ":" << juce::String(onset.peak, 5) << " ";
        wave.state.setProperty(detectedId, text.trimEnd(), nullptr);
    }

    ProjectSession& session;
    std::map<juce::String, std::unique_ptr<Render>> renders;
    std::map<juce::String, std::unique_ptr<Detection>> detections;
    std::set<juce::String> failed;
    int completed = 0;
};

float ProjectSession::warpRenderProgress(const juce::String& reference) const
{
    if (!quantiseJobs) return 0;
    const auto it = quantiseJobs->renders.find(reference);
    return it == quantiseJobs->renders.end() ? 0.0f : it->second->progress.load();
}

void ProjectSession::AudioQuantiseJobsDeleter::operator()(AudioQuantiseJobs* jobs) const { delete jobs; }
juce::String ProjectSession::originalReferenceOf(const te::WaveAudioClip& wave) { return originalReference(wave); }

void ProjectSession::cancelQuantiseJobs()
{
    if (quantiseJobs) quantiseJobs->clear();
}

//==============================================================================
std::vector<ProjectSession::Transient> ProjectSession::transientsOf(const juce::ValueTree& identity, bool ignored) const
{
    auto* wave = findAudioPart(identity);
    return wave ? transientsOfState(wave->state, ignored) : std::vector<Transient> {};
}
std::vector<ProjectSession::Transient> ProjectSession::transients(const juce::ValueTree& identity) const { return transientsOf(identity, false); }
std::vector<ProjectSession::Transient> ProjectSession::ignoredTransients(const juce::ValueTree& identity) const { return transientsOf(identity, true); }
double ProjectSession::transientThreshold(const juce::ValueTree& identity) const
{
    auto* wave = findAudioPart(identity);
    return wave ? thresholdOf(wave->state) : audioQuantise::defaultThresholdDb;
}
void ProjectSession::setTransientThreshold(const juce::ValueTree& identity, double db, bool undoable)
{
    auto* wave = findAudioPart(identity);
    if (!wave || !std::isfinite(db)) return;
    db = std::clamp(db, audioQuantise::minimumThresholdDb, 0.0);
    auto& history = edit->getUndoManager();
    if (undoable) history.beginNewTransaction("Transient threshold");
    wave->state.setProperty(thresholdId, db, undoable ? &history : nullptr);
}
bool ProjectSession::isGuidePart(const juce::ValueTree& identity) const
{
    auto* wave = findAudioPart(identity);
    return wave && static_cast<bool>(wave->state.getProperty(guideId, false));
}
juce::Result ProjectSession::setGuideParts(const std::vector<juce::ValueTree>& identities, bool guide)
{
    std::vector<te::WaveAudioClip*> waves;
    for (const auto& identity : identities)
        if (auto* wave = findAudioPart(identity); wave && isGuidePart(identity) != guide) waves.push_back(wave);
    if (waves.empty()) return juce::Result::fail("Select an audio part.");
    auto& history = edit->getUndoManager();
    history.beginNewTransaction(guide ? "Set guide part" : "Unset guide part");
    for (auto* wave : waves)
    {
        if (guide) wave->state.setProperty(guideId, true, &history);
        else wave->state.removeProperty(guideId, &history);
    }
    return juce::Result::ok();
}
bool ProjectSession::detectingTransients(const juce::ValueTree& identity) const
{
    auto* wave = findAudioPart(identity);
    return wave && quantiseJobs && quantiseJobs->detections.count(wave->itemID.toString()) > 0;
}
float ProjectSession::transientProgress(const juce::ValueTree& identity) const { return detectingTransients(identity) ? 0.5f : 1.0f; }

juce::Result ProjectSession::detectTransients(const std::vector<juce::ValueTree>& identities)
{
    if (const auto refused = refuseAudioTakes(identities); refused.failed()) return refused; // D76
    if (!edit) return juce::Result::fail("No composition is open.");
    if (!quantiseJobs) quantiseJobs.reset(new AudioQuantiseJobs(*this));
    int started = 0;
    for (const auto& identity : identities)
    {
        auto* wave = findAudioPart(identity);
        if (!wave) continue;
        const auto original = originalReference(*wave);
        if (mediaMissing(original)) continue;
        quantiseJobs->detect(wave->itemID.toString(), projectPackage::resolve(mediaRoot(), original), wave->getIsReversed());
        ++started;
    }
    return started > 0 ? juce::Result::ok() : juce::Result::fail("Select an audio part whose file is present.");
}

juce::Result ProjectSession::addTransient(const juce::ValueTree& identity, double seconds)
{
    auto* wave = findAudioPart(identity);
    if (!wave) return juce::Result::fail("Only audio parts have transients.");
    const auto length = audioFileSeconds(identity);
    if (!std::isfinite(seconds) || seconds <= 0 || seconds >= length) return juce::Result::fail("A transient stays inside the file.");
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Add transient");
    auto list = wave->state.getOrCreateChildWithName(transientsType, &history);
    for (int i = list.getNumChildren(); --i >= 0;)
        if (std::abs(static_cast<double>(list.getChild(i)[secondsId]) - seconds) < sameTransient) list.removeChild(i, &history);
    juce::ValueTree child(transientType);
    child.setProperty(secondsId, seconds, nullptr).setProperty(handId, true, nullptr);
    list.appendChild(child, &history);
    modified = true;
    return juce::Result::ok();
}

namespace
{
// Takes the transient at `s` out of the list the part shows: a hand-placed one goes, a detected one is remembered
// as removed. False when there is none.
bool takeOut(te::WaveAudioClip& wave, double s, juce::UndoManager& history)
{
    auto list = wave.state.getOrCreateChildWithName(transientsType, &history);
    for (int i = list.getNumChildren(); --i >= 0;)
        if (const auto child = list.getChild(i); child.hasType(transientType) && std::abs(static_cast<double>(child[secondsId]) - s) < sameTransient)
        {
            list.removeChild(i, &history);
            return true;
        }
    const auto detected = detectedOf(wave.state);
    const auto hit = std::find_if(detected.begin(), detected.end(), [s](const audioQuantise::Onset& d) { return std::abs(d.seconds - s) < sameTransient; });
    if (hit == detected.end()) return false;
    juce::ValueTree gone(suppressedType);
    gone.setProperty(secondsId, hit->seconds, nullptr);
    list.appendChild(gone, &history);
    return true;
}
}

juce::Result ProjectSession::removeTransients(const juce::ValueTree& identity, const std::vector<double>& seconds)
{
    auto* wave = findAudioPart(identity);
    if (!wave) return juce::Result::fail("Only audio parts have transients.");
    if (seconds.empty()) return juce::Result::fail("No transient is selected.");
    auto& history = edit->getUndoManager();
    history.beginNewTransaction(seconds.size() > 1 ? "Delete transients" : "Delete transient");
    for (const auto s : seconds) takeOut(*wave, s, history);
    modified = true;
    return juce::Result::ok();
}

juce::Result ProjectSession::moveTransient(const juce::ValueTree& identity, double from, double to)
{
    auto* wave = findAudioPart(identity);
    if (!wave) return juce::Result::fail("Only audio parts have transients.");
    const auto length = audioFileSeconds(identity);
    if (!std::isfinite(to) || to <= 0 || to >= length) return juce::Result::fail("A transient stays inside the file.");
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Move transient");
    if (!takeOut(*wave, from, history)) return juce::Result::fail("No transient is there.");
    juce::ValueTree moved(transientType);
    moved.setProperty(secondsId, to, nullptr).setProperty(handId, true, nullptr);
    wave->state.getChildWithName(transientsType).appendChild(moved, &history);
    modified = true;
    return juce::Result::ok();
}

//==============================================================================
std::vector<audioQuantise::Marker> ProjectSession::warpMarkers(const juce::ValueTree& identity) const
{
    auto* wave = findAudioPart(identity);
    return wave ? warpCacheFor(*wave).markers : std::vector<audioQuantise::Marker> {};
}
double ProjectSession::audioFileSeconds(const juce::ValueTree& identity) const
{
    auto* wave = findAudioPart(identity);
    if (!wave) return 0;
    // Views ask on every paint: presence comes from the media cache, not a file system call each time.
    const auto reference = originalReference(*wave);
    return mediaMissing(reference) ? 0.0 : te::AudioFile(*engine, projectPackage::resolve(mediaRoot(), reference)).getLength();
}
juce::File ProjectSession::audioOriginalFile(const juce::ValueTree& identity) const
{
    auto* wave = findAudioPart(identity);
    return wave ? projectPackage::resolve(mediaRoot(), originalReference(*wave)) : juce::File();
}
bool ProjectSession::isWarped(const juce::ValueTree& identity) const
{
    auto* wave = findAudioPart(identity);
    return wave && wave->state.getChildWithName(warpType).isValid();
}

namespace
{
Mapping mappingOf(const te::WaveAudioClip& wave, double length)
{
    Mapping m;
    m.offset = wave.getPosition().getOffset().inSeconds();
    m.stretch = ProjectSession::stretchRatioOf(wave);
    m.reversed = wave.getIsReversed();
    m.length = length;
    m.markers = audioQuantise::normalised(markersOf(wave), length);
    return m;
}
}
double ProjectSession::partSecondsOf(const juce::ValueTree& identity, double source) const
{
    auto* wave = findAudioPart(identity);
    return wave ? mappingOf(*wave, audioFileSeconds(identity)).partOfSource(source) : 0.0;
}
std::vector<double> ProjectSession::partSecondsOf(const juce::ValueTree& identity, std::vector<double> seconds) const
{
    if (auto* wave = findAudioPart(identity))
    {
        const auto mapping = mappingOf(*wave, audioFileSeconds(identity));
        for (auto& at : seconds) at = mapping.partOfSource(at);
    }
    return seconds;
}
double ProjectSession::sourceSecondsOf(const juce::ValueTree& identity, double part) const
{
    auto* wave = findAudioPart(identity);
    return wave ? mappingOf(*wave, audioFileSeconds(identity)).sourceOfPart(part) : 0.0;
}
double ProjectSession::warpSecondsAt(const juce::ValueTree& identity, double part) const
{
    auto* wave = findAudioPart(identity);
    return wave ? mappingOf(*wave, audioFileSeconds(identity)).warpOfPart(part) : 0.0;
}

void ProjectSession::writeWarp(te::WaveAudioClip& wave, const std::vector<audioQuantise::Marker>& markers)
{
    auto& history = edit->getUndoManager();
    const auto original = originalReference(wave);
    const auto file = projectPackage::resolve(mediaRoot(), original);
    const auto length = file.existsAsFile() ? te::AudioFile(*engine, file).getLength() : 0.0;
    const auto kept = audioQuantise::normalised(markers, length);
    auto warp = wave.state.getChildWithName(warpType);
    if (warp.isValid()) wave.state.removeChild(warp, &history);
    if (!kept.empty())
    {
        juce::ValueTree fresh(warpType);
        fresh.setProperty(originalId, original, nullptr).setProperty(markersId, true, nullptr);
        for (const auto& m : kept)
        {
            juce::ValueTree child(markerType);
            child.setProperty(secondsId, m.source, nullptr).setProperty(warpId, m.warp, nullptr);
            if (m.kind != audioQuantise::MarkerKind::own) child.setProperty(kindId, static_cast<int>(m.kind), nullptr);
            fresh.appendChild(child, nullptr);
        }
        wave.state.appendChild(fresh, &history);
    }
    // Only the markers are history; the source follows them (syncWarp), once the copy exists.
    if (!wave.state.hasProperty(fromId) || wave.state[playingId].toString() != wave.state[te::IDs::source].toString())
    {
        wave.state.setProperty(fromId, original, nullptr);
        wave.state.setProperty(playingId, wave.state[te::IDs::source], nullptr);
    }
    syncWarp(wave);
}

std::uint64_t ProjectSession::editGeneration() const
{
    JUCE_ASSERT_MESSAGE_THREAD
    if (stateGeneration.watch(edit->state)) warpCache.clear();
    return stateGeneration.value.load();
}

ProjectSession::WarpCache& ProjectSession::warpCacheFor(const te::WaveAudioClip& wave) const
{
    const auto generation = editGeneration();
    auto& cache = warpCache[wave.itemID.toString()];
    if (cache.generation == generation) return cache;
    cache.generation = generation;
    cache.synced = false;
    cache.markers = markersOf(wave);
    cache.plan = stretchPlanOf(wave);
    const auto original = originalReference(wave);
    // An ARA part's plugin warps nothing and stretches itself; a plain part plays a copy once it has markers or
    // an edge stretch (D75).
    const auto inAra = wave.isUsingARA() || wave.state.hasProperty("composerAraDormant");
    const auto copy = !inAra && (!cache.plan.markers.empty() || std::abs(cache.plan.ratio - 1.0) > 1.0e-6 || !cache.plan.pitch.empty());
    cache.expected = copy ? projectPackage::reference(warpedName(original, audioQuantise::stretchKey(original, cache.plan))) : original;
    return cache;
}

juce::String ProjectSession::expectedWarpReference(const te::WaveAudioClip& wave) const { return warpCacheFor(wave).expected; }

void ProjectSession::syncWarp(te::WaveAudioClip& wave)
{
    if (!edit || warpRendersHeld) return;
    const auto current = wave.state[te::IDs::source].toString();
    if (!wave.state.hasProperty(fromId))
    {
        // D75: a part stretched before it ever played a copy starts following its plan now.
        if (expectedWarpReference(wave) == current) return;
        wave.state.setProperty(fromId, current, nullptr);
        wave.state.setProperty(playingId, current, nullptr);
    }
    if (wave.state[playingId].toString() != current)
    {
        // Someone else set the source (relink, ARA render, undo): a file of ours keeps the original, any other
        // file is the part's original from now on. Not an undo step: derived bookkeeping.
        if (!isWarpCopyName(current.fromLastOccurrenceOf("/", false, false))) wave.state.setProperty(fromId, current, nullptr);
        wave.state.setProperty(playingId, current, nullptr);
        warpCache.erase(wave.itemID.toString());
    }
    const auto original = originalReference(wave);
    const auto expected = expectedWarpReference(wave);
    const auto target = projectPackage::resolve(mediaRoot(), expected);
    if (expected == current && target.existsAsFile()) return;
    if (target.existsAsFile())
    {
        // Tracktion cached a file it once saw missing as invalid: refresh it, then play it now.
        engine->getAudioFileManager().forceFileUpdate(te::AudioFile(*engine, target));
        const auto position = wave.getPosition();
        wave.state.setProperty(te::IDs::source, expected, nullptr);
        wave.state.setProperty(playingId, expected, nullptr);
        wave.sourceMediaChanged();
        wave.setPosition(position);
        mediaPresence.clear();
        edit->restartPlayback();
        return;
    }
    const auto source = projectPackage::resolve(mediaRoot(), original);
    if (!source.existsAsFile() || !target.getParentDirectory().createDirectory()) return;
    if (!quantiseJobs) quantiseJobs.reset(new AudioQuantiseJobs(*this));
    const auto plan = warpCacheFor(wave).plan;
    // D75: Rhythmic keeps the part's attacks: it waits for their first detection (the copy playing now plays on).
    if (plan.mode == stretch::Mode::rhythmic && !wave.state.hasProperty(detectedId))
    {
        if (quantiseJobs->detections.count(wave.itemID.toString()) == 0)
            quantiseJobs->detect(wave.itemID.toString(), source, wave.getIsReversed());
        return;
    }
    // Rendered from the copy playing now when its plan is known: only the changed stretch is computed (the
    // renderer uses it only for the same ratio, mode and attacks).
    audioQuantise::Base base;
    if (current == original) base.file = source;
    else if (const auto known = renderedWarps.find(current); known != renderedWarps.end())
    {
        base = known->second;
        base.file = projectPackage::resolve(mediaRoot(), current);
    }
    renderedWarps[expected] = { {}, plan.markers, plan.ratio, plan.mode, plan.attacks, plan.pitch };
    quantiseJobs->render(expected, source, target, plan, base);
}

audioQuantise::Plan ProjectSession::stretchPlanOf(const te::WaveAudioClip& wave) const
{
    audioQuantise::Plan plan;
    plan.markers = markersOf(wave); // the pulling markers: the copy is rendered through these only
    plan.ratio = stretchRatioOf(wave);
    plan.mode = effectiveStretchMode(wave.state);
    // Open point 3: a Slice gap closed on a Tape part never retunes the piece.
    const auto warp = wave.state.getChildWithName(warpType);
    if (plan.mode == stretch::Mode::tape && warp.isValid() && static_cast<bool>(warp.getProperty(gapWarpId, false)))
        plan.mode = stretch::Mode::polyphonic;
    if (plan.mode == stretch::Mode::rhythmic)
        for (const auto& t : transientsOfState(wave.state, false)) plan.attacks.push_back(t.seconds);
    plan.pitch = pitchCurveOf(wave); // D78
    return plan;
}

void ProjectSession::ensureWarpRendered(const te::WaveAudioClip& wave) const
{
    // Once per change of the edit: a view asks on every paint.
    auto& cache = warpCacheFor(wave);
    if (cache.synced || warpRendersHeld) return;
    cache.synced = true;
    const_cast<ProjectSession&>(*this).syncWarp(const_cast<te::WaveAudioClip&>(wave));
}

void ProjectSession::removeUnusedWarpCopies()
{
    // Called once the document is saved: a copy the saved edit does not name (a preview moved on, Reset warp, a
    // marker moved since) is deleted. Undo and redo may name one again: it is rendered again, as on reopen, while
    // the copy playing now (or the original) keeps playing. Renders in flight keep their targets.
    if (!edit) return;
    const auto audio = mediaRoot().getChildFile(projectPackage::audioFolder);
    if (!audio.isDirectory()) return;
    std::vector<juce::File> warpFiles;
    for (const auto& entry : juce::RangedDirectoryIterator(audio, false, "*", juce::File::findFiles, juce::File::FollowSymlinks::no))
        if (isWarpCopyName(entry.getFile().getFileName())) warpFiles.push_back(entry.getFile());
    if (warpFiles.empty())
    {
        mediaPresence.clear();
        return;
    }
    std::set<juce::String> kept;
    collectWarpStrings(edit->state, kept);
    for (auto* track : te::getAudioTracks(*edit))
        for (auto* clip : track->getClips())
            if (auto* wave = dynamic_cast<te::WaveAudioClip*>(clip)) kept.insert(expectedWarpReference(*wave));
    if (quantiseJobs)
        for (const auto& [reference, job] : quantiseJobs->renders)
            kept.insert(projectPackage::reference(job->hidden.getFileName())), kept.insert(reference);
    for (const auto& file : warpFiles)
    {
        const auto reference = projectPackage::reference(file.getFileName());
        if (kept.count(reference) > 0) continue;
        if (file.deleteFile()) renderedWarps.erase(reference);
    }
    mediaPresence.clear();
}

void ProjectSession::resumeWarpRenders()
{
    if (!edit) return;
    for (auto* track : te::getAudioTracks(*edit))
        for (auto* clip : track->getClips())
            if (auto* wave = dynamic_cast<te::WaveAudioClip*>(clip)) syncWarp(*wave);
}

juce::Result ProjectSession::setWarpMarkers(const juce::ValueTree& identity, const std::vector<audioQuantise::Marker>& markers, const juce::String& undoName)
{
    auto* wave = findAudioPart(identity);
    if (!wave) return juce::Result::fail("Only audio parts can be warped.");
    if (auto refusal = audioQuantiseRefusal({ identity }); refusal.isNotEmpty()) return juce::Result::fail(refusal);
    edit->getUndoManager().beginNewTransaction(undoName);
    writeWarp(*wave, markers);
    modified = true;
    return juce::Result::ok();
}

void ProjectSession::holdWarpRenders(bool held)
{
    warpRendersHeld = held;
    if (!held) resumeWarpRenders();
}

std::vector<audioQuantise::Marker> ProjectSession::audioMarkers(const juce::ValueTree& identity) const
{
    std::vector<audioQuantise::Marker> result;
    auto* wave = findAudioPart(identity);
    if (!wave) return result;
    const auto length = audioFileSeconds(identity);
    const auto map = audioQuantise::normalised(markersOf(*wave), length);
    for (const auto& t : transients(identity)) result.push_back({ t.seconds, audioQuantise::warpOf(map, length, t.seconds) });
    return result;
}

juce::Result ProjectSession::moveWarpMarker(const juce::ValueTree& identity, double source, double warp, audioQuantise::MarkerKind kind)
{
    auto* wave = findAudioPart(identity);
    if (!wave) return juce::Result::fail("Only audio parts can be warped.");
    if (auto refusal = audioQuantiseRefusal({ identity }); refusal.isNotEmpty()) return juce::Result::fail(refusal);
    const auto length = audioFileSeconds(identity);
    const auto mapping = mappingOf(*wave, length);
    // The pulling markers with this one placed, the part's edges pinned where they play now (a first marker
    // stretches only inside the part); then the inactive ones that still fit, so they pull again later.
    const auto pulling = markersOf(*wave);
    std::vector<audioQuantise::Marker> list;
    for (const auto& m : pulling) if (std::abs(m.source - source) >= sameTransient) list.push_back(m);
    if (std::none_of(list.begin(), list.end(), [](const audioQuantise::Marker& m) { return m.kind == audioQuantise::MarkerKind::edge; }))
    {
        const auto span = wave->getPosition().getLength().inSeconds();
        list.push_back({ mapping.sourceOfPart(0), mapping.warpOfPart(0), audioQuantise::MarkerKind::edge });
        list.push_back({ mapping.sourceOfPart(span), mapping.warpOfPart(span), audioQuantise::MarkerKind::edge });
    }
    list.push_back({ source, warp, kind });
    list = audioQuantise::normalised(list, length);
    if (std::none_of(list.begin(), list.end(), [source](const audioQuantise::Marker& m) { return std::abs(m.source - source) < sameTransient; }))
        return juce::Result::fail("A marker stays between its neighbours.");
    for (const auto& m : storedMarkersOf(*wave))
        if (std::find(pulling.begin(), pulling.end(), m) == pulling.end() && std::abs(m.source - source) >= sameTransient)
        {
            auto with = list;
            with.push_back(m);
            if (const auto kept = audioQuantise::normalised(with, length); kept.size() == list.size() + 1) list = kept;
        }
    edit->getUndoManager().beginNewTransaction("Move warp marker");
    writeWarp(*wave, list);
    modified = true;
    return juce::Result::ok();
}

juce::Result ProjectSession::removeWarpMarkers(const juce::ValueTree& identity, const std::vector<double>& sources)
{
    auto* wave = findAudioPart(identity);
    if (!wave) return juce::Result::fail("Only audio parts can be warped.");
    std::vector<audioQuantise::Marker> left;
    for (const auto& m : storedMarkersOf(*wave))
        if (m.kind == audioQuantise::MarkerKind::edge
            || std::none_of(sources.begin(), sources.end(), [&m](double s) { return std::abs(m.source - s) < sameTransient; }))
            left.push_back(m);
    edit->getUndoManager().beginNewTransaction("Delete warp markers");
    writeWarp(*wave, left.size() > 2 || std::any_of(left.begin(), left.end(), [](const audioQuantise::Marker& m) { return m.kind != audioQuantise::MarkerKind::edge; })
                         ? left : std::vector<audioQuantise::Marker> {});
    modified = true;
    return juce::Result::ok();
}

void ProjectSession::adoptEarlierWarp(const juce::ValueTree& identity)
{
    auto* wave = findAudioPart(identity);
    if (!wave) return;
    auto warp = wave->state.getChildWithName(warpType);
    if (!warp.isValid() || warp.hasProperty(markersId)) return;
    // Written before markers were the transients: its edges become edges, every other marker gets its transient
    // (hand-placed), so the part plays exactly as before. Once, without undo (a format change, not an edit).
    const auto length = audioFileSeconds(identity);
    const auto mapping = mappingOf(*wave, length);
    const auto span = wave->getPosition().getLength().inSeconds();
    const auto active = transientsOfState(wave->state, false);
    auto list = wave->state.getOrCreateChildWithName(transientsType, nullptr);
    for (auto child : warp)
    {
        if (!child.hasType(markerType)) continue;
        const double source = child[secondsId];
        if (std::abs(source - mapping.sourceOfPart(0)) < sameTransient || std::abs(source - mapping.sourceOfPart(span)) < sameTransient)
            child.setProperty(kindId, static_cast<int>(audioQuantise::MarkerKind::edge), nullptr);
        else if (!isActive(active, source))
        {
            juce::ValueTree hand(transientType);
            hand.setProperty(secondsId, source, nullptr).setProperty(handId, true, nullptr);
            list.appendChild(hand, nullptr);
        }
    }
    warp.setProperty(markersId, true, nullptr);
}

bool ProjectSession::canResetWarp(const std::vector<juce::ValueTree>& identities) const
{
    if (!edit || isRecording()) return false;
    return std::any_of(identities.begin(), identities.end(), [this](const juce::ValueTree& identity) { return isWarped(identity); });
}

juce::Result ProjectSession::resetWarp(const std::vector<juce::ValueTree>& identities)
{
    if (!canResetWarp(identities)) return juce::Result::fail("No warped audio part is selected.");
    edit->getUndoManager().beginNewTransaction("Reset warp");
    for (const auto& identity : identities)
        if (auto* wave = findAudioPart(identity); wave && isWarped(identity)) writeWarp(*wave, {});
    modified = true;
    return juce::Result::ok();
}

//==============================================================================
juce::String ProjectSession::audioQuantiseRefusal(const std::vector<juce::ValueTree>& identities) const
{
    if (!edit) return "No composition is open.";
    if (isRecording()) return "Stop recording before quantizing audio.";
    if (identities.empty()) return "Select an audio part to quantize.";
    for (const auto& identity : identities)
    {
        auto* wave = findAudioPart(identity);
        if (!wave) return "Only audio parts can be quantized as audio.";
        if (wave->isUsingARA()) return "Render the part's ARA edits to audio first.";
        if (mediaMissing(originalReference(*wave))) return "A missing audio part cannot be quantized; relink it first.";
    }
    return {};
}

bool ProjectSession::lengthenByWarp(te::WaveAudioClip& piece, double ratio)
{
    if (piece.getIsReversed()) return false;
    const auto file = projectPackage::resolve(mediaRoot(), originalReference(piece));
    const auto length = file.existsAsFile() ? te::AudioFile(*engine, file).getLength() : 0.0;
    const auto mapping = mappingOf(piece, length);
    const auto span = piece.getPosition().getLength().inSeconds();
    const auto wa = mapping.warpOfPart(0), wb = mapping.warpOfPart(span);
    const auto end = wa + (wb - wa) * ratio;
    if (end > length - audioQuantise::minimumGap || wb <= wa) return false;
    std::vector<audioQuantise::Marker> markers;
    for (const auto& m : mapping.markers)
    {
        if (m.warp < wa - audioQuantise::minimumGap) markers.push_back(m);
        else if (m.warp > wa + audioQuantise::minimumGap && m.warp < wb - audioQuantise::minimumGap) markers.push_back({ m.source, wa + (m.warp - wa) * ratio });
    }
    markers.push_back({ mapping.sourceOfPart(0), wa, audioQuantise::MarkerKind::edge });
    markers.push_back({ mapping.sourceOfPart(span), end, audioQuantise::MarkerKind::edge });
    const auto position = piece.getPosition();
    writeWarp(piece, markers);
    if (auto warp = piece.state.getChildWithName(warpType); warp.isValid()) warp.setProperty(gapWarpId, true, &edit->getUndoManager());
    piece.setPosition({ { position.getStart(), position.getStart() + te::TimeDuration::fromSeconds(span * ratio) }, position.getOffset() });
    syncWarp(piece);
    return true;
}

juce::Result ProjectSession::writeAudioQuantise(const AudioQuantiseRequest& request, int& moved)
{
    moved = 0;
    std::vector<juce::ValueTree> guides;
    for (const auto& part : request.parts) if (isGuidePart(part)) guides.push_back(part);
    if (!guides.empty()) return writeQuantiseGroup(request, request.parts, guides, moved);
    // No guide: each part follows its own transients (not phase-coherent).
    juce::Result failure = juce::Result::ok();
    bool any = false;
    for (const auto& part : request.parts)
    {
        int count = 0;
        const auto result = writeQuantiseGroup(request, { part }, { part }, count);
        if (result.failed()) failure = result; else any = true;
        moved += count;
    }
    return any ? juce::Result::ok() : failure;
}

juce::Result ProjectSession::writeQuantiseGroup(const AudioQuantiseRequest& request, const std::vector<juce::ValueTree>& group,
                                                const std::vector<juce::ValueTree>& guides, int& moved)
{
    moved = 0;
    // The guides' markers on the timeline, merged: closer than 20 ms they are the same hit. Warp starts again from
    // the original positions (the markers' sources unwarped); Slice cuts where they play now.
    std::vector<double> found;
    for (const auto& guide : guides)
    {
        auto* lead = findAudioPart(guide);
        if (!lead) continue;
        const auto leadStart = lead->getPosition().getStart().inSeconds(), leadLength = lead->getPosition().getLength().inSeconds();
        auto mapping = mappingOf(*lead, audioFileSeconds(guide));
        if (!request.slice) mapping.markers.clear();
        for (const auto& t : transients(guide))
        {
            const auto p = mapping.partOfSource(t.seconds);
            if (p > edgeMargin && p < leadLength - edgeMargin) found.push_back(leadStart + p);
        }
    }
    std::sort(found.begin(), found.end());
    std::vector<double> attacks;
    for (const auto a : found)
        if (attacks.empty() || a - attacks.back() >= audioQuantise::sameHit) attacks.push_back(a);
    if (attacks.empty()) return juce::Result::fail("Find or add markers first.");
    // D102's quantize on the attacks' beats; the length mode is irrelevant here.
    std::vector<midifn::Note> notes;
    std::vector<double> floors;
    for (const auto a : attacks)
    {
        notes.push_back({ edit->tempoSequence.toBeats(te::TimePosition::fromSeconds(a)).inBeats(), midifn::tick, 60, 80 });
        floors.push_back(-std::numeric_limits<double>::max());
    }
    auto settings = request.settings;
    settings.length = midifn::LengthMode::keep;
    const auto quantized = midifn::quantize(timeSignatures(), settings, notes, floors);
    std::vector<double> targets;
    for (size_t i = 0; i < attacks.size(); ++i)
    {
        // Slice at markers cuts without moving.
        targets.push_back(request.move ? edit->tempoSequence.toTime(te::BeatPosition::fromBeats(quantized[i].start)).inSeconds() : attacks[i]);
        if (std::abs(targets.back() - attacks[i]) > 1.0e-6) ++moved;
    }
    if (!request.move) moved = static_cast<int>(attacks.size());

    if (!request.slice)
    {
        // Every marker of the group from its original position, replacing the earlier quantize and hand drags; a
        // part that follows the guides gets guided markers at their hits.
        for (const auto& identity : group)
        {
            auto* wave = findAudioPart(identity);
            const auto length = audioFileSeconds(identity);
            auto mapping = mappingOf(*wave, length);
            mapping.markers.clear();
            const auto kind = std::find(guides.begin(), guides.end(), identity) != guides.end() ? audioQuantise::MarkerKind::own : audioQuantise::MarkerKind::guided;
            const auto start = wave->getPosition().getStart().inSeconds(), span = wave->getPosition().getLength().inSeconds();
            std::vector<audioQuantise::Marker> fresh;
            for (size_t i = 0; i < attacks.size() && moved > 0; ++i)
            {
                const auto a = attacks[i] - start, t = targets[i] - start;
                if (a <= edgeMargin || a >= span - edgeMargin || t <= edgeMargin || t >= span - edgeMargin) continue;
                fresh.push_back({ mapping.sourceOfPart(a), mapping.warpOfPart(t), kind });
            }
            if (fresh.empty()) { if (isWarped(identity)) writeWarp(*wave, {}); continue; }
            fresh.push_back({ mapping.sourceOfPart(0), mapping.warpOfPart(0), audioQuantise::MarkerKind::edge });
            fresh.push_back({ mapping.sourceOfPart(span), mapping.warpOfPart(span), audioQuantise::MarkerKind::edge });
            writeWarp(*wave, fresh);
        }
        return juce::Result::ok();
    }
    if (moved == 0) return juce::Result::ok();

    // Slice: every part is cut at the same moments and its pieces move by the guide's amounts.
    std::vector<te::WaveAudioClip*> stretched;
    for (const auto& identity : group)
    {
        auto* wave = findAudioPart(identity);
        const auto start = wave->getPosition().getStart().inSeconds(), end = wave->getPosition().getEnd().inSeconds();
        const auto headroom = maximumStretch / stretchRatioOf(*wave);
        const auto plan = audioQuantise::slicePlan(start, end, attacks, targets, request.crossfade, headroom);
        if (plan.size() < 2) continue;
        std::vector<te::WaveAudioClip*> pieces { wave };
        for (size_t i = 1; i < plan.size(); ++i)
        {
            auto* right = dynamic_cast<te::WaveAudioClip*>(wave->getClipTrack()->splitClip(*pieces.back(), te::TimePosition::fromSeconds(plan[i].from)));
            if (!right) return juce::Result::fail("Could not split the part.");
            pieces.push_back(right);
        }
        for (size_t i = 0; i < plan.size(); ++i)
        {
            auto* piece = pieces[i];
            const auto& p = plan[i];
            const auto natural = p.to - p.from, placed = p.from + p.shift;
            const auto offset = piece->getPosition().getOffset();
            piece->setPosition({ { te::TimePosition::fromSeconds(placed), te::TimePosition::fromSeconds(placed + natural) }, offset });
            if (p.length > natural * (1 + 1.0e-6))
            {
                // Our own warp lengthens the piece exactly (its attack keeps its samples); D71's stretch is the
                // fallback for a reversed piece or one too long for its file.
                if (!lengthenByWarp(*piece, p.length / natural))
                {
                    stretchAudioClip(*piece, p.length / natural, false);
                    stretched.push_back(piece);
                }
            }
            else if (p.length < natural * (1 - 1.0e-6))
                piece->setPosition({ { te::TimePosition::fromSeconds(placed), te::TimePosition::fromSeconds(placed + p.length) }, offset });
        }
        // Each later piece reaches back over the previous one by the crossfade, before its attack.
        for (size_t i = 1; i < plan.size(); ++i)
        {
            auto* piece = pieces[i];
            const auto position = piece->getPosition();
            const auto lead = std::min(plan[i].lead, position.getOffset().inSeconds());
            if (lead <= 1.0e-6) continue;
            piece->setPosition({ { position.getStart() - te::TimeDuration::fromSeconds(lead), position.getEnd() },
                                 position.getOffset() - te::TimeDuration::fromSeconds(lead) });
        }
    }
    reconcileCrossfades();
    for (auto* wave : stretched) prepareStretched(*wave);
    restoreSelection();
    return juce::Result::ok();
}

juce::Result ProjectSession::runAudioQuantise(const AudioQuantiseRequest& request, int& moved)
{
    if (const auto refused = refuseAudioTakes(request.parts); refused.failed()) return refused; // D76
    moved = 0;
    if (auto refusal = audioQuantiseRefusal(request.parts); refusal.isNotEmpty()) return juce::Result::fail(refusal);
    cancelAudioQuantisePreview();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Quantize audio");
    auto result = writeAudioQuantise(request, moved);
    history.beginNewTransaction();
    if (moved > 0) modified = true;
    return result;
}

juce::Result ProjectSession::sliceAtMarkers(const std::vector<juce::ValueTree>& parts, double crossfade, int& cuts)
{
    if (const auto refused = refuseAudioTakes(parts); refused.failed()) return refused; // D76
    cuts = 0;
    if (auto refusal = audioQuantiseRefusal(parts); refusal.isNotEmpty()) return juce::Result::fail(refusal);
    cancelAudioQuantisePreview();
    AudioQuantiseRequest request;
    request.parts = parts;
    request.slice = true;
    request.move = false;
    request.crossfade = crossfade;
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Slice at markers");
    auto result = writeAudioQuantise(request, cuts);
    history.beginNewTransaction();
    if (cuts > 0) modified = true;
    return result;
}

bool ProjectSession::audioPreviewIsCurrent() const
{
    if (!audioPreviewState || !edit) return false;
    const auto& history = edit->getUndoManager();
    if (!audioPreviewState->written) return history.getUndoDescriptions().size() == audioPreviewState->depth;
    return history.getUndoDescriptions().size() == audioPreviewState->depth && history.getUndoDescription() == "Quantize audio";
}

juce::Result ProjectSession::previewAudioQuantise(const AudioQuantiseRequest& request, int& moved)
{
    if (const auto refused = refuseAudioTakes(request.parts); refused.failed()) return refused; // D76
    moved = 0;
    if (auto refusal = audioQuantiseRefusal(request.parts); refusal.isNotEmpty()) { cancelAudioQuantisePreview(); return juce::Result::fail(refusal); }
    if (audioPreviewState && !audioPreviewIsCurrent()) audioPreviewState.reset();
    auto& history = edit->getUndoManager();
    if (!audioPreviewState)
    {
        AudioPreviewState state;
        state.inhibitor = std::make_unique<te::Edit::UndoTransactionInhibitor>(*edit);
        state.depth = history.getUndoDescriptions().size();
        audioPreviewState = std::move(state);
    }
    else if (audioPreviewState->written)
    {
        history.undoCurrentTransactionOnly();
        audioPreviewState->depth = history.getUndoDescriptions().size();
        audioPreviewState->written = false;
    }
    history.beginNewTransaction("Quantize audio");
    auto result = writeAudioQuantise(request, moved);
    if (history.getNumActionsInCurrentTransaction() > 0)
    {
        audioPreviewState->written = true;
        audioPreviewState->depth = history.getUndoDescriptions().size();
        modified = true;
    }
    return result;
}

void ProjectSession::applyAudioQuantisePreview()
{
    if (!audioPreviewState) return;
    audioPreviewState.reset();
    if (edit) edit->getUndoManager().beginNewTransaction();
}

bool ProjectSession::cancelAudioQuantisePreview()
{
    if (!audioPreviewState) return false;
    const bool undo = audioPreviewState->written && audioPreviewIsCurrent();
    audioPreviewState.reset();
    if (!undo || !edit) return false;
    edit->getUndoManager().undoCurrentTransactionOnly();
    return true;
}
}
