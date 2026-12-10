#pragma once

// FH Visuals Engine: kleine OpenGL-Hilfen (Programme, Texturen, Render-Ziele).
// Alle Aufrufe auf dem Thread, dessen Kontext aktuell ist. GL-Funktionen aus juce_opengl (juce::gl).

#include <juce_opengl/juce_opengl.h>
#include <unordered_map>
#include <string>

namespace fhvis
{
    using GLuint = ::GLuint;
    using GLint = ::GLint;
    using GLenum = ::GLenum;

    /** Fähigkeiten des aktuellen Kontexts (nach Engine::init). */
    struct Caps
    {
        int major = 0, minor = 0;
        bool compute = false;      // Compute-Shader + SSBO (GL 4.3)
        bool floatTargets = false; // RGBA16F/32F als Render-Ziel
        bool coreProfile = false;  // Core: keine Point-Sprite-Schalter nötig
        juce::String renderer, version;
        int glslVersion() const    { return compute ? 430 : 330; }
    };

    namespace gl
    {
        /** GL-Fehler abholen; liefert den ersten Fehler seit dem letzten Aufruf (0 = keiner). */
        GLenum takeError();
        /** Fehlerzähler (für Tests): jeder takeError()/check() mit Fehler zählt hoch. */
        int errorCount();
        void check (const char* where);

        class Program
        {
        public:
            Program() = default;
            ~Program()  { release(); }
            Program (const Program&) = delete;
            Program& operator= (const Program&) = delete;

            /** Vertex + Fragment (Quelltext ohne #version; prelude wird vorangestellt). */
            bool build (const juce::String& name, const std::string& vs, const std::string& fs, juce::String& error);
            bool buildCompute (const juce::String& name, const std::string& cs, juce::String& error);
            void release();
            bool valid() const   { return id != 0; }
            void use() const;
            GLint loc (const char* uniform);

            void set (const char* n, float v);
            void set (const char* n, float a, float b);
            void set (const char* n, float a, float b, float c);
            void set (const char* n, float a, float b, float c, float d);
            void set (const char* n, int v);
            void setArray (const char* n, const float* v, int count);
            void setMat4 (const char* n, const float* m);
            void setMat3 (const char* n, const float* m);
            /** Textur an Einheit binden und Sampler setzen. */
            void tex (const char* n, int unit, GLuint texture, GLenum target = juce::gl::GL_TEXTURE_2D);

            GLuint id = 0;
        private:
            std::unordered_map<std::string, GLint> locations;
        };

        struct Texture
        {
            GLuint id = 0;
            int w = 0, h = 0;
            GLenum internalFormat = 0;
            ~Texture()   { release(); }
            Texture() = default;
            Texture (const Texture&) = delete;
            Texture& operator= (const Texture&) = delete;

            void create (int width, int height, GLenum internalFmt, bool linear = true, bool repeat = false,
                         const void* data = nullptr, GLenum dataFormat = juce::gl::GL_RGBA, GLenum dataType = juce::gl::GL_UNSIGNED_BYTE);
            void upload (const void* data, GLenum dataFormat, GLenum dataType, int rowLengthPixels = 0);
            void setFilter (bool linear, bool mipmaps = false);
            void release();
        };

        /** Framebuffer mit einer (oder mehreren) Farb-Texturen, optional Tiefe. */
        struct Target
        {
            GLuint fbo = 0, depth = 0;
            Texture colour[2];
            int numColour = 1;
            int w = 0, h = 0;
            ~Target()   { release(); }
            Target() = default;
            Target (const Target&) = delete;
            Target& operator= (const Target&) = delete;

            bool create (int width, int height, GLenum internalFmt, bool linear = true, bool withDepth = false, int colours = 1,
                         bool repeat = false);
            /** Nur neu anlegen, wenn Größe/Format abweichen. true = neu angelegt (Inhalt undefiniert). */
            bool ensure (int width, int height, GLenum internalFmt, bool linear = true, bool withDepth = false, int colours = 1,
                         bool repeat = false);
            void bind() const;   // + Viewport
            void clear (float r = 0, float g = 0, float b = 0, float a = 0) const;
            void release();
            GLuint tex (int i = 0) const   { return colour[i].id; }
        };

        /** Zwei Ziele zum Hin- und Herrechnen (Simulationen, Rückkopplung). */
        struct PingPong
        {
            Target a, b;
            bool flip = false;
            Target& read()    { return flip ? b : a; }
            Target& write()   { return flip ? a : b; }
            void swap()       { flip = ! flip; }
            bool ensure (int w, int h, GLenum fmt, bool linear = true, int colours = 1, bool repeat = false)
            {
                const bool x = a.ensure (w, h, fmt, linear, false, colours, repeat);
                const bool y = b.ensure (w, h, fmt, linear, false, colours, repeat);
                return x || y;
            }
            void clear()      { a.clear(); b.clear(); }
            void release()    { a.release(); b.release(); }
        };

        /** Bildschirmfüllendes Dreieck (leeres VAO pro Kontext). */
        void drawFullscreen();
        void releaseShared();

        /** Vorlauf jedes Shaders: #version, Präzision, gemeinsame Hilfsfunktionen (Hash, Rauschen, Palette). */
        std::string prelude (int glslVersion);
        int currentGlslVersion();
        void setGlslVersion (int v);
    }
}
