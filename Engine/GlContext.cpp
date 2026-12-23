#ifdef _WIN32
#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>
#include "GlContext.h"
#include <juce_opengl/juce_opengl.h>
#include <mutex>

namespace fhvis
{
    using namespace juce::gl;

    namespace
    {
        constexpr int WGL_CONTEXT_MAJOR_VERSION_ARB_ = 0x2091, WGL_CONTEXT_MINOR_VERSION_ARB_ = 0x2092,
                      WGL_CONTEXT_FLAGS_ARB_ = 0x2094, WGL_CONTEXT_PROFILE_MASK_ARB_ = 0x9126,
                      WGL_CONTEXT_CORE_PROFILE_BIT_ARB_ = 1, WGL_CONTEXT_COMPATIBILITY_PROFILE_BIT_ARB_ = 2,
                      WGL_CONTEXT_DEBUG_BIT_ARB_ = 1;
        using CreateAttribs = HGLRC (WINAPI*) (HDC, HGLRC, const int*);
        using SwapInterval = BOOL (WINAPI*) (int);

        LRESULT CALLBACK proc (HWND h, UINT m, WPARAM w, LPARAM l)   { return DefWindowProcW (h, m, w, l); }

        const wchar_t* windowClass()
        {
            static const wchar_t* name = L"FhVisualsOffscreenGL";
            static std::once_flag once;
            std::call_once (once, []
            {
                WNDCLASSEXW wc {};
                wc.cbSize = sizeof (wc);
                wc.style = CS_OWNDC;
                wc.lpfnWndProc = proc;
                wc.hInstance = (HINSTANCE) juce::Process::getCurrentModuleInstanceHandle();
                wc.lpszClassName = name;
                RegisterClassExW (&wc);
            });
            return name;
        }

        std::once_flag functionsLoaded;
    }

    struct GlContext::Native
    {
        HWND hwnd = nullptr;
        HDC dc = nullptr;
        HGLRC rc = nullptr;
        SwapInterval swapInterval = nullptr;
    };

    GlContext::GlContext() : native (std::make_unique<Native>()) {}
    GlContext::~GlContext()   { destroy(); }
    bool GlContext::isValid() const   { return native->rc != nullptr; }
    void* GlContext::nativeContext() const   { return native->rc; }
    void* GlContext::nativeDc() const        { return native->dc; }

    bool GlContext::preparePixelFormat (void* hdcPtr)
    {
        auto dc = (HDC) hdcPtr;
        if (GetPixelFormat (dc) != 0)
            return true;
        PIXELFORMATDESCRIPTOR pfd {};
        pfd.nSize = sizeof (pfd);
        pfd.nVersion = 1;
        pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
        pfd.iPixelType = PFD_TYPE_RGBA;
        pfd.cColorBits = 32;
        pfd.cAlphaBits = 8;
        pfd.cDepthBits = 24;
        pfd.iLayerType = PFD_MAIN_PLANE;
        const int format = ChoosePixelFormat (dc, &pfd);
        return format != 0 && SetPixelFormat (dc, format, &pfd);
    }

    bool GlContext::create (Profile profile, bool debug)
    {
        destroy();
        auto inst = (HINSTANCE) juce::Process::getCurrentModuleInstanceHandle();
        native->hwnd = CreateWindowExW (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, windowClass(), L"", WS_POPUP, 0, 0, 16, 16,
                                        nullptr, nullptr, inst, nullptr);
        if (native->hwnd == nullptr) { lastError = "CreateWindow failed"; return false; }
        native->dc = GetDC (native->hwnd);
        if (! preparePixelFormat (native->dc)) { lastError = "SetPixelFormat failed"; destroy(); return false; }

        // Übergangskontext, um wglCreateContextAttribsARB zu holen
        HGLRC legacy = wglCreateContext (native->dc);
        if (legacy == nullptr || ! wglMakeCurrent (native->dc, legacy)) { lastError = "wglCreateContext failed"; destroy(); return false; }
        auto createAttribs = (CreateAttribs) wglGetProcAddress ("wglCreateContextAttribsARB");

        HGLRC rc = nullptr;
        if (createAttribs != nullptr)
        {
            struct Try { int major, minor, profileBit; };
            const Try best[] = { { 4, 6, WGL_CONTEXT_COMPATIBILITY_PROFILE_BIT_ARB_ }, { 4, 3, WGL_CONTEXT_COMPATIBILITY_PROFILE_BIT_ARB_ },
                                 { 3, 3, WGL_CONTEXT_CORE_PROFILE_BIT_ARB_ } };
            const Try only33[] = { { 3, 3, WGL_CONTEXT_CORE_PROFILE_BIT_ARB_ } };
            const Try* list = profile == Profile::core33 ? only33 : best;
            const int n = profile == Profile::core33 ? 1 : 3;
            for (int i = 0; i < n && rc == nullptr; ++i)
            {
                const int attribs[] = { WGL_CONTEXT_MAJOR_VERSION_ARB_, list[i].major, WGL_CONTEXT_MINOR_VERSION_ARB_, list[i].minor,
                                        WGL_CONTEXT_PROFILE_MASK_ARB_, list[i].profileBit,
                                        WGL_CONTEXT_FLAGS_ARB_, debug ? WGL_CONTEXT_DEBUG_BIT_ARB_ : 0, 0 };
                rc = createAttribs (native->dc, nullptr, attribs);
            }
        }
        wglMakeCurrent (nullptr, nullptr);
        wglDeleteContext (legacy);
        if (rc == nullptr) { lastError = "OpenGL 3.3 is not available"; destroy(); return false; }
        native->rc = rc;
        wglMakeCurrent (native->dc, rc);
        std::call_once (functionsLoaded, [] { juce::gl::loadFunctions(); });
        native->swapInterval = (SwapInterval) wglGetProcAddress ("wglSwapIntervalEXT");
        if (glGenFramebuffers == nullptr || glCreateShader == nullptr || glGenVertexArrays == nullptr)
        {
            lastError = "OpenGL 3.3 functions missing";
            destroy();
            return false;
        }
        lastError.clear();
        return true;
    }

