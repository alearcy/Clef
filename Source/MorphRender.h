#pragma once
#include "ProjectSession.h"
#include "RenderSupport.h"

namespace composer
{
// D59.4: automated morphs in an offline render. The morph's node never plays: during playback followMorphs() reads
// its automation at the transport's position and moves the macros from the message thread. An offline render has no
// moving transport, so while this lives every macro an automated morph moves carries the curve the morph describes,
// and the render follows it block by block like any macro automation. Message thread; build it around the render.
class MorphRender
{
public:
    MorphRender(ProjectSession&, tracktion::Edit&, tracktion::TimeRange rendered);
    ~MorphRender();
    MorphRender(const MorphRender&) = delete;
    MorphRender& operator=(const MorphRender&) = delete;
    // Racks whose morph switches a node on or off within the range. A node's power is not a parameter a render can
    // follow: it keeps the state of the range's start.
    const juce::StringArray& powerSwitches() const { return switching; }
private:
    struct Written { tracktion::AutomatableParameter::Ptr parameter; tracktion::MacroParameter* macro; float base; bool attached; };
    tracktion::Edit& edit;
    std::vector<Written> written;
    renderSupport::StateRestore power;
    juce::StringArray switching;
};
}
