cmake_minimum_required(VERSION 3.21)
if(DEFINED KINETIQO_TRAINER_VERSION AND NOT KINETIQO_TRAINER_VERSION STREQUAL "")
    set(_trainer_version "${KINETIQO_TRAINER_VERSION}")
else()
    file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/version.txt" _trainer_base_version LIMIT_COUNT 1)
    if(NOT _trainer_base_version MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+$")
        message(FATAL_ERROR "version.txt must contain MAJOR.MINOR.PATCH")
    endif()
    set(_trainer_version "${_trainer_base_version}")
endif()
project(KinetiqoTrainer VERSION ${_trainer_version} LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
find_package(Qt6 6.4 REQUIRED COMPONENTS Widgets Sql Xml Bluetooth)
qt_standard_project_setup()
qt_add_executable(kinetiqo-trainer
    src/main.cpp
    resources.qrc
    src/mainwindow.cpp src/mainwindow.h
    src/workout.h
    src/workoutrepository.cpp src/workoutrepository.h
    src/zwoimporter.cpp src/zwoimporter.h
    src/workoutengine.cpp src/workoutengine.h
    src/sensormanager.cpp src/sensormanager.h
)
target_link_libraries(kinetiqo-trainer PRIVATE Qt6::Widgets Qt6::Sql Qt6::Xml Qt6::Bluetooth)
target_compile_definitions(kinetiqo-trainer PRIVATE KINETIQO_TRAINER_VERSION="${PROJECT_VERSION}")
install(TARGETS kinetiqo-trainer RUNTIME DESTINATION bin)
