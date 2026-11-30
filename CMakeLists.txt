cmake_minimum_required(VERSION 3.25)

# macOS 14 is the minimum version: the Metal backend of llama.cpp aborts on macOS 12 and 13 (ggml-org/llama.cpp#16266)
set(CMAKE_OSX_DEPLOYMENT_TARGET "14.0" CACHE STRING "Minimum macOS version")
project(Sake VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

option(SAKE_BUILD_TESTS "Build the tests of Sake" ON)

include(cmake/SakeDependencies.cmake)
include(cmake/SakeXcodeWarnings.cmake)
include(cmake/SakeThirdPartyLicenses.cmake)

### JUCE ###
# The JUCE modules are compiled once in a static library shared by all the targets of Sake (the core, the
# applications and the tests), so that their definitions and include directories are propagated to the consumers.
add_library(sake_juce STATIC)
target_link_libraries(sake_juce
    PRIVATE
        juce::juce_core
        juce::juce_cryptography
        juce::juce_events
        juce::juce_data_structures
        juce::juce_graphics
        juce::juce_gui_basics
        juce::juce_gui_extra
    PUBLIC
        juce::juce_recommended_config_flags
    )
target_compile_definitions(sake_juce
    PUBLIC
        JUCE_STANDALONE_APPLICATION=1
        JUCE_USE_CURL=0
        JUCE_WEB_BROWSER=0
        JUCE_MODAL_LOOPS_PERMITTED=0
        JUCE_STRICT_REFCOUNTEDPOINTER=1
    INTERFACE
        $<TARGET_PROPERTY:sake_juce,COMPILE_DEFINITIONS>
    )
target_include_directories(sake_juce INTERFACE $<TARGET_PROPERTY:sake_juce,INCLUDE_DIRECTORIES>)
# The comparisons of HarfBuzz (juce_graphics) are ambiguous in C++20 for Clang 14 (the Clang of the Ubuntu CI)
target_compile_options(sake_juce PRIVATE $<$<CXX_COMPILER_ID:Clang,AppleClang>:-Wno-ambiguous-reversed-operator>)
set_target_properties(sake_juce PROPERTIES FOLDER "dependencies")
# The module sources are grouped in the IDEs (JUCE_ENABLE_MODULE_SOURCE_GROUPS): the juce_add_* functions mark the
# headers of the modules as not compiled, which must be done here since sake_juce is a plain library
_juce_fixup_module_source_groups()

### cpp-httplib ###
# The MCP server uses the cpp-httplib library of llama.cpp, which is already linked through llama-common (linking it
# again makes the macOS linker warn about duplicates): this interface library gives its include directory and the
# definitions it is compiled with to the targets that include it (the core and its unit tests).
add_library(sake_httplib INTERFACE)
target_include_directories(sake_httplib INTERFACE ${PROJECT_SOURCE_DIR}/dependencies/llama.cpp/vendor/cpp-httplib)
target_compile_definitions(sake_httplib INTERFACE CPPHTTPLIB_FORM_URL_ENCODED_PAYLOAD_MAX_LENGTH=1048576 CPPHTTPLIB_LISTEN_BACKLOG=512 CPPHTTPLIB_REQUEST_URI_MAX_LENGTH=32768 CPPHTTPLIB_TCP_NODELAY=1)

### Core ###
set(SAKE_CORE_SOURCES
    source/core/SakeBase.h
    source/core/SakeBase.cpp
    source/core/SakeAst.h
    source/core/SakeAst.cpp
    source/core/SakeResource.h
    source/core/SakeResource.cpp
    source/core/SakeRag.h
    source/core/SakeRag.cpp
    source/core/SakeLlama.h
    source/core/SakeLlama.cpp
    source/core/SakeModels.h
    source/core/SakeModels.cpp
    source/core/SakeCollection.h
    source/core/SakeCollection.cpp
    source/core/SakeEvaluation.h
    source/core/SakeEvaluation.cpp
    source/core/SakeMcp.h
    source/core/SakeMcp.cpp
    source/core/SakeServer.h
    source/core/SakeServer.cpp
    source/core/SakeClients.h
    source/core/SakeClients.cpp
    source/core/SakeLoginItem.h
    source/core/SakeLoginItem.cpp
    source/core/SakeSettings.h
    source/core/SakeSettings.cpp
    source/core/SakeService.h
    source/core/SakeService.cpp
    source/core/SakeDownload.h
    source/core/SakeDownload.cpp
    source/core/SakeRepository.h
    source/core/SakeRepository.cpp
    source/core/SakeProcess.h
    source/core/SakeProcess.cpp
    source/core/SakeSources.h
    source/core/SakeSources.cpp
    source/core/SakeApplications.h
    source/core/SakeApplications.cpp
    source/core/SakeImages.h
    source/core/SakeImages.cpp
    )
# The paths are absolute, since the library of the tests is created in the tests directory
list(TRANSFORM SAKE_CORE_SOURCES PREPEND ${CMAKE_CURRENT_SOURCE_DIR}/)
# The sources are grouped by directory in the IDEs
source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR}/source PREFIX "source" FILES ${SAKE_CORE_SOURCES})

