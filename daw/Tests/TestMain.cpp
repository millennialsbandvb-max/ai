// Command-line checks for the parts of thinkin that do not need a screen or an
// audio device: the model, undo, project files, MIDI, stems, AAF and the
// Logic package reader. Exit code 0 means every check passed.

#include "Engine/AudioEngine.h"
#include "Engine/SynthProcessor.h"
#include "IO/AafImport.h"
#include "IO/LogicPackageImport.h"
#include "IO/MidiIO.h"
#include "IO/Plist.h"
#include "IO/ProjectFile.h"
#include "IO/StemsIO.h"
#include "Dmx/DmxOutput.h"
#include "Video/VideoDecoder.h"
#include "Video/VideoEngine.h"
#include <iostream>
#include <thread>

using namespace thinkin;

static int failures = 0, checks = 0;

#define CHECK(cond) do { ++checks; if (! (cond)) { ++failures; std::cout << "  FAIL " << __FILE__ << ":" << __LINE__ << "  " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b, tol) do { ++checks; const double va = (a), vb = (b); if (std::abs (va - vb) > (tol)) { ++failures; \
    std::cout << "  FAIL " << __FILE__ << ":" << __LINE__ << "  " #a " = " << va << ", expected " << vb << "\n"; } } while (0)

static juce::File dataDir() { return juce::File (THINKIN_TEST_DATA_DIR); }

static juce::File writeSine (const juce::File& f, double seconds, double freq, double sr = 48000.0, int channels = 2)
{
    f.deleteFile();
    juce::WavAudioFormat wav;
    auto stream = f.createOutputStream();
    std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (stream.release(), sr, (unsigned) channels, 24, {}, 0));
    juce::AudioBuffer<float> b (channels, (int) (seconds * sr));
    for (int i = 0; i < b.getNumSamples(); ++i)
        for (int c = 0; c < channels; ++c)
            b.setSample (c, i, 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * freq * i / sr));
    w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    return f;
}

static float peakOf (const juce::File& f, double* lengthSeconds = nullptr, double* sampleRate = nullptr)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f));
    if (r == nullptr)
        return -1.0f;
    if (lengthSeconds) *lengthSeconds = r->lengthInSamples / r->sampleRate;
    if (sampleRate) *sampleRate = r->sampleRate;
    juce::AudioBuffer<float> b ((int) r->numChannels, (int) r->lengthInSamples);
    r->read (&b, 0, (int) r->lengthInSamples, 0, true, true);
    return b.getMagnitude (0, b.getNumSamples());
}

static void testModelAndUndo()
{
    std::cout << "Model and undo\n";
    Project p;
    CHECK (p.formatPosition (0.0) == "1 1 1   1");
    CHECK (p.formatPosition (4.0 + 1.0 + 0.25).startsWith ("2 2 2"));
    p.timeSigNumerator = 6; p.timeSigDenominator = 8;
    CHECK_NEAR (p.beatsPerBar(), 3.0, 1e-9);
    CHECK (p.formatPosition (3.0).startsWith ("2 1 1"));
    p.timeSigNumerator = 4; p.timeSigDenominator = 4;

    auto& a = p.addTrack (Track::Type::audio);
    CHECK (a.name == "Audio 1");
    p.beginEdit ("Add region");
    Region r; r.id = Project::newId(); r.kind = Region::Kind::audio; r.startBeat = 4; r.lengthBeats = 8;
    a.regions.push_back (r);
    p.changed();
    CHECK_NEAR (p.endBeat(), 12.0, 1e-9);
    CHECK (p.undo());
    CHECK (p.tracks.size() == 1 && p.tracks[0]->regions.empty());
    CHECK (p.redo());
    CHECK (p.tracks[0]->regions.size() == 1);

    // Deleting a track and undoing brings the same track object (and plugins) back.
    auto liveBefore = p.tracks[0]->live.get();
    p.beginEdit ("Delete track");
    p.removeTrack (p.tracks[0]->id);
    CHECK (p.tracks.empty());
    CHECK (p.undo());
    CHECK (p.tracks.size() == 1 && p.tracks[0]->live.get() == liveBefore);
}

static void testPlist()
{
    std::cout << "Property lists\n";
    for (auto name : { "xml.plist", "binary.plist" })
    {
        auto v = Plist::parse (dataDir().getChildFile (name));
        CHECK (v.isObject());
        CHECK ((int) v["Count"] == 3);
        CHECK_NEAR ((double) v["Ratio"], 0.5, 1e-9);
        CHECK ((bool) v["On"]);
        CHECK (v["List"].size() == 3 && v["List"][1].toString() == "two" && v["List"][2]["k"].toString() == "v");
        CHECK (v["Name"].toString().startsWith ("Test"));
    }
    auto b = Plist::parse (dataDir().getChildFile ("binary.plist"));
    CHECK (b["Name"].toString() == juce::String (juce::CharPointer_UTF8 ("Test \xc3\xbc" "n\xc3\xaf" "code")));
    CHECK ((juce::int64) b["Big"] == (juce::int64) 1 << 40);
}

static void testMidiRoundTrip (const juce::File& temp)
{
    std::cout << "MIDI file round trip\n";
    Project p;
    p.name = "Round Trip";
    p.bpm = 87.5;
    p.timeSigNumerator = 7; p.timeSigDenominator = 8;
    p.key = "E minor";
    p.markers.push_back ({ 8.0, "Chorus" });
    auto& t = p.addTrack (Track::Type::instrument, "Keys");
    Region r; r.id = Project::newId(); r.kind = Region::Kind::midi; r.startBeat = 2.0; r.lengthBeats = 4.0;
    r.notes.push_back ({ 0.0, 1.0, 60, 100 / 127.0f, 1 });
    r.notes.push_back ({ 1.5, 0.25, 64, 64 / 127.0f, 1 });
    r.notes.push_back ({ 3.5, 2.0, 67, 0.5f, 1 });   // runs past the region end: cut to fit
    t.regions.push_back (r);
    p.addTrack (Track::Type::audio, "Ignored audio");

    auto file = temp.getChildFile ("roundtrip.mid");
    juce::String error;
    CHECK (MidiIO::write (p, file, error));

    auto in = MidiIO::read (file);
    CHECK (in.ok);
    CHECK_NEAR (in.bpm, 87.5, 0.01);
    CHECK (in.timeSigNumerator == 7 && in.timeSigDenominator == 8);
    CHECK (in.key == "E minor");
    CHECK (in.markers.size() == 1 && in.markers[0].name == "Chorus");
    CHECK_NEAR (in.markers.empty() ? 0.0 : in.markers[0].beat, 8.0, 1e-6);
    CHECK (in.tracks.size() == 1);
    if (in.tracks.size() == 1)
    {
        auto& n = in.tracks[0].notes;
        CHECK (in.tracks[0].name == "Keys");
        CHECK (n.size() == 3);
        if (n.size() == 3)
        {
            CHECK_NEAR (n[0].startBeat, 2.0, 1e-6);
            CHECK_NEAR (n[0].lengthBeats, 1.0, 1e-6);
            CHECK (n[1].note == 64);
            CHECK_NEAR (n[1].velocity * 127.0, 64.0, 0.6);
            CHECK_NEAR (n[2].lengthBeats, 0.5, 1e-6);
        }
    }

    Project q;
    juce::StringArray log;
    CHECK (MidiIO::import (q, file, 0.0, true, log) == 1);
    CHECK_NEAR (q.bpm, 87.5, 0.01);
    CHECK (q.tracks.size() == 1 && q.tracks[0]->type == Track::Type::instrument);
}

