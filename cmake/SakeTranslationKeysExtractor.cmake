# Extracts the translation keys of the sources (the literals of juce::translate, TRANS, and NEEDS_TRANS) of Sake and of
# the JUCE modules of its user interface, in the order of the sources (same approach as Partiels).
# Usage: cmake -DKEYS_FILE=<keys_file> [-DQUOTED_KEY_LIST=ON] -P cmake/SakeTranslationKeysExtractor.cmake (from the
# source directory)
file(GLOB_RECURSE TranslationSourceFiles
    ${CMAKE_CURRENT_SOURCE_DIR}/source/app/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/source/app/*.h
    ${CMAKE_CURRENT_SOURCE_DIR}/source/core/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/source/core/*.h
    ${CMAKE_CURRENT_SOURCE_DIR}/dependencies/JUCE/modules/juce_gui_basics/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/dependencies/JUCE/modules/juce_gui_basics/*.h
)
list(SORT TranslationSourceFiles)

if(NOT DEFINED KEYS_FILE OR "${KEYS_FILE}" STREQUAL "")
    message(FATAL_ERROR "KEYS_FILE is required. Usage: cmake -DKEYS_FILE=<keys_file> -P cmake/SakeTranslationKeysExtractor.cmake")
endif()

get_filename_component(_out_dir "${KEYS_FILE}" DIRECTORY)
if(NOT "${_out_dir}" STREQUAL "")
    file(MAKE_DIRECTORY "${_out_dir}")
endif()
file(WRITE "${KEYS_FILE}" "")
if(NOT DEFINED QUOTED_KEY_LIST)
    set(QUOTED_KEY_LIST OFF)
endif()

set(TranslationKeyList "")
foreach(TranslationSourceFile IN ITEMS ${TranslationSourceFiles})
    file(READ "${TranslationSourceFile}" TranslationSourceFileContent)
    # Match calls like juce::translate("...") while allowing escaped quotes inside the literal.
    string(REGEX MATCHALL "(juce::translate|TRANS|NEEDS_TRANS)[ \\t\\r\\n]*\\(\"([^\"\\\\]|\\\\.)*\"" JuceTranslationCalls "${TranslationSourceFileContent}")
    foreach(JuceTranslationCall IN ITEMS ${JuceTranslationCalls})
        string(FIND "${JuceTranslationCall}" "\"" TranslationKeyStart)
        string(FIND "${JuceTranslationCall}" "\"" TranslationKeyEnd REVERSE)
        math(EXPR TranslationKeyStart "${TranslationKeyStart}+1")
        math(EXPR TranslationKeyLength "${TranslationKeyEnd}-${TranslationKeyStart}")
        string(SUBSTRING "${JuceTranslationCall}" ${TranslationKeyStart} ${TranslationKeyLength} TranslationKey)
        list(FIND TranslationKeyList "${TranslationKey}" Index)
        if(Index EQUAL "-1")
            if(QUOTED_KEY_LIST)
                file(APPEND "${KEYS_FILE}" "\"${TranslationKey}\"\n")
            else()
                file(APPEND "${KEYS_FILE}" "${TranslationKey}\n")
            endif()
            list(APPEND TranslationKeyList "${TranslationKey}")
        endif()
    endforeach()
endforeach()
