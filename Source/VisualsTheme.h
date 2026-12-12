#pragma once

// FH Visuals: Farben der Bedienoberfläche, hell und dunkel.
//   Dunkel = der bisherige Look (unverändert). Hell = Faderhaus-Designsystem (Graustufen hell), Türkis für Text und
//   Füllungen abgedunkelt, damit es auf Weiß lesbar ist (WCAG: Text >= 4,5:1, Bedienelemente >= 3:1).
//   Folgt ds::Theme (Windows-App-Modus, DS_THEME=light|dark erzwingt es). Die Komponenten halten Referenzen auf die
//   Felder von look(): nach updateLook() zeigen paint()-Aufrufe sofort die neuen Farben, gesetzte Komponenten-Farben
//   (setColour) frischt applyColours() der jeweiligen Komponente auf.

#include <juce_gui_basics/juce_gui_basics.h>
#include "DesignSystem.h"

namespace fhvis
{
    struct Look
    {
        bool dark = true;
        juce::Colour bg, panel, field, tabOn, line, text, dim, accent, accentText, accentStrong, onAccent, onToggle,
                     chipOn, thumb, newBadgeText, error, warn, onWarn;

        static Look make (bool dark)
        {
            using juce::Colour;
            Look l;
            l.dark = dark;
            if (dark)
            {
                l.bg = Colour (0xff0e0f12);   l.panel = Colour (0xff17191e); l.field = l.bg;              l.tabOn = Colour (0xff1d2026);
                l.line = Colour (0xff2a2d35); l.text = Colour (0xffdfe3ea);  l.dim = Colour (0xff8a919c);
                l.accent = Colour (0xff36e0c8); l.accentText = l.accent;     l.accentStrong = l.accent.darker (0.3f);
                l.onAccent = juce::Colours::white; l.onToggle = juce::Colours::white;
                l.chipOn = l.accent.withAlpha (0.18f); l.thumb = l.text;     l.newBadgeText = Colour (0xff06231f);
                l.error = Colour (0xffff6b6b);
            }
            else
            {
                l.bg = Colour (0xffeef0f3);   l.panel = Colour (0xffffffff); l.field = Colour (0xffffffff); l.tabOn = Colour (0xffe6e9ee);
                l.line = Colour (0xffd6dae1); l.text = Colour (0xff1b1e24);  l.dim = Colour (0xff5b6270);
                l.accent = Colour (0xff0f9483); l.accentText = Colour (0xff08695c); l.accentStrong = Colour (0xff0a7c6d);
                l.onAccent = juce::Colours::white; l.onToggle = l.text;
                l.chipOn = Colour (0xffdcefeb); l.thumb = l.accentStrong;    l.newBadgeText = juce::Colours::white;
                l.error = Colour (0xffb02a2a);
            }
            l.warn = Colour (0xfff0b341);
            l.onWarn = Colour (0xff111111);
            return l;
        }
    };

    /** Aktuelle Farben. Startet dunkel (ohne ds::Theme anzufassen, damit nichts beim Laden der DLL passiert);
        der Editor ruft updateLook() im Konstruktor und bei jedem Theme-Wechsel. */
    inline Look& look()
    {
        static Look current = Look::make (true);
        return current;
    }

    /** Farben an ds::Theme angleichen. true, wenn sich hell/dunkel geändert hat. */
    inline bool updateLook()
    {
        const bool dark = ds::isDark();
        if (dark == look().dark) return false;
        look() = Look::make (dark);
        return true;
    }

    /** Farbschema für juce::LookAndFeel_V4 (Menüs, Scrollbalken, Auswahllisten, Farbwahl). Dunkel = JUCE-Standard wie bisher. */
    inline juce::LookAndFeel_V4::ColourScheme colourSchemeFor (const Look& l)
    {
        if (l.dark)
            return juce::LookAndFeel_V4::getDarkColourScheme();
        return { l.bg, l.panel, l.panel, l.line, l.text, l.accent, l.onAccent, l.accentStrong, l.text };
    }
}
