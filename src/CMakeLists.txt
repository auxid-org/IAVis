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

target_sources(IAVis
        PUBLIC FILE_SET iavis_modules TYPE CXX_MODULES
        BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}"
        FILES ${IAVIS_MODULE_FILES}
)

set_target_properties(IAVis PROPERTIES CXX_SCAN_FOR_MODULES ON)

target_link_libraries(IAVis PUBLIC libauxid)

target_link_libraries(IAVis PRIVATE
        glm
        IAGHI
)

if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND WIN32)
    target_link_libraries(IAVis PRIVATE stdc++exp)
endif()
