set(IAVIS_TEST_SOURCES
    "cpp/main.cpp"
    "cpp/iavis-spatial_test.cpp"
    "cpp/iavis-text_test.cpp"
    "cpp/iavis-scene2d_test.cpp"
)

add_executable(IAVisTestSuite ${IAVIS_TEST_SOURCES})
target_link_libraries(IAVisTestSuite PRIVATE libauxid IAVisCore)
set_target_properties(IAVisTestSuite PROPERTIES CXX_SCAN_FOR_MODULES ON)

if (CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND WIN32)
    target_link_libraries(IAVisTestSuite PRIVATE stdc++exp)
endif ()
if (CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_link_options(IAVisTestSuite PRIVATE "LINKER:--allow-multiple-definition")
endif ()

add_test(NAME IAVisTestSuite COMMAND IAVisTestSuite)
