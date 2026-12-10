#pragma once

// FH Visuals: Processor. Audio läuft bitgenau und ohne Latenz durch; nebenbei geht es an den Render-Thread
// (AudioTap). MIDI dient nur zum Steuern (Learn). Zusatz-Zustand liegt als Kind "FHVIS" im Parameter-Zustand und wird
// mit dem Projekt gespeichert:
//   SLOTS        welche Szene auf welchem der 8 Cue-Plätze liegt (Host-Parameter "scene" wählt den Platz)
//   SCENESET     Einstellungen je Szene: Regler, Farbe, Tempo, Reaktion je Stem, eigene Werte aus dem Schema, Text
//   CUES         Schnappschüsse aller Parameter (Live), MIDI, Ausgabe, Medien

#include "PbPlugin.h"
#include "AudioTap.h"
#include "MidiLearn.h"
#include "VisualHost.h"
#include "VisualsParams.h"
#include "Library/SceneStore.h"

namespace fhvis
{
    class VisualsProcessor : public pb::Processor,
                             private juce::Timer
    {
    public:
        static constexpr int numCues = 8;

        VisualsProcessor();
        ~VisualsProcessor() override;

        juce::StringArray getEditorParameters() const override   { return {}; }
        juce::AudioProcessorEditor* createEditor() override;
        bool acceptsMidi() const override   { return true; }
        void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
        using pb::Processor::processBlock;
        void prepareDsp (double sampleRate, int maxBlockSize, int numChannels) override;
        void processDsp (juce::AudioBuffer<float>&) override;
        void setStateInformation (const void* data, int sizeInBytes) override;
        juce::Colour getPluginColour() const override   { return juce::Colour (0xff36e0c8); }

        /** Render-Thread starten (lazy, Message-Thread). */
        VisualHost& host();
        bool hasHost() const   { return visualHost != nullptr; }

        AudioTap tap;
        MidiLearn midi;

        // --- Szenen-Bibliothek (installierte Pakete, Katalog)
        SceneStore& store();
        /** Nach einer Installation/Deinstallation: Register und Cue-Plätze auffrischen. */
        void scenesChanged();

        // --- Cue-Plätze
        juce::String slotScene (int slot);
        void setSlotScene (int slot, const juce::String& sceneId);
        int currentSlot()                 { return juce::jlimit (0, params::numCueSlots - 1, (int) param ("scene")); }
        void selectSlot (int slot);
        /** Szene zeigen: liegt sie schon auf einem Platz, diesen wählen, sonst auf den aktuellen Platz legen. */
        void activateScene (const juce::String& sceneId);
        juce::String currentSceneId()     { return slotScene (currentSlot()); }

        // --- Einstellungen je Szene
        juce::ValueTree sceneState (const juce::String& sceneId);
        juce::var sceneValue (const juce::String& sceneId, const juce::String& paramId);
        void setSceneValue (const juce::String& sceneId, const juce::String& paramId, const juce::var& value);
        TextOverlay textFor (const juce::String& sceneId);
        void setTextFor (const juce::String& sceneId, const TextOverlay&);
        bool pitchColourFor (const juce::String& sceneId);
        void setPitchColourFor (const juce::String& sceneId, bool);

        // --- Presets je Szene (Dokumente\Faderhaus\FH Visuals\Presets\<Szene>, dazu die des Pakets)
        juce::Array<juce::File> presetsFor (const juce::String& sceneId);
        bool savePreset (const juce::String& sceneId, const juce::String& name);
        bool loadPreset (const juce::String& sceneId, const juce::File&);

        // --- Schnappschüsse (Live)
        juce::ValueTree extra();
        void storeCue (int index);
        bool recallCue (int index);
        bool hasCue (int index);
        void setMediaFile (const juce::File&);
        juce::File getMediaFile();
        void applyExtraToHost();
        void midiAction (const juce::String& target, float value, bool noteOn);

        std::atomic<int> outputWindowsOpen { 0 };

    private:
        void timerCallback() override;
        void setParam (int id, float plainValue);
        void pushSlotsToHost();
        void pushSceneToHost (const juce::String& sceneId);
        void switchScene (const juce::String& from, const juce::String& to);
        juce::var presetFrom (const juce::String& sceneId);
        void applyPreset (const juce::String& sceneId, const juce::var&);

        std::unique_ptr<VisualHost> visualHost;
        std::unique_ptr<SceneStore> sceneStore;
        juce::String shownSceneId;
    };
}
