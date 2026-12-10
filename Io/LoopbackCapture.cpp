#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <functiondiscoverykeys_devpkey.h>
#include <ksmedia.h>
#include "LoopbackCapture.h"
#include <atomic>
#include <thread>

#pragma comment (lib, "ole32.lib")

namespace fhvis
{
    namespace
    {
        template <typename T> void safeRelease (T*& p) { if (p != nullptr) { p->Release(); p = nullptr; } }

        struct ComInit
        {
            bool ok = false;
            ComInit()  { ok = SUCCEEDED (CoInitializeEx (nullptr, COINIT_MULTITHREADED)); }
            ~ComInit() { if (ok) CoUninitialize(); }
        };
    }

    std::vector<LoopbackCapture::Device> LoopbackCapture::listDevices()
    {
        std::vector<Device> out;
        ComInit com;
        IMMDeviceEnumerator* en = nullptr;
        if (FAILED (CoCreateInstance (__uuidof (MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof (IMMDeviceEnumerator), (void**) &en)))
            return out;
        juce::String defaultId;
        IMMDevice* def = nullptr;
        if (SUCCEEDED (en->GetDefaultAudioEndpoint (eRender, eConsole, &def)))
        {
            LPWSTR id = nullptr;
            if (SUCCEEDED (def->GetId (&id))) { defaultId = juce::String (id); CoTaskMemFree (id); }
            safeRelease (def);
        }
        IMMDeviceCollection* col = nullptr;
        if (SUCCEEDED (en->EnumAudioEndpoints (eRender, DEVICE_STATE_ACTIVE, &col)))
        {
            UINT n = 0;
            col->GetCount (&n);
            for (UINT i = 0; i < n; ++i)
            {
                IMMDevice* d = nullptr;
                if (FAILED (col->Item (i, &d))) continue;
                Device dev;
                LPWSTR id = nullptr;
                if (SUCCEEDED (d->GetId (&id))) { dev.id = juce::String (id); CoTaskMemFree (id); }
                IPropertyStore* ps = nullptr;
                if (SUCCEEDED (d->OpenPropertyStore (STGM_READ, &ps)))
                {
                    PROPVARIANT v;
                    PropVariantInit (&v);
                    if (SUCCEEDED (ps->GetValue (PKEY_Device_FriendlyName, &v)) && v.vt == VT_LPWSTR)
                        dev.name = juce::String (v.pwszVal);
                    PropVariantClear (&v);
                    safeRelease (ps);
                }
                dev.isDefault = dev.id == defaultId;
                out.push_back (dev);
                safeRelease (d);
            }
            safeRelease (col);
        }
        safeRelease (en);
        return out;
    }

    struct LoopbackCapture::Impl
    {
        std::thread thread;
        std::atomic<bool> running { false }, ok { false };
        Callback callback;
        juce::String deviceId, error;
        juce::WaitableEvent started;
        double rate = 48000.0;

        void run()
        {
            ComInit com;
            IMMDeviceEnumerator* en = nullptr;
            IMMDevice* dev = nullptr;
            IAudioClient* client = nullptr;
            IAudioCaptureClient* capture = nullptr;
            WAVEFORMATEX* fmt = nullptr;
            auto fail = [&] (const char* e) { error = e; ok = false; started.signal(); };

            if (FAILED (CoCreateInstance (__uuidof (MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof (IMMDeviceEnumerator), (void**) &en)))
                return fail ("No audio devices");
            HRESULT hr = deviceId.isEmpty() ? en->GetDefaultAudioEndpoint (eRender, eConsole, &dev) : en->GetDevice (deviceId.toWideCharPointer(), &dev);
            if (FAILED (hr)) { safeRelease (en); return fail ("Playback device not found"); }
            if (FAILED (dev->Activate (__uuidof (IAudioClient), CLSCTX_ALL, nullptr, (void**) &client)))
            { safeRelease (dev); safeRelease (en); return fail ("Could not open device"); }
            client->GetMixFormat (&fmt);
            if (FAILED (client->Initialize (AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, 200000, 0, fmt, nullptr))
                || FAILED (client->GetService (__uuidof (IAudioCaptureClient), (void**) &capture)))
            { CoTaskMemFree (fmt); safeRelease (client); safeRelease (dev); safeRelease (en); return fail ("Loopback not supported"); }

            const int channels = fmt->nChannels;
            rate = (double) fmt->nSamplesPerSec;
            bool isFloat = fmt->wFormatTag == WAVE_FORMAT_IEEE_FLOAT;
            int bits = fmt->wBitsPerSample;
            if (fmt->wFormatTag == WAVE_FORMAT_EXTENSIBLE)
            {
                auto* ext = (WAVEFORMATEXTENSIBLE*) fmt;
                isFloat = IsEqualGUID (ext->SubFormat, KSDATAFORMAT_SUBTYPE_IEEE_FLOAT) != 0;
            }
            client->Start();
            ok = true;
            started.signal();

            std::vector<float> l, r;
            while (running)
            {
                Sleep (5);
                UINT32 packet = 0;
                while (running && SUCCEEDED (capture->GetNextPacketSize (&packet)) && packet > 0)
                {
                    BYTE* data = nullptr;
                    UINT32 frames = 0;
                    DWORD flags = 0;
                    if (FAILED (capture->GetBuffer (&data, &frames, &flags, nullptr, nullptr))) break;
                    l.resize (frames); r.resize (frames);
                    const bool silent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0;
                    for (UINT32 i = 0; i < frames; ++i)
                    {
                        float a = 0.0f, b = 0.0f;
                        if (! silent)
                        {
                            if (isFloat && bits == 32)
                            {
                                const float* f = (const float*) data + (size_t) i * channels;
                                a = f[0]; b = channels > 1 ? f[1] : a;
                            }
                            else if (bits == 16)
                            {
                                const int16_t* s = (const int16_t*) data + (size_t) i * channels;
                                a = s[0] / 32768.0f; b = channels > 1 ? s[1] / 32768.0f : a;
                            }
                            else if (bits == 32)
                            {
                                const int32_t* s = (const int32_t*) data + (size_t) i * channels;
                                a = (float) (s[0] / 2147483648.0); b = channels > 1 ? (float) (s[1] / 2147483648.0) : a;
                            }
                        }
                        l[i] = a; r[i] = b;
                    }
                    capture->ReleaseBuffer (frames);
                    if (callback && frames > 0)
                        callback (l.data(), r.data(), (int) frames, rate);
                }
            }
            client->Stop();
            CoTaskMemFree (fmt);
            safeRelease (capture); safeRelease (client); safeRelease (dev); safeRelease (en);
        }
    };

    LoopbackCapture::LoopbackCapture() = default;
    LoopbackCapture::~LoopbackCapture()   { stop(); }

    bool LoopbackCapture::isRunning() const   { return impl != nullptr && impl->running && impl->ok; }

    bool LoopbackCapture::start (const juce::String& deviceId, Callback cb, juce::String& error)
    {
        stop();
        impl = std::make_unique<Impl>();
        impl->deviceId = deviceId;
        impl->callback = std::move (cb);
        impl->running = true;
        impl->thread = std::thread ([this] { impl->run(); });
        impl->started.wait (3000);
        if (! impl->ok)
        {
            error = impl->error.isNotEmpty() ? impl->error : juce::String ("Loopback failed");
            stop();
            return false;
        }
        rate = impl->rate;
        return true;
    }

    void LoopbackCapture::stop()
    {
        if (impl == nullptr) return;
        impl->running = false;
        if (impl->thread.joinable()) impl->thread.join();
        impl.reset();
    }
}
