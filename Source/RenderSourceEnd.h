#pragma once
#include <atomic>

// F12: the end of the export range while a mix or stem file renders. Also included by the build-local Tracktion
// playback TU (cmake/TracktionMidiSafety.cmake), which reads it while building a render graph. Never in the document.
namespace composer::renderSourceEnd
{
inline std::atomic<double> seconds { -1.0 }; // edit time; negative = sources play to the end of the render

struct Scope
{
    explicit Scope(double end) { seconds = end; }
    ~Scope() { seconds = -1.0; }
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;
};
}
