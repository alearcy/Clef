#include "ReleaseUpdateChecker.h"
#include "ReleaseUpdateBadge.h"
#include <iostream>

namespace
{
int failures = 0;

void expect(bool condition, const char* message)
{
    if (!condition)
    {
        std::cerr << "FAIL: " << message << "\n";
        ++failures;
    }
}

void testVersionParsingAndComparison()
{
    using namespace composer::releaseUpdate;
    const auto v011 = parseVersion("0.1.1");
    const auto v012 = parseVersion("v0.1.2");
    const auto v020 = parseVersion("V0.2");
    const auto v100 = parseVersion("v1.0.0-rc.1+build42");

    expect(v011.valid && v011.major == 0 && v011.minor == 1 && v011.patch == 1, "parse 0.1.1");
    expect(v012.valid && v012.major == 0 && v012.minor == 1 && v012.patch == 2, "parse v0.1.2");
    expect(v020.valid && v020.major == 0 && v020.minor == 2 && v020.patch == 0, "parse V0.2");
    expect(v100.valid && v100.major == 1 && v100.minor == 0 && v100.patch == 0, "parse v1.0.0-rc.1+build42");

    expect(v012 > v011, "0.1.2 > 0.1.1");
    expect(v020 > v012, "0.2.0 > 0.1.2");
    expect(v100 > v020, "1.0.0 > 0.2.0");
    expect(!(v011 > v011), "equal versions are not greater");
    expect(!(v011 > v012), "older version is not greater");

    expect(!parseVersion("").valid, "empty version invalid");
    expect(!parseVersion("abc").valid, "non-numeric version invalid");
    expect(!parseVersion("1").valid, "single component invalid");
    expect(!parseVersion("1.2.3.4").valid, "four components invalid");
    expect(!parseVersion("-1.0.0").valid, "negative component invalid");
}

void testJsonParsing()
{
    using namespace composer::releaseUpdate;

    // Newer release with valid GitHub URL
    {
        const juce::String json = R"({
            "tag_name": "v0.2.0",
            "html_url": "https://github.com/alearcy/Clef/releases/tag/v0.2.0",
            "draft": false,
            "prerelease": false
        })";
        const auto outcome = parseLatestReleaseJson(json, "0.1.1");
        expect(outcome.status == CheckStatus::updateAvailable, "newer release detected");
        expect(outcome.release.has_value(), "release info present");
        expect(outcome.release->tag == "v0.2.0", "tag normalized");
        expect(outcome.release->version == "0.2.0", "version normalized");
        expect(outcome.release->url == "https://github.com/alearcy/Clef/releases/tag/v0.2.0", "github html_url preserved");
    }

    // Newer release with missing/untrusted html_url falls back to releases page
    {
        const juce::String json = R"({
            "tag_name": "0.2.1",
            "html_url": "https://evil.example/download",
            "draft": false,
            "prerelease": false
        })";
        const auto outcome = parseLatestReleaseJson(json, "0.1.1");
        expect(outcome.status == CheckStatus::updateAvailable, "newer release without v prefix detected");
        expect(outcome.release.has_value() && outcome.release->url == releasesPageUrl, "non-github url falls back to releases page");
    }

    // Draft ignored
    {
        const juce::String json = R"({
            "tag_name": "v0.9.0",
            "html_url": "https://github.com/alearcy/Clef/releases/tag/v0.9.0",
            "draft": true,
            "prerelease": false
        })";
        const auto outcome = parseLatestReleaseJson(json, "0.1.1");
        expect(outcome.status == CheckStatus::upToDate && !outcome.release.has_value(), "draft release ignored");
    }

    // Prerelease ignored
    {
        const juce::String json = R"({
            "tag_name": "v0.9.0-beta.1",
            "html_url": "https://github.com/alearcy/Clef/releases/tag/v0.9.0-beta.1",
            "draft": false,
            "prerelease": true
        })";
        const auto outcome = parseLatestReleaseJson(json, "0.1.1");
        expect(outcome.status == CheckStatus::upToDate && !outcome.release.has_value(), "prerelease ignored");
    }

    // Equal and older releases
    {
        const juce::String sameJson = R"({"tag_name":"v0.1.1","draft":false,"prerelease":false})";
        const juce::String olderJson = R"({"tag_name":"v0.1.0","draft":false,"prerelease":false})";
        expect(parseLatestReleaseJson(sameJson, "0.1.1").status == CheckStatus::upToDate, "same version is up to date");
        expect(parseLatestReleaseJson(olderJson, "0.1.1").status == CheckStatus::upToDate, "older version is up to date");
    }

    // Malformed JSON and invalid tag
    {
        expect(parseLatestReleaseJson("not json", "0.1.1").status == CheckStatus::failed, "malformed json fails");
        expect(parseLatestReleaseJson(R"({"tag_name":"nightly"})", "0.1.1").status == CheckStatus::failed, "non-semver tag fails");
    }
}

