#ifdef _WIN32
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <dwmapi.h>
#endif
#include "VisualHost.h"
#include "GlContext.h"
#include "SpoutSender.h"
#include "LoopbackCapture.h"
#include "Mp4Writer.h"
#include "VisualsParams.h"
#include <deque>
#include <condition_variable>

#ifdef _WIN32
 #pragma comment (lib, "dwmapi.lib")
#endif

namespace fhvis
{
    //==================================================================================================================
    // MP4-Aufnahme: Bilder und Ton in eine Warteschlange, ein eigener Thread schreibt (Media Foundation).
    class Recorder
    {
    public:
        bool start (const juce::File& f, int w, int h, int fpsIn, double sourceRate, juce::String& error)
        {
            stop();
            file = f;
            width = w; height = h; fpsOut = fpsIn;
            ratio = sourceRate / 48000.0;
            resamplePos = 0.0;
            framesQueued = 0;
            worker = std::thread ([this] { run(); });
            std::unique_lock<std::mutex> l (m);
            cv.wait_for (l, std::chrono::seconds (5), [this] { return opened != 0; });
            if (opened < 0)
            {
                error = openError;
                l.unlock();
                stop();
                return false;
            }
            return true;
        }

        /** Videozeit (s seit Beginn): so viele Bilder schreiben, wie fällig sind (Bild wird bei Bedarf wiederholt). */
        int framesDue (double seconds) const   { return std::max (0, (int) std::floor (seconds * fpsOut) + 1 - (int) framesQueued); }

        void pushFrame (const std::vector<uint8_t>& bgra, int count)
        {
            std::lock_guard<std::mutex> l (m);
            for (int i = 0; i < count; ++i)
            {
                if (queue.size() < 240)   // bei Überlast eher Bilder doppeln als den Render-Thread bremsen
                    queue.push_back ({ bgra, {}, {} });
                ++framesQueued;
            }
            cv.notify_one();
        }

        void pushAudio (const float* l, const float* r, int n)
        {
            // linear auf 48 kHz
            std::vector<float> outL, outR;
            outL.reserve ((size_t) (n / ratio) + 2);
            outR.reserve (outL.capacity());
            for (int i = 0; i < n; ++i)
            {
                histL.push_back (l[i]);
                histR.push_back (r[i]);
            }
            while (resamplePos + 1.0 < (double) histL.size())
            {
                const int i0 = (int) resamplePos;
                const float t = (float) (resamplePos - i0);
                outL.push_back (histL[(size_t) i0] + (histL[(size_t) i0 + 1] - histL[(size_t) i0]) * t);
                outR.push_back (histR[(size_t) i0] + (histR[(size_t) i0 + 1] - histR[(size_t) i0]) * t);
                resamplePos += ratio;
            }
            const int consumed = (int) resamplePos;
            histL.erase (histL.begin(), histL.begin() + consumed);
            histR.erase (histR.begin(), histR.begin() + consumed);
            resamplePos -= consumed;
            if (outL.empty()) return;
            std::lock_guard<std::mutex> lk (m);
            queue.push_back ({ {}, std::move (outL), std::move (outR) });
            cv.notify_one();
        }

        void stop()
        {
            if (! worker.joinable()) return;
            {
                std::lock_guard<std::mutex> l (m);
                quit = true;
                cv.notify_one();
            }
            worker.join();
            quit = false;
            opened = 0;
            queue.clear();
            histL.clear(); histR.clear();
        }

        ~Recorder()   { stop(); }

    private:
        struct Item { std::vector<uint8_t> frame; std::vector<float> l, r; };

        void run()
        {
            Mp4Writer writer;
            Mp4Writer::Options o;
            o.width = width; o.height = height; o.fps = fpsOut; o.sampleRate = 48000; o.channels = 2;
            const bool ok = writer.open (file, o);
            {
                std::lock_guard<std::mutex> l (m);
                opened = ok ? 1 : -1;
                openError = writer.error();
                cv.notify_all();
            }
            if (! ok) return;
            for (;;)
            {
                Item it;
                {
                    std::unique_lock<std::mutex> l (m);
                    cv.wait (l, [this] { return quit || ! queue.empty(); });
                    if (queue.empty() && quit) break;
                    it = std::move (queue.front());
                    queue.pop_front();
                }
                if (! it.frame.empty())
                    writer.writeFrame (it.frame.data(), width * 4);
                else if (! it.l.empty())
                {
                    const float* ch[2] = { it.l.data(), it.r.data() };
                    writer.writeAudio (ch, 2, (int) it.l.size());
                }
            }
            writer.finish();
        }

