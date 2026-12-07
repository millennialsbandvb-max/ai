#pragma once

#include "../Video/VideoEngine.h"
#include "Theme.h"

namespace thinkin
{

// Shows the video tracks: the Movie window (Logic's floating movie window) and a
// borderless full-screen window on every other display a track is sent to.
class VideoOutputs : private juce::Timer
{
public:
    explicit VideoOutputs (VideoEngine&);
    ~VideoOutputs() override;

    void showMovieWindow (bool show);
    bool isMovieWindowShowing() const;

    // Full screen on the display thinkin itself is on would hide it, so that one waits for this.
    void setMainDisplayAllowed (bool);
    bool isMainDisplayAllowed() const { return mainAllowed; }

    class Surface;

private:
    class MovieWindow;
    class FullScreen;
    void timerCallback() override;

    VideoEngine& video;
    std::unique_ptr<MovieWindow> movie;
    std::map<int, std::unique_ptr<FullScreen>> screens;
    bool mainAllowed = false, movieClosedByUser = false;
};

} // namespace thinkin
