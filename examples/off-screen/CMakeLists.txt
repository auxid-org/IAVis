set(SRC_FILES
    "cpp/main.cpp"
)

add_executable(iavis-off-screen ${SRC_FILES})

set_target_properties(iavis-off-screen PROPERTIES CXX_SCAN_FOR_MODULES ON)

target_link_libraries(iavis-off-screen PRIVATE
        IAVis
        glm::glm
        SDL3::SDL3
)