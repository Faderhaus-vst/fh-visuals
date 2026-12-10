// FhSceneTool: Szenen-Pakete und signierter Katalog (für das Szenen-Repo fh-visuals-scenes).
//
//   FhSceneTool pack <Szenen-Ordner> <ziel.fhscene>
//   FhSceneTool catalog <Ordner mit Szenen> <Ausgabe-Ordner> <Schlüsseldatei> [--new id,id] [--featured id,id] [--base-url URL]
//       packt jede Szene (scene.json + shaders/ + presets/ + preview.jpg + strip.jpg), schreibt <id>-<version>.fhscene,
//       Vorschauen, scenes.json (SHA-256, Größe) und scenes.json.sig (Ed25519, hex). Die Schlüsseldatei enthält den
//       32-Byte-Seed als Hex und liegt außerhalb jedes Repos.
//   FhSceneTool verify <scenes.json> <öffentlicher Schlüssel hex>
//   FhSceneTool pubkey <Schlüsseldatei>

#include <juce_core/juce_core.h>
#include "Library/Crypto.h"
#include "Library/SceneManifest.h"
#include "Library/SceneStore.h"

using namespace juce;

namespace
{
    bool pack (const File& dir, const File& out, fhvis::SceneManifest& m, String& err)
    {
        if (! m.parse (dir.getChildFile ("scene.json").loadFileAsString(), err)) return false;
        ZipFile::Builder zip;
        zip.addFile (dir.getChildFile ("scene.json"), 9, "scene.json");
        for (auto& s : m.shaders)
        {
            const auto f = dir.getChildFile ("shaders").getChildFile (s + ".glsl");
            if (! f.existsAsFile()) { err = "missing shaders/" + s + ".glsl"; return false; }
            zip.addFile (f, 9, "shaders/" + s + ".glsl");
        }
        for (auto& p : dir.getChildFile ("presets").findChildFiles (File::findFiles, false, "*.json"))
            zip.addFile (p, 9, "presets/" + p.getFileName());
        for (auto* name : { "preview.jpg", "strip.jpg", "LICENSE", "README.md", "CREDITS.md" })
            if (dir.getChildFile (name).existsAsFile())
                zip.addFile (dir.getChildFile (name), 0, name);
        out.deleteFile();
        FileOutputStream os (out);
        if (! os.openedOk() || ! zip.writeToStream (os, nullptr)) { err = "cannot write " + out.getFullPathName(); return false; }
        return true;
    }

    bool readSeed (const File& keyFile, uint8_t seed[32])
    {
        fhvis::crypto::Bytes b;
        if (! fhvis::crypto::fromHex (keyFile.loadFileAsString().trim().toStdString(), b) || b.size() != 32) return false;
        std::copy (b.begin(), b.end(), seed);
        return true;
    }

    var locVar (const fhvis::Localised& l)
    {
        auto* o = new DynamicObject();
        o->setProperty ("en", l.en);
        if (l.de.isNotEmpty()) o->setProperty ("de", l.de);
        return var (o);
    }

    var arr (const StringArray& s)
    {
        Array<var> a;
        for (auto& x : s) a.add (x);
        return a;
    }
}

