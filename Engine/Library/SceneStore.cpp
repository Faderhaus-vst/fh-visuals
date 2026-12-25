#include "SceneStore.h"
#include "Crypto.h"
#include "CatalogKey.h"
#include <algorithm>

namespace fhvis
{
    namespace
    {
        constexpr juce::int64 maxCatalogBytes = 1024 * 1024, maxPackageBytes = 24 * 1024 * 1024, maxPreviewBytes = 4 * 1024 * 1024;

        Localised loc (const juce::var& v)
        {
            Localised l;
            if (v.isString()) { l.en = v.toString(); return l; }
            l.en = v.getProperty ("en", "").toString();
            l.de = v.getProperty ("de", "").toString();
            return l;
        }

        juce::StringArray strings (const juce::var& v)
        {
            juce::StringArray s;
            if (auto* a = v.getArray())
                for (auto& x : *a) s.add (x.toString());
            return s;
        }

        bool safeAssetName (const juce::String& s)
        {
            // relative Namen ohne Pfad (Release-Assets) oder volle https-Adressen
            return s.startsWith ("https://") || (s.isNotEmpty() && ! s.containsAnyOf ("/\\:") && ! s.contains (".."));
        }
    }

    const CatalogEntry* Catalog::find (const juce::String& id) const
    {
        for (auto& e : scenes)
            if (e.id == id) return &e;
        return nullptr;
    }

    juce::File SceneStore::defaultRoot()
    {
        if (auto env = juce::SystemStats::getEnvironmentVariable ("FHVIS_SCENES_ROOT", {}); env.isNotEmpty())   // Entwicklung/Test
            return juce::File (env);
        return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Faderhaus").getChildFile ("FH Visuals").getChildFile ("Scenes");
    }

    std::array<uint8_t, 32> SceneStore::faderhausPublicKey()
    {
        // Faderhaus FH Visuals Szenen-Katalog (Ed25519). Privater Schlüssel: nur lokal beim Erstellen des Katalogs.
        static const char* hex = FHVIS_CATALOG_PUBLIC_KEY;
        crypto::Bytes b;
        std::array<uint8_t, 32> k {};
        if (crypto::fromHex (hex, b) && b.size() == 32) std::copy (b.begin(), b.end(), k.begin());
        return k;
    }

    SceneStore::Config SceneStore::defaultConfig()
    {
        Config c;
        c.root = defaultRoot();
        c.catalogUrl = "https://github.com/Faderhaus-vst/fh-visuals-scenes/releases/latest/download/scenes.json";
        c.publicKey = faderhausPublicKey();
        if (auto env = juce::SystemStats::getEnvironmentVariable ("FHVIS_CATALOG_URL", {}); env.isNotEmpty())
        {
            c.catalogUrl = env;
            c.allowLocalSources = true;   // Entwicklung/Test: lokale Quelle
        }
        return c;
    }

    SceneStore::SceneStore (Config c) : config (std::move (c))
    {
        config.root.createDirectory();
    }

    SceneStore::~SceneStore()
    {
        {
            std::lock_guard<std::mutex> g (downloadLock);
            closing = true;
            for (auto* d : downloads)
                d->cancel();
        }
        for (auto& j : jobs)
            j.thread.join();
    }

    void SceneStore::runInBackground (std::function<void()> work)
    {
        for (auto it = jobs.begin(); it != jobs.end();)   // fertige aufräumen
        {
            if (! *it->done) { ++it; continue; }
            it->thread.join();
            it = jobs.erase (it);
        }
        auto done = std::make_shared<std::atomic<bool>> (false);
        jobs.push_back ({ std::thread ([work = std::move (work), done] { work(); *done = true; }), done });
    }

    Catalog SceneStore::catalog() const
    {
        std::lock_guard<std::mutex> g (lock);
        return current;
    }

    juce::String SceneStore::sha256Hex (const juce::MemoryBlock& m)
    {
        const auto h = crypto::sha256 (m.getData(), m.getSize());
        return crypto::toHex (h.data(), h.size());
    }

    juce::String SceneStore::resolve (const juce::String& s) const
    {
        if (s.startsWith ("https://") || s.startsWith ("http://") || s.startsWith ("file:"))
            return s;
        return config.catalogUrl.upToLastOccurrenceOf ("/", true, false) + s;
    }

