#include <CCADCore/backends/skia.hpp>
#if __has_include(<skia/core/SkCanvas.h>)
#include <skia/core/SkCanvas.h>
#include <skia/core/SkColor.h>
#include <skia/core/SkPaint.h>
#else
#include "include/core/SkCanvas.h"
#include "include/core/SkColor.h"
#include "include/core/SkPaint.h"
#endif

namespace CCADCore {
void SkiaBackend::begin_frame(int, int, Color c) { canvas_.clear(SkColor4f{c.r, c.g, c.b, c.a}); }
void SkiaBackend::draw_line(Point a, Point b, Color c, float width) {
    SkPaint paint;
    paint.setColor4f(SkColor4f{c.r, c.g, c.b, c.a});
    paint.setAntiAlias(true);
    paint.setStyle(SkPaint::kStroke_Style);
    paint.setStrokeWidth(width);
    canvas_.drawLine(static_cast<float>(a.x), static_cast<float>(a.y), static_cast<float>(b.x),
                     static_cast<float>(b.y), paint);
}
void SkiaBackend::end_frame() {}
} // namespace CCADCore
