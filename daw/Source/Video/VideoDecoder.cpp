#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
 #include <mfapi.h>
 #include <mfidl.h>
 #include <mfreadwrite.h>
 #include <mferror.h>
 #include <propvarutil.h>
 #pragma comment (lib, "mfplat.lib")
 #pragma comment (lib, "mfreadwrite.lib")
 #pragma comment (lib, "mfuuid.lib")
 #pragma comment (lib, "ole32.lib")
 #pragma comment (lib, "propsys.lib")
#endif

#include "VideoDecoder.h"
#include <juce_core/juce_core.h>

namespace thinkin
{

bool VideoDecoder::isVideoFile (const juce::File& f)
{
    return f.hasFileExtension ("mp4;mov;m4v;avi;wmv;mkv;mpg;mpeg;webm;3gp");
}

juce::String VideoDecoder::fileWildcard() { return "*.mp4;*.mov;*.m4v;*.avi;*.wmv;*.mkv;*.mpg;*.mpeg;*.webm"; }

bool VideoDecoder::readFrameAt (double seconds, juce::Image& image, double& frameSeconds)
{
    if (! seek (seconds))
        return false;
    const double frameLength = 1.0 / juce::jmax (1.0, frameRate);
    bool any = false;
    for (int guard = 0; guard < 2000; ++guard)   // a long GOP can mean many frames
    {
        if (! readNext (image, frameSeconds))
            return any;
        any = true;
        if (frameSeconds + frameLength > seconds + 1e-4)
            return true;
    }
    return any;
}

#if JUCE_WINDOWS
//==============================================================================
// Media Foundation: the Source Reader decodes and converts to 32-bit RGB.
namespace
{
    template <typename T> void release (T*& p) { if (p != nullptr) { p->Release(); p = nullptr; } }

    // Media Foundation needs COM on every thread that uses it.
    struct ComOnThisThread
    {
        ComOnThisThread()  { ok = SUCCEEDED (CoInitializeEx (nullptr, COINIT_MULTITHREADED)); }
        ~ComOnThisThread() { if (ok) CoUninitialize(); }
        bool ok = false;
    };

    struct MFStartupOnce
    {
        MFStartupOnce()  { ok = SUCCEEDED (MFStartup (MF_VERSION, MFSTARTUP_LITE)); }
        ~MFStartupOnce() { if (ok) MFShutdown(); }
        bool ok = false;
    };

    class MediaFoundationDecoder : public VideoDecoder
    {
    public:
        ~MediaFoundationDecoder() override { release (reader); }

