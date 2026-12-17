#include "app/mc3.h"
#include "app/app.h"
namespace mc3 { void Pad(int,input::Pad&); }

// what the runtime asks of the game; strings must be set, hooks may stay null
const app::GameInfo app::kGame = {
    .title = L"Midnight Club 3: DUB Edition Remix",               // window and splash
    .short_title = L"MidnightClub3",               // message boxes
    .name = L"MidnightClub3",                      // window classes, crash dumps, handover event
    .log = "mc3",                        // log file prefix
    .settings = "settings.toml",          // settings file beside the exe
    .splash = L"splash",                  // optional splash.png or splash.bmp beside the exe
    .missing = L"Put the game in the assets folder: its disc image (.iso), or default.xbe with its folders beside it.",
    .images = {{"default.xbe", "MidnightClub3"}},  // each recompiled xbe and its exe, for title launches
    .options = {
        {"mc3_cruise_police", nullptr, &mc3::cruisePolice},
        {"mc3_distance", nullptr, &mc3::distance},

        {"mc3_engine_fire", nullptr, &mc3::engineFire},
        {"mc3_difficulty", nullptr, &mc3::aiDifficulty},
        {"mc3_shader_cache", nullptr, &mc3::shaderCache},
        {"mc3_fov_bias", nullptr, &mc3::fov},
        {"mc3_speed_fov", nullptr, &mc3::speedFov},
        {"mc3_wheel", nullptr, &mc3::wheel},
        {"mc3_no_arcade", nullptr, &mc3::noArcade},
        {"mc3_no_damage", nullptr, &mc3::noDamage},
        {"mc3_variable", nullptr, &mc3::variable},
        {"mc3_texture", nullptr, &mc3::texture},
        {"mc3_reflection", nullptr, &mc3::reflection},
        {"mc3_aa", nullptr, &mc3::aa},
        {"mc3_blur", nullptr, &mc3::blur},
        {"mc3_streak", nullptr, &mc3::streak}},                        // game settings kept in the settings file
    .load = nullptr,                      // reads more from the settings file's toml::table
    .save = nullptr,                      // writes more into it
    .init = nullptr,                      // after the settings load, before the window and boot
    .loaded = nullptr,                    // image in memory, before its entry point runs
    .window = nullptr,                    // the game window is up
    .message = nullptr,                   // window messages first; true takes one
    .ui = nullptr,                        // ImGui drawing each frame
    .pad = mc3::Pad,                       // changes a polled pad
    .rumble = nullptr,                    // changes a rumble before it is set
};


