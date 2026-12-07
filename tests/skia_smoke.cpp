#include <CCADCore/backends/skia.hpp>
#if __has_include(<skia/core/SkSurface.h>)
#include <skia/core/SkSurface.h>
#include <skia/core/SkImageInfo.h>
#include <skia/core/SkCanvas.h>
#else
#include "include/core/SkSurface.h"
#include "include/core/SkImageInfo.h"
#include "include/core/SkCanvas.h"
#endif
#include <iostream>
int main() {
    auto info = SkImageInfo::MakeN32Premul(64, 64);
    auto surface = SkSurfaces::Raster(info);
    if (!surface)
        return 1;
    CCADCore::SkiaBackend backend(*surface->getCanvas());
    backend.begin_frame(64, 64, {0, 0, 0, 1});
    backend.draw_line({8, 32}, {56, 32}, {1, 0, 0, 1}, 6);
    backend.end_frame();
    unsigned int pixels[64 * 64] = {};
    if (!surface->readPixels(info, pixels, 64 * sizeof(unsigned int), 0, 0))
        return 2;
    if (SkColorGetR(pixels[32 * 64 + 32]) < 240 || SkColorGetG(pixels[32 * 64 + 32]) > 10 ||
        SkColorGetR(pixels[0]) > 10)
        return 3;
    std::cout << "Skia raster smoke passed\n";
}
