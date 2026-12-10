#pragma once

// FH Visuals: MIDI-Learn für Controller. Audio-Thread schiebt Ereignisse in eine sperrfreie Schlange, der
// Message-Thread (Editor-/Processor-Timer) wendet sie an: CC → Parameter, Noten/CC → Aktion (Cue, Szene, Tap …).
//
// Ziele: Parameter-ID ("intensity", "m3" …) oder Aktion "cue:3", "scene:2", "tap", "resync", "blackout".

#include <juce_audio_processors/juce_audio_processors.h>
#include <functional>
#include <map>

namespace fhvis
{
    class MidiLearn
    {
    public:
        struct Event { uint8_t status = 0, data1 = 0, data2 = 0; };

        void pushFromAudio (const juce::MidiBuffer&);

        /** Lernen: nächstes passendes Ereignis wird an target gebunden. Leeres Ziel = Lernen aus. */
        void arm (const juce::String& target)   { armed = target; }
        juce::String armedTarget() const        { return armed; }
        void unbind (const juce::String& target);
        void clear()                            { map.clear(); }
        juce::String describe (const juce::String& target) const;   // "CC 21 / Ch 1" oder leer

        /** Ereignisse anwenden. action (ziel, wert 0..1, ist Note-an). */
        void process (juce::AudioProcessorValueTreeState&, const std::function<void (const juce::String&, float, bool)>& action);

        juce::ValueTree toTree() const;
        void fromTree (const juce::ValueTree&);

        /** Letztes Ereignis als Text (Anzeige). */
        juce::String lastEventText() const      { return lastText; }

    private:
        static int keyOf (const Event&);
        static juce::String keyText (int key);
        juce::AbstractFifo fifo { 1024 };
        std::array<Event, 1024> events {};
        std::map<int, juce::String> map;
        juce::String armed, lastText;
    };
}
