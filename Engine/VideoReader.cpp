#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <propvarutil.h>
#include "VideoReader.h"

#pragma comment (lib, "mfplat.lib")
#pragma comment (lib, "mfreadwrite.lib")
#pragma comment (lib, "mfuuid.lib")
#pragma comment (lib, "propsys.lib")
#pragma comment (lib, "ole32.lib")

namespace fhvis
{
    template <typename T> static void safeRelease (T*& p) { if (p != nullptr) { p->Release(); p = nullptr; } }

    struct VideoReader::Impl
    {
        IMFSourceReader* reader = nullptr;
        bool mfStarted = false, comInit = false;
        LONG stride = 0;
        ~Impl()
        {
            safeRelease (reader);
            if (mfStarted) MFShutdown();
            if (comInit) CoUninitialize();
        }
    };

    VideoReader::VideoReader() = default;
    VideoReader::~VideoReader()   { close(); }

    void VideoReader::close()   { impl.reset(); currentPts = nextPts = -1.0; }

    bool VideoReader::open (const juce::File& f, juce::String& error)
    {
        close();
        impl = std::make_unique<Impl>();
        const HRESULT co = CoInitializeEx (nullptr, COINIT_MULTITHREADED);
        impl->comInit = SUCCEEDED (co);
        if (FAILED (MFStartup (MF_VERSION))) { error = "Media Foundation unavailable"; impl.reset(); return false; }
        impl->mfStarted = true;

        IMFAttributes* attr = nullptr;
        MFCreateAttributes (&attr, 2);
        attr->SetUINT32 (MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
        const auto path = f.getFullPathName();
        HRESULT hr = MFCreateSourceReaderFromURL (path.toWideCharPointer(), attr, &impl->reader);
        safeRelease (attr);
        if (FAILED (hr)) { error = "Could not open video"; impl.reset(); return false; }

        impl->reader->SetStreamSelection ((DWORD) MF_SOURCE_READER_ALL_STREAMS, FALSE);
        impl->reader->SetStreamSelection ((DWORD) MF_SOURCE_READER_FIRST_VIDEO_STREAM, TRUE);
        IMFMediaType* type = nullptr;
        MFCreateMediaType (&type);
        type->SetGUID (MF_MT_MAJOR_TYPE, MFMediaType_Video);
        type->SetGUID (MF_MT_SUBTYPE, MFVideoFormat_RGB32);
        hr = impl->reader->SetCurrentMediaType ((DWORD) MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, type);
        safeRelease (type);
        if (FAILED (hr)) { error = "Video format not supported"; impl.reset(); return false; }

        IMFMediaType* cur = nullptr;
        impl->reader->GetCurrentMediaType ((DWORD) MF_SOURCE_READER_FIRST_VIDEO_STREAM, &cur);
        UINT32 w = 0, h = 0;
        MFGetAttributeSize (cur, MF_MT_FRAME_SIZE, &w, &h);
        UINT32 strideU = 0;
        if (SUCCEEDED (cur->GetUINT32 (MF_MT_DEFAULT_STRIDE, &strideU)))
            impl->stride = (LONG) (INT32) strideU;
        else
            impl->stride = (LONG) w * 4;
        safeRelease (cur);
        frameW = (int) w; frameH = (int) h;

        PROPVARIANT var;
        PropVariantInit (&var);
        if (SUCCEEDED (impl->reader->GetPresentationAttribute ((DWORD) MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &var)))
            durationSec = (double) var.uhVal.QuadPart / 1e7;
        PropVariantClear (&var);
        if (frameW <= 0 || frameH <= 0) { error = "Video has no frames"; impl.reset(); return false; }
        if (durationSec <= 0.0) durationSec = 1.0;
        file = f;
        return true;
    }

    bool VideoReader::seek (double seconds)
    {
        PROPVARIANT var;
        PropVariantInit (&var);
        var.vt = VT_I8;
        var.hVal.QuadPart = (LONGLONG) (seconds * 1e7);
        const HRESULT hr = impl->reader->SetCurrentPosition (GUID_NULL, var);
        PropVariantClear (&var);
        currentPts = nextPts = -1.0;
        return SUCCEEDED (hr);
    }

    bool VideoReader::readNext (std::vector<uint8_t>& bgra)
    {
        DWORD flags = 0;
        LONGLONG ts = 0;
        IMFSample* sample = nullptr;
        const HRESULT hr = impl->reader->ReadSample ((DWORD) MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, nullptr, &flags, &ts, &sample);
        if (FAILED (hr) || (flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0 || sample == nullptr)
        {
            safeRelease (sample);
            return false;
        }
        IMFMediaBuffer* buf = nullptr;
        sample->ConvertToContiguousBuffer (&buf);
        BYTE* data = nullptr;
        DWORD len = 0;
        if (buf != nullptr && SUCCEEDED (buf->Lock (&data, nullptr, &len)))
        {
            const size_t row = (size_t) frameW * 4;
            bgra.resize (row * (size_t) frameH);
            const LONG stride = impl->stride != 0 ? impl->stride : (LONG) row;
            for (int y = 0; y < frameH; ++y)
            {
                const BYTE* src = stride > 0 ? data + (size_t) y * (size_t) stride : data + (size_t) (frameH - 1 - y) * (size_t) (-stride);
                if ((size_t) (src - data) + row <= len)
                    std::memcpy (bgra.data() + (size_t) y * row, src, row);
            }
            buf->Unlock();
        }
        safeRelease (buf);
        safeRelease (sample);
        currentPts = (double) ts / 1e7;
        return true;
    }

    bool VideoReader::frameAt (double seconds, std::vector<uint8_t>& bgra, int& w, int& h)
    {
        if (impl == nullptr || impl->reader == nullptr)
            return false;
        double t = std::fmod (std::max (0.0, seconds), durationSec);
        w = frameW; h = frameH;

        bool got = false;
        // rückwärts oder weit voraus: suchen
        if (currentPts < 0.0 || t + 0.001 < currentPts - 0.05 || t > currentPts + 2.0)
        {
            seek (std::max (0.0, t - 0.02));
            if (! readNext (bgra))
            {
                seek (0.0);
                return readNext (bgra);
            }
            got = true;
        }
        int guard = 0;
        // bis zum Bild lesen, dessen Zeit <= t ist und dessen Nachfolger > t wäre (Bildrate unbekannt: ~1/120 s Toleranz)
        while (currentPts + 1.0 / 120.0 < t && guard++ < 240)
        {
            if (! readNext (bgra))
            {
                seek (0.0);
                readNext (bgra);
                return true;
            }
            got = true;
        }
        return got;
    }
}
