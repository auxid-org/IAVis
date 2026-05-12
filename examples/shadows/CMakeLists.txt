add_executable(iavis-shadows
        cpp/main.cpp
)

target_link_libraries(iavis-shadows PRIVATE IAVis glm::glm SDL3::SDL3)
target_include_directories(iavis-shadows PRIVATE cpp)

target_compile_definitions(iavis-shadows PRIVATE SDL_MAIN_HANDLED)

set_target_properties(iavis-shadows PROPERTIES
        CXX_STANDARD 20
        CXX_STANDARD_REQUIRED ON
)