int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI init;
    StringArray args;
    for (int i = 1; i < argc; ++i) args.add (String::fromUTF8 (argv[i]));
    const auto cwd = File::getCurrentWorkingDirectory();
    auto opt = [&args] (const String& n) { const int i = args.indexOf (n); return i >= 0 && i + 1 < args.size() ? args[i + 1] : String(); };

    if (args[0] == "pack" && args.size() >= 3)
    {
        fhvis::SceneManifest m;
        String err;
        if (! pack (cwd.getChildFile (args[1]), cwd.getChildFile (args[2]), m, err)) { std::cerr << err << std::endl; return 1; }
        std::cout << "packed " << m.id << " " << m.version << std::endl;
        return 0;
    }
    if (args[0] == "pubkey" && args.size() >= 2)
    {
        uint8_t seed[32];
        if (! readSeed (cwd.getChildFile (args[1]), seed)) { std::cerr << "bad key file" << std::endl; return 1; }
        const auto pk = fhvis::crypto::ed25519PublicKey (seed);
        std::cout << fhvis::crypto::toHex (pk.data(), 32) << std::endl;
        return 0;
    }
    if (args[0] == "verify" && args.size() >= 3)
    {
        MemoryBlock json, sig;
        cwd.getChildFile (args[1]).loadFileAsData (json);
        cwd.getChildFile (args[1] + ".sig").loadFileAsData (sig);
        fhvis::crypto::Bytes pk;
        fhvis::crypto::fromHex (args[2].toStdString(), pk);
        fhvis::Catalog c;
        String err;
        if (pk.size() != 32 || ! fhvis::SceneStore::parseCatalog (json, sig.toString(), pk.data(), c, err)) { std::cerr << "INVALID: " << err << std::endl; return 1; }
        std::cout << "valid, " << c.scenes.size() << " scenes" << std::endl;
        return 0;
    }
    if (args[0] == "catalog" && args.size() >= 4)
    {
        const auto src = cwd.getChildFile (args[1]), out = cwd.getChildFile (args[2]);
        uint8_t seed[32];
        if (! readSeed (File (args[3]), seed)) { std::cerr << "bad key file" << std::endl; return 1; }
        const auto isNew = StringArray::fromTokens (opt ("--new"), ",", ""), featured = StringArray::fromTokens (opt ("--featured"), ",", "");
        const auto base = opt ("--base-url");
        out.createDirectory();
        Array<var> scenes;
        auto dirs = src.findChildFiles (File::findDirectories, false);
        dirs.sort();
        for (auto& d : dirs)
        {
            if (! d.getChildFile ("scene.json").existsAsFile()) continue;
            fhvis::SceneManifest m;
            String err;
            const auto tmp = out.getChildFile ("tmp.fhscene");
            if (! pack (d, tmp, m, err)) { std::cerr << d.getFileName() << ": " << err << std::endl; return 2; }
            const auto stem = m.id + "-" + m.version;
            const auto pkg = out.getChildFile (stem + ".fhscene");
            pkg.deleteFile();
            tmp.moveFileTo (pkg);
            // Prüfen wie das Plugin: Paket muss sich entpacken und laden lassen
            fhvis::SceneManifest check;
            const auto probe = out.getChildFile (".probe");
            if (! fhvis::SceneStore::unpackPackage (pkg, probe, check, err)) { std::cerr << m.id << ": package check failed: " << err << std::endl; return 3; }
            probe.deleteRecursively();
            MemoryBlock data;
            pkg.loadFileAsData (data);
            auto* e = new DynamicObject();
            e->setProperty ("id", m.id);
            e->setProperty ("version", m.version);
            e->setProperty ("minEngine", m.minEngine);
            e->setProperty ("name", locVar (m.name));
            e->setProperty ("description", locVar (m.description));
            e->setProperty ("style", m.style);
            e->setProperty ("tags", arr (m.tags));
            e->setProperty ("energy", m.energy);
            e->setProperty ("reacts", arr (m.reacts));
            e->setProperty ("supports", arr (m.supports));
            e->setProperty ("size", (int64) data.getSize());
            e->setProperty ("sha256", fhvis::SceneStore::sha256Hex (data));
            e->setProperty ("url", base + pkg.getFileName());
            for (auto* kind : { "preview", "strip" })
            {
                const auto f = d.getChildFile (String (kind) + ".jpg");
                if (! f.existsAsFile()) continue;
                const auto name = stem + "-" + kind + ".jpg";
                f.copyFileTo (out.getChildFile (name));
                e->setProperty (kind, base + name);
            }
            if (isNew.contains (m.id)) e->setProperty ("new", true);
            if (featured.contains (m.id)) e->setProperty ("featured", true);
            scenes.add (var (e));
            std::cout << "  " << stem << "  " << data.getSize() / 1024 << " KB" << std::endl;
        }
        auto* root = new DynamicObject();
        root->setProperty ("format", 1);
        root->setProperty ("generated", Time::getCurrentTime().formatted ("%Y-%m-%d"));
        root->setProperty ("scenes", scenes);
        const auto text = JSON::toString (var (root), false);
        const auto jsonFile = out.getChildFile ("scenes.json");
        jsonFile.replaceWithText (text, false, false, "\n");
        MemoryBlock json;
        jsonFile.loadFileAsData (json);
        const auto sig = fhvis::crypto::ed25519Sign (seed, json.getData(), json.getSize());
        out.getChildFile ("scenes.json.sig").replaceWithText (String (fhvis::crypto::toHex (sig.data(), 64)), false, false, "\n");
        const auto pk = fhvis::crypto::ed25519PublicKey (seed);
        fhvis::Catalog c;
        String err;
        if (! fhvis::SceneStore::parseCatalog (json, String (fhvis::crypto::toHex (sig.data(), 64)), pk.data(), c, err)) { std::cerr << "self-check failed: " << err << std::endl; return 4; }
        std::cout << "catalog: " << c.scenes.size() << " scenes, signed with " << fhvis::crypto::toHex (pk.data(), 32) << std::endl;
        return 0;
    }
    std::cerr << "usage: FhSceneTool pack|catalog|verify|pubkey ..." << std::endl;
    return 1;
}
