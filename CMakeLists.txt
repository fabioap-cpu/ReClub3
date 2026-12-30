# Midnight Club 3 DUB Edition Remix (original Xbox), statically recompiled

cmake_minimum_required(VERSION 3.25)
project(MidnightClub3 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# the SDK: sdk/ here, two folders up inside the SDK's templates, a checkout beside this repository, else downloaded
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/sdk/cmake/XbeRecomp.cmake)
    set(SDK ${CMAKE_CURRENT_SOURCE_DIR}/sdk)
elseif(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/../../cmake/XbeRecomp.cmake)
    set(SDK ${CMAKE_CURRENT_SOURCE_DIR}/../..)
elseif(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/../XboxXBE-Recomp/cmake/XbeRecomp.cmake)
    set(SDK ${CMAKE_CURRENT_SOURCE_DIR}/../XboxXBE-Recomp)
else()
    include(FetchContent)
    FetchContent_Declare(xbe_sdk GIT_REPOSITORY https://github.com/TGP482/XboxXBE-Recomp.git GIT_TAG main)
    FetchContent_MakeAvailable(xbe_sdk)
    set(SDK ${xbe_sdk_SOURCE_DIR})
endif()
include(${SDK}/cmake/XbeRecomp.cmake)

file(GLOB XBE_HOST_SOURCES CONFIGURE_DEPENDS src/*/*.cpp)
list(FILTER XBE_HOST_SOURCES EXCLUDE REGEX "/src/game/")

# partitions as xbe_symbols wrote them into config/game.toml
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS config/game.toml)
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/config/game.toml)
    file(STRINGS config/game.toml GAME_PARTITIONS REGEX "^partitions *=")
    string(REGEX MATCH "[0-9]+" GAME_PARTITIONS "${GAME_PARTITIONS}")
endif()
# no config yet: build.bat writes it with xbe_symbols, the change reconfigures
if(NOT GAME_PARTITIONS)
    set(GAME_PARTITIONS 8)
endif()

# target name = GAME_EXE in build.bat, xbe = GAME_XBE
add_xbe_image(MidnightClub3 default.xbe game.toml ${GAME_PARTITIONS} game)

target_compile_definitions(MidnightClub3 PRIVATE MC3_DRAW_PACKETS=1)
target_sources(MidnightClub3 PRIVATE "${SDK}/runtime/gpu/mc3/NativeDraw.cpp")
option(MC3_NATIVE_SHADERS "Compile the MC3 Direct3D 12 shader library" ON)
if(MC3_NATIVE_SHADERS)
    set(mc3_gpu "${SDK}/runtime/gpu/mc3")
    option(MC3_REBUILD_SHADERS "Regenerate embedded shaders from edited HLSL using Python" OFF)
    if(MC3_REBUILD_SHADERS)
        find_package(Python3 REQUIRED COMPONENTS Interpreter)
        file(GLOB_RECURSE mc3_programs CONFIGURE_DEPENDS
            "${mc3_gpu}/shaders/*.hlsl" "${mc3_gpu}/shaders/*.hlsli" "${mc3_gpu}/shaders/*.tsv"
            "${mc3_gpu}/shaders/*.py" "${mc3_gpu}/shaders/*.json")
        set(mc3_shader_dir "${CMAKE_CURRENT_BINARY_DIR}/native-shaders")
        set(mc3_shader_table "${mc3_shader_dir}/mc3_native_shaders.inc")
        set(mc3_lighting_table "${mc3_shader_dir}/mc3_lighting.inc")
        add_custom_command(OUTPUT "${mc3_shader_table}" "${mc3_lighting_table}"
            COMMAND ${CMAKE_COMMAND} -E make_directory "${mc3_shader_dir}"
            COMMAND Python3::Interpreter -B -X utf8 "${mc3_gpu}/shaders/build.py" --output "${mc3_shader_table}"
            COMMAND Python3::Interpreter -B -X utf8 "${mc3_gpu}/shaders/lighting.py" --output "${mc3_lighting_table}"
            DEPENDS ${mc3_programs}
            VERBATIM COMMENT "Compiling Midnight Club 3 native shader library")
    else()
        set(mc3_shader_dir "${mc3_gpu}/precompiled")
        set(mc3_shader_table "${mc3_shader_dir}/mc3_native_shaders.inc")
        set(mc3_lighting_table "${mc3_shader_dir}/mc3_lighting.inc")
    endif()
    target_sources(MidnightClub3 PRIVATE "${mc3_gpu}/NativeShaders.cpp" "${mc3_shader_table}" "${mc3_lighting_table}")
    target_include_directories(MidnightClub3 PRIVATE "${mc3_shader_dir}")
    target_compile_definitions(MidnightClub3 PRIVATE MC3_NATIVE_SHADERS=1)
endif()


set_property(TARGET MidnightClub3_code APPEND PROPERTY LINK_DEPENDS "$<TARGET_FILE:MidnightClub3>")
