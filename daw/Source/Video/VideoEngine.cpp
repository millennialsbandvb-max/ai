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

private:
    void run() override
    {
        juce::Image work;
        juce::File currentFile;
        std::unique_ptr<VideoDecoder> decoder;
        double lastFrame = -1.0e9, lastTarget = -1.0e9;
        bool atEnd = false;

        while (! threadShouldExit())
        {
            std::vector<Clip> c;
            double secondsPerBeat;
            {
                std::lock_guard<std::mutex> g (lock);
                c = clips;
                secondsPerBeat = spb;
            }
            const double beat = engine.getPositionBeats();
            const auto* clip = clipAt (c, beat);
            if (clip == nullptr)
            {
                {
                    std::lock_guard<std::mutex> g (lock);
                    showing = false;
                }
                wait (15);
                continue;
            }
            if (clip->file != currentFile)
            {
                currentFile = clip->file;
                juce::String error;
                decoder = VideoDecoder::open (currentFile, error);
                lastFrame = lastTarget = -1.0e9;
                atEnd = false;
            }
            if (decoder == nullptr)
            {
                wait (100);
                continue;
            }

            const double target = clip->offsetSeconds + (beat - clip->startBeat) * secondsPerBeat;
            const double frameLength = 1.0 / juce::jmax (1.0, decoder->getFrameRate());
            const bool onCurrentFrame = target >= lastFrame && target < lastFrame + frameLength;
            if (! onCurrentFrame && std::abs (target - lastTarget) > 1e-6)
            {
                if (work.isValid() && work.getReferenceCount() > 1)
                    work = {};   // a window is still drawing it: decode into a fresh one
                double t = lastFrame;
                bool ok = false;
                if (target > lastFrame && target - lastFrame < 1.0 && ! atEnd)
                {
                    // Playing: read on, dropping frames if we fell behind.
                    while (! threadShouldExit())
                    {
                        if (! decoder->readNext (work, t)) { atEnd = true; break; }
                        ok = true;
                        if (t + frameLength > target)
                            break;
                    }
                }
                else
                {
                    ok = decoder->readFrameAt (target, work, t);
                    atEnd = ! ok;
                }
                if (ok)
                {
                    lastFrame = t;
                    std::lock_guard<std::mutex> g (lock);
                    std::swap (published, work);
                    showing = true;
                }
                lastTarget = target;
            }
            else
            {
                std::lock_guard<std::mutex> g (lock);
                showing = published.isValid();
            }
            wait (engine.isPlaying() ? 4 : 15);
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
            layers.push_back ({ *it, p->second->getOpacity(), p->second->getFrame() });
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

VideoEngine::Layer VideoEngine::getTrackLayer (const juce::String& trackId) const
{
    if (auto p = players.find (trackId); p != players.end())
        return { trackId, p->second->getOpacity(), p->second->getFrame() };
    return { trackId, 1.0f, {} };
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