        bool open (const juce::File& file, juce::String& error)
        {
            thread_local ComOnThisThread com;   // fails harmlessly where COM is already set up (the message thread)
            static MFStartupOnce startup;
            if (! startup.ok)
            {
                error = "Media Foundation is not available on this PC (Windows N editions need the Media Feature Pack).";
                return false;
            }
            for (const bool advanced : { true, false })
            {
                release (reader);
                IMFAttributes* attributes = nullptr;
                if (FAILED (MFCreateAttributes (&attributes, 2)))
                    return false;
                attributes->SetUINT32 (advanced ? MF_SOURCE_READER_ENABLE_ADVANCED_VIDEO_PROCESSING
                                                : MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
                const HRESULT hr = MFCreateSourceReaderFromURL (file.getFullPathName().toWideCharPointer(), attributes, &reader);
                release (attributes);
                if (FAILED (hr) || reader == nullptr)
                {
                    error = "Windows cannot open \"" + file.getFileName() + "\" (it may need a codec, or the file is damaged).";
                    return false;
                }
                reader->SetStreamSelection ((DWORD) MF_SOURCE_READER_ALL_STREAMS, FALSE);
                reader->SetStreamSelection ((DWORD) MF_SOURCE_READER_FIRST_VIDEO_STREAM, TRUE);

                IMFMediaType* wanted = nullptr;
                MFCreateMediaType (&wanted);
                wanted->SetGUID (MF_MT_MAJOR_TYPE, MFMediaType_Video);
                wanted->SetGUID (MF_MT_SUBTYPE, MFVideoFormat_RGB32);
                const HRESULT set = reader->SetCurrentMediaType ((DWORD) MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, wanted);
                release (wanted);
                if (SUCCEEDED (set))
                    break;
                if (! advanced)
                {
                    error = "\"" + file.getFileName() + "\" has no video Windows can decode.";
                    return false;
                }
            }

            IMFMediaType* current = nullptr;
            if (FAILED (reader->GetCurrentMediaType ((DWORD) MF_SOURCE_READER_FIRST_VIDEO_STREAM, &current)))
                return false;
            UINT32 w = 0, h = 0, num = 0, den = 0;
            MFGetAttributeSize (current, MF_MT_FRAME_SIZE, &w, &h);
            if (SUCCEEDED (MFGetAttributeRatio (current, MF_MT_FRAME_RATE, &num, &den)) && den > 0 && num > 0)
                frameRate = (double) num / (double) den;
            UINT32 s = 0;
            stride = SUCCEEDED (current->GetUINT32 (MF_MT_DEFAULT_STRIDE, &s)) ? (LONG) (INT32) s : (LONG) w * 4;
            // The picture may be padded (1088 lines for 1080p): show the real area.
            MFVideoArea area {};
            UINT32 size = 0;
            if (SUCCEEDED (current->GetBlob (MF_MT_MINIMUM_DISPLAY_APERTURE, (UINT8*) &area, sizeof (area), &size)))
            {
                visibleW = (int) area.Area.cx;
                visibleH = (int) area.Area.cy;
            }
            release (current);
            bufferW = (int) w;
            bufferH = (int) h;
            width = visibleW > 0 ? juce::jmin (visibleW, bufferW) : bufferW;
            height = visibleH > 0 ? juce::jmin (visibleH, bufferH) : bufferH;

            PROPVARIANT var;
            PropVariantInit (&var);
            if (SUCCEEDED (reader->GetPresentationAttribute ((DWORD) MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &var)))
                duration = (double) var.uhVal.QuadPart / 1.0e7;
            PropVariantClear (&var);
            if (width <= 0 || height <= 0)
            {
                error = "\"" + file.getFileName() + "\" has no picture size.";
                return false;
            }
            return true;
        }

        bool seek (double seconds) override
        {
            PROPVARIANT var;
            PropVariantInit (&var);
            var.vt = VT_I8;
            var.hVal.QuadPart = (LONGLONG) (juce::jmax (0.0, seconds) * 1.0e7);
            const HRESULT hr = reader->SetCurrentPosition (GUID_NULL, var);
            PropVariantClear (&var);
            return SUCCEEDED (hr);
        }

        bool readNext (juce::Image& image, double& frameSeconds) override
        {
            for (int tries = 0; tries < 100; ++tries)
            {
                DWORD streamIndex = 0, flags = 0;
                LONGLONG time = 0;
                IMFSample* sample = nullptr;
                if (FAILED (reader->ReadSample ((DWORD) MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, &streamIndex, &flags, &time, &sample)))
                    return false;
                if ((flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0)
                {
                    release (sample);
                    return false;
                }
                if (sample == nullptr)
                    continue;   // a gap or format change: read on

                IMFMediaBuffer* buffer = nullptr;
                bool ok = false;
                if (SUCCEEDED (sample->ConvertToContiguousBuffer (&buffer)))
                {
                    BYTE* data = nullptr;
                    DWORD length = 0;
                    if (SUCCEEDED (buffer->Lock (&data, nullptr, &length)))
                    {
                        if (! image.isValid() || image.getWidth() != width || image.getHeight() != height)
                            image = juce::Image (juce::Image::ARGB, width, height, false, juce::SoftwareImageType());
                        const LONG absStride = stride < 0 ? -stride : stride;
                        if ((DWORD) (absStride * (bufferH - 1) + width * 4) <= length)
                        {
                            juce::Image::BitmapData bd (image, juce::Image::BitmapData::writeOnly);
                            for (int y = 0; y < height; ++y)
                            {
                                const BYTE* src = stride >= 0 ? data + (size_t) y * absStride
                                                              : data + (size_t) (bufferH - 1 - y) * absStride;
                                auto* dst = bd.getLinePointer (y);
                                memcpy (dst, src, (size_t) width * 4);
                                for (int x = 0; x < width; ++x)
                                    dst[x * 4 + 3] = 0xff;   // RGB32 leaves alpha undefined
                            }
                            ok = true;
                        }
                        buffer->Unlock();
                    }
                }
                release (buffer);
                release (sample);
                frameSeconds = (double) time / 1.0e7;
                return ok;
            }
            return false;
        }

    private:
        IMFSourceReader* reader = nullptr;
        LONG stride = 0;
        int bufferW = 0, bufferH = 0, visibleW = 0, visibleH = 0;
    };
}
#endif

//==============================================================================
// ffmpeg: used where Media Foundation is not (and for the tests on Linux).
namespace
{
    juce::String findTool (const juce::String& name)
    {
        for (auto dir : { "/usr/bin/", "/usr/local/bin/", "/opt/homebrew/bin/" })
            if (juce::File (dir + name).existsAsFile())
                return dir + name;
        return {};
    }

