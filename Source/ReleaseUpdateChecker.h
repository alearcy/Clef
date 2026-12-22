#pragma once
#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>
#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <thread>
#include <utility>
#include <vector>

namespace composer::releaseUpdate
{
inline constexpr auto releasesPageUrl = "https://github.com/alearcy/composer-daw/releases";
inline constexpr auto latestReleaseApiUrl = "https://api.github.com/repos/alearcy/composer-daw/releases/latest";

struct Version
{
    int major = 0;
    int minor = 0;
    int patch = 0;
    bool valid = false;

    bool operator==(const Version& other) const
    {
        return valid == other.valid && major == other.major && minor == other.minor && patch == other.patch;
    }
    bool operator!=(const Version& other) const { return !(*this == other); }
    bool operator<(const Version& other) const
    {
        if (major != other.major) return major < other.major;
        if (minor != other.minor) return minor < other.minor;
        return patch < other.patch;
    }
    bool operator>(const Version& other) const { return other < *this; }
};

inline Version parseVersion(const juce::String& raw)
{
    auto text = raw.trim();
    if (text.startsWithIgnoreCase("v")) text = text.substring(1);
    const int dash = text.indexOfChar('-');
    if (dash >= 0) text = text.substring(0, dash);
    const int plus = text.indexOfChar('+');
    if (plus >= 0) text = text.substring(0, plus);
    if (text.isEmpty()) return {};

    juce::StringArray parts;
    parts.addTokens(text, ".", "");
    if (parts.size() < 2 || parts.size() > 3) return {};

    auto parsePart = [](const juce::String& token, int& out) -> bool
    {
        if (token.isEmpty() || !token.containsOnly("0123456789")) return false;
        const auto value = token.getLargeIntValue();
        if (value < 0 || value > 999999) return false;
        out = static_cast<int>(value);
        return true;
    };

    Version v;
    if (!parsePart(parts[0], v.major) || !parsePart(parts[1], v.minor)) return {};
    if (parts.size() == 3 && !parsePart(parts[2], v.patch)) return {};
    v.valid = true;
    return v;
}

inline juce::String formatVersion(const Version& v)
{
    return juce::String(v.major) + "." + juce::String(v.minor) + "." + juce::String(v.patch);
}

struct ReleaseInfo
{
    juce::String version;
    juce::String tag;
    juce::String url;

    bool isValid() const { return version.isNotEmpty() && tag.isNotEmpty() && url.isNotEmpty(); }
};

enum class CheckStatus { idle, checking, upToDate, updateAvailable, failed };

struct CheckOutcome
{
    CheckStatus status = CheckStatus::idle;
    juce::String currentVersion;
    std::optional<ReleaseInfo> release;
    juce::String error;
};

inline juce::String sanitiseReleaseUrl(const juce::String& candidate)
{
    const auto trimmed = candidate.trim();
    if (trimmed.startsWith("https://github.com/")) return trimmed;
    return releasesPageUrl;
}

inline CheckOutcome parseLatestReleaseJson(const juce::String& jsonText, const juce::String& currentVersion)
{
    CheckOutcome outcome;
    outcome.currentVersion = currentVersion.trim();

    juce::var parsed;
    const auto parseResult = juce::JSON::parse(jsonText, parsed);
    if (parseResult.failed() || !parsed.isObject())
    {
        outcome.status = CheckStatus::failed;
        outcome.error = "GitHub returned an unreadable release response.";
        return outcome;
    }

    auto* object = parsed.getDynamicObject();
    if (static_cast<bool>(object->getProperty("draft")) || static_cast<bool>(object->getProperty("prerelease")))
    {
        outcome.status = CheckStatus::upToDate;
        return outcome;
    }

    const auto tagName = object->getProperty("tag_name").toString().trim();
    const auto remote = parseVersion(tagName);
    if (!remote.valid)
    {
        outcome.status = CheckStatus::failed;
        outcome.error = "Could not read the version number from the latest GitHub release.";
        return outcome;
    }

    const auto current = parseVersion(outcome.currentVersion);
    if (!current.valid)
    {
        outcome.status = CheckStatus::failed;
        outcome.error = "Could not parse the current Clef version.";
        return outcome;
    }

    if (remote > current)
    {
        ReleaseInfo info;
        info.version = formatVersion(remote);
        info.tag = "v" + info.version;
        info.url = sanitiseReleaseUrl(object->getProperty("html_url").toString());
        outcome.status = CheckStatus::updateAvailable;
        outcome.release = std::move(info);
    }
    else
    {
        outcome.status = CheckStatus::upToDate;
    }
    return outcome;
}

inline CheckOutcome fetchLatestRelease(const juce::String& currentVersion,
                                       const juce::String& apiUrl = latestReleaseApiUrl,
                                       int timeoutMs = 5000)
{
    CheckOutcome outcome;
    outcome.currentVersion = currentVersion.trim();

    int statusCode = 0;
    const auto headers = "Accept: application/vnd.github+json\r\n"
                         "User-Agent: Clef/" + outcome.currentVersion + "\r\n";
    auto options = juce::URL::InputStreamOptions(juce::URL::ParameterHandling::inAddress)
                       .withConnectionTimeoutMs(timeoutMs)
                       .withExtraHeaders(headers)
                       .withStatusCode(&statusCode)
                       .withNumRedirectsToFollow(5);

    auto stream = juce::URL(apiUrl).createInputStream(options);
    if (stream == nullptr)
    {
        outcome.status = CheckStatus::failed;
        outcome.error = "Could not reach GitHub. Check your internet connection and try again.";
        return outcome;
    }

    if (statusCode == 404)
    {
        outcome.status = CheckStatus::upToDate;
        return outcome;
    }
    if (statusCode == 403 || statusCode == 429)
    {
        outcome.status = CheckStatus::failed;
        outcome.error = "GitHub temporarily limited update checks. Try again later or open Releases directly.";
        return outcome;
    }
    if (statusCode < 200 || statusCode >= 300)
    {
        outcome.status = CheckStatus::failed;
        outcome.error = "GitHub returned HTTP " + juce::String(statusCode) + ".";
        return outcome;
    }

    constexpr int maxBytes = 256 * 1024;
    juce::MemoryBlock buffer;
    char chunk[4096];
    while (!stream->isExhausted() && static_cast<int>(buffer.getSize()) < maxBytes)
    {
        const int read = stream->read(chunk, sizeof(chunk));
        if (read <= 0) break;
        buffer.append(chunk, static_cast<size_t>(read));
    }

    const auto body = juce::String::fromUTF8(static_cast<const char*>(buffer.getData()),
                                             static_cast<int>(buffer.getSize()));
    return parseLatestReleaseJson(body, outcome.currentVersion);
}

inline juce::String defaultAppVersion()
{
#ifdef CLEF_VERSION
    return CLEF_VERSION;
#else
    if (auto* app = juce::JUCEApplicationBase::getInstance())
        if (const auto v = app->getApplicationVersion().trim(); v.isNotEmpty())
            return v;
    return "0.1.4";
#endif
}

// D138: app-wide release update check service shared across all project tabs.
// Network calls run off the message thread and never touch the audio thread.
class ReleaseUpdateService final : public std::enable_shared_from_this<ReleaseUpdateService>
{
public:
    using Fetcher = std::function<CheckOutcome(const juce::String& currentVersion)>;

