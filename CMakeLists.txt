cmake_minimum_required(VERSION 3.21)
project(KinetiqoTrainer VERSION 0.2.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
find_package(Qt6 6.4 REQUIRED COMPONENTS Widgets Sql Xml)
qt_standard_project_setup()
qt_add_executable(kinetiqo-trainer
    src/main.cpp
    src/mainwindow.cpp src/mainwindow.h
    src/workout.h
    src/workoutrepository.cpp src/workoutrepository.h
    src/zwoimporter.cpp src/zwoimporter.h
    src/workoutengine.cpp src/workoutengine.h
)
target_link_libraries(kinetiqo-trainer PRIVATE Qt6::Widgets Qt6::Sql Qt6::Xml)
target_compile_definitions(kinetiqo-trainer PRIVATE KINETIQO_TRAINER_VERSION="${PROJECT_VERSION}")
install(TARGETS kinetiqo-trainer RUNTIME DESTINATION bin)
