#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <codecapi.h>
#include <propvarutil.h>
#include <wrl/client.h>
#include "Mp4Writer.h"

#pragma comment (lib, "mfplat.lib")
#pragma comment (lib, "mfreadwrite.lib")
#pragma comment (lib, "mfuuid.lib")
#pragma comment (lib, "ole32.lib")
#pragma comment (lib, "propsys.lib")

using Microsoft::WRL::ComPtr;

namespace
{
    juce::String hr (const char* what, HRESULT h)
    {
        return juce::String (what) + " (0x" + juce::String::toHexString ((int) h).paddedLeft ('0', 8) + ")";
    }

    /** COM und Media Foundation für die Lebensdauer eines Objekts auf diesem Thread. */
    struct MfSession
    {
        bool com = false, mf = false;
        MfSession()
        {
            const HRESULT c = CoInitializeEx (nullptr, COINIT_MULTITHREADED);
            com = SUCCEEDED (c);   // S_FALSE: war schon an, trotzdem einmal abmelden
            mf = SUCCEEDED (MFStartup (MF_VERSION, MFSTARTUP_FULL));
        }
        ~MfSession()
        {
            if (mf)  MFShutdown();
            if (com) CoUninitialize();
        }
    };

    inline uint8_t clamp8 (float v)   { return (uint8_t) juce::jlimit (0, 255, (int) (v + 0.5f)); }
}

struct Mp4Writer::Impl
{
    std::unique_ptr<MfSession> session;
    ComPtr<IMFSinkWriter> writer;
    DWORD video = 0, audio = 0;
    std::vector<int16_t> pcm;
};

Mp4Writer::Mp4Writer() = default;
Mp4Writer::~Mp4Writer()   { abort(); }

