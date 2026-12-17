cmake_minimum_required(VERSION 3.20)
project(Vail VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# One layout on every system: the programs are in build/Release, next to the Python package that the application looks for.
get_property(_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(NOT _multi_config AND NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Debug, Release, RelWithDebInfo, or MinSizeRel" FORCE)
endif()
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/$<CONFIG>")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/$<CONFIG>")

option(VAIL_BUILD_TESTS "Build Vail C++ unit and benchmark tests" ON)
option(VAIL_BUILD_CLI "Build Vail command-line interface" ON)
option(VAIL_BUILD_APP "Build the Vail desktop application" ON)
option(VAIL_BUILD_PYTHON "Build the vail Python module" ON)
option(VAIL_ENABLE_GPU "Enable cross-platform dynamic GPU (OpenCL/CUDA) compute backend" ON)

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
set(VAIL_CORE_SOURCES
    src/core/network.cpp
    src/compute/sparse_solver.cpp
    src/compute/gpu_backend.cpp
    src/powerflow/power_flow_solver.cpp
    src/shortcircuit/short_circuit_solver.cpp
    src/shortcircuit/breaker_duty.cpp
    src/protection/protection_engine.cpp
    src/protection/coordination.cpp
    src/protection/pairs.cpp
    src/protection/damage.cpp
    src/io/model_io.cpp
    src/io/psse.cpp
    src/io/gzip.cpp
    src/io/json.cpp
    src/io/study_json.cpp
    src/edit/diagram.cpp
    src/edit/study_edit.cpp
    src/edit/coupling.cpp
    src/edit/relay_edit.cpp
    src/edit/records.cpp
    src/project/compare.cpp
    src/project/delta.cpp
    src/project/field_names.cpp
    src/project/history.cpp
    src/project/issued.cpp
    src/project/merge.cpp
    src/project/model_file.cpp
    src/project/words.cpp
    src/study/building.cpp
    src/study/coverage.cpp
    src/study/pairs.cpp
    src/study/results.cpp
    src/study/run.cpp
    src/study/search_common.cpp
    src/study/trajectory.cpp
    src/study/trip_times.cpp
)

add_library(vail_core STATIC ${VAIL_CORE_SOURCES})
set_target_properties(vail_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(vail_core PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)
target_link_libraries(vail_core PUBLIC Threads::Threads)
set_source_files_properties(src/project/issued.cpp PROPERTIES COMPILE_DEFINITIONS "VAIL_VERSION=\"${PROJECT_VERSION}\"")

if(VAIL_ENABLE_GPU)
    target_compile_definitions(vail_core PUBLIC VAIL_ENABLE_GPU=1)
endif()

# Dynamic library loading on Linux/macOS (dlopen)
if(UNIX AND NOT APPLE)
    target_link_libraries(vail_core PUBLIC ${CMAKE_DL_LIBS})
elseif(APPLE)
    target_link_libraries(vail_core PUBLIC ${CMAKE_DL_LIBS})
endif()

# C ABI Shared Library for Python SDK (pyvail + olxapi) and external FFI
add_library(vail_c_api SHARED src/c_api/vail_c_api.cpp)
target_link_libraries(vail_c_api PRIVATE vail_core)

# Python module (python/vail). Built against the stable ABI, so one file serves Python 3.10 and every later version.
if(VAIL_BUILD_PYTHON)
    find_package(Python3 3.10 COMPONENTS Interpreter Development.SABIModule QUIET)
    if(Python3_Development.SABIModule_FOUND)
        Python3_add_library(vail_python MODULE USE_SABI 3.10 src/python/core_module.cpp)
        target_link_libraries(vail_python PRIVATE vail_core)
        target_include_directories(vail_python PRIVATE src)
        set_target_properties(vail_python PROPERTIES
            OUTPUT_NAME _core
            LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/$<CONFIG>/python/vail"
        )
        # Keep a complete, importable package next to the programs.
        file(GLOB VAIL_PYTHON_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/python/vail/*.py" "${CMAKE_CURRENT_SOURCE_DIR}/python/vail/py.typed")
        # What completion in the script editor needs.
        file(GLOB VAIL_PYTHON_LIBRARIES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/python/*")
        add_custom_command(
            OUTPUT "${CMAKE_BINARY_DIR}/$<CONFIG>/python/_libraries/unpacked"
            COMMAND "${CMAKE_COMMAND}" "-DFROM=${CMAKE_CURRENT_SOURCE_DIR}/third_party/python"
                    "-DTO=${CMAKE_BINARY_DIR}/$<CONFIG>/python/_libraries" -P "${CMAKE_CURRENT_SOURCE_DIR}/third_party/python/unpack.cmake"
            DEPENDS ${VAIL_PYTHON_LIBRARIES}
        )
        add_custom_target(vail_python_package ALL
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${VAIL_PYTHON_SOURCES} "$<TARGET_FILE_DIR:vail_python>"
            DEPENDS vail_python "${CMAKE_BINARY_DIR}/$<CONFIG>/python/_libraries/unpacked"
        )
    else()
        message(WARNING "Python 3.10 or later not found (or CMake is older than 3.26); skipping the Python module")
    endif()
endif()

# Command-line interface
if(VAIL_BUILD_CLI)
    add_executable(vail_cli src/cli/main.cpp)
    target_link_libraries(vail_cli PRIVATE vail_core)
endif()

# Desktop application (needs Qt 6; pass -DCMAKE_PREFIX_PATH=/path/to/Qt6 if it is not found)
if(VAIL_BUILD_APP)
    if(WIN32 AND EXISTS "C:/Qt/6.9.0/msvc2022_64")
        list(APPEND CMAKE_PREFIX_PATH "C:/Qt/6.9.0/msvc2022_64")
    elseif(APPLE AND EXISTS "/opt/homebrew/opt/qt")
        list(APPEND CMAKE_PREFIX_PATH "/opt/homebrew/opt/qt")
    endif()
    find_package(Qt6 COMPONENTS Core Gui Widgets Svg Test QUIET)
    if(Qt6_FOUND)
        add_library(vail_app STATIC
            src/app/breaker_dialog.cpp src/app/breaker_dialog.hpp
            src/app/case_dialogs.cpp src/app/case_dialogs.hpp
            src/app/cases.cpp src/app/cases.hpp
            src/app/compare_panel.cpp src/app/compare_panel.hpp
            src/app/review_panel.cpp src/app/review_panel.hpp
            src/app/history_panel.cpp src/app/history_panel.hpp
            src/app/issued_panel.cpp src/app/issued_panel.hpp
            src/app/coordination_panel.cpp src/app/coordination_panel.hpp
            src/app/curve_plot.cpp src/app/curve_plot.hpp
            src/app/document.cpp src/app/document.hpp
            src/app/one_line_items.cpp src/app/one_line_items.hpp
            src/app/one_line_scene.cpp src/app/one_line_scene.hpp
            src/app/equipment_dialog.cpp src/app/equipment_dialog.hpp
            src/app/coupling_editor.cpp src/app/coupling_editor.hpp
            src/app/equipment_sketch.cpp src/app/equipment_sketch.hpp
            src/app/symbols.cpp src/app/symbols.hpp
            src/app/file_type.cpp src/app/file_type.hpp
            src/app/form_kit.hpp
            src/app/local_copies.cpp src/app/local_copies.hpp
            src/app/main_window.cpp src/app/main_window.hpp
            src/app/main_window_cases.cpp
            src/app/main_window_issued.cpp
            src/app/main_window_versions.cpp
            src/app/panels.cpp src/app/panels.hpp
            src/app/message_pipe.hpp
            src/app/script_assist.cpp src/app/script_assist.hpp
            src/app/script_editor.cpp src/app/script_editor.hpp
            src/app/script_host.cpp src/app/script_host.hpp
            src/app/plot_box.hpp
            src/app/reach_plot.cpp src/app/reach_plot.hpp
            src/app/time_plot.cpp src/app/time_plot.hpp
            src/app/relay_view.hpp src/app/relays_panel.cpp src/app/relays_panel.hpp
            src/app/results_panel.cpp src/app/results_panel.hpp
            src/app/scripts_panel.cpp src/app/scripts_panel.hpp
            src/app/split_view.cpp src/app/split_view.hpp
            src/app/study_results.cpp src/app/study_results.hpp
            src/app/pair_cases.cpp src/app/pair_cases.hpp src/app/pair_dialog.cpp src/app/pair_dialog.hpp
            src/app/main_window_pairs.cpp src/app/case_tools.hpp src/app/study_window.hpp src/app/study_window.cpp
            src/app/theme.cpp src/app/theme.hpp
            src/app/title_bar.cpp src/app/title_bar.hpp
            src/app/resources/vail.qrc
        )
        set_target_properties(vail_app PROPERTIES AUTOMOC ON AUTORCC ON)
        target_link_libraries(vail_app PUBLIC vail_core Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Svg)
        if(WIN32)
            target_link_libraries(vail_app PRIVATE dwmapi shell32) # the title bar
        endif()

        add_executable(vail_studio WIN32 src/app/main.cpp)
        if(WIN32)
            enable_language(RC)
            target_sources(vail_studio PRIVATE src/app/vail.rc) # program icon
        endif()
        target_link_libraries(vail_studio PRIVATE vail_app)

        if(WIN32)
            # Put the Qt runtime beside the program so it starts without Qt on PATH.
            get_target_property(_qmake_executable Qt6::qmake IMPORTED_LOCATION)
            get_filename_component(_qt_bin_dir "${_qmake_executable}" DIRECTORY)
            find_program(WINDEPLOYQT_EXECUTABLE windeployqt HINTS "${_qt_bin_dir}")
            if(WINDEPLOYQT_EXECUTABLE)
                add_custom_command(TARGET vail_studio POST_BUILD
                    COMMAND "${WINDEPLOYQT_EXECUTABLE}" --no-translations --no-system-d3d-compiler --no-opengl-sw "$<TARGET_FILE:vail_studio>"
                    COMMENT "Copying the Qt runtime next to vail_studio"
                )
            endif()
        endif()
    else()
        message(WARNING "Qt6 not found; skipping the desktop application")
    endif()
endif()

# Test Suite
if(VAIL_BUILD_TESTS)
    enable_testing()
    add_executable(vail_tests
        tests/test_main.cpp
        tests/test_powerflow.cpp
        tests/test_ieee_cases.cpp
        tests/test_shortcircuit.cpp
        tests/test_gpu_compute.cpp
        tests/test_protection.cpp
        tests/test_coordination.cpp
        tests/test_study_file.cpp
        tests/test_edit.cpp
        tests/test_coupling.cpp
        tests/test_cases.cpp
        tests/test_studies.cpp
        tests/test_pairs.cpp
        tests/test_transformers.cpp
        tests/test_open_conductors.cpp
        tests/test_sparse.cpp
        tests/test_compare.cpp
        tests/test_merge.cpp
        tests/test_history.cpp
        tests/test_issued.cpp
        tests/test_model_file.cpp
        tests/test_gzip.cpp
        tests/test_exchange.cpp
    )
    target_link_libraries(vail_tests PRIVATE vail_core vail_c_api)
    add_test(NAME vail_unit_tests COMMAND vail_tests)

    if(TARGET vail_python)
        add_test(NAME vail_python_tests COMMAND Python3::Interpreter -B "${CMAKE_CURRENT_SOURCE_DIR}/python/tests/test_vail.py")
        set_tests_properties(vail_python_tests PROPERTIES
            ENVIRONMENT "PYTHONPATH=$<TARGET_FILE_DIR:vail_python>/..;PYTHONUTF8=1")
    endif()

    if(TARGET vail_app)
        add_executable(vail_app_tests tests/test_app.cpp)
        set_target_properties(vail_app_tests PROPERTIES AUTOMOC ON)
        target_link_libraries(vail_app_tests PRIVATE vail_app Qt6::Test)
        add_test(NAME vail_app_tests COMMAND vail_app_tests)
        get_target_property(_qt_core_location Qt6::Core LOCATION)
        get_filename_component(_qt_runtime_dir "${_qt_core_location}" DIRECTORY)
        set_tests_properties(vail_app_tests PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_PLUGIN_PATH=${_qt_runtime_dir}/../plugins;VAIL_PYTHON=${Python3_EXECUTABLE}"
            ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_qt_runtime_dir}"
        )
    endif()
endif()
