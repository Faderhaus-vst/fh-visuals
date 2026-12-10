#pragma once

// FH Visuals: Ausgabefenster für Projektor/zweiten Bildschirm. Randlos, Vollbild auf dem gewählten Bildschirm
// (Doppelklick: Vollbild/Fenster, Esc: schließen). Zeigt dasselbe Bild wie die Vorschau (ein Render-Durchlauf).

#include "VisualHost.h"

namespace fhvis
{
    class OutputWindow : public juce::Component
    {
    public:
        OutputWindow (VisualHost&, int displayIndex, int number);
        ~OutputWindow() override;

        void setDisplay (int displayIndex);
        void setFullscreen (bool);
        bool isFullscreen() const   { return fullscreen; }
        int getDisplayIndex() const { return display; }

        std::function<void()> onClose;

        void resized() override;
        void paint (juce::Graphics&) override;
        bool keyPressed (const juce::KeyPress&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;

        static juce::StringArray displayNames();

    private:
        void place();
        GlSurface surface;
        int display = 0, number = 1;
        bool fullscreen = true;
        juce::ComponentDragger dragger;
    };
}
