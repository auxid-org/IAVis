set(SRC_FILES
    "cpp/main.cpp"
)

add_executable(iavis-unlit-cube ${SRC_FILES})

set_target_properties(iavis-unlit-cube PROPERTIES CXX_SCAN_FOR_MODULES ON)

target_link_libraries(iavis-unlit-cube PRIVATE
        IAVis
        glm::glm
        SDL3::SDL3
)