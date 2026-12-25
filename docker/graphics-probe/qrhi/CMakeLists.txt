cmake_minimum_required(VERSION 3.25)
project(KinetiqoQrhiProbe LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 6.12 REQUIRED COMPONENTS Widgets GuiPrivate ShaderTools)
qt_standard_project_setup()

add_executable(qrhi-probe main.cpp)
qt_add_shaders(qrhi-probe "probe_shaders"
    PREFIX "/shaders"
    GLSL "300 es,330,440"
    HLSL 50
    MSL 12
    FILES
        probe.vert
        probe.frag
)
target_link_libraries(qrhi-probe PRIVATE Qt6::Widgets Qt6::GuiPrivate)
