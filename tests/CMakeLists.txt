set(IAVIS_TEST_SOURCES
    "cpp/main.cpp"
    "cpp/iavis-spatial_test.cpp"
    "cpp/iavis-text_test.cpp"
    "cpp/iavis-scene2d_test.cpp"
)

add_executable(IAVisTestSuite ${IAVIS_TEST_SOURCES})
target_link_libraries(IAVisTestSuite PRIVATE libauxid libauxid-test IAVisCore)
set_target_properties(IAVisTestSuite PROPERTIES CXX_SCAN_FOR_MODULES ON)

add_test(NAME IAVisTestSuite COMMAND IAVisTestSuite)

if (IAVis_BUILD_3D AND NOT IAGHI_BACKEND_WEBGPU)
    add_executable(IAVisPictureTests cpp/picture_tests.cpp)
    target_link_libraries(IAVisPictureTests PRIVATE libauxid libauxid-test iamath IAVis)
    set_target_properties(IAVisPictureTests PROPERTIES CXX_SCAN_FOR_MODULES ON)
    add_test(NAME IAVisPictureTests COMMAND IAVisPictureTests)
    set_tests_properties(IAVisPictureTests PROPERTIES
        SKIP_RETURN_CODE 77
        # What the validation layer says is a mistake, also if the picture is right.
        FAIL_REGULAR_EXPRESSION "\\[Validation\\];validation layer .* not found")
endif ()

if (TARGET IAVisCanvas2D AND NOT IAGHI_BACKEND_WEBGPU)
    add_executable(IAVisCanvas2DTests cpp/canvas2d_tests.cpp)
    target_link_libraries(IAVisCanvas2DTests PRIVATE libauxid libauxid-test IAVisCanvas2D)
    set_target_properties(IAVisCanvas2DTests PROPERTIES CXX_SCAN_FOR_MODULES ON)
    add_test(NAME IAVisCanvas2DTests COMMAND IAVisCanvas2DTests)
    set_tests_properties(IAVisCanvas2DTests PROPERTIES
        SKIP_RETURN_CODE 77
        # What the validation layer says is a mistake, also if the picture is right.
        FAIL_REGULAR_EXPRESSION "\\[Validation\\];validation layer .* not found")
endif ()
