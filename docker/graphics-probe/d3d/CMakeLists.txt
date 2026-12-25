cmake_minimum_required(VERSION 3.25)
project(KinetiqoD3dProbe LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(d3d11-probe WIN32 d3d11_probe.cpp)
target_link_libraries(d3d11-probe PRIVATE d3d11 dxgi user32)

add_executable(d3d12-probe WIN32 d3d12_probe.cpp)
target_link_libraries(d3d12-probe PRIVATE d3d12 dxgi user32)
