#include "LogicPackageImport.h"
#include "Plist.h"
#include "StemsIO.h"

namespace thinkin::LogicPackageImport
{

bool looksLikeLogicPackage (const juce::File& f)
{
    return f.isDirectory() && (f.hasFileExtension ("logicx") || f.getChildFile ("Alternatives").isDirectory());
}

static juce::File findAlternative (const juce::File& package)
{
    auto alternatives = package.getChildFile ("Alternatives");
    auto first = alternatives.getChildFile ("000");
    if (first.isDirectory())
        return first;
    auto dirs = alternatives.findChildFiles (juce::File::findDirectories, false);
    dirs.sort();
    return dirs.isEmpty() ? juce::File() : dirs.getFirst();
}

static juce::String keyFromMetadata (const juce::var& meta)
{
    const auto songKey = meta["SongKey"].toString().trim();
    if (songKey.isEmpty())
        return {};
    const auto gender = meta["SongGenderKey"].toString();
    const bool minor = gender.containsIgnoreCase ("minor");
    // Logic stores the tonic as a name ("C", "F#") in recent versions.
    if (songKey.containsOnly ("0123456789"))
    {
        static const char* names[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
        return juce::String (names[songKey.getIntValue() % 12]) + (minor ? " minor" : " major");
    }
    return songKey + (minor ? " minor" : " major");
}

Result import (Project& project, AudioFileCache& cache, const juce::File& package)
{
    Result result;
    if (! looksLikeLogicPackage (package))
    {
        result.log.add (package.getFileName() + " does not look like a Logic project package.");
        return result;
    }

    const auto alt = findAlternative (package);
    const auto meta = Plist::parse (alt.getChildFile ("MetaData.plist"));
    if (meta.isObject())
    {
        if (double bpm = (double) meta["BeatsPerMinute"]; bpm > 5.0 && bpm < 1000.0)
            project.bpm = bpm;
        if (int num = (int) meta["SongSignatureNumerator"]; num > 0)
            project.timeSigNumerator = num;
        if (int den = (int) meta["SongSignatureDenominator"]; den > 0)
            project.timeSigDenominator = den;
        if (double sr = (double) meta["SampleRate"]; sr > 0)
            project.sampleRate = sr;
        const auto key = keyFromMetadata (meta);
        if (key.isNotEmpty())
            project.key = key;
        result.log.add ("Read MetaData.plist: " + juce::String (project.bpm, 2) + " BPM, "
                        + juce::String (project.timeSigNumerator) + "/" + juce::String (project.timeSigDenominator)
                        + ", " + project.key + ", " + juce::String (project.sampleRate, 0) + " Hz");
        if ((int) meta["NumberOfTracks"] > 0)
            result.log.add ("Logic reports " + juce::String ((int) meta["NumberOfTracks"]) + " track(s) in the project.");
    }
    else
    {
        result.log.add ("MetaData.plist was not found or could not be read; tempo was left as it was.");
    }

    // ---- audio files listed in the metadata, else everything in Media/Audio Files
    juce::Array<juce::File> files;
    const juce::File searchRoots[] = { package.getChildFile ("Media"), package, package.getParentDirectory() };
    if (auto* list = meta["AudioFiles"].getArray())
    {
        for (auto& entry : *list)
        {
            const auto rel = entry.toString();
            for (auto& root : searchRoots)
            {
                auto f = juce::File::isAbsolutePath (rel) ? juce::File (rel) : root.getChildFile (rel);
                if (f.existsAsFile())
                {
                    files.addIfNotAlreadyThere (f);
                    break;
                }
            }
        }
    }
    if (files.isEmpty())
    {
        for (auto& dir : { package.getChildFile ("Media").getChildFile ("Audio Files"),
                           package.getParentDirectory().getChildFile ("Audio Files") })
            if (dir.isDirectory())
                for (auto& f : dir.findChildFiles (juce::File::findFiles, false))
                    if (StemsIO::isAudioFile (f))
                        files.addIfNotAlreadyThere (f);
    }
    files.sort();
    result.filesFound = files.size();

    // ---- group "Name#01.wav", "Name#02.wav" onto one track named "Name"
    std::map<juce::String, std::vector<juce::File>> groups;
    std::vector<juce::String> order;
    for (auto& f : files)
    {
        auto base = f.getFileNameWithoutExtension();
        auto trackName = base.containsChar ('#') ? base.upToLastOccurrenceOf ("#", false, false).trim() : base;
        if (trackName.isEmpty())
            trackName = base;
        if (groups.find (trackName) == groups.end())
            order.push_back (trackName);
        groups[trackName].push_back (f);
    }

    // Logic's default project start is 01:00:00:00, so record stamps are usually
    // an hour in. Stamps under an hour are taken as counted from bar 1.
    for (auto& trackName : order)
    {
        auto& track = project.addTrack (Track::Type::audio, trackName);
        for (auto& f : groups[trackName])
        {
            const auto info = cache.getInfo (f);
            if (! info.ok)
                continue;
            double startSeconds = 0.0;
            if (info.bwfTimeReference > 0 && info.sampleRate > 0)
            {
                startSeconds = (double) info.bwfTimeReference / info.sampleRate;
                if (startSeconds >= 3600.0)
                    startSeconds -= 3600.0;
            }
            Region r;
            r.id = Project::newId();
            r.kind = Region::Kind::audio;
            r.name = f.getFileNameWithoutExtension();
            r.audioFile = f;
            r.startBeat = project.secondsToBeats (startSeconds);
            r.lengthBeats = project.secondsToBeats (info.lengthSeconds());
            track.stereoInput = info.channels > 1;
            track.regions.push_back (r);
        }
        // Overlapping files on one track are usually takes; keep the newest audible.
        for (size_t i = 0; i < track.regions.size(); ++i)
            for (size_t j = i + 1; j < track.regions.size(); ++j)
                if (track.regions[j].startBeat < track.regions[i].endBeat()
                    && track.regions[i].startBeat < track.regions[j].endBeat())
                    track.regions[i].muted = true;
        ++result.tracksAdded;
    }

    result.log.add ("Found " + juce::String (files.size()) + " audio file(s) on " + juce::String (result.tracksAdded) + " track(s).");
    result.log.add ("Experimental: region positions come from file time stamps and may be off. MIDI, edits, "
                    "plugins and mixer settings are stored in Logic's private format and were not imported. "
                    "For a complete transfer, use File > Export > All Tracks as Audio Files and "
                    "Selection as MIDI File in Logic, then File > Import > Logic Export Folder here.");
    result.ok = true;
    return result;
}

} // namespace thinkin::LogicPackageImport
