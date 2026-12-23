// FH Visuals: Prüfung am ganzen Plugin und an der Engine (gegen den Plugin-Code gelinkt).
//   - Audio-Durchlauf bitgenau (44,1/48/96 kHz, verschiedene Blockgrößen), Latenz 0
//   - jede Szene: rendert ohne GL-Fehler, Bild nicht leer
//   - deterministischer Export: zweimal dieselbe Folge → identische Pixel
//   - Rückfallebene ohne Compute (GL 3.3 Core): Teilchen-Szene rendert, keine Fehler
//   - Modell-Leser: OBJ, STL (binär), PLY (ASCII), glTF (eingebettet), GLB
//   - MP4-Export (Media Foundation) + Video als Medium in der Bild-Szene
//   - Spout: Sender anlegen, mit eigenem Empfänger lesen

#include "VisualsProcessor.h"
#include "GlContext.h"
#include "Mp4Writer.h"
#include "SpoutSender.h"
#include "TestTrack.h"
#include "LoopExport.h"
#include "Library/SceneStore.h"
#include "Library/Crypto.h"
#include <iostream>

using namespace juce;
using namespace fhvis;

namespace
{
    int failures = 0;
    void check (bool ok, const String& what)
    {
        std::cout << (ok ? "  ok    " : "  FAIL  ") << what << std::endl;
        if (! ok) ++failures;
    }

    uint64_t hashPixels (const std::vector<uint8_t>& px)
    {
        uint64_t h = 1469598103934665603ull;
        for (auto b : px) { h ^= b; h *= 1099511628211ull; }
        return h;
    }

    double meanLuma (const std::vector<uint8_t>& px)
    {
        double s = 0.0;
        for (size_t i = 0; i + 3 < px.size(); i += 4 * 7)
            s += 0.0722 * px[i] + 0.7152 * px[i + 1] + 0.2126 * px[i + 2];
        return s / (double) (px.size() / (4 * 7));
    }

    /** Folge von Bildern rendern (Testsignal), Hash aller Bilder zurück. */
    uint64_t renderSequence (Engine& e, int scene, int frames, int w, int h, double& luma, uint32_t seed = 7)
    {
        e.reset (seed);
        e.setScene (scene, 0.0f);
        FeatureExtractor fx;
        fx.prepare (48000.0);
        BeatClock clock;
        clock.setBpm (test::bpm);
        static const auto audio = test::track (4.0, 48000.0);
        std::vector<uint8_t> px;
        uint64_t h2 = 0;
        int64 pos = 0;
        luma = 0.0;
        for (int f = 0; f < frames; ++f)
        {
            const double t = f / 30.0;
            const int64 until = std::min<int64> (audio.getNumSamples(), (int64) ((t + 1.0 / 30.0) * 48000.0));
            if (until > pos) { fx.push (audio.getReadPointer (0, (int) pos), audio.getReadPointer (1, (int) pos), (int) (until - pos)); pos = until; }
            auto feats = fx.current();
            clock.fill (feats, t);
            e.setFeatures (feats);
            e.render (t, w, h);
            e.readPixels (px);
            h2 = h2 * 31 + hashPixels (px);
        }
        luma = meanLuma (px);
        return h2;
    }


    double meanDiff (const std::vector<uint8_t>& x, const std::vector<uint8_t>& y)
    {
        double d = 0.0;
        for (size_t i = 0; i + 3 < x.size(); i += 4)
            d += std::abs ((int) x[i] - (int) y[i]) + std::abs ((int) x[i + 1] - (int) y[i + 1]) + std::abs ((int) x[i + 2] - (int) y[i + 2]);
        return d / (double) (x.size() / 4) / 3.0;
    }

    /** Detail: mittlerer Betrag des Helligkeits-Gradienten. */
    double detail (const std::vector<uint8_t>& px, int w, int h)
    {
        double s = 0.0;
        for (int y = 1; y < h; ++y)
            for (int x = 1; x < w; ++x)
            {
                const size_t i = ((size_t) y * w + x) * 4;
                s += std::abs ((int) px[i + 1] - (int) px[i + 1 - 4]) + std::abs ((int) px[i + 1] - (int) px[i + 1 - (size_t) w * 4]);
            }
        return s / ((double) w * h);
    }