        juce::File file;
        int width = 0, height = 0, fpsOut = 30;
        double ratio = 1.0, resamplePos = 0.0;
        std::vector<float> histL, histR;
        std::atomic<int64_t> framesQueued { 0 };
        std::thread worker;
        std::mutex m;
        std::condition_variable cv;
        std::deque<Item> queue;
        bool quit = false;
        int opened = 0;
        juce::String openError;
    };

    //==================================================================================================================
   #ifdef _WIN32
    namespace
    {
        LRESULT CALLBACK surfaceProc (HWND h, UINT msg, WPARAM w, LPARAM l)
        {
            if (msg == WM_NCHITTEST) return HTTRANSPARENT;    // Maus geht an die JUCE-Komponente darunter
            if (msg == WM_ERASEBKGND) return 1;
            if (msg == WM_PAINT) { PAINTSTRUCT ps; BeginPaint (h, &ps); EndPaint (h, &ps); return 0; }
            return DefWindowProcW (h, msg, w, l);
        }

        const wchar_t* surfaceClass()
        {
            static const wchar_t* name = L"FhVisualsSurface";
            static std::once_flag once;
            std::call_once (once, []
            {
                WNDCLASSEXW wc {};
                wc.cbSize = sizeof (wc);
                wc.style = CS_OWNDC | CS_HREDRAW | CS_VREDRAW;
                wc.lpfnWndProc = surfaceProc;
                wc.hInstance = (HINSTANCE) juce::Process::getCurrentModuleInstanceHandle();
                wc.hbrBackground = (HBRUSH) GetStockObject (BLACK_BRUSH);
                wc.lpszClassName = name;
                RegisterClassExW (&wc);
            });
            return name;
        }
    }

    GlSurface::GlSurface (VisualHost& h) : host (h)
    {
        setOpaque (true);
        auto* wnd = CreateWindowExW (WS_EX_NOPARENTNOTIFY, surfaceClass(), L"", WS_POPUP | WS_CLIPSIBLINGS | WS_CLIPCHILDREN, 0, 0, 64, 64,
                                     nullptr, nullptr, (HINSTANCE) juce::Process::getCurrentModuleInstanceHandle(), nullptr);
        hwnd = wnd;
        dc = GetDC (wnd);
        GlContext::preparePixelFormat (dc);
        auto* e = new juce::HWNDComponent();
        e->setHWND (wnd);
        e->setInterceptsMouseClicks (false, false);
        embed.reset (e);
        addAndMakeVisible (*embed);
        host.addSurface (this);
    }

    GlSurface::~GlSurface()
    {
        live = false;
        host.removeSurface (this);
        if (auto* e = dynamic_cast<juce::HWNDComponent*> (embed.get()))
            e->setHWND (nullptr);
        embed.reset();
        ReleaseDC ((HWND) hwnd, (HDC) dc);
        DestroyWindow ((HWND) hwnd);
    }

    void GlSurface::resized()
    {
        embed->setBounds (getLocalBounds());
        RECT rc {};
        GetClientRect ((HWND) hwnd, &rc);
        const float scale = (float) juce::Desktop::getInstance().getDisplays().getDisplayForRect (getScreenBounds()) ->scale;
        pxW = std::max (1, (int) std::lround (getWidth() * scale));
        pxH = std::max (1, (int) std::lround (getHeight() * scale));
        live = isShowing() && getWidth() > 0;
    }

    juce::Point<int> GlSurface::getPixelSize() const
    {
        RECT rc {};
        if (GetClientRect ((HWND) hwnd, &rc) && rc.right > 0)
            return { rc.right, rc.bottom };
        return { pxW.load(), pxH.load() };
    }

   #else
    /** Linux: der Render-Thread liefert fertige Bilder, gezeichnet wird wie jede andere Komponente. So geht es unter X11,
        XWayland und in jedem Host ohne eigenes Unterfenster. */
    class FrameView : public juce::Component
    {
    public:
        FrameView()   { setOpaque (true); setInterceptsMouseClicks (false, false); }

