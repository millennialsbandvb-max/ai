#pragma once

#include "../Engine/AudioEngine.h"

namespace thinkin::StemsIO
{
    // Adds one audio track per file. Files that carry a Broadcast WAV time
    // stamp keep their positions relative to each other (the earliest lands on
    // atBeat); files without one start at atBeat.
    int importAudioFiles (Project& project, AudioFileCache& cache, const juce::Array<juce::File>& files,
                          double atBeat, juce::StringArray& log);

    // Imports everything in a folder made by Logic's "Export All Tracks as Audio
    // Files" plus "Export Selection as MIDI File": audio files become audio
    // tracks, .mid files become instrument tracks and set the tempo.
    int importFolder (Project& project, AudioFileCache& cache, const juce::File& folder, juce::StringArray& log);

    struct ExportOptions
    {
        int bitDepth = 24;
        bool includeMidiFile = true;      // also write the instrument tracks as one MIDI file
        bool includeInfoFile = true;      // a text file with tempo, signature and key
        bool skipEmptyTracks = true;
        juce::String onlyTrackId;         // Export Track as Audio File: just this track
    };

    // Renders every track from bar 1 to the end of the project into its own
    // WAV file, all the same length, ready to drag into Logic at bar 1.
    bool exportStems (Project& project, AudioEngine& engine, const juce::File& folder, const ExportOptions& options,
                      juce::StringArray& log, std::function<bool (double)> progress = {});

    // Renders the whole mix into one stereo WAV file.
    bool bounceMix (Project& project, AudioEngine& engine, const juce::File& file, int bitDepth,
                    juce::String& error, std::function<bool (double)> progress = {});

    bool isAudioFile (const juce::File& f);
    bool isMidiFile (const juce::File& f);
}
