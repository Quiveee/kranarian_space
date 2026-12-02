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
target_link_libraries(solar_system PRIVATE SDL2::SDL2 SDL2_ttf::SDL2_ttf Threads::Threads)

if(UNIX AND NOT APPLE)
    target_link_libraries(solar_system PRIVATE pthread ${CMAKE_DL_LIBS} m)
elseif(WIN32)
    target_link_libraries(solar_system PRIVATE winmm ole32)
elseif(APPLE)
    target_link_libraries(solar_system PRIVATE
        "-framework CoreAudio" "-framework AudioToolbox" "-framework CoreFoundation")
endif()

target_compile_definitions(solar_system PRIVATE SDL_MAIN_HANDLED)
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
