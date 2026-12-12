#pragma once

// FH Visuals: Bedienoberfläche mit drei Reitern.
//   Szenen   Browser (Filter, Kacheln mit Vorschau, einzeln laden) + Vorschau + Einstellungen der gewählten Szene
//   Live     8 Cue-Plätze (Host-Parameter "scene"), Schnappschüsse, Takt, Blackout, MIDI-Learn, globale Regler
//   Ausgabe  Ausgabefenster, Spout, Aufnahme, Qualität/Größe, Audioquelle, Medien
// Gerendert wird ausschließlich im VisualHost/Engine.

#include "VisualsProcessor.h"
#include "OutputWindow.h"
#include "SceneBrowser.h"
#include "SceneSettings.h"

namespace fhvis
{
    class VisualsEditor : public juce::AudioProcessorEditor,
                          private juce::Timer,
                          private juce::ChangeListener
    {
    public:
        explicit VisualsEditor (VisualsProcessor&);
        ~VisualsEditor() override;

        void paint (juce::Graphics&) override;
        void resized() override;
        void mouseDown (const juce::MouseEvent&) override;

        enum class Tab { scenes = 0, live, output };
        void showTab (Tab);

    private:
        struct Knob
        {
            juce::Slider slider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
            juce::Label label;
            std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attach;
        };

        void timerCallback() override;
        void changeListenerCallback (juce::ChangeBroadcaster*) override;   // ds::Theme: hell/dunkel gewechselt
        void applyColours();
        void setupKnob (Knob&, const juce::String& paramId, const juce::String& labelKey);
        void refreshSlots();
        void refreshCueButtons();
        void openOutput (int slot);
        void chooseMedia();
        void toggleRecord();
        void rebuildSourceBox();
        void applySource();
        void styleButton (juce::Button&, bool accent = false);

        juce::LookAndFeel_V4 lookAndFeel;   // zuerst: lebt länger als alle Kinder
        VisualsProcessor& proc;
        VisualHost& host;
        GlSurface preview;
        Tab tab = Tab::scenes;

        juce::TextButton tabButtons[3], updateButton;
        juce::Label catalogLabel;
        SceneBrowser browser;
        SceneSettings settings;

        juce::OwnedArray<juce::TextButton> slotButtons, cueButtons;
        juce::ComboBox qualityBox, tempoBox, sourceBox, sizeBox, outputBox[2];
        Knob globals[12];
        juce::TextButton tapButton, resyncButton, outputButton[2], spoutButton, recordButton, mediaButton, clearMediaButton,
                         learnButton, audioButton, blackoutButton;
        juce::Slider bpmSlider { juce::Slider::IncDecButtons, juce::Slider::TextBoxLeft };
        juce::Label status, learnStatus, mediaLabel, sectionSlots, sectionCues, sectionLook, sectionLive, sectionOut, sectionMedia;
        std::unique_ptr<OutputWindow> outputs[2];
        std::unique_ptr<juce::FileChooser> chooser;
        std::vector<juce::String> sourceIds;
        juce::String shownScene;
        int shownSlot = -1;
        float beatFlash = 0.0f;
        bool titleBarThemed = false;
        juce::Rectangle<int> footer, ledArea;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VisualsEditor)
    };
}
