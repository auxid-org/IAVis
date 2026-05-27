set(SRC_FILES
    "cpp/main.cpp"
)

add_executable(iavis-lights ${SRC_FILES})

set_target_properties(iavis-lights PROPERTIES CXX_SCAN_FOR_MODULES ON)

target_link_libraries(iavis-lights PRIVATE
        IAVis
        glm::glm
        SDL3::SDL3
)