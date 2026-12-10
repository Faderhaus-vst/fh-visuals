#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>
#include "SpoutSender.h"
#include <juce_opengl/juce_opengl.h>
#include <set>

#pragma comment (lib, "d3d11.lib")
#pragma comment (lib, "dxgi.lib")

using namespace juce::gl;

namespace fhvis
{
    namespace
    {
        constexpr int nameLen = 256;           // Spout: maximale Namenslänge
        constexpr int maxSenders = 64;         // Spout 2.007 Standard
        constexpr DWORD formatBGRA = 87;       // DXGI_FORMAT_B8G8R8A8_UNORM

#pragma pack (push, 4)
        struct SharedTextureInfo
        {
            uint32_t shareHandle;
            uint32_t width;
            uint32_t height;
            DWORD format;
            DWORD usage;
            wchar_t description[128];
            uint32_t partnerId;
        };
#pragma pack (pop)
        static_assert (sizeof (SharedTextureInfo) == 280, "Spout layout");

        using PFNOPEN = HANDLE (WINAPI*) (void*);
        using PFNCLOSE = BOOL (WINAPI*) (HANDLE);
        using PFNREG = HANDLE (WINAPI*) (HANDLE, void*, GLuint, GLenum, GLenum);
        using PFNUNREG = BOOL (WINAPI*) (HANDLE, HANDLE);
        using PFNLOCK = BOOL (WINAPI*) (HANDLE, GLint, HANDLE*);

        template <typename T> void safeRelease (T*& p) { if (p != nullptr) { p->Release(); p = nullptr; } }

        /** Gemeinsamer Speicher mit eigenem Mutex "<name>_mutex" (wie Spout). */
        struct SharedMem
        {
            HANDLE map = nullptr, mutex = nullptr;
            uint8_t* view = nullptr;
            size_t size = 0;

            bool create (const juce::String& name, size_t bytes, bool openOnly = false)
            {
                close();
                if (openOnly)
                    map = OpenFileMappingA (FILE_MAP_ALL_ACCESS, FALSE, name.toRawUTF8());
                else
                    map = CreateFileMappingA (INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, (DWORD) bytes, name.toRawUTF8());
                if (map == nullptr) return false;
                view = (uint8_t*) MapViewOfFile (map, FILE_MAP_ALL_ACCESS, 0, 0, 0);
                if (view == nullptr) { close(); return false; }
                MEMORY_BASIC_INFORMATION mbi {};
                VirtualQuery (view, &mbi, sizeof (mbi));
                size = (size_t) mbi.RegionSize;   // vorhandene Abbildung kann kleiner/größer sein (anderer Spout-Stand)
                if (bytes > 0) size = std::min (size, std::max (bytes, (size_t) 4096));
                mutex = CreateMutexA (nullptr, FALSE, (name + "_mutex").toRawUTF8());
                return true;
            }
            bool lock()    { return mutex == nullptr || WaitForSingleObject (mutex, 67) != WAIT_TIMEOUT; }
            void unlock()  { if (mutex != nullptr) ReleaseMutex (mutex); }
            void close()
            {
                if (view != nullptr) UnmapViewOfFile (view);
                if (map != nullptr) CloseHandle (map);
                if (mutex != nullptr) CloseHandle (mutex);
                view = nullptr; map = mutex = nullptr; size = 0;
            }
            ~SharedMem() { close(); }
        };

        std::set<std::string> readNames (const SharedMem& m)
        {
            std::set<std::string> names;
            const int slots = (int) (m.size / nameLen);
            for (int i = 0; i < slots; ++i)
            {
                const char* s = (const char*) m.view + i * nameLen;
                if (s[0] == 0) break;
                names.insert (std::string (s, strnlen (s, nameLen - 1)));
            }
            return names;
        }

        void writeNames (SharedMem& m, const std::set<std::string>& names)
        {
            const int slots = (int) (m.size / nameLen);
            std::memset (m.view, 0, (size_t) slots * nameLen);
            int i = 0;
            for (auto& n : names)
            {
                if (i >= slots - 1) break;
                std::memcpy (m.view + i * nameLen, n.c_str(), std::min ((size_t) nameLen - 1, n.size()));
                ++i;
            }
        }
    }

    struct SpoutSender::Impl
    {
        ID3D11Device* device = nullptr;
        ID3D11DeviceContext* context = nullptr;
        ID3D11Texture2D* texture = nullptr;
        HANDLE shareHandle = nullptr, interopDevice = nullptr, interopObject = nullptr, accessMutex = nullptr;
        GLuint glTex = 0, glFbo = 0;
        int width = 0, height = 0;
        SharedMem info, names, active;
        PFNOPEN open = nullptr; PFNCLOSE closeDev = nullptr; PFNREG reg = nullptr; PFNUNREG unreg = nullptr;
        PFNLOCK lock = nullptr, unlock = nullptr;
        std::string name;

