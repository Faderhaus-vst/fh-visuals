#include "OutputWindow.h"
#include "PbI18n.h"

namespace fhvis
{
    OutputWindow::OutputWindow (VisualHost& h, int displayIndex, int n) : surface (h), display (displayIndex), number (n)
    {
        setOpaque (true);
        setWantsKeyboardFocus (true);
        addAndMakeVisible (surface);
        surface.setInterceptsMouseClicks (false, false);
        setName (pb::tr ("ui.outputTitle", number));
        addToDesktop (juce::ComponentPeer::windowAppearsOnTaskbar);
        place();
        setVisible (true);
        toFront (true);
        grabKeyboardFocus();
    }

    OutputWindow::~OutputWindow() = default;

    juce::StringArray OutputWindow::displayNames()
    {
        juce::StringArray names;
        const auto& displays = juce::Desktop::getInstance().getDisplays().displays;
        for (int i = 0; i < displays.size(); ++i)
        {
            const auto r = displays.getReference (i).totalArea;
            const auto s = displays.getReference (i).scale;
            names.add (pb::tr ("ui.display", i + 1, juce::String (juce::roundToInt (r.getWidth() * s)) + "x" + juce::String (juce::roundToInt (r.getHeight() * s)))
                       + (displays.getReference (i).isMain ? " *" : ""));
        }
        return names;
    }

    void OutputWindow::setDisplay (int idx)   { display = idx; place(); }
    void OutputWindow::setFullscreen (bool f) { fullscreen = f; place(); }

    void OutputWindow::place()
    {
        const auto& displays = juce::Desktop::getInstance().getDisplays().displays;
        if (displays.isEmpty())
            return;
        const auto& d = displays.getReference (juce::jlimit (0, displays.size() - 1, display));
        if (fullscreen)
            setBounds (d.totalArea);
        else
            setBounds (d.userArea.withSizeKeepingCentre (juce::jmin (960, d.userArea.getWidth()), juce::jmin (540, d.userArea.getHeight())));
    }

    void OutputWindow::resized()   { surface.setBounds (getLocalBounds()); }
    void OutputWindow::paint (juce::Graphics& g)   { g.fillAll (juce::Colours::black); }

    bool OutputWindow::keyPressed (const juce::KeyPress& k)
    {
        if (k == juce::KeyPress::escapeKey)
        {
            if (onClose) juce::MessageManager::callAsync ([cb = onClose] { cb(); });
            return true;
        }
        if (k.getTextCharacter() == 'f' || k.getTextCharacter() == 'F')
        {
            setFullscreen (! fullscreen);
            return true;
        }
        return false;
    }

    void OutputWindow::mouseDoubleClick (const juce::MouseEvent&)   { setFullscreen (! fullscreen); }
    void OutputWindow::mouseDown (const juce::MouseEvent& e)         { if (! fullscreen) dragger.startDraggingComponent (this, e); }
    void OutputWindow::mouseDrag (const juce::MouseEvent& e)         { if (! fullscreen) dragger.dragComponent (this, e, nullptr); }
}
