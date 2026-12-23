// Video lesen unter Linux über das ffmpeg des Systems. Windows: VideoReader.cpp (Media Foundation).
// ffmpeg liefert ein festes Bildraster; Sprünge starten es an der passenden Stelle neu.

#include "VideoReader.h"
#include "FfmpegProcess.h"
#include <cmath>

namespace fhvis
{
    struct VideoReader::Impl
    {
        FfmpegProcess process;
        double fps = 30.0, nextTime = 0.0;
    };

    VideoReader::VideoReader() = default;
    VideoReader::~VideoReader()   { close(); }

    void VideoReader::close()   { impl.reset(); currentPts = nextPts = -1.0; }

    bool VideoReader::open (const juce::File& f, juce::String& error)
    {
        close();
        const auto info = FfmpegProcess::inspect (f);
        if (! info.ok)
        {
            error = FfmpegProcess::output ({ "ffprobe", "-version" }).isEmpty() ? juce::String (FfmpegProcess::missing())
                                                                                : juce::String ("Could not open video");
            return false;
        }
        impl = std::make_unique<Impl>();
        impl->fps = info.fps > 0.0 ? juce::jlimit (1.0, 60.0, info.fps) : 30.0;
        frameW = info.width;
        frameH = info.height;
        durationSec = info.seconds > 0.0 ? info.seconds : 1.0;
        file = f;
        return true;
    }

    bool VideoReader::seek (double seconds)
    {
        const double start = std::floor (seconds * impl->fps + 1.0e-6) / impl->fps;
        currentPts = nextPts = -1.0;
        impl->nextTime = start;
        return impl->process.start ({ "ffmpeg", "-v", "error", "-noautorotate", "-ss", juce::String (start, 6), "-i", "file:" + file.getFullPathName(),
                                      "-an", "-sn", "-vf", "fps=" + juce::String (impl->fps, 6) + ",scale=" + juce::String (frameW) + ":" + juce::String (frameH),
                                      "-f", "rawvideo", "-pix_fmt", "bgra", "pipe:1" }, FfmpegProcess::Direction::read);
    }

    bool VideoReader::readNext (std::vector<uint8_t>& bgra)
    {
        bgra.resize ((size_t) frameW * (size_t) frameH * 4);
        if (! impl->process.isRunning() || ! impl->process.read (bgra.data(), bgra.size()))
            return false;
        currentPts = impl->nextTime;
        impl->nextTime += 1.0 / impl->fps;
        return true;
    }

    bool VideoReader::frameAt (double seconds, std::vector<uint8_t>& bgra, int& w, int& h)
    {
        if (impl == nullptr)
            return false;
        const double t = std::fmod (std::max (0.0, seconds), durationSec);
        const double frame = 1.0 / impl->fps;
        w = frameW; h = frameH;

        bool got = false;
        if (currentPts < 0.0 || t + 0.001 < currentPts || t > currentPts + 2.0)
        {
            seek (t);
            if (! readNext (bgra))
            {
                seek (0.0);   // hinter dem letzten Bild
                return readNext (bgra);
            }
            got = true;
        }
        for (int guard = 0; currentPts + frame <= t + 1.0e-6 && guard < 240; ++guard)
        {
            if (! readNext (bgra))
                return got;   // letztes Bild stehen lassen, bis die Schleife vorn beginnt
            got = true;
        }
        return got;
    }
}
