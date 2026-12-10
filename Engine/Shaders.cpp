#include "Shaders.h"
#include <cstdlib>
#include <fstream>
#include <map>
#include <mutex>
#include <sstream>
#include <string>

namespace fhvis::shaders
{
    namespace
    {
        std::mutex overrideLock;
        std::map<std::string, std::string>& overrides()   { static std::map<std::string, std::string> m; return m; }
    }

    void setSource (const char* name, const std::string& text)
    {
        std::lock_guard<std::mutex> g (overrideLock);
        overrides()[name] = text;
    }

    const char* get (const char* name)
    {
        if (const char* dir = std::getenv ("FHVIS_SHADER_DIR"))
        {
            std::ifstream f (std::string (dir) + "/" + name + ".glsl");
            if (f)
            {
                static std::mutex m;
                static std::map<std::string, std::string> store;
                std::stringstream ss;
                ss << f.rdbuf();
                std::lock_guard<std::mutex> g (m);
                auto& s = store[name];
                s = ss.str();
                return s.c_str();
            }
        }
        {
            std::lock_guard<std::mutex> g (overrideLock);
            auto it = overrides().find (name);
            if (it != overrides().end())
                return it->second.c_str();
        }
        const char* t = getEmbedded (name);
        return t != nullptr ? t : "";
    }
}