# Creates a library of the core: the static library used by the applications, or the object library of the tests, whose
# sources contain their unit tests (SAKE_UNIT_TESTS). The object files of an object library are always linked, so that
# the static instances of the tests are registered.
function(sake_add_core_library target type)
    add_library(${target} ${type} ${SAKE_CORE_SOURCES})
    target_include_directories(${target} PUBLIC ${PROJECT_SOURCE_DIR}/source/core)
    target_link_libraries(${target}
        PUBLIC
            sake_juce
            vendor::nlohmann
        PRIVATE
            # hnswlib is only used by the implementation of the engine (SakeRag.cpp)
            hnswlib::hnswlib
            # llama.cpp is only used by the implementation of the llama.cpp backends (SakeLlama.cpp)
            llama
            llama-common
            sake_httplib
            md4c
            md4c-html
            juce::juce_recommended_warning_flags
        )
    target_compile_definitions(${target} PUBLIC SAKE_VERSION="${PROJECT_VERSION}")
    set_target_properties(${target} PROPERTIES FOLDER "sake")
    sake_enable_xcode_full_warnings(${target})
endfunction()

sake_add_core_library(sake_core STATIC)

### Command line ###
# The commands are in a library used by sake-cli (the tests compile them with the core of the tests)
set(SAKE_CLI_SOURCES
    source/cli/SakeCli.h
    source/cli/SakeCli.cpp
    )
list(TRANSFORM SAKE_CLI_SOURCES PREPEND ${CMAKE_CURRENT_SOURCE_DIR}/)
add_library(sake_cli STATIC ${SAKE_CLI_SOURCES})
source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR}/source PREFIX "source" FILES ${SAKE_CLI_SOURCES})
target_include_directories(sake_cli PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/source/cli)
target_link_libraries(sake_cli PUBLIC sake_core PRIVATE juce::juce_recommended_warning_flags)
set_target_properties(sake_cli PROPERTIES FOLDER "sake")
sake_enable_xcode_full_warnings(sake_cli)

add_executable(sake-cli source/cli/SakeCliMain.cpp)
source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR}/source PREFIX "source" FILES source/cli/SakeCliMain.cpp)
target_link_libraries(sake-cli PRIVATE sake_cli juce::juce_recommended_warning_flags)
set_target_properties(sake-cli PROPERTIES FOLDER "sake")
sake_enable_xcode_full_warnings(sake-cli)

### Application ###
# The application has no window and no Dock icon on macOS (LSUIElement): it shows an icon in the menu bar
set(SAKE_APP_SOURCES
    source/app/SakeWindow.h
    source/app/SakeWindow.cpp
    source/app/SakeLookAndFeel.h
    source/app/SakeLookAndFeel.cpp
    source/app/SakeIconButton.h
    source/app/SakeIconButton.cpp
    source/app/SakeMenuItem.h
    source/app/SakeMenuItem.cpp
    source/app/SakeTooltipWindow.h
    source/app/SakeTooltipWindow.cpp
    source/app/SakeMenuRow.h
    source/app/SakeMenuRow.cpp
    source/app/SakeNumberField.h
    source/app/SakeNumberField.cpp
    source/app/SakeTable.h
    source/app/SakeTable.cpp
    source/app/SakeNativeWindow.h
    source/app/SakeNativeWindow.cpp
    source/app/SakeMarkdownView.h
    source/app/SakeMarkdownView.cpp
    source/app/SakeAbout.h
    source/app/SakeAbout.cpp
    source/app/SakeSearchTester.h
    source/app/SakeSearchTester.cpp
    source/app/SakeEvaluator.h
    source/app/SakeEvaluator.cpp
    source/app/SakeUpdater.h
    source/app/SakeUpdater.cpp
    source/app/SakePanel.h
    source/app/SakePanel.cpp
    source/app/SakeTrayIcon.h
    source/app/SakeTrayIcon.cpp
    source/app/SakeApplication.h
    source/app/SakeApplication.cpp
    source/app/SakeApplicationMain.cpp
    )
# The native features of the windows (NSVisualEffectView, window levels) are implemented in Objective-C++ on macOS
if(APPLE)
    list(APPEND SAKE_APP_SOURCES source/app/SakeNativeWindow.mm)
