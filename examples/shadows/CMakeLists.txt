set(SRC_FILES
    "cpp/main.cpp"
)

add_executable(iavis-shadows ${SRC_FILES})

set_target_properties(iavis-shadows PROPERTIES CXX_SCAN_FOR_MODULES ON)

target_link_libraries(iavis-shadows PRIVATE
        IAVis
        iamath
        SDL3::SDL3
)