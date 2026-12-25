# D138 — Release update notice

Extends [D125](D125-About-And-Licenses.md) and [D17](D17-Commands-And-Shortcuts.md).

Status: spec and UI proposal approved by Arcy 2026-12-20; implemented and accepted by the composer on macOS 2026-12-24. [Evidence](../Evidence/D138-Release-Update-Notice.md).

## Purpose

When a newer GitHub release of Clef is published, the composer sees a quiet in-app badge with a direct link to the release page on GitHub and a dismiss control, without interrupting playback or startup.

## User decisions (interview 2026-12-20)

- Automatic background check once on app startup (non-blocking), plus a manual **Check for Updates…** command in the `Window` menu (next to *About Clef*) and the shared command registry.
- No Settings toggle.
- Visual notice: a compact pill/badge in the window status row with the release link and a dismiss button.
- Source: public GitHub Releases API for `alearcy/Clef` (`/releases/latest`, ignoring drafts and pre-releases), comparing the release tag against the compiled `CLEF_VERSION`.
- Errors (offline, rate limit, malformed response, timeout): silent on automatic startup check; clear notice dialog on manual check.

## Version check and network behaviour

- Endpoint: `https://api.github.com/repos/alearcy/Clef/releases/latest` (GET, `Accept: application/vnd.github+json`, `User-Agent: Clef/<CLEF_VERSION>`, short timeout such as 5 s).
- Fallback URL: `https://github.com/alearcy/Clef/releases`.
- Parsing:
  - Ignore responses where `draft == true` or `prerelease == true`.
  - Parse semantic version numbers from `tag_name` (stripping a leading `v`/`V` and any `-...`/`+...` suffix for numeric comparison; major.minor.patch, defaulting missing patch to 0).
  - An update is available strictly when `remote > current` (`CLEF_VERSION`).
  - Target URL is `html_url` from the release JSON when it is a valid `https://github.com/` URL, otherwise the fallback releases URL.
- Threading and lifecycle:
  - Always runs off the message thread and never touches the audio thread.
  - Shared at application level (`ProjectTabs` / app-wide service) so opening additional project tabs does not trigger duplicate network requests, and dismissing the badge applies to every open tab in the session.
  - Automatic check is triggered only from interactive app launch (`App.cpp`), never when unit/GUI tests construct `MainComponent` directly.
  - If a manual check is triggered while a check is already in flight, it coalesces into the in-flight request rather than spawning duplicate requests.

## UI proposal

- **Location**: bottom status row (`statusHeight` 24), right-aligned immediately to the left of `mcpIndicator` (or `assistantButton` when `mcpIndicator` is hidden), taking space from `projectOverview` only while visible. Hidden when no update is available, when dismissed, or if the window is too narrow to keep a usable overview.
- **Component**: a compact `ReleaseUpdateBadge` pill/badge (height 22, corner radius `metrics::radius`) using kit colour roles only:
  - Background: `palette::field` under an 18 % `palette::accent` tint (28 % on hover), 1 px outline in `palette::accent`, and the translucent light of [D147](D147-Translucent-Light.md).
  - Left: 6 px `palette::accent` status dot + clickable label `"Update vX.Y.Z"` in `style::font(11.0f)` (`palette::text`) with tooltip `"Clef vX.Y.Z is available — open GitHub Releases"`. Clicking opens the release URL in the default browser.
  - Right: compact `×` dismiss button (`Icon::close`, `palette::secondary`, `palette::text` on hover, tooltip `"Dismiss update notice"`). Clicking hides the badge for the remainder of the session across all open tabs.
- **Manual check dialog** (`composer::style::Dialog`):
  - Update available: heading `"Update available"`, message `"Clef vX.Y.Z is available (you have v<current>)."` with primary **Open Releases** button and **Close** (also un-dismisses and shows the status-row badge).
  - Up to date: heading `"Clef is up to date"`, message `"You are running Clef v<current>, the latest release."` with **Close**.
  - Failure: heading `"Could not check for updates"`, concise reason, **Open Releases** button (fallback link) and **Close**.

## Commands

Registered in the shared command registry (Actions / keyboard shortcuts, Commands search, assignable keystroke, live binding in menus and tooltips):
- **Check for Updates…** (`Window` category, placed in the `Window` menu right after *About Clef* and *Licenses*).

## Acceptance

- Unit tests cover semantic version parsing and comparison (`v0.1.2 > 0.1.1`, `0.2.0 > 0.1.9`, equal versions, older remote, `v`-prefixed tags, invalid tags), JSON parsing (valid release, draft ignored, prerelease ignored, missing/non-GitHub `html_url` falling back to the releases page, malformed JSON), and dismiss/re-show state transitions without network access.
- Real-component GUI snapshot / layout test verifies the status-row badge renders cleanly in Composer Dark, Light and Grey without overlapping `projectOverview`, `mcpIndicator`, or `assistantButton`, and disappears on dismiss.
- Manual verification on macOS: launching Clef with a newer release available (or simulated response) shows the pill, clicking opens the GitHub releases URL in the browser, clicking `×` dismisses it, and `Window › Check for Updates…` reports the current status cleanly.