static void testProjectFile (const juce::File& temp)
{
    std::cout << "Project save and load\n";
    Project p;
    PluginHost host;
    AudioEngine engine (p, host);   // gives instrument tracks the built-in synth

    p.bpm = 133.0;
    p.key = "Bb major";
    p.cycleEnabled = true;
    p.cycleStartBeat = 4; p.cycleEndBeat = 12;
    auto external = writeSine (temp.getChildFile ("external.wav"), 0.5, 220.0);
    auto& a = p.addTrack (Track::Type::audio, "Gtr");
    a.volumeDb = -6.0f; a.pan = -0.25f; a.mute = true;
    Region r; r.id = Project::newId(); r.kind = Region::Kind::audio; r.audioFile = external;
    r.startBeat = 1; r.lengthBeats = 1; r.gainDb = 3.0f; r.fadeInSeconds = 0.01;
    a.regions.push_back (r);
    auto& i = p.addTrack (Track::Type::instrument, "Lead");
    CHECK (i.processors->instrument.processor != nullptr);
    auto* synth = dynamic_cast<SynthProcessor*> (i.processors->instrument.processor.get());
    CHECK (synth != nullptr);
    if (synth != nullptr)
        synth->params.getParameter ("cutoff")->setValueNotifyingHost (0.25f);

    auto file = temp.getChildFile ("My Song").getChildFile ("My Song.thinkin");
    juce::String error;
    CHECK (ProjectFile::save (p, file, true, error));
    CHECK (file.existsAsFile());
    auto copied = file.getParentDirectory().getChildFile ("Audio Files").getChildFile ("external.wav");
    CHECK (copied.existsAsFile());

    Project q;
    PluginHost host2;
    AudioEngine engine2 (q, host2);
    CHECK (ProjectFile::load (q, file, error));
    juce::StringArray errors;
    engine2.restoreAllPlugins (errors);
    CHECK (errors.isEmpty());
    CHECK_NEAR (q.bpm, 133.0, 1e-9);
    CHECK (q.key == "Bb major" && q.cycleEnabled);
    CHECK (q.tracks.size() == 2);
    if (q.tracks.size() == 2)
    {
        CHECK (q.tracks[0]->name == "Gtr" && q.tracks[0]->mute);
        CHECK_NEAR (q.tracks[0]->volumeDb, -6.0, 1e-6);
        CHECK (q.tracks[0]->regions.size() == 1 && q.tracks[0]->regions[0].audioFile == copied);
        auto* s2 = dynamic_cast<SynthProcessor*> (q.tracks[1]->processors->instrument.processor.get());
        CHECK (s2 != nullptr);
        if (s2 != nullptr)
            CHECK_NEAR (s2->params.getParameter ("cutoff")->getValue(), 0.25, 1e-4);
    }
}

static void testStemsRoundTrip (const juce::File& temp)
{
    std::cout << "Stem export and re-import\n";
    Project p;
    PluginHost host;
    AudioEngine engine (p, host);   // no audio device: renders at 48 kHz
    p.name = "Stem Test";
    p.bpm = 120.0;   // 0.5 s per beat

    auto& a = p.addTrack (Track::Type::audio, "Drums");
    Region r; r.id = Project::newId(); r.kind = Region::Kind::audio;
    r.audioFile = writeSine (temp.getChildFile ("drums-src.wav"), 1.0, 100.0);
    r.startBeat = 2.0; r.lengthBeats = 2.0;
    a.regions.push_back (r);

    auto& i = p.addTrack (Track::Type::instrument, "Synth");
    Region m; m.id = Project::newId(); m.kind = Region::Kind::midi; m.startBeat = 0.0; m.lengthBeats = 4.0;
    m.notes.push_back ({ 0.0, 2.0, 57, 0.9f, 1 });
    i.regions.push_back (m);
    p.addTrack (Track::Type::audio, "Empty");
    p.changed();

    auto folder = temp.getChildFile ("Stems");
    folder.deleteRecursively();
    juce::StringArray log;
    StemsIO::ExportOptions opts;
    CHECK (StemsIO::exportStems (p, engine, folder, opts, log));
    for (auto& l : log) std::cout << "    " << l << "\n";

    auto drums = folder.getChildFile ("01 Drums.wav");
    auto synth = folder.getChildFile ("02 Synth.wav");
    CHECK (drums.existsAsFile() && synth.existsAsFile());
    CHECK (! folder.getChildFile ("03 Empty.wav").exists());
    CHECK (folder.getChildFile ("Stem Test - MIDI.mid").existsAsFile());
    CHECK (folder.getChildFile ("Project Info.txt").existsAsFile());

    double len = 0, sr = 0;
    CHECK_NEAR (peakOf (drums, &len, &sr), 0.5, 0.01);
    CHECK_NEAR (len, 2.0 + 2.0, 0.001);   // 4 beats = 2 s, plus 2 s tail
    CHECK (peakOf (synth) > 0.05f);

    // The drum stem must be silent before beat 2 (1.0 s) and play after it.
    {
        juce::AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (drums));
        juce::AudioBuffer<float> b (2, (int) rd->lengthInSamples);
        rd->read (&b, 0, b.getNumSamples(), 0, true, true);
        CHECK (b.getMagnitude (0, 0, (int) (0.99 * sr)) < 1e-6f);
        CHECK (b.getMagnitude (0, (int) (1.0 * sr), (int) (0.5 * sr)) > 0.4f);
        CHECK (b.getMagnitude (0, (int) (2.01 * sr), (int) (1.9 * sr)) < 1e-6f);
    }

    // Mix bounce respects mute.
    juce::String error;
    p.tracks[1]->mute = true;
    p.changed (false);
    auto mix = temp.getChildFile ("mix.wav");
    CHECK (StemsIO::bounceMix (p, engine, mix, 24, error));
    CHECK_NEAR (peakOf (mix), 0.5, 0.01);

    // Re-import the folder the way a Logic export folder is imported.
    Project q;
    juce::StringArray log2;
    AudioFileCache cache;
    CHECK (StemsIO::importFolder (q, cache, folder, log2) == 3);   // 2 audio + 1 MIDI track
    CHECK_NEAR (q.bpm, 120.0, 0.01);
    int audioTracks = 0, midiTracks = 0;
    for (auto& t : q.tracks)
    {
        (t->type == Track::Type::audio ? audioTracks : midiTracks)++;
        if (t->type == Track::Type::audio)
            CHECK_NEAR (t->regions[0].startBeat, 0.0, 1e-9);
    }
    CHECK (audioTracks == 2 && midiTracks == 1);
}

static void testLogicPackage()
{
    std::cout << "Logic package (experimental)\n";
    Project p;
    AudioFileCache cache;
    auto result = LogicPackageImport::import (p, cache, dataDir().getChildFile ("Fixture Song.logicx"));
    for (auto& l : result.log) std::cout << "    " << l << "\n";
    CHECK (result.ok);
    CHECK_NEAR (p.bpm, 96.0, 1e-9);
    CHECK (p.timeSigNumerator == 3 && p.timeSigDenominator == 4);
    CHECK (p.key == "D minor");
    CHECK (result.filesFound == 3);
    CHECK (p.tracks.size() == 2);
    if (p.tracks.size() == 2)
    {
        auto& bass = *p.tracks[0];
        CHECK (bass.name == "Bass" && bass.regions.size() == 2);
        if (bass.regions.size() == 2)
        {
            CHECK_NEAR (bass.regions[0].startBeat, 0.0, 1e-6);
            CHECK_NEAR (bass.regions[1].startBeat, 4.0, 1e-3);
            CHECK (! bass.regions[0].muted);
        }
        CHECK (p.tracks[1]->name == "Vox");
        CHECK_NEAR (p.tracks[1]->regions[0].startBeat, 1.0, 1e-3);
    }
}