    bool SceneStore::fetch (const juce::String& address, juce::MemoryBlock& out, juce::int64 maxBytes, juce::String& error, Progress progress) const
    {
        out.reset();
        const bool https = address.startsWith ("https://");
        const bool localHttp = address.startsWith ("http://127.0.0.1:") || address.startsWith ("http://127.0.0.1/") || address.startsWith ("http://localhost:");
        const bool file = address.startsWith ("file:");
        if (! https && ! ((localHttp || file) && config.allowLocalSources))
        {
            error = "Only https downloads are allowed (" + address.upToFirstOccurrenceOf (":", false, false) + ")";
            return false;
        }
        if (file)
        {
            const auto f = juce::URL (address).getLocalFile();
            if (! f.existsAsFile()) { error = "Not found: " + f.getFullPathName(); return false; }
            if (f.getSize() > maxBytes) { error = "Download too large"; return false; }
            return f.loadFileAsData (out);
        }
        juce::WebInputStream web (juce::URL (address), false);
        web.withExtraHeaders ("User-Agent: FH-Visuals").withConnectionTimeout (15000);

        // solange sie läuft, kann ~SceneStore die Verbindung abbrechen
        struct Registered
        {
            Registered (const SceneStore& s, juce::WebInputStream& w) : store (s), stream (w)
            {
                std::lock_guard<std::mutex> g (store.downloadLock);
                store.downloads.push_back (&stream);
            }
            ~Registered()
            {
                std::lock_guard<std::mutex> g (store.downloadLock);
                store.downloads.erase (std::find (store.downloads.begin(), store.downloads.end(), &stream));
            }
            const SceneStore& store;
            juce::WebInputStream& stream;
        };
        const Registered registered (*this, web);
        if (closing) { error = "Cancelled"; return false; }

        auto* stream = &web;
        if (! web.connect (nullptr) || web.isError() || closing) { error = closing ? "Cancelled" : "No connection"; return false; }
        const int status = web.getStatusCode();
        if (status != 0 && (status < 200 || status >= 300)) { error = "HTTP " + juce::String (status); return false; }
        const auto total = stream->getTotalLength();
        if (total > maxBytes) { error = "Download too large"; return false; }
        juce::MemoryOutputStream mo (out, false);
        char buf[65536];
        juce::int64 got = 0;
        while (! stream->isExhausted())
        {
            const int n = stream->read (buf, sizeof (buf));
            if (n <= 0) break;
            mo.write (buf, (size_t) n);
            got += n;
            if (got > maxBytes) { error = "Download too large"; return false; }
            if (closing) { error = "Cancelled"; return false; }
            if (progress && ! progress (total > 0 ? (float) got / (float) total : 0.0f)) { error = "Cancelled"; return false; }
        }
        mo.flush();
        if (closing) { error = "Cancelled"; return false; }
        if (total > 0 && got != total) { error = "Download incomplete"; return false; }
        return true;
    }

    bool SceneStore::parseCatalog (const juce::MemoryBlock& json, const juce::String& sigHex, const uint8_t* pk, Catalog& out, juce::String& error)
    {
        crypto::Bytes sig;
        if (! crypto::fromHex (sigHex.trim().toStdString(), sig) || sig.size() != 64)
        {
            error = "Catalog signature missing or malformed";
            return false;
        }
        if (! crypto::ed25519Verify (pk, sig.data(), json.getData(), json.getSize()))
        {
            error = "Catalog signature invalid";
            return false;
        }
        juce::var v;
        const auto r = juce::JSON::parse (json.toString(), v);
        if (r.failed() || (int) v.getProperty ("format", 0) != 1) { error = "Catalog unreadable"; return false; }
        out = {};
        out.generated = v.getProperty ("generated", "").toString();
        if (auto* arr = v.getProperty ("scenes", {}).getArray())
            for (auto& s : *arr)
            {
                CatalogEntry e;
                e.id = s.getProperty ("id", "").toString();
                e.version = s.getProperty ("version", "").toString();
                e.minEngine = s.getProperty ("minEngine", "0.1.0").toString();
                e.name = loc (s.getProperty ("name", e.id));
                e.description = loc (s.getProperty ("description", ""));
                e.style = s.getProperty ("style", "").toString();
                e.tags = strings (s.getProperty ("tags", {}));
                e.reacts = strings (s.getProperty ("reacts", {}));
                e.supports = strings (s.getProperty ("supports", {}));
                e.energy = juce::jlimit (1, 5, (int) s.getProperty ("energy", 3));
                e.size = (juce::int64) s.getProperty ("size", 0);
                e.sha256 = s.getProperty ("sha256", "").toString().toLowerCase();
                e.url = s.getProperty ("url", "").toString();
                e.preview = s.getProperty ("preview", "").toString();
                e.strip = s.getProperty ("strip", "").toString();
                e.featured = (bool) s.getProperty ("featured", false);
                e.isNew = (bool) s.getProperty ("new", false);
                if (! SceneManifest::isValidId (e.id) || e.sha256.length() != 64 || ! safeAssetName (e.url)
                    || (e.preview.isNotEmpty() && ! safeAssetName (e.preview)) || (e.strip.isNotEmpty() && ! safeAssetName (e.strip)))
                    continue;   // ungültiger Eintrag: auslassen
                out.scenes.push_back (e);
            }
        return true;
    }

