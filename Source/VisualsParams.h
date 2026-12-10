#pragma once

// FH Visuals: Host-Parameter (automatisierbar). Reihenfolge = Index in params::Id; IDs nie ändern.

#include "PbPlugin.h"
#include "Engine.h"
#include "Palettes.h"

namespace fhvis::params
{
    enum Id
    {
        pScene = 0, pPalette, pFade, pIntensity, pSpeed, pBeatSync, pBloom, pGrain, pExposure, pFlash, pAberration,
        pHue, pStrobe, pBlackout,
        pMacro1, pMacro2, pMacro3, pMacro4, pMacro5, pMacro6, pMacro7, pMacro8,
        pDrums, pBass, pMelody,
        numParams
    };

    inline const juce::StringArray& allIds()
    {
        static const juce::StringArray ids { "scene", "palette", "fade", "intensity", "speed", "beatsync", "bloom", "grain", "exposure",
                                             "flash", "aberration", "hue", "strobe", "blackout",
                                             "m1", "m2", "m3", "m4", "m5", "m6", "m7", "m8", "drums", "bass", "melody" };
        return ids;
    }

    static constexpr int numCueSlots = 8;
    /** Host-Parameter "scene" wählt einen von 8 frei belegbaren Cue-Plätzen (Szenen kommen und gehen, die Liste im Host
        kann sich nicht ändern). Welche Szene auf welchem Platz liegt, steht im Projekt-Zustand. */
    inline juce::StringArray cueKeys()
    {
        juce::StringArray s;
        for (int i = 1; i <= numCueSlots; ++i)
            s.add (juce::String ("cue_").replaceCharacter ('_', '.') + juce::String (i));
        return s;
    }

    inline juce::StringArray paletteKeys()
    {
        juce::StringArray s;
        for (int i = 0; i < numPalettes(); ++i)
            s.add (juce::String ("palette_").replaceCharacter ('_', '.') + palette (i).id);
        return s;
    }

    inline juce::String createMacroKey (int i)   { return juce::String ("param_m").replaceCharacter ('_', '.') + juce::String (i + 1); }

    inline pb::Layout createLayout()
    {
        using namespace juce;
        pb::Layout layout;
        auto pct = [] (const char* id, const char* key, float def, float maxV = 1.0f)
        {
            return std::make_unique<pb::Translated<AudioParameterFloat>> (ParameterID { id, 1 }, key, NormalisableRange<float> (0.0f, maxV, 0.001f), def,
                AudioParameterFloatAttributes().withLabel ("%")
                    .withStringFromValueFunction ([] (float v, int) { return String (juce::roundToInt (v * 100.0f)); })
                    .withValueFromStringFunction ([] (const String& t) { return t.getFloatValue() / 100.0f; }));
        };
        layout.add (pb::choiceParam ("scene", "param.scene", cueKeys(), 0));
        layout.add (pb::choiceParam ("palette", "param.palette", paletteKeys(), 2));
        layout.add (pb::floatParam ("fade", "param.fade", 0.0f, 8.0f, 1.5f, "s", 2.0f, 2));
        layout.add (pct ("intensity", "param.intensity", 1.0f, 2.0f));
        layout.add (pct ("speed", "param.speed", 1.0f, 2.0f));
        layout.add (pct ("beatsync", "param.beatsync", 0.5f));
        layout.add (pct ("bloom", "param.bloom", 0.6f));
        layout.add (pct ("grain", "param.grain", 0.25f));
        layout.add (pb::floatParam ("exposure", "param.exposure", -3.0f, 3.0f, 0.0f, "EV", 0.0f, 2));
        layout.add (pct ("flash", "param.flash", 0.35f));
        layout.add (pct ("aberration", "param.aberration", 0.3f));
        layout.add (pct ("hue", "param.hue", 0.0f));
        layout.add (pct ("strobe", "param.strobe", 0.0f));
        layout.add (pct ("blackout", "param.blackout", 0.0f));
        layout.add (pct ("m1", "param.m1", 0.5f));
        layout.add (pct ("m2", "param.m2", 0.5f));
        layout.add (pct ("m3", "param.m3", 0.5f));
        layout.add (pct ("m4", "param.m4", 0.5f));
        layout.add (pct ("m5", "param.m5", 0.5f));
        layout.add (pct ("m6", "param.m6", 0.5f));
        layout.add (pct ("m7", "param.m7", 0.5f));
        layout.add (pct ("m8", "param.m8", 0.5f));
        layout.add (pct ("drums", "param.drums", 1.0f, 2.0f));
        layout.add (pct ("bass", "param.bass", 1.0f, 2.0f));
        layout.add (pct ("melody", "param.melody", 1.0f, 2.0f));
        return layout;
    }
}