static void testAaf (const juce::File& temp)
{
    std::cout << "AAF import\n";
    if (! AafImport::isAvailable())
    {
        std::cout << "  (built without AAF)\n";
        return;
    }
#ifdef THINKIN_LIBAAF_TEST_DIR
    const juce::File dir (THINKIN_LIBAAF_TEST_DIR);
    int filesTried = 0, filesWithClips = 0;
    for (auto name : { "PT_PCM_Internal.aaf", "PR_WAV_Internal.aaf", "PR_AIFF_Internal.aaf",
                       "PT_WAV_External_same_directory.aaf", "PT_WAV_External_sub_directory.aaf",
                       "PT_Multichannel_stereo_multi_source.aaf", "PT_Fades.aaf", "PR_Fades.aaf",
                       "DR_Stereo_Clip_Positioning.aaf", "MC_Markers.aaf", "PR_Audio_Pan-noBTM.aaf" })
    {
        auto f = dir.getChildFile (name);
        if (! f.existsAsFile())
            continue;
        ++filesTried;
        Project p;
        p.projectFile = temp.getChildFile ("aaf-" + f.getFileNameWithoutExtension()).getChildFile ("x.thinkin");
        AudioFileCache cache;
        juce::StringArray log;
        juce::String error;
        const int tracks = AafImport::import (p, cache, f, log, error);
        int regions = 0, playable = 0, faded = 0, stereo = 0;
        for (auto& t : p.tracks)
            for (auto& r : t->regions)
            {
                ++regions;
                auto info = cache.getInfo (r.audioFile);
                if (info.ok)
                    ++playable;
                if (info.channels == 2)
                    ++stereo;
                if (r.fadeInSeconds > 0 || r.fadeOutSeconds > 0)
                    ++faded;
            }
        if (juce::String (name) == "PT_Fades.aaf")
            CHECK (faded > 0);
        if (juce::String (name) == "DR_Stereo_Clip_Positioning.aaf" && p.tracks.size() == 1
            && p.tracks[0]->regions.size() == 4)
        {
            // From LibAAF's expected output: clips at 0, 200000, 432000 and 659321 samples
            // after the session start, 93860 samples long, at 48 kHz.
            const double expected[] = { 0, 200000, 432000, 659321 };
            for (int k = 0; k < 4; ++k)
            {
                auto& reg = p.tracks[0]->regions[(size_t) k];
                CHECK_NEAR (p.beatsToSeconds (reg.startBeat), expected[k] / 48000.0, 1e-6);
                CHECK_NEAR (p.beatsToSeconds (reg.lengthBeats), 93860.0 / 48000.0, 1e-6);
            }
            CHECK (p.tracks[0]->stereoInput);
        }
        if (juce::String (name) == "MC_Markers.aaf")
            CHECK (! p.markers.empty());
        std::cout << "    " << name << ": " << tracks << " tracks, " << regions << " regions, "
                  << playable << " with readable audio, " << faded << " faded, " << stereo << " stereo, "
                  << (int) p.markers.size() << " markers" << (error.isNotEmpty() ? "  error: " + error : juce::String()) << "\n";
        if (regions > 0 && playable > 0)
            ++filesWithClips;
    }
    CHECK (filesTried > 0);
    CHECK (filesWithClips > 0);
#endif
}

// Stands in for an 18-in/18-out interface such as a Behringer X18.
class FakeDevice : public juce::AudioIODevice
{
public:
    FakeDevice() : AudioIODevice ("Fake X18", "Fake") {}
    juce::StringArray names() const { juce::StringArray n; for (int i = 1; i <= 18; ++i) n.add ("Ch " + juce::String (i)); return n; }
    juce::StringArray getOutputChannelNames() override { return names(); }
    juce::StringArray getInputChannelNames() override  { return names(); }
    juce::Array<double> getAvailableSampleRates() override { return { 48000.0 }; }
    juce::Array<int> getAvailableBufferSizes() override    { return { 256 }; }
    int getDefaultBufferSize() override { return 256; }
    juce::String open (const juce::BigInteger&, const juce::BigInteger&, double, int) override { return {}; }
    void close() override {}
    bool isOpen() override { return true; }
    void start (juce::AudioIODeviceCallback*) override {}
    void stop() override {}
    bool isPlaying() override { return true; }
    juce::String getLastError() override { return {}; }
    int getCurrentBufferSizeSamples() override { return 256; }
    double getCurrentSampleRate() override { return 48000.0; }
    int getCurrentBitDepth() override { return 24; }
    juce::BigInteger getActiveOutputChannels() const override { juce::BigInteger b; b.setRange (0, 18, true); return b; }
    juce::BigInteger getActiveInputChannels() const override  { juce::BigInteger b; b.setRange (0, 18, true); return b; }
    int getOutputLatencyInSamples() override { return 0; }
    int getInputLatencyInSamples() override  { return 0; }
};

