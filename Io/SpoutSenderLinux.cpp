// Spout gibt es nur unter Windows (geteilte DirectX-Texturen).

#include "SpoutSender.h"

namespace fhvis
{
    struct SpoutSender::Impl {};
    SpoutSender::SpoutSender() = default;
    SpoutSender::~SpoutSender() = default;
    bool SpoutSender::send (unsigned int, unsigned int, int, int, const juce::String&)   { lastError = "Spout is only available on Windows"; return false; }
    void SpoutSender::stop() {}
    bool SpoutSender::isActive() const   { return false; }
    SpoutSender::Probe SpoutSender::probe (const juce::String&)   { Probe p; p.error = "Spout is only available on Windows"; return p; }
    juce::StringArray SpoutSender::listSenders()   { return {}; }
}