endif()
# The extension of Claude Desktop (MCP Bundle): a zip archive of the manifest, of the icon, and of the Node.js bridge
set(SAKE_MCPB_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/mcpb)
set(SAKE_MCPB_FILE ${CMAKE_CURRENT_BINARY_DIR}/Sake.mcpb)
configure_file(source/mcpb/manifest.json.in ${SAKE_MCPB_DIRECTORY}/manifest.json @ONLY)
configure_file(source/mcpb/server/index.js ${SAKE_MCPB_DIRECTORY}/server/index.js COPYONLY)
configure_file(resources/icon-512.png ${SAKE_MCPB_DIRECTORY}/icon.png COPYONLY)
add_custom_command(OUTPUT ${SAKE_MCPB_FILE}
    COMMAND ${CMAKE_COMMAND} -E tar cf ${SAKE_MCPB_FILE} --format=zip manifest.json icon.png server/index.js
    WORKING_DIRECTORY ${SAKE_MCPB_DIRECTORY}
    DEPENDS ${SAKE_MCPB_DIRECTORY}/manifest.json ${SAKE_MCPB_DIRECTORY}/icon.png ${SAKE_MCPB_DIRECTORY}/server/index.js
    COMMENT "Packaging Sake.mcpb")
add_custom_target(sake_mcpb ALL DEPENDS ${SAKE_MCPB_FILE} SOURCES source/mcpb/manifest.json.in source/mcpb/server/index.js)
set_target_properties(sake_mcpb PROPERTIES FOLDER "sake")

# The resources of the application: the icons of the panel (from Partiels), the icon of the menu bar or of the
# notification area, the icon and the text of the window "About Sake", and the translations (with the text of the window
# "About Sake" in each language, About<Language>.txt)
juce_add_binary_data(sake_binary_data HEADER_NAME "SakeBinaryData.h" NAMESPACE SakeBinaryData SOURCES
    resources/icons/Cancel.svg
    resources/icons/Clipboard.svg
    resources/icons/Edit.svg
    resources/icons/Info.svg
    resources/icons/Link.svg
    resources/icons/Plus.svg
    resources/icons/Settings.svg
    resources/icon-tray.svg
    resources/icon-512.png
    resources/About.txt
    resources/translations/French.txt
    resources/translations/AboutFrench.txt
    )
set_target_properties(sake_binary_data PROPERTIES FOLDER "sake")

juce_add_gui_app(Sake
    PRODUCT_NAME "Sake"
    VERSION ${PROJECT_VERSION}
    COMPANY_NAME "Ircam"
    BUNDLE_ID "fr.ircam.sake"
    ICON_BIG ${CMAKE_CURRENT_SOURCE_DIR}/resources/icon.png
    PLIST_TO_MERGE "<plist><dict><key>LSUIElement</key><true/><key>CFBundleLocalizations</key><array><string>en</string><string>fr</string></array></dict></plist>"
    )
target_sources(Sake PRIVATE ${SAKE_APP_SOURCES})
source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR}/source PREFIX "source" FILES ${SAKE_APP_SOURCES})
target_link_libraries(Sake PRIVATE sake_core sake_binary_data juce::juce_recommended_warning_flags)
# md4c renders the Markdown of the chunks in the search tester (SakeMarkdownView.cpp): it is already linked by sake_core
# (a private dependency of a static library), so only its headers are added
target_include_directories(Sake PRIVATE $<TARGET_PROPERTY:md4c,INTERFACE_INCLUDE_DIRECTORIES>)
set_target_properties(Sake PROPERTIES FOLDER "sake")
# The command line is next to the executable of the application (in Contents/Helpers on macOS), so that the application
# configures the stdio clients with its bridge (sake-cli mcp), and the extension of Claude Desktop is in its resources
add_dependencies(Sake sake-cli sake_mcpb)
if(APPLE)
    add_custom_command(TARGET Sake POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:sake-cli> $<TARGET_BUNDLE_CONTENT_DIR:Sake>/Helpers/sake-cli
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${SAKE_MCPB_FILE} $<TARGET_BUNDLE_CONTENT_DIR:Sake>/Resources/Sake.mcpb
        COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_BINARY_DIR}/Licenses $<TARGET_BUNDLE_CONTENT_DIR:Sake>/Resources/Licenses)
