#pragma once

// FH Visuals: Render-Thread des Plugins/der App.
//
// Ein OpenGL-Kontext (fhvis::GlContext) auf einem eigenen Thread rendert die Engine und zeigt das Bild in allen
// angemeldeten Flächen (Vorschau im Editor, Ausgabefenster): derselbe Kontext zeichnet nacheinander in deren Fenster.
// Außerdem: Spout-Sender, MP4-Aufnahme (eigener Schreib-Thread), System-Audio (WASAPI Loopback).
//
// Bedienung vom Message-Thread; Parameter liest der Thread selbst aus dem AudioProcessorValueTreeState.

#include <juce_audio_processors/juce_audio_processors.h>
#include "AudioTap.h"
#include "Engine.h"
#include <mutex>
#include <array>
#include <map>

namespace fhvis
{
    class GlSurface;
    class GlContext;
    class SpoutSender;
    class LoopbackCapture;
    class Recorder;

    class VisualHost : private juce::Thread
    {
    public:
        VisualHost (juce::AudioProcessorValueTreeState&, AudioTap&);
        ~VisualHost() override;

        void addSurface (GlSurface*);
        void removeSurface (GlSurface*);     // blockiert, bis der Thread die Fläche nicht mehr benutzt

        // Szenen: Cue-Platz → Engine-Index, eigene Uniforms je Szene, Text, Farbe folgt der Tonart
        void setSlotScenes (const std::array<int, 8>& engineIndices);
        void setSceneUniforms (int engineIndex, std::vector<FrameContext::Uniform>);
        void setTextOverlay (const TextOverlay&);
        void setPitchColour (bool on)        { pitchColour = on; }
        int currentEngineScene() const       { return shownScene.load(); }

        // Medien / Text
        bool loadMedia (const juce::File&, juce::String& error);
        void clearMedia();
        void setText (const juce::String&);
        juce::String getText() const;

        // Takt
        enum class TempoSource { host = 0, bpm = 1, tap = 2 };
        void setTempoSource (TempoSource);
        TempoSource getTempoSource() const   { return tempoSource.load(); }
        void setBpm (double);
        double getBpm() const                { return bpmNow.load(); }
        void tap();
        void resync();

        // Audio-Quelle für die Analyse (Standalone: auch System-Audio)
        bool useLoopback (const juce::String& deviceId, juce::String& error);
        void usePluginInput();
        bool isLoopback() const              { return loopbackOn.load(); }

        // Ausgabe
        void setRenderSize (int w, int h);
        juce::Point<int> getRenderSize() const;
        void setQuality (Quality);
        Quality getQuality() const           { return (Quality) quality.load(); }
        void setSpout (bool on, const juce::String& name);
        bool isSpoutOn() const               { return spoutWanted.load(); }
        juce::String getSpoutStatus() const;

        // Aufnahme
        bool startRecording (const juce::File&, int fps, juce::String& error);
        void stopRecording();
        bool isRecording() const             { return recording.load(); }
        double recordedSeconds() const       { return recSeconds.load(); }
        juce::File recordingFile() const;

        // Status
        float getFps() const                 { return fps.load(); }
        float getFrameMs() const             { return frameMs.load(); }
        juce::String getGlInfo() const;
        float getKick() const                { return kickLevel.load(); }
        float getDrumLevel() const           { return drumLevel.load(); }
        float getBassLevel() const           { return bassLevel.load(); }
        float getMelodyLevel() const         { return melodyLevel.load(); }
        float getBeatPhase() const           { return beatPhase.load(); }
        juce::String getError() const;

    private:
        void run() override;
        void applyParameters (double time);
        void consumeAudio();
        void presentSurfaces();

        juce::AudioProcessorValueTreeState& params;
        AudioTap& tapIn;
        std::unique_ptr<GlContext> glContext;
        std::unique_ptr<Engine> engine;
        FeatureExtractor extractor;
        BeatClock clock;

        std::mutex surfaceLock;
        std::vector<GlSurface*> surfaces;

        mutable std::mutex stateLock;
        juce::String text { "FADERHAUS" }, glInfo, lastError, spoutStatus, spoutName { "FH Visuals" };
        std::vector<std::function<void()>> pending;   // auf dem Render-Thread auszuführen
        void post (std::function<void()> fn);

        std::array<std::atomic<int>, 8> slotScenes {};
        // Szenen-Zustand vom Message-Thread, im nächsten Bild übernommen
        std::map<int, std::vector<FrameContext::Uniform>> pendingUniforms;
        TextOverlay pendingText;
        bool textPending = false;
        std::atomic<bool> pitchColour { true };
        std::atomic<int> shownScene { -1 };
        std::atomic<TempoSource> tempoSource { TempoSource::host };
        std::atomic<double> bpmNow { 124.0 };
        std::atomic<bool> loopbackOn { false }, spoutWanted { false }, recording { false };
        std::atomic<int> renderW { 1920 }, renderH { 1080 }, quality { (int) Quality::high };
        std::atomic<float> fps { 0.0f }, frameMs { 0.0f }, kickLevel { 0.0f }, beatPhase { 0.0f }, drumLevel { 0.0f }, bassLevel { 0.0f }, melodyLevel { 0.0f };
        std::atomic<double> recSeconds { 0.0 };
        std::unique_ptr<SpoutSender> spout;
        std::unique_ptr<LoopbackCapture> loopback;
        AudioTap loopTap;              // Loopback → Render-Thread
        std::unique_ptr<Recorder> recorder;
        juce::File recFile;

        double t0 = 0.0;
        int lastScene = -1, lastPalette = -1;
        double lastSampleRate = 0.0;
        std::vector<std::atomic<float>*> raw;
        std::vector<float> lastMacro;

        JUCE_DECLARE_NON_COPYABLE (VisualHost)
    };

    /** Fläche für das Bild: natives Kindfenster (eigener DC), eingebettet über juce::HWNDComponent. */
    class GlSurface : public juce::Component
    {
    public:
        explicit GlSurface (VisualHost&);
        ~GlSurface() override;
        void resized() override;
        void* getDC() const            { return dc; }
        juce::Point<int> getPixelSize() const;
        bool isLive() const            { return live.load(); }

    private:
        void visibilityChanged() override;
        void parentHierarchyChanged() override;
        VisualHost& host;
        std::unique_ptr<juce::Component> embed;
        void* hwnd = nullptr;
        void* dc = nullptr;
        std::atomic<bool> live { false };
        std::atomic<int> pxW { 0 }, pxH { 0 };
    };
}
