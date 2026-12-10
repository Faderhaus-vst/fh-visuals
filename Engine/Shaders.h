#pragma once

// FH Visuals Engine: eingebettete Shader (Engine/shaders/*.glsl, beim Bauen erzeugt).
// Entwicklung: Umgebungsvariable FHVIS_SHADER_DIR auf Engine/shaders setzen → Dateien werden zur Laufzeit gelesen.

#include <string>

namespace fhvis::shaders
{
    /** Quelltext des Shaders <name>.glsl ("" wenn unbekannt). Gültig bis zum nächsten Aufruf mit demselben Namen. */
    const char* get (const char* name);
    const char* getEmbedded (const char* name);   // erzeugt
    /** Quelltext aus einem installierten Szenen-Paket (Vorrang vor eingebetteten; eingebettete Namen sind gesperrt). */
    void setSource (const char* name, const std::string& text);
}
