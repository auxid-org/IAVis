add_library(IAVis STATIC
        cpp/context.cpp
        cpp/pipelines.cpp
        cpp/scene.cpp
        cpp/geometry.cpp
        cpp/texture.cpp
        cpp/material.cpp
        cpp/entity.cpp
)

target_include_directories(IAVis PUBLIC
    $<BUILD_INTERFACE:${IAVis_ROOT}/include>
    $<INSTALL_INTERFACE:include>
)
target_include_directories(IAVis PRIVATE hpp)

target_link_libraries(IAVis PUBLIC
        libauxid
        auxid_platform_standard
)

target_link_libraries(IAVis PRIVATE
        glm
        IAGHI
)

