#pragma once

// The title can reuse an array of rectangles immediately after CopyRects.
// Keep the signed coordinates and both image descriptions in the batch.
#include "gpu/backend_common.h"
#include "gpu/mc3/NativeSurface.h"

#include <vector>

namespace gpu {

struct NativeCopyPacket {
    NativeSurfaceView source, destination;
    std::vector<ImageRegion> regions;
    float kx = 1.0f, ky = 1.0f;
    bool listed = false;

    void Capture(uint32_t count, uint32_t rects, uint32_t points) {
        regions.clear();
        listed = count && rects;
        if (!listed && !(count && points)) return;
        // A CPU copy can have just a destination point. A GPU copy without
        // source rectangles always uses the overlap of the two targets.
        const uint32_t n = listed ? count : 1;
        regions.reserve(n);
        const auto& d = source.image;
        for (uint32_t i = 0; i < n; ++i) {
            const GuestRect r = listed ? ReadGuestRect(rects, i)
                                       : GuestRect{0, 0, int32_t(d.width), int32_t(d.height)};
            const GuestPoint p = points ? ReadGuestPoint(points, i) : GuestPoint{r.left, r.top};
            regions.push_back({r.left, r.top, r.right, r.bottom, p.x, p.y});
        }
    }
};

}  // namespace gpu