        void setFrame (const juce::Image& next)
        {
            {
                std::lock_guard<std::mutex> l (lock);
                image = next;
            }
            if (! pending.exchange (true))
                juce::MessageManager::callAsync ([sp = SafePointer<FrameView> (this)]
                {
                    if (sp != nullptr) { sp->pending = false; sp->repaint(); }
                });
        }

        void paint (juce::Graphics& g) override
        {
            juce::Image current;
            {
                std::lock_guard<std::mutex> l (lock);
                current = image;
            }
            g.fillAll (juce::Colours::black);
            if (current.isValid())
                g.drawImage (current, getLocalBounds().toFloat(), juce::RectanglePlacement::centred);
        }

    private:
        std::mutex lock;
        juce::Image image;
        std::atomic<bool> pending { false };
    };

    GlSurface::GlSurface (VisualHost& h) : host (h)
    {
        setOpaque (true);
        auto* view = new FrameView();
        embed.reset (view);
        dc = view;
        addAndMakeVisible (*embed);
        host.addSurface (this);
    }

    GlSurface::~GlSurface()
    {
        live = false;
        host.removeSurface (this);
        embed.reset();
    }

    void GlSurface::resized()
    {
        embed->setBounds (getLocalBounds());
        pxW = std::max (1, getWidth());
        pxH = std::max (1, getHeight());
        live = isShowing() && getWidth() > 0;
    }

    juce::Point<int> GlSurface::getPixelSize() const   { return { pxW.load(), pxH.load() }; }
   #endif

    void GlSurface::visibilityChanged()        { live = isShowing() && getWidth() > 0; }
    void GlSurface::parentHierarchyChanged()   { live = isShowing() && getWidth() > 0; resized(); }

    //==================================================================================================================
    VisualHost::VisualHost (juce::AudioProcessorValueTreeState& p, AudioTap& t)
        : juce::Thread ("FH Visuals render"), params (p), tapIn (t)
    {
        for (auto& id : params::allIds())
            raw.push_back (params.getRawParameterValue (id));
        lastMacro.assign (numSceneParams, -1.0f);
        startThread (juce::Thread::Priority::high);
    }

    VisualHost::~VisualHost()
    {
        stopRecording();
        if (loopback) loopback->stop();
        stopThread (4000);
    }

    void VisualHost::post (std::function<void()> fn)
    {
        std::lock_guard<std::mutex> l (stateLock);
        pending.push_back (std::move (fn));
    }

    void VisualHost::addSurface (GlSurface* s)
    {
        std::lock_guard<std::mutex> l (surfaceLock);
        surfaces.push_back (s);
    }

    void VisualHost::removeSurface (GlSurface* s)
    {
        std::lock_guard<std::mutex> l (surfaceLock);   // wartet, bis der Thread mit dem Präsentieren fertig ist
        surfaces.erase (std::remove (surfaces.begin(), surfaces.end(), s), surfaces.end());
    }

    bool VisualHost::loadMedia (const juce::File& f, juce::String& error)
    {
        // Datei hier (Message-Thread) lesen; Hochladen macht der Render-Thread
        if (engine == nullptr) { error = "Renderer not ready"; return false; }
        return engine->media().loadFile (f, error);
    }

    void VisualHost::clearMedia()
    {
        if (engine != nullptr)
        {
            engine->media().clearImage();
            engine->media().clearModel();
        }
    }

    void VisualHost::setText (const juce::String& t)
    {
        { std::lock_guard<std::mutex> l (stateLock); text = t; }
        if (engine != nullptr) engine->media().setText (t);
    }

    juce::String VisualHost::getText() const   { std::lock_guard<std::mutex> l (stateLock); return text; }

    void VisualHost::setSlotScenes (const std::array<int, 8>& s)
    {
        for (size_t i = 0; i < 8; ++i) slotScenes[i] = s[i];
    }

    void VisualHost::setSceneUniforms (int engineIndex, std::vector<FrameContext::Uniform> u)
    {
        std::lock_guard<std::mutex> l (stateLock);
        pendingUniforms[engineIndex] = std::move (u);
    }

    void VisualHost::setTextOverlay (const TextOverlay& t)
    {
        std::lock_guard<std::mutex> l (stateLock);
        pendingText = t;
        textPending = true;
    }