    bool SceneStore::refreshCatalog (juce::String& error)
    {
        juce::MemoryBlock json, sig;
        juce::String e;
        Catalog c;
        if (fetch (config.catalogUrl, json, maxCatalogBytes, e) && fetch (config.catalogUrl + ".sig", sig, 1024, e)
            && parseCatalog (json, sig.toString(), config.publicKey.data(), c, e))
        {
            config.root.getChildFile ("catalog-cache.json").replaceWithData (json.getData(), json.getSize());
            config.root.getChildFile ("catalog-cache.json.sig").replaceWithData (sig.getData(), sig.getSize());
            std::lock_guard<std::mutex> g (lock);
            current = c;
            offline = false;
            return true;
        }
        error = e;
        juce::String cacheErr;
        offline = true;
        loadCachedCatalog (cacheErr);
        return false;
    }

    bool SceneStore::loadCachedCatalog (juce::String& error)
    {
        juce::MemoryBlock json, sig;
        if (! config.root.getChildFile ("catalog-cache.json").loadFileAsData (json) || ! config.root.getChildFile ("catalog-cache.json.sig").loadFileAsData (sig))
        {
            error = "No saved catalog";
            return false;
        }
        Catalog c;
        if (! parseCatalog (json, sig.toString(), config.publicKey.data(), c, error))
            return false;
        std::lock_guard<std::mutex> g (lock);
        current = c;
        return true;
    }

    juce::String SceneStore::installedVersion (const juce::String& id) const
    {
        const auto f = installedDir (id).getChildFile ("scene.json");
        if (! f.existsAsFile()) return {};
        SceneManifest m;
        juce::String e;
        return m.parse (f.loadFileAsString(), e) ? m.version : juce::String();
    }

    bool SceneStore::unpackPackage (const juce::File& zipFile, const juce::File& dest, SceneManifest& manifest, juce::String& error)
    {
        juce::ZipFile zip (zipFile);
        if (zip.getNumEntries() == 0 || zip.getNumEntries() > 200) { error = "Package is empty or not a scene package"; return false; }
        juce::int64 total = 0;
        bool hasManifest = false;
        for (int i = 0; i < zip.getNumEntries(); ++i)
        {
            const auto* e = zip.getEntry (i);
            const auto name = e->filename.replaceCharacter ('\\', '/');
            if (name.endsWithChar ('/')) continue;   // Ordner
            if (name.startsWithChar ('/') || name.contains ("..") || name.containsChar (':') || name.contains ("//"))
            {
                error = "Package contains an unsafe path: " + name;
                return false;
            }
            const auto dir = name.containsChar ('/') ? name.upToLastOccurrenceOf ("/", false, false) : juce::String();
            const auto ext = name.fromLastOccurrenceOf (".", false, false).toLowerCase();
            const bool ok = (dir.isEmpty() && (name == "scene.json" || name == "preview.jpg" || name == "strip.jpg" || name == "LICENSE" || name == "README.md" || name == "CREDITS.md"))
                         || (dir == "shaders" && ext == "glsl") || (dir == "presets" && ext == "json");
            if (! ok)
            {
                error = "Package contains a file that is not allowed: " + name;
                return false;
            }
            total += e->uncompressedSize;
            if (name == "scene.json") hasManifest = true;
        }
        if (! hasManifest) { error = "Package has no scene.json"; return false; }
        if (total > 40 * 1024 * 1024) { error = "Package too large"; return false; }

        dest.deleteRecursively();
        if (! dest.createDirectory()) { error = "Cannot write " + dest.getFullPathName(); return false; }
        for (int i = 0; i < zip.getNumEntries(); ++i)
        {
            const auto name = zip.getEntry (i)->filename.replaceCharacter ('\\', '/');
            if (name.endsWithChar ('/')) continue;
            const auto target = dest.getChildFile (name);
            if (! target.isAChildOf (dest)) { error = "Unsafe path"; dest.deleteRecursively(); return false; }
            target.getParentDirectory().createDirectory();
            std::unique_ptr<juce::InputStream> in (zip.createStreamForEntry (i));
            juce::FileOutputStream out (target);
            if (in == nullptr || ! out.openedOk() || out.writeFromInputStream (*in, -1) < 0)
            {
                error = "Cannot unpack " + name;
                dest.deleteRecursively();
                return false;
            }
        }
        if (! manifest.parse (dest.getChildFile ("scene.json").loadFileAsString(), error))
        {
            dest.deleteRecursively();
            return false;
        }
        for (auto& s : manifest.shaders)
            if (! dest.getChildFile ("shaders").getChildFile (s + ".glsl").existsAsFile())
            {
                error = "Package is missing shaders/" + s + ".glsl";
                dest.deleteRecursively();
                return false;
            }
        manifest.directory = dest;
        return true;
    }

