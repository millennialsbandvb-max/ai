#pragma once

#include "../Model/Project.h"

namespace thinkin::MidiIO
{
    struct ImportedTrack
    {
        juce::String name;
        std::vector<MidiNote> notes;   // start positions in beats from the start of the file
    };

    struct ImportedFile
    {
        double bpm = 0.0;              // 0 if the file has no tempo
        int timeSigNumerator = 0, timeSigDenominator = 0;
        juce::String key;
        std::vector<ImportedTrack> tracks;
        std::vector<Marker> markers;
        bool ok = false;
    };

    ImportedFile read (const juce::File& file);

    // Adds one instrument track per MIDI track. With applyTempo, the file's
    // tempo, time signature, key and markers replace the project's.
    // Returns the number of tracks added.
    int import (Project& project, const juce::File& file, double atBeat, bool applyTempo, juce::StringArray& log);

    // Writes a Standard MIDI File (type 1, 960 ticks per quarter): a conductor
    // track with tempo, time signature, key and markers, then one track per
    // instrument track. Logic reads track names, notes, tempo and markers.
    bool write (const Project& project, const juce::File& file, juce::String& error);

    // "C major" -> sharps/flats count and minor flag, for the key signature event.
    bool parseKey (const juce::String& key, int& sharpsOrFlats, bool& minor);
    juce::String keyName (int sharpsOrFlats, bool minor);
}
