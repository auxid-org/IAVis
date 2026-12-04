add_executable(iavis-webgpu-cube
    cpp/main.cpp
)

set_target_properties(iavis-webgpu-cube PROPERTIES
    CXX_SCAN_FOR_MODULES ON
    SUFFIX ".mjs"
)

# main.cpp includes <webgpu/webgpu.h> itself, so it links IAGHI, which carries the emdawnwebgpu port
# flags. IAVis links IAGHI privately and would only pass them on through IAVisCanvas2D.
target_link_libraries(iavis-webgpu-cube PRIVATE IAVis IAGHI glm::glm)

target_link_options(iavis-webgpu-cube PRIVATE
    -sMODULARIZE=1
    -sEXPORT_ES6=1
    -sEXPORT_NAME=createCubeSample
    -sALLOW_MEMORY_GROWTH=1
    -sNO_EXIT_RUNTIME=1
    -sENVIRONMENT=web,worker
    "-sEXPORTED_FUNCTIONS=_main,_malloc,_free"
)

# Copy the page and the JS helpers on every build (a POST_BUILD step would miss edits that don't
# relink the WASM).
add_custom_target(iavis-webgpu-cube-page ALL
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/index.html"
        "$<TARGET_FILE_DIR:iavis-webgpu-cube>/iavis-webgpu-cube.html"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${PROJECT_SOURCE_DIR}/web/iavis-canvas/index.js"
        "$<TARGET_FILE_DIR:iavis-webgpu-cube>/iavis-canvas.js"
    COMMENT "Copying iavis-webgpu-cube.html and iavis-canvas.js"
)
add_dependencies(iavis-webgpu-cube-page iavis-webgpu-cube)