static void testOutputRouting (const juce::File& temp)
{
    std::cout << "Output routing\n";
    for (auto label : { "Stereo Out", "No Output", "Output 3-4", "Output 17-18", "Output 5", "Output 18" })
        CHECK (OutputRoute::fromLabel (label).label() == label);
    CHECK (OutputRoute::fromLabel ("Output 1-2") == OutputRoute::stereoOut());
    CHECK (OutputRoute::fromLabel ("").kind == OutputRoute::Kind::stereoOut);
    CHECK (OutputRoute::fromLabel ("Output 5") == OutputRoute::device (4, false));

    Project p;
    PluginHost host;
    AudioEngine engine (p, host);
    p.bpm = 120.0;
    auto src = writeSine (temp.getChildFile ("route-src.wav"), 2.0, 200.0);
    auto addAudio = [&] (const juce::String& name, const OutputRoute& route) -> Track&
    {
        auto& t = p.addTrack (Track::Type::audio, name);
        Region r; r.id = Project::newId(); r.kind = Region::Kind::audio; r.audioFile = src;
        r.startBeat = 0.0; r.lengthBeats = 4.0;
        t.regions.push_back (r);
        t.output = route;
        return t;
    };
    addAudio ("Main", OutputRoute::stereoOut());
    addAudio ("Wedge", OutputRoute::device (2, true));    // Output 3-4
    addAudio ("Mono", OutputRoute::device (6, false));    // Output 7
    addAudio ("Silent", OutputRoute::none());
    p.clickOutput = OutputRoute::device (9, false);       // Output 10
    p.outputStrip (OutputRoute::device (2, true)).volumeDb = -6.0f;
    p.changed();

    const auto used = p.usedOutputs();
    CHECK (used.size() == 3);
    if (used.size() == 3)
        CHECK (used[0].label() == "Output 3-4" && used[1].label() == "Output 7" && used[2].label() == "Output 10");

    // Live playback through an 18-channel interface.
    FakeDevice dev;
    engine.audioDeviceAboutToStart (&dev);
    engine.rebuildSnapshot();
    engine.setMetronome (true);
    engine.setPositionBeats (0.25);   // between clicks, so only the tracks sound in the checked block
    engine.play();
    juce::AudioBuffer<float> ins (18, 256), outs (18, 256);
    ins.clear();
    float peaks[18] = {};
    for (int block = 0; block < 120; ++block)   // 0.64 s: crosses the click on beat 2
    {
        engine.audioDeviceIOCallbackWithContext (ins.getArrayOfReadPointers(), 18, outs.getArrayOfWritePointers(), 18, 256, {});
        for (int c = 0; c < 18; ++c)
            peaks[c] = juce::jmax (peaks[c], outs.getMagnitude (c, 0, 256));
    }
    CHECK_NEAR (peaks[0], 0.5, 0.02);                // Stereo Out on Output 1-2
    CHECK_NEAR (peaks[1], 0.5, 0.02);
    CHECK_NEAR (peaks[2], 0.5 * 0.501, 0.02);        // Output 3-4 strip at -6 dB
    CHECK_NEAR (peaks[3], 0.5 * 0.501, 0.02);
    CHECK_NEAR (peaks[6], 0.5, 0.02);                // mono sum on Output 7
    CHECK (peaks[7] < 1e-6f && peaks[4] < 1e-6f);    // nothing else leaks
    CHECK (peaks[9] > 0.05f);                        // the click, on Output 10
    engine.stop();
    engine.audioDeviceStopped();

    // A bounce is the Stereo Out only, as in Logic; stems export every track.
    juce::String error;
    auto mix = temp.getChildFile ("route-mix.wav");
    CHECK (StemsIO::bounceMix (p, engine, mix, 24, error));
    CHECK_NEAR (peakOf (mix), 0.5, 0.02);

    auto folder = temp.getChildFile ("RouteStems");
    folder.deleteRecursively();
    juce::StringArray log;
    CHECK (StemsIO::exportStems (p, engine, folder, {}, log));
    CHECK (folder.getChildFile ("02 Wedge.wav").existsAsFile() && folder.getChildFile ("03 Mono.wav").existsAsFile());

    // Routes and output strip settings survive save and load.
    auto file = temp.getChildFile ("Routes").getChildFile ("Routes.thinkin");
    CHECK (ProjectFile::save (p, file, false, error));
    Project q;
    CHECK (ProjectFile::load (q, file, error));
    CHECK (q.tracks.size() == 4);
    if (q.tracks.size() == 4)
        CHECK (q.tracks[1]->output.label() == "Output 3-4" && q.tracks[2]->output.label() == "Output 7"
               && q.tracks[3]->output.kind == OutputRoute::Kind::none);
    CHECK (q.clickOutput.label() == "Output 10");
    CHECK_NEAR (q.outputStrip (OutputRoute::device (2, true)).volumeDb, -6.0, 1e-6);
}

static void testSendsAndBuses (const juce::File& temp)
{
    std::cout << "Sends, buses and auxes\n";
    CHECK (OutputRoute::fromLabel ("Bus 3") == OutputRoute::bus (2));
    CHECK (OutputRoute::fromLabel ("Device 2: Output 1-2") == OutputRoute::second (0, true));
    CHECK (OutputRoute::fromLabel ("Device 2: Output 3") == OutputRoute::second (2, false));
    CHECK (OutputRoute::second (2, true).label() == "Device 2: Output 3-4");

    Project p;
    PluginHost host;
    AudioEngine engine (p, host);
    p.bpm = 120.0;
    auto src = writeSine (temp.getChildFile ("bus-src.wav"), 2.0, 200.0);
    auto addAudio = [&] (const juce::String& name) -> Track&
    {
        auto& t = p.addTrack (Track::Type::audio, name);
        Region r; r.id = Project::newId(); r.kind = Region::Kind::audio; r.audioFile = src;
        r.startBeat = 0.0; r.lengthBeats = 4.0;
        t.regions.push_back (r);
        return t;
    };
    auto bounce = [&] (const juce::String& name)
    {
        auto f = temp.getChildFile (name + ".wav");
        juce::String err;
        StemsIO::bounceMix (p, engine, f, 24, err);
        return peakOf (f);
    };

    // A post-pan send at -6 dB to Bus 1 makes "Aux 1", which plays into the Stereo Out.
    auto& vox = addAudio ("Vox");
    vox.sends[0].bus = 0;
    vox.sends[0].levelDb = -6.0f;
    p.ensureAuxForBus (0);
    p.changed();
    CHECK (p.auxes.size() == 1 && p.auxes[0]->name == "Aux 1" && p.auxes[0]->inputBus == 0);
    CHECK_NEAR (bounce ("send-post"), 0.5 * (1.0 + 0.501), 0.02);

    // Post-pan sends follow the fader; pre-fader sends do not.
    vox.volumeDb = -96.0f;
    p.changed (false);
    CHECK (bounce ("send-post-muted-fader") < 1e-4f);
    vox.sends[0].pre = true;
    p.changed (false);
    CHECK_NEAR (bounce ("send-pre"), 0.5 * 0.501, 0.02);
    vox.volumeDb = 0.0f;
    vox.sends[0].pre = false;

    // Muted send, and the aux fader.
    vox.sends[0].mute = true;
    p.changed (false);
    CHECK_NEAR (bounce ("send-muted"), 0.5, 0.02);
    vox.sends[0].mute = false;
    p.auxes[0]->volumeDb = -96.0f;
    p.changed (false);
    CHECK_NEAR (bounce ("aux-down"), 0.5, 0.02);
    p.auxes[0]->volumeDb = 0.0f;

    // A track whose output is a bus is heard only through that bus's aux.
    auto& gtr = addAudio ("Gtr");
    gtr.output = OutputRoute::bus (3);
    p.ensureAuxForBus (3);
    p.changed();
    CHECK (p.auxes.size() == 2);
    vox.mute = true;
    p.changed (false);
    CHECK_NEAR (bounce ("output-bus"), 0.5, 0.02);
    p.auxes[1]->mute = true;
    p.changed (false);
    CHECK (bounce ("output-bus-aux-muted") < 1e-4f);
    p.auxes[1]->mute = false;
    vox.mute = false;

    // Aux 1 may feed a higher bus (Bus 4), not its own or a lower one.
    p.auxes[0]->output = OutputRoute::bus (3);
    p.changed();
    gtr.mute = true;
    p.changed (false);
    CHECK_NEAR (bounce ("aux-chain"), 0.5 * 1.501, 0.02);   // vox dry + vox via Aux 1 -> Bus 4 -> Aux 2
    p.auxes[0]->output = OutputRoute::bus (0);              // its own bus: ignored (no feedback)
    p.changed();
    CHECK_NEAR (bounce ("aux-feedback"), 0.5, 0.02);
    p.auxes[0]->output = OutputRoute::stereoOut();
    gtr.mute = false;

    // Implicit solo: soloing Vox keeps Aux 1 (which it feeds) audible and silences Gtr.
    vox.solo = true;
    p.changed (false);
    CHECK_NEAR (bounce ("solo"), 0.5 * 1.501, 0.02);
    vox.solo = false;
    // Soloing Aux 2 keeps Gtr (which feeds it) and silences Vox.
    p.auxes[1]->solo = true;
    p.changed (false);
    CHECK_NEAR (bounce ("solo-aux"), 0.5, 0.02);
    p.auxes[1]->solo = false;
    p.changed (false);

    // Stems are dry: no sends, no auxes.
    auto folder = temp.getChildFile ("BusStems");
    folder.deleteRecursively();
    juce::StringArray log;
    CHECK (StemsIO::exportStems (p, engine, folder, {}, log));
    CHECK_NEAR (peakOf (folder.getChildFile ("01 Vox.wav")), 0.5, 0.02);
    CHECK_NEAR (peakOf (folder.getChildFile ("02 Gtr.wav")), 0.5, 0.02);

    // Save and load keep auxes, sends and names.
    p.auxes[0]->name = "Verb";
    vox.sends[0].levelDb = -3.5f;
    vox.sends[0].pre = true;
    auto file = temp.getChildFile ("Buses").getChildFile ("Buses.thinkin");
    juce::String error;
    CHECK (ProjectFile::save (p, file, false, error));
    Project q;
    CHECK (ProjectFile::load (q, file, error));
    CHECK (q.auxes.size() == 2);
    if (q.auxes.size() == 2 && q.tracks.size() == 2)
    {
        CHECK (q.auxes[0]->name == "Verb" && q.auxes[0]->inputBus == 0 && q.auxes[1]->inputBus == 3);
        CHECK (q.tracks[0]->sends[0].bus == 0 && q.tracks[0]->sends[0].pre);
        CHECK_NEAR (q.tracks[0]->sends[0].levelDb, -3.5, 1e-6);
        CHECK (q.tracks[1]->output == OutputRoute::bus (3));
        CHECK (q.findTrack (q.auxes[0]->id) == q.auxes[0].get());
    }

    // Removing the last send removes the aux it made (undo brings it back).
    p.beginEdit ("Remove Send");
    vox.sends[0] = {};
    p.removeUnusedAuxes();
    p.changed();
    CHECK (p.auxes.size() == 1 && p.auxes[0]->inputBus == 3);
    CHECK (p.undo());
    CHECK (p.auxes.size() == 2 && p.tracks[0]->sends[0].bus == 0);
}

