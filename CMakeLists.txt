cmake_minimum_required(VERSION 3.16)
project(PortableSolarSystem LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

foreach(required_header stb_image.h tiny_obj_loader.h miniaudio.h)
    if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/${required_header}")
        message(FATAL_ERROR
            "Missing third_party/${required_header}. Run: bash third_party/download_deps.sh")
    endif()
endforeach()

find_package(SDL2 2.0.18 CONFIG REQUIRED)
find_package(SDL2_image CONFIG REQUIRED)
find_package(SDL2_ttf CONFIG REQUIRED)
find_package(Threads REQUIRED)

add_executable(solar_system
    src/main.cpp
    src/game_state.cpp
    src/settings.cpp
    src/upgrades.cpp
    src/platform.cpp
    src/world.cpp
    src/render_assets.cpp
    src/render_scene.cpp
    src/model_render.cpp
    src/mod_assets.cpp
    src/mod_manager.cpp
    src/navigation.cpp
    src/navigation_worker.cpp
    src/pathfinding.cpp
    src/combat.cpp
    src/effects.cpp
    src/ui.cpp
    src/audio.cpp
    src/save.cpp
    src/diagnostics.cpp
    third_party/libs_impl.cpp
    include/solar_system/system_generator.h
    src/system_generator.cpp
    include/solar_system/navigation_worker.h
)

target_include_directories(solar_system PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party
)

# SDL2main must precede SDL2 on Windows so its WinMain entry point is pulled
# from the static import library. SDL_MAIN_HANDLED is only used on platforms
# that do not use SDL's Windows entry-point shim.
if(WIN32)
    if(NOT TARGET SDL2::SDL2main)
        message(FATAL_ERROR
            "SDL2::SDL2main was not provided by the SDL2 package. Install the SDL2 main library.")
    endif()

    target_compile_definitions(solar_system PRIVATE
        NOMINMAX
        WIN32_LEAN_AND_MEAN
        _USE_MATH_DEFINES
    )

    target_link_libraries(solar_system PRIVATE
        SDL2::SDL2main
        SDL2::SDL2
        SDL2_image::SDL2_image
        SDL2_ttf::SDL2_ttf
        Threads::Threads
        winmm
        imm32
        version
        setupapi
        hid
        cfgmgr32
        ole32
        oleaut32
        uuid
        shell32
        user32
        gdi32
        advapi32
    )
else()
    target_compile_definitions(solar_system PRIVATE SDL_MAIN_HANDLED)

    target_link_libraries(solar_system PRIVATE
        SDL2::SDL2
        SDL2_image::SDL2_image
        SDL2_ttf::SDL2_ttf
        Threads::Threads
    )
endif()

if(UNIX AND NOT APPLE)
    target_link_libraries(solar_system PRIVATE pthread ${CMAKE_DL_LIBS} m)
elseif(APPLE)
    target_link_libraries(solar_system PRIVATE
        "-framework CoreAudio" "-framework AudioToolbox" "-framework CoreFoundation")
endif()

file(COPY ${CMAKE_CURRENT_SOURCE_DIR}/assets DESTINATION ${CMAKE_CURRENT_BINARY_DIR})
file(COPY ${CMAKE_CURRENT_SOURCE_DIR}/mods DESTINATION ${CMAKE_CURRENT_BINARY_DIR})
add_custom_command(TARGET solar_system POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${CMAKE_CURRENT_SOURCE_DIR}/mods $<TARGET_FILE_DIR:solar_system>/mods
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${CMAKE_CURRENT_SOURCE_DIR}/assets $<TARGET_FILE_DIR:solar_system>/assets)

if(MSVC)
    target_compile_options(solar_system PRIVATE /W4)
else()
    target_compile_options(solar_system PRIVATE -Wall -Wextra -Wpedantic)
endif()
