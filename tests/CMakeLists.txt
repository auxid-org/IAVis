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
    set_tests_properties(IAVisPictureTests PROPERTIES SKIP_RETURN_CODE 77)
endif ()
