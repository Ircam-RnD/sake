set(SAKE_TESTS_SOURCES
    SakeTestUtils.h
    SakeTestUtils.cpp
    SakeTestMain.cpp
    SakeLlamaTests.cpp
    SakeCliTests.cpp
    )
# The unit tests are in the sources of the core (compiled with SAKE_UNIT_TESTS), and the integration tests (command line,
# RAG models) are in this directory with the utilities of the tests
sake_add_core_library(sake_core_tests OBJECT)
target_compile_definitions(sake_core_tests PRIVATE SAKE_UNIT_TESTS=1)
target_include_directories(sake_core_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_executable(sake_tests ${SAKE_TESTS_SOURCES} ${SAKE_CLI_SOURCES})
# The sources are grouped by directory in the IDEs
source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR} PREFIX "tests" FILES ${SAKE_TESTS_SOURCES})
target_include_directories(sake_tests PRIVATE ${PROJECT_SOURCE_DIR}/source/cli)
target_link_libraries(sake_tests
    PRIVATE
        sake_core_tests
        juce::juce_recommended_warning_flags
    )
target_compile_definitions(sake_tests PRIVATE SAKE_TESTS_RESOURCES_DIRECTORY="${CMAKE_CURRENT_SOURCE_DIR}/resources" SAKE_APPLICATION_COLLECTIONS_DIRECTORY="${PROJECT_SOURCE_DIR}/resources/collections")
set_target_properties(sake_tests PROPERTIES FOLDER "sake")
sake_enable_xcode_full_warnings(sake_tests)

# One test per category of juce::UnitTest. The tests of the Llama category need the RAG models: they are skipped
# (with a message) when the models are not found (see SakeTestUtils.cpp).
foreach(SAKE_TEST_CATEGORY IN ITEMS Base Ast Resource Rag Models Collection Evaluation Images Mcp Server Clients LoginItem Settings Service Download Repository Process Sources Applications Cli Llama)
    add_test(NAME Sake.${SAKE_TEST_CATEGORY} COMMAND sake_tests --category ${SAKE_TEST_CATEGORY})
    # A test that blocks fails (with its output) instead of blocking the CI: each category takes a few seconds, except
    # the Llama category, which takes about 40 seconds on 10 CPU cores and about 10 minutes on the CPU of the macOS runners
    if(SAKE_TEST_CATEGORY STREQUAL "Llama")
        set_tests_properties(Sake.${SAKE_TEST_CATEGORY} PROPERTIES TIMEOUT 2400)
    else()
        set_tests_properties(Sake.${SAKE_TEST_CATEGORY} PROPERTIES TIMEOUT 300)
    endif()
endforeach()

# The extension of Claude Desktop is tested with Node.js, if it is installed (Claude Desktop ships its own Node.js)
find_program(SAKE_NODE_EXECUTABLE node)
if(SAKE_NODE_EXECUTABLE)
    add_test(NAME Sake.Bundle COMMAND ${SAKE_NODE_EXECUTABLE} --test ${CMAKE_CURRENT_SOURCE_DIR}/SakeBundleTests.js)
    set_tests_properties(Sake.Bundle PROPERTIES TIMEOUT 300 ENVIRONMENT "SAKE_MCPB_DIRECTORY=${CMAKE_BINARY_DIR}/mcpb;SAKE_MCPB_FILE=${CMAKE_BINARY_DIR}/Sake.mcpb")
else()
    message(STATUS "Node.js is not found: the tests of the extension of Claude Desktop are disabled")
endif()