        bool loadInterop()
        {
            open = (PFNOPEN) wglGetProcAddress ("wglDXOpenDeviceNV");
            closeDev = (PFNCLOSE) wglGetProcAddress ("wglDXCloseDeviceNV");
            reg = (PFNREG) wglGetProcAddress ("wglDXRegisterObjectNV");
            unreg = (PFNUNREG) wglGetProcAddress ("wglDXUnregisterObjectNV");
            lock = (PFNLOCK) wglGetProcAddress ("wglDXLockObjectsNV");
            unlock = (PFNLOCK) wglGetProcAddress ("wglDXUnlockObjectsNV");
            return open && closeDev && reg && unreg && lock && unlock;
        }

        void releaseTexture()
        {
            if (interopObject != nullptr && unreg != nullptr) unreg (interopDevice, interopObject);
            interopObject = nullptr;
            if (glFbo != 0) glDeleteFramebuffers (1, &glFbo);
            if (glTex != 0) glDeleteTextures (1, &glTex);
            glFbo = glTex = 0;
            safeRelease (texture);
            shareHandle = nullptr;
            width = height = 0;
        }

        void unregisterName()
        {
            if (name.empty()) return;
            if (names.view != nullptr && names.lock())
            {
                auto set = readNames (names);
                set.erase (name);
                writeNames (names, set);
                names.unlock();
            }
            if (active.view != nullptr && std::strncmp ((const char*) active.view, name.c_str(), nameLen) == 0)
                std::memset (active.view, 0, nameLen);
            info.close();
            if (accessMutex != nullptr) { CloseHandle (accessMutex); accessMutex = nullptr; }
            name.clear();
        }

        ~Impl()
        {
            unregisterName();
            releaseTexture();
            if (interopDevice != nullptr && closeDev != nullptr) closeDev (interopDevice);
            safeRelease (context);
            safeRelease (device);
        }
    };

    SpoutSender::SpoutSender() = default;
    SpoutSender::~SpoutSender()   { stop(); }

    bool SpoutSender::isActive() const   { return impl != nullptr && impl->interopObject != nullptr; }

    void SpoutSender::stop()
    {
        impl.reset();
        currentName.clear();
    }

    bool SpoutSender::send (unsigned int srcTex, unsigned int srcFbo, int w, int h, const juce::String& requestedName)
    {
        juce::ignoreUnused (srcTex);
        if (w <= 0 || h <= 0) return false;
        if (impl == nullptr)
        {
            impl = std::make_unique<Impl>();
            if (! impl->loadInterop()) { lastError = "WGL_NV_DX_interop not available"; impl.reset(); return false; }
            const D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1 };
            if (FAILED (D3D11CreateDevice (nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, 3,
                                           D3D11_SDK_VERSION, &impl->device, nullptr, &impl->context)))
            { lastError = "D3D11 device failed"; impl.reset(); return false; }
            impl->interopDevice = impl->open (impl->device);
            if (impl->interopDevice == nullptr) { lastError = "wglDXOpenDeviceNV failed"; impl.reset(); return false; }
            impl->names.create ("SpoutSenderNames", (size_t) maxSenders * nameLen);
            impl->active.create ("ActiveSenderName", nameLen);
        }
        auto& m = *impl;

        // Name (bei Änderung neu anmelden); belegte Namen bekommen eine Nummer
        if (requestedName != currentName || m.name.empty())
        {
            m.unregisterName();
            const std::string base = requestedName.substring (0, nameLen - 8).toStdString();
            std::string n = base;
            if (m.names.view != nullptr && m.names.lock())
            {
                auto set = readNames (m.names);
                for (int i = 2; set.count (n) != 0 && i < 100; ++i)
                    n = base + " " + std::to_string (i);
                set.insert (n);
                writeNames (m.names, set);
                m.names.unlock();
            }
            m.name = n;
            currentName = requestedName;
            if (! m.info.create (juce::String (n), sizeof (SharedTextureInfo)))
            { lastError = "shared memory failed"; return false; }
            m.accessMutex = CreateMutexA (nullptr, FALSE, (juce::String (n) + "_SpoutAccessMutex").toRawUTF8());
            if (m.active.view != nullptr)
            {
                std::memset (m.active.view, 0, nameLen);
                std::memcpy (m.active.view, n.c_str(), std::min ((size_t) nameLen - 1, n.size()));
            }
            m.releaseTexture();   // Info neu schreiben
        }

