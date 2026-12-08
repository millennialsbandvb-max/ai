#pragma once

#include "../Model/Project.h"
#include "VideoDecoder.h"
#include <juce_events/juce_events.h>
#include <map>
#include <set>
#include <mutex>

namespace thinkin
{

class AudioEngine;

// Keeps a picture ready for every video track, following the playhead. Each
// track decodes on its own thread; windows pick the frames up and draw them.
class VideoEngine : private Project::Listener, private juce::AsyncUpdater
{
public:
    VideoEngine (Project&, AudioEngine&);
    ~VideoEngine() override;

    struct Layer
    {
        juce::String trackId;
        float opacity = 1.0f;
        juce::Image frame;   // invalid where the track has no region under the playhead
        double time = 0.0;   // where in the movie the frame is (seconds)
    };
    // The layers going to one screen (0 = the Movie window, n = display n), bottom first.
    std::vector<Layer> getLayers (int display) const;
    std::set<int> getDisplaysInUse() const;   // with at least one video track routed there
    // Every video track has its own movie window: the tracks sent to it, top first.
    std::vector<juce::String> getMovieWindowTracks() const;
    Layer getTrackLayer (const juce::String& trackId) const;
    // Changes when the picture for a screen (or one track's window) changes.
    juce::uint64 getFrameSerial (int display, const juce::String& trackId = {}) const;
    juce::String getTrackName (const juce::String& trackId) const;   // message thread
    bool hasVideo() const;

    // Small pictures for the regions in the tracks area. May be invalid while they are made.
    juce::Image getThumbnail (const juce::File&, double seconds);
    std::function<void()> onThumbnailsChanged;   // called on the message thread

    // What a region on the timeline shows, worked out from the playhead.
    struct Clip { double startBeat = 0, endBeat = 0, offsetSeconds = 0; juce::File file; };
    static const Clip* clipAt (const std::vector<Clip>& clips, double beat);

private:
    class TrackPlayer;
    class ThumbnailMaker;

    void projectChanged (bool) override { rebuild(); }
    void handleAsyncUpdate() override { if (onThumbnailsChanged) onThumbnailsChanged(); }
    void rebuild();

    Project& project;
    AudioEngine& engine;
    std::map<juce::String, std::unique_ptr<TrackPlayer>> players;
    std::vector<juce::String> order;   // track ids, top of the track list first
    std::unique_ptr<ThumbnailMaker> thumbnails;
};

} // namespace thinkin
