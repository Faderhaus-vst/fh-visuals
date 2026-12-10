#include "MidiLearn.h"

namespace fhvis
{
    void MidiLearn::pushFromAudio (const juce::MidiBuffer& midi)
    {
        for (const auto meta : midi)
        {
            const auto m = meta.getMessage();
            if (! (m.isController() || m.isNoteOn() || m.isNoteOff()))
                continue;
            int s1, n1, s2, n2;
            fifo.prepareToWrite (1, s1, n1, s2, n2);
            if (n1 + n2 == 0)
                return;
            const auto* raw = m.getRawData();
            events[(size_t) (n1 > 0 ? s1 : s2)] = { raw[0], m.getRawDataSize() > 1 ? raw[1] : (uint8_t) 0, m.getRawDataSize() > 2 ? raw[2] : (uint8_t) 0 };
            fifo.finishedWrite (1);
        }
    }

    int MidiLearn::keyOf (const Event& e)
    {
        const int type = (e.status & 0xF0) == 0xB0 ? 1 : 2;   // 1 = CC, 2 = Note
        return ((e.status & 0x0F) << 16) | (type << 8) | e.data1;
    }

    juce::String MidiLearn::keyText (int key)
    {
        const int ch = ((key >> 16) & 0x0F) + 1, type = (key >> 8) & 0xFF, num = key & 0xFF;
        return (type == 1 ? "CC " + juce::String (num) : juce::MidiMessage::getMidiNoteName (num, true, true, 3)) + " / Ch " + juce::String (ch);
    }

    void MidiLearn::unbind (const juce::String& target)
    {
        for (auto it = map.begin(); it != map.end();)
            it = it->second == target ? map.erase (it) : std::next (it);
    }

    juce::String MidiLearn::describe (const juce::String& target) const
    {
        for (auto& [k, t] : map)
            if (t == target)
                return keyText (k);
        return {};
    }

    void MidiLearn::process (juce::AudioProcessorValueTreeState& params, const std::function<void (const juce::String&, float, bool)>& action)
    {
        int s1, n1, s2, n2;
        const int ready = fifo.getNumReady();
        fifo.prepareToRead (ready, s1, n1, s2, n2);
        std::vector<Event> list;
        for (int i = 0; i < n1; ++i) list.push_back (events[(size_t) (s1 + i)]);
        for (int i = 0; i < n2; ++i) list.push_back (events[(size_t) (s2 + i)]);
        fifo.finishedRead (n1 + n2);

        for (auto& e : list)
        {
            const bool isCc = (e.status & 0xF0) == 0xB0;
            const bool noteOn = (e.status & 0xF0) == 0x90 && e.data2 > 0;
            if (! isCc && ! noteOn)
                continue;   // Note-aus ignorieren
            const int key = keyOf (e);
            lastText = keyText (key);
            if (armed.isNotEmpty())
            {
                unbind (armed);
                map[key] = armed;
                armed.clear();
                continue;
            }
            auto it = map.find (key);
            if (it == map.end())
                continue;
            const float v = isCc ? (float) e.data2 / 127.0f : 1.0f;
            if (auto* p = params.getParameter (it->second))
            {
                if (isCc)
                    p->setValueNotifyingHost (v);
                else
                    p->setValueNotifyingHost (p->getValue() > 0.5f ? 0.0f : 1.0f);   // Note schaltet um
            }
            else if (action)
                action (it->second, v, noteOn);
        }
    }

    juce::ValueTree MidiLearn::toTree() const
    {
        juce::ValueTree t ("MIDI");
        for (auto& [k, target] : map)
        {
            juce::ValueTree m ("MAP");
            m.setProperty ("key", k, nullptr);
            m.setProperty ("target", target, nullptr);
            t.appendChild (m, nullptr);
        }
        return t;
    }

    void MidiLearn::fromTree (const juce::ValueTree& t)
    {
        map.clear();
        for (const auto& m : t)
            if (m.hasType ("MAP"))
                map[(int) m["key"]] = m["target"].toString();
    }
}