    void GlContext::destroy()
    {
        if (native->rc != nullptr)
        {
            wglMakeCurrent (nullptr, nullptr);
            wglDeleteContext (native->rc);
            native->rc = nullptr;
        }
        if (native->dc != nullptr) { ReleaseDC (native->hwnd, native->dc); native->dc = nullptr; }
        if (native->hwnd != nullptr) { DestroyWindow (native->hwnd); native->hwnd = nullptr; }
    }

    bool GlContext::makeCurrent()
    {
        return native->rc != nullptr && wglMakeCurrent (native->dc, native->rc);
    }

    bool GlContext::makeCurrentOn (void* hdc)
    {
        return native->rc != nullptr && hdc != nullptr && wglMakeCurrent ((HDC) hdc, native->rc);
    }

    void GlContext::swapBuffers (void* hdc)   { SwapBuffers ((HDC) hdc); }

    void GlContext::setSwapInterval (int i)
    {
        if (native->swapInterval != nullptr)
            native->swapInterval (i);
    }

    void GlContext::pumpMessages()
    {
        MSG msg;
        while (PeekMessageW (&msg, nullptr, 0, 0, PM_REMOVE))
        {
            TranslateMessage (&msg);
            DispatchMessageW (&msg);
        }
    }
}

#else   // Linux: EGL ohne Fenster; die Flächen im Editor bekommen fertige Bilder (VisualHost.cpp)

#include "GlContext.h"
#include "EglContext.h"
#include <juce_opengl/juce_opengl.h>
#include <mutex>

namespace fhvis
{
    using namespace juce::gl;

    namespace { std::once_flag functionsLoaded; }

    struct GlContext::Native { EglContext egl; };

    GlContext::GlContext() : native (std::make_unique<Native>()) {}
    GlContext::~GlContext()   { destroy(); }
    bool GlContext::isValid() const          { return native->egl.isValid(); }
    void* GlContext::nativeContext() const   { return native->egl.context; }
    void* GlContext::nativeDc() const        { return nullptr; }
    bool GlContext::preparePixelFormat (void*)   { return true; }

    bool GlContext::create (Profile profile, bool debug)
    {
        destroy();
        const EglContext::Version best[] = { { 4, 6, false }, { 4, 3, false }, { 4, 3, true }, { 3, 3, true } };
        const EglContext::Version only33[] = { { 3, 3, true } };
        const auto* message = profile == Profile::core33 ? native->egl.create (only33, 1, debug) : native->egl.create (best, 4, debug);
        if (message != nullptr) { lastError = message; return false; }
        std::call_once (functionsLoaded, [] { juce::gl::loadFunctions(); });
        if (glGenFramebuffers == nullptr || glCreateShader == nullptr || glGenVertexArrays == nullptr)
        {
            lastError = "OpenGL 3.3 functions missing";
            destroy();
            return false;
        }
        lastError.clear();
        return true;
    }

    void GlContext::destroy()                 { native->egl.destroy(); }
    bool GlContext::makeCurrent()             { return native->egl.makeCurrent(); }
    bool GlContext::makeCurrentOn (void*)     { return false; }
    void GlContext::swapBuffers (void*)       {}
    void GlContext::setSwapInterval (int)     {}
    void GlContext::pumpMessages()            {}
}
#endif
