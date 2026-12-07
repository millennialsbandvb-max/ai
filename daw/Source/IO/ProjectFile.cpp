#include "ProjectFile.h"

namespace thinkin::ProjectFile
{

static juce::File uniqueFileIn (const juce::File& folder, const juce::String& fileName)
{
    auto f = folder.getChildFile (fileName);
    for (int n = 2; f.exists(); ++n)
        f = folder.getChildFile (juce::File (fileName).getFileNameWithoutExtension() + " " + juce::String (n)
                                 + juce::File (fileName).getFileExtension());
    return f;
}

bool save (Project& project, const juce::File& file, bool copyAudio, juce::String& error)
{
    const auto folder = file.getParentDirectory();
    if (! folder.createDirectory())
    {
        error = "Could not create the folder " + folder.getFullPathName();
        return false;
    }

    const auto oldAudioFolder = project.getAudioFilesFolder();
    project.projectFile = file;
    project.name = file.getFileNameWithoutExtension();

    if (copyAudio)
    {
        const auto audioFolder = project.getAudioFilesFolder();
        std::map<juce::String, juce::File> copied;
        for (auto& t : project.tracks)
        {
            for (auto& r : t->regions)
            {
                if (r.kind != Region::Kind::audio || r.audioFile == juce::File() || r.audioFile.isAChildOf (folder))
                    continue;
                const auto key = r.audioFile.getFullPathName();
                if (auto it = copied.find (key); it != copied.end())
                {
                    r.audioFile = it->second;
                    continue;
                }
                if (! r.audioFile.existsAsFile())
                    continue;
                audioFolder.createDirectory();
                // Files recorded before the first save were kept in a temp folder; move those.
                auto dest = uniqueFileIn (audioFolder, r.audioFile.getFileName());
                const bool ok = r.audioFile.isAChildOf (oldAudioFolder) ? r.audioFile.moveFileTo (dest)
                                                                       : r.audioFile.copyFileTo (dest);
                if (ok)
                {
                    copied[key] = dest;
                    r.audioFile = dest;
                }
            }
        }
    }

    auto* root = new juce::DynamicObject();
    root->setProperty ("format", "thinkin-project");
    root->setProperty ("version", 1);
    root->setProperty ("name", project.name);
    root->setProperty ("bpm", project.bpm);
    root->setProperty ("timeSignature", juce::Array<juce::var> { project.timeSigNumerator, project.timeSigDenominator });
    root->setProperty ("key", project.key);
    root->setProperty ("sampleRate", project.sampleRate);
    root->setProperty ("cycleStart", project.cycleStartBeat);
    root->setProperty ("cycleEnd", project.cycleEndBeat);
    root->setProperty ("cycle", project.cycleEnabled);
    root->setProperty ("masterVolume", project.masterVolumeDb);
    root->setProperty ("clickOutput", project.clickOutput.label());
    juce::Array<juce::var> outputStrips;
    for (auto& [label, strip] : project.outputStrips)
    {
        auto* so = new juce::DynamicObject();
        so->setProperty ("output", label);
        so->setProperty ("volume", strip.volumeDb);
        so->setProperty ("balance", strip.balance);
        so->setProperty ("mute", strip.mute);
        outputStrips.add (juce::var (so));
    }
    root->setProperty ("outputStrips", outputStrips);
    juce::Array<juce::var> markers;
    for (auto& m : project.markers)
    {
        auto* mo = new juce::DynamicObject();
        mo->setProperty ("beat", m.beat);
        mo->setProperty ("name", m.name);
        markers.add (juce::var (mo));
    }
    root->setProperty ("markers", markers);
    const auto arrangement = project.arrangementToVar (true);
    root->setProperty ("tracks", arrangement["tracks"]);
    root->setProperty ("auxes", arrangement["auxes"]);
    root->setProperty ("patchStrips", arrangement["patchStrips"]);
    root->setProperty ("concert", arrangement["concert"]);
    root->setProperty ("stereoOutToSecond", project.stereoOutToSecond);

    const auto json = juce::JSON::toString (juce::var (root), false);
    juce::TemporaryFile temp (file);
    if (! temp.getFile().replaceWithText (json) || ! temp.overwriteTargetFileWithTemporary())
    {
        error = "Could not write " + file.getFullPathName();
        return false;
    }
    project.setClean();
    return true;
}

bool load (Project& project, const juce::File& file, juce::String& error)
{
    const auto v = juce::JSON::parse (file.loadFileAsString());
    if (const auto tag = v["format"].toString(); tag != "thinkin-project" && tag != "cadence-project")
    {
        error = file.getFileName() + " is not a thinkin project.";
        return false;
    }

    project.clear();
    project.projectFile = file;
    project.name = v["name"].toString().isNotEmpty() ? v["name"].toString() : file.getFileNameWithoutExtension();
    project.bpm = juce::jlimit (5.0, 990.0, (double) v.getProperty ("bpm", 120.0));
    if (auto* ts = v["timeSignature"].getArray(); ts != nullptr && ts->size() == 2)
    {
        project.timeSigNumerator = juce::jlimit (1, 32, (int) ts->getReference (0));
        project.timeSigDenominator = juce::jlimit (1, 32, (int) ts->getReference (1));
    }
    project.key = v.getProperty ("key", "C major").toString();
    project.sampleRate = (double) v.getProperty ("sampleRate", 48000.0);
    project.cycleStartBeat = (double) v["cycleStart"];
    project.cycleEndBeat = (double) v.getProperty ("cycleEnd", 16.0);
    project.cycleEnabled = (bool) v["cycle"];
    project.masterVolumeDb = (float) (double) v["masterVolume"];
    project.clickOutput = OutputRoute::fromLabel (v["clickOutput"].toString());
    project.stereoOutToSecond = (bool) v["stereoOutToSecond"];
    if (auto* strips = v["outputStrips"].getArray())
        for (auto& so : *strips)
        {
            const auto route = OutputRoute::fromLabel (so["output"].toString());
            if (! route.hasStrip())
                continue;
            auto& strip = project.outputStrip (route);
            strip.volumeDb = (float) (double) so["volume"];
            strip.balance = (float) (double) so["balance"];
            strip.mute = (bool) so["mute"];
            strip.pushToLive();
        }
    if (auto* markers = v["markers"].getArray())
        for (auto& m : *markers)
            project.markers.push_back ({ (double) m["beat"], m["name"].toString() });

    auto* tracksHolder = new juce::DynamicObject();
    tracksHolder->setProperty ("tracks", v["tracks"]);
    tracksHolder->setProperty ("auxes", v["auxes"]);
    tracksHolder->setProperty ("patchStrips", v["patchStrips"]);
    tracksHolder->setProperty ("concert", v["concert"]);
    project.arrangementFromVar (juce::var (tracksHolder), file.getParentDirectory());
    project.setClean();
    return true;
}

} // namespace thinkin::ProjectFile
