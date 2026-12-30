#pragma once
#include <algorithm>
#include <array>
#include <cstdint>

namespace gpu::mc3pc {
// Only explicitly matched AGE albedo images enable another surface
// treatment. The shading family and the kind of geometry are also
// checked in the shader. Numbering is shared with StreetFinishes.hlsli.
enum class CityFinish : unsigned {
    Authored, BrokenWhite, UpperBlock, LowerBlock, Stucco, Office, NarrowOffice, Shop, Arcade, UnmappedFacade
};

// Reviewed road_models.tsv bindings with the pair of 30 x 3 texel
// white dashes. Never draw them on a turn arrow, junction or crosswalk.
inline constexpr std::array<std::uint64_t, 90> lanePages{{
    0x01F9D3E49C37C1D6ull, 0x02361CEEC97B88ACull, 0x027B01DECA14D736ull,
    0x029024A21EC282B4ull, 0x0304D02BD37F71A1ull, 0x042AF3B7FF345380ull,
    0x05E16465844C7898ull, 0x0847E5799090F7B3ull, 0x092B9959783DB3D6ull,
    0x0E8EB51B771D2B6Dull, 0x0E9FF8A5FDFFD3CAull, 0x0EE3FB1DEF81FD2Aull,
    0x116011830D4353EFull, 0x14FA8525A1EB73B5ull, 0x15EC123543392864ull,
    0x1E46CF7528036294ull, 0x21816BF433E9BF1Bull, 0x26913D39354E3495ull,
    0x276B3D7C710D0A71ull, 0x2891745856BC5DB8ull, 0x2B775877C818597Bull,
    0x2B978DABCE1519E1ull, 0x2C7B05ABEA78D6ADull, 0x2E96F0FED706BADDull,
    0x328FC70828EFAFE3ull, 0x3BB8DC71BCB93DBAull, 0x3CED577B06254D65ull,
    0x3D80D195485A590Eull, 0x3F1FA47FA1968838ull, 0x418CA93E78A21A46ull,
    0x48F776017571EEF7ull, 0x4B6645C921C19D25ull, 0x4C3DD72FBEF2E149ull,
    0x54609835E21D6286ull, 0x5632833422BBDA78ull, 0x5766052F9177D52Bull,
    0x59B92060572AE6BAull, 0x5A9539475ECADAD9ull, 0x5C1C33205C7B80D1ull,
    0x61F112DB7EC95F32ull, 0x632C409929C11DB2ull, 0x63978BADE53B014Aull,
    0x64CE9C0924B7E6DDull, 0x64ED0AE5DECF1963ull, 0x65540535C4FA3BABull,
    0x6AA7F658B702A7FBull, 0x6D521D9A663A8C36ull, 0x7825D57077577676ull,
    0x7860269B2EB1429Cull, 0x79E3B9801E9E7BB0ull, 0x7AA9970BB0B3CB7Bull,
    0x8120AED187968E65ull, 0x86A401ABE349F2D2ull, 0x86FD3C3AB9C23FFBull,
    0x888B380F74AA9A7Dull, 0x8F4C17CAC99AF9ADull, 0x90B5699C3885B5FBull,
    0x911A98FB72EFD0DEull, 0x92355F65D0FA8601ull, 0x981392977A9E875Full,
    0x9DBFDFC6A4E0BE08ull, 0x9ED7C828B4B3F56Full, 0xA6555F4C953D608Eull,
    0xA6C2F62E08415A13ull, 0xAD73744F3D5BE5DEull, 0xB047EC1A0D1CE85Eull,
    0xB0B86F76D62F703Eull, 0xB0E8FD8293BF1117ull, 0xB693757FAB4FF640ull,
    0xB929FF40C10E5334ull, 0xBD9905257AA5D471ull, 0xC96EF9BA09BE6323ull,
    0xD087C0851377F37Eull, 0xD28EEF2DA4A7AD26ull, 0xD4B0F2901EA180CBull,
    0xD61AE2C73DA40C80ull, 0xD6B687752286F08Cull, 0xD88E0A12F1A0C07Full,
    0xDA67B4F43B263CBBull, 0xDB1621AADF69A04Cull, 0xDB1796857EF9532Full,
    0xE4DA8089D45F3640ull, 0xE69C29E7C02EFC66ull, 0xE82139DE8A7D9271ull,
    0xE85B37B31A137BBCull, 0xE8686C23AB7C0E11ull, 0xEBB8EA28807D2FE4ull,
    0xF685DBB2E0BEE210ull, 0xF710DE0BDC2BE7BFull, 0xF9BC2C45575E4AB6ull,
}};
static_assert(std::is_sorted(lanePages.begin(),lanePages.end()));

inline CityFinish FinishForImage(std::uint64_t image) noexcept {
    switch (image) {
        case 0x639BB281DDC2CBC5ull: return CityFinish::UpperBlock;
        case 0xAC4DA54618884E4Dull: return CityFinish::LowerBlock;
        case 0xBA31C683E1F6DAF4ull: return CityFinish::Stucco;
        case 0x197952997E7BC9C8ull: return CityFinish::Office;
        case 0x4334D2BEAED8E976ull: return CityFinish::NarrowOffice;
        case 0xB7CFCBC5D846E795ull: return CityFinish::Shop;
        case 0xEF82561FB213ECC6ull: return CityFinish::Arcade;
    }
    return std::binary_search(lanePages.begin(),lanePages.end(),image)
        ? CityFinish::BrokenWhite : CityFinish::Authored;
}
} // namespace gpu::mc3pc