    bool SceneStore::installFile (const juce::File& pkg, const juce::String& expectedSha, const juce::String& expectedId, SceneManifest& installed, juce::String& error)
    {
        juce::MemoryBlock data;
        if (! pkg.loadFileAsData (data)) { error = "Cannot read package"; return false; }
        if (expectedSha.isNotEmpty() && sha256Hex (data) != expectedSha.toLowerCase())
        {
            error = "Checksum mismatch - download damaged or tampered, nothing installed";
            return false;
        }
        const auto tmp = config.root.getChildFile ((expectedId.isNotEmpty() ? expectedId : juce::String ("package")) + ".tmp");
        SceneManifest m;
        if (! unpackPackage (pkg, tmp, m, error))
            return false;
        if (expectedId.isNotEmpty() && m.id != expectedId)
        {
            error = "Package id does not match the catalog";
            tmp.deleteRecursively();
            return false;
        }
        if (compareVersions (m.minEngine, engineVersion) > 0)
        {
            error = "This scene needs a newer FH Visuals";
            tmp.deleteRecursively();
            return false;
        }
        const auto target = installedDir (m.id);
        const auto old = config.root.getChildFile (m.id + ".old");
        old.deleteRecursively();
        if (target.exists() && ! target.moveFileTo (old)) { error = "Scene folder is in use"; tmp.deleteRecursively(); return false; }
        if (! tmp.moveFileTo (target))
        {
            old.moveFileTo (target);   // zurück
            error = "Cannot install into " + target.getFullPathName();
            return false;
        }
        old.deleteRecursively();
        m.directory = target;
        installed = m;
        return true;
    }

    bool SceneStore::install (const CatalogEntry& e, juce::String& error, Progress progress)
    {
        if (compareVersions (e.minEngine, engineVersion) > 0) { error = "This scene needs a newer FH Visuals"; return false; }
        juce::MemoryBlock data;
        if (! fetch (resolve (e.url), data, maxPackageBytes, error, progress))
            return false;
        if (sha256Hex (data) != e.sha256)
        {
            error = "Checksum mismatch - download damaged or tampered, nothing installed";
            return false;
        }
        const auto f = config.root.getChildFile (e.id + ".download");
        if (! f.replaceWithData (data.getData(), data.getSize())) { error = "Cannot write " + f.getFullPathName(); return false; }
        SceneManifest m;
        const bool ok = installFile (f, e.sha256, e.id, m, error);
        f.deleteFile();
        if (ok && m.version != e.version)
        {
            error = "Package version does not match the catalog";
            uninstall (e.id, error);
            return false;
        }
        return ok;
    }

    bool SceneStore::uninstall (const juce::String& id, juce::String& error)
    {
        if (! SceneManifest::isValidId (id)) { error = "Invalid id"; return false; }
        const auto d = installedDir (id);
        if (d.exists() && ! d.deleteRecursively()) { error = "Cannot remove " + d.getFullPathName(); return false; }
        return true;
    }

    juce::File SceneStore::previewFile (const CatalogEntry& e, bool strip, juce::String& error)
    {
        const auto& name = strip ? e.strip : e.preview;
        if (name.isEmpty()) { error = "No preview"; return {}; }
        // installierte Szene: Vorschau aus dem Paket
        const auto inPkg = installedDir (e.id).getChildFile (strip ? "strip.jpg" : "preview.jpg");
        if (inPkg.existsAsFile() && installedVersion (e.id) == e.version) return inPkg;
        const auto cacheDir = config.root.getChildFile (".cache");
        cacheDir.createDirectory();
        const auto f = cacheDir.getChildFile (e.id + "-" + e.version + (strip ? "-strip.jpg" : "-preview.jpg"));
        if (f.existsAsFile()) return f;
        juce::MemoryBlock data;
        if (! fetch (resolve (name), data, maxPreviewBytes, error)) return {};
        f.replaceWithData (data.getData(), data.getSize());
        return f;
    }
}
