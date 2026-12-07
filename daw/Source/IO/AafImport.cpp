#include "AafImport.h"

#if THINKIN_WITH_AAF
extern "C"
{
 #include <libaaf/AAFIface.h>
 #include <libaaf/AAFIEssenceFile.h>
 #include <libaaf/log.h>
 #include <libaaf/ProTools.h>
}
#endif

namespace thinkin::AafImport
{

#if ! THINKIN_WITH_AAF

bool isAvailable() { return false; }

int import (Project&, AudioFileCache&, const juce::File&, juce::StringArray&, juce::String& error)
{
    error = "This build of thinkin was made without AAF support.";
    return 0;
}

#else

bool isAvailable() { return true; }

namespace
{
double toSeconds (aafPosition_t value, const aafRational_t* editRate)
{
    if (editRate == nullptr || editRate->numerator == 0)
        return 0.0;
    return (double) value * (double) editRate->denominator / (double) editRate->numerator;
}

double rationalToDouble (const aafRational_t& r)
{
    return r.denominator == 0 ? 0.0 : (double) r.numerator / (double) r.denominator;
}

void logCallback (struct aafLog*, void*, int, int type, const char*, const char*, int, const char* msg, void* user)
{
    if (user == nullptr || msg == nullptr)
        return;
    if (type == VERB_ERROR || type == VERB_WARNING)
    {
        auto text = juce::String::fromUTF8 (msg).trim();
        if (text.isNotEmpty())
            static_cast<juce::StringArray*> (user)->addIfNotAlreadyThere ("AAF: " + text);
    }
}

// Turns "file:///C:/Media/a.wav" or "file://host/Media/a.wav" into a File.
juce::File fileFromAafPath (const char* uri, const juce::File& aafFile)
{
    auto s = juce::String::fromUTF8 (uri != nullptr ? uri : "");
    if (s.startsWithIgnoreCase ("file://"))
    {
        s = juce::URL::removeEscapeChars (s.substring (7));
        if (! s.startsWith ("/"))
            s = s.fromFirstOccurrenceOf ("/", true, false);    // drop the host part
#if JUCE_WINDOWS
        if (s.length() > 2 && s[0] == '/' && s[2] == ':')
            s = s.substring (1);
#endif
    }
    if (s.isEmpty())
        return aafFile.getSiblingFile ("missing.wav");
    if (juce::File::isAbsolutePath (s))
        return juce::File (s);
    return aafFile.getSiblingFile (s);
}

struct AafHandle
{
    AAF_Iface* aafi = nullptr;
    ~AafHandle() { if (aafi != nullptr) aafi_release (&aafi); }
};

// Joins several mono essence files into one interleaved file.
juce::File joinChannels (AudioFileCache& cache, const juce::Array<juce::File>& sources, const juce::File& dest)
{
    if (dest.existsAsFile())
        return dest;
    auto& formats = cache.getFormatManager();
    juce::OwnedArray<juce::AudioFormatReader> readers;
    for (auto& f : sources)
    {
        auto* r = formats.createReaderFor (f);
        if (r == nullptr)
            return {};
        readers.add (r);
    }
    const auto length = readers.getFirst()->lengthInSamples;
    const double rate = readers.getFirst()->sampleRate;
    auto stream = dest.createOutputStream();
    if (stream == nullptr)
        return {};
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (stream.get(), rate,
                                                                          (unsigned int) readers.size(), 24, {}, 0));
    if (writer == nullptr)
        return {};
    stream.release();

    constexpr int block = 65536;
    juce::AudioBuffer<float> buffer (readers.size(), block);
    for (juce::int64 pos = 0; pos < length; pos += block)
    {
        const int n = (int) juce::jmin<juce::int64> (block, length - pos);
        buffer.clear();
        for (int ch = 0; ch < readers.size(); ++ch)
        {
            float* dest1[1] = { buffer.getWritePointer (ch) };
            readers[ch]->read (dest1, 1, pos, n);
        }
        writer->writeFromAudioSampleBuffer (buffer, 0, n);
    }
    return dest;
}
} // namespace