        // Textur (bei Größenänderung neu)
        if (m.texture == nullptr || m.width != w || m.height != h)
        {
            m.releaseTexture();
            D3D11_TEXTURE2D_DESC d {};
            d.Width = (UINT) w; d.Height = (UINT) h; d.MipLevels = 1; d.ArraySize = 1;
            d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            d.SampleDesc.Count = 1;
            d.Usage = D3D11_USAGE_DEFAULT;
            d.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
            d.MiscFlags = D3D11_RESOURCE_MISC_SHARED;
            if (FAILED (m.device->CreateTexture2D (&d, nullptr, &m.texture))) { lastError = "CreateTexture2D failed"; return false; }
            IDXGIResource* res = nullptr;
            m.texture->QueryInterface (__uuidof (IDXGIResource), (void**) &res);
            if (res != nullptr) { res->GetSharedHandle (&m.shareHandle); res->Release(); }
            glGenTextures (1, &m.glTex);
            m.interopObject = m.reg (m.interopDevice, m.texture, m.glTex, GL_TEXTURE_2D, 0x0002 /* WRITE_DISCARD */);
            if (m.interopObject == nullptr) { lastError = "wglDXRegisterObjectNV failed"; m.releaseTexture(); return false; }
            glGenFramebuffers (1, &m.glFbo);
            m.width = w; m.height = h;

            SharedTextureInfo sti {};
            sti.shareHandle = (uint32_t) (uintptr_t) m.shareHandle;
            sti.width = (uint32_t) w; sti.height = (uint32_t) h;
            sti.format = formatBGRA;
            sti.usage = 0;
            const auto exe = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName().toStdString();
            std::memcpy (sti.description, exe.c_str(), std::min (sizeof (sti.description) - 1, exe.size()));
            if (m.info.view != nullptr) std::memcpy (m.info.view, &sti, sizeof (sti));
        }

        // Bild hineinkopieren (gespiegelt: DirectX zählt Zeilen von oben)
        if (m.accessMutex != nullptr) WaitForSingleObject (m.accessMutex, 67);
        if (m.lock (m.interopDevice, 1, &m.interopObject))
        {
            glBindFramebuffer (GL_DRAW_FRAMEBUFFER, m.glFbo);
            glFramebufferTexture2D (GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m.glTex, 0);
            glBindFramebuffer (GL_READ_FRAMEBUFFER, srcFbo);
            glBlitFramebuffer (0, 0, w, h, 0, h, w, 0, GL_COLOR_BUFFER_BIT, GL_NEAREST);
            glBindFramebuffer (GL_FRAMEBUFFER, 0);
            m.unlock (m.interopDevice, 1, &m.interopObject);
        }
        if (m.accessMutex != nullptr) ReleaseMutex (m.accessMutex);
        lastError.clear();
        return true;
    }

    juce::StringArray SpoutSender::listSenders()
    {
        SharedMem m;
        juce::StringArray out;
        if (m.create ("SpoutSenderNames", 0, true))
            for (auto& n : readNames (m))
                out.add (juce::String (n));
        return out;
    }

    SpoutSender::Probe SpoutSender::probe (const juce::String& name)
    {
        Probe p;
        SharedMem m;
        if (! m.create (name, 0, true)) { p.error = "sender not found"; return p; }
        SharedTextureInfo sti {};
        std::memcpy (&sti, m.view, sizeof (sti));
        p.width = (int) sti.width; p.height = (int) sti.height;
        ID3D11Device* dev = nullptr;
        ID3D11DeviceContext* ctx = nullptr;
        if (FAILED (D3D11CreateDevice (nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, &dev, nullptr, &ctx)))
        { p.error = "d3d"; return p; }
        ID3D11Texture2D* tex = nullptr;
        if (FAILED (dev->OpenSharedResource ((HANDLE) (uintptr_t) sti.shareHandle, __uuidof (ID3D11Texture2D), (void**) &tex)))
        { p.error = "OpenSharedResource failed"; safeRelease (ctx); safeRelease (dev); return p; }
        D3D11_TEXTURE2D_DESC d {};
        tex->GetDesc (&d);
        d.Usage = D3D11_USAGE_STAGING; d.BindFlags = 0; d.CPUAccessFlags = D3D11_CPU_ACCESS_READ; d.MiscFlags = 0;
        ID3D11Texture2D* staging = nullptr;
        dev->CreateTexture2D (&d, nullptr, &staging);
        if (staging != nullptr)
        {
            ctx->CopyResource (staging, tex);
            D3D11_MAPPED_SUBRESOURCE map {};
            if (SUCCEEDED (ctx->Map (staging, 0, D3D11_MAP_READ, 0, &map)))
            {
                const auto* row = (const uint8_t*) map.pData + (size_t) (d.Height / 2) * map.RowPitch;
                std::memcpy (&p.centre, row + (d.Width / 2) * 4, 4);
                ctx->Unmap (staging, 0);
                p.ok = true;
            }
        }
        safeRelease (staging); safeRelease (tex); safeRelease (ctx); safeRelease (dev);
        return p;
    }
}