    class FfmpegDecoder : public VideoDecoder
    {
    public:
        bool open (const juce::File& f, juce::String& error)
        {
            file = f;
            ffmpeg = findTool ("ffmpeg");
            const auto ffprobe = findTool ("ffprobe");
            if (ffmpeg.isEmpty() || ffprobe.isEmpty())
            {
                error = "Video needs ffmpeg on this system.";
                return false;
            }
            juce::ChildProcess probe;
            if (! probe.start (juce::StringArray { ffprobe, "-v", "error", "-select_streams", "v:0", "-show_entries",
                                                   "stream=width,height,r_frame_rate:format=duration", "-of", "json",
                                                   f.getFullPathName() }))
                return false;
            const auto json = juce::JSON::parse (probe.readAllProcessOutput());
            auto stream = json["streams"][0];
            width = (int) stream["width"];
            height = (int) stream["height"];
            const auto rate = stream["r_frame_rate"].toString();
            if (rate.contains ("/") && rate.fromFirstOccurrenceOf ("/", false, false).getDoubleValue() > 0)
                frameRate = rate.upToFirstOccurrenceOf ("/", false, false).getDoubleValue()
                          / rate.fromFirstOccurrenceOf ("/", false, false).getDoubleValue();
            duration = json["format"]["duration"].toString().getDoubleValue();
            if (width <= 0 || height <= 0)
            {
                error = "\"" + f.getFileName() + "\" has no video ffmpeg can read.";
                return false;
            }
            return true;
        }

        bool seek (double seconds) override
        {
            process = std::make_unique<juce::ChildProcess>();
            nextTime = juce::jmax (0.0, seconds);
            return process->start (juce::StringArray { ffmpeg, "-v", "error", "-ss", juce::String (nextTime, 4), "-i",
                                                       file.getFullPathName(), "-an", "-f", "rawvideo", "-pix_fmt", "bgra", "-" },
                                   juce::ChildProcess::wantStdOut);
        }

        bool readNext (juce::Image& image, double& frameSeconds) override
        {
            if (process == nullptr && ! seek (0.0))
                return false;
            const int bytes = width * height * 4;
            buffer.ensureSize ((size_t) bytes);
            int got = 0;
            while (got < bytes)
            {
                const int n = process->readProcessOutput (static_cast<char*> (buffer.getData()) + got, bytes - got);
                if (n <= 0)
                    return false;
                got += n;
            }
            if (! image.isValid() || image.getWidth() != width || image.getHeight() != height)
                image = juce::Image (juce::Image::ARGB, width, height, false, juce::SoftwareImageType());
            juce::Image::BitmapData bd (image, juce::Image::BitmapData::writeOnly);
            for (int y = 0; y < height; ++y)
                memcpy (bd.getLinePointer (y), static_cast<const char*> (buffer.getData()) + (size_t) y * width * 4, (size_t) width * 4);
            frameSeconds = nextTime;
            nextTime += 1.0 / juce::jmax (1.0, frameRate);
            return true;
        }

    private:
        juce::File file;
        juce::String ffmpeg;
        std::unique_ptr<juce::ChildProcess> process;
        juce::MemoryBlock buffer;
        double nextTime = 0.0;
    };
}

std::unique_ptr<VideoDecoder> VideoDecoder::open (const juce::File& file, juce::String& error)
{
    if (! file.existsAsFile())
    {
        error = "Movie not found: " + file.getFullPathName();
        return nullptr;
    }
   #if JUCE_WINDOWS
    {
        auto d = std::make_unique<MediaFoundationDecoder>();
        if (d->open (file, error))
            return d;
    }
   #endif
    auto d = std::make_unique<FfmpegDecoder>();
    juce::String ffError;
    if (d->open (file, ffError))
        return d;
    if (error.isEmpty())
        error = ffError;
    return nullptr;
}

} // namespace thinkin
