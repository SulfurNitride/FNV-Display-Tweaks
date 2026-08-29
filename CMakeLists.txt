cmake_minimum_required(VERSION 3.25)

project(FNVDisplayTweaks VERSION 1.0.0 LANGUAGES CXX)

set(FNVDT_GIT_REVISION "unknown")
if(DEFINED ENV{FNVDT_GIT_REVISION_OVERRIDE} AND
   NOT "$ENV{FNVDT_GIT_REVISION_OVERRIDE}" STREQUAL "")
    set(FNVDT_GIT_REVISION "$ENV{FNVDT_GIT_REVISION_OVERRIDE}")
else()
    find_package(Git QUIET)
endif()
if(FNVDT_GIT_REVISION STREQUAL "unknown" AND Git_FOUND)
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" -C "${CMAKE_CURRENT_SOURCE_DIR}"
            rev-parse --short=12 HEAD
        OUTPUT_VARIABLE FNVDT_GIT_REVISION
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
        RESULT_VARIABLE FNVDT_GIT_REVISION_RESULT
    )
    if(NOT FNVDT_GIT_REVISION_RESULT EQUAL 0)
        set(FNVDT_GIT_REVISION "unknown")
    else()
        execute_process(
            COMMAND "${GIT_EXECUTABLE}" -C "${CMAKE_CURRENT_SOURCE_DIR}"
                status --porcelain --untracked-files=all
            OUTPUT_VARIABLE FNVDT_GIT_STATUS
            OUTPUT_STRIP_TRAILING_WHITESPACE
            ERROR_QUIET
        )
        if(NOT FNVDT_GIT_STATUS STREQUAL "")
            string(APPEND FNVDT_GIT_REVISION "-dirty")
        endif()
    endif()
endif()

configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/Version.hpp.in"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/Version.hpp"
    @ONLY
)

add_library(FNVDisplayTweaks SHARED
    fnvdt/Compatibility.cpp
    fnvdt/Diagnostics.cpp
    fnvdt/DisplayTweaks.cpp
    fnvdt/INIUtils.cpp
    fnvdt/main.cpp
    fnvdt/SafeWrite.cpp
)

target_include_directories(FNVDisplayTweaks PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/fnvdt"
    "${CMAKE_CURRENT_SOURCE_DIR}/nvse"
    "${CMAKE_CURRENT_BINARY_DIR}/generated"
)

target_compile_options(FNVDisplayTweaks PRIVATE
    /W4
    /O2
    /Oi
    /Oy-
    /permissive-
    /std:c++latest
)

target_link_libraries(FNVDisplayTweaks PRIVATE
    d3d9
)

target_link_options(FNVDisplayTweaks PRIVATE
    /DYNAMICBASE:NO
)

set_target_properties(FNVDisplayTweaks PROPERTIES
    PREFIX ""
    OUTPUT_NAME "FNVDisplayTweaks"
)

add_library(FNVDisplayTweaksGeometryTests OBJECT
    tests/GeometryTests.cpp
)

target_include_directories(FNVDisplayTweaksGeometryTests PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

target_compile_options(FNVDisplayTweaksGeometryTests PRIVATE
    /W4
    /permissive-
    /std:c++latest
)

add_dependencies(FNVDisplayTweaks FNVDisplayTweaksGeometryTests)
