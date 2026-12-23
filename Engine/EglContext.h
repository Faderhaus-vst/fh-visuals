#pragma once

// OpenGL-Kontext ohne Fenster über EGL (Linux): Gegenstück zum unsichtbaren WGL-Fenster unter Windows.
// Ein Kontext gehört dem Thread, der create() ruft. Gezeichnet wird nur in Framebuffer.

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <cstring>

#ifndef EGL_PLATFORM_SURFACELESS_MESA
 #define EGL_PLATFORM_SURFACELESS_MESA 0x31DD
#endif

struct EglContext
{
    EGLDisplay display = EGL_NO_DISPLAY;
    EGLContext context = EGL_NO_CONTEXT;
    EGLSurface surface = EGL_NO_SURFACE;

    struct Version { int major, minor; bool core; };

    /** Erste Version der Liste, die der Treiber kann. nullptr = ok, sonst Fehlertext. */
    const char* create (const Version* versions, int numVersions, bool debug = false)
    {
        destroy();
        const char* error = "EGL is not available";

        // 1. Anzeige des Desktops (die Grafikkarte, die er benutzt), 2. ohne Desktop (Mesa)
        for (int attempt = 0; attempt < 2 && context == EGL_NO_CONTEXT; ++attempt)
        {
            EGLDisplay d = EGL_NO_DISPLAY;
            if (attempt == 0)
                d = eglGetDisplay (EGL_DEFAULT_DISPLAY);
            else if (auto get = (PFNEGLGETPLATFORMDISPLAYEXTPROC) eglGetProcAddress ("eglGetPlatformDisplayEXT"))
                d = get (EGL_PLATFORM_SURFACELESS_MESA, (void*) EGL_DEFAULT_DISPLAY, nullptr);

            // eglTerminate gibt es hier nie: die Anzeige teilt sich der ganze Prozess (Host, andere Plugins)
            if (d == EGL_NO_DISPLAY || ! eglInitialize (d, nullptr, nullptr) || ! eglBindAPI (EGL_OPENGL_API))
                continue;

            const EGLint wanted[] = { EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT,
                                      EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_NONE };
            EGLConfig config {};
            EGLint count = 0;
            if (! eglChooseConfig (d, wanted, &config, 1, &count) || count < 1)
            {
                error = "No EGL configuration for OpenGL";
                continue;
            }

            for (int i = 0; i < numVersions && context == EGL_NO_CONTEXT; ++i)
            {
                const EGLint attribs[] = { EGL_CONTEXT_MAJOR_VERSION, versions[i].major, EGL_CONTEXT_MINOR_VERSION, versions[i].minor,
                                           EGL_CONTEXT_OPENGL_PROFILE_MASK, versions[i].core ? EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT
                                                                                             : EGL_CONTEXT_OPENGL_COMPATIBILITY_PROFILE_BIT,
                                           EGL_CONTEXT_OPENGL_DEBUG, debug ? EGL_TRUE : EGL_FALSE, EGL_NONE };
                context = eglCreateContext (d, config, EGL_NO_CONTEXT, attribs);
            }
            if (context == EGL_NO_CONTEXT)
            {
                error = "The graphics driver does not offer the required OpenGL version";
                continue;
            }

            const EGLint size[] = { EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE };
            surface = eglCreatePbufferSurface (d, config, size);   // darf fehlen (surfaceless)
            display = d;
            if (! makeCurrent())
            {
                error = "eglMakeCurrent failed";
                destroy();
            }
        }
        return context != EGL_NO_CONTEXT ? nullptr : error;
    }

    bool isValid() const   { return context != EGL_NO_CONTEXT; }

    bool makeCurrent() const
    {
        return context != EGL_NO_CONTEXT && eglBindAPI (EGL_OPENGL_API) && eglMakeCurrent (display, surface, surface, context);
    }

    void destroy()
    {
        if (context != EGL_NO_CONTEXT)
        {
            if (eglGetCurrentContext() == context)
                eglMakeCurrent (display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
            eglDestroyContext (display, context);
        }
        if (surface != EGL_NO_SURFACE)
            eglDestroySurface (display, surface);
        context = EGL_NO_CONTEXT;
        surface = EGL_NO_SURFACE;
        display = EGL_NO_DISPLAY;
    }
};
