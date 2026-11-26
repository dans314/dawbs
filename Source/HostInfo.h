#pragma once
#include <juce_core/juce_core.h>

/** Name of the DAW's open project ("" if it can't be found). Message thread. */
juce::String getHostSessionName();