static void testDmx (const juce::File& temp)
{
    std::cout << "DMX tracks\n";
    Project p;
    p.bpm = 120.0;
    auto& lights = p.addTrack (Track::Type::dmx);
    CHECK (! lights.hasChannelStrip());
    Region r;
    r.id = Project::newId();
    r.kind = Region::Kind::dmx;
    r.startBeat = 4.0;
    r.lengthBeats = 8.0;
    DmxLane dimmer;
    dimmer.channel = 1;
    dimmer.points = { { 0.0, 0 }, { 4.0, 200 } };   // fade up over a bar
    DmxLane red;
    red.channel = 2;
    red.points = { { 0.0, 255 } };
    r.dmxLanes = { dimmer, red };
    lights.regions.push_back (r);

    CHECK (dimmer.valueAt (-1.0) == 0 && dimmer.valueAt (2.0) == 100 && dimmer.valueAt (9.0) == 200);

    DmxOutput::Frame f;
    auto show = DmxOutput::makeShow (p);
    DmxOutput::render (show, 2.0, f);                 // before the region: dark
    CHECK (f[0] == 0 && f[1] == 0);
    DmxOutput::render (show, 6.0, f);                 // halfway through the fade
    CHECK (f[0] == 100 && f[1] == 255);
    DmxOutput::render (show, 12.0, f);                // region over
    CHECK (f[0] == 0);

    // A second track on the same channel: the higher value wins (HTP).
    auto& more = p.addTrack (Track::Type::dmx);
    Region r2 = r;
    r2.id = Project::newId();
    r2.dmxLanes = { DmxLane { 1, { { 0.0, 150 } } } };
    more.regions.push_back (r2);
    DmxOutput::render (DmxOutput::makeShow (p), 6.0, f);
    CHECK (f[0] == 150);
    more.mute = true;
    DmxOutput::render (DmxOutput::makeShow (p), 6.0, f);
    CHECK (f[0] == 100);
    more.mute = false;
    more.solo = true;                                 // solo: only that track
    DmxOutput::render (DmxOutput::makeShow (p), 6.0, f);
    CHECK (f[0] == 150 && f[1] == 0);
    more.solo = false;

    // The Enttec Pro packet: 0x7E, label 6, length 513, start code 0, channels, 0xE7.
    f.fill (0);
    f[0] = 10;
    f[511] = 99;
    auto packet = DmxOutput::enttecPacket (f);
    CHECK (packet.size() == 518);
    CHECK (packet[0] == 0x7E && packet[1] == 6 && packet[2] == 0x01 && packet[3] == 0x02 && packet[4] == 0);
    CHECK (packet[5] == 10 && packet[516] == 99 && packet[517] == 0xE7);

    // Splitting keeps the light the same on both sides of the cut.
    Region& orig = lights.regions[0];
    Region right = p.splitRegion (orig, 2.0);
    CHECK_NEAR (orig.lengthBeats, 2.0, 1e-9);
    CHECK_NEAR (right.startBeat, 6.0, 1e-9);
    CHECK (orig.dmxLanes[0].valueAt (2.0) == 100 && right.dmxLanes[0].valueAt (0.0) == 100);
    CHECK (right.dmxLanes[0].valueAt (2.0) == 200);
    lights.regions.push_back (right);

    // Saved and loaded.
    auto file = temp.getChildFile ("Lights").getChildFile ("Lights.thinkin");
    juce::String error;
    CHECK (ProjectFile::save (p, file, false, error));
    Project q;
    CHECK (ProjectFile::load (q, file, error));
    CHECK (q.tracks.size() == 2 && q.tracks[0]->type == Track::Type::dmx);
    if (q.tracks.size() == 2 && q.tracks[0]->regions.size() == 2)
    {
        auto& lr = q.tracks[0]->regions[1];
        CHECK (lr.kind == Region::Kind::dmx && lr.dmxLanes.size() == 2);
        CHECK (lr.dmxLanes[0].channel == 1 && lr.dmxLanes[0].valueAt (2.0) == 200);
    }
    DmxOutput::render (DmxOutput::makeShow (q), 6.5, f);
    CHECK (f[0] == 150 && f[1] == 255);
}

