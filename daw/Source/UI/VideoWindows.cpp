#include "VideoWindows.h"

namespace thinkin
{

// Draws the layers for one screen, each fitted inside it, lower tracks first.
class VideoOutputs::Surface : public juce::Component
{
public:
    Surface (VideoEngine& v, int d, juce::String track = {}) : video (v), display (d), trackId (std::move (track))
    {
        setOpaque (true);
    }

    void paint (juce::Graphics& g) override
    {
        // Black wherever there is no picture at the playhead.
        g.fillAll (juce::Colours::black);
        // A track's own movie window shows just that track, at full strength.
        auto layers = trackId.isNotEmpty() ? std::vector<VideoEngine::Layer> { video.getTrackLayer (trackId) }
                                           : video.getLayers (display);
        if (trackId.isNotEmpty())
            layers.front().opacity = 1.0f;
        g.setImageResamplingQuality (juce::Graphics::mediumResamplingQuality);
        for (auto& layer : layers)
        {
            if (! layer.frame.isValid() || layer.opacity <= 0.0f)
                continue;
            const auto fitted = juce::RectanglePlacement (juce::RectanglePlacement::centred)
                                    .appliedTo (layer.frame.getBounds().toFloat(), getLocalBounds().toFloat());
            g.setOpacity (juce::jlimit (0.0f, 1.0f, layer.opacity));
            g.drawImage (layer.frame, fitted);
        }
    }

private:
    // Checked at every screen refresh: redraws only when a new frame is up,
    // so each frame shows for the right number of refreshes.
    void onVBlank()
    {
        const auto serial = video.getFrameSerial (display, trackId);
        if (serial != lastSerial)
        {
            lastSerial = serial;
            repaint();
        }
    }

    VideoEngine& video;
    int display;
    juce::String trackId;
    juce::uint64 lastSerial = 0;
    juce::VBlankAttachment vblank { this, [this] { onVBlank(); } };
};

class VideoOutputs::MovieWindow : public juce::DocumentWindow
{
public:
    MovieWindow (VideoEngine& v, const juce::String& track, std::function<void()> closed)
        : juce::DocumentWindow ("Movie: " + v.getTrackName (track), juce::Colours::black,
                                juce::DocumentWindow::closeButton | juce::DocumentWindow::maximiseButton),
          onClosed (std::move (closed))
    {
        setUsingNativeTitleBar (true);
        setContentOwned (new Surface (v, 0, track), false);
        setResizable (true, true);
        setResizeLimits (160, 90, 8000, 5000);
        setSize (640, 360);
        setAlwaysOnTop (true);   // stays visible over the tracks area, like Logic's movie window
    }
    void closeButtonPressed() override { setVisible (false); if (onClosed) onClosed(); }
    std::function<void()> onClosed;
};

class VideoOutputs::FullScreen : public juce::Component
{
public:
    FullScreen (VideoEngine& v, int d, juce::Rectangle<int> area, std::function<void()> escape)
        : surface (v, d), onEscape (std::move (escape))
    {
        setOpaque (true);
        addAndMakeVisible (surface);
        setBounds (area);
        addToDesktop (juce::ComponentPeer::windowIsTemporary);   // no frame, no taskbar button
        setAlwaysOnTop (true);
        setVisible (true);
    }
    void resized() override { surface.setBounds (getLocalBounds()); }
    void paint (juce::Graphics& g) override { g.fillAll (juce::Colours::black); }
    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k == juce::KeyPress::escapeKey && onEscape)
        {
            onEscape();
            return true;
        }
        return false;
    }
    Surface surface;
    std::function<void()> onEscape;
};

VideoOutputs::VideoOutputs (VideoEngine& v) : video (v)
{
    startTimerHz (5);   // opens and closes windows; the pictures redraw themselves
}

VideoOutputs::~VideoOutputs()
{
    stopTimer();
    screens.clear();
    movies.clear();
}

void VideoOutputs::openWindow (const juce::String& trackId)
{
    closedByUser.erase (trackId);
    auto& w = movies[trackId];
    if (w == nullptr)
    {
        w = std::make_unique<MovieWindow> (video, trackId, [this, trackId]
        {
            // Closed by hand: stays closed until asked for again.
            closedByUser.insert (trackId);
            if (auto it = movies.find (trackId); it != movies.end())
                lastBounds[trackId] = it->second->getBounds();
        });
        if (auto b = lastBounds.find (trackId); b != lastBounds.end())
            w->setBounds (b->second);
        else
        {
            // Cascade new windows so they do not hide each other.
            const int n = (int) movies.size() - 1;
            auto area = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->userArea;
            w->setTopLeftPosition (area.getX() + 80 + (n % 6) * 40 + (n / 6) * 300, area.getY() + 80 + (n % 6) * 40);
        }
    }
    w->setVisible (true);
    w->toFront (false);
}

void VideoOutputs::showMovieWindow (bool show)
{
    for (auto& id : video.getMovieWindowTracks())
    {
        if (show)
            openWindow (id);
        else
            closedByUser.insert (id);
    }
    if (! show)
        for (auto& [id, w] : movies)
        {
            lastBounds[id] = w->getBounds();
            w->setVisible (false);
        }
}

bool VideoOutputs::isMovieWindowShowing() const
{
    for (auto& [id, w] : movies)
        if (w->isVisible())
            return true;
    return false;
}

void VideoOutputs::showTrackWindow (const juce::String& trackId)
{
    for (auto& id : video.getMovieWindowTracks())
        if (id == trackId)
        {
            openWindow (id);
            return;
        }
    // Sent to a display: bring its full-screen window to the front.
    timerCallback();
    for (auto& [d, s] : screens)
        s->toFront (false);
}

void VideoOutputs::setMainDisplayAllowed (bool allowed)
{
    mainAllowed = allowed;
    timerCallback();
}

void VideoOutputs::timerCallback()
{
    const auto used = video.getDisplaysInUse();

    // A window for every track sent to the movie window: it opens the first
    // time, as Logic's does when a movie is opened, and goes with the track.
    const auto tracks = video.getMovieWindowTracks();
    const std::set<juce::String> wanted (tracks.begin(), tracks.end());
    for (auto it = movies.begin(); it != movies.end();)
    {
        if (wanted.count (it->first) == 0)
        {
            lastBounds[it->first] = it->second->getBounds();
            it = movies.erase (it);
        }
        else
            ++it;
    }
    for (auto& id : tracks)
        if (movies.count (id) == 0 && closedByUser.count (id) == 0)
            openWindow (id);
    for (auto& [id, w] : movies)
        if (w->isVisible())
        {
            const auto title = "Movie: " + video.getTrackName (id);
            if (w->getName() != title)
                w->setName (title);
        }

    const auto& displays = juce::Desktop::getInstance().getDisplays().displays;
    for (auto it = screens.begin(); it != screens.end();)
    {
        const int d = it->first;
        const bool keep = used.count (d) > 0 && d <= (int) displays.size()
                          && (! displays[(size_t) d - 1].isMain || mainAllowed)
                          && it->second->getBounds() == displays[(size_t) d - 1].totalArea;
        it = keep ? std::next (it) : screens.erase (it);
    }
    for (int d : used)
    {
        if (d <= 0 || d > (int) displays.size() || screens.count (d) > 0)
            continue;
        if (displays[(size_t) d - 1].isMain && ! mainAllowed)
            continue;
        screens[d] = std::make_unique<FullScreen> (video, d, displays[(size_t) d - 1].totalArea,
                                                   [this] { juce::MessageManager::callAsync ([this] { setMainDisplayAllowed (false); }); });
    }
}

} // namespace thinkin
