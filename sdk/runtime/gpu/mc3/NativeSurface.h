#pragma once

#include <cstdint>
#include <span>
#include <type_traits>

#include "gpu/mc3/NativeTexture.h"

namespace gpu {

// Surface::data is the raw Data value retained at SetRenderTarget. The
// submitted header can refer to a different address by the time it is
// copied. Keep both identities, matching the original queue precisely.
// A zero width denotes a missing or invalid description. Xbox dimensions
// are decoded as size+1 or 1<<exponent and can never produce that width.
struct NativeSurfaceView : Surface {
    TextureDesc image{.width = 0, .height = 0, .depth = 0, .levels = 0};

    NativeSurfaceView() = default;
    // Legacy callers still pass Surface. Capture their live header once
    // on entry, before passing the typed view to the remaining helpers.
    NativeSurfaceView(const Surface& surface) : Surface(surface) {
        if (header) Describe(header, image);
    }
};
static_assert(sizeof(NativeSurfaceView) == 48);
static_assert(std::is_trivially_copyable_v<NativeSurfaceView>);

inline NativeSurfaceView CaptureNativeSurface(const Surface& surface) {
    return NativeSurfaceView(surface);
}

// Use the bytes Header() already copied into its local buffer. No second
// guest access. The caller can then replace .header with its ring address.
inline NativeSurfaceView CaptureNativeSurface(const Surface& surface, std::span<const uint8_t, 20> headerBytes) {
    NativeSurfaceView view;
    static_cast<Surface&>(view) = surface;
    if (surface.header) DescribePixelContainer(headerBytes, view.image);
    return view;
}

// A target has received CPU pixels through a texture binding. UploadTarget
// only needs their layout. Avoid manufacturing a surface handle or Data key.
inline NativeSurfaceView CaptureNativeSurface(const NativeTextureBinding& texture) {
    NativeSurfaceView view;
    if (texture) view.image = texture.desc;
    return view;
}

inline bool DescribeSurface(const NativeSurfaceView& view, TextureDesc& d) {
    if (!view.image.width) return false;
    d = view.image;
    return true;
}

inline void SurfaceSize(const NativeSurfaceView& view, uint32_t& width, uint32_t& height) {
    width = view.image.width ? view.image.width : 640;
    height = view.image.width ? view.image.height : 480;
}

} // namespace gpu
