// FH Visuals Engine: Szenen-Register. Eingebaute Szenen (Manifest eingebettet) und installierte Pakete (Ordner mit
// scene.json + shaders/). Indizes bleiben stabil (nur anhängen); ein Update ersetzt den Eintrag an derselben Stelle,
// alte Einträge bleiben gültig, bis das Programm endet (Verweise auf SceneInfo bleiben so immer gültig).

#include "SceneCommon.h"
#include "RaymarchScene.h"
#include "../Shaders.h"
#include "../Library/SceneManifest.h"
#include <deque>
#include <functional>
#include <mutex>

namespace fhvis
{
    namespace
    {
        /** Laufzeit-Szene mit den Angaben aus dem Manifest (Name, Regler). */
        class WithInfo : public Scene
        {
        public:
            WithInfo (std::unique_ptr<Scene> s, const SceneInfo& i) : inner (std::move (s)), inf (i) {}
            const SceneInfo& info() const override                     { return inf; }
            bool init (const Caps& c, juce::String& e) override         { return inner->init (c, e); }
            void reset (uint32_t seed) override                        { inner->reset (seed); }
            void advanceClock (double s) override                      { inner->advanceClock (s); }
            void render (const FrameContext& ctx, gl::Target& t) override { inner->render (ctx, t); }
            void release() override                                    { inner->release(); }
            float resolutionScale (Quality q) const override           { return inner->resolutionScale (q); }
        private:
            std::unique_ptr<Scene> inner;
            const SceneInfo& inf;
        };

        struct Entry
        {
            SceneManifest m;
            SceneInfo info;
            std::deque<std::string> strings;   // besitzt die Zeichenketten von info (stabile Zeiger)
            RaymarchDef rm;
            bool available = true;

            const char* keep (const juce::String& s)   { strings.push_back (s.toStdString()); return strings.back().c_str(); }

            std::unique_ptr<Scene> make() const
            {
                const auto& r = m.runtime;
                std::unique_ptr<Scene> s;
                if (r == "raymarch")       return std::make_unique<RaymarchScene> (rm);
                if (r == "fractal")        s = makeFractalScene();
                else if (r == "fluid")     s = makeFluidScene();
                else if (r == "particles") s = makeParticleScene();
                else if (r == "image")     s = makeImageScene();
                else if (r == "model")     s = makeModelScene();
                else if (r == "coral")     s = makeCoralScene();
                else if (r == "sand")      s = makeSandScene();
                return s != nullptr ? std::make_unique<WithInfo> (std::move (s), info) : nullptr;
            }
        };

        struct Registry
        {
            std::recursive_mutex lock;
            std::vector<std::shared_ptr<Entry>> entries, graveyard;
            bool builtInsLoaded = false;
        };

        Registry& reg()
        {
            static Registry r;
            return r;
        }

        std::shared_ptr<Entry> makeEntry (const SceneManifest& m)
        {
            auto e = std::make_shared<Entry>();
            e->m = m;
            auto& i = e->info;
            i.id = e->keep (m.id);
            i.name = e->keep (m.name.en);
            i.nameDe = e->keep (m.name.de.isNotEmpty() ? m.name.de : m.name.en);
            i.description = e->keep (m.description.en);
            for (int s = 0; s < numSceneParams; ++s)
            {
                auto& p = i.params[(size_t) s];
                if (auto* spec = m.slotParam (s))
                {
                    p.id = e->keep (spec->id);
                    p.name = e->keep (spec->name.en);
                    p.nameDe = e->keep (spec->name.de.isNotEmpty() ? spec->name.de : spec->name.en);
                    p.defaultValue = juce::jlimit (0.0f, 1.0f, spec->defaultValue);
                }
                else
                {
                    p.id = e->keep ("p" + juce::String (s));
                    p.name = p.nameDe = "";
                    p.defaultValue = 0.5f;
                }
            }
            if (m.runtime == "raymarch")
            {
                auto& d = e->rm;
                d.info = i;
                d.shader = e->keep (m.rmShader);
                d.worldPeriod = m.worldPeriod;
                d.minSpeed = m.minSpeed; d.maxSpeed = m.maxSpeed;
                for (int k = 0; k < 4; ++k) { d.phaseSpeeds[k] = m.phaseSpeeds[k]; d.scale[k] = m.scale[k]; d.steps[k] = m.steps[k]; }
            }
            return e;
        }

        int add (Registry& r, std::shared_ptr<Entry> e)
        {
            for (size_t i = 0; i < r.entries.size(); ++i)
                if (r.entries[i]->m.id == e->m.id)
                {
                    r.graveyard.push_back (r.entries[i]);
                    r.entries[i] = std::move (e);
                    return (int) i;
                }
            r.entries.push_back (std::move (e));
            return (int) r.entries.size() - 1;
        }

