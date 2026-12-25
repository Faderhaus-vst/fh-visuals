#include "VisualsProcessor.h"
#include "VisualsEditor.h"

using namespace juce;

namespace fhvis
{
    namespace
    {
        // Werte, die jede Szene für sich behält (Host-Parameter, beim Szenenwechsel getauscht)
        const char* perSceneParams[] { "m1", "m2", "m3", "m4", "m5", "m6", "m7", "m8", "palette", "hue", "speed", "intensity", "drums", "bass", "melody" };
        // Reihenfolge der Szenen vor den Cue-Plätzen (alte Projekte: Index → Szene)
        const char* oldSceneOrder[] { "fractal", "fluid", "particles", "image", "model", "arcade", "transit", "lotus", "beamhall", "coral", "sand" };
        const char* defaultSlots[] { "fractal", "lotus", "fluid", "eventhorizon", "gyre", "kleinian", "arcade", "beamhall" };

        std::once_flag scenesLoaded;
    }

    VisualsProcessor::VisualsProcessor() : pb::Processor (params::createLayout())
    {
        store();   // installierte Szenen ins Register
        startTimerHz (60);   // MIDI-Learn, Szenenwechsel
    }

    VisualsProcessor::~VisualsProcessor()
    {
        stopTimer();
        sceneStore.reset();   // wartet auf laufende Downloads (nach dem Abbrechen nur kurz)
        visualHost.reset();
    }

    AudioProcessorEditor* VisualsProcessor::createEditor()   { return new VisualsEditor (*this); }

    VisualHost& VisualsProcessor::host()
    {
        if (visualHost == nullptr)
        {
            visualHost = std::make_unique<VisualHost> (params, tap);
            applyExtraToHost();
        }
        return *visualHost;
    }

    SceneStore& VisualsProcessor::store()
    {
        if (sceneStore == nullptr)
        {
            sceneStore = std::make_unique<SceneStore> (SceneStore::defaultConfig());
            std::call_once (scenesLoaded, [this] { loadScenesFrom (sceneStore->getConfig().root); });
            String e;
            sceneStore->loadCachedCatalog (e);
        }
        return *sceneStore;
    }

    void VisualsProcessor::scenesChanged()
    {
        StringArray errs;
        loadScenesFrom (store().getConfig().root, &errs);
        for (int i = 0; i < Engine::sceneCount(); ++i)
        {
            const auto& m = Engine::sceneManifest (i);
            if (! m.builtIn) setSceneAvailable (i, m.directory.getChildFile ("scene.json").existsAsFile());
        }
        pushSlotsToHost();
        pushSceneToHost (currentSceneId());
    }

    void VisualsProcessor::prepareDsp (double rate, int, int)
    {
        tap.sampleRate = rate;
        tap.clear();
    }

