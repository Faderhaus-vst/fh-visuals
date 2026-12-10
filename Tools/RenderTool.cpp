// FH Visuals: Offline-Renderer (Bilder + MP4 aus dem Testsignal oder einer WAV-Datei).
//
//   FhVisualsRender --scene fractal --seconds 10 --fps 60 --size 1920x1080 --out <ordner>
//                   [--stills 1.0,4.5,7.2] [--mp4 datei.mp4] [--quality low|medium|high|ultra] [--palette 2]
//                   [--param 0=0.7] [--nocompute] [--core33] [--seed 1] [--wav datei.wav] [--media datei] [--text TEXT]
//                   [--switch 5.0=model] [--sheet] [--scenes <Ordner mit Szenen-Paketen>] [--preview <Ordner>] [--stems drums|synth|bass|all (Komma-Liste, Testsignal)]
//
// Deterministisch: gleiche Argumente → gleiche Bilder.

#include <juce_core/juce_core.h>
#include <juce_graphics/juce_graphics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "Engine.h"
#include "GlContext.h"
#include "Palettes.h"
#include "Mp4Writer.h"
#include "TestTrack.h"
#include "LoopExport.h"

using namespace juce;

namespace
{
    String argValue (const StringArray& args, const String& name, const String& def = {})
    {
        const int i = args.indexOf (name);
        return i >= 0 && i + 1 < args.size() ? args[i + 1] : def;
    }

    Image toImage (const std::vector<uint8_t>& bgra, int w, int h)
    {
        Image img (Image::ARGB, w, h, false);
        Image::BitmapData bd (img, Image::BitmapData::writeOnly);
        for (int y = 0; y < h; ++y)
        {
            auto* dst = bd.getLinePointer (y);
            std::memcpy (dst, bgra.data() + (size_t) y * w * 4, (size_t) w * 4);
            for (int x = 0; x < w; ++x) dst[x * 4 + 3] = 255;
        }
        return img;
    }

    bool saveJpg (const Image& img, const File& f)
    {
        f.deleteFile();
        FileOutputStream out (f);
        JPEGImageFormat jpg;
        jpg.setQuality (0.86f);
        return out.openedOk() && jpg.writeImageToStream (img, out);
    }

    bool savePng (const Image& img, const File& f)
    {
        f.deleteFile();
        FileOutputStream out (f);
        PNGImageFormat png;
        return out.openedOk() && png.writeImageToStream (img, out);
    }
}

