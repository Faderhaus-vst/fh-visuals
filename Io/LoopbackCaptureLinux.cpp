// System-Audio unter Linux: "Monitor" eines Ausgangs über PulseAudio bzw. PipeWire (pactl, parec; Paket pulseaudio-utils).
// Windows: LoopbackCapture.cpp (WASAPI Loopback).

#include "LoopbackCapture.h"
#include "FfmpegProcess.h"
#include <atomic>
#include <thread>

namespace fhvis
{
    std::vector<LoopbackCapture::Device> LoopbackCapture::listDevices()
    {
        std::vector<Device> out;
        const auto standard = FfmpegProcess::output ({ "pactl", "get-default-sink" }).trim();
        for (auto& line : juce::StringArray::fromLines (FfmpegProcess::output ({ "pactl", "list", "short", "sinks" })))
        {
            const auto fields = juce::StringArray::fromTokens (line, "\t", {});
            if (fields.size() < 2) continue;
            Device d;
            d.id = fields[1];
            d.name = fields[1].fromFirstOccurrenceOf (".", false, false).replaceCharacters ("_-", "  ");
            if (d.name.isEmpty()) d.name = d.id;
            d.isDefault = d.id == standard;
            out.push_back (d);
        }
        return out;
    }

    struct LoopbackCapture::Impl
    {
        FfmpegProcess process;
        std::thread thread;
        std::atomic<bool> running { false };
    };

    LoopbackCapture::LoopbackCapture() = default;
    LoopbackCapture::~LoopbackCapture()   { stop(); }

    bool LoopbackCapture::isRunning() const   { return impl != nullptr && impl->running; }

    bool LoopbackCapture::start (const juce::String& deviceId, Callback cb, juce::String& error)
    {
        stop();
        const auto sink = deviceId.isNotEmpty() ? deviceId : FfmpegProcess::output ({ "pactl", "get-default-sink" }).trim();
        if (sink.isEmpty())
        {
            error = "No audio devices (pactl is missing or no sound server is running)";
            return false;
        }
        impl = std::make_unique<Impl>();
        if (! impl->process.start ({ "parec", "--raw", "--format=float32le", "--rate=48000", "--channels=2", "--latency-msec=20",
                                     "--device=" + sink + ".monitor" }, FfmpegProcess::Direction::read))
        {
            error = "parec is not installed (package \"pulseaudio-utils\")";
            impl.reset();
            return false;
        }
        rate = 48000.0;
        impl->running = true;
        impl->thread = std::thread ([p = impl.get(), callback = std::move (cb)]
        {
            constexpr int n = 240;   // 5 ms
            std::vector<float> data (n * 2), l (n), r (n);
            while (p->running && p->process.read (data.data(), data.size() * sizeof (float)))
            {
                for (int i = 0; i < n; ++i) { l[(size_t) i] = data[(size_t) i * 2]; r[(size_t) i] = data[(size_t) i * 2 + 1]; }
                if (callback) callback (l.data(), r.data(), n, 48000.0);
            }
            p->running = false;
        });
        return true;
    }

    void LoopbackCapture::stop()
    {
        if (impl == nullptr) return;
        impl->running = false;
        impl->process.interrupt();   // beendet das Warten auf Daten
        if (impl->thread.joinable()) impl->thread.join();
        impl.reset();
    }
}