int import (Project& project, AudioFileCache& cache, const juce::File& aafFile, juce::StringArray& log,
            juce::String& error)
{
    AafHandle h;
    h.aafi = aafi_alloc (nullptr);
    if (h.aafi == nullptr)
    {
        error = "Out of memory";
        return 0;
    }
    juce::StringArray libLog;
    aafi_set_debug (h.aafi, VERB_WARNING, 0, nullptr, logCallback, &libLog);
    aafi_set_option_int (h.aafi, "protools", PROTOOLS_ALL_OPT);
    aafi_set_option_str (h.aafi, "media_location", aafFile.getParentDirectory().getFullPathName().toRawUTF8());

    if (aafi_load_file (h.aafi, aafFile.getFullPathName().toRawUTF8()) != 0 || h.aafi->Audio == nullptr)
    {
        error = "Could not read " + aafFile.getFileName() + " as an AAF file.";
        if (! libLog.isEmpty())
            error << "\n" << libLog.joinIntoString ("\n");
        return 0;
    }
    auto* aafi = h.aafi;

    // Embedded audio is pulled out into the project's Audio Files folder.
    auto mediaFolder = project.getAudioFilesFolder().getChildFile (aafFile.getFileNameWithoutExtension() + " AAF");
    aafiAudioEssenceFile* ef = nullptr;
    int extracted = 0, missing = 0;
    AAFI_foreachAudioEssenceFile (aafi, ef)
    {
        if (ef->is_embedded)
        {
            mediaFolder.createDirectory();
            if (aafi_extractAudioEssenceFile (aafi, ef, AAFI_EXTRACT_WAV,
                                              mediaFolder.getFullPathName().toRawUTF8(), 0, 0, nullptr, nullptr) == 0)
                ++extracted;
        }
        else if (ef->usable_file_path == nullptr)
        {
            ++missing;
            log.add ("Missing audio file: " + juce::String::fromUTF8 (ef->original_file_path != nullptr ? ef->original_file_path : ef->name));
        }
    }
    if (extracted > 0)
        log.add ("Extracted " + juce::String (extracted) + " embedded audio file(s) to " + mediaFolder.getFullPathName());

    if (project.tracks.empty() && aafi->Audio->samplerate > 0)
        project.sampleRate = aafi->Audio->samplerate;

    std::map<juce::String, juce::File> joined;
    int addedTracks = 0, addedClips = 0;
    aafiAudioTrack* at = nullptr;
    AAFI_foreachAudioTrack (aafi, at)
    {
        auto name = at->name != nullptr ? juce::String::fromUTF8 (at->name) : juce::String();
        if (name.isEmpty())
            name = "AAF " + juce::String ((int) at->number);
        auto& track = project.addTrack (Track::Type::audio, name);
        track.stereoInput = at->format == AAFI_TRACK_FORMAT_STEREO;
        if (at->gain != nullptr && (at->gain->flags & AAFI_AUDIO_GAIN_CONSTANT) && at->gain->pts_cnt > 0)
            track.volumeDb = juce::Decibels::gainToDecibels ((float) rationalToDouble (at->gain->value[0]), -96.0f);
        if (at->pan != nullptr && (at->pan->flags & AAFI_AUDIO_GAIN_CONSTANT) && at->pan->pts_cnt > 0)
            track.pan = juce::jlimit (-1.0f, 1.0f, (float) (rationalToDouble (at->pan->value[0]) * 2.0 - 1.0));
        track.mute = at->mute != 0;
        track.solo = at->solo != 0;
        ++addedTracks;

        aafiTimelineItem* item = nullptr;
        AAFI_foreachTrackItem (at, item)
        {
            if (item->type != AAFI_AUDIO_CLIP)
                continue;
            auto* clip = aafi_timelineItemToAudioClip (item);
            if (clip == nullptr)
                continue;

            juce::Array<juce::File> sources;
            juce::String clipName;
            bool offline = false;
            aafiAudioEssencePointer* ep = nullptr;
            AAFI_foreachEssencePointer (clip->essencePointerList, ep)
            {
                auto* file = ep->essenceFile;
                if (file == nullptr)
                    continue;
                if (clipName.isEmpty() && file->unique_name != nullptr)
                    clipName = juce::String::fromUTF8 (file->unique_name);
                if (file->usable_file_path != nullptr)
                    sources.add (juce::File (juce::String::fromUTF8 (file->usable_file_path)));
                else
                {
                    // Keep the region where the file was, so the arrangement still shows; it plays
                    // once the file is put back at this path.
                    offline = true;
                    sources.add (fileFromAafPath (file->original_file_path, aafFile));
                }
            }
            if (sources.isEmpty())
                continue;

            juce::File audio = sources.getFirst();
            if (sources.size() > 1 && ! offline)
            {
                juce::String key;
                for (auto& s : sources)
                    key << s.getFullPathName() << "|";
                if (auto it = joined.find (key); it != joined.end())
                    audio = it->second;
                else
                {
                    mediaFolder.createDirectory();
                    auto dest = mediaFolder.getChildFile (sources.getFirst().getFileNameWithoutExtension()
                                                          + " (" + juce::String (sources.size()) + "ch).wav");
                    audio = joinChannels (cache, sources, dest);
                    joined[key] = audio;
                }
                if (audio == juce::File())
                    continue;
            }

            Region r;
            r.id = Project::newId();
            r.kind = Region::Kind::audio;
            r.name = clip->subClipName != nullptr ? juce::String::fromUTF8 (clip->subClipName)
                                                  : (clipName.isNotEmpty() ? juce::File (clipName).getFileNameWithoutExtension()
                                                                           : audio.getFileNameWithoutExtension());
            r.audioFile = audio;
            r.startBeat = project.secondsToBeats (toSeconds (clip->pos, at->edit_rate));
            r.lengthBeats = project.secondsToBeats (toSeconds (clip->len, at->edit_rate));
            r.sourceOffsetSeconds = toSeconds (clip->essence_offset, at->edit_rate);
            r.muted = clip->mute != 0;
            if (clip->gain != nullptr && (clip->gain->flags & AAFI_AUDIO_GAIN_CONSTANT) && clip->gain->pts_cnt > 0)
                r.gainDb = juce::Decibels::gainToDecibels ((float) rationalToDouble (clip->gain->value[0]), -96.0f);
            if (auto* fadeIn = aafi_getFadeIn (clip))
                r.fadeInSeconds = toSeconds (fadeIn->len, at->edit_rate);
            if (auto* fadeOut = aafi_getFadeOut (clip))
                r.fadeOutSeconds = toSeconds (fadeOut->len, at->edit_rate);
            if (offline)
                r.name << " (offline)";
            track.regions.push_back (r);
            ++addedClips;
        }
    }

    aafiMarker* marker = nullptr;
    AAFI_foreachMarker (aafi, marker)
    {
        const auto name = marker->name != nullptr ? juce::String::fromUTF8 (marker->name) : juce::String ("Marker");
        project.markers.push_back ({ project.secondsToBeats (toSeconds (marker->start, marker->edit_rate)), name });
    }

    log.add ("AAF " + aafFile.getFileName() + ": " + juce::String (addedTracks) + " track(s), "
             + juce::String (addedClips) + " region(s)"
             + (aafi->compositionName != nullptr ? ", composition \"" + juce::String::fromUTF8 (aafi->compositionName) + "\"" : juce::String()));
    if (missing > 0)
        log.add (juce::String (missing) + " audio file(s) referenced by the AAF were not found. Put them next to the AAF file and import again.");
    for (auto& l : libLog)
        log.add (l);
    return addedTracks;
}

#endif

} // namespace thinkin::AafImport