else()
    add_custom_command(TARGET Sake POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:sake-cli> $<TARGET_FILE_DIR:Sake>
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${SAKE_MCPB_FILE} $<TARGET_FILE_DIR:Sake>/Sake.mcpb)
endif()
# The collections shipped with the application (resources/collections) are in the Collections directory of its resources
# (next to its executable on Windows and Linux): they are copied again at each build, so that the application has the
# documents of the sources even when it is not linked again (and the removed files are removed)
set(SAKE_COLLECTIONS_DIR ${CMAKE_CURRENT_SOURCE_DIR}/resources/collections)
file(GLOB_RECURSE SAKE_COLLECTIONS_FILES CONFIGURE_DEPENDS ${SAKE_COLLECTIONS_DIR}/*)
if(APPLE)
    set(SAKE_COLLECTIONS_DESTINATION $<TARGET_BUNDLE_CONTENT_DIR:Sake>/Resources/Collections)
else()
    set(SAKE_COLLECTIONS_DESTINATION $<TARGET_FILE_DIR:Sake>/Collections)
endif()
add_custom_target(sake_collections ALL
    COMMAND ${CMAKE_COMMAND} -E rm -rf ${SAKE_COLLECTIONS_DESTINATION}
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${SAKE_COLLECTIONS_DIR} ${SAKE_COLLECTIONS_DESTINATION}
    SOURCES ${SAKE_COLLECTIONS_FILES})
# The application depends on the copy, so that building it alone (for instance the scheme Sake of Xcode) copies them,
# before its bundle is signed
add_dependencies(Sake sake_collections)
source_group(TREE ${SAKE_COLLECTIONS_DIR} PREFIX "collections" FILES ${SAKE_COLLECTIONS_FILES})
set_target_properties(sake_collections PROPERTIES FOLDER "sake")
sake_enable_xcode_full_warnings(Sake)

### Licenses ###
set(SAKE_LICENSES_DIR ${CMAKE_CURRENT_BINARY_DIR}/Licenses)
file(MAKE_DIRECTORY ${SAKE_LICENSES_DIR})
file(COPY_FILE ${CMAKE_CURRENT_SOURCE_DIR}/LICENSE ${SAKE_LICENSES_DIR}/LICENSE.txt ONLY_IF_DIFFERENT)
sake_generate_third_party_licenses(${SAKE_LICENSES_DIR}/ThirdPartyLicenses.txt)

### Translations ###
# The keys are the literals of juce::translate in the sources of Sake and of the JUCE modules of the user interface (the
# texts of the command line, of the responses of the MCP tools, and of the reports are not translated). The translation
# files (resources/translations) are embedded in the application, which loads the one of the preferred language of the
# user. SakeUpdateTranslationFrench writes the file completed with the new keys (with empty translations) and without
# the obsolete ones in the build directory, to copy into resources/translations once translated, and
# SakeCheckTranslations fails if a translation is missing, obsolete, duplicated, or empty (also checked by the CI).
set(SAKE_TRANSLATION_KEYS_FILE ${CMAKE_CURRENT_BINARY_DIR}/Translations/TranslationKeys.txt)
add_custom_target(SakeExtractTranslationKeys
    COMMAND ${CMAKE_COMMAND} -DKEYS_FILE=${SAKE_TRANSLATION_KEYS_FILE} -DQUOTED_KEY_LIST=ON -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/SakeTranslationKeysExtractor.cmake
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} VERBATIM)
add_custom_target(SakeUpdateTranslationFrench
    COMMAND ${CMAKE_COMMAND} -DKEYS_FILE=${SAKE_TRANSLATION_KEYS_FILE} -DTRANS_FILE=${CMAKE_CURRENT_SOURCE_DIR}/resources/translations/French.txt -DOUT_FILE=${CMAKE_CURRENT_BINARY_DIR}/Translations/French.txt -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/SakeTranslationKeysUpdater.cmake
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} VERBATIM)
add_dependencies(SakeUpdateTranslationFrench SakeExtractTranslationKeys)
add_custom_target(SakeCheckTranslations
    COMMAND ${CMAKE_COMMAND} -DKEYS_FILE=${SAKE_TRANSLATION_KEYS_FILE} -DTRANS_FILE=${CMAKE_CURRENT_SOURCE_DIR}/resources/translations/French.txt -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/SakeTranslationKeysChecker.cmake
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} VERBATIM)
add_dependencies(SakeCheckTranslations SakeExtractTranslationKeys)
set_target_properties(SakeExtractTranslationKeys SakeUpdateTranslationFrench SakeCheckTranslations PROPERTIES FOLDER "sake")

### Installers ###
include(cmake/SakePackaging.cmake)

### Format ###
find_program(CLANG_FORMAT_EXE "clang-format")
if(CLANG_FORMAT_EXE)
    file(GLOB_RECURSE SAKE_FORMAT_FILES
        ${CMAKE_CURRENT_SOURCE_DIR}/source/*.h
        ${CMAKE_CURRENT_SOURCE_DIR}/source/*.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/*.h
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cpp
        )
    add_custom_target(SakeApplyFormat COMMAND ${CLANG_FORMAT_EXE} -i --style=file ${SAKE_FORMAT_FILES} VERBATIM)
    add_custom_target(SakeCheckFormat COMMAND ${CLANG_FORMAT_EXE} --dry-run --Werror --style=file ${SAKE_FORMAT_FILES} VERBATIM)
endif()

### Tests ###
if(SAKE_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