    explicit ReleaseUpdateService(juce::String appVersion = defaultAppVersion(), Fetcher customFetcher = {})
        : version(std::move(appVersion)),
          fetcher(customFetcher ? std::move(customFetcher)
                                : Fetcher([](const juce::String& v) { return fetchLatestRelease(v); }))
    {}

    const juce::String& currentVersion() const { return version; }
    bool isChecking() const { return inFlight; }
    const CheckOutcome& lastOutcome() const { return latest; }

    bool hasVisibleUpdate() const
    {
        return latest.status == CheckStatus::updateAvailable && latest.release.has_value() && !dismissed;
    }

    std::optional<ReleaseInfo> visibleUpdate() const
    {
        if (!hasVisibleUpdate()) return std::nullopt;
        return latest.release;
    }

    int addListener(std::function<void()> callback)
    {
        const int id = nextListenerId++;
        listeners.emplace_back(id, std::move(callback));
        return id;
    }

    void removeListener(int id)
    {
        listeners.erase(std::remove_if(listeners.begin(), listeners.end(),
                                       [id](const auto& entry) { return entry.first == id; }),
                        listeners.end());
    }

    void dismiss()
    {
        if (dismissed) return;
        dismissed = true;
        notifyListeners();
    }

    void checkAsync(bool manual, std::function<void(const CheckOutcome&)> onManualComplete = {})
    {
        if (manual && onManualComplete) pendingManualCallbacks.push_back(std::move(onManualComplete));
        if (inFlight) return;
        inFlight = true;

        std::weak_ptr<ReleaseUpdateService> weakSelf = shared_from_this();
        auto fn = fetcher;
        auto current = version;
        std::thread([weakSelf, fn = std::move(fn), current = std::move(current)]()
        {
            auto outcome = fn(current);
            juce::MessageManager::callAsync([weakSelf, outcome = std::move(outcome)]() mutable
            {
                if (auto self = weakSelf.lock()) self->finishCheck(std::move(outcome));
            });
        }).detach();
    }

    // For synchronous/deterministic tests (unit and GUI snapshot checks without network access).
    void applyOutcome(CheckOutcome outcome, bool manual = false)
    {
        inFlight = false;
        const bool wasUpdate = latest.status == CheckStatus::updateAvailable && latest.release.has_value();
        const juce::String previousTag = wasUpdate ? latest.release->tag : juce::String();
        latest = std::move(outcome);
        if (latest.status == CheckStatus::updateAvailable && latest.release.has_value())
        {
            if (manual || latest.release->tag != previousTag) dismissed = false;
        }
        notifyListeners();
    }

private:
    void finishCheck(CheckOutcome outcome)
    {
        const bool manual = !pendingManualCallbacks.empty();
        auto callbacks = std::move(pendingManualCallbacks);
        pendingManualCallbacks.clear();
        applyOutcome(outcome, manual);
        for (auto& cb : callbacks)
            if (cb) cb(outcome);
    }

    void notifyListeners()
    {
        auto snapshot = listeners;
        for (auto& entry : snapshot)
            if (entry.second) entry.second();
    }

    juce::String version;
    Fetcher fetcher;
    CheckOutcome latest;
    bool dismissed = false;
    bool inFlight = false;
    int nextListenerId = 1;
    std::vector<std::pair<int, std::function<void()>>> listeners;
    std::vector<std::function<void(const CheckOutcome&)>> pendingManualCallbacks;
};
}
