set(SRC_FILES
    "cpp/main.cpp"
)

add_executable(iavis-off-screen ${SRC_FILES})

target_link_libraries(iavis-off-screen PRIVATE
        IAVis
        glm::glm
        SDL3::SDL3
)