static void testDmxPianoRoll (const juce::File& temp)
{
    std::cout << "DMX piano roll\n";
    Project p;
    auto& lights = p.addTrack (Track::Type::dmx, "Lights");
    lights.dmxGroups[60] = { "Blue", { { 3, 255 }, { 4, 200 } } };
    lights.dmxGroups[62] = { "Red", { { 1, 255 }, { 4, 100 } } };
    Region r;
    r.id = Project::newId();
    r.kind = Region::Kind::dmx;
    r.startBeat = 4.0;
    r.lengthBeats = 8.0;
    r.notes.push_back ({ 0.0, 4.0, 60, 1.0f, 1 });   // Blue, beats 4-8
    r.notes.push_back ({ 2.0, 4.0, 62, 0.5f, 1 });   // Red at half, beats 6-10
    r.notes.push_back ({ 1.0, 1.0, 70, 1.0f, 1 });   // a key with no group: nothing
    r.dmxLanes = { DmxLane { 4, { { 0.0, 50 } } } };
    lights.regions.push_back (r);

    DmxOutput::Frame f;
    auto show = DmxOutput::makeShow (p);
    DmxOutput::render (show, 3.0, f);
    CHECK (f[2] == 0 && f[3] == 0);
    DmxOutput::render (show, 5.0, f);                 // Blue on, lane under it
    CHECK (f[2] == 255 && f[3] == 200 && f[0] == 0);
    DmxOutput::render (show, 7.0, f);                 // both: highest takes precedence
    CHECK (f[2] == 255 && f[3] == 200 && f[0] == 128);
    DmxOutput::render (show, 9.0, f);                 // Red only, at half; the lane (50) wins over 100*0.5
    CHECK (f[2] == 0 && f[0] == 128 && f[3] == 50);
    DmxOutput::render (show, 11.0, f);
    CHECK (f[0] == 0 && f[3] == 50);

    // Live: notes from a keyboard through the selected track's groups.
    auto thru = DmxOutput::makeShow (p, lights.id);
    CHECK (thru.thruGroups.size() == 2 && DmxOutput::makeShow (p).thruGroups.empty());
    f.fill (0);
    DmxOutput::renderNotes (thru.thruGroups, { { 62, 1.0f } }, f);
    CHECK (f[0] == 255 && f[3] == 100 && f[2] == 0);

    // The engine passes keyboard notes on while a DMX track is selected.
    {
        PluginHost host;
        AudioEngine engine (p, host);
        FakeDevice dev;
        engine.audioDeviceAboutToStart (&dev);
        juce::AudioBuffer<float> ins (18, 256), outs (18, 256);
        ins.clear();
        auto run = [&] { for (int i = 0; i < 4; ++i)
            engine.audioDeviceIOCallbackWithContext (ins.getArrayOfReadPointers(), 18, outs.getArrayOfWritePointers(), 18, 256, {}); };
        engine.injectMidi (juce::MidiMessage::noteOn (1, 60, 1.0f));
        run();
        CHECK (engine.takeDmxNotes().empty());          // no DMX track selected
        engine.setDmxThru (true);
        engine.injectMidi (juce::MidiMessage::noteOn (1, 62, 0.5f));
        engine.injectMidi (juce::MidiMessage::noteOff (1, 62));
        run();
        auto notes = engine.takeDmxNotes();
        CHECK (notes.size() == 2);
        if (notes.size() == 2)
            CHECK (notes[0].note == 62 && notes[0].on && std::abs (notes[0].velocity - 0.5f) < 0.01f && ! notes[1].on);
        engine.audioDeviceStopped();
    }

    // Splitting cuts a note that crosses the cut in two.
    Region& orig = lights.regions[0];
    Region right = p.splitRegion (orig, 3.0);
    CHECK (orig.notes.size() == 3 && right.notes.size() == 2);
    if (right.notes.size() == 2)
    {
        CHECK_NEAR (right.notes[0].startBeat, 0.0, 1e-9);
        CHECK_NEAR (right.notes[0].lengthBeats, 1.0, 1e-9);   // Blue: 3..4 of the old region
        CHECK_NEAR (right.notes[1].lengthBeats, 3.0, 1e-9);   // Red: 3..6
    }
    lights.regions.push_back (right);
    DmxOutput::render (DmxOutput::makeShow (p), 7.5, f);   // the split changes nothing
    CHECK (f[2] == 255 && f[0] == 128);

    // Saved and loaded: groups and notes.
    auto file = temp.getChildFile ("DmxNotes").getChildFile ("DmxNotes.thinkin");
    juce::String error;
    CHECK (ProjectFile::save (p, file, false, error));
    Project q;
    CHECK (ProjectFile::load (q, file, error));
    CHECK (q.tracks.size() == 1);
    if (q.tracks.size() == 1)
    {
        auto& t = *q.tracks[0];
        CHECK (t.dmxGroups.size() == 2 && t.dmxGroups[60].name == "Blue" && t.dmxGroups[62].values.size() == 2);
        CHECK (t.regions.size() == 2 && t.regions[0].notes.size() == 3);
        DmxOutput::render (DmxOutput::makeShow (q), 7.0, f);
        CHECK (f[2] == 255 && f[0] == 128);
    }
}

static void testVideo (const juce::File& temp)
{
    std::cout << "Video tracks\n";
    // Where the playhead lands in each region's movie.
    std::vector<VideoEngine::Clip> clips { { 0.0, 8.0, 0.0, {} }, { 4.0, 12.0, 30.0, {} } };
    CHECK (VideoEngine::clipAt (clips, 2.0) == &clips[0]);
    CHECK (VideoEngine::clipAt (clips, 6.0) == &clips[1]);   // the later region is on top
    CHECK (VideoEngine::clipAt (clips, 12.0) == nullptr);

    // Splitting a video region moves the movie time of the right half.
    Project p;
    p.bpm = 120.0;
    auto& v = p.addTrack (Track::Type::video);
    CHECK (! v.hasChannelStrip() && Track::regionFits (Track::Type::video, Region::Kind::video)
           && ! Track::regionFits (Track::Type::video, Region::Kind::audio));
    Region r;
    r.id = Project::newId();
    r.kind = Region::Kind::video;
    r.startBeat = 4.0;
    r.lengthBeats = 16.0;
    r.sourceOffsetSeconds = 1.0;
    r.videoFile = temp.getChildFile ("clip.mp4");
    v.regions.push_back (r);
    auto right = p.splitRegion (v.regions[0], 4.0);   // 4 beats at 120 BPM = 2 s
    CHECK_NEAR (right.sourceOffsetSeconds, 3.0, 1e-9);
    v.videoDisplay = 2;
    v.videoOpacity = 0.5f;
    v.regions.push_back (right);
    auto file = temp.getChildFile ("Movie").getChildFile ("Movie.thinkin");
    juce::String error;
    CHECK (ProjectFile::save (p, file, false, error));
    Project q;
    CHECK (ProjectFile::load (q, file, error));
    CHECK (q.tracks.size() == 1 && q.tracks[0]->type == Track::Type::video && q.tracks[0]->videoDisplay == 2);
    if (q.tracks.size() == 1 && q.tracks[0]->regions.size() == 2)
    {
        CHECK_NEAR (q.tracks[0]->videoOpacity, 0.5, 1e-6);
        CHECK (q.tracks[0]->regions[1].kind == Region::Kind::video);
        CHECK (q.tracks[0]->regions[1].videoFile.getFileName() == "clip.mp4");
        CHECK_NEAR (q.tracks[0]->regions[1].sourceOffsetSeconds, 3.0, 1e-9);
    }

    // Decoding, when this machine has ffmpeg (Windows builds use Media Foundation).
    if (! juce::File ("/usr/bin/ffmpeg").existsAsFile())
    {
        std::cout << "  (ffmpeg not installed: decoding not checked)\n";
        return;
    }
    auto movie = temp.getChildFile ("clip.mp4");
    movie.deleteFile();
    juce::ChildProcess make;
    make.start (juce::StringArray { "/usr/bin/ffmpeg", "-v", "error", "-y", "-f", "lavfi", "-i",
                                    "color=c=red:s=160x90:r=25:d=2,format=yuv420p", "-f", "lavfi", "-i",
                                    "color=c=blue:s=160x90:r=25:d=2,format=yuv420p", "-filter_complex", "[0][1]concat=n=2:v=1",
                                    movie.getFullPathName() });
    make.waitForProcessToFinish (30000);
    auto d = VideoDecoder::open (movie, error);
    CHECK (d != nullptr);
    if (d == nullptr)
        return;
    CHECK (d->getWidth() == 160 && d->getHeight() == 90);
    CHECK_NEAR (d->getDuration(), 4.0, 0.1);
    CHECK_NEAR (d->getFrameRate(), 25.0, 0.01);
    juce::Image img;
    double t = -1;
    CHECK (d->readFrameAt (0.5, img, t));
    CHECK (img.isValid() && img.getPixelAt (80, 45).getRed() > 200 && img.getPixelAt (80, 45).getBlue() < 60);
    CHECK (d->readFrameAt (3.0, img, t));   // the second half is blue
    CHECK_NEAR (t, 3.0, 0.05);
    CHECK (img.getPixelAt (80, 45).getBlue() > 200 && img.getPixelAt (80, 45).getRed() < 60);
    CHECK (VideoDecoder::isVideoFile (movie) && ! VideoDecoder::isVideoFile (temp.getChildFile ("a.wav")));

    // The engine shows the frame under the playhead: red in the first two seconds, blue after.
    Project show;
    show.bpm = 120.0;
    PluginHost host;
    AudioEngine engine (show, host);
    auto& vt = show.addTrack (Track::Type::video);
    Region clip;
    clip.id = Project::newId();
    clip.kind = Region::Kind::video;
    clip.startBeat = 2.0;
    clip.lengthBeats = 8.0;    // 4 s at 120 BPM
    clip.videoFile = movie;
    vt.regions.push_back (clip);
    VideoEngine video (show, engine);
    show.changed (true);
    auto frameColour = [&video] (double waitSeconds) -> juce::Colour
    {
        const auto until = juce::Time::getMillisecondCounterHiRes() + waitSeconds * 1000.0;
        while (juce::Time::getMillisecondCounterHiRes() < until)
        {
            auto layers = video.getLayers (0);
            if (layers.size() == 1 && layers[0].frame.isValid())
                return layers[0].frame.getPixelAt (80, 45);
            juce::Thread::sleep (20);
        }
        return juce::Colours::transparentBlack;
    };
    engine.setPositionBeats (3.0);     // 0.5 s into the movie
    auto c1 = frameColour (5.0);
    CHECK (c1.getRed() > 200 && c1.getBlue() < 60);
    engine.setPositionBeats (8.0);     // 3 s into the movie
    juce::Thread::sleep (600);
    auto c2 = frameColour (5.0);
    CHECK (c2.getBlue() > 200 && c2.getRed() < 60);
    engine.setPositionBeats (0.0);     // before the region: nothing
    juce::Thread::sleep (300);
    auto layers = video.getLayers (0);
    CHECK (layers.size() == 1 && ! layers[0].frame.isValid());
    CHECK (video.getDisplaysInUse() == std::set<int> { 0 });

    // Smooth playback: with the audio running in real time, each frame goes
    // up when it is due, none are skipped, and none come late.
    {
        FakeDevice dev;
        engine.audioDeviceAboutToStart (&dev);
        engine.setPositionBeats (2.0);   // the start of the region: 0 s into the movie
        std::atomic<bool> stopAudio { false };
        std::thread audio ([&]
        {
            juce::AudioBuffer<float> in (18, 256), out (18, 256);
            in.clear();
            auto next = juce::Time::getMillisecondCounterHiRes();
            while (! stopAudio.load())
            {
                engine.audioDeviceIOCallbackWithContext (in.getArrayOfReadPointers(), 18, out.getArrayOfWritePointers(), 18, 256, {});
                next += 256.0 / 48000.0 * 1000.0;
                while (juce::Time::getMillisecondCounterHiRes() < next)
                    juce::Thread::sleep (1);
            }
        });
        juce::Thread::sleep (300);   // the first frame is found and the next decoded
        engine.play();
        std::set<long> framesSeen;
        double worstLate = 0.0;
        const auto startMs = juce::Time::getMillisecondCounterHiRes();
        while (juce::Time::getMillisecondCounterHiRes() - startMs < 1500.0)
        {
            auto layers = video.getLayers (0);
            const double movieTime = (engine.getSmoothPositionBeats() - 2.0) * 0.5;
            if (! layers.empty() && layers[0].frame.isValid() && movieTime > 0.2)
            {
                framesSeen.insert (std::lround (layers[0].time * 25.0));
                worstLate = juce::jmax (worstLate, movieTime - (layers[0].time + 0.04));   // past the end of the frame showing
            }
            juce::Thread::sleep (1);
        }
        engine.stop();
        stopAudio.store (true);
        audio.join();
        engine.audioDeviceStopped();
        std::cout << "  frames shown: " << framesSeen.size() << ", worst lateness " << juce::roundToInt (worstLate * 1000.0) << " ms\n";
        CHECK (framesSeen.size() >= 30);     // about 1.3 s at 25 fps: ~32, none skipped
        CHECK (worstLate < 0.025);
    }
}

