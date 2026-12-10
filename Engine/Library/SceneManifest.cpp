#include "SceneManifest.h"

namespace fhvis
{
    int compareVersions (const juce::String& a, const juce::String& b)
    {
        auto pa = juce::StringArray::fromTokens (a, ".", ""), pb = juce::StringArray::fromTokens (b, ".", "");
        for (int i = 0; i < std::max (pa.size(), pb.size()); ++i)
        {
            const int x = i < pa.size() ? pa[i].getIntValue() : 0, y = i < pb.size() ? pb[i].getIntValue() : 0;
            if (x != y) return x < y ? -1 : 1;
        }
        return 0;
    }

    namespace
    {
        Localised loc (const juce::var& v)
        {
            Localised l;
            if (v.isString()) { l.en = v.toString(); return l; }
            l.en = v.getProperty ("en", "").toString();
            l.de = v.getProperty ("de", "").toString();
            return l;
        }

        juce::StringArray strings (const juce::var& v)
        {
            juce::StringArray s;
            if (auto* a = v.getArray())
                for (auto& x : *a) s.add (x.toString());
            return s;
        }

        template <typename T, size_t N>
        void numbers (const juce::var& v, T (&out)[N])
        {
            if (auto* a = v.getArray())
                for (size_t i = 0; i < N && i < (size_t) a->size(); ++i)
                    out[i] = (T) (double) (*a)[(int) i];
        }
    }

    bool SceneManifest::isKnownRuntime (const juce::String& r)
    {
        return r == "raymarch" || r == "particles" || r == "image" || r == "model" || r == "coral" || r == "sand" || r == "fractal" || r == "fluid";
    }

    bool SceneManifest::isValidId (const juce::String& id)
    {
        return id.length() >= 2 && id.length() <= 40 && id.containsOnly ("abcdefghijklmnopqrstuvwxyz0123456789-") && ! id.startsWith ("-");
    }

    const ParamSpec* SceneManifest::slotParam (int slot) const
    {
        for (auto& p : params)
            if (p.slot == slot) return &p;
        return nullptr;
    }

    bool SceneManifest::parse (const juce::String& text, juce::String& error)
    {
        juce::var v;
        const auto r = juce::JSON::parse (text, v);
        if (r.failed()) { error = "scene.json: " + r.getErrorMessage(); return false; }
        return parse (v, error);
    }

    bool SceneManifest::parse (const juce::var& j, juce::String& error)
    {
        if (! j.isObject()) { error = "scene.json: not an object"; return false; }
        format = (int) j.getProperty ("format", 1);
        if (format != 1) { error = "scene.json: unknown format " + juce::String (format); return false; }
        id = j.getProperty ("id", "").toString();
        if (! isValidId (id)) { error = "scene.json: invalid id '" + id + "'"; return false; }
        version = j.getProperty ("version", "1.0.0").toString();
        minEngine = j.getProperty ("minEngine", "0.1.0").toString();
        if (! version.containsOnly ("0123456789.") || ! minEngine.containsOnly ("0123456789.")) { error = "scene.json: bad version"; return false; }
        runtime = j.getProperty ("runtime", "").toString();
        if (! isKnownRuntime (runtime)) { error = "scene.json: unknown runtime '" + runtime + "'"; return false; }
        name = loc (j.getProperty ("name", id));
        description = loc (j.getProperty ("description", ""));
        style = j.getProperty ("style", "abstract").toString();
        tags = strings (j.getProperty ("tags", {}));
        reacts = strings (j.getProperty ("reacts", {}));
        supports = strings (j.getProperty ("supports", {}));
        energy = juce::jlimit (1, 5, (int) j.getProperty ("energy", 3));
        shaders = strings (j.getProperty ("shaders", {}));
        for (auto& s : shaders)
            if (! juce::String (s).containsOnly ("abcdefghijklmnopqrstuvwxyz0123456789_")) { error = "scene.json: bad shader name '" + s + "'"; return false; }

        if (runtime == "raymarch")
        {
            const auto rm = j.getProperty ("raymarch", {});
            rmShader = rm.getProperty ("shader", id).toString();
            if (! shaders.contains (rmShader)) shaders.add (rmShader);
            worldPeriod = juce::jlimit (0.001, 1.0e6, (double) rm.getProperty ("worldPeriod", 1.0));
            float sp[2] { 0.0f, 0.0f };
            numbers (rm.getProperty ("speed", {}), sp);
            minSpeed = sp[0]; maxSpeed = sp[1];
            numbers (rm.getProperty ("phaseSpeeds", {}), phaseSpeeds);
            numbers (rm.getProperty ("scale", {}), scale);
            numbers (rm.getProperty ("steps", {}), steps);
            for (auto& s : scale) s = juce::jlimit (0.2f, 2.0f, s);
            for (auto& s : steps) s = juce::jlimit (16, 400, s);
        }

        params.clear();
        if (auto* arr = j.getProperty ("params", {}).getArray())
        {
            for (auto& pv : *arr)
            {
                ParamSpec p;
                p.id = pv.getProperty ("id", "").toString();
                if (! isValidId (p.id) && ! p.id.containsOnly ("abcdefghijklmnopqrstuvwxyz0123456789_")) { error = "scene.json: bad param id"; return false; }
                const auto t = pv.getProperty ("type", "float").toString();
                p.type = t == "int" ? ParamSpec::Type::intValue : t == "bool" ? ParamSpec::Type::boolValue
                       : t == "choice" ? ParamSpec::Type::choice : t == "colour" || t == "color" ? ParamSpec::Type::colour : ParamSpec::Type::floatValue;
                p.name = loc (pv.getProperty ("name", p.id));
                p.group = pv.getProperty ("group", "").toString();
                p.slot = (int) pv.getProperty ("slot", -1);
                p.uniform = pv.getProperty ("uniform", "").toString();
                if (p.slot >= 8 || (p.slot < 0 && ! p.uniform.startsWith ("u")) || ! p.uniform.containsOnly ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_"))
                {
                    error = "scene.json: param '" + p.id + "' needs slot 0..7 or a uniform name";
                    return false;
                }
                if (p.type == ParamSpec::Type::colour)
                    p.defaultColour = juce::Colour::fromString ("ff" + pv.getProperty ("default", "#ffffff").toString().trimCharactersAtStart ("#"));
                else
                    p.defaultValue = (float) (double) pv.getProperty ("default", 0.5);
                p.minValue = (float) (double) pv.getProperty ("min", 0.0);
                p.maxValue = (float) (double) pv.getProperty ("max", p.type == ParamSpec::Type::intValue ? 10.0 : 1.0);
                if (auto* opts = pv.getProperty ("options", {}).getArray())
                    for (auto& o : *opts) p.options.push_back (loc (o));
                if (p.type == ParamSpec::Type::choice) { p.minValue = 0.0f; p.maxValue = (float) std::max (0, (int) p.options.size() - 1); }
                if (p.type == ParamSpec::Type::boolValue) { p.minValue = 0.0f; p.maxValue = 1.0f; }
                if (p.slot >= 0 && slotParam (p.slot) != nullptr) { error = "scene.json: slot used twice"; return false; }
                params.push_back (p);
            }
        }
        return true;
    }
}
