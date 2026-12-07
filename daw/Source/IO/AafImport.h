#pragma once

#include "../Engine/AudioFileCache.h"
#include "../Model/Project.h"

namespace cadence::AafImport
{
    // True when this build includes AAF support.
    bool isAvailable();

    // Reads an AAF file (as exported by Logic, Pro Tools, Premiere, Resolve...)
    // and adds its audio tracks, clips, clip gain, fades, track volume and pan,
    // and markers. Embedded audio is extracted into the project's Audio Files
    // folder; external audio is looked up next to the AAF file.
    int import (Project& project, AudioFileCache& cache, const juce::File& aafFile, juce::StringArray& log,
                juce::String& error);
}
