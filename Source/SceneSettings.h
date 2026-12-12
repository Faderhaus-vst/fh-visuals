#pragma once

// FH Visuals: Einstellungen der gewählten Szene. Wird aus dem Schema der Szene (scene.json) aufgebaut und wechselt mit
// der Szene: Regler der Szene (automatisierbar über m1..m8), eigene Werte (Auswahl, Schalter, Farben), Farbe/Palette,
// Bewegung und Reaktion je Stem, Text (Overlay oder in die Szene eingebunden), Presets.

#include "VisualsProcessor.h"

namespace fhvis
{
    class SceneSettings : public juce::Component
    {
    public:
        explicit SceneSettings (VisualsProcessor&);
        ~SceneSettings() override;

        /** Für die aktuelle Szene neu aufbauen (bei Szenenwechsel und Sprachwechsel). */
        void rebuild();
        /** Farben nach einem Hell/Dunkel-Wechsel neu setzen (baut die Zeilen neu auf). */
        void applyColours();
        const juce::String& shownScene() const   { return sceneId; }

        void paint (juce::Graphics&) override;
        void resized() override;

    private:
        struct Row
        {
            juce::String section;                  // Überschrift vor dieser Zeile (leer = keine)
            std::unique_ptr<juce::Label> label;
            std::unique_ptr<juce::Component> control;
            int height = 28;
            bool knobRow = false;
        };

        class Content;
        void addSection (const juce::String& key);
        void addRow (const juce::String& labelText, std::unique_ptr<juce::Component>, int height = 28);
        juce::Slider* attachedSlider (const juce::String& paramId, bool horizontal);
        void pushText();
        void fillPresets();

        VisualsProcessor& proc;
        juce::String sceneId;
        juce::Label title;
        juce::ComboBox presetBox;
        std::unique_ptr<Content> content;
        juce::Viewport viewport;
        std::vector<Row> rows;
        juce::String pendingSection;
        juce::OwnedArray<juce::AudioProcessorValueTreeState::SliderAttachment> sliderAttach;
        juce::OwnedArray<juce::AudioProcessorValueTreeState::ComboBoxAttachment> comboAttach;
        juce::Array<juce::File> presetFiles;
        std::unique_ptr<juce::FileChooser> chooser;

        // Text
        juce::TextEditor* textEdit = nullptr;
        juce::ComboBox *fontBox = nullptr, *posBox = nullptr, *animBox = nullptr;
        juce::ToggleButton *textOn = nullptr, *textInt = nullptr, *textBold = nullptr;
        juce::Slider *textSize = nullptr, *textAlpha = nullptr;
        juce::Colour textColour { juce::Colours::white };
        juce::TextButton* textColourButton = nullptr;

        JUCE_DECLARE_NON_COPYABLE (SceneSettings)
    };
}
