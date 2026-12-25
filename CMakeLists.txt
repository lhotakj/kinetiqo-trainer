cmake_minimum_required(VERSION 3.25)
if(DEFINED KINETIQO_TRAINER_VERSION AND NOT KINETIQO_TRAINER_VERSION STREQUAL "")
    set(_trainer_version "${KINETIQO_TRAINER_VERSION}")
else()
    file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/version_app.txt" _trainer_base_version LIMIT_COUNT 1)
    if(NOT _trainer_base_version MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+$")
        message(FATAL_ERROR "version_app.txt must contain MAJOR.MINOR.PATCH")
    endif()
    set(_trainer_version "${_trainer_base_version}")
endif()
# CMake's project VERSION field accepts numeric components only. Keep the full
# Cmdiqo-style development version for the application while using a numeric
# fallback for CMake's own version metadata.
set(_cmake_project_version "${_trainer_version}")
if(_trainer_version MATCHES "^([0-9]+)\\.([0-9]+)\\.devel\\+[0-9A-Fa-f]+$")
    set(_cmake_project_version "${CMAKE_MATCH_1}.${CMAKE_MATCH_2}.0")
endif()
project(KinetiqoTrainer VERSION ${_cmake_project_version} LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT WIN32 AND ANDROID)
    if(NOT KINETIQO_ANDROID_OPENSSL_ROOT AND DEFINED ENV{KINETIQO_ANDROID_OPENSSL_ROOT})
        set(KINETIQO_ANDROID_OPENSSL_ROOT "$ENV{KINETIQO_ANDROID_OPENSSL_ROOT}")
    endif()
    if(NOT KINETIQO_ANDROID_OPENSSL_ROOT)
        message(FATAL_ERROR
            "Android builds require KINETIQO_ANDROID_OPENSSL_ROOT to point to the ABI-specific OpenSSL builds.")
    endif()
    if(CMAKE_ANDROID_ARCH_ABI)
        set(_kinetiqo_android_abi "${CMAKE_ANDROID_ARCH_ABI}")
    elseif(ANDROID_ABI)
        set(_kinetiqo_android_abi "${ANDROID_ABI}")
    else()
        message(FATAL_ERROR "Could not determine Android ABI for the OpenSSL crypto library.")
    endif()
    set(_kinetiqo_android_openssl "${KINETIQO_ANDROID_OPENSSL_ROOT}/${_kinetiqo_android_abi}")
    foreach(_openssl_path IN ITEMS
            "${_kinetiqo_android_openssl}/include/openssl/evp.h"
            "${_kinetiqo_android_openssl}/lib/libcrypto.a"
            "${_kinetiqo_android_openssl}/lib/libssl.a")
        if(NOT EXISTS "${_openssl_path}")
            message(FATAL_ERROR "Android OpenSSL file is missing: ${_openssl_path}")
        endif()
    endforeach()
    set(OPENSSL_ROOT_DIR "${_kinetiqo_android_openssl}")
    set(OPENSSL_USE_STATIC_LIBS TRUE)
    set(OPENSSL_INCLUDE_DIR "${_kinetiqo_android_openssl}/include" CACHE PATH
        "Android OpenSSL include directory" FORCE)
    set(OPENSSL_CRYPTO_LIBRARY "${_kinetiqo_android_openssl}/lib/libcrypto.a" CACHE FILEPATH
        "Android OpenSSL crypto library" FORCE)
    set(OPENSSL_SSL_LIBRARY "${_kinetiqo_android_openssl}/lib/libssl.a" CACHE FILEPATH
        "Android OpenSSL SSL library" FORCE)
endif()
find_package(Qt6 6.12 REQUIRED COMPONENTS Widgets GuiPrivate ShaderTools Sql Xml Bluetooth Network TextToSpeech)
if(NOT WIN32)
    find_package(OpenSSL REQUIRED COMPONENTS Crypto)
endif()

# A pinned, static LibTIFF + zlib pair keeps GeoTIFF decoding available on
# Linux, Windows cross-builds and every Android ABI without relying on host
# packages or runtime DLL deployment.
include(FetchContent)
set(BUILD_SHARED_LIBS OFF)
set(ZLIB_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
FetchContent_Declare(kinetiqo_zlib
    GIT_REPOSITORY https://github.com/madler/zlib.git
    GIT_TAG v1.3.1
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(kinetiqo_zlib)
if(NOT TARGET ZLIB::ZLIB)
    add_library(ZLIB::ZLIB ALIAS zlibstatic)
endif()
set(ZLIB_INCLUDE_DIR "${kinetiqo_zlib_SOURCE_DIR}" CACHE PATH "Bundled zlib headers" FORCE)
set(ZLIB_LIBRARY "zlibstatic" CACHE STRING "Bundled static zlib target" FORCE)
set(ZLIB_LIBRARY_RELEASE "zlibstatic" CACHE STRING "Bundled static zlib release target" FORCE)
set(ZLIB_LIBRARY_DEBUG "zlibstatic" CACHE STRING "Bundled static zlib debug target" FORCE)
set(ZLIB_USE_STATIC_LIBS ON CACHE BOOL "" FORCE)
set(tiff-tools OFF CACHE BOOL "" FORCE)
set(tiff-tests OFF CACHE BOOL "" FORCE)
set(tiff-contrib OFF CACHE BOOL "" FORCE)
set(tiff-docs OFF CACHE BOOL "" FORCE)
set(tiff-install OFF CACHE BOOL "" FORCE)
set(tiff-deprecated OFF CACHE BOOL "" FORCE)
set(zlib ON CACHE BOOL "" FORCE)
set(jpeg OFF CACHE BOOL "" FORCE)
set(jbig OFF CACHE BOOL "" FORCE)
set(lerc OFF CACHE BOOL "" FORCE)
set(lzma OFF CACHE BOOL "" FORCE)
set(zstd OFF CACHE BOOL "" FORCE)
set(webp OFF CACHE BOOL "" FORCE)
set(mdi OFF CACHE BOOL "" FORCE)
set(cxx OFF CACHE BOOL "" FORCE)
set(tiff-opengl OFF CACHE BOOL "" FORCE)
FetchContent_Declare(kinetiqo_libtiff
    GIT_REPOSITORY https://github.com/libsdl-org/libtiff.git
    GIT_TAG v4.7.0
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(kinetiqo_libtiff)
set_target_properties(zlibstatic tiff PROPERTIES POSITION_INDEPENDENT_CODE ON)

qt_standard_project_setup()
if(ANDROID)
    qt_policy(SET QTP0002 NEW)
    list(APPEND QT_ANDROID_MULTI_ABI_FORWARD_VARS KINETIQO_ANDROID_OPENSSL_ROOT)
    list(REMOVE_DUPLICATES QT_ANDROID_MULTI_ABI_FORWARD_VARS)
endif()
set(CMAKE_AUTORCC ON)
set_property(SOURCE workouts/starter.qrc PROPERTY AUTORCC_OPTIONS "--no-zstd")
set_property(SOURCE voice/coaching.qrc PROPERTY AUTORCC_OPTIONS "--no-zstd")
# 3D terrain subsystem: CPU rendering is the guaranteed cross-platform baseline.
qt_add_executable(kinetiqo-trainer MANUAL_FINALIZATION
    src/main.cpp
    resources.qrc
    voice/coaching.qrc
    workouts/starter.qrc
    src/mainwindow.cpp src/mainwindow.h
    src/tvnavigation.cpp src/tvnavigation.h
    src/debugconsole.cpp src/debugconsole.h
    src/loglevel.h
    src/workout.h
    src/route.h src/route.cpp
    src/gpximporter.h src/gpximporter.cpp
    src/routeanalyzer.h src/routeanalyzer.cpp
    src/routerepository.h src/routerepository.cpp
    src/routerideengine.h src/routerideengine.cpp
    src/routeprofilewidget.h src/routeprofilewidget.cpp
    src/terrain/elevationraster.h src/terrain/elevationraster.cpp
    src/terrain/copernicusglo30cogadapter.h src/terrain/copernicusglo30cogadapter.cpp
    src/terrain/copernicusglo30provider.h src/terrain/copernicusglo30provider.cpp
    src/terrain/copernicuscogobjecttransfer.h src/terrain/copernicuscogobjecttransfer.cpp
    src/terrain/geographicelevationmosaicbuilder.h src/terrain/geographicelevationmosaicbuilder.cpp
    src/terrain/osmfeaturedownloader.h src/terrain/osmfeaturedownloader.cpp
    src/terrain/osmscenebuilder.h src/terrain/osmscenebuilder.cpp
    src/terrain/terrainmesh.h src/terrain/terrainmesh.cpp
    src/terrain/terrainmeshchunker.h src/terrain/terrainmeshchunker.cpp
    src/terrain/terrainmeshchunkserializer.h src/terrain/terrainmeshchunkserializer.cpp
    src/terrain/terrainmeshserializer.h src/terrain/terrainmeshserializer.cpp
    src/terrain/softwarerenderer.h src/terrain/softwarerenderer.cpp
    src/terrain/terrainprovider.h src/terrain/terrainprovider.cpp
    src/terrain/terrariumprovider.h src/terrain/terrariumprovider.cpp
    src/terrain/terrainrenderworker.h src/terrain/terrainrenderworker.cpp
    src/terrain/terrainrenderbackend.h
    src/terrain/terrainmeshgpuconverter.h src/terrain/terrainmeshgpuconverter.cpp
    src/terrain/terrainoverlaywidget.h src/terrain/terrainoverlaywidget.cpp
    src/terrain/qrhiterrainviewwidget.h src/terrain/qrhiterrainviewwidget.cpp
    src/terrain/terrain3dviewwidget.h src/terrain/terrain3dviewwidget.cpp
    src/terrain/terrainmanifest.h src/terrain/terrainmanifest.cpp
    src/terrain/terraincoverageplanner.h src/terrain/terraincoverageplanner.cpp
    src/terrain/roadgeometrybuilder.h src/terrain/roadgeometrybuilder.cpp
    src/terrain/terrainscenebuilder.h src/terrain/terrainscenebuilder.cpp
    src/terrain/terraincameracontroller.h src/terrain/terraincameracontroller.cpp
    src/terrain/elevationmosaicbuilder.h src/terrain/elevationmosaicbuilder.cpp
    src/terrain/terrainassetcache.h src/terrain/terrainassetcache.cpp
    src/terrain/terrainrouteprocessor.h src/terrain/terrainrouteprocessor.cpp
    src/terrain/terrainpreparationqueue.h src/terrain/terrainpreparationqueue.cpp
    src/terrain/terrainpreparationservice.h src/terrain/terrainpreparationservice.cpp
    src/terrain/osmfeatureparser.h src/terrain/osmfeatureparser.cpp
    src/terrain/terraintiledownloadmanager.h src/terrain/terraintiledownloadmanager.cpp
    src/workoutrepository.cpp src/workoutrepository.h
    src/fitexporter.cpp src/fitexporter.h
    src/garminconnectuploader.cpp src/garminconnectuploader.h
    src/garminconnectauth.cpp src/garminconnectauth.h
    src/garminconnectclient.cpp src/garminconnectclient.h
    src/secretstore.cpp src/secretstore.h
    src/garminsecretstore.cpp src/garminsecretstore.h
    src/garmincredentialstore.cpp src/garmincredentialstore.h
    src/garminsyncservice.cpp src/garminsyncservice.h
    src/stravaconnectuploader.cpp src/stravaconnectuploader.h
    src/stravaconnectauth.cpp src/stravaconnectauth.h
    src/stravasyncservice.cpp src/stravasyncservice.h
    src/intervalsicuploader.cpp src/intervalsicuploader.h
    src/intervalsicusyncservice.cpp src/intervalsicusyncservice.h
    src/fitimporter.cpp src/fitimporter.h
    src/zwoimporter.cpp src/zwoimporter.h
    src/workoutengine.cpp src/workoutengine.h
    src/intervalanalysis.cpp src/intervalanalysis.h
    src/powermatch.cpp src/powermatch.h
    src/speechservice.cpp src/speechservice.h src/voicecoach.cpp src/voicecoach.h
    src/antplusprotocol.cpp src/antplusprotocol.h
    src/sensormanager.cpp src/sensormanager.h
)
if(ANDROID)
    target_sources(kinetiqo-trainer PRIVATE src/androidantusb.cpp src/androidantusb.h)
endif()
target_link_libraries(kinetiqo-trainer PRIVATE Qt6::Widgets Qt6::GuiPrivate Qt6::Sql Qt6::Xml Qt6::Bluetooth Qt6::Network Qt6::TextToSpeech TIFF::tiff)
qt_add_shaders(kinetiqo-trainer "terrain_shaders"
    PREFIX "/shaders"
    BASE "shaders/terrain"
    GLSL "300 es,330,440"
    HLSL 50
    MSL 12
    FILES
        shaders/terrain/sky_dome.vert
        shaders/terrain/sky_dome.frag
        shaders/terrain/terrain_basic.vert
        shaders/terrain/terrain_basic.frag
)
qt_import_plugins(kinetiqo-trainer EXCLUDE Qt6::QTextToSpeechMockPlugin)
if(WIN32)
    target_link_libraries(kinetiqo-trainer PRIVATE bcrypt)
else()
    target_link_libraries(kinetiqo-trainer PRIVATE OpenSSL::Crypto)
endif()
if(WIN32)
    target_link_libraries(kinetiqo-trainer PRIVATE winmm)
endif()
target_compile_definitions(kinetiqo-trainer PRIVATE KINETIQO_TRAINER_VERSION="${_trainer_version}")

if(ANDROID)
    # Phone and TV are separate installable packages, sharing the same C++ core.
    set(KINETIQO_ANDROID_FLAVOR "phone" CACHE STRING "Android package flavor: phone or tv")
    set_property(CACHE KINETIQO_ANDROID_FLAVOR PROPERTY STRINGS phone tv)
    set(KINETIQO_ANDROID_VERSION_CODE 1 CACHE STRING "Monotonically increasing Android versionCode")
    # Qt consumes these as target properties when generating AndroidManifest.xml.
    # Plain CMake variables silently leave the APK at Qt's default 1.0 / 1.
    set_target_properties(kinetiqo-trainer PROPERTIES
        QT_ANDROID_VERSION_CODE "${KINETIQO_ANDROID_VERSION_CODE}"
        QT_ANDROID_VERSION_NAME "${_trainer_version}"
    )
    set(KINETIQO_ANDROID_ABI "arm64-v8a" CACHE STRING "Android ABI: arm64-v8a, armeabi-v7a, x86_64, or x86")
    set_property(CACHE KINETIQO_ANDROID_ABI PROPERTY STRINGS arm64-v8a armeabi-v7a x86_64 x86)
    set(KINETIQO_ANDROID_ABIS "" CACHE STRING "Optional semicolon-separated Android ABIs for a multi-ABI bundle")
    if(KINETIQO_ANDROID_ABIS)
        foreach(_android_abi IN LISTS KINETIQO_ANDROID_ABIS)
            if(NOT _android_abi MATCHES "^(arm64-v8a|armeabi-v7a|x86_64|x86)$")
                message(FATAL_ERROR "Unsupported ABI in KINETIQO_ANDROID_ABIS: ${_android_abi}")
            endif()
        endforeach()
        set(_android_abis "${KINETIQO_ANDROID_ABIS}")
    else()
        if(NOT KINETIQO_ANDROID_ABI MATCHES "^(arm64-v8a|armeabi-v7a|x86_64|x86)$")
            message(FATAL_ERROR "KINETIQO_ANDROID_ABI must be arm64-v8a, armeabi-v7a, x86_64, or x86.")
        endif()
        set(_android_abis "${KINETIQO_ANDROID_ABI}")
    endif()
    # androiddeployqt leaves previously deployed plugins in incremental build
    # directories even after qt_import_plugins excludes them.
    set(_android_removed_mock_speech FALSE)
    foreach(_android_abi IN LISTS _android_abis)
        set(_android_mock_speech_plugin
            "${CMAKE_CURRENT_BINARY_DIR}/android-build/libs/${_android_abi}/libplugins_texttospeech_qtexttospeech_mock_${_android_abi}.so")
        if(EXISTS "${_android_mock_speech_plugin}")
            file(REMOVE "${_android_mock_speech_plugin}")
            set(_android_removed_mock_speech TRUE)
        endif()
    endforeach()
    if(_android_removed_mock_speech)
        file(REMOVE "${CMAKE_CURRENT_BINARY_DIR}/android-build/kinetiqo-trainer.apk"
                    "${CMAKE_CURRENT_BINARY_DIR}/android-build/kinetiqo-trainer.aab")
    endif()
    if(KINETIQO_ANDROID_FLAVOR STREQUAL "phone")
        set(_android_package_name "org.kinetiqo.trainer")
        set(_android_app_name "Kinetiqo Trainer")
        set(_android_package_source "${CMAKE_CURRENT_SOURCE_DIR}/packaging/android/phone")
    elseif(KINETIQO_ANDROID_FLAVOR STREQUAL "tv")
        set(_android_package_name "org.kinetiqo.trainer.tv")
        set(_android_app_name "Kinetiqo Trainer TV")
        set(_android_package_source "${CMAKE_CURRENT_SOURCE_DIR}/packaging/android/tv")
        target_compile_definitions(kinetiqo-trainer PRIVATE KINETIQO_ANDROID_TV=1)
    else()
        message(FATAL_ERROR "KINETIQO_ANDROID_FLAVOR must be 'phone' or 'tv'.")
    endif()
    # QTP0002 NEW requires Android deployment paths to be JSON-escaped.
    string(REPLACE "\\" "\\\\" _android_package_source "${_android_package_source}")
    string(REPLACE "\"" "\\\"" _android_package_source "${_android_package_source}")
    string(REPLACE "\n" "\\n" _android_package_source "${_android_package_source}")
    string(REPLACE "\r" "\\r" _android_package_source "${_android_package_source}")
    string(REPLACE "\t" "\\t" _android_package_source "${_android_package_source}")
    set_target_properties(kinetiqo-trainer PROPERTIES
        QT_ANDROID_PACKAGE_SOURCE_DIR "${_android_package_source}"
        QT_ANDROID_PACKAGE_NAME "${_android_package_name}"
        QT_ANDROID_APP_NAME "${_android_app_name}"
        QT_ANDROID_MIN_SDK_VERSION 28
        QT_ANDROID_TARGET_SDK_VERSION 36
        QT_ANDROID_COMPILE_SDK_VERSION 36
        QT_ANDROID_ABIS "${_android_abis}"
    )
endif()

if(WIN32)
    # Build as a GUI-subsystem executable: launching the app must not open a parallel console window.
    set_target_properties(kinetiqo-trainer PROPERTIES WIN32_EXECUTABLE TRUE)
    enable_language(RC)
    if(_trainer_version MATCHES "^([0-9]+)\\.([0-9]+)\\.([0-9]+)$")
        set(KINETIQO_VERSION_MAJOR "${CMAKE_MATCH_1}")
        set(KINETIQO_VERSION_MINOR "${CMAKE_MATCH_2}")
        set(KINETIQO_VERSION_PATCH "${CMAKE_MATCH_3}")
    elseif(_trainer_version MATCHES "^([0-9]+)\\.([0-9]+)\\.devel\\+[0-9A-Fa-f]+$")
        set(KINETIQO_VERSION_MAJOR "${CMAKE_MATCH_1}")
        set(KINETIQO_VERSION_MINOR "${CMAKE_MATCH_2}")
        set(KINETIQO_VERSION_PATCH "0")
    else()
        message(FATAL_ERROR "Unsupported Windows file version: ${_trainer_version}")
    endif()
    # The CI workflow generates this multi-resolution ICO from the canonical
    # Kinetiqo PNG logo before configuring the Windows build.
    set(KINETIQO_ICON_PATH "${CMAKE_CURRENT_SOURCE_DIR}/packaging/kinetiqo-trainer.ico" CACHE FILEPATH "Path to Windows application ICO file")
    configure_file(
        packaging/windows/kinetiqo-trainer.rc.in
        "${CMAKE_CURRENT_BINARY_DIR}/kinetiqo-trainer.rc"
        @ONLY
    )
    target_sources(kinetiqo-trainer PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/kinetiqo-trainer.rc")
endif()

# Apply all platform-specific target properties before Qt generates Android deployment settings.
qt_finalize_target(kinetiqo-trainer)

# The desktop ANT+ implementation is a Rust USB sidecar. Android uses the
# native ANT+ SDK/Plugins integration planned in concepts/android-port.md;
# never try to package or launch the desktop USB sidecar in an APK.
if(NOT ANDROID)
    # The ANT+ protocol implementation is a small Rust sidecar. CI builds it
    # natively for each target; CMake stages it beside the Qt application.
    set(KINETIQO_ANTPLUS_BRIDGE_EXECUTABLE "" CACHE FILEPATH "Optional explicit path to prebuilt antplus-bridge executable")
    if(WIN32)
        set(_antplus_bridge_default "${CMAKE_CURRENT_SOURCE_DIR}/antplus-bridge/target/release/antplus-bridge.exe")
        set(_antplus_bridge_output "${CMAKE_CURRENT_BINARY_DIR}/antplus-bridge.exe")
    else()
        set(_antplus_bridge_default "${CMAKE_CURRENT_SOURCE_DIR}/antplus-bridge/target/release/antplus-bridge")
        set(_antplus_bridge_output "${CMAKE_CURRENT_BINARY_DIR}/antplus-bridge")
    endif()
    if(KINETIQO_ANTPLUS_BRIDGE_EXECUTABLE)
        set(_antplus_bridge_source "${KINETIQO_ANTPLUS_BRIDGE_EXECUTABLE}")
    else()
        set(_antplus_bridge_source "${_antplus_bridge_default}")
    endif()
    if(NOT EXISTS "${_antplus_bridge_source}")
        message(FATAL_ERROR "ANT+ bridge is not built. Run cargo build --release --manifest-path antplus-bridge/Cargo.toml first.")
    endif()
    add_custom_command(
        OUTPUT "${_antplus_bridge_output}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${_antplus_bridge_source}" "${_antplus_bridge_output}"
        DEPENDS "${_antplus_bridge_source}"
        VERBATIM
    )
    if(WIN32)
        get_property(_is_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
        if(_is_multi_config)
            set(_antplus_bridge_staged "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/antplus-bridge.bin")
        else()
            set(_antplus_bridge_staged "${CMAKE_CURRENT_BINARY_DIR}/antplus-bridge.bin")
        endif()
        add_custom_command(
            OUTPUT "${_antplus_bridge_staged}"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${_antplus_bridge_source}"
                "${_antplus_bridge_staged}"
            DEPENDS "${_antplus_bridge_source}"
            VERBATIM
        )
        add_custom_target(antplus-bridge-stage ALL
            DEPENDS "${_antplus_bridge_output}" "${_antplus_bridge_staged}" kinetiqo-trainer
        )
    else()
        add_custom_target(antplus-bridge-stage ALL DEPENDS "${_antplus_bridge_output}")
    endif()
    
    install(TARGETS kinetiqo-trainer RUNTIME DESTINATION bin)
    if(WIN32)
        install(PROGRAMS "${_antplus_bridge_output}" DESTINATION bin RENAME antplus-bridge.bin)
    else()
        install(PROGRAMS "${_antplus_bridge_output}" DESTINATION bin RENAME antplus-bridge)
    endif()
    
endif()

include(CTest)
if(BUILD_TESTING AND NOT ANDROID)
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_Interpreter_FOUND)
        add_test(NAME android-tts-manifest
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_android_tts.py")
    endif()
    add_executable(test-gpx-route
        tests/test_gpxroute.cpp
        src/route.cpp src/route.h
        src/gpximporter.cpp src/gpximporter.h
        src/routeanalyzer.cpp src/routeanalyzer.h
        src/routerepository.cpp src/routerepository.h
        src/routerideengine.cpp src/routerideengine.h
        src/fitexporter.cpp src/fitexporter.h
        src/workout.h
    )
    target_link_libraries(test-gpx-route PRIVATE Qt6::Core Qt6::Gui Qt6::Xml Qt6::Sql)
    add_test(NAME gpx-route COMMAND test-gpx-route)

    add_executable(test-terrain-3d
        tests/test_terrain3d.cpp
        src/terrain/elevationraster.cpp src/terrain/elevationraster.h
        src/terrain/copernicusglo30cogadapter.cpp src/terrain/copernicusglo30cogadapter.h
        src/terrain/copernicusglo30provider.cpp src/terrain/copernicusglo30provider.h
        src/terrain/copernicuscogobjecttransfer.cpp src/terrain/copernicuscogobjecttransfer.h
        src/terrain/geographicelevationmosaicbuilder.cpp src/terrain/geographicelevationmosaicbuilder.h
        src/terrain/osmfeaturedownloader.cpp src/terrain/osmfeaturedownloader.h
        src/terrain/osmscenebuilder.cpp src/terrain/osmscenebuilder.h
        src/terrain/terrainmesh.cpp src/terrain/terrainmesh.h
        src/terrain/terrainmeshchunker.cpp src/terrain/terrainmeshchunker.h
        src/terrain/terrainmeshchunkserializer.cpp src/terrain/terrainmeshchunkserializer.h
        src/terrain/terrainmeshserializer.cpp src/terrain/terrainmeshserializer.h
        src/terrain/softwarerenderer.cpp src/terrain/softwarerenderer.h
        src/terrain/terrainmeshgpuconverter.cpp src/terrain/terrainmeshgpuconverter.h
        src/terrain/terrainrenderworker.cpp src/terrain/terrainrenderworker.h
        src/terrain/terrainprovider.cpp src/terrain/terrainprovider.h
        src/terrain/terrariumprovider.cpp src/terrain/terrariumprovider.h
        src/terrain/terrainmanifest.cpp src/terrain/terrainmanifest.h
        src/terrain/terraincoverageplanner.cpp src/terrain/terraincoverageplanner.h
        src/terrain/roadgeometrybuilder.cpp src/terrain/roadgeometrybuilder.h
        src/terrain/terrainscenebuilder.cpp src/terrain/terrainscenebuilder.h
        src/terrain/terraincameracontroller.cpp src/terrain/terraincameracontroller.h
        src/terrain/elevationmosaicbuilder.cpp src/terrain/elevationmosaicbuilder.h
        src/terrain/terraintiledownloadmanager.cpp src/terrain/terraintiledownloadmanager.h
        src/terrain/terrainassetcache.cpp src/terrain/terrainassetcache.h
        src/terrain/terrainrouteprocessor.cpp src/terrain/terrainrouteprocessor.h
        src/terrain/terrainpreparationqueue.cpp src/terrain/terrainpreparationqueue.h
        src/terrain/osmfeatureparser.cpp src/terrain/osmfeatureparser.h
        src/routeanalyzer.cpp src/routeanalyzer.h
    )
    target_link_libraries(test-terrain-3d PRIVATE Qt6::Core Qt6::Gui Qt6::Network Qt6::Sql TIFF::tiff)
    target_compile_definitions(test-terrain-3d PRIVATE KINETIQO_TERRAIN_TESTING=1)
    add_test(NAME terrain-3d COMMAND test-terrain-3d)

    add_executable(test-fit-importer
        tests/test_fitimporter.cpp
        src/fitimporter.cpp src/fitimporter.h
        src/workout.h
    )
    target_link_libraries(test-fit-importer PRIVATE Qt6::Core)
    add_test(NAME fit-importer COMMAND test-fit-importer)

    add_executable(test-workoutengine-distance
        tests/test_workoutengine_distance.cpp
        src/workoutengine.cpp src/workoutengine.h
        src/workout.h
    )
    target_link_libraries(test-workoutengine-distance PRIVATE Qt6::Core)
    add_test(NAME workoutengine-distance COMMAND test-workoutengine-distance)

    add_executable(test-workout-cadence-import
        tests/test_workoutcadenceimport.cpp
        src/zwoimporter.cpp src/zwoimporter.h
        src/workout.h src/workoutrepository.h
    )
    target_link_libraries(test-workout-cadence-import PRIVATE Qt6::Core Qt6::Sql Qt6::Xml)
    add_test(NAME workout-cadence-import COMMAND test-workout-cadence-import)

    add_executable(test-workout-coaching tests/test_workoutcoaching.cpp src/workoutcoaching.h)
    target_link_libraries(test-workout-coaching PRIVATE Qt6::Core)
    add_test(NAME workout-coaching COMMAND test-workout-coaching)

    add_executable(test-voicecoach tests/test_voicecoach.cpp src/voicecoach.cpp src/voicecoach.h voice/coaching.qrc)
    target_link_libraries(test-voicecoach PRIVATE Qt6::Core)
    add_test(NAME voicecoach COMMAND test-voicecoach)

    add_executable(test-speechservice tests/test_speechservice.cpp src/speechservice.cpp src/speechservice.h)
    target_link_libraries(test-speechservice PRIVATE Qt6::Core Qt6::TextToSpeech)
    add_test(NAME speechservice COMMAND test-speechservice)

    add_executable(test-rr-recording
        tests/test_rrrecording.cpp
        src/antplusprotocol.cpp src/antplusprotocol.h
        src/sensormanager.cpp src/sensormanager.h
        src/workoutengine.cpp src/workoutengine.h
        src/fitexporter.cpp src/fitexporter.h
    )
    target_link_libraries(test-rr-recording PRIVATE Qt6::Core Qt6::Bluetooth)
    add_test(NAME rr-recording COMMAND test-rr-recording)

    add_executable(test-antplus-protocol
        tests/test_antplusprotocol.cpp
        src/antplusprotocol.cpp src/antplusprotocol.h
    )
    target_link_libraries(test-antplus-protocol PRIVATE Qt6::Core)
    add_test(NAME antplus-protocol COMMAND test-antplus-protocol)

    add_executable(test-ftms-control tests/test_ftmscontrol.cpp src/ftmscontrol.h)
    target_link_libraries(test-ftms-control PRIVATE Qt6::Core)
    add_test(NAME ftms-control COMMAND test-ftms-control)

    add_executable(test-powermatch tests/test_powermatch.cpp src/powermatch.cpp src/powermatch.h)
    target_link_libraries(test-powermatch PRIVATE Qt6::Core)
    add_test(NAME powermatch COMMAND test-powermatch)

    add_executable(test-interval-analysis
        tests/test_intervalanalysis.cpp
        src/intervalanalysis.cpp src/intervalanalysis.h
        src/workoutrepository.cpp src/workoutrepository.h
        src/zwoimporter.cpp src/zwoimporter.h
        src/secretstore.cpp src/secretstore.h
        src/garminsecretstore.cpp src/garminsecretstore.h
        src/workout.h
        workouts/starter.qrc
    )
    target_link_libraries(test-interval-analysis PRIVATE Qt6::Core Qt6::Gui Qt6::Sql Qt6::Xml)
    if(WIN32)
        target_link_libraries(test-interval-analysis PRIVATE bcrypt)
    elseif(NOT ANDROID)
        target_link_libraries(test-interval-analysis PRIVATE OpenSSL::Crypto)
    endif()
    add_test(NAME interval-analysis COMMAND test-interval-analysis)

    add_executable(test-garmin-secret-store
        tests/test_garminsecretstore.cpp
        src/secretstore.cpp
        src/secretstore.h
        src/garminsecretstore.cpp
        src/garminsecretstore.h
    )
    target_link_libraries(test-garmin-secret-store PRIVATE Qt6::Core)
    set_target_properties(test-garmin-secret-store PROPERTIES AUTOMOC OFF AUTOUIC OFF)
    if(WIN32)
        target_link_libraries(test-garmin-secret-store PRIVATE bcrypt)
    elseif(NOT ANDROID)
        target_link_libraries(test-garmin-secret-store PRIVATE OpenSSL::Crypto)
    endif()
    if(NOT ANDROID)
        add_test(NAME garmin-secret-store COMMAND test-garmin-secret-store)
    endif()

    add_executable(test-garmin-integration
        tests/test_garminintegration.cpp
        src/garminconnectauth.cpp
        src/garminconnectauth.h
        src/garminconnectclient.cpp
        src/garminconnectclient.h
        src/garminconnectuploader.cpp
        src/garminconnectuploader.h
        src/secretstore.cpp
        src/secretstore.h
        src/garminsecretstore.cpp
        src/garminsecretstore.h
        src/garmincredentialstore.cpp
        src/garmincredentialstore.h
        src/garminsyncservice.cpp
        src/garminsyncservice.h
        src/fitexporter.cpp
        src/fitexporter.h
        src/workoutrepository.cpp
        src/workoutrepository.h
        src/zwoimporter.cpp
        src/zwoimporter.h
        src/workout.h
    )
    target_link_libraries(test-garmin-integration PRIVATE Qt6::Core Qt6::Gui Qt6::Network Qt6::Sql Qt6::Xml)
    if(WIN32)
        target_link_libraries(test-garmin-integration PRIVATE bcrypt)
    else()
        target_link_libraries(test-garmin-integration PRIVATE OpenSSL::Crypto)
    endif()
    add_test(NAME garmin-integration COMMAND test-garmin-integration)

    add_executable(test-strava-integration
        tests/test_stravaintegration.cpp
        src/garminconnectauth.cpp
        src/garminconnectauth.h
        src/garminconnectclient.cpp
        src/garminconnectclient.h
        src/garminconnectuploader.cpp
        src/garminconnectuploader.h
        src/stravaconnectauth.cpp
        src/stravaconnectauth.h
        src/stravaconnectuploader.cpp
        src/stravaconnectuploader.h
        src/secretstore.cpp
        src/secretstore.h
        src/garminsecretstore.cpp
        src/garminsecretstore.h
        src/stravasyncservice.cpp
        src/stravasyncservice.h
        src/fitexporter.cpp
        src/fitexporter.h
        src/workoutrepository.cpp
        src/workoutrepository.h
        src/zwoimporter.cpp
        src/zwoimporter.h
        src/workout.h
    )
    target_link_libraries(test-strava-integration PRIVATE Qt6::Core Qt6::Gui Qt6::Network Qt6::Sql Qt6::Xml)
    if(WIN32)
        target_link_libraries(test-strava-integration PRIVATE bcrypt)
    else()
        target_link_libraries(test-strava-integration PRIVATE OpenSSL::Crypto)
    endif()
    add_test(NAME strava-integration COMMAND test-strava-integration)

    add_executable(test-intervalsicuploader
        tests/test_intervalsicuploader.cpp
        src/intervalsicuploader.cpp
        src/intervalsicuploader.h
    )
    target_link_libraries(test-intervalsicuploader PRIVATE Qt6::Core Qt6::Network)
    add_test(NAME intervalsicuploader COMMAND test-intervalsicuploader)

    add_executable(test-tv-navigation
        tests/test_tvnavigation.cpp
        src/tvnavigation.cpp
        src/tvnavigation.h
    )
    target_link_libraries(test-tv-navigation PRIVATE Qt6::Core Qt6::Gui Qt6::Widgets)
    add_test(NAME tv-navigation COMMAND test-tv-navigation)
    set_tests_properties(tv-navigation PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    
    # CTest launches test executables directly, before windeployqt stages the
    # application runtime. On Windows, make the selected Qt kit DLLs and
    # plugins discoverable to every test process.
    if(WIN32)
        set(_windows_qt_tests
            fit-importer
            workoutengine-distance
            workout-cadence-import
            workout-coaching
            voicecoach
            speechservice
            rr-recording
            antplus-protocol
            ftms-control
            powermatch
            interval-analysis
            garmin-secret-store
            garmin-integration
            strava-integration
            intervalsicuploader
            tv-navigation
            gpx-route
            terrain-3d
        )
        set_tests_properties(${_windows_qt_tests} PROPERTIES
            ENVIRONMENT_MODIFICATION
                "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>;QT_PLUGIN_PATH=set:$<TARGET_FILE_DIR:Qt6::Core>/../plugins"
        )
        if(CMAKE_CROSSCOMPILING)
            set(_cross_test_entries "")
            foreach(_test_name IN LISTS _windows_qt_tests)
                set(_test_target "test-${_test_name}")
                set(_test_env "{}")
                if(_test_name STREQUAL "tv-navigation")
                    set(_test_env "{\"QT_QPA_PLATFORM\": \"offscreen\"}")
                endif()
                list(APPEND _cross_test_entries
                    "    {\"name\": \"${_test_name}\", \"executable\": \"$<TARGET_FILE_NAME:${_test_target}>\", \"env\": ${_test_env}}")
            endforeach()
            string(JOIN ",\n" _cross_test_json_items ${_cross_test_entries})
            file(GENERATE
                OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/kinetiqo-windows-tests.json"
                CONTENT "{\n  \"schema_version\": 1,\n  \"tests\": [\n${_cross_test_json_items}\n  ]\n}\n"
            )
        endif()
    endif()
endif()