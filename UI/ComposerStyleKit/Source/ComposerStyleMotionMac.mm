// UI13: macOS Reduce Motion, read on each question so a change in System Settings applies at once.
#include "ComposerStyleMotion.h"
#import <AppKit/AppKit.h>

namespace composer::style::motion
{
bool reduceMotion()
{
    return [[NSWorkspace sharedWorkspace] accessibilityDisplayShouldReduceMotion];
}
}
