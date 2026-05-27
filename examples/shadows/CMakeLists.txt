add_executable(iavis-shadows
        cpp/main.cpp
)

set_target_properties(iavis-shadows PROPERTIES CXX_SCAN_FOR_MODULES ON)

target_link_libraries(iavis-shadows PRIVATE IAVis glm::glm SDL3::SDL3)
target_include_directories(iavis-shadows PRIVATE cpp)

target_compile_definitions(iavis-shadows PRIVATE SDL_MAIN_HANDLED)

