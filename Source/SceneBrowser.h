#pragma once

// FH Visuals: Szenen-Browser. Kacheln mit Vorschau (Streifen läuft beim Überfahren), Name, Tags, Energie und Status
// (eingebaut / installiert / aktiv / laden / Update). Filter: Suche, Status, Stil, Energie, Reaktion, Farbe,
// Fähigkeiten. Klick = Szene zeigen, Klick auf "Laden" = einzeln herunterladen (Hintergrund, mit Fortschritt).

#include "VisualsProcessor.h"

namespace fhvis
{
    struct SceneItem
    {
        juce::String id, style, installedVersion, catalogVersion;
        Localised name, description;
        juce::StringArray tags, reacts, supports;
        int energy = 3;
        bool builtIn = false, installed = false, inCatalog = false, update = false, featured = false, isNew = false;
        juce::int64 size = 0;
        juce::Image preview, strip;
        int colourBucket = -1;       // 0 warm, 1 rot/pink, 2 türkis, 3 blau, 4 hell, 5 bunt
        float progress = -1.0f;      // Download läuft
        juce::String error;
    };

    class SceneBrowser : public juce::Component,
                         private juce::Timer
    {
    public:
        explicit SceneBrowser (VisualsProcessor&);
        ~SceneBrowser() override;

        /** Liste aus Register + Katalog neu aufbauen (Message-Thread). */
        void refresh();
        /** Farben nach einem Hell/Dunkel-Wechsel neu setzen. */
        void applyColours();
        /** Katalog im Hintergrund holen (Knopf "Nach Updates suchen" oder einmal täglich). */
        void checkCatalog (bool force);
        juce::String catalogStatus() const   { return status; }
        std::function<void()> onStatusChanged;

        void paint (juce::Graphics&) override;
        void resized() override;

        const SceneItem* item (const juce::String& id) const;
        void install (const juce::String& id);
        void uninstall (const juce::String& id);

    private:
        class Tile;
        class Grid;
        void timerCallback() override;
        void applyFilter();
        bool matches (const SceneItem&) const;
        static int bucketFor (const juce::Image&);

        VisualsProcessor& proc;
        std::vector<SceneItem> items;
        juce::TextEditor search;
        juce::OwnedArray<juce::TextButton> statusChips, styleChips, reactChips, supportChips, colourChips;
        juce::Slider energy { juce::Slider::TwoValueHorizontal, juce::Slider::NoTextBox };
        juce::Label hStatus, hStyle, hEnergy, hReacts, hColour, hSupports, energyLo, energyHi;
        std::unique_ptr<Grid> grid;
        juce::Viewport viewport;
        juce::String status;
        std::atomic<bool> busy { false };
        std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
        juce::String hovered;
        int frame = 0;

        friend class Tile;
        friend class Grid;
        JUCE_DECLARE_NON_COPYABLE (SceneBrowser)
    };
}
