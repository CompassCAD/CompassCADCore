#include <CCADCore/backends/opengl.hpp>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <stdexcept>
#include <iostream>

static void *get_proc(const char *name) {
    return reinterpret_cast<void *>(eglGetProcAddress(name));
}
static void require(bool value, const char *reason) {
    if (!value)
        throw std::runtime_error(reason);
}
int main() {
    try {
        auto get_platform = reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(
            eglGetProcAddress("eglGetPlatformDisplayEXT"));
        require(get_platform != nullptr, "EGL_EXT_platform_base unavailable");
        EGLDisplay display =
            get_platform(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr);
        EGLint major = 0, minor = 0;
        require(display != EGL_NO_DISPLAY && eglInitialize(display, &major, &minor),
                "surfaceless EGL initialization failed");
        require(eglBindAPI(EGL_OPENGL_API), "OpenGL binding failed");
        const EGLint config_attributes[] = {EGL_SURFACE_TYPE,
                                            EGL_PBUFFER_BIT,
                                            EGL_RENDERABLE_TYPE,
                                            EGL_OPENGL_BIT,
                                            EGL_RED_SIZE,
                                            8,
                                            EGL_GREEN_SIZE,
                                            8,
                                            EGL_BLUE_SIZE,
                                            8,
                                            EGL_NONE};
        EGLConfig config;
        EGLint count = 0;
        require(eglChooseConfig(display, config_attributes, &config, 1, &count) && count,
                "no EGL configuration");
        const EGLint surface_attributes[] = {EGL_WIDTH, 64, EGL_HEIGHT, 64, EGL_NONE};
        EGLSurface surface = eglCreatePbufferSurface(display, config, surface_attributes);
        require(surface != EGL_NO_SURFACE, "pbuffer creation failed");
        const EGLint context_attributes[] = {EGL_CONTEXT_MAJOR_VERSION_KHR,
                                             3,
                                             EGL_CONTEXT_MINOR_VERSION_KHR,
                                             3,
                                             EGL_CONTEXT_OPENGL_PROFILE_MASK_KHR,
                                             EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT_KHR,
                                             EGL_NONE};
        EGLContext context = eglCreateContext(display, config, EGL_NO_CONTEXT, context_attributes);
        require(context != EGL_NO_CONTEXT && eglMakeCurrent(display, surface, surface, context),
                "OpenGL 3.3 context failed");
        {
            CCADCore::OpenGLBackend backend(get_proc);
            backend.begin_frame(64, 64, {0, 0, 0, 1});
            backend.draw_line({8, 32}, {56, 32}, {1, 0, 0, 1}, 6);
            backend.end_frame();
            using ReadPixels = void (*)(int, int, int, int, unsigned, unsigned, void *);
            auto read = reinterpret_cast<ReadPixels>(eglGetProcAddress("glReadPixels"));
            require(read != nullptr, "glReadPixels missing");
            unsigned char center[4] = {}, corner[4] = {};
            read(32, 32, 1, 1, 0x1908, 0x1401, center);
            read(0, 0, 1, 1, 0x1908, 0x1401, corner);
            require(center[0] > 240 && center[1] < 10 && center[2] < 10, "line pixel mismatch");
            require(corner[0] < 10 && corner[1] < 10 && corner[2] < 10,
                    "background pixel mismatch");
        }
        eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        eglDestroyContext(display, context);
        eglDestroySurface(display, surface);
        eglTerminate(display);
        std::cout << "OpenGL EGL raster smoke passed\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
