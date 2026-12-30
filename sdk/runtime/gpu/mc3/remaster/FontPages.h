#pragma once
#include <cstdint>

namespace gpu::mc3pc {

// 168 AGE font sheets, 162 distinct index layouts. The palette stays dynamic.
// Cases 1-10 use hand-drawn outlines. Other faces use contour reconstruction.
inline unsigned FontSheet(std::uint64_t indices) {
    switch (indices) {
    case 0x02B6C201F8514DFEull: return 50; // popupmedium_01s
    case 0x0455309814C11174ull: return 50; // navigator_med_03s
    case 0x045E30CCF0158878ull: return 50; // navigator_small_00s
    case 0x0990D00CD2710557ull: return 50; // bigstencil_08s
    case 0x0F5CDBA0305CFFD6ull: return 50; // chat_00, keyboard_00
    case 0x0F968B5C78FAE883ull: return 50; // minidub_00s
    case 0x1123A1F7594C9435ull: return 50; // minidub_01s
    case 0x1133F93ADF4098C9ull: return 6; // fe_font_01_pal_00s
    case 0x12EB1D8479EABF0Dull: return 50; // minidub_02s
    case 0x153EF435E6F36939ull: return 50; // smallspacenooutline_00
    case 0x15C25F739B400BDFull: return 50; // navigator_med_02
    case 0x168FBE29611DC974ull: return 50; // navigator_large_01
    case 0x19D2D30F25953BF5ull: return 50; // bigstencil_07s
    case 0x1A77DF7DFF607F42ull: return 50; // crystalclear_01
    case 0x1AE15D76C20C78BEull: return 50; // stencil_04
    case 0x1D1229AF73CBDFE7ull: return 50; // minidub_00
    case 0x222F5EF69584429Eull: return 50; // smallspace_06s
    case 0x24376A3044FC84B4ull: return 50; // smallspace_00s
    case 0x24C388A85640DB53ull: return 50; // stencil_03s
    case 0x279F2C537E53C3F4ull: return 50; // navigator_largest_00s
    case 0x2B3598E9C3E7C428ull: return 50; // bigstencil_01
    case 0x2E036D3AA83043B9ull: return 50; // navigator_largest_04
    case 0x2ED6B50F5B9E2AE0ull: return 50; // bigstencil_06s
    case 0x2F7265224B7BC505ull: return 50; // arial12_00s, hudsmall_00s
    case 0x32431322DBF156A7ull: return 50; // crystalclear_00
    case 0x3343C0D03E89F839ull: return 50; // bigstencil_04s
    case 0x34ED6C0A24CB7551ull: return 50; // spaceout-bold_04
    case 0x3859FE7B24D74D45ull: return 50; // navigator_large_02s
    case 0x39007678046E952Aull: return 5; // fe_font_01_pal_00
    case 0x3B649AECA132FF99ull: return 50; // bigstencil_03
    case 0x3C4EA3D08B12C509ull: return 50; // popupmedium_00s
    case 0x3CCCD2C969D60F14ull: return 50; // smallspacenooutline_02
    case 0x3D8DCB6C8E222C3Eull: return 2; // spaceout-bold_00s
    case 0x3EDFF8930AE9A756ull: return 50; // bigstencil_02s
    case 0x3EF1AFD3D1EE1F7Aull: return 50; // smallspace_06
    case 0x4015CF11439E5A40ull: return 50; // smallspace_01s
    case 0x4057DC3AB06AA487ull: return 7; // fe_font_01_pal_01
    case 0x406F3D5FD855D625ull: return 50; // stencil_02
    case 0x40FD095D7293891Cull: return 50; // bigstencil_07
    case 0x41857EB7D1360B96ull: return 50; // bigstencil_06
    case 0x41EF12695C039E76ull: return 50; // smallspacenooutline_01
    case 0x4224736D6A4AB531ull: return 50; // navigator_large_04s
    case 0x42F01DA1663D276Aull: return 50; // serpsansicg_09
    case 0x4555FC93C29080F0ull: return 50; // minidub_02
    case 0x4577EB9F98A21BA7ull: return 50; // popup_05
    case 0x46CB21A2F1D40E88ull: return 50; // smallspace_03s
    case 0x4A5812EBDAF028FBull: return 50; // navigator_largest_02s
    case 0x4C61D0C09AB1569Full: return 50; // hudsmall_01s
    case 0x4FA9A352FA2EAD6Aull: return 50; // navigator_large_02
    case 0x50DBFFCF6EB8C743ull: return 50; // popup_05s
    case 0x5572E0A5E56D0F1Aull: return 50; // serp2_00
    case 0x56C5E13FE0AB9492ull: return 50; // popupmedium_03s
    case 0x5BE21152B43C6A51ull: return 50; // navigator_large_03
    case 0x60C82361EA8464EBull: return 50; // serpsansicg_00
    case 0x612C26B5FBB3FC46ull: return 50; // serpsansicg_05
    case 0x658362234B0C4F35ull: return 50; // crystalclear2_00
    case 0x6812664138946ABDull: return 50; // navigator_largest_01s
    case 0x694225974452F738ull: return 50; // bigstencil_02
    case 0x6EF3E9BEF25F2AE2ull: return 50; // criminal_00
    case 0x713808678FF88EF2ull: return 50; // chat_00s, keyboard_00s
    case 0x71E886E54169E314ull: return 50; // smallspace_07s
    case 0x7B889BDD3AEC6C90ull: return 50; // smallspace_05
    case 0x7C5A9DF222793ACDull: return 50; // chat_01, keyboard_01
    case 0x7F3264BE751D99A0ull: return 50; // serpsansicg_04
    case 0x811A8D1E9536C0A0ull: return 50; // arial12_00, hudsmall_00
    case 0x817FD26BB0797C38ull: return 50; // serpsansicg_02
    case 0x8182295CECBFF5BEull: return 50; // stencil_04s
    case 0x81833A95CA8B0199ull: return 50; // navigator_med_00s
    case 0x82A0736EA442D96Aull: return 50; // navigator_largest_05
    case 0x82BC152ECB6FC871ull: return 50; // smallspace_04
    case 0x835C58B2C4CFD074ull: return 50; // navigator_med_01
    case 0x84BC1C7F61478796ull: return 50; // popup_00s
    case 0x851C53747D49E313ull: return 50; // navigator_small_00
    case 0x861619B9768836D4ull: return 50; // navigator_largest_05s
    case 0x8681608023808E7Full: return 50; // bigstencil_03s
    case 0x86DE746E524BFCB9ull: return 50; // minidub_04s
    case 0x8929395D9DF14E19ull: return 50; // stencil_00
    case 0x8B876666CDA0F2AEull: return 50; // navigator_med_01s
    case 0x8C7B25B9A15B1FCCull: return 50; // bigstencil_00s
    case 0x8CC1B5F3279AF403ull: return 50; // serpsansicg_06
    case 0x8D08EA5409B66E64ull: return 50; // popup_00
    case 0x8D1ABD14C88F7893ull: return 50; // serpsansicg_10
    case 0x8DC9F6A01D6CA431ull: return 50; // smallspacenooutline_04
    case 0x90A641FCA3D52BFFull: return 50; // popupmedium_02
    case 0x9228520AF3172F3Dull: return 50; // popupmedium_01
    case 0x9534D71C144FED90ull: return 50; // navigator_large_04
    case 0x9816399F27E92746ull: return 50; // spaceout-bold_03s
    case 0x993B466F47C91464ull: return 1; // spaceout-bold_00
    case 0x9958967D8ADBFAFAull: return 50; // navigator_largest_04s
    case 0x99865BE38D2197AAull: return 50; // popup_03
    case 0x9A5A6D5B0F94E5EEull: return 50; // spaceout-bold_03
    case 0x9BDB295634BA2896ull: return 50; // bigstencil_04
    case 0x9E157E7731FDF962ull: return 50; // minidub_01
    case 0x9F8597A05E1EB1CCull: return 50; // smallspace_01
    case 0xA07EF32E2A781ECBull: return 50; // navigator_largest_03
    case 0xA16016F462D240C8ull: return 50; // navigator_largest_02
    case 0xA3FE2615D6865CACull: return 50; // stencil_03
    case 0xA429C45E5FD57131ull: return 50; // serpsansicg_03
    case 0xA42ECA6876D934B9ull: return 50; // serpsansicg_01
    case 0xA81943008BA09FF6ull: return 50; // smallspace_03
    case 0xA820264B16629CA7ull: return 50; // stencil_01s
    case 0xA9A0B1497F7A3162ull: return 50; // serp2_01
    case 0xAACC4D147DEBCC05ull: return 50; // popup_04s
    case 0xAAF170DDD9D0E8C8ull: return 50; // popup_02s
    case 0xAB78FD2A359CC566ull: return 4; // spaceout-bold_01s
    case 0xAB7C0A934C64422Aull: return 50; // smallspacenooutline_03
    case 0xB08A7C75EE7E7D16ull: return 50; // popup_04
    case 0xB28861B61EC94F58ull: return 8; // fe_font_01_pal_01s
    case 0xB4EAF0C43AA00092ull: return 50; // navigator_med_02s
    case 0xB7B4DCC0443DB3F5ull: return 50; // navigator_large_01s
    case 0xB839E2838D1357A1ull: return 50; // navigator_small_02s
    case 0xBD784923D8E48DF9ull: return 50; // navigator_large_03s
    case 0xBE094B7A1DB16573ull: return 50; // crystalclear_00s
    case 0xBF63B037D29DA842ull: return 3; // spaceout-bold_01
    case 0xC011F908AC7E3E23ull: return 50; // smallspace_04s
    case 0xC04A28E702A1D35Full: return 50; // arial12_01
    case 0xC1283FFF677D0263ull: return 50; // stencil_01
    case 0xC46BD60A0A006112ull: return 50; // spaceout-bold_04s
    case 0xC539CD4B9544EA80ull: return 50; // smallspace_02s
    case 0xC572C974EDB9FEC4ull: return 50; // minidub_03
    case 0xC81EB409DA6EA3DDull: return 50; // popup_01s
    case 0xCB3FF997E975A886ull: return 50; // navigator_large_00s
    case 0xCB7BE79ED4D02E9Dull: return 50; // minidub_03s
    case 0xCD9E82BD3606D8B0ull: return 50; // bigstencil_01s
    case 0xCE9685979D1A00BCull: return 9; // spaceout-bold_02
    case 0xD08B69E8C30DC382ull: return 50; // minidub_04
    case 0xD20BA7B3B10DDD69ull: return 50; // smallspace_00
    case 0xD3BD14000CDC8683ull: return 50; // navigator_med_00
    case 0xD5C6C2015A9C81A3ull: return 50; // smallspace_07
    case 0xD70E5D842B0B8F85ull: return 50; // serpsansicg_07
    case 0xD7236ECEB4ACD85Eull: return 50; // navigator_largest_01
    case 0xD867387F95CE40A5ull: return 10; // spaceout-bold_02s
    case 0xDBBA4F9438AB8E37ull: return 50; // navigator_small_02
    case 0xDEA295BFAD794BC5ull: return 50; // hudsmall_01
    case 0xDED49430C982EA72ull: return 50; // bigstencil_05
    case 0xE1C4584CC8614761ull: return 50; // popup_02
    case 0xE275BC77529E30B5ull: return 50; // navigator_largest_00
    case 0xE5C9EB2AD05F6C9Aull: return 50; // navigator_largest_03s
    case 0xE99496CC39F0ED66ull: return 50; // smallspace_05s
    case 0xEA4CA25EDED9C7C1ull: return 50; // crystalclear_01s
    case 0xEA91828771D94C99ull: return 50; // arial12_01s
    case 0xEAEA87F8B3E5F7A8ull: return 50; // navigator_small_01s
    case 0xEAEF2D53F816AB73ull: return 50; // popupmedium_03
    case 0xEB67156F922AF534ull: return 50; // navigator_med_03
    case 0xEC4A83B09392DEA7ull: return 50; // bigstencil_08
    case 0xEFED37CAD01036F7ull: return 50; // chat_01s, keyboard_01s
    case 0xF2A122C310391E49ull: return 50; // stencil_02s
    case 0xF3ADA434A40CFE92ull: return 50; // miniskip_00
    case 0xF4019F28A03240FAull: return 50; // popupmedium_02s
    case 0xF5420A87DB4782E1ull: return 50; // navigator_large_00
    case 0xF548F470D0384EFFull: return 50; // serpsansicg_08
    case 0xF61FD54E993DCEB4ull: return 50; // popup_01
    case 0xF63CC973FB3617EEull: return 50; // miniskip_01
    case 0xF723750DCDF7B2D2ull: return 50; // smallspace_02
    case 0xF75433B7279FD709ull: return 50; // navigator_small_01
    case 0xF7C3879733FF23DEull: return 50; // digital_00
    case 0xF80D64DCFC270AFAull: return 50; // bigstencil_05s
    case 0xF8B02174B562444Full: return 50; // bigstencil_00
    case 0xFC551CD67C6C0BC0ull: return 50; // popupmedium_00
    case 0xFDCE95071A1275D2ull: return 50; // stencil_00s
    case 0xFEBE60320FDCFEA1ull: return 50; // popup_03s
    case 0xFF52FAB50C0B6221ull: return 50; // crystalclear2_01
    default: return 0;
    }
}

} // namespace gpu::mc3pc
