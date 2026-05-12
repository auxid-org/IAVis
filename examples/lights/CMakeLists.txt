set(SRC_FILES
    "cpp/main.cpp"
)

add_executable(iavis-lights ${SRC_FILES})

target_link_libraries(iavis-lights PRIVATE
        IAVis
        glm::glm
        SDL3::SDL3
)