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
    "-sEXPORTED_RUNTIME_METHODS=HEAPU32,HEAP32,HEAPF32"
)

# Copy the page and the JS helpers on every build (a POST_BUILD step would miss edits that don't
# relink the WASM).
add_custom_target(iavis-webgpu-canvas2d-page ALL
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/index.html"
        "$<TARGET_FILE_DIR:iavis-webgpu-canvas2d>/iavis-webgpu-canvas2d.html"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${PROJECT_SOURCE_DIR}/web/iavis-canvas/index.js"
        "$<TARGET_FILE_DIR:iavis-webgpu-canvas2d>/iavis-canvas.js"
    COMMENT "Copying iavis-webgpu-canvas2d.html and iavis-canvas.js"
)
add_dependencies(iavis-webgpu-canvas2d-page iavis-webgpu-canvas2d)
