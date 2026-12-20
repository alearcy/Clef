# Clef

A macOS digital audio workstation for film, neo-classical and orchestral composers. It puts MIDI, arrangement,
chords and a convenient piano roll first, then audio. Clef has no built-in instruments or effects: it hosts the
plugins you already own (VST3 and Audio Units).

Built with C++, [JUCE](https://juce.com) and [Tracktion Engine](https://github.com/Tracktion/tracktion_engine).
Free software under the [AGPL-3.0](LICENSE.md). Version 0.1.2, macOS on Apple silicon.

![The arrangement: tracks, tempo, markers and chord lanes, automation and the mixer strip](UI/Library/snapshots/window-d121-sequencer.png)

## What it does

- **Arrangement.** MIDI, audio and hybrid tracks, folders, parts you can split, glue, slip and stretch, a
  tempo track with ramps, markers, loop and punch ranges, and arrangement blocks with a playlist.
- **Piano roll.** Draw, paint, shape and step-input notes, a scale overlay, velocity and controller lanes, MIDI
  functions (quantise, transpose and more) and articulation lanes for orchestral libraries.
- **Chords.** A chord lane with scale changes, chords written to a track as notes, inversion lock and play-via.
- **Score.** A notation lane under the piano roll, MusicXML export, and a printed score and parts through PDF.
- **Mixer and racks.** Channel strips, sends, buses, sidechain, plugin delay compensation, freeze and bounce, and
  FX racks with macros and snapshots.
- **Automation.** Lanes per parameter with read, touch, latch and write modes, and a Shape tool.
- **Audio.** Recording, editing, stretching, and ARA2 support so Melodyne and other ARA plugins can edit a part.
- **Render.** Stems and mixdowns in several formats.
- **Everything is a command.** Every action is in the command palette and has a keystroke you can reassign.

| | |
| --- | --- |
| ![Piano roll with the score lane](UI/Library/snapshots/window-d121-editor.png) | ![FX racks](UI/Library/snapshots/fx-rack.png) |
| ![Mixer](UI/Library/snapshots/mixer.png) | ![Score lane](UI/Library/snapshots/score-lane.png) |

## Download

Get the latest `Clef-vX.Y.Z-macOS-arm64.dmg` from the [Releases](https://github.com/alearcy/Clef/releases) page,
open it and drag **Clef** onto **Applications**.

Until the builds are notarised by Apple, macOS says the app "could not be verified" and blocks it. This is Gatekeeper
checking for an Apple Developer ID, not a sign of malware: the source is in this repository and the release is built
by GitHub Actions from it. To open it anyway, either go to **System Settings › Privacy & Security**, scroll down and
press **Open Anyway** next to Clef, or run `xattr -dr com.apple.quarantine /Applications/Clef.app` once.

## Build from source

You need macOS, Xcode command line tools, CMake 3.22 or newer and git.

```sh
sh cmake/fetch-dependencies.sh      # fetches the pinned dependencies into .dependencies/
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
  -DJUCE_SOURCE_DIR="$PWD/.dependencies/tracktion_engine/modules/juce" \
  -DTRACKTION_ENGINE_SOURCE_DIR="$PWD/.dependencies/tracktion_engine" \
  -DARA_SDK_DIR="$PWD/.dependencies/ARA_SDK"
cmake --build build --target ClefApp --parallel
```

The app is `Clef.app` under `build/`. Run the tests with `ctest --test-dir build --output-on-failure`.

## Project layout

- `Source/`: the application.
- `UI/Library/`: the UI design library, and `UI/ComposerStyleKit/`, the code that implements it.
- `Specs/`: one specification per feature; `TASKS.md` is the plan.
- `Tests/`: automated checks, run by CI on macOS (`.github/workflows/ci.yml`).

## Licence

Clef is licensed under the GNU Affero General Public License v3 or later. See [LICENSE.md](LICENSE.md), and
**Window › Licenses** in the app for the licences of the libraries it is built from.