int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI juce;
    StringArray args;
    for (int i = 1; i < argc; ++i) args.add (String::fromUTF8 (argv[i]));

    const String sceneArg = argValue (args, "--scene", "0");
    const double seconds = argValue (args, "--seconds", "10").getDoubleValue();
    const int fps = argValue (args, "--fps", "60").getIntValue();
    const String size = argValue (args, "--size", "1920x1080");
    const int W = size.upToFirstOccurrenceOf ("x", false, false).getIntValue(), H = size.fromFirstOccurrenceOf ("x", false, false).getIntValue();
    const File outDir = File::getCurrentWorkingDirectory().getChildFile (argValue (args, "--out", "render"));
    const String mp4Arg = argValue (args, "--mp4");
    const String qualityArg = argValue (args, "--quality", "high");
    const bool sheet = args.contains ("--sheet");
    outDir.createDirectory();

    fhvis::GlContext ctx;
    if (! ctx.create (args.contains ("--core33") ? fhvis::GlContext::Profile::core33 : fhvis::GlContext::Profile::best))
    {
        std::cerr << "GL context: " << ctx.error() << std::endl;
        return 2;
    }

    fhvis::Engine engine;
    fhvis::Engine::Options opt;
    opt.quality = qualityArg == "low" ? fhvis::Quality::low : qualityArg == "medium" ? fhvis::Quality::medium
                : qualityArg == "ultra" ? fhvis::Quality::ultra : fhvis::Quality::high;
    opt.allowCompute = ! args.contains ("--nocompute");
    opt.seed = (uint32_t) argValue (args, "--seed", "1").getIntValue();
    String error;
    if (! engine.init (opt, error))
    {
        std::cerr << "engine: " << error << std::endl;
        return 3;
    }
    std::cout << "GL: " << engine.caps().renderer << " / " << engine.caps().version << (engine.caps().compute ? " (compute)" : " (no compute)") << std::endl;

    {
        StringArray errs;
        const File scenesDir (argValue (args, "--scenes", FHVIS_SCENES_SRC));
        const int n = fhvis::loadScenesFrom (scenesDir, &errs);
        if (n == 0 || ! errs.isEmpty()) std::cerr << "scenes from " << scenesDir.getFullPathName() << ": " << n << " " << errs.joinIntoString ("; ") << std::endl;
    }
    int scene = fhvis::Engine::sceneIndex (sceneArg);
    if (scene < 0) scene = sceneArg.getIntValue();
    const double clockOffset = argValue (args, "--offset", "0").getDoubleValue();   // Startuhr (Langzeit-Prüfung)
    if (clockOffset > 0.0) engine.reset (opt.seed, clockOffset);
    engine.setScene (scene, 0.0f);

    fhvis::Globals g;
    g.palette = argValue (args, "--palette", "2").getIntValue();
    g.bloom = (float) argValue (args, "--bloom", "0.6").getDoubleValue();
    g.grain = (float) argValue (args, "--grain", "0.25").getDoubleValue();
    engine.setGlobals (g);

    for (int i = 0; i < args.size(); ++i)
        if (args[i] == "--param" && i + 1 < args.size())
            engine.setParam (args[i + 1].upToFirstOccurrenceOf ("=", false, false).getIntValue(),
                             (float) args[i + 1].fromFirstOccurrenceOf ("=", false, false).getDoubleValue());

    if (auto media = argValue (args, "--media"); media.isNotEmpty())
    {
        String e;
        if (! engine.media().loadFile (File::getCurrentWorkingDirectory().getChildFile (media), e))
            std::cerr << "media: " << e << std::endl;
    }
    if (auto text = argValue (args, "--text"); text.isNotEmpty())
        engine.media().setText (text);
    if (auto ov = argValue (args, "--overlay"); ov.isNotEmpty())   // Text über der Szene (--overlay-integrate: in die Szene)
    {
        fhvis::TextOverlay t;
        t.enabled = true;
        t.text = ov;
        t.integrate = args.contains ("--overlay-integrate");
        t.animation = fhvis::TextOverlay::Animation::beatFade;
        engine.setTextOverlay (t);
    }

    // Szenenwechsel zu Zeitpunkten: --switch 5.0=model
    std::vector<std::pair<double, int>> switches;
    for (int i = 0; i < args.size(); ++i)
        if (args[i] == "--switch" && i + 1 < args.size())
        {
            const auto id = args[i + 1].fromFirstOccurrenceOf ("=", false, false);
            int s = fhvis::Engine::sceneIndex (id);
            if (s < 0) s = id.getIntValue();
            switches.push_back ({ args[i + 1].upToFirstOccurrenceOf ("=", false, false).getDoubleValue(), s });
        }

    // Audio
    const double sr = 48000.0;
    AudioBuffer<float> audio;
    if (auto wav = argValue (args, "--wav"); wav.isNotEmpty())
    {
        AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<AudioFormatReader> reader (fm.createReaderFor (File::getCurrentWorkingDirectory().getChildFile (wav)));
        if (reader == nullptr) { std::cerr << "wav?" << std::endl; return 4; }
        audio.setSize (2, (int) std::min<int64> (reader->lengthInSamples, (int64) (seconds * reader->sampleRate)));
        reader->read (&audio, 0, audio.getNumSamples(), 0, true, true);
        if (reader->sampleRate != sr) std::cerr << "note: wav sample rate " << reader->sampleRate << " (features use it as-is)" << std::endl;
    }
    int parts = 0;
    for (auto& p : StringArray::fromTokens (argValue (args, "--stems", "all"), ",", ""))
        parts |= p == "drums" ? fhvis::test::drums : p == "bass" ? fhvis::test::bass : p == "synth" ? fhvis::test::synth : p == "all" ? fhvis::test::all : 0;
    if (parts == 0) parts = fhvis::test::all;
    if (audio.getNumSamples() == 0)
        audio = fhvis::test::track (seconds, sr, 0.55f, parts);

    fhvis::FeatureExtractor fx;
    fx.prepare (sr);
    fx.setOfflineAudio (audio.getReadPointer (0), audio.getReadPointer (1), audio.getNumSamples());   // offline: genauer (Vorausschau)
    fhvis::BeatClock clock;
    clock.setBpm (fhvis::test::bpm);

    std::vector<double> stills;
    for (auto& s : StringArray::fromTokens (argValue (args, "--stills"), ",", ""))
        if (s.isNotEmpty()) stills.push_back (s.getDoubleValue());

    Mp4Writer writer;
    const bool writeMp4 = mp4Arg.isNotEmpty();
    if (writeMp4)
    {
        Mp4Writer::Options mo;
        mo.width = W; mo.height = H; mo.fps = fps; mo.sampleRate = (int) sr; mo.channels = 2;
        if (! writer.open (outDir.getChildFile (mp4Arg), mo))
        {
            std::cerr << "mp4: " << writer.error() << std::endl;
            return 5;
        }
    }

    // --- Nahtloser Loop: --loop-seconds S oder --loop-bars B (Takte nach BPM), Überblendung --loop-fade S
    const double loopBars = argValue (args, "--loop-bars", "0").getDoubleValue();
    double loopSeconds = argValue (args, "--loop-seconds", "0").getDoubleValue();
    if (loopBars > 0.0) loopSeconds = loopBars * 4.0 * 60.0 / fhvis::test::bpm;
    if (loopSeconds > 0.0)
    {
        fhvis::LoopExport::Settings ls;
        ls.width = W; ls.height = H; ls.fps = fps;
        ls.frames = (int) std::lround (loopSeconds * fps);
        ls.fadeFrames = (int) std::lround (argValue (args, "--loop-fade", "1.0").getDoubleValue() * fps);
        ls.seed = opt.seed;
        ls.options = opt;
        const int total = ls.frames + ls.fadeFrames;
        // Merkmale je Zeitachsen-Bild vorab (deterministisch)
        AudioBuffer<float> la = fhvis::test::track (total / (double) fps + 0.5, sr, 0.55f, parts);
        fhvis::FeatureExtractor lfx;
        lfx.prepare (sr);
        lfx.setOfflineAudio (la.getReadPointer (0), la.getReadPointer (1), la.getNumSamples());
        fhvis::BeatClock lclock;
        lclock.setBpm (fhvis::test::bpm);
        std::vector<fhvis::AudioFeatures> feats ((size_t) total);
        int64 lpos = 0;
        for (int f = 0; f < total; ++f)
        {
            const int64 until = std::min<int64> (la.getNumSamples(), (int64) std::llround ((f + 1.0) / fps * sr));
            if (until > lpos) { lfx.push (la.getReadPointer (0, (int) lpos), la.getReadPointer (1, (int) lpos), (int) (until - lpos)); lpos = until; }
            feats[(size_t) f] = lfx.current();
            lclock.fill (feats[(size_t) f], f / (double) fps);
        }
        Mp4Writer lw;
        if (writeMp4)
        {
            Mp4Writer::Options mo;
            mo.width = W; mo.height = H; mo.fps = fps; mo.sampleRate = (int) sr; mo.channels = 2;
            if (! lw.open (outDir.getChildFile (mp4Arg), mo)) { std::cerr << "mp4: " << lw.error() << std::endl; return 5; }
        }
        std::vector<uint8_t> first, last;
        double maxStep = 0.0, sumStep = 0.0, seam = 0.0;
        std::vector<uint8_t> prev;
        auto diff = [] (const std::vector<uint8_t>& x, const std::vector<uint8_t>& y)
        {
            double d = 0.0;
            for (size_t i = 0; i < x.size(); i += 4) d += std::abs ((int) x[i] - (int) y[i]) + std::abs ((int) x[i + 1] - (int) y[i + 1]) + std::abs ((int) x[i + 2] - (int) y[i + 2]);
            return d / (double) (x.size() / 4) / 3.0;
        };
        const int spf = (int) std::lround (sr / fps);
        String err;
        const bool ok = fhvis::LoopExport::render (ls, [&] (fhvis::Engine& e)
        {
            e.setScene (scene, 0.0f);
            e.setGlobals (g);
            for (int i = 0; i < args.size(); ++i)
                if (args[i] == "--param" && i + 1 < args.size())
                    e.setParam (args[i + 1].upToFirstOccurrenceOf ("=", false, false).getIntValue(), (float) args[i + 1].fromFirstOccurrenceOf ("=", false, false).getDoubleValue());
            if (auto t = argValue (args, "--text"); t.isNotEmpty()) e.media().setText (t);
        },
        [&] (int f) { return feats[(size_t) juce::jlimit (0, total - 1, f)]; },
        [&] (const std::vector<uint8_t>& px, int j)
        {
            if (j == 0) first = px;
            if (j == ls.frames - 1) last = px;
            if (! prev.empty()) { const double d = diff (prev, px); maxStep = std::max (maxStep, d); sumStep += d; }
            prev = px;
            if (writeMp4)
            {
                lw.writeFrame (px.data(), W * 4);
                const auto m = fhvis::LoopExport::mapFrame (j, ls.frames, ls.fadeFrames);
                AudioBuffer<float> chunk (2, spf);
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < spf; ++i)
                    {
                        const int ia = m.a * spf + i;
                        float v = ia < la.getNumSamples() ? la.getSample (c, ia) : 0.0f;
                        if (m.b >= 0)
                        {
                            const int ib = m.b * spf + i;
                            const float w = ((float) (m.b) + (float) i / spf + 1.0f) / (float) ls.fadeFrames;
                            v = v * (1.0f - std::min (1.0f, w)) + la.getSample (c, ib) * std::min (1.0f, w);
                        }
                        chunk.setSample (c, i, v);
                    }
                const float* ch[2] = { chunk.getReadPointer (0), chunk.getReadPointer (1) };
                lw.writeAudio (ch, 2, spf);
            }
            for (double st : stills)
                if (j == (int) std::lround (st * fps))
                    savePng (toImage (px, W, H), outDir.getChildFile (String (fhvis::Engine::sceneInfo (scene).id) + "_loop_" + String (st, 2) + ".png"));
        }, err);
        if (! ok) { std::cerr << "loop: " << err << std::endl; return 8; }
        if (writeMp4 && ! lw.finish()) { std::cerr << "mp4 finish" << std::endl; return 6; }
        seam = diff (last, first);
        const double meanStep = sumStep / std::max (1, ls.frames - 1);
        std::cout << "loop " << ls.frames << " frames (" << String (loopSeconds, 2) << " s), seam step " << String (seam, 3)
                  << ", mean step " << String (meanStep, 3) << ", max step " << String (maxStep, 3) << ", GL errors " << fhvis::gl::errorCount() << std::endl;
        engine.shutdown();
        return 0;
    }

    // Vorschau für den Szenen-Browser: --preview <Ordner> → preview.jpg (Bild bei 5 s) + strip.jpg (24 Bilder 2..7,75 s, 320 x 180)
    const String previewArg = argValue (args, "--preview");
    const File previewDir = previewArg.isNotEmpty() ? File::getCurrentWorkingDirectory().getChildFile (previewArg) : File();
    Image strip;
    if (previewDir != File())
    {
        previewDir.createDirectory();
        strip = Image (Image::RGB, 24 * 320, 180, true);
    }

    const int frames = (int) std::lround (seconds * fps);
    std::vector<uint8_t> px;
    std::vector<Image> sheetImages;
    int64 audioPos = 0;
    const auto started = Time::getMillisecondCounterHiRes();
    double gpuMs = 0.0;
    for (int f = 0; f < frames; ++f)
    {
        const double t = clockOffset + (double) f / fps;
        for (auto& [when, s] : switches)
            if (std::abs (t - clockOffset - when) < 0.5 / fps)
                engine.setScene (s, 1.5f);

        const int64 until = std::min<int64> (audio.getNumSamples(), (int64) std::llround ((t - clockOffset + 1.0 / fps) * sr));
        if (until > audioPos)
        {
            const int n = (int) (until - audioPos);
            fx.push (audio.getReadPointer (0, (int) audioPos), audio.getReadPointer (1, (int) audioPos), n);
            if (writeMp4)
            {
                const float* ch[2] = { audio.getReadPointer (0, (int) audioPos), audio.getReadPointer (1, (int) audioPos) };
                writer.writeAudio (ch, 2, n);
            }
            audioPos = until;
        }
        auto feats = fx.current();
        clock.fill (feats, t);
        engine.setFeatures (feats);

        const auto r0 = Time::getMillisecondCounterHiRes();
        engine.render (t, W, H);
        engine.readPixels (px);
        gpuMs += Time::getMillisecondCounterHiRes() - r0;

        if (f == 0)
            std::cout << "first frame " << String (Time::getMillisecondCounterHiRes() - r0, 1) << " ms" << std::endl;
        if (writeMp4)
            writer.writeFrame (px.data(), W * 4);

        if (strip.isValid())
        {
            const double ts = (double) f / fps;
            for (int k = 0; k < 24; ++k)
                if (f == (int) std::lround ((2.0 + 0.25 * k) * fps))
                {
                    Graphics g (strip);
                    g.setImageResamplingQuality (Graphics::highResamplingQuality);
                    g.drawImage (toImage (px, W, H), k * 320, 0, 320, 180, 0, 0, W, H);
                }
            if (f == (int) std::lround (5.0 * fps))
            {
                Image prev (Image::RGB, 640, 360, true);
                {
                    Graphics g (prev);
                    g.setImageResamplingQuality (Graphics::highResamplingQuality);
                    g.drawImage (toImage (px, W, H), 0, 0, 640, 360, 0, 0, W, H);
                }
                saveJpg (prev, previewDir.getChildFile ("preview.jpg"));
            }
            ignoreUnused (ts);
        }

        for (double s : stills)
            if (f == (int) std::lround (s * fps))
            {
                auto img = toImage (px, W, H);
                savePng (img, outDir.getChildFile (String (fhvis::Engine::sceneInfo (scene).id) + "_" + String (s, 2) + ".png"));
                if (sheet)
                    sheetImages.push_back (img);
            }
    }
    if (writeMp4 && ! writer.finish())
    {
        std::cerr << "mp4 finish: " << writer.error() << std::endl;
        return 6;
    }
    if (strip.isValid())
        saveJpg (strip, previewDir.getChildFile ("strip.jpg"));
    if (sheet && ! sheetImages.empty())
    {
        const int cols = 3, rows = ((int) sheetImages.size() + cols - 1) / cols;
        Image s (Image::ARGB, cols * (W / 3), rows * (H / 3), true);
        {
            Image::BitmapData dst (s, Image::BitmapData::writeOnly);
            for (size_t i = 0; i < sheetImages.size(); ++i)
            {
                Image::BitmapData src (sheetImages[i], Image::BitmapData::readOnly);
                const int ox = (int) (i % cols) * (W / 3), oy = (int) (i / cols) * (H / 3);
                for (int y = 0; y < H / 3; ++y)
                    for (int x = 0; x < W / 3; ++x)
                    {
                        int acc[3] = {};
                        for (int sy = 0; sy < 3; ++sy)
                            for (int sx = 0; sx < 3; ++sx)
                            {
                                const auto* p = src.getPixelPointer (x * 3 + sx, y * 3 + sy);
                                acc[0] += p[0]; acc[1] += p[1]; acc[2] += p[2];
                            }
                        auto* d = dst.getPixelPointer (ox + x, oy + y);
                        d[0] = (uint8) (acc[0] / 9); d[1] = (uint8) (acc[1] / 9); d[2] = (uint8) (acc[2] / 9); d[3] = 255;
                    }
            }
        }
        savePng (s, outDir.getChildFile (String (fhvis::Engine::sceneInfo (scene).id) + "_sheet.png"));
    }
    const double total = Time::getMillisecondCounterHiRes() - started;
    std::cout << "audio: impacts " << fx.current().kickCount << ", kicks " << fx.current().drumKickCount << ", notes " << fx.current().noteCount << std::endl;
    std::cout << "frames " << frames << ", render+readback avg " << String (gpuMs / frames, 2) << " ms, total " << String (total / 1000.0, 1)
              << " s, GL errors " << fhvis::gl::errorCount() << (engine.lastError().isNotEmpty() ? " (" + engine.lastError() + ")" : String()) << std::endl;
    engine.shutdown();
    return fhvis::gl::errorCount() == 0 ? 0 : 7;
}
