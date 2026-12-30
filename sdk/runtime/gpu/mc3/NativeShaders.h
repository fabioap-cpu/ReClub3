#pragma once

#include <cstddef>
#include <cstdint>

namespace gpu {

// Borrowed DXBC. The library owns the memory for the lifetime of the program.
// source is the D3D12 PSO identity, independent of bytecode sharing.
struct NativeShader {
    const unsigned char* data = nullptr;
    std::size_t size = 0;
    std::uint64_t source = 0;

    explicit operator bool() const noexcept { return data != nullptr; }
};

// Raw VertexKey or PixelHash, before the shared map's kPixelKeySalt.
NativeShader FindNativeVertexShader(std::uint64_t vkey) noexcept;
NativeShader FindNativePixelShader(std::uint64_t pkey) noexcept;
// Hash(profile, entry, HLSL) as computed by D3D12Backend::Compile.
// Includes clear, depth, blit, composition, point and sprite programs.
NativeShader FindNativeShaderBySource(std::uint64_t source) noexcept;

// Use the original pixel source (ph), not PixelHash. Profile 0 and unlisted
// pairs miss. These PS-only calls also miss if an extra VS output is required.
bool HasNativeMaterialShader(std::uint64_t ph, std::uint32_t profile) noexcept;
NativeShader FindNativeMaterialShader(std::uint64_t ph, std::uint32_t profile) noexcept;

// A material either passes the original VS through (empty vertex) or
// replaces both stages. An unsupported combination returns two empty views.
struct NativeMaterialPair {
    NativeShader vertex;
    NativeShader pixel;
    bool gbuffer = false;  // True only when the pixel shader also writes SV_Target1.

    explicit operator bool() const noexcept { return static_cast<bool>(pixel); }
};

NativeMaterialPair FindNativeMaterialPair(std::uint64_t vh, std::uint64_t ph,
                                          std::uint32_t profile) noexcept;

}  // namespace gpu
