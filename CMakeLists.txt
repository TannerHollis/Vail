cmake_minimum_required(VERSION 3.20)
project(Vale VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(VALE_BUILD_TESTS "Build Vale C++ unit and benchmark tests" ON)
option(VALE_BUILD_CLI "Build Vale command-line interface" ON)
option(VALE_ENABLE_GPU "Enable cross-platform dynamic GPU (OpenCL/CUDA) compute backend" ON)

# Platform-portable compiler flags (Windows MSVC/Clang, macOS AppleClang, Linux GCC/Clang)
if(MSVC)
    add_compile_options(/W4 /permissive- /EHsc /MP /utf-8)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS NOMINMAX WIN32_LEAN_AND_MEAN)
else()
    add_compile_options(-Wall -Wextra -Wpedantic -Wno-unused-parameter)
    if(CMAKE_BUILD_TYPE STREQUAL "Release")
        add_compile_options(-O3)
    endif()
endif()

find_package(Threads REQUIRED)

# Core C++20 Library Sources
set(VALE_CORE_SOURCES
    src/core/network.cpp
    src/compute/sparse_solver.cpp
    src/compute/gpu_backend.cpp
    src/powerflow/power_flow_solver.cpp
    src/shortcircuit/short_circuit_solver.cpp
    src/shortcircuit/breaker_duty.cpp
    src/protection/protection_engine.cpp
    src/io/model_io.cpp
)

add_library(vale_core STATIC ${VALE_CORE_SOURCES})
set_target_properties(vale_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(vale_core PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)
target_link_libraries(vale_core PUBLIC Threads::Threads)

if(VALE_ENABLE_GPU)
    target_compile_definitions(vale_core PUBLIC VALE_ENABLE_GPU=1)
endif()

# Dynamic library loading on Linux/macOS (dlopen)
if(UNIX AND NOT APPLE)
    target_link_libraries(vale_core PUBLIC ${CMAKE_DL_LIBS})
elseif(APPLE)
    target_link_libraries(vale_core PUBLIC ${CMAKE_DL_LIBS})
endif()

# C ABI Shared Library for Python SDK (pyvale + olxapi) and external FFI
add_library(vale_c_api SHARED src/c_api/vale_c_api.cpp)
target_link_libraries(vale_c_api PRIVATE vale_core)

# CLI & Qt 6 Studio Desktop Executables
if(VALE_BUILD_CLI)
    add_executable(vale_cli src/cli/main.cpp)
    target_link_libraries(vale_cli PRIVATE vale_core)

    # Auto-detect local Qt 6 installation paths on Windows / macOS / Linux if CMAKE_PREFIX_PATH not explicitly passed
    if(WIN32 AND EXISTS "C:/Qt/6.9.0/msvc2022_64")
        list(APPEND CMAKE_PREFIX_PATH "C:/Qt/6.9.0/msvc2022_64")
    elseif(APPLE AND EXISTS "/opt/homebrew/opt/qt")
        list(APPEND CMAKE_PREFIX_PATH "/opt/homebrew/opt/qt")
    endif()

    find_package(Qt6 COMPONENTS Core Gui Widgets QUIET)
    if(Qt6_FOUND)
        message(STATUS "Found Qt6 (${Qt6_VERSION}) — Building native Qt6 Desktop Vale Studio")
        add_executable(vale_studio src/app/studio_main.cpp)
        target_link_libraries(vale_studio PRIVATE vale_core Qt6::Core Qt6::Gui Qt6::Widgets)

        # On Windows, automatically run windeployqt so vale_studio.exe launches out-of-the-box
        if(WIN32)
            get_target_property(_qmake_executable Qt6::qmake IMPORTED_LOCATION)
            get_filename_component(_qt_bin_dir "${_qmake_executable}" DIRECTORY)
            find_program(WINDEPLOYQT_EXECUTABLE windeployqt HINTS "${_qt_bin_dir}")
            if(WINDEPLOYQT_EXECUTABLE)
                add_custom_command(TARGET vale_studio POST_BUILD
                    COMMAND "${WINDEPLOYQT_EXECUTABLE}" --no-translations --no-system-d3d-compiler --no-opengl-sw "$<TARGET_FILE:vale_studio>"
                    COMMENT "Deploying Qt6 runtime DLLs and platform plugins for vale_studio.exe..."
                )
            endif()
        endif()
    else()
        message(WARNING "Qt6 not found — Skipping vale_studio GUI target (pass -DCMAKE_PREFIX_PATH=/path/to/Qt6)")
    endif()
endif()

# Test Suite
if(VALE_BUILD_TESTS)
    enable_testing()
    add_executable(vale_tests
        tests/test_main.cpp
        tests/test_powerflow.cpp
        tests/test_shortcircuit.cpp
        tests/test_gpu_compute.cpp
        tests/test_protection.cpp
    )
    target_link_libraries(vale_tests PRIVATE vale_core vale_c_api)
    add_test(NAME vale_unit_tests COMMAND vale_tests)
endif()