static void testDriftFifo()
{
    std::cout << "Second device clock drift\n";
    // Writer: an interface at 48 kHz, 256-sample blocks. Reader: built-in
    // headphones at a nominal 44.1 kHz whose clock runs 0.1 % fast, 441-sample blocks.
    DriftFifo fifo;
    fifo.setWriterRate (48000.0);
    fifo.setReaderRate (44100.0);
    fifo.setBlockSizes (256, 441);

    const double writerPeriod = 256.0 / 48000.0;
    const double readerPeriod = 441.0 / (44100.0 * 1.001);
    double tw = 0.0, tr = 0.0, phase = 0.0;
    const double freq = 500.0;
    juce::AudioBuffer<float> wbuf (2, 256), rbuf (2, 441);
    std::vector<float> outL;
    int minFill = 1 << 30, maxFill = 0;
    const double seconds = 30.0;
    while (tw < seconds || tr < seconds)
    {
        if (tw <= tr)
        {
            for (int i = 0; i < 256; ++i)
            {
                const float v = 0.5f * (float) std::sin (phase);
                wbuf.setSample (0, i, v);
                wbuf.setSample (1, i, v);
                phase += juce::MathConstants<double>::twoPi * freq / 48000.0;
            }
            fifo.write (wbuf.getArrayOfReadPointers(), 2, 256);
            tw += writerPeriod;
        }
        else
        {
            fifo.read (rbuf.getArrayOfWritePointers(), 2, 441);
            outL.insert (outL.end(), rbuf.getReadPointer (0), rbuf.getReadPointer (0) + 441);
            if (tr > 10.0)
            {
                minFill = juce::jmin (minFill, fifo.getNumReady());
                maxFill = juce::jmax (maxFill, fifo.getNumReady());
            }
            tr += readerPeriod;
        }
    }
    std::cout << "    fill after settling: " << minFill << ".." << maxFill << " (target " << fifo.getTargetFill()
              << "), underruns " << fifo.getUnderruns() << "\n";
    CHECK (fifo.getUnderruns() == 0);
    CHECK (minFill > 0 && maxFill < 3 * fifo.getTargetFill());

    // After the start-up fill, the signal is continuous: no jumps bigger than
    // a 500 Hz sine can make between two samples at 44.1 kHz.
    const size_t start = 44100;   // skip the first second
    float maxStep = 0.0f, peak = 0.0f;
    for (size_t i = start + 1; i < outL.size(); ++i)
    {
        maxStep = juce::jmax (maxStep, std::abs (outL[i] - outL[i - 1]));
        peak = juce::jmax (peak, std::abs (outL[i]));
    }
    const float expectedStep = (float) (0.5 * juce::MathConstants<double>::twoPi * freq / 44100.0);
    CHECK (maxStep < expectedStep * 1.1f);
    CHECK_NEAR (peak, 0.5, 0.01);
}


// An instrument that only notes down the MIDI it is given.
class NoteSpy : public juce::AudioProcessor
{
public:
    NoteSpy() : AudioProcessor (BusesProperties().withOutput ("Out", juce::AudioChannelSet::stereo(), true)) {}
    const juce::String getName() const override { return "Spy"; }
    void prepareToPlay (double, int) override {}
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer& m) override
    {
        b.clear();
        for (const auto meta : m)
            messages.push_back (meta.getMessage());
    }
    double getTailLengthSeconds() const override { return 0; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override {}
    void setStateInformation (const void*, int) override {}

    bool got (bool on, int note) const
    {
        for (auto& m : messages)
            if ((on ? m.isNoteOn() : m.isNoteOff()) && m.getNoteNumber() == note)
                return true;
        return false;
    }
    bool gotController (int cc) const
    {
        for (auto& m : messages)
            if (m.isController() && m.getControllerNumber() == cc)
                return true;
        return false;
    }
    std::vector<juce::MidiMessage> messages;
};

