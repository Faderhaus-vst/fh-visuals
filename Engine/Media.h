#pragma once

// FH Visuals Engine: Medien für die Szenen – Bild, Video (Media Foundation), 3D-Modell, Text.
//
// Setzen geht von jedem Thread (Datei wird dort gelesen/geparst); hochgeladen wird in update() auf dem GL-Thread.
// Video läuft nach der Szenenzeit (deterministisch: gleiche Zeit → gleiches Videobild).

#include "Gl.h"
#include <juce_graphics/juce_graphics.h>
#include <memory>
#include <mutex>

namespace fhvis
{
    struct Mesh
    {
        std::vector<float> positions;   // xyz, normiert: Mitte 0, Radius 1
        std::vector<float> normals;     // xyz
        std::vector<uint32_t> indices;  // Dreiecke
        juce::String name;
        size_t numVertices() const      { return positions.size() / 3; }
        size_t numTriangles() const     { return indices.size() / 3; }
        /** Mitte auf 0, größter Radius 1, fehlende Normalen glatt berechnen. */
        void normalise();
    };

    namespace models
    {
        /** OBJ, STL (binär/ASCII), PLY (ASCII/binär little endian), GLB/GLTF (eingebettete oder Nachbar-Puffer). */
        std::shared_ptr<Mesh> load (const juce::File&, juce::String& error);
        /** Eingebautes Modell (ohne Datei): Torusknoten in hoher Auflösung. */
        std::shared_ptr<Mesh> builtIn (int which);
        bool isModelFile (const juce::File&);
    }

    class VideoReader;

    class Media
    {
    public:
        enum class Kind { none, image, video, model };

        Media();
        ~Media();

        static Kind kindFor (const juce::File&);

        // --- jeder Thread
        void setImage (const juce::Image&);
        void setModel (std::shared_ptr<Mesh>);
        bool loadFile (const juce::File&, juce::String& error);
        void setText (const juce::String&);
        void clearImage();
        void clearModel();
        juce::File currentFile (Kind) const;
        /** Letztes gesetztes Bild (CPU-Kopie, z.B. für Teilchen-Formen). */
        juce::Image imageCopy() const;

        // --- GL-Thread
        void update (double time);
        void releaseGl();
        GLuint imageTexture() const      { return imageTex.id; }
        int imageWidth() const           { return imageTex.w; }
        int imageHeight() const          { return imageTex.h; }
        bool hasImage() const            { return imageTex.id != 0; }
        uint32_t imageVersion() const    { return imgVersion; }
        std::shared_ptr<const Mesh> mesh() const;
        uint32_t meshVersion() const;
        juce::String text() const;
        uint32_t textVersion() const;

    private:
        mutable std::mutex lock;
        juce::Image pendingImage, lastImage;
        bool imagePending = false, clearPending = false;
        std::shared_ptr<Mesh> currentMesh;
        uint32_t meshVer = 1, textVer = 1, imgVersion = 0;
        juce::String currentText { "FADERHAUS" };
        juce::File imageFile, videoFile, modelFile;
        std::unique_ptr<VideoReader> video, pendingVideo;
        bool videoPending = false;
        gl::Texture imageTex;
        std::vector<uint8_t> videoFrame;
    };
}
