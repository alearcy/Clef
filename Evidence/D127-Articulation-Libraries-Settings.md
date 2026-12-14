# D127 evidence

- 2026-12-14: interview with Arcy (replace rows with a yes/no question, a Settings UI to import and edit maps in a form, node uses the loaded libraries, errors as dialogs). Mockup revision 1 approved the same day.
- 2026-12-14: `ArticulationLibrariesTests` and `ArticulationFormTests` built and run on Linux x86_64 against JUCE 7ff644f (juce_core only), outside the project CMake: both print "passed". `ArticulationMapTests` still passes.
- 2026-12-14: `Source/ArticulationLibrariesPage.h` and `Source/SettingsPanel.h` pass `clang++ -fsyntax-only -Wall -Wextra` against JUCE and the style kit. `MainComponent*.cpp`, `MainCommands.cpp` and `Tests/ChromeAndToolsChecks.h` changes are not compiled yet (they need Tracktion and macOS).
- Open: macOS build, the D96 settings checks (category list now ends with Articulation Libraries), GUI use by the composer, CI.
