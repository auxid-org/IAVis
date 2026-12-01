add_executable(iavis-webgpu-canvas2d
    cpp/main.cpp
)

set_target_properties(iavis-webgpu-canvas2d PROPERTIES
    CXX_SCAN_FOR_MODULES ON
    SUFFIX ".mjs"
)

target_link_libraries(iavis-webgpu-canvas2d PRIVATE IAVisCanvas2D)

target_link_options(iavis-webgpu-canvas2d PRIVATE
    -sMODULARIZE=1
    -sEXPORT_ES6=1
    -sEXPORT_NAME=createCanvas2DSample
    -sALLOW_MEMORY_GROWTH=1
    -sNO_EXIT_RUNTIME=1
    -sENVIRONMENT=web,worker
    "-sEXPORTED_FUNCTIONS=_main,_malloc,_free"
    "-sEXPORTED_RUNTIME_METHODS=HEAPU32"
)

add_custom_command(TARGET iavis-webgpu-canvas2d POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/index.html"
        "$<TARGET_FILE_DIR:iavis-webgpu-canvas2d>/iavis-webgpu-canvas2d.html"
    COMMENT "Copying iavis-webgpu-canvas2d.html"
)