    void VisualHost::setTempoSource (TempoSource s)
    {
        tempoSource = s;
        post ([this, s] { clock.setSource (s == TempoSource::host ? BeatClock::Source::host : s == TempoSource::tap ? BeatClock::Source::tap : BeatClock::Source::bpm); });
    }

    void VisualHost::setBpm (double b)
    {
        bpmNow = juce::jlimit (40.0, 240.0, b);
        post ([this, b] { clock.setBpm (b); });
    }

    void VisualHost::tap()
    {
        const double t = juce::Time::getMillisecondCounterHiRes() / 1000.0 - t0;
        tempoSource = TempoSource::tap;
        post ([this, t] { clock.tap (t); bpmNow = clock.getBpm(); });
    }

    void VisualHost::resync()
    {
        const double t = juce::Time::getMillisecondCounterHiRes() / 1000.0 - t0;
        post ([this, t] { clock.resync (t); });
    }

    bool VisualHost::useLoopback (const juce::String& deviceId, juce::String& error)
    {
        if (loopback == nullptr) loopback = std::make_unique<LoopbackCapture>();
        loopTap.clear();
        const bool ok = loopback->start (deviceId, [this] (const float* l, const float* r, int n, double rate)
        {
            loopTap.sampleRate = rate;
            loopTap.push (l, r, n);
        }, error);
        loopbackOn = ok;
        return ok;
    }

    void VisualHost::usePluginInput()
    {
        if (loopback) loopback->stop();
        loopbackOn = false;
    }

    void VisualHost::setRenderSize (int w, int h)   { renderW = juce::jlimit (64, 7680, w); renderH = juce::jlimit (64, 4320, h); }
    juce::Point<int> VisualHost::getRenderSize() const   { return { renderW.load(), renderH.load() }; }
    void VisualHost::setQuality (Quality q)         { quality = (int) q; }

    void VisualHost::setSpout (bool on, const juce::String& name)
    {
        { std::lock_guard<std::mutex> l (stateLock); spoutName = name.isNotEmpty() ? name : juce::String ("FH Visuals"); }
        spoutWanted = on;
    }

    juce::String VisualHost::getSpoutStatus() const   { std::lock_guard<std::mutex> l (stateLock); return spoutStatus; }
    juce::String VisualHost::getGlInfo() const        { std::lock_guard<std::mutex> l (stateLock); return glInfo; }
    juce::String VisualHost::getError() const         { std::lock_guard<std::mutex> l (stateLock); return lastError; }
    juce::File VisualHost::recordingFile() const      { std::lock_guard<std::mutex> l (stateLock); return recFile; }

    bool VisualHost::startRecording (const juce::File& f, int fpsWanted, juce::String& error)
    {
        stopRecording();
        auto rec = std::make_unique<Recorder>();
        const auto size = getRenderSize();
        const double rate = loopbackOn ? loopTap.sampleRate.load() : tapIn.sampleRate.load();
        if (! rec->start (f, size.x, size.y, fpsWanted, rate, error))
            return false;
        juce::WaitableEvent done;
        post ([this, r = rec.release(), &done, f]() mutable
        {
            recorder.reset (r);
            recSeconds = 0.0;
            { std::lock_guard<std::mutex> l (stateLock); recFile = f; }
            recording = true;
            done.signal();
        });
        done.wait (2000);
        return recording.load();
    }

    void VisualHost::stopRecording()
    {
        if (! recording.load()) return;
        juce::WaitableEvent done;
        std::unique_ptr<Recorder> rec;
        post ([this, &rec, &done] { recording = false; rec = std::move (recorder); done.signal(); });
        done.wait (2000);
        if (rec != nullptr) rec->stop();   // Datei abschließen (außerhalb des Render-Threads)
    }

    //==================================================================================================================
    void VisualHost::consumeAudio()
    {
        AudioTap& src = loopbackOn.load() ? loopTap : tapIn;
        const double rate = src.sampleRate.load();
        if (rate != lastSampleRate)
        {
            extractor.prepare (rate);
            lastSampleRate = rate;
        }
        src.drain ([this] (const float* l, const float* r, int n)
        {
            extractor.push (l, r, n);
            if (recording.load() && recorder != nullptr)
                recorder->pushAudio (l, r, n);
        });
        // anderen Puffer leeren (sonst läuft er beim Umschalten über)
        AudioTap& other = loopbackOn.load() ? tapIn : loopTap;
        other.drain ([] (const float*, const float*, int) {});
    }

