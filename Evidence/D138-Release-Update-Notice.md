# Evidence — D138 Release update notice

## 2026-12-20 — Implementation and automated verification

### Commands run
- `cmake build-tracktion-matched` — passed (2.5 s).
- `cmake --build build-tracktion-matched --target ReleaseUpdateTests ClefApp -j8` — passed (`ReleaseUpdateTests` and `ClefApp` built cleanly).
- `ctest --test-dir build-tracktion-matched -R ReleaseUpdate --output-on-failure` — passed (`1/1 Test #9: ReleaseUpdate ... Passed 0.84 sec`).

### Covered by automated tests (`Tests/ReleaseUpdateTests.cpp`)
- Semver parsing (`0.1.1`, `v0.1.2`, `V0.2`, `v1.0.0-rc.1+build42`) and rejection of invalid strings.
- Version ordering (`0.1.2 > 0.1.1`, `0.2.0 > 0.1.2`, `1.0.0 > 0.2.0`, equal, older).
- GitHub `/releases/latest` JSON parsing: valid newer release, non-GitHub `html_url` fallback to `https://github.com/alearcy/composer-daw/releases`, draft ignored, prerelease ignored, equal/older treated as up to date, malformed JSON / non-semver tag failure.
- `ReleaseUpdateService` state transitions: listener notifications, session-wide dismiss, auto re-check keeping dismissed state, manual check re-showing dismissed version, newer version un-dismissing.
- `ReleaseUpdateBadge` sizing and rendering across Composer Dark, Composer Light and Composer Grey.

### Remaining manual verification
- Launch Clef on macOS with a newer release available on GitHub (or simulated response), verify the status-row badge appearance, browser open on click, dismiss on `×`, and `Window › Check for Updates…` dialog.
- CI green run on branch merge (`composer-fixes-2026-12-20`).

## 2026-12-24 — Repository address, real-window check and live query

- The repository is now `alearcy/Clef`; the app still asked for `composer-daw` and worked through GitHub's redirect only.
  It now asks for `Clef` directly.
- The real-window check the spec asks for was missing (only the badge alone was painted). `checkUpdateBadge` in
  `Tests/ChromeAndToolsChecks.h` covers place, size, dismiss and the space given back, in the three themes; snapshots looked at.
- `ctest -R "^ReleaseUpdate$"` and `ProjectSessionTests --render-commands` in `build-release`: passed.
- Live query with the app's own code: as 0.1.3 it finds v0.1.4 and its release page; as 0.1.4 it is up to date; an
  unreachable host gives the "Could not reach GitHub" message.
- Checked by the composer in the app the same day, on a trial copy built as 0.1.3 that found v0.1.4: "Funziona".
  The CI run listed above no longer applies: GitHub CI was removed on 2026-12-22.
