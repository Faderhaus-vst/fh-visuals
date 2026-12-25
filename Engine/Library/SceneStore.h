#pragma once

// FH Visuals: Szenen-Katalog und Pakete.
//
// Katalog: scenes.json + scenes.json.sig (Ed25519 über die genauen Bytes von scenes.json, hex). Öffentlicher
// Schlüssel im Plugin, privater Schlüssel nur lokal beim Erstellen (FhSceneTool). Ohne gültige Signatur wird der
// Katalog nicht benutzt. Zwischenspeicher im Szenen-Ordner → funktioniert offline (wird dort erneut geprüft).
//
// Pakete (.fhscene = ZIP): nur scene.json, shaders/*.glsl, preview.jpg, strip.jpg, presets/*.json, LICENSE/README.
// Download nur über https (Tests/Entwicklung: file:// und http://127.0.0.1, nur wenn ausdrücklich erlaubt),
// SHA-256 aus dem signierten Katalog muss stimmen, sonst wird nichts installiert. Entpacken prüft Pfade
// (kein "..", keine absoluten Pfade), Dateitypen und Größen; installiert wird erst nach erfolgreicher Prüfung.
//
// Alles hier blockiert: vom Hintergrund-Thread aufrufen (außer den reinen Lese-Funktionen).

#include "SceneManifest.h"
#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace fhvis
{
    struct CatalogEntry
    {
        juce::String id, version, minEngine { "0.1.0" }, style, sha256, url, preview, strip;
        Localised name, description;
        juce::StringArray tags, reacts, supports;
        int energy = 3;
        juce::int64 size = 0;
        bool featured = false, isNew = false;
    };

    struct Catalog
    {
        juce::String generated;
        std::vector<CatalogEntry> scenes;
        const CatalogEntry* find (const juce::String& id) const;
    };

    class SceneStore
    {
    public:
        struct Config
        {
            juce::File root;                  // Szenen-Ordner (installierte Pakete, Zwischenspeicher)
            juce::String catalogUrl;          // .../scenes.json
            bool allowLocalSources = false;   // file:// und http://127.0.0.1 (nur Tests/Entwicklung)
            std::array<uint8_t, 32> publicKey {};
        };

        /** Dokumente\Faderhaus\FH Visuals\Scenes */
        static juce::File defaultRoot();
        /** Öffentlicher Schlüssel des Faderhaus-Szenen-Katalogs. */
        static std::array<uint8_t, 32> faderhausPublicKey();
        /** Katalog-Adresse (Umgebungsvariable FHVIS_CATALOG_URL überschreibt, dann sind lokale Quellen erlaubt). */
        static Config defaultConfig();

        explicit SceneStore (Config);
        /** Bricht laufende Downloads ab und wartet auf die Hintergrund-Aufträge: danach läuft kein Code dieses Plugins mehr
            (der Host darf es also entfernen und entladen). */
        ~SceneStore();

        /** Auftrag im Hintergrund, z. B. Katalog holen. Er darf diesen SceneStore bis zum Schluss benutzen. */
        void runInBackground (std::function<void()>);

        // --- Katalog
        /** Herunterladen + prüfen + zwischenspeichern; bei Fehler den Zwischenspeicher laden (offline). */
        bool refreshCatalog (juce::String& error);
        bool loadCachedCatalog (juce::String& error);
        Catalog catalog() const;
        bool isOffline() const   { return offline.load(); }

        static bool parseCatalog (const juce::MemoryBlock& json, const juce::String& signatureHex, const uint8_t* publicKey,
                                  Catalog& out, juce::String& error);

        // --- Installieren
        using Progress = std::function<bool (float)>;   // false = abbrechen
        bool install (const CatalogEntry&, juce::String& error, Progress = {});
        /** Paketdatei installieren; expectedSha256 leer = ohne Prüfsumme (nur für lokale, vom Nutzer gewählte Dateien). */
        bool installFile (const juce::File& package, const juce::String& expectedSha256, const juce::String& expectedId,
                          SceneManifest& installed, juce::String& error);
        bool uninstall (const juce::String& id, juce::String& error);
        juce::String installedVersion (const juce::String& id) const;
        juce::File installedDir (const juce::String& id) const   { return config.root.getChildFile (id); }

        /** Vorschau (preview/strip) eines Katalogeintrags: aus dem Zwischenspeicher oder herunterladen. */
        juce::File previewFile (const CatalogEntry&, bool strip, juce::String& error);

        // --- Bausteine (auch für Tests)
        static bool unpackPackage (const juce::File& zip, const juce::File& destination, SceneManifest& manifest, juce::String& error);
        bool fetch (const juce::String& url, juce::MemoryBlock& out, juce::int64 maxBytes, juce::String& error, Progress = {}) const;
        juce::String resolve (const juce::String& relativeOrAbsolute) const;
        static juce::String sha256Hex (const juce::MemoryBlock&);

        const Config& getConfig() const   { return config; }

    private:
        Config config;
        mutable std::mutex lock;
        Catalog current;
        std::atomic<bool> offline { false };

        struct Job { std::thread thread; std::shared_ptr<std::atomic<bool>> done; };
        std::vector<Job> jobs;                                   // nur Message-Thread
        std::atomic<bool> closing { false };
        mutable std::mutex downloadLock;
        mutable std::vector<juce::WebInputStream*> downloads;    // laufende Verbindungen, zum Abbrechen
    };
}
