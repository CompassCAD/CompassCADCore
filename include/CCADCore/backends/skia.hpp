#pragma once
#include <CCADCore/core.hpp>
class SkCanvas;
namespace CCADCore {
// Canvas is borrowed and must outlive the backend.
class SkiaBackend final : public Backend {
  public:
    explicit SkiaBackend(SkCanvas &canvas) : canvas_(canvas) {}
    void begin_frame(int width, int height, Color background) override;
    void draw_line(Point a, Point b, Color color, float width) override;
    void end_frame() override;

  private:
    SkCanvas &canvas_;
};
} // namespace CCADCore
