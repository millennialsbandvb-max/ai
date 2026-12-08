#include "VideoEngine.h"
#include "../Engine/AudioEngine.h"
#include <set>

namespace thinkin
{

const VideoEngine::Clip* VideoEngine::clipAt (const std::vector<Clip>& clips, double beat)
{
    const Clip* found = nullptr;
    for (auto& c : clips)   // later regions sit on top of earlier ones
        if (beat >= c.startBeat && beat < c.endBeat)
            found = &c;
    return found;
}

//==============================================================================
class VideoEngine::TrackPlayer : public juce::Thread
{
public:
    TrackPlayer (AudioEngine& e, const juce::String& id) : juce::Thread ("Video " + id), engine (e) { startThread(); }
    ~TrackPlayer() override { stopThread (3000); }

    void setClips (std::vector<Clip> c, double secondsPerBeat, int display, float opacity)
    {
        std::lock_guard<std::mutex> g (lock);
        clips = std::move (c);
        spb = secondsPerBeat;
        displayIndex = display;
        alpha = opacity;
        notify();
    }

    int getDisplay() const  { std::lock_guard<std::mutex> g (lock); return displayIndex; }
    float getOpacity() const { std::lock_guard<std::mutex> g (lock); return alpha; }
    juce::Image getFrame() const { std::lock_guard<std::mutex> g (lock); return showing ? published : juce::Image(); }
    double getFrameTime() const  { std::lock_guard<std::mutex> g (lock); return shownTime; }
    // Goes up every time a different picture (or none) is shown, so windows
    // only redraw when there is something new.
    juce::uint64 getSerial() const { return serial.load(); }

private:
    void publish (juce::Image& image, double frameTime)
    {
        std::lock_guard<std::mutex> g (lock);
        std::swap (published, image);
        showing = true;
        shownTime = frameTime;
        ++serial;
    }

    void hide()
    {
        std::lock_guard<std::mutex> g (lock);
        if (showing)
        {
            showing = false;
            ++serial;
        }
    }

    // A buffer to decode into that no window is drawing.
    static void makeWritable (juce::Image& image)
    {
        if (image.isValid() && image.getReferenceCount() > 1)
            image = {};
    }

    void run() override
    {
        juce::File currentFile;
        std::unique_ptr<VideoDecoder> decoder;
        // The frame after the one showing, decoded ahead so it goes up on time.
        juce::Image next, spare;
        double nextTime = 0.0, shownAt = -1.0e9;
        bool haveNext = false, atEnd = false;
        double lastTarget = -1.0e9;

        auto readAhead = [&]
        {
            makeWritable (spare);
            double t = 0.0;
            haveNext = ! atEnd && decoder->readNext (spare, t);
            if (haveNext)
            {
                std::swap (next, spare);
                nextTime = t;
            }
            else
                atEnd = true;
        };

        while (! threadShouldExit())
        {
            std::vector<Clip> c;
            double secondsPerBeat;
            {
                std::lock_guard<std::mutex> g (lock);
                c = clips;
                secondsPerBeat = spb;
            }
            const bool playing = engine.isPlaying();
            const double beat = engine.getSmoothPositionBeats();
            const auto* clip = clipAt (c, beat);
            if (clip == nullptr)
            {
                hide();
                lastTarget = shownAt = -1.0e9;
                wait (playing ? 2 : 15);
                continue;
            }
            if (clip->file != currentFile)
            {
                currentFile = clip->file;
                juce::String error;
                decoder = VideoDecoder::open (currentFile, error);
                shownAt = lastTarget = -1.0e9;
                haveNext = atEnd = false;
            }
            if (decoder == nullptr)
            {
                hide();
                wait (100);
                continue;
            }

            double target = clip->offsetSeconds + (beat - clip->startBeat) * secondsPerBeat;
            // The smoothed playhead can step back a hair when the audio catches up: hold still.
            if (playing && target < lastTarget && lastTarget - target < 0.1)
                target = lastTarget;
            const double frameLength = 1.0 / juce::jmax (1.0, decoder->getFrameRate());
            if (target < 0.0 || (decoder->getDuration() > 0.0 && target >= decoder->getDuration()))
            {
                // Before or after the movie: black, as where there is no region.
                hide();
                lastTarget = shownAt = -1.0e9;
                haveNext = atEnd = false;
                wait (playing ? 2 : 15);
                continue;
            }
            const bool continuous = target >= shownAt - 1e-6 && target - shownAt < 1.0;

            if (! continuous || ! haveNext && ! atEnd && target >= shownAt + frameLength)
            {
                // A jump (or the start): find the frame and decode the one after it.
                if (std::abs (target - lastTarget) > 1e-6 || shownAt < -1.0e8)
                {
                    makeWritable (spare);
                    double t = 0.0;
                    atEnd = false;
                    if (decoder->readFrameAt (target, spare, t))
                    {
                        shownAt = t;
                        publish (spare, t);
                        readAhead();
                    }
                    else
                    {
                        atEnd = true;
                        haveNext = false;
                    }
                }
            }
            else if (haveNext && target >= nextTime - 0.002)
            {
                // Fell behind? Drop frames until the one for now.
                while (haveNext && target >= nextTime + frameLength && ! threadShouldExit())
                    readAhead();
                if (haveNext)
                {
                    shownAt = nextTime;
                    publish (next, nextTime);
                    std::swap (next, spare);   // the old picture becomes the spare buffer
                    haveNext = false;
                    readAhead();
                }
            }
            lastTarget = target;
            // Sleep until the next frame is due (the decode for it is already done).
            if (playing && haveNext)
            {
                const double ms = (nextTime - target) * 1000.0 - 1.0;
                wait (juce::jlimit (1, 10, (int) ms));
            }
            else
                wait (playing ? 2 : 10);
        }
    }

