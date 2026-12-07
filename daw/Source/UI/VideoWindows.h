#pragma once

#include "../Video/VideoEngine.h"
#include "Theme.h"
#include <set>

namespace thinkin
{

// Shows the video tracks: every track sent to "Movie Window" gets its own
// floating movie window (titled with the track's name), and every display a
// track is sent to gets a borderless full-screen window.
class VideoOutputs : private juce::Timer
{
public:
    explicit VideoOutputs (VideoEngine&);
    ~VideoOutputs() override;

    void showMovieWindow (bool show);          // all the tracks' movie windows
    bool isMovieWindowShowing() const;         // any of them
    void showTrackWindow (const juce::String& trackId);   // one track's (or brings its display up)

    // Full screen on the display thinkin itself is on would hide it, so that one waits for this.
    void setMainDisplayAllowed (bool);
    bool isMainDisplayAllowed() const { return mainAllowed; }

    class Surface;

private:
    class MovieWindow;
    class FullScreen;
    void timerCallback() override;

    VideoEngine& video;
    std::map<juce::String, std::unique_ptr<MovieWindow>> movies;   // by track id
    std::set<juce::String> closedByUser;
    std::map<juce::String, juce::Rectangle<int>> lastBounds;      // where a closed window was
    std::map<int, std::unique_ptr<FullScreen>> screens;
    bool mainAllowed = false;
    void openWindow (const juce::String& trackId);
};

} // namespace thinkin