    struct RunStats { double luma = 0.0, step = 0.0, detail = 0.0; };

    /** Szene ab Uhrzeit offset (s) rendern: mittlerer Bildschritt, Helligkeit und Detail des letzten Bildes. */
    RunStats runAt (Engine& e, int scene, double offset, int frames, int w, int h)
    {
        e.reset (7, offset);
        e.setScene (scene, 0.0f);
        FeatureExtractor fx;
        fx.prepare (48000.0);
        BeatClock clock;
        clock.setBpm (test::bpm);
        static const auto audio = test::track (4.0, 48000.0);
        std::vector<uint8_t> px, prev;
        RunStats st;
        int64 pos = 0;
        for (int f = 0; f < frames; ++f)
        {
            const double t = offset + f / 30.0;
            const int64 until = std::min<int64> (audio.getNumSamples(), (int64) ((f + 1) / 30.0 * 48000.0));
            if (until > pos) { fx.push (audio.getReadPointer (0, (int) pos), audio.getReadPointer (1, (int) pos), (int) (until - pos)); pos = until; }
            auto feats = fx.current();
            clock.fill (feats, t);
            e.setFeatures (feats);
            e.render (t, w, h);
            e.readPixels (px);
            if (! prev.empty() && f >= frames / 2) st.step += meanDiff (prev, px);
            prev = px;
        }
        st.step /= (double) (frames - frames / 2);
        st.luma = meanLuma (px);
        st.detail = detail (px, w, h);
        return st;
    }

    void writeTestModels (const File& dir)
    {
        // OBJ: Tetraeder
        dir.getChildFile ("t.obj").replaceWithText ("v 0 0 0\nv 1 0 0\nv 0 1 0\nv 0 0 1\nf 1 3 2\nf 1 2 4\nf 1 4 3\nf 2 3 4\n");
        // PLY ASCII
        dir.getChildFile ("t.ply").replaceWithText ("ply\nformat ascii 1.0\nelement vertex 4\nproperty float x\nproperty float y\nproperty float z\n"
                                                    "element face 2\nproperty list uchar int vertex_indices\nend_header\n0 0 0\n1 0 0\n1 1 0\n0 1 0\n3 0 1 2\n3 0 2 3\n");
        // STL binär: 2 Dreiecke
        MemoryOutputStream stl;
        for (int i = 0; i < 80; ++i) stl.writeByte (0);
        stl.writeInt (2);
        const float tris[2][9] = { { 0, 0, 0, 1, 0, 0, 0, 1, 0 }, { 1, 0, 0, 1, 1, 0, 0, 1, 0 } };
        for (auto& t : tris)
        {
            for (int k = 0; k < 3; ++k) stl.writeFloat (0.0f);
            for (float v : t) stl.writeFloat (v);
            stl.writeShort (0);
        }
        dir.getChildFile ("t.stl").replaceWithData (stl.getData(), stl.getDataSize());
        // glTF mit eingebettetem Puffer: ein Dreieck (3 Positionen float), ohne Indizes
        MemoryOutputStream buf;
        const float pos[9] = { 0, 0, 0, 1, 0, 0, 0, 1, 0 };
        for (float v : pos) buf.writeFloat (v);
        const auto b64 = Base64::toBase64 (buf.getData(), buf.getDataSize());
        const String json = "{\"asset\":{\"version\":\"2.0\"},\"scene\":0,\"scenes\":[{\"nodes\":[0]}],\"nodes\":[{\"mesh\":0,\"translation\":[1,2,3]}],"
                            "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0}}]}],"
                            "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
                            "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
                            "\"buffers\":[{\"byteLength\":36,\"uri\":\"data:application/octet-stream;base64," + b64 + "\"}]}";
        dir.getChildFile ("t.gltf").replaceWithText (json);
        // GLB: gleicher Inhalt, binär
        const String glbJson = json.replace (",\"uri\":\"data:application/octet-stream;base64," + b64 + "\"", "");
        MemoryBlock jsonBytes (glbJson.toRawUTF8(), glbJson.getNumBytesAsUTF8());
        while (jsonBytes.getSize() % 4 != 0) jsonBytes.append (" ", 1);
        MemoryOutputStream glb;
        glb.write ("glTF", 4);
        glb.writeInt (2);
        glb.writeInt ((int) (12 + 8 + jsonBytes.getSize() + 8 + buf.getDataSize()));
        glb.writeInt ((int) jsonBytes.getSize()); glb.writeInt (0x4E4F534A); glb.write (jsonBytes.getData(), jsonBytes.getSize());
        glb.writeInt ((int) buf.getDataSize()); glb.writeInt (0x004E4942); glb.write (buf.getData(), buf.getDataSize());
        dir.getChildFile ("t.glb").replaceWithData (glb.getData(), glb.getDataSize());
    }
}