    void VisualsProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer& midiMessages)
    {
        midi.pushFromAudio (midiMessages);
        pb::Processor::processBlock (buffer, midiMessages);
    }

    void VisualsProcessor::processDsp (AudioBuffer<float>& buffer)
    {
        // nur lesen: der Durchlauf bleibt bitgenau
        const int n = buffer.getNumSamples();
        tap.push (buffer.getReadPointer (0), buffer.getNumChannels() > 1 ? buffer.getReadPointer (1) : nullptr, n);
        tap.samplesPushed += n;

        if (auto* ph = getPlayHead())
            if (auto pos = ph->getPosition())
            {
                const auto bpm = pos->getBpm();
                const auto ppq = pos->getPpqPosition();
                if (bpm.hasValue() && ppq.hasValue())
                {
                    tap.hostBpm = *bpm;
                    tap.hostPpq = *ppq;
                    tap.hostStampSec = Time::getMillisecondCounterHiRes() / 1000.0;
                    tap.hostPlaying = pos->getIsPlaying();
                    tap.hostHasTempo = true;
                }
            }
    }

    //==================================================================================================================
    ValueTree VisualsProcessor::extra()
    {
        return params.state.getOrCreateChildWithName ("FHVIS", nullptr);
    }

    void VisualsProcessor::setParam (int id, float plain)
    {
        if (auto* p = params.getParameter (params::allIds()[id]))
            p->setValueNotifyingHost (p->convertTo0to1 (plain));
    }

    //==================================================================================================================
    // Cue-Plätze
    String VisualsProcessor::slotScene (int slot)
    {
        auto s = extra().getOrCreateChildWithName ("SLOTS", nullptr);
        const Identifier key ("s" + String (slot));
        if (! s.hasProperty (key) && slot >= 0 && slot < 8)
            s.setProperty (key, defaultSlots[slot], nullptr);
        return s[key].toString();
    }

    void VisualsProcessor::setSlotScene (int slot, const String& id)
    {
        if (slot < 0 || slot >= params::numCueSlots) return;
        extra().getOrCreateChildWithName ("SLOTS", nullptr).setProperty ("s" + String (slot), id, nullptr);
        pushSlotsToHost();
    }

    void VisualsProcessor::selectSlot (int slot)
    {
        setParam (params::pScene, (float) jlimit (0, params::numCueSlots - 1, slot));
        timerCallback();   // Szenenwechsel sofort übernehmen
    }

    void VisualsProcessor::activateScene (const String& id)
    {
        for (int i = 0; i < params::numCueSlots; ++i)
            if (slotScene (i) == id) { selectSlot (i); return; }
        setSlotScene (currentSlot(), id);
        timerCallback();
    }

    void VisualsProcessor::pushSlotsToHost()
    {
        if (visualHost == nullptr) return;
        std::array<int, 8> idx {};
        for (int i = 0; i < 8; ++i)
        {
            const int e = Engine::sceneIndex (slotScene (i));
            idx[(size_t) i] = e >= 0 && sceneAvailable (e) ? e : 0;
        }
        visualHost->setSlotScenes (idx);
    }

    //==================================================================================================================
    // Einstellungen je Szene
    ValueTree VisualsProcessor::sceneState (const String& id)
    {
        auto set = extra().getOrCreateChildWithName ("SCENESET", nullptr);
        auto s = set.getChildWithProperty ("id", id);
        if (! s.isValid())
        {
            s = ValueTree ("SCENE");
            s.setProperty ("id", id, nullptr);
            set.appendChild (s, nullptr);
        }
        return s;
    }

    var VisualsProcessor::sceneValue (const String& id, const String& paramId)
    {
        auto s = sceneState (id);
        const Identifier key ("p_" + paramId);
        if (s.hasProperty (key)) return s[key];
        const int e = Engine::sceneIndex (id);
        if (e >= 0)
            for (auto& p : Engine::sceneManifest (e).params)
                if (p.id == paramId)
                    return p.type == ParamSpec::Type::colour ? var (p.defaultColour.toString()) : var (p.defaultValue);
        return {};
    }

    void VisualsProcessor::setSceneValue (const String& id, const String& paramId, const var& v)
    {
        sceneState (id).setProperty ("p_" + paramId, v, nullptr);
        pushSceneToHost (id);
    }

    TextOverlay VisualsProcessor::textFor (const String& id)
    {
        auto s = sceneState (id);
        TextOverlay t;
        t.enabled = (bool) s.getProperty ("t_on", false);
        t.integrate = (bool) s.getProperty ("t_int", false);
        t.text = s.getProperty ("t_text", "").toString();
        t.font = s.getProperty ("t_font", "Arial").toString();
        t.bold = (bool) s.getProperty ("t_bold", true);
        t.size = (float) s.getProperty ("t_size", 0.1);
        t.position = (TextOverlay::Position) (int) s.getProperty ("t_pos", (int) TextOverlay::Position::bottom);
        t.animation = (TextOverlay::Animation) (int) s.getProperty ("t_anim", (int) TextOverlay::Animation::beatFade);
        t.colour = Colour::fromString (s.getProperty ("t_col", "ffffffff").toString());
        t.opacity = (float) s.getProperty ("t_alpha", 0.9);
        return t;
    }

    void VisualsProcessor::setTextFor (const String& id, const TextOverlay& t)
    {
        auto s = sceneState (id);
        s.setProperty ("t_on", t.enabled, nullptr);
        s.setProperty ("t_int", t.integrate, nullptr);
        s.setProperty ("t_text", t.text, nullptr);
        s.setProperty ("t_font", t.font, nullptr);
        s.setProperty ("t_bold", t.bold, nullptr);
        s.setProperty ("t_size", t.size, nullptr);
        s.setProperty ("t_pos", (int) t.position, nullptr);
        s.setProperty ("t_anim", (int) t.animation, nullptr);
        s.setProperty ("t_col", t.colour.toString(), nullptr);
        s.setProperty ("t_alpha", t.opacity, nullptr);
        pushSceneToHost (id);
    }

    bool VisualsProcessor::pitchColourFor (const String& id)          { return (bool) sceneState (id).getProperty ("pitchColour", true); }
    void VisualsProcessor::setPitchColourFor (const String& id, bool on) { sceneState (id).setProperty ("pitchColour", on, nullptr); pushSceneToHost (id); }

    void VisualsProcessor::pushSceneToHost (const String& id)
    {
        if (visualHost == nullptr || id != currentSceneId()) return;
        const int e = Engine::sceneIndex (id);
        if (e < 0) return;
        std::vector<FrameContext::Uniform> list;
        for (auto& p : Engine::sceneManifest (e).params)
        {
            if (p.slot >= 0 || p.uniform.isEmpty()) continue;
            FrameContext::Uniform u;
            u.name = p.uniform.toStdString();
            const auto v = sceneValue (id, p.id);
            if (p.type == ParamSpec::Type::colour)
            {
                const auto c = Colour::fromString (v.toString());
                u.count = 3;
                u.v[0] = c.getFloatRed(); u.v[1] = c.getFloatGreen(); u.v[2] = c.getFloatBlue();
            }
            else
                u.v[0] = (float) (double) v;
            list.push_back (u);
        }
        visualHost->setSceneUniforms (e, std::move (list));
        auto t = textFor (id);
        if (! Engine::sceneManifest (e).supportsFeature ("text3d")) t.integrate = false;
        visualHost->setTextOverlay (t);
        visualHost->setPitchColour (pitchColourFor (id));
        if (t.integrate && t.text.isNotEmpty()) visualHost->setText (t.text);   // Schwarm: Text als Form
    }

    void VisualsProcessor::switchScene (const String& from, const String& to)
    {
        // Werte der alten Szene merken
        if (from.isNotEmpty())
        {
            auto s = sceneState (from);
            for (auto* id : perSceneParams)
                if (auto* p = params.getParameter (id))
                    s.setProperty (Identifier ("h_" + String (id)), p->getValue(), nullptr);
        }
        // neue Szene: gemerkte Werte, sonst Regler-Standard aus dem Manifest
        auto s = sceneState (to);
        const int e = Engine::sceneIndex (to);
        for (int i = 0; i < 8; ++i)
        {
            const Identifier key ("h_m" + String (i + 1));
            auto* p = params.getParameter ("m" + String (i + 1));
            if (s.hasProperty (key)) p->setValueNotifyingHost ((float) s[key]);
            else if (e >= 0) p->setValueNotifyingHost (Engine::sceneInfo (e).params[(size_t) i].defaultValue);
        }
        for (auto* id : perSceneParams)
        {
            const Identifier key ("h_" + String (id));
            if (String (id).startsWith ("m") || ! s.hasProperty (key)) continue;
            if (auto* p = params.getParameter (id)) p->setValueNotifyingHost ((float) s[key]);
        }
        shownSceneId = to;
        pushSlotsToHost();
        pushSceneToHost (to);
    }

    //==================================================================================================================
    // Presets
    Array<File> VisualsProcessor::presetsFor (const String& id)
    {
        Array<File> list;
        const int e = Engine::sceneIndex (id);
        if (e >= 0 && Engine::sceneManifest (e).directory.isDirectory())
        {
            list = Engine::sceneManifest (e).directory.getChildFile ("presets").findChildFiles (File::findFiles, false, "*.json");
            list.sort();   // Linux liefert Dateien in beliebiger Reihenfolge
        }
        const auto user = SceneStore::defaultRoot().getParentDirectory().getChildFile ("Presets").getChildFile (id);
        auto own = user.findChildFiles (File::findFiles, false, "*.json");
        own.sort();
        list.addArray (own);
        return list;
    }

    var VisualsProcessor::presetFrom (const String& id)
    {
        auto* obj = new DynamicObject();
        obj->setProperty ("scene", id);
        obj->setProperty ("format", 1);
        auto* values = new DynamicObject();
        for (auto* pid : perSceneParams)
            if (auto* p = params.getParameter (pid)) values->setProperty (pid, p->getValue());
        obj->setProperty ("host", var (values));
        auto s = sceneState (id);
        auto* extraValues = new DynamicObject();
        for (int i = 0; i < s.getNumProperties(); ++i)
        {
            const auto n = s.getPropertyName (i).toString();
            if (n.startsWith ("p_") || n.startsWith ("t_") || n == "pitchColour") extraValues->setProperty (n, s[s.getPropertyName (i)]);
        }
        obj->setProperty ("scene_values", var (extraValues));
        return var (obj);
    }

    void VisualsProcessor::applyPreset (const String& id, const var& v)
    {
        if (auto* host = v.getProperty ("host", {}).getDynamicObject())
            for (auto& nv : host->getProperties())
                if (auto* p = params.getParameter (nv.name.toString()))
                    p->setValueNotifyingHost (jlimit (0.0f, 1.0f, (float) (double) nv.value));
        auto s = sceneState (id);
        if (auto* sv = v.getProperty ("scene_values", {}).getDynamicObject())
            for (auto& nv : sv->getProperties())
                s.setProperty (nv.name, nv.value, nullptr);
        pushSceneToHost (id);
    }

    bool VisualsProcessor::savePreset (const String& id, const String& name)
    {
        const auto dir = SceneStore::defaultRoot().getParentDirectory().getChildFile ("Presets").getChildFile (id);
        dir.createDirectory();
        const auto safe = File::createLegalFileName (name.trim());
        if (safe.isEmpty()) return false;
        return dir.getChildFile (safe + ".json").replaceWithText (JSON::toString (presetFrom (id)));
    }

    bool VisualsProcessor::loadPreset (const String& id, const File& f)
    {
        var v;
        if (JSON::parse (f.loadFileAsString(), v).failed()) return false;
        applyPreset (id, v);
        return true;
    }

    //==================================================================================================================
    // Schnappschüsse
    void VisualsProcessor::storeCue (int index)
    {
        auto cues = extra().getOrCreateChildWithName ("CUES", nullptr);
        ValueTree cue ("CUE");
        cue.setProperty ("index", index, nullptr);
        for (auto& id : params::allIds())
            if (auto* p = params.getParameter (id))
                cue.setProperty (Identifier (id), p->getValue(), nullptr);
        for (int i = cues.getNumChildren(); --i >= 0;)
            if ((int) cues.getChild (i)["index"] == index)
                cues.removeChild (i, nullptr);
        cues.appendChild (cue, nullptr);
    }

    bool VisualsProcessor::hasCue (int index)
    {
        auto cues = extra().getChildWithName ("CUES");
        for (const auto& c : cues)
            if ((int) c["index"] == index)
                return true;
        return false;
    }

    bool VisualsProcessor::recallCue (int index)
    {
        auto cues = extra().getChildWithName ("CUES");
        for (const auto& c : cues)
            if ((int) c["index"] == index)
            {
                for (auto& id : params::allIds())
                    if (c.hasProperty (Identifier (id)))
                        if (auto* p = params.getParameter (id))
                            p->setValueNotifyingHost ((float) c[Identifier (id)]);
                return true;
            }
        return false;
    }

    void VisualsProcessor::setMediaFile (const File& f)
    {
        extra().setProperty ("media", f.getFullPathName(), nullptr);
    }

    File VisualsProcessor::getMediaFile()
    {
        const auto path = extra()["media"].toString();
        return path.isNotEmpty() ? File (path) : File();
    }

    void VisualsProcessor::applyExtraToHost()
    {
        if (visualHost == nullptr)
            return;
        auto x = extra();
        auto& h = *visualHost;
        if (x.hasProperty ("text")) h.setText (x["text"].toString());
        if (x.hasProperty ("quality")) h.setQuality ((Quality) (int) x["quality"]);
        if (x.hasProperty ("renderW")) h.setRenderSize ((int) x["renderW"], (int) x["renderH"]);
        if (x.hasProperty ("tempo")) h.setTempoSource ((VisualHost::TempoSource) (int) x["tempo"]);
        if (x.hasProperty ("bpm")) h.setBpm ((double) x["bpm"]);
        h.setSpout ((bool) x.getProperty ("spout", false), x.getProperty ("spoutName", "FH Visuals").toString());
        midi.fromTree (x.getChildWithName ("MIDI"));
        pushSlotsToHost();
        shownSceneId = currentSceneId();
        pushSceneToHost (shownSceneId);
        // Medium laden, sobald der Renderer bereit ist
        const auto media = getMediaFile();
        if (media.existsAsFile())
        {
            auto tries = std::make_shared<int> (0);
            auto load = std::make_shared<std::function<void()>>();
            *load = [this, media, tries, load]
            {
                String err;
                if (visualHost != nullptr && ! visualHost->loadMedia (media, err) && err == "Renderer not ready" && ++*tries < 50)
                    Timer::callAfterDelay (100, *load);
            };
            Timer::callAfterDelay (50, *load);
        }
    }

    void VisualsProcessor::setStateInformation (const void* data, int sizeInBytes)
    {
        pb::Processor::setStateInformation (data, sizeInBytes);
        // Projekte von vor den Cue-Plätzen: der gespeicherte Szenen-Index (11 Szenen) → Szene auf Platz 1
        auto x = extra();
        if (! x.getChildWithName ("SLOTS").isValid())
        {
            auto* p = params.getParameter ("scene");
            const int old = jlimit (0, 10, roundToInt (p->getValue() * 10.0f));
            auto slots = x.getOrCreateChildWithName ("SLOTS", nullptr);
            slots.setProperty ("s0", oldSceneOrder[old], nullptr);
            p->setValueNotifyingHost (0.0f);
        }
        MessageManager::callAsync ([safe = WeakReference<pb::Processor> (this)]
        {
            if (auto* p = dynamic_cast<VisualsProcessor*> (safe.get()))
                p->applyExtraToHost();
        });
    }

    void VisualsProcessor::midiAction (const String& target, float, bool noteOn)
    {
        if (! noteOn)
            return;
        if (target.startsWith ("cue:")) recallCue (target.fromFirstOccurrenceOf (":", false, false).getIntValue());
        else if (target.startsWith ("slot:")) selectSlot (target.fromFirstOccurrenceOf (":", false, false).getIntValue());
        else if (target == "tap" && visualHost != nullptr) visualHost->tap();
        else if (target == "resync" && visualHost != nullptr) visualHost->resync();
    }

    void VisualsProcessor::timerCallback()
    {
        midi.process (params, [this] (const String& t, float v, bool on) { midiAction (t, v, on); });
        // Szenenwechsel (Platz per Host/MIDI/Bedienung oder neue Szene auf dem Platz): Einstellungen tauschen
        const auto now = currentSceneId();
        if (now != shownSceneId)
            switchScene (shownSceneId, now);
    }
}

AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new fhvis::VisualsProcessor(); }
