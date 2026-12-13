cmake_minimum_required(VERSION 3.20)
project(WinterOverlay LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(WinterOverlay WIN32
    src/main.cpp
    src/config.cpp
    src/tray.cpp
    src/settings_window.cpp
    src/settings_preview.cpp
    src/settings_presets.cpp
    src/settings_input.cpp
    src/overlay_window.cpp
    src/window_tracker.cpp
    src/scene.cpp
    src/renderer.cpp
    src/frost_pattern.cpp
    src/sound.cpp
    resources/app.rc
    resources/app.manifest
)

set(SFX_ASSETS
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/sounds/icicle_snap_1.wav"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/sounds/icicle_snap_2.wav"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/sounds/icicle_snap_3.wav"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/sounds/icicle_shatter_1.wav"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/sounds/icicle_shatter_2.wav"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/sounds/icicle_shatter_3.wav"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/sounds/snow_brush_1.wav"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/sounds/snow_brush_2.wav"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/sounds/snow_brush_3.wav"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/sounds/firework_burst_1.wav"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/sounds/firework_burst_2.wav"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/sounds/firework_burst_3.wav"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/sounds/snow_burst_1.wav"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/sounds/snow_burst_2.wav"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/sounds/snow_burst_3.wav"
)
set_source_files_properties(resources/app.rc PROPERTIES OBJECT_DEPENDS "${SFX_ASSETS}")
# The HLSL source is embedded in renderer.cpp. Localized MSVC /showIncludes
# output can leave Ninja without header dependencies on incremental builds.
set_property(SOURCE src/renderer.cpp APPEND PROPERTY OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/shaders.h")
set_property(SOURCE src/main.cpp src/settings_window.cpp src/renderer.cpp src/frost_pattern.cpp
    APPEND PROPERTY OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/renderer.h")

set_property(SOURCE src/main.cpp src/settings_window.cpp src/settings_preview.cpp src/settings_presets.cpp src/settings_input.cpp
    APPEND PROPERTY OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/settings_window.h")
set_property(SOURCE src/main.cpp src/config.cpp src/settings_window.cpp src/settings_preview.cpp src/settings_presets.cpp
    src/settings_input.cpp src/tray.cpp src/scene.cpp src/renderer.cpp src/frost_pattern.cpp
    APPEND PROPERTY OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/config.h")

target_include_directories(WinterOverlay PRIVATE src)

target_compile_definitions(WinterOverlay PRIVATE
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
)

if(MSVC)
    set_property(TARGET WinterOverlay PROPERTY
        MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
    )
    target_compile_options(WinterOverlay PRIVATE
        /W4
        /permissive-
        /utf-8
        $<$<CONFIG:Release>:/O2 /GL /Gy /Gw>
    )
    target_link_options(WinterOverlay PRIVATE
        $<$<CONFIG:Release>:/LTCG /OPT:REF /OPT:ICF>
    )
endif()

target_link_libraries(WinterOverlay PRIVATE
    d3d11
    d2d1
    dwrite
    dxgi
    dcomp
    d3dcompiler
    dwmapi
    shell32
    user32
    gdi32
    advapi32
    shlwapi
    ole32
    oleaut32
    uuid
    winmm
)
