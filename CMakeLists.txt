cmake_minimum_required(VERSION 3.20)

project(IAVis)
enable_testing()

if (CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    set(IAVis_IS_TOP_LEVEL ON)
else ()
    set(IAVis_IS_TOP_LEVEL OFF)
endif ()

set(IAVis_ROOT "${CMAKE_CURRENT_LIST_DIR}" CACHE INTERNAL "")

if (TARGET libauxid)
    message(STATUS "IAVis: Using external LibAuxid provided by parent project")
else ()
    message(STATUS "IAVis: Building standalone, using local LibAuxid submodule")
    if (NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/libauxid/CMakeLists.txt")
        message(FATAL_ERROR "LibAuxid submodule missing! Run: git submodule update --init --recursive")
    endif ()
    add_subdirectory(libauxid)
endif ()

auxid_setup_project()

option(IAVis_BUILD_EXAMPLES "Build examples" ${IAVis_IS_TOP_LEVEL})

include(cmake/find_deps.cmake)

add_subdirectory(src)

if (IAVis_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif ()
