#pragma once
#include <juce_core/juce_core.h>

/** Name of the DAW's open project ("" if it can't be found). Message thread. */
juce::String getHostSessionName();

/** Bundle id of the DAW app itself, even when the plug-in runs in a helper
 *  process (e.g. Bitwig's plug-in host): its windows are what "DAW" records. */
juce::String getDawBundleId();
