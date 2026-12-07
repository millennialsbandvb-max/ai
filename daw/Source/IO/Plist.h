#pragma once

#include <juce_core/juce_core.h>

namespace thinkin::Plist
{
    // Reads an Apple property list (XML or binary "bplist00") into a juce::var:
    // dictionaries become objects, arrays become arrays, data becomes base64 text.
    juce::var parse (const juce::File& file);
    juce::var parse (const juce::MemoryBlock& data);
}