#include "VisualsEditor.h"

/** Bilder der Oberfläche (FHVIS_UI_SHOTS = Zielordner; mit FHVIS_SCENES_ROOT + FHVIS_CATALOG_URL auf eine Testquelle). */
static int uiShots (const File& out)
{
    out.createDirectory();
    VisualsProcessor proc;
    String err;
    auto& st = proc.store();
    st.refreshCatalog (err);
    const auto cat = st.catalog();
    for (auto& e : cat.scenes) { st.previewFile (e, false, err); st.previewFile (e, true, err); }
    if (auto* k = cat.find ("kleinian")) { st.install (*k, err); proc.scenesChanged(); }
    proc.activateScene ("lotus");
    std::unique_ptr<AudioProcessorEditor> ed (proc.createEditor());
    ed->setSize (1360, 820);
    auto* ve = dynamic_cast<VisualsEditor*> (ed.get());
    const char* names[] { "browser", "live", "output" };
    for (int t = 0; t < 3; ++t)
    {
        ve->showTab ((VisualsEditor::Tab) t);
        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        const auto f = out.getChildFile (String ("ui_") + names[t] + ".png");
        f.deleteFile();
        FileOutputStream os (f);
        PNGImageFormat().writeImageToStream (img, os);
        std::cout << "  " << f.getFullPathName() << std::endl;
    }
    return 0;
}

