cmake_minimum_required(VERSION 3.25)
project(KinetiqoWindowsToolchainProbe LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT WIN32 OR NOT CMAKE_CROSSCOMPILING)
    message(FATAL_ERROR "Probe must run with WIN32=TRUE and CMAKE_CROSSCOMPILING=TRUE")
endif()
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "Expected 64-bit pointer size, got ${CMAKE_SIZEOF_VOID_P}")
endif()

# M1 raw C++20 / CRT / Windows SDK / RC probe
add_executable(raw-probe WIN32
    raw_probe.cpp
    raw_probe.rc
)
target_link_libraries(raw-probe PRIVATE bcrypt winmm user32)

# M2 Qt6 host-tool (moc/rcc/qsb) + target Windows Qt/QRhi probe
find_package(Qt6 6.12 REQUIRED COMPONENTS Widgets GuiPrivate ShaderTools Sql Xml Bluetooth Network TextToSpeech Multimedia)
qt_standard_project_setup()

add_executable(qt-probe WIN32
    qt_probe.cpp
    raw_probe.rc
)
qt_add_shaders(qt-probe "win_probe_shaders"
    PREFIX "/shaders"
    GLSL "300 es,330,440"
    HLSL 50
    MSL 12
    FILES
        probe.vert
        probe.frag
)
target_link_libraries(qt-probe PRIVATE
    Qt6::Widgets
    Qt6::GuiPrivate
    Qt6::Sql
    Qt6::Xml
    Qt6::Bluetooth
    Qt6::Network
    Qt6::TextToSpeech
    Qt6::Multimedia
    bcrypt
    winmm
)