        void loadBuiltIns (Registry& r)
        {
            if (r.builtInsLoaded) return;
            r.builtInsLoaded = true;
            for (auto* name : { "fractal", "lotus", "fluid" })   // eingebaut: Deep Fold, Lotus Engine, Ink Storm
            {
                SceneManifest m;
                juce::String err;
                const char* json = shaders::getEmbedded ((std::string ("manifest_") + name).c_str());
                if (json != nullptr && m.parse (juce::String::fromUTF8 (json), err))
                {
                    m.builtIn = true;
                    add (r, makeEntry (m));
                }
                else
                    jassertfalse;   // eingebettetes Manifest kaputt
            }
        }

        std::shared_ptr<Entry> entry (int i)
        {
            auto& r = reg();
            std::lock_guard<std::recursive_mutex> g (r.lock);
            loadBuiltIns (r);
            if (r.entries.empty()) return nullptr;
            return r.entries[(size_t) juce::jlimit (0, (int) r.entries.size() - 1, i)];
        }
    }

    int numScenes()
    {
        auto& r = reg();
        std::lock_guard<std::recursive_mutex> g (r.lock);
        loadBuiltIns (r);
        return (int) r.entries.size();
    }

    const SceneInfo& sceneInfo (int i)                { return entry (i)->info; }
    const SceneManifest& sceneManifest (int i)        { return entry (i)->m; }
    bool sceneAvailable (int i)                       { auto e = entry (i); return e != nullptr && e->available; }
    std::unique_ptr<Scene> createScene (int i)        { auto e = entry (i); return e != nullptr ? e->make() : nullptr; }

    void setSceneAvailable (int i, bool on)
    {
        auto& r = reg();
        std::lock_guard<std::recursive_mutex> g (r.lock);
        if (i >= 0 && i < (int) r.entries.size() && ! r.entries[(size_t) i]->m.builtIn)
            r.entries[(size_t) i]->available = on;
    }

    int registerScene (const SceneManifest& m, juce::String& error)
    {
        if (compareVersions (m.minEngine, engineVersion) > 0)
        {
            error = m.id + ": needs a newer FH Visuals (engine " + m.minEngine + ")";
            return -1;
        }
        // Shader lesen: nur shaders/<name>.glsl, eingebaute Namen dürfen nicht überschrieben werden
        std::vector<std::pair<std::string, std::string>> sources;
        if (! m.builtIn)
            for (auto& s : m.shaders)
            {
                if (shaders::getEmbedded (s.toRawUTF8()) != nullptr)
                {
                    error = m.id + ": shader name '" + s + "' is reserved";
                    return -1;
                }
                const auto f = m.directory.getChildFile ("shaders").getChildFile (s + ".glsl");
                if (! f.existsAsFile() || f.getSize() > 512 * 1024)
                {
                    error = m.id + ": missing shader " + s + ".glsl";
                    return -1;
                }
                sources.push_back ({ s.toStdString(), f.loadFileAsString().toStdString() });
            }
        auto& r = reg();
        std::lock_guard<std::recursive_mutex> g (r.lock);
        loadBuiltIns (r);
        for (size_t i = 0; i < r.entries.size(); ++i)
            if (r.entries[i]->m.id == m.id && r.entries[i]->m.builtIn && ! m.builtIn)
            {
                error = m.id + ": built-in scene";
                return (int) i;   // eingebaute Szenen kommen mit dem Plugin
            }
        for (auto& [name, text] : sources)
            shaders::setSource (name.c_str(), text);
        return add (r, makeEntry (m));
    }

    int loadScenesFrom (const juce::File& dir, juce::StringArray* errors)
    {
        int n = 0;
        // sortiert: Windows liefert Ordner nach Namen, Linux in beliebiger Reihenfolge
        auto folders = dir.findChildFiles (juce::File::findDirectories, false);
        folders.sort();
        for (auto& sub : folders)
        {
            const auto json = sub.getChildFile ("scene.json");
            if (! json.existsAsFile() || sub.getFileName().startsWithChar ('.') || sub.getFileName().endsWith (".tmp"))
                continue;
            SceneManifest m;
            juce::String err;
            if (m.parse (json.loadFileAsString(), err))
            {
                m.directory = sub;
                if (registerScene (m, err) >= 0) { ++n; continue; }
            }
            if (errors != nullptr) errors->add (sub.getFileName() + ": " + err);
        }
        return n;
    }
}
