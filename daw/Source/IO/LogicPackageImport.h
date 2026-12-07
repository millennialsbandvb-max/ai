#pragma once

#include "../Engine/AudioFileCache.h"
#include "../Model/Project.h"

namespace thinkin::LogicPackageImport
{
    // EXPERIMENTAL. Logic's .logicx format is private and undocumented. This
    // reads only what can be read reliably:
    //   - tempo, time signature, key and sample rate from MetaData.plist
    //   - the audio files stored in the package (Media/Audio Files), grouped
    //     into tracks by Logic's "Track Name#01.wav" naming, and placed by their
    //     Broadcast WAV record time stamp where present.
    // MIDI regions, edits, plugins and the mix live in the binary ProjectData
    // file, which is not read. Use Logic's export functions for those.
    struct Result
    {
        bool ok = false;
        int tracksAdded = 0;
        int filesFound = 0;
        juce::StringArray log;
    };

    bool looksLikeLogicPackage (const juce::File& f);
    Result import (Project& project, AudioFileCache& cache, const juce::File& package);
}