static void testMainStage (const juce::File& temp)
{
    std::cout << "MainStage\n";
    Project p;
    PluginHost host;
    AudioEngine engine (p, host);
    PatchSet set;
    set.id = Project::newId();
    set.name = "Opener";
    p.concert.sets.push_back (set);
    const auto aId = p.addPatch (p.concert.sets[0], "Split").id;   // references die when the next patch is added
    const auto bId = p.addPatch (p.concert.sets[0], "Piano").id;
    auto* patchA = p.concert.findPatch (aId);
    auto* patchB = p.concert.findPatch (bId);
    CHECK (patchA != nullptr && patchB != nullptr && patchA->strips.size() == 1);
    if (patchA == nullptr || patchB == nullptr)
        return;
    auto& upper = p.addPatchStrip (*patchA, Track::Type::instrument);
    auto& lower = *p.findTrack (patchA->strips[0]);
    lower.highKey = 59;
    lower.transpose = -12;
    upper.lowKey = 60;
    auto& piano = *p.findTrack (patchB->strips[0]);
    CHECK (p.tracks.empty() && p.patchStrips.size() == 3);   // patch strips are not tracks
    p.changed (true);

    auto spy = [&engine] (Track& t)
    {
        auto s = std::make_unique<NoteSpy>();
        auto* raw = s.get();
        engine.setSlotProcessor (t, -1, std::move (s), "spy", {});
        return raw;
    };
    auto* lowSpy = spy (lower);
    auto* upSpy = spy (upper);
    auto* pianoSpy = spy (piano);

    FakeDevice dev;
    engine.audioDeviceAboutToStart (&dev);
    engine.rebuildSnapshot();
    engine.setPerformMode (true);
    p.concert.activePatchId = aId;
    engine.setActivePatch (patchA);
    juce::AudioBuffer<float> ins (18, 256), outs (18, 256);
    ins.clear();
    auto run = [&] (int blocks)
    {
        for (int i = 0; i < blocks; ++i)
            engine.audioDeviceIOCallbackWithContext (ins.getArrayOfReadPointers(), 18, outs.getArrayOfWritePointers(), 18, 256, {});
    };
    run (2);
    engine.injectMidi (juce::MidiMessage::noteOn (1, 48, 0.8f));   // below the split
    engine.injectMidi (juce::MidiMessage::noteOn (1, 72, 0.8f));   // above it
    run (4);
    CHECK (lowSpy->got (true, 36));      // transposed down an octave
    CHECK (! lowSpy->got (true, 72) && ! lowSpy->got (true, 48));
    CHECK (upSpy->got (true, 72) && ! upSpy->got (true, 48));
    CHECK (pianoSpy->messages.empty());  // not the active patch

    // Change patch with keys held: the note-offs still reach the old patch.
    p.concert.activePatchId = bId;
    engine.setActivePatch (patchB);
    engine.injectMidi (juce::MidiMessage::noteOff (1, 48));
    engine.injectMidi (juce::MidiMessage::noteOn (1, 50, 0.8f));
    run (4);
    CHECK (lowSpy->got (false, 36));
    CHECK (! lowSpy->got (true, 38));
    CHECK (pianoSpy->got (true, 50));
    CHECK (! pianoSpy->got (false, 48));

    // A controller mapped to a screen control is kept from the instruments,
    // and reaches the screen controls.
    engine.takeControlMessages();
    engine.setControllerBlocked (1, true);
    engine.injectMidi (juce::MidiMessage::controllerEvent (1, 1, 100));
    engine.injectMidi (juce::MidiMessage::controllerEvent (1, 7, 90));
    run (4);
    CHECK (! pianoSpy->gotController (1));
    CHECK (pianoSpy->gotController (7));
    bool sawCC1 = false;
    for (auto& m : engine.takeControlMessages())
        sawCC1 = sawCC1 || (! m.programChange && m.controller == 1 && m.value == 100);
    CHECK (sawCC1);

    // Out of Perform mode the patch strips are silent to the keyboard.
    engine.setPerformMode (false);
    pianoSpy->messages.clear();
    engine.injectMidi (juce::MidiMessage::noteOn (1, 64, 0.8f));
    run (4);
    CHECK (! pianoSpy->got (true, 64));
    engine.audioDeviceStopped();

    // Save and load: sets, patches, strips with their ranges, controls and mappings.
    p.concert.addDefaultControls();
    ControlTarget t;
    t.kind = ControlTarget::Kind::pluginParameter;
    t.strip = 1;
    t.parameter = 3;
    patchA->mappings[p.concert.controls[0].id] = t;
    patchA->playbackMarker = 0;
    patchA->startPlayback = true;
    patchA->tempo = 132.0;
    p.concert.controls[1].midiCC = 21;
    juce::String error;
    auto file = temp.getChildFile ("Concert").getChildFile ("Concert.thinkin");
    CHECK (ProjectFile::save (p, file, false, error));
    Project q;
    CHECK (ProjectFile::load (q, file, error));
    CHECK (q.concert.sets.size() == 1 && q.concert.allPatches().size() == 2);
    CHECK (q.patchStrips.size() == 3);
    if (auto* qa = q.concert.findPatch (aId))
    {
        CHECK (qa->name == "Split" && qa->strips.size() == 2 && qa->startPlayback && qa->playbackMarker == 0);
        CHECK_NEAR (qa->tempo, 132.0, 1e-9);
        auto* ql = q.findTrack (qa->strips[0]);
        CHECK (ql != nullptr && ql->highKey == 59 && ql->transpose == -12 && ql->lowKey == 0);
        auto it = qa->mappings.find (p.concert.controls[0].id);
        CHECK (it != qa->mappings.end() && it->second.kind == ControlTarget::Kind::pluginParameter
               && it->second.strip == 1 && it->second.parameter == 3);
    }
    else
        CHECK (false);
    CHECK (q.concert.controls.size() == p.concert.controls.size());
    if (q.concert.controls.size() > 1)
        CHECK (q.concert.controls[1].midiCC == 21);
    CHECK (q.concert.activePatchId == bId);

    // Undo brings a deleted patch (and its strips) back.
    q.beginEdit ("Delete Patch");
    q.removePatch (aId);
    CHECK (q.concert.allPatches().size() == 1 && q.patchStrips.size() == 1);
    CHECK (q.undo());
    CHECK (q.concert.allPatches().size() == 2 && q.patchStrips.size() == 3);
}

int main (int argc, char** argv)
{
    juce::ignoreUnused (argc, argv);
    juce::ScopedJuceInitialiser_GUI init;   // processors need the message manager
    auto temp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("thinkin-tests");
    temp.deleteRecursively();
    temp.createDirectory();

    testModelAndUndo();
    testPlist();
    testMidiRoundTrip (temp);
    testProjectFile (temp);
    testStemsRoundTrip (temp);
    testOutputRouting (temp);
    testSendsAndBuses (temp);
    testDriftFifo();
    testDmx (temp);
    testDmxPianoRoll (temp);
    testVideo (temp);
    testMainStage (temp);
    testLogicPackage();
    testAaf (temp);

    std::cout << "\n" << (checks - failures) << " of " << checks << " checks passed\n";
    return failures == 0 ? 0 : 1;
}
