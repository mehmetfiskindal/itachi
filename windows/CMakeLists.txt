cmake_minimum_required(VERSION 3.20)
project(LiveWindows LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(live_common STATIC
    live_common.hpp
    live_common.cpp
)

target_compile_definitions(live_common PUBLIC
    UNICODE
    _UNICODE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    WINVER=0x0A00
    _WIN32_WINNT=0x0A00
)

if (MINGW)
    target_compile_options(live_common PUBLIC -Wall -Wextra -Wno-missing-field-initializers)
elseif (MSVC)
    target_compile_options(live_common PUBLIC /W4 /utf-8)
endif()

target_link_libraries(live_common PUBLIC
    d3d11
    dxgi
    mfplat
    mf
    mfuuid
    ole32
    oleaut32
    runtimeobject
    uuid
    shell32
    user32
    gdi32
    advapi32
)

function(configure_live_target target_name is_gui)
    target_link_libraries(${target_name} PRIVATE live_common)
    if (MINGW)
        target_link_options(${target_name} PRIVATE
            -municode
            -static
            -s
        )
        if (${is_gui})
            target_link_options(${target_name} PRIVATE -mwindows)
        endif()
    elseif (MSVC)
        if (${is_gui})
            set_target_properties(${target_name} PROPERTIES WIN32_EXECUTABLE TRUE)
        endif()
    endif()
endfunction()

# 1. Standalone HUD App (LiveApp.exe)
add_executable(LiveApp WIN32 live_app.cpp)
configure_live_target(LiveApp TRUE)
target_link_libraries(LiveApp PRIVATE d2d1 dwrite dwmapi)

# 2. Persistent Live Wallpaper (LiveWallpaper.exe)
add_executable(LiveWallpaper WIN32 live_wallpaper.cpp)
configure_live_target(LiveWallpaper TRUE)
target_link_libraries(LiveWallpaper PRIVATE wtsapi32)

# 3. Native Windows Screen Saver (Live.scr)
add_executable(LiveSaver WIN32 live_saver.cpp)
configure_live_target(LiveSaver TRUE)
set_target_properties(LiveSaver PROPERTIES
    OUTPUT_NAME "Live"
    SUFFIX ".scr"
)

# 4. Static Fallback Wallpaper & Lock Screen Extractor (LiveStill.exe)
add_executable(LiveStill live_still.cpp)
configure_live_target(LiveStill FALSE)
target_link_libraries(LiveStill PRIVATE mfreadwrite windowscodecs)

# 5. Native User-Level System Installer / Uninstaller (LiveSetup.exe - zero PowerShell needed)
add_executable(LiveSetup WIN32 live_setup.cpp)
configure_live_target(LiveSetup TRUE)
