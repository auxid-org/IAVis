# -----------------------------------------------------------------------------
# IAVisCore: Pure CPU spatial primitives, Camera2D, Morton FlatBvh, SDF Text
# -----------------------------------------------------------------------------
if (IAVis_BUILD_CORE)
    add_library(IAVisCore STATIC
            cpp/spatial.cpp
            cpp/text.cpp
            cpp/scene2d.cpp
    )
    add_library(IAVis::Core ALIAS IAVisCore)

    target_include_directories(IAVisCore PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/hpp"
    )

    target_sources(IAVisCore
            PUBLIC FILE_SET iavis_core_modules TYPE CXX_MODULES
            BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}"
            FILES
                modules/iavis-spatial.cppm
                modules/iavis-text.cppm
                modules/iavis-scene2d.cppm
    )

    set_target_properties(IAVisCore PROPERTIES CXX_SCAN_FOR_MODULES ON)
    target_link_libraries(IAVisCore PUBLIC libauxid)

    if (EMSCRIPTEN)
        # -pthread (or its absence, with AUXID_WASM_THREADS=OFF) comes from the libauxid target.
        target_compile_options(IAVisCore PUBLIC -msimd128)
    endif ()

    if (CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND WIN32)
        target_link_libraries(IAVisCore PRIVATE stdc++exp)
    endif ()
endif ()

# -----------------------------------------------------------------------------
# IAVisCanvas2D: GPU-driven 2D Canvas renderer over IAGHI (WGSL & GLSL 450)
# -----------------------------------------------------------------------------
if (IAVis_BUILD_CANVAS2D)
    if (NOT TARGET IAVisCore)
        message(FATAL_ERROR "IAVis_BUILD_CANVAS2D requires IAVis_BUILD_CORE=ON")
    endif ()

    add_library(IAVisCanvas2D STATIC
            cpp/canvas2d.cpp
    )
    add_library(IAVis::Canvas2D ALIAS IAVisCanvas2D)

    target_include_directories(IAVisCanvas2D PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/hpp"
    )

    target_sources(IAVisCanvas2D
            PUBLIC FILE_SET iavis_canvas2d_modules TYPE CXX_MODULES
            BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}"
            FILES
                modules/iavis-canvas2d.cppm
    )

    set_target_properties(IAVisCanvas2D PROPERTIES CXX_SCAN_FOR_MODULES ON)
    target_link_libraries(IAVisCanvas2D PUBLIC IAVisCore IAGHI)

    if (EMSCRIPTEN OR IAGHI_BACKEND_WEBGPU)
        target_compile_definitions(IAVisCanvas2D PRIVATE IAVIS_BACKEND_WEBGPU=1)
    endif ()

    if (CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND WIN32)
        target_link_libraries(IAVisCanvas2D PRIVATE stdc++exp)
    endif ()
endif ()

# -----------------------------------------------------------------------------
# IAVis (3D): 3D renderer over IAGHI (GLSL 450 on Vulkan, WGSL on WebGPU)
# -----------------------------------------------------------------------------
if (IAVis_BUILD_3D)
    set(IAVIS_MODULE_FILES
            modules/iavis-definitions.cppm
            modules/iavis-internal.cppm
            modules/iavis.cppm
    )

    add_library(IAVis STATIC
            cpp/context.cpp
            cpp/pipelines.cpp
            cpp/scene.cpp
            cpp/geometry.cpp
            cpp/texture.cpp
            cpp/material.cpp
            cpp/entity.cpp
    )
    add_library(IAVis::IAVis ALIAS IAVis)

    target_sources(IAVis
            PUBLIC FILE_SET iavis_modules TYPE CXX_MODULES
            BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}"
            FILES ${IAVIS_MODULE_FILES}
    )

    set_target_properties(IAVis PROPERTIES CXX_SCAN_FOR_MODULES ON)

    target_link_libraries(IAVis PUBLIC libauxid)
    if (TARGET IAVisCore)
        target_link_libraries(IAVis PUBLIC IAVisCore)
    endif ()
    if (TARGET IAVisCanvas2D)
        target_link_libraries(IAVis PUBLIC IAVisCanvas2D)
    endif ()

    target_link_libraries(IAVis PRIVATE
            glm
            IAGHI
    )

    if (EMSCRIPTEN OR IAGHI_BACKEND_WEBGPU)
        target_compile_definitions(IAVis PRIVATE IAVIS_BACKEND_WEBGPU=1)
    endif ()

    if (CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND WIN32)
        target_link_libraries(IAVis PRIVATE stdc++exp)
    endif ()
endif ()