    void VisualHost::applyParameters (double time)
    {
        using namespace params;
        auto v = [this] (int i) { return raw[(size_t) i] != nullptr ? raw[(size_t) i]->load() : 0.0f; };

        Globals g;
        g.palette = (int) v (pPalette);
        g.paletteFade = 1.0f + v (pFade) * 0.25f;
        g.hueShift = v (pHue);
        g.intensity = v (pIntensity);
        g.speed = v (pSpeed);
        g.beatSync = v (pBeatSync);
        g.bloom = v (pBloom);
        g.grain = v (pGrain);
        g.exposure = v (pExposure);
        g.flash = v (pFlash);
        g.aberration = v (pAberration);
        g.vignette = 0.5f;
        g.blackout = v (pBlackout);
        g.strobe = v (pStrobe);
        g.drums = v (pDrums);
        g.bass = v (pBass);
        g.melody = v (pMelody);
        g.pitchColour = pitchColour.load();
        engine->setGlobals (g);
        {
            std::lock_guard<std::mutex> l (stateLock);
            for (auto& [idx, list] : pendingUniforms)
                for (auto& u : list)
                    engine->setSceneUniform (idx, u.name, u.count, u.v);
            pendingUniforms.clear();
            if (textPending) { engine->setTextOverlay (pendingText); textPending = false; }
        }

        const int slot = juce::jlimit (0, 7, (int) v (pScene));
        const int scene = juce::jlimit (0, Engine::sceneCount() - 1, slotScenes[(size_t) slot].load());
        shownScene = scene;
        if (scene != lastScene)
        {
            engine->setScene (scene, lastScene < 0 ? 0.0f : v (pFade));
            lastScene = scene;
        }
        for (int i = 0; i < numSceneParams; ++i)
            engine->setParam (i, v (pMacro1 + i));

        // Takt aus dem Host
        if (tempoSource.load() == TempoSource::host)
        {
            if (tapIn.hostHasTempo.load())
            {
                const double stamp = tapIn.hostStampSec.load() - t0;
                clock.setSource (BeatClock::Source::host);
                clock.setHostPosition (tapIn.hostPpq.load(), tapIn.hostBpm.load(), stamp, tapIn.hostPlaying.load());
                bpmNow = tapIn.hostBpm.load();
            }
            else
                clock.setSource (BeatClock::Source::bpm);   // Standalone ohne Host-Takt
        }
        juce::ignoreUnused (time);
    }

    void VisualHost::presentSurfaces()
    {
        std::lock_guard<std::mutex> l (surfaceLock);
       #ifdef _WIN32
        for (auto* s : surfaces)
        {
            if (! s->isLive() || s->getDC() == nullptr)
                continue;
            auto size = s->getPixelSize();
            if (size.x <= 0 || size.y <= 0) continue;
            if (! glContext->makeCurrentOn (s->getDC()))
                continue;
            engine->blitTo (0, size.x, size.y, true);
            GlContext::swapBuffers (s->getDC());
        }
        glContext->makeCurrent();
       #else
        juce::Image frame;   // ein Bild für alle Flächen
        for (auto* s : surfaces)
        {
            if (! s->isLive() || s->getDC() == nullptr)
                continue;
            if (! frame.isValid())
            {
                static thread_local std::vector<uint8_t> px;
                const int w = engine->outputWidth(), h = engine->outputHeight();
                if (! engine->readPixels (px) || px.size() < (size_t) w * (size_t) h * 4)
                    return;
                frame = juce::Image (juce::Image::ARGB, w, h, false, juce::SoftwareImageType());
                const juce::Image::BitmapData bits (frame, juce::Image::BitmapData::writeOnly);
                for (int y = 0; y < h; ++y)
                {
                    auto* dst = bits.getLinePointer (y);
                    std::memcpy (dst, px.data() + (size_t) y * (size_t) w * 4, (size_t) w * 4);
                    for (int x = 0; x < w; ++x) dst[x * 4 + 3] = 255;
                }
            }
            static_cast<FrameView*> (s->getDC())->setFrame (frame);
        }
       #endif
    }

