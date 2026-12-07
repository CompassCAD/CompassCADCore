#pragma once
#include <CCADCore/core.hpp>
#include <memory>

namespace CCADCore {
// The caller owns a current OpenGL 3.3+ context throughout this object's lifetime.
class OpenGLBackend final : public Backend {
  public:
    using ProcAddress = void *(*)(const char *);
    explicit OpenGLBackend(ProcAddress get_proc_address);
    ~OpenGLBackend() override;
    OpenGLBackend(const OpenGLBackend &) = delete;
    OpenGLBackend &operator=(const OpenGLBackend &) = delete;
    void begin_frame(int width, int height, Color background) override;
    void draw_line(Point a, Point b, Color color, float width) override;
    void end_frame() override;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace CCADCore
