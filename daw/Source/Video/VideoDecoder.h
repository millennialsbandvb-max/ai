#pragma once

#include <juce_graphics/juce_graphics.h>

namespace thinkin
{

// Reads the frames of a movie file. Windows uses Media Foundation (MP4/H.264,
// MOV, WMV, AVI... whatever Windows can play); other systems use ffmpeg if it
// is installed. One decoder is used from one thread at a time.
class VideoDecoder
{
public:
    virtual ~VideoDecoder() = default;

    static std::unique_ptr<VideoDecoder> open (const juce::File&, juce::String& error);
    static bool isVideoFile (const juce::File&);
    static juce::String fileWildcard();   // for file choosers

    int getWidth() const          { return width; }
    int getHeight() const         { return height; }
    double getDuration() const    { return duration; }
    double getFrameRate() const   { return frameRate; }

    // Goes to the key frame at or before `seconds`; the next frames read follow it.
    virtual bool seek (double seconds) = 0;
    // Reads the next frame into `image` (ARGB, width x height). False at the end.
    virtual bool readNext (juce::Image& image, double& frameSeconds) = 0;

    // The frame showing at `seconds`: seeks, then reads up to it.
    bool readFrameAt (double seconds, juce::Image& image, double& frameSeconds);

protected:
    int width = 0, height = 0;
    double duration = 0.0, frameRate = 25.0;
};

} // namespace thinkin