void testServiceStateAndDismiss()
{
    using namespace composer::releaseUpdate;
    auto service = std::make_shared<ReleaseUpdateService>("0.1.1");
    int notifications = 0;
    const int id = service->addListener([&] { ++notifications; });

    expect(!service->hasVisibleUpdate(), "initially no visible update");

    auto makeUpdate = [](const juce::String& version)
    {
        CheckOutcome out;
        out.status = CheckStatus::updateAvailable;
        out.currentVersion = "0.1.1";
        out.release = ReleaseInfo { version, "v" + version, releasesPageUrl };
        return out;
    };

    service->applyOutcome(makeUpdate("0.2.0"), false);
    expect(service->hasVisibleUpdate(), "update becomes visible");
    expect(service->visibleUpdate()->tag == "v0.2.0", "visible update tag matches");
    expect(notifications == 1, "listener notified on update");

    service->dismiss();
    expect(!service->hasVisibleUpdate(), "dismiss hides update");
    expect(notifications == 2, "listener notified on dismiss");

    // Repeated automatic check for same version keeps it dismissed
    service->applyOutcome(makeUpdate("0.2.0"), false);
    expect(!service->hasVisibleUpdate(), "auto re-check of same version stays dismissed");

    // Manual check re-shows the badge
    service->applyOutcome(makeUpdate("0.2.0"), true);
    expect(service->hasVisibleUpdate(), "manual re-check re-shows dismissed update");

    // Dismiss again, then a newer version arrives automatically -> shows again
    service->dismiss();
    expect(!service->hasVisibleUpdate(), "dismissed again");
    service->applyOutcome(makeUpdate("0.3.0"), false);
    expect(service->hasVisibleUpdate() && service->visibleUpdate()->tag == "v0.3.0", "newer version un-dismisses");

    service->removeListener(id);
}

void testBadgeMetrics()
{
    composer::ReleaseUpdateBadge badge;
    expect(badge.preferredWidth() == 0, "empty badge has zero width");
    badge.setReleaseTag("v0.2.0");
    expect(badge.releaseTag() == "v0.2.0", "badge stores release tag");
    expect(badge.preferredWidth() >= 80, "badge has reasonable preferred width");
    badge.setSize(badge.preferredWidth(), composer::ReleaseUpdateBadge::height);

    for (const auto theme : { composer::style::Theme::dark, composer::style::Theme::light, composer::style::Theme::grey })
    {
        composer::style::setTheme(theme);
        juce::Image img(juce::Image::ARGB, badge.getWidth(), badge.getHeight(), true);
        juce::Graphics g(img);
        badge.paint(g);
        // Verify the badge painted non-transparent pixels across its bounds.
        expect(img.getPixelAt(badge.getWidth() / 2, badge.getHeight() / 2).getAlpha() == 255, "badge paints opaque background");
    }
    // D147: the light runs while the notice shows, and stops under the pointer and when the notice goes.
    auto& light = badge.attentionLight();
    expect(!light.running(), "no light before the notice shows");
    badge.setVisible(true);
    expect(light.running(), "the light runs while the notice shows");
    const auto at = [&badge](juce::Point<float> p)
    {
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), p, {}, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                &badge, &badge, juce::Time(), p, juce::Time(), 1, false);
    };
    badge.mouseMove(at({ 30.0f, 11.0f }));
    expect(!light.running(), "the light stops under the pointer");
    badge.mouseExit(at({ -5.0f, 11.0f }));
    expect(light.running(), "the light comes back when the pointer leaves");
    badge.setVisible(false);
    expect(!light.running(), "no light once the notice is dismissed");
    composer::style::setTheme(composer::style::Theme::dark);
}
}

int main()
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    testVersionParsingAndComparison();
    testJsonParsing();
    testServiceStateAndDismiss();
    testBadgeMetrics();
    if (failures > 0)
    {
        std::cerr << failures << " test(s) failed\n";
        return 1;
    }
    std::cout << "ReleaseUpdateTests passed\n";
    return 0;
}
