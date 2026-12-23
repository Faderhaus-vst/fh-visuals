// MP4-Datei (H.264 + AAC) unter Linux über das ffmpeg des Systems. Windows: Mp4Writer.cpp (Media Foundation).
//
// Das Bild geht sofort durch ffmpeg in eine Zwischendatei neben dem Ziel, der Ton als PCM in eine zweite.
// finish() fügt beide zusammen (Bild ohne neue Kompression).

#include "Mp4Writer.h"
#include "FfmpegProcess.h"

struct Mp4Writer::Impl
{
    juce::File target, videoFile, audioFile;
    FfmpegProcess video;
    std::unique_ptr<juce::FileOutputStream> audio;
    std::vector<int16_t> pcm;
    ~Impl()
    {
        video.kill();
        audio.reset();
        videoFile.deleteFile();
        audioFile.deleteFile();
    }
};

Mp4Writer::Mp4Writer() = default;
Mp4Writer::~Mp4Writer()   { abort(); }

bool Mp4Writer::open (const juce::File& file, const Options& o)
{
    abort();
    options = o;
    options.width &= ~1;
    options.height &= ~1;
    options.channels = juce::jlimit (1, 2, options.channels);
    if (options.sampleRate != 44100 && options.sampleRate != 48000)
    {
        lastError = "AAC needs 44100 or 48000 Hz";
        return false;
    }
    if (options.videoBitrate <= 0)
    {
        const bool big = options.height > 720;
        options.videoBitrate = big ? (options.fps > 30 ? 16000000 : 12000000) : (options.fps > 30 ? 9000000 : 6500000);
    }

    const auto encoder = FfmpegProcess::h264Encoder();
    if (encoder.isEmpty())
    {
        lastError = FfmpegProcess::output ({ "ffmpeg", "-version" }).isEmpty() ? juce::String (FfmpegProcess::missing())
                                                                               : juce::String ("This ffmpeg cannot write H.264 (libx264 or libopenh264 is missing)");
        return false;
    }

    file.deleteFile();
    file.getParentDirectory().createDirectory();
    impl = std::make_unique<Impl>();
    impl->target = file;
    impl->videoFile = file.getSiblingFile ("." + file.getFileNameWithoutExtension() + ".video.mp4");
    impl->audioFile = file.getSiblingFile ("." + file.getFileNameWithoutExtension() + ".audio.pcm");
    impl->audioFile.deleteFile();
    impl->audio = impl->audioFile.createOutputStream();

    juce::StringArray args { "ffmpeg", "-y", "-v", "error", "-f", "rawvideo", "-pix_fmt", "bgra",
                             "-s", juce::String (options.width) + "x" + juce::String (options.height), "-r", juce::String (options.fps), "-i", "pipe:0",
                             "-vf", "scale=out_color_matrix=bt709:out_range=tv,format=yuv420p",
                             "-colorspace", "bt709", "-color_primaries", "bt709", "-color_trc", "bt709", "-color_range", "tv",
                             "-c:v", encoder, "-b:v", juce::String (options.videoBitrate), "-r", juce::String (options.fps) };
    if (encoder == "libx264")
        args.addArray ({ "-profile:v", "high", "-preset", "fast" });
    args.add ("file:" + impl->videoFile.getFullPathName());

    if (impl->audio == nullptr || ! impl->video.start (args, FfmpegProcess::Direction::write))
    {
        lastError = impl->audio == nullptr ? juce::String ("Cannot write to this folder") : juce::String (FfmpegProcess::missing());
        impl = nullptr;
        return false;
    }
    frames = audioSamples = 0;
    lastError.clear();
    return true;
}

bool Mp4Writer::writeFrame (const uint8_t* bgra, int stride)
{
    if (impl == nullptr)
        return false;
    const size_t row = (size_t) options.width * 4;
    bool ok = true;
    if ((size_t) stride == row)
        ok = impl->video.write (bgra, row * (size_t) options.height);
    else
        for (int y = 0; y < options.height && ok; ++y)
            ok = impl->video.write (bgra + (size_t) y * (size_t) stride, row);
    if (! ok)
    {
        lastError = "ffmpeg stopped while writing the video";
        return false;
    }
    ++frames;
    return true;
}

bool Mp4Writer::writeAudio (const float* const* chans, int numChannels, int numSamples)
{
    if (impl == nullptr || numSamples <= 0)
        return impl != nullptr;
    const int ch = options.channels;
    impl->pcm.resize ((size_t) (numSamples * ch));
    for (int i = 0; i < numSamples; ++i)
        for (int c = 0; c < ch; ++c)
            impl->pcm[(size_t) (i * ch + c)] = (int16_t) juce::jlimit (-32768, 32767, (int) std::lrint (chans[juce::jmin (c, numChannels - 1)][i] * 32767.0f));
    if (! impl->audio->write (impl->pcm.data(), impl->pcm.size() * sizeof (int16_t)))
    {
        lastError = "Could not write the audio (disk full?)";
        return false;
    }
    audioSamples += numSamples;
    return true;
}

bool Mp4Writer::finish()
{
    if (impl == nullptr)
        return false;
    bool ok = impl->video.finish();
    impl->audio->flush();
    ok = ok && impl->audio->getStatus().wasOk();
    impl->audio.reset();

    if (ok)
    {
        juce::StringArray args { "ffmpeg", "-y", "-v", "error", "-i", "file:" + impl->videoFile.getFullPathName() };
        if (audioSamples > 0)
            args.addArray ({ "-f", "s16le", "-ar", juce::String (options.sampleRate), "-ac", juce::String (options.channels),
                             "-i", "file:" + impl->audioFile.getFullPathName(), "-c:a", "aac", "-b:a", juce::String (options.audioBytesPerSecond * 8) });
        args.addArray ({ "-c:v", "copy", "-movflags", "+faststart", "file:" + impl->target.getFullPathName() });
        FfmpegProcess mux;
        ok = mux.start (args, FfmpegProcess::Direction::write) && mux.finish();
    }
    if (! ok)
    {
        lastError = "ffmpeg could not finish the file";
        impl->target.deleteFile();
    }
    impl = nullptr;
    return ok;
}

void Mp4Writer::abort()   { impl = nullptr; }

Mp4Writer::Probe Mp4Writer::probe (const juce::File& file)
{
    const auto info = FfmpegProcess::inspect (file);
    Probe p;
    p.hasVideo = info.hasVideo;
    p.hasAudio = info.hasAudio;
    p.width = info.width;
    p.height = info.height;
    p.fps = info.fps;
    p.seconds = info.seconds;
    p.videoCodec = info.videoCodec == "h264" ? "H.264" : "other";
    p.audioCodec = info.audioCodec == "aac" ? "AAC" : "other";
    p.ok = info.ok && info.seconds > 0.0;
    if (! p.ok) p.error = "ffprobe could not read the file";
    return p;
}