    AudioEngine& engine;
    mutable std::mutex lock;
    std::vector<Clip> clips;
    double spb = 0.5;
    int displayIndex = 0;
    float alpha = 1.0f;
    juce::Image published;
    bool showing = false;
    double shownTime = 0.0;
    std::atomic<juce::uint64> serial { 0 };
};

//==============================================================================
class VideoEngine::ThumbnailMaker : public juce::Thread
{
public:
    explicit ThumbnailMaker (juce::AsyncUpdater& u) : juce::Thread ("Video thumbnails"), updater (u) { startThread(); }
    ~ThumbnailMaker() override { stopThread (5000); }

    juce::Image get (const juce::File& f, double seconds)
    {
        std::lock_guard<std::mutex> g (lock);
        auto& e = entries[f.getFullPathName()];
        if (! e.queued)
        {
            e.queued = true;
            queue.push_back (f);
            notify();
        }
        if (e.frames.empty() || e.interval <= 0.0)
            return {};
        int i = juce::jlimit (0, (int) e.frames.size() - 1, (int) std::floor (seconds / e.interval));
        // Nearest one already made.
        for (int d = 0; d < (int) e.frames.size(); ++d)
        {
            if (i - d >= 0 && e.frames[(size_t) (i - d)].isValid()) return e.frames[(size_t) (i - d)];
            if (i + d < (int) e.frames.size() && e.frames[(size_t) (i + d)].isValid()) return e.frames[(size_t) (i + d)];
        }
        return {};
    }

private:
    struct Entry { bool queued = false; double interval = 0.0; std::vector<juce::Image> frames; };

    void run() override
    {
        while (! threadShouldExit())
        {
            juce::File next;
            {
                std::lock_guard<std::mutex> g (lock);
                if (! queue.empty())
                {
                    next = queue.front();
                    queue.erase (queue.begin());
                }
            }
            if (next == juce::File())
            {
                wait (200);
                continue;
            }
            juce::String error;
            auto decoder = VideoDecoder::open (next, error);
            if (decoder == nullptr)
                continue;
            const double interval = juce::jmax (1.0, decoder->getDuration() / 300.0);
            const int count = juce::jmax (1, (int) std::ceil (decoder->getDuration() / interval));
            {
                std::lock_guard<std::mutex> g (lock);
                auto& e = entries[next.getFullPathName()];
                e.interval = interval;
                e.frames.assign ((size_t) count, {});
            }
            // Coarse to fine, so the whole region fills in quickly and then sharpens.
            for (int step : { 16, 4, 1 })
                for (int i = 0; i < count && ! threadShouldExit(); i += step)
                {
                    {
                        std::lock_guard<std::mutex> g (lock);
                        if (entries[next.getFullPathName()].frames[(size_t) i].isValid())
                            continue;
                    }
                    juce::Image frame;
                    double t = 0;
                    if (! decoder->readFrameAt (i * interval, frame, t))
                        continue;
                    const int w = 160, h = juce::jmax (1, frame.getHeight() * w / juce::jmax (1, frame.getWidth()));
                    auto small = frame.rescaled (w, h, juce::Graphics::mediumResamplingQuality);
                    {
                        std::lock_guard<std::mutex> g (lock);
                        entries[next.getFullPathName()].frames[(size_t) i] = small;
                    }
                    if (i % 8 == 0)
                        updater.triggerAsyncUpdate();
                }
            updater.triggerAsyncUpdate();
        }
    }

