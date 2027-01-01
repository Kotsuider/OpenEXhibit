cmake_minimum_required(VERSION 3.16)
project(OpenEXhibit CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(OPENEXHIBIT_STATIC_WINDOWS "Link third-party Windows dependencies statically (MinGW)" OFF)
if(OPENEXHIBIT_STATIC_WINDOWS AND NOT MINGW)
    message(FATAL_ERROR "OPENEXHIBIT_STATIC_WINDOWS requires a MinGW toolchain")
endif()

if (ANDROID)
    include(cmake/android_deps.cmake)
    include_directories(include)
elseif (UNIX)
    set(THREADS_PREFER_PTHREAD_FLAG ON)
    find_package(Threads REQUIRED)
    find_package(Iconv REQUIRED)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(SDL2_PC REQUIRED IMPORTED_TARGET sdl2>=2.0.18)
    pkg_check_modules(SDL2_TTF_PC REQUIRED IMPORTED_TARGET SDL2_ttf>=2.20.0)
    pkg_check_modules(SDL2_MIXER_PC REQUIRED IMPORTED_TARGET SDL2_mixer)
    include_directories(include)
elseif (MINGW AND OPENEXHIBIT_STATIC_WINDOWS)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(WIN_STATIC REQUIRED SDL2_ttf SDL2_mixer)
    include_directories(include ${WIN_STATIC_STATIC_INCLUDE_DIRS})
elseif (WIN32)
    find_package(SDL2 CONFIG REQUIRED)
    find_package(SDL2_ttf CONFIG REQUIRED)
    find_package(SDL2_mixer CONFIG REQUIRED)
    include_directories(include)
else()
    message(FATAL_ERROR "Unsupported platform")
endif()

set(OPENEXHIBIT_SOURCES
    src/main.cpp
    src/engine.cpp
    src/game_state.cpp
    src/ui_layer_manager.cpp
    src/ui_async_sequence.cpp
    src/ui_fade_groups.cpp
    src/quick_scene_state.cpp
    src/script_vm_quick_scene.cpp
    src/script_vm.cpp
    src/script_vm_opcodes_control.cpp
    src/script_vm_opcodes_text.cpp
    src/script_vm_opcodes_system.cpp
    src/script_vm_opcodes_characters.cpp
    src/script_vm_opcodes_audio.cpp
    src/script_vm_opcodes_graphics.cpp
    src/script_vm_delta_surfaces.cpp
    src/script_vm_layer_draw.cpp
    src/script_vm_draw_zoom.cpp
    src/script_vm_background_draw.cpp
    src/script_vm_weather.cpp
    src/script_vm_scene_effects.cpp
    src/script_vm_opcodes_gui.cpp
    src/script_vm_opcodes_video.cpp
    src/script_vm_opcodes_animation.cpp
    src/script_vm_render.cpp
    src/script_vm_input.cpp
    src/script_vm_resources.cpp
    src/script_vm_quick_save.cpp
    src/script_vm_effects.cpp
    src/script_vm_modals.cpp
    src/rld_script.cpp
    src/image_operations.cpp
    src/gyu_loader.cpp
    src/character_manager.cpp
    src/character_enter.cpp
    src/delta_animation.cpp
    src/handycam.cpp
    src/script_vm_handycam.cpp
    src/script_vm_gallery.cpp
    src/camera.cpp
    src/audio_manager.cpp
    src/config_modal.cpp
    src/save_load_menu.cpp
    src/original_save_metadata.cpp
    src/original_save_snapshot.cpp
    src/save_storage.cpp
    src/script_vm_saves.cpp
    src/enhanced_save.cpp
    src/textbox_paging.cpp
    src/textbox_ui.cpp
    src/video_player.cpp
    src/project_paths.cpp
    src/engine_config.cpp
    src/font_resolver.cpp
)

if (ANDROID)
    add_library(OpenEXhibit SHARED ${OPENEXHIBIT_SOURCES} src/android_platform.cpp)
    set_target_properties(OpenEXhibit PROPERTIES OUTPUT_NAME main)
    target_link_libraries(OpenEXhibit PRIVATE SDL2::SDL2 SDL2_ttf::SDL2_ttf SDL2_mixer::SDL2_mixer log android)
    target_link_options(OpenEXhibit PRIVATE "-Wl,-z,max-page-size=16384")
    return()
endif()
add_executable(OpenEXhibit ${OPENEXHIBIT_SOURCES})

if (UNIX)
    target_link_libraries(OpenEXhibit PRIVATE Threads::Threads Iconv::Iconv PkgConfig::SDL2_PC PkgConfig::SDL2_TTF_PC PkgConfig::SDL2_MIXER_PC)
elseif (MINGW AND OPENEXHIBIT_STATIC_WINDOWS)
    target_link_directories(OpenEXhibit PRIVATE ${WIN_STATIC_STATIC_LIBRARY_DIRS})
    target_compile_options(OpenEXhibit PRIVATE ${WIN_STATIC_STATIC_CFLAGS_OTHER})
    target_link_options(OpenEXhibit PRIVATE -static -static-libgcc -static-libstdc++)
    # Preserve pkg-config ordering and repeated libraries for static dependencies.
    target_link_libraries(OpenEXhibit PRIVATE ${WIN_STATIC_STATIC_LDFLAGS})
elseif (WIN32)
    target_link_libraries(OpenEXhibit PRIVATE SDL2::SDL2main SDL2::SDL2 SDL2_ttf::SDL2_ttf SDL2_mixer::SDL2_mixer)
endif()

option(OPENEXHIBIT_DEBUG_BRIDGE "Build the optional Windows inspection pipe" OFF)
if(OPENEXHIBIT_DEBUG_BRIDGE)
    if(NOT WIN32)
        message(FATAL_ERROR "Debug bridge requires Windows named pipes")
    endif()
    find_package(jsoncpp CONFIG REQUIRED)
    target_sources(OpenEXhibit PRIVATE src/debug_bridge.cpp)
    target_compile_definitions(OpenEXhibit PRIVATE OPENEXHIBIT_DEBUG_BRIDGE)
    target_link_libraries(OpenEXhibit PRIVATE jsoncpp_static advapi32)
endif()

if (WIN32)
    set_target_properties(OpenEXhibit PROPERTIES WIN32_EXECUTABLE TRUE)
endif()
if (MSVC)
    target_compile_options(OpenEXhibit PRIVATE /utf-8 /W3)
endif()

option(OPENEXHIBIT_BUILD_TOOLS "Build the GYU image dump utility" OFF)
if(OPENEXHIBIT_BUILD_TOOLS)
    add_executable(dump_gyu tools/dump_gyu.cpp src/gyu_loader.cpp src/engine_config.cpp src/project_paths.cpp)
    if (UNIX)
        target_link_libraries(dump_gyu PRIVATE PkgConfig::SDL2_PC)
    elseif (MINGW AND OPENEXHIBIT_STATIC_WINDOWS)
        target_link_directories(dump_gyu PRIVATE ${WIN_STATIC_STATIC_LIBRARY_DIRS})
        target_link_options(dump_gyu PRIVATE -static)
        target_link_libraries(dump_gyu PRIVATE ${WIN_STATIC_STATIC_LDFLAGS})
    elseif (WIN32)
        target_link_libraries(dump_gyu PRIVATE SDL2::SDL2main SDL2::SDL2)
    endif()

    if (MSVC)
        target_compile_options(dump_gyu PRIVATE /utf-8 /W3)
        set_target_properties(dump_gyu PROPERTIES LINK_FLAGS "/SUBSYSTEM:CONSOLE")
    endif()

endif()

option(OPENEXHIBIT_SAILFISH "Build SailfishOS fullscreen/touch application" OFF)
if(OPENEXHIBIT_SAILFISH)
    target_sources(OpenEXhibit PRIVATE src/sailfish_presentation.cpp)
    target_compile_definitions(OpenEXhibit PRIVATE OPENEXHIBIT_SAILFISH=1)
    install(TARGETS OpenEXhibit RUNTIME DESTINATION bin)
    install(PROGRAMS packaging/sailfish/openexhibit-sailfish DESTINATION bin)
    install(FILES packaging/sailfish/openexhibit.desktop DESTINATION share/applications)
    install(FILES packaging/sailfish/openexhibit.svg DESTINATION share/icons/hicolor/scalable/apps)
    foreach(icon_size 86 108 128 172)
        install(FILES packaging/sailfish/icons/${icon_size}x${icon_size}/openexhibit.png
            DESTINATION share/icons/hicolor/${icon_size}x${icon_size}/apps)
    endforeach()
endif()