bool Mp4Writer::open (const juce::File& file, const Options& o)
{
    abort();
    options = o;
    options.width &= ~1;
    options.height &= ~1;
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

    impl = std::make_unique<Impl>();
    impl->session = std::make_unique<MfSession>();
    if (! impl->session->mf)
    {
        lastError = "Media Foundation is not available";
        impl = nullptr;
        return false;
    }

    file.deleteFile();
    file.getParentDirectory().createDirectory();

    ComPtr<IMFAttributes> attrs;
    MFCreateAttributes (&attrs, 3);
    attrs->SetUINT32 (MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, FALSE);
    attrs->SetUINT32 (MF_SINK_WRITER_DISABLE_THROTTLING, TRUE);
    attrs->SetGUID (MF_TRANSCODE_CONTAINERTYPE, MFTranscodeContainerType_MPEG4);

    HRESULT h = MFCreateSinkWriterFromURL (file.getFullPathName().toWideCharPointer(), nullptr, attrs.Get(), &impl->writer);
    if (FAILED (h)) { lastError = hr ("MFCreateSinkWriterFromURL", h); impl = nullptr; return false; }

    const UINT32 w = (UINT32) options.width, ht = (UINT32) options.height, fps = (UINT32) options.fps;

    // Video: H.264 raus, NV12 rein
    {
        ComPtr<IMFMediaType> out, in;
        MFCreateMediaType (&out);
        out->SetGUID (MF_MT_MAJOR_TYPE, MFMediaType_Video);
        out->SetGUID (MF_MT_SUBTYPE, MFVideoFormat_H264);
        out->SetUINT32 (MF_MT_AVG_BITRATE, (UINT32) options.videoBitrate);
        out->SetUINT32 (MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        out->SetUINT32 (MF_MT_MPEG2_PROFILE, eAVEncH264VProfile_High);
        MFSetAttributeSize (out.Get(), MF_MT_FRAME_SIZE, w, ht);
        MFSetAttributeRatio (out.Get(), MF_MT_FRAME_RATE, fps, 1);
        MFSetAttributeRatio (out.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
        h = impl->writer->AddStream (out.Get(), &impl->video);
        if (FAILED (h)) { lastError = hr ("H.264 stream", h); impl = nullptr; return false; }

        MFCreateMediaType (&in);
        in->SetGUID (MF_MT_MAJOR_TYPE, MFMediaType_Video);
        in->SetGUID (MF_MT_SUBTYPE, MFVideoFormat_NV12);
        in->SetUINT32 (MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        in->SetUINT32 (MF_MT_DEFAULT_STRIDE, w);
        in->SetUINT32 (MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709);
        in->SetUINT32 (MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235);
        MFSetAttributeSize (in.Get(), MF_MT_FRAME_SIZE, w, ht);
        MFSetAttributeRatio (in.Get(), MF_MT_FRAME_RATE, fps, 1);
        MFSetAttributeRatio (in.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
        h = impl->writer->SetInputMediaType (impl->video, in.Get(), nullptr);
        if (FAILED (h)) { lastError = hr ("H.264 encoder input", h); impl = nullptr; return false; }
    }

    // Audio: AAC raus, PCM 16 bit rein
    {
        const UINT32 sr = (UINT32) options.sampleRate, ch = (UINT32) juce::jlimit (1, 2, options.channels);
        ComPtr<IMFMediaType> out, in;
        MFCreateMediaType (&out);
        out->SetGUID (MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        out->SetGUID (MF_MT_SUBTYPE, MFAudioFormat_AAC);
        out->SetUINT32 (MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        out->SetUINT32 (MF_MT_AUDIO_SAMPLES_PER_SECOND, sr);
        out->SetUINT32 (MF_MT_AUDIO_NUM_CHANNELS, ch);
        out->SetUINT32 (MF_MT_AUDIO_AVG_BYTES_PER_SECOND, (UINT32) options.audioBytesPerSecond);
        h = impl->writer->AddStream (out.Get(), &impl->audio);
        if (FAILED (h)) { lastError = hr ("AAC stream", h); impl = nullptr; return false; }

        MFCreateMediaType (&in);
        in->SetGUID (MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        in->SetGUID (MF_MT_SUBTYPE, MFAudioFormat_PCM);
        in->SetUINT32 (MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        in->SetUINT32 (MF_MT_AUDIO_SAMPLES_PER_SECOND, sr);
        in->SetUINT32 (MF_MT_AUDIO_NUM_CHANNELS, ch);
        in->SetUINT32 (MF_MT_AUDIO_BLOCK_ALIGNMENT, ch * 2);
        in->SetUINT32 (MF_MT_AUDIO_AVG_BYTES_PER_SECOND, sr * ch * 2);
        h = impl->writer->SetInputMediaType (impl->audio, in.Get(), nullptr);
        if (FAILED (h)) { lastError = hr ("AAC encoder input", h); impl = nullptr; return false; }
    }

    h = impl->writer->BeginWriting();
    if (FAILED (h)) { lastError = hr ("BeginWriting", h); impl = nullptr; return false; }
    frames = audioSamples = 0;
    lastError.clear();
    return true;
}

bool Mp4Writer::writeFrame (const uint8_t* bgra, int stride)
{
    if (impl == nullptr || impl->writer == nullptr)
        return false;
    const int w = options.width, h = options.height;
    const DWORD size = (DWORD) (w * h * 3 / 2);

    ComPtr<IMFMediaBuffer> buffer;
    if (FAILED (MFCreateMemoryBuffer (size, &buffer)))
        return false;
    BYTE* dst = nullptr;
    buffer->Lock (&dst, nullptr, nullptr);

    // BGRA -> NV12, BT.709, begrenzter Bereich (16-235 / 16-240)
    uint8_t* yPlane = dst;
    uint8_t* uv = dst + (size_t) w * (size_t) h;
    for (int y = 0; y < h; y += 2)
    {
        const uint8_t* r0 = bgra + (size_t) y * (size_t) stride;
        const uint8_t* r1 = r0 + stride;
        uint8_t* y0 = yPlane + (size_t) y * (size_t) w;
        uint8_t* y1 = y0 + w;
        uint8_t* c = uv + (size_t) (y / 2) * (size_t) w;
        for (int x = 0; x < w; x += 2)
        {
            float sb = 0.0f, sg = 0.0f, sr = 0.0f;
            const uint8_t* px[4] { r0 + x * 4, r0 + x * 4 + 4, r1 + x * 4, r1 + x * 4 + 4 };
            uint8_t* yy[4] { y0 + x, y0 + x + 1, y1 + x, y1 + x + 1 };
            for (int k = 0; k < 4; ++k)
            {
                const float B = px[k][0], G = px[k][1], R = px[k][2];
                *yy[k] = clamp8 (16.0f + (0.2126f * R + 0.7152f * G + 0.0722f * B) * (219.0f / 255.0f));
                sb += B; sg += G; sr += R;
            }
            sb *= 0.25f; sg *= 0.25f; sr *= 0.25f;
            c[x]     = clamp8 (128.0f + (-0.1146f * sr - 0.3854f * sg + 0.5f * sb) * (224.0f / 255.0f));
            c[x + 1] = clamp8 (128.0f + (0.5f * sr - 0.4542f * sg - 0.0458f * sb) * (224.0f / 255.0f));
        }
    }
    buffer->Unlock();
    buffer->SetCurrentLength (size);

    ComPtr<IMFSample> sample;
    MFCreateSample (&sample);
    sample->AddBuffer (buffer.Get());
    const LONGLONG t0 = (LONGLONG) (frames * 10000000LL / options.fps);
    const LONGLONG t1 = (LONGLONG) ((frames + 1) * 10000000LL / options.fps);
    sample->SetSampleTime (t0);
    sample->SetSampleDuration (t1 - t0);
    const HRESULT h2 = impl->writer->WriteSample (impl->video, sample.Get());
    if (FAILED (h2))
    {
        lastError = hr ("WriteSample video", h2);
        return false;
    }
    ++frames;
    return true;
}

bool Mp4Writer::writeAudio (const float* const* chans, int numChannels, int numSamples)
{
    if (impl == nullptr || impl->writer == nullptr || numSamples <= 0)
        return impl != nullptr;
    const int ch = juce::jlimit (1, 2, options.channels);
    impl->pcm.resize ((size_t) (numSamples * ch));
    for (int i = 0; i < numSamples; ++i)
        for (int c = 0; c < ch; ++c)
        {
            const float v = chans[juce::jmin (c, numChannels - 1)][i];
            impl->pcm[(size_t) (i * ch + c)] = (int16_t) juce::jlimit (-32768, 32767, (int) std::lrint (v * 32767.0f));
        }

    const DWORD bytes = (DWORD) (impl->pcm.size() * sizeof (int16_t));
    ComPtr<IMFMediaBuffer> buffer;
    if (FAILED (MFCreateMemoryBuffer (bytes, &buffer)))
        return false;
    BYTE* dst = nullptr;
    buffer->Lock (&dst, nullptr, nullptr);
    std::memcpy (dst, impl->pcm.data(), bytes);
    buffer->Unlock();
    buffer->SetCurrentLength (bytes);

    ComPtr<IMFSample> sample;
    MFCreateSample (&sample);
    sample->AddBuffer (buffer.Get());
    const LONGLONG t0 = (LONGLONG) (audioSamples * 10000000LL / options.sampleRate);
    const LONGLONG t1 = (LONGLONG) ((audioSamples + numSamples) * 10000000LL / options.sampleRate);
    sample->SetSampleTime (t0);
    sample->SetSampleDuration (t1 - t0);
    const HRESULT h = impl->writer->WriteSample (impl->audio, sample.Get());
    if (FAILED (h))
    {
        lastError = hr ("WriteSample audio", h);
        return false;
    }
    audioSamples += numSamples;
    return true;
}

bool Mp4Writer::finish()
{
    if (impl == nullptr || impl->writer == nullptr)
        return false;
    const HRESULT h = impl->writer->Finalize();
    impl->writer.Reset();
    impl = nullptr;
    if (FAILED (h))
    {
        lastError = hr ("Finalize", h);
        return false;
    }
    return true;
}

void Mp4Writer::abort()
{
    if (impl != nullptr)
    {
        impl->writer.Reset();
        impl = nullptr;
    }
}

Mp4Writer::Probe Mp4Writer::probe (const juce::File& file)
{
    Probe p;
    MfSession session;
    if (! session.mf)
    {
        p.error = "Media Foundation is not available";
        return p;
    }
    ComPtr<IMFSourceReader> reader;
    HRESULT h = MFCreateSourceReaderFromURL (file.getFullPathName().toWideCharPointer(), nullptr, &reader);
    if (FAILED (h))
    {
        p.error = hr ("MFCreateSourceReaderFromURL", h);
        return p;
    }
    PROPVARIANT var;
    PropVariantInit (&var);
    if (SUCCEEDED (reader->GetPresentationAttribute ((DWORD) MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &var)))
        p.seconds = (double) var.uhVal.QuadPart / 1.0e7;
    PropVariantClear (&var);

    ComPtr<IMFMediaType> vt;
    if (SUCCEEDED (reader->GetNativeMediaType ((DWORD) MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, &vt)))
    {
        p.hasVideo = true;
        UINT32 w = 0, ht = 0, num = 0, den = 1;
        MFGetAttributeSize (vt.Get(), MF_MT_FRAME_SIZE, &w, &ht);
        MFGetAttributeRatio (vt.Get(), MF_MT_FRAME_RATE, &num, &den);
        p.width = (int) w;
        p.height = (int) ht;
        p.fps = den > 0 ? (double) num / den : 0.0;
        GUID sub {};
        vt->GetGUID (MF_MT_SUBTYPE, &sub);
        p.videoCodec = sub == MFVideoFormat_H264 ? "H.264" : "other";
    }
    ComPtr<IMFMediaType> at;
    if (SUCCEEDED (reader->GetNativeMediaType ((DWORD) MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, &at)))
    {
        p.hasAudio = true;
        GUID sub {};
        at->GetGUID (MF_MT_SUBTYPE, &sub);
        p.audioCodec = sub == MFAudioFormat_AAC ? "AAC" : "other";
    }
    p.ok = p.hasVideo && p.seconds > 0.0;
    return p;
}