int main()
{
    ScopedJuceInitialiser_GUI gui;
    if (auto shots = SystemStats::getEnvironmentVariable ("FHVIS_UI_SHOTS", {}); shots.isNotEmpty())
        return uiShots (File (shots));
    std::cout << "FH Visuals: Plugin- und Engine-Test" << std::endl;

    // --- 1. Durchlauf bitgenau
    {
        VisualsProcessor proc;
        check (proc.getLatencySamples() == 0, "Latenz 0");
        bool exact = true;
        for (double sr : { 44100.0, 48000.0, 96000.0 })
            for (int block : { 64, 512, 1023 })
            {
                proc.setPlayConfigDetails (2, 2, sr, block);
                proc.prepareToPlay (sr, block);
                Random rng (42);
                for (int b = 0; b < 20; ++b)
                {
                    AudioBuffer<float> buf (2, block), ref (2, block);
                    for (int ch = 0; ch < 2; ++ch)
                        for (int i = 0; i < block; ++i)
                            buf.setSample (ch, i, rng.nextFloat() * 2.0f - 1.0f);
                    ref.makeCopyOf (buf);
                    MidiBuffer midi;
                    midi.addEvent (MidiMessage::controllerEvent (1, 21, 64), 0);
                    proc.processBlock (buf, midi);
                    for (int ch = 0; ch < 2; ++ch)
                        exact &= std::memcmp (buf.getReadPointer (ch), ref.getReadPointer (ch), sizeof (float) * (size_t) block) == 0;
                }
                proc.releaseResources();
            }
        check (exact, "Audio-Durchlauf bitgenau (44,1/48/96 kHz, Blöcke 64/512/1023, mit MIDI)");
    }

    // --- 1b. Szenen-Pakete, Katalog, Download (lokale Testquelle, eigener Test-Schlüssel)
    {
        StringArray errs;
        const File src (FHVIS_SCENES_SRC);
        const int n = loadScenesFrom (src, &errs);
        check (n >= 11 && errs.isEmpty(), "Szenen-Pakete aus " + src.getFullPathName() + ": " + String (n) + " " + errs.joinIntoString ("; "));
        check (Engine::sceneIndex ("eventhorizon") >= 0 && Engine::sceneIndex ("gyre") >= 0 && Engine::sceneIndex ("kleinian") >= 0, "neue Szenen im Register");

        const auto work = File::getSpecialLocation (File::tempDirectory).getChildFile ("fhvis-store-test");
        work.deleteRecursively();
        const auto feed = work.getChildFile ("feed"), root = work.getChildFile ("Scenes");
        feed.createDirectory();
        // Test-Schlüssel (nicht der echte), Pakete wie FhSceneTool
        uint8_t seed[32];
        Random rng (1234);
        for (auto& b : seed) b = (uint8_t) rng.nextInt (256);
        const auto pk = crypto::ed25519PublicKey (seed);
        auto packScene = [&] (const String& id, const File& out, const String& extraFile = {})
        {
            ZipFile::Builder z;
            const auto d = src.getChildFile (id);
            z.addFile (d.getChildFile ("scene.json"), 9, "scene.json");
            for (auto& f : d.getChildFile ("shaders").findChildFiles (File::findFiles, false, "*.glsl"))
                z.addFile (f, 9, "shaders/" + f.getFileName());
            if (extraFile.isNotEmpty()) z.addFile (d.getChildFile ("scene.json"), 9, extraFile);
            out.deleteFile();
            FileOutputStream os (out);
            z.writeToStream (os, nullptr);
        };
        auto writeCatalog = [&] (const String& shaOverride, const uint8_t* signSeed, bool tamperAfterSigning)
        {
            Array<var> scenes;
            for (auto* id : { "gyre", "kleinian" })
            {
                const auto pkg = feed.getChildFile (String (id) + "-1.0.0.fhscene");
                packScene (id, pkg);
                MemoryBlock data;
                pkg.loadFileAsData (data);
                auto* e = new DynamicObject();
                e->setProperty ("id", id);
                e->setProperty ("version", "1.0.0");
                e->setProperty ("minEngine", "0.2.0");
                e->setProperty ("name", id);
                e->setProperty ("size", (int64) data.getSize());
                e->setProperty ("sha256", shaOverride.isNotEmpty() && String (id) == "gyre" ? shaOverride : SceneStore::sha256Hex (data));
                e->setProperty ("url", pkg.getFileName());
                scenes.add (var (e));
            }
            auto* root = new DynamicObject();
            root->setProperty ("format", 1);
            root->setProperty ("scenes", scenes);
            auto text = JSON::toString (var (root), false);
            const auto sig = crypto::ed25519Sign (signSeed, text.toRawUTF8(), text.getNumBytesAsUTF8());
            if (tamperAfterSigning) text = text.replace ("gyre", "gyrf");
            feed.getChildFile ("scenes.json").replaceWithText (text, false, false, "\n");
            // signiert wird über die geschriebenen Bytes (ohne nachträgliche Änderung)
            MemoryBlock written;
            feed.getChildFile ("scenes.json").loadFileAsData (written);
            const auto sig2 = tamperAfterSigning ? sig : crypto::ed25519Sign (signSeed, written.getData(), written.getSize());
            feed.getChildFile ("scenes.json.sig").replaceWithText (String (crypto::toHex (sig2.data(), 64)));
        };
        SceneStore::Config cfg;
        cfg.root = root;
        cfg.catalogUrl = URL (feed.getChildFile ("scenes.json")).toString (false);
        cfg.allowLocalSources = true;
        cfg.publicKey = pk;
        SceneStore store (cfg);
        String err;

        // 1) gültiger Katalog, Download + Installation
        writeCatalog ({}, seed, false);
        const bool refreshed = store.refreshCatalog (err);
        check (refreshed && store.catalog().scenes.size() == 2 && ! store.isOffline(), "Katalog aus lokaler Quelle, Signatur gültig " + err);
        const auto cat1 = store.catalog();
        const auto* g = cat1.find ("gyre");
        bool installed = g != nullptr && store.install (*g, err);
        check (installed && store.installedVersion ("gyre") == "1.0.0" && root.getChildFile ("gyre").getChildFile ("shaders").getChildFile ("gyre.glsl").existsAsFile(),
               "Download + Installation aus lokaler Quelle " + err);
        check (loadScenesFrom (root) == 1 && Engine::sceneManifest (Engine::sceneIndex ("gyre")).directory == root.getChildFile ("gyre"), "installierte Szene ins Register übernommen");

        // 2) kaputte Prüfsumme: nichts wird installiert
        store.uninstall ("gyre", err);
        writeCatalog (String::repeatedString ("ab", 32), seed, false);
        store.refreshCatalog (err);
        err = {};
        const auto cat2 = store.catalog();
        const auto* g2 = cat2.find ("gyre");
        const bool badOk = g2 != nullptr && store.install (*g2, err);
        check (! badOk && err.contains ("Checksum") && ! root.getChildFile ("gyre").exists(), "falsche Prüfsumme: abgelehnt, nichts installiert (" + err + ")");

        // 3) falsche Signatur (anderer Schlüssel) und nachträglich geänderter Katalog
        uint8_t other[32];
        for (auto& b : other) b = (uint8_t) rng.nextInt (256);
        writeCatalog ({}, other, false);
        err = {};
        const bool wrongKey = store.refreshCatalog (err);
        check (! wrongKey && err.contains ("signature"), "fremder Schlüssel: Katalog abgelehnt (" + err + ")");
        writeCatalog ({}, seed, true);
        err = {};
        const bool tampered = store.refreshCatalog (err);
        check (! tampered && err.contains ("signature"), "nachträglich geänderter Katalog: abgelehnt (" + err + ")");

        // 4) offline: Quelle weg → gespeicherter (geprüfter) Katalog
        writeCatalog ({}, seed, false);
        store.refreshCatalog (err);
        feed.deleteRecursively();
        err = {};
        const bool online = store.refreshCatalog (err);
        check (! online && store.isOffline() && store.catalog().scenes.size() == 2, "offline: gespeicherter Katalog wird benutzt (" + err + ")");
        // gespeicherter Katalog manipuliert → nicht benutzt
        root.getChildFile ("catalog-cache.json").replaceWithText ("{\"format\":1,\"scenes\":[]}");
        SceneStore store2 (cfg);
        err = {};
        check (! store2.loadCachedCatalog (err) && err.contains ("signature"), "manipulierter Zwischenspeicher: abgelehnt");

        // 5) nur https (ohne ausdrückliche Testfreigabe)
        SceneStore::Config strict = cfg;
        strict.allowLocalSources = false;
        strict.catalogUrl = "http://example.com/scenes.json";
        SceneStore store3 (strict);
        MemoryBlock mb;
        err = {};
        check (! store3.fetch ("http://example.com/x", mb, 100, err) && ! store3.fetch (URL (work).toString (false), mb, 100, err), "nur https-Downloads (http/file ohne Testfreigabe abgelehnt)");

        // 6) unsichere Pakete
        feed.createDirectory();
        SceneManifest m;
        const auto bad1 = feed.getChildFile ("bad1.fhscene"), bad2 = feed.getChildFile ("bad2.fhscene");
        packScene ("gyre", bad1, "../evil.glsl");
        packScene ("gyre", bad2, "shaders/run.exe");
        err = {};
        const bool u1 = SceneStore::unpackPackage (bad1, work.getChildFile ("x1"), m, err);
        const auto e1 = err;
        err = {};
        const bool u2 = SceneStore::unpackPackage (bad2, work.getChildFile ("x2"), m, err);
        check (! u1 && ! u2 && ! work.getChildFile ("evil.glsl").exists(), "unsichere Pakete abgelehnt (" + e1 + " / " + err + ")");
        // 7) Szene verlangt neuere Engine
        SceneManifest future;
        future.parse (src.getChildFile ("gyre").getChildFile ("scene.json").loadFileAsString(), err);
        future.minEngine = "9.0.0";
        future.directory = src.getChildFile ("gyre");
        err = {};
        check (registerScene (future, err) < 0 && err.contains ("newer"), "Szene für neuere Engine abgelehnt");
        work.deleteRecursively();
        loadScenesFrom (src);   // Register wieder auf die Quell-Szenen
    }

    // --- 2. Engine (eigener Kontext, bestes Profil)
    GlContext ctx;
    if (! ctx.create())
    {
        check (false, "OpenGL-Kontext: " + ctx.error());
        return 1;
    }
    {
        Engine e;
        String err;
        Engine::Options o;
        o.quality = Quality::medium;
        const bool initOk = e.init (o, err);
        check (initOk, "Engine init (" + e.caps().renderer + ", GL " + String (e.caps().major) + "." + String (e.caps().minor) + ") " + err);
        const int before = fhvis::gl::errorCount();
        for (int s = 0; s < Engine::sceneCount(); ++s)
        {
            double luma = 0.0;
            renderSequence (e, s, 45, 640, 360, luma);
            check (e.scene() == s && luma > 3.0, String ("Szene ") + Engine::sceneInfo (s).id + ": Bild nicht leer (Helligkeit " + String (luma, 1) + ")");
        }
        check (fhvis::gl::errorCount() == before && e.lastError().isEmpty(), "keine GL-Fehler in allen Szenen " + e.lastError());
        {
            double l0 = 0.0, l1 = 0.0, l2 = 0.0;
            const int lotus = Engine::sceneIndex ("lotus");
            const auto h0 = renderSequence (e, lotus, 20, 480, 270, l0);
            TextOverlay t;
            t.enabled = true; t.text = "FADERHAUS"; t.animation = TextOverlay::Animation::none;
            e.setTextOverlay (t);
            const auto h1 = renderSequence (e, lotus, 20, 480, 270, l1);
            t.integrate = true;
            e.setTextOverlay (t);
            const auto h2 = renderSequence (e, lotus, 20, 480, 270, l2);
            e.setTextOverlay ({});
            check (h0 != h1 && h1 != h2 && h2 != h0 && l1 > l0 && fhvis::gl::errorCount() == before, "Text: Overlay und in Lotus eingebunden ändern das Bild, keine GL-Fehler");
        }

        // deterministisch
        bool same = true;
        for (int s = 0; s < Engine::sceneCount(); ++s)
        {
            double l1, l2;
            const auto h1 = renderSequence (e, s, 40, 480, 270, l1);
            const auto h2 = renderSequence (e, s, 40, 480, 270, l2);
            if (h1 != h2) { same = false; std::cout << "    abweichend: " << Engine::sceneInfo (s).id << std::endl; }
        }
        check (same, "deterministischer Export: gleiche Folge → identische Pixel (alle Szenen)");

        // Szenenwechsel mit Überblendung
        double l;
        e.reset (1);
        e.setScene (0, 0.0f);
        e.render (0.0, 320, 180);
        e.setScene (1, 0.5f);
        for (int f = 1; f < 10; ++f) e.render (f / 30.0, 320, 180);
        check (e.isTransitioning(), "Überblendung läuft");
        for (int f = 10; f < 30; ++f) e.render (f / 30.0, 320, 180);
        check (! e.isTransitioning() && e.scene() == 1 && fhvis::gl::errorCount() == before, "Überblendung beendet, keine Fehler");
        juce::ignoreUnused (l);

        // Langzeit: simulierte 10 h Laufzeit – kein Präzisionsverlust (kein Zittern, Detail bleibt, Bild nicht leer)
        for (int s = 0; s < Engine::sceneCount(); ++s)
        {
            // Referenz: frühe Zeitpunkte (Präzision dort sicher). Mehrere, weil taktgesteuerte Szenen (Formen, Moden)
            // nach 10 h legitim in einem anderen Zustand stehen.
            RunStats a;
            double detailMin = 1e9, detailMax = 0.0, stepMax = 0.0;
            for (double ref : { 0.0, 60.0, 600.0 })
            {
                const auto r = runAt (e, s, ref, 40, 480, 270);
                if (ref == 0.0) a = r;
                detailMin = std::min (detailMin, r.detail); detailMax = std::max (detailMax, r.detail); stepMax = std::max (stepMax, r.step);
            }
            const auto b = runAt (e, s, 36000.0, 40, 480, 270);
            const bool ok = b.luma > 2.0 && b.step < stepMax * 3.0 + 1.5 && b.detail > detailMin * 0.4 && b.detail < detailMax * 2.5 + 1.0;
            check (ok, String ("10 h: ") + Engine::sceneInfo (s).id + " (Schritt " + String (a.step, 2) + " -> " + String (b.step, 2)
                           + ", Detail " + String (a.detail, 2) + " -> " + String (b.detail, 2) + ", Helligkeit " + String (b.luma, 1) + ")");
        }

        // Nahtloser Loop: Schritt letztes -> erstes Bild wie ein normaler Bildschritt
        for (auto id : { "fractal", "fluid", "transit", "sand", "coral", "eventhorizon", "gyre", "kleinian" })
        {
            LoopExport::Settings ls;
            ls.width = 320; ls.height = 180; ls.fps = 30; ls.frames = 90; ls.fadeFrames = 20;
            ls.options.quality = Quality::medium;
            const auto audio = test::track (4.0, 48000.0);
            std::vector<AudioFeatures> feats (110);
            FeatureExtractor fx;
            fx.prepare (48000.0);
            BeatClock clock;
            clock.setBpm (test::bpm);
            for (int f = 0; f < 110; ++f)
            {
                fx.push (audio.getReadPointer (0, f * 1600), audio.getReadPointer (1, f * 1600), 1600);
                feats[(size_t) f] = fx.current();
                clock.fill (feats[(size_t) f], f / 30.0);
            }
            std::vector<uint8_t> first, prev, last;
            double sum = 0.0, maxStep = 0.0;
            String lerr;
            const int sceneIdx = Engine::sceneIndex (id);
            const bool ok = LoopExport::render (ls, [sceneIdx] (Engine& en) { en.setScene (sceneIdx, 0.0f); },
                [&feats] (int f) { return feats[(size_t) juce::jlimit (0, 109, f)]; },
                [&] (const std::vector<uint8_t>& px, int j)
                {
                    if (j == 0) first = px;
                    if (! prev.empty()) { const double d = meanDiff (prev, px); sum += d; maxStep = std::max (maxStep, d); }
                    prev = px;
                    last = px;
                }, lerr);
            const double seam = ok ? meanDiff (last, first) : 1e9;
            const double mean = sum / 89.0;
            check (ok && seam <= std::max (maxStep, mean * 2.5) + 0.5, String ("Loop ") + id + ": Naht " + String (seam, 2) + " / mittlerer Schritt " + String (mean, 2)
                                                         + " / größter " + String (maxStep, 2) + " " + lerr);
        }
        check (fhvis::gl::errorCount() == before, "Langzeit + Loop ohne GL-Fehler");

        // Modelle
        auto dir = File::getSpecialLocation (File::tempDirectory).getChildFile ("fhvis_test");
        dir.createDirectory();
        writeTestModels (dir);
        for (auto name : { "t.obj", "t.stl", "t.ply", "t.gltf", "t.glb" })
        {
            String merr;
            auto m = models::load (dir.getChildFile (name), merr);
            check (m != nullptr && m->numTriangles() > 0 && m->normals.size() == m->positions.size(),
                   String ("Modell ") + name + ": " + (m != nullptr ? String ((int) m->numTriangles()) + " Dreiecke" : merr));
        }
        String merr;
        check (e.media().loadFile (dir.getChildFile ("t.glb"), merr), "GLB als Medium laden");
        double ml = 0.0;
        renderSequence (e, Engine::sceneIndex ("model"), 10, 320, 180, ml);
        check (fhvis::gl::errorCount() == before, "Modell-Szene mit geladenem GLB ohne Fehler");

        // MP4-Export + Video als Medium
        auto mp4 = dir.getChildFile ("export.mp4");
        mp4.deleteFile();
        {
            Mp4Writer w;
            Mp4Writer::Options mo;
            mo.width = 640; mo.height = 360; mo.fps = 30;
            const bool opened = w.open (mp4, mo);
            const auto audio = test::track (2.0, 48000.0);
            std::vector<uint8_t> px;
            e.reset (3);
            e.setScene (Engine::sceneIndex ("fractal"), 0.0f);
            FeatureExtractor fx;
            fx.prepare (48000.0);
            for (int f = 0; f < 60 && opened; ++f)
            {
                const int a0 = f * 1600;
                const float* ch[2] = { audio.getReadPointer (0, a0), audio.getReadPointer (1, a0) };
                fx.push (ch[0], ch[1], 1600);
                w.writeAudio (ch, 2, 1600);
                e.setFeatures (fx.current());
                e.render (f / 30.0, 640, 360);
                e.readPixels (px);
                w.writeFrame (px.data(), 640 * 4);
            }
            check (opened && w.finish(), "MP4 schreiben " + w.error());
        }
        const auto probe = Mp4Writer::probe (mp4);
        check (probe.ok && probe.hasVideo && probe.hasAudio && std::abs (probe.seconds - 2.0) < 0.15 && probe.width == 640,
               "MP4 lesbar: " + String (probe.seconds, 2) + " s, " + String (probe.width) + "x" + String (probe.height) + ", Ton " + (probe.hasAudio ? "ja" : "nein"));
        e.media().clearModel();
        check (e.media().loadFile (mp4, merr), "Video als Medium laden " + merr);
        double vl = 0.0;
        renderSequence (e, Engine::sceneIndex ("image"), 30, 320, 180, vl);
        check (vl > 3.0 && fhvis::gl::errorCount() == before, "Bild-Szene mit Video: Bild nicht leer (" + String (vl, 1) + ")");
        e.media().clearImage();

       #ifdef _WIN32
        // Spout
        {
            SpoutSender sp;
            e.render (5.0, 320, 180);
            std::vector<uint8_t> px;
            e.readPixels (px);
            const bool sent = sp.send (e.outputTexture(), e.outputFramebuffer(), 320, 180, "FH Visuals Test");
            juce::gl::glFinish();
            check (sent, "Spout-Sender angelegt " + sp.error());
            check (SpoutSender::listSenders().contains (sp.senderName()), "Spout: Name in der Senderliste (" + sp.senderName() + ")");
            const auto pr = SpoutSender::probe (sp.senderName());
            uint32_t expect = 0;
            std::memcpy (&expect, px.data() + ((size_t) 90 * 320 + 160) * 4, 4);
            check (pr.ok && pr.width == 320 && pr.height == 180 && (pr.centre & 0xffffff) == (expect & 0xffffff),
                   "Spout: Empfänger liest 320x180, Mittelpixel gleich (" + String::toHexString ((int) pr.centre) + " / " + String::toHexString ((int) expect) + ") " + pr.error);
            sp.stop();
            check (! SpoutSender::listSenders().contains ("FH Visuals Test"), "Spout: abgemeldet");
        }
       #endif
        e.shutdown();
    }
    ctx.destroy();

    // --- 3. Rückfallebene: GL 3.3 Core, ohne Compute
    {
        GlContext c33;
        if (! c33.create (GlContext::Profile::core33))
            check (false, "GL 3.3 Core-Kontext: " + c33.error());
        else
        {
            Engine e;
            String err;
            Engine::Options o;
            o.allowCompute = false;
            o.quality = Quality::low;
            const bool initOk = e.init (o, err);
            check (initOk && ! e.caps().compute, "Engine ohne Compute (GL " + String (e.caps().major) + "." + String (e.caps().minor) + " core) " + err);
            const int before = fhvis::gl::errorCount();
            double luma = 0.0;
            for (int s = 0; s < Engine::sceneCount(); ++s)
            {
                renderSequence (e, s, 30, 320, 180, luma);
                check (luma > 3.0, String ("ohne Compute: ") + Engine::sceneInfo (s).id + " (" + String (luma, 1) + ")");
            }
            double la, lb;
            const int ps = Engine::sceneIndex ("particles");
            check (renderSequence (e, ps, 30, 320, 180, la) == renderSequence (e, ps, 30, 320, 180, lb), "ohne Compute: Teilchen deterministisch");
            check (fhvis::gl::errorCount() == before && e.lastError().isEmpty(), "ohne Compute: keine GL-Fehler " + e.lastError());
            e.shutdown();
        }
    }

    std::cout << (failures == 0 ? "ALLES GRUEN" : "FEHLER: " + std::to_string (failures)) << std::endl;
    return failures == 0 ? 0 : 1;
}
