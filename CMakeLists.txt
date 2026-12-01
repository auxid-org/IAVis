cmake_minimum_required(VERSION 3.28)

project(IAVis)
enable_testing()

if (CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    set(IAVis_IS_TOP_LEVEL ON)
else ()
    set(IAVis_IS_TOP_LEVEL OFF)
endif ()

set(IAVis_ROOT "${CMAKE_CURRENT_LIST_DIR}" CACHE INTERNAL "")

if(NOT CMAKE_CXX_COMPILER_CLANG_SCAN_DEPS)
  get_filename_component(_iavis_clang_bin "${CMAKE_CXX_COMPILER}" DIRECTORY)
  if(EXISTS "${_iavis_clang_bin}/clang-scan-deps${CMAKE_EXECUTABLE_SUFFIX}")
    set(CMAKE_CXX_COMPILER_CLANG_SCAN_DEPS
        "${_iavis_clang_bin}/clang-scan-deps${CMAKE_EXECUTABLE_SUFFIX}"
        CACHE FILEPATH "Clang module dependency scanner" FORCE)
  endif()
endif()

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

include(cmake/docs.cmake)

# On Emscripten the 3D renderer is on for a standalone build (its sample) and off for a parent
# project that only wants Canvas2D.
if (EMSCRIPTEN)
    set(_iavis_default_3d ${IAVis_IS_TOP_LEVEL})
else ()
    set(_iavis_default_3d ON)
endif ()
set(_iavis_default_examples ${IAVis_IS_TOP_LEVEL})

option(IAVis_BUILD_CORE "Build IAVisCore (CPU spatial, Camera2D, FlatBvh, SDF text)" ON)
option(IAVis_BUILD_CANVAS2D "Build IAVisCanvas2D (GPU-driven 2D canvas over IAGHI)" ON)
option(IAVis_BUILD_3D "Build the IAVis 3D renderer" ${_iavis_default_3d})
option(IAVis_BUILD_TESTS "Build IAVis unit tests" ${IAVis_IS_TOP_LEVEL})
option(IAVis_BUILD_EXAMPLES "Build examples" ${_iavis_default_examples})

include(cmake/find_deps.cmake)

add_subdirectory(src)

if (IAVis_BUILD_TESTS AND IAVis_BUILD_CORE AND NOT EMSCRIPTEN)
    add_subdirectory(tests)
endif ()

if (IAVis_BUILD_EXAMPLES AND (IAVis_BUILD_3D OR (EMSCRIPTEN AND IAVis_BUILD_CANVAS2D)))
    add_subdirectory(examples)
endif ()