    juce::AsyncUpdater& updater;
    std::mutex lock;
    std::map<juce::String, Entry> entries;
    std::vector<juce::File> queue;
};

//==============================================================================
VideoEngine::VideoEngine (Project& p, AudioEngine& e) : project (p), engine (e)
{
    thumbnails = std::make_unique<ThumbnailMaker> (static_cast<juce::AsyncUpdater&> (*this));
    project.addListener (this);
    rebuild();
}

VideoEngine::~VideoEngine()
{
    project.removeListener (this);
    cancelPendingUpdate();
    players.clear();
    thumbnails.reset();
}

void VideoEngine::rebuild()
{
    std::set<juce::String> seen;
    order.clear();
    bool anySolo = false;
    for (auto& t : project.tracks)
        anySolo = anySolo || (t->type == Track::Type::video && t->solo);
    for (auto& t : project.tracks)
    {
        if (t->type != Track::Type::video)
            continue;
        std::vector<Clip> clips;
        if (! t->mute && (! anySolo || t->solo))
            for (auto& r : t->regions)
                if (r.kind == Region::Kind::video && ! r.muted)
                    clips.push_back ({ r.startBeat, r.endBeat(), r.sourceOffsetSeconds, r.videoFile });
        auto& player = players[t->id];
        if (player == nullptr)
            player = std::make_unique<TrackPlayer> (engine, t->id);
        player->setClips (std::move (clips), project.secondsPerBeat(), t->videoDisplay, t->videoOpacity);
        seen.insert (t->id);
        order.push_back (t->id);
    }
    for (auto it = players.begin(); it != players.end();)
        it = seen.count (it->first) > 0 ? std::next (it) : players.erase (it);
}

std::vector<VideoEngine::Layer> VideoEngine::getLayers (int display) const
{
    std::vector<Layer> layers;
    for (auto it = order.rbegin(); it != order.rend(); ++it)   // bottom of the list is drawn first
        if (auto p = players.find (*it); p != players.end() && p->second->getDisplay() == display)
            layers.push_back ({ *it, p->second->getOpacity(), p->second->getFrame(), p->second->getFrameTime() });
    return layers;
}

std::set<int> VideoEngine::getDisplaysInUse() const
{
    std::set<int> s;
    for (auto& [id, p] : players)
        s.insert (p->getDisplay());
    return s;
}

std::vector<juce::String> VideoEngine::getMovieWindowTracks() const
{
    std::vector<juce::String> ids;
    for (auto& id : order)
        if (auto p = players.find (id); p != players.end() && p->second->getDisplay() == 0)
            ids.push_back (id);
    return ids;
}

juce::uint64 VideoEngine::getFrameSerial (int display, const juce::String& trackId) const
{
    // Changes when any picture going to this window changes, or a track comes or goes.
    juce::uint64 sum = (juce::uint64) players.size() * 1000003u;
    for (auto& [id, p] : players)
        if (trackId.isNotEmpty() ? id == trackId : p->getDisplay() == display)
            sum += p->getSerial() * 31u + std::hash<std::string>() (id.toStdString());
    return sum;
}

VideoEngine::Layer VideoEngine::getTrackLayer (const juce::String& trackId) const
{
    if (auto p = players.find (trackId); p != players.end())
        return { trackId, p->second->getOpacity(), p->second->getFrame(), p->second->getFrameTime() };
    return { trackId, 1.0f, {}, 0.0 };
}

juce::String VideoEngine::getTrackName (const juce::String& trackId) const
{
    if (auto* t = project.findTrack (trackId))
        return t->name;
    return {};
}

bool VideoEngine::hasVideo() const { return ! players.empty(); }

juce::Image VideoEngine::getThumbnail (const juce::File& f, double seconds)
{
    return thumbnails->get (f, seconds);
}

} // namespace thinkin