    void VisualHost::run()
    {
        t0 = juce::Time::getMillisecondCounterHiRes() / 1000.0;
        glContext = std::make_unique<GlContext>();
        if (! glContext->create())
        {
            std::lock_guard<std::mutex> l (stateLock);
            lastError = "OpenGL: " + glContext->error();
            return;
        }
        engine = std::make_unique<Engine>();
        Engine::Options opt;
        opt.quality = (Quality) quality.load();
        juce::String err;
        if (! engine->init (opt, err))
        {
            std::lock_guard<std::mutex> l (stateLock);
            lastError = err;
            engine.reset();
            return;
        }
        {
            std::lock_guard<std::mutex> l (stateLock);
            glInfo = engine->caps().renderer + " / GL " + juce::String (engine->caps().major) + "." + juce::String (engine->caps().minor)
                   + (engine->caps().compute ? " / compute" : " / no compute");
            engine->media().setText (text);
        }
        glContext->setSwapInterval (0);
        clock.setBpm (bpmNow.load());

        std::vector<uint8_t> pixels;
        double nextFrame = juce::Time::getMillisecondCounterHiRes() / 1000.0;
        double recStart = 0.0, fpsWindowStart = nextFrame;
        int fpsFrames = 0;
        const double interval = 1.0 / 60.0;

        while (! threadShouldExit())
        {
            // Takt: 60 Bilder/s; mit sichtbarer Fläche zusätzlich auf den Bildaufbau des Compositors warten
            const double now0 = juce::Time::getMillisecondCounterHiRes() / 1000.0;
            if (now0 < nextFrame - 0.002)
                juce::Thread::sleep ((int) ((nextFrame - now0) * 1000.0) - 1);
            bool anySurface = false;
            {
                std::lock_guard<std::mutex> l (surfaceLock);
                for (auto* s : surfaces) anySurface |= s->isLive();
            }
           #ifdef _WIN32
            if (anySurface)
                DwmFlush();
           #else
            juce::ignoreUnused (anySurface);
           #endif
            const double now = juce::Time::getMillisecondCounterHiRes() / 1000.0;
            nextFrame = std::max (nextFrame + interval, now - interval);

            std::vector<std::function<void()>> todo;
            {
                std::lock_guard<std::mutex> l (stateLock);
                todo.swap (pending);
            }
            for (auto& fn : todo) fn();

            const double time = now - t0;
            consumeAudio();
            applyParameters (time);
            auto feats = extractor.current();
            clock.fill (feats, time);
            engine->setFeatures (feats);
            kickLevel = feats.kick;
            drumLevel = std::max (feats.kickEnv, feats.hat * 0.6f);
            bassLevel = feats.bass;
            melodyLevel = feats.tonal;
            beatPhase = feats.beatPhase;
            if (engine->quality() != (Quality) quality.load())
                engine->setQuality ((Quality) quality.load());

            const int w = renderW.load(), h = renderH.load();
            const double r0 = juce::Time::getMillisecondCounterHiRes();
            engine->render (time, w, h);
            presentSurfaces();

            // Spout
            if (spoutWanted.load())
            {
                if (spout == nullptr) spout = std::make_unique<SpoutSender>();
                juce::String name;
                { std::lock_guard<std::mutex> l (stateLock); name = spoutName; }
                const bool ok = spout->send (engine->outputTexture(), engine->outputFramebuffer(), w, h, name);
                std::lock_guard<std::mutex> l (stateLock);
                spoutStatus = ok ? spout->senderName() : spout->error();
            }
            else if (spout != nullptr)
            {
                spout.reset();
                std::lock_guard<std::mutex> l (stateLock);
                spoutStatus.clear();
            }

            // Aufnahme
            if (recording.load() && recorder != nullptr)
            {
                if (recSeconds.load() == 0.0 && recStart <= 0.0)
                    recStart = now;
                const double secs = now - recStart;
                recSeconds = secs;
                const int due = recorder->framesDue (secs);
                if (due > 0 && engine->readPixels (pixels))
                    recorder->pushFrame (pixels, due);
            }
            else
                recStart = 0.0;

            frameMs = (float) (juce::Time::getMillisecondCounterHiRes() - r0);
            ++fpsFrames;
            if (now - fpsWindowStart >= 1.0)
            {
                fps = (float) (fpsFrames / (now - fpsWindowStart));
                fpsFrames = 0;
                fpsWindowStart = now;
            }
            GlContext::pumpMessages();
        }

        recorder.reset();
        spout.reset();
        engine->shutdown();
        engine.reset();
        glContext->destroy();
    }
}
