#include "VideoWindows.h"

namespace thinkin
{

// Draws the layers for one screen, each fitted inside it, lower tracks first.
class VideoOutputs::Surface : public juce::Component
{
public:
    Surface (VideoEngine& v, int d) : video (v), display (d) { setOpaque (true); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colours::black);
        bool any = false;
        for (auto& layer : video.getLayers (display))
        {
            if (! layer.frame.isValid())
                continue;
            any = true;
            const auto fitted = juce::RectanglePlacement (juce::RectanglePlacement::centred)
                                    .appliedTo (layer.frame.getBounds().toFloat(), getLocalBounds().toFloat());
            g.setOpacity (juce::jlimit (0.0f, 1.0f, layer.opacity));
            g.setImageResamplingQuality (juce::Graphics::mediumResamplingQuality);
            g.drawImage (layer.frame, fitted);
        }
        if (! any && display == 0)
        {
            g.setOpacity (1.0f);
            g.setColour (juce::Colours::white.withAlpha (0.35f));
            g.setFont (theme::font (13.0f));
            g.drawText ("No picture at the playhead", getLocalBounds(), juce::Justification::centred);
        }
    }

private:
    VideoEngine& video;
    int display;
};

class VideoOutputs::MovieWindow : public juce::DocumentWindow
{
public:
    MovieWindow (VideoEngine& v, std::function<void()> closed)
        : juce::DocumentWindow ("Movie", juce::Colours::black, juce::DocumentWindow::closeButton), onClosed (std::move (closed))
    {
        setUsingNativeTitleBar (true);
        setContentOwned (new Surface (v, 0), false);
        setResizable (true, true);
        setResizeLimits (160, 90, 8000, 5000);
        centreWithSize (640, 360);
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
    startTimerHz (30);
}

VideoOutputs::~VideoOutputs()
{
    stopTimer();
    screens.clear();
    movie.reset();
}

void VideoOutputs::showMovieWindow (bool show)
{
    movieClosedByUser = ! show;
    if (show && movie == nullptr)
        movie = std::make_unique<MovieWindow> (video, [this] { movieClosedByUser = true; });
    if (movie != nullptr)
        movie->setVisible (show);
}

bool VideoOutputs::isMovieWindowShowing() const { return movie != nullptr && movie->isVisible(); }

void VideoOutputs::setMainDisplayAllowed (bool allowed)
{
    mainAllowed = allowed;
    timerCallback();
}

void VideoOutputs::timerCallback()
{
    const auto used = video.getDisplaysInUse();

    // Open the Movie window the first time a track plays there, as Logic does when a movie is opened.
    if (used.count (0) > 0 && movie == nullptr && ! movieClosedByUser)
        showMovieWindow (true);
    if (movie != nullptr && movie->isVisible())
        movie->getContentComponent()->repaint();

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
    for (auto& [d, s] : screens)
        s->surface.repaint();
}

} // namespace thinkin
