set(SRC_FILES
    "cpp/main.cpp"
)

add_executable(iavis-unlit-cube ${SRC_FILES})

target_link_libraries(iavis-unlit-cube PRIVATE
        IAVis
        glm::glm
        SDL3::SDL3
)