# Generates the file gathering the copyright notices and the license terms of the third-party software distributed with
# Sake (same approach as Partiels). The license texts are read from the submodules so that the file follows their
# updates. Update this file when a dependency (or a library included in a dependency) is added or removed.

# Appends a dependency and its license texts to the output file.
# NAME: the name of the dependency.
# LICENSE: the SPDX identifier (or a short description) of the license.
# URL: the website of the dependency (optional).
# FILES: the files containing the license texts, relative to the source directory (optional).
# TEXT: a license text used when the dependency does not provide a license file (optional).
# BEGIN/END: the markers delimiting the license text in the first file (optional).
function(sake_append_third_party_license OUTPUT_FILE)
    cmake_parse_arguments(ARG "" "NAME;LICENSE;URL;TEXT;BEGIN;END" "FILES" ${ARGN})
    string(REPEAT "=" 80 SAKE_SEPARATOR)
    file(APPEND ${OUTPUT_FILE} "${SAKE_SEPARATOR}\n${ARG_NAME} (${ARG_LICENSE})\n")
    if(ARG_URL)
        file(APPEND ${OUTPUT_FILE} "${ARG_URL}\n")
    endif()
    file(APPEND ${OUTPUT_FILE} "${SAKE_SEPARATOR}\n\n")
    foreach(LICENSE_FILE IN LISTS ARG_FILES)
        set(LICENSE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/${LICENSE_FILE}")
        if(NOT EXISTS "${LICENSE_PATH}")
            message(FATAL_ERROR "Third-party license file not found: ${LICENSE_PATH}")
        endif()
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${LICENSE_PATH}")
        file(READ "${LICENSE_PATH}" LICENSE_CONTENT)
        if(ARG_BEGIN)
            string(FIND "${LICENSE_CONTENT}" "${ARG_BEGIN}" BEGIN_POSITION)
            string(FIND "${LICENSE_CONTENT}" "${ARG_END}" END_POSITION)
            if(BEGIN_POSITION EQUAL -1 OR END_POSITION LESS_EQUAL BEGIN_POSITION)
                message(FATAL_ERROR "Third-party license markers not found in: ${LICENSE_PATH}")
            endif()
            math(EXPR LENGTH "${END_POSITION} - ${BEGIN_POSITION}")
            string(SUBSTRING "${LICENSE_CONTENT}" ${BEGIN_POSITION} ${LENGTH} LICENSE_CONTENT)
            unset(ARG_BEGIN)
        endif()
        string(STRIP "${LICENSE_CONTENT}" LICENSE_CONTENT)
        file(APPEND ${OUTPUT_FILE} "${LICENSE_CONTENT}\n\n")
    endforeach()
    if(ARG_TEXT)
        file(APPEND ${OUTPUT_FILE} "${ARG_TEXT}\n\n")
    endif()
endfunction()

# Generates the file gathering the licenses of the third-party software distributed with Sake.
function(sake_generate_third_party_licenses OUTPUT_FILE)
    file(WRITE ${OUTPUT_FILE} "Sake is free software distributed under the GNU Affero General Public License v3 (AGPL-3.0), see LICENSE.txt.\n\n")
    file(APPEND ${OUTPUT_FILE} "Sake includes the following third-party software. Their copyright notices and license terms are reproduced below.\n\n")

    set(JUCE_MODULES "dependencies/JUCE/modules")
    set(LLAMA_VENDOR "dependencies/llama.cpp/vendor")

    sake_append_third_party_license(${OUTPUT_FILE} NAME "JUCE" LICENSE "AGPL-3.0-only, used under the AGPL-3.0" URL "https://juce.com"
        FILES "dependencies/JUCE/LICENSE.md")
    sake_append_third_party_license(${OUTPUT_FILE} NAME "zlib (included in JUCE)" LICENSE "Zlib" URL "https://zlib.net"
        FILES "${JUCE_MODULES}/juce_core/zip/zlib/LICENSE")
    # The libraries included in juce_graphics (used to decode, reduce, and encode the images of the documentation)
    sake_append_third_party_license(${OUTPUT_FILE} NAME "HarfBuzz (included in JUCE)" LICENSE "MIT" URL "https://harfbuzz.github.io"
        FILES "${JUCE_MODULES}/juce_graphics/fonts/harfbuzz/COPYING")
    sake_append_third_party_license(${OUTPUT_FILE} NAME "SheenBidi (included in JUCE)" LICENSE "Apache-2.0" URL "https://github.com/Tehreer/SheenBidi"
        FILES "${JUCE_MODULES}/juce_graphics/unicode/sheenbidi/LICENSE")
    sake_append_third_party_license(${OUTPUT_FILE} NAME "LunaSVG (included in JUCE)" LICENSE "MIT" URL "https://github.com/sammycage/lunasvg"
        FILES "${JUCE_MODULES}/juce_graphics/drawables/lunasvg/LICENSE")
    sake_append_third_party_license(${OUTPUT_FILE} NAME "PlutoVG (included in JUCE)" LICENSE "MIT" URL "https://github.com/sammycage/plutovg"
        FILES "${JUCE_MODULES}/juce_graphics/drawables/lunasvg/plutovg/LICENSE")
    sake_append_third_party_license(${OUTPUT_FILE} NAME "libpng (included in JUCE)" LICENSE "libpng-2.0" URL "http://www.libpng.org"
        FILES "${JUCE_MODULES}/juce_graphics/image_formats/pnglib/LICENSE")
    sake_append_third_party_license(${OUTPUT_FILE} NAME "Independent JPEG Group's JPEG software (included in JUCE) - This software is based in part on the work of the Independent JPEG Group" LICENSE "IJG" URL "https://www.ijg.org"
        FILES "${JUCE_MODULES}/juce_graphics/image_formats/jpglib/README" BEGIN "LEGAL ISSUES\n============" END "REFERENCES\n==========")
    sake_append_third_party_license(${OUTPUT_FILE} NAME "libwebp (included in JUCE)" LICENSE "BSD-3-Clause" URL "https://chromium.googlesource.com/webm/libwebp"
        FILES "${JUCE_MODULES}/juce_graphics/image_formats/libwebp/COPYING" "${JUCE_MODULES}/juce_graphics/image_formats/libwebp/PATENTS")
    sake_append_third_party_license(${OUTPUT_FILE} NAME "llama.cpp (including ggml)" LICENSE "MIT" URL "https://github.com/ggml-org/llama.cpp"
        FILES "dependencies/llama.cpp/LICENSE")
    sake_append_third_party_license(${OUTPUT_FILE} NAME "cpp-httplib (included in llama.cpp)" LICENSE "MIT" URL "https://github.com/yhirose/cpp-httplib"
        FILES "${LLAMA_VENDOR}/cpp-httplib/LICENSE")
    # The copy of JSON for Modern C++ included in llama.cpp only contains the SPDX header of the license
    sake_append_third_party_license(${OUTPUT_FILE} NAME "JSON for Modern C++ (included in llama.cpp)" LICENSE "MIT" URL "https://github.com/nlohmann/json"
        TEXT "MIT License\n\nCopyright (c) 2013-2025 Niels Lohmann\n\nPermission is hereby granted, free of charge, to any person obtaining a copy\nof this software and associated documentation files (the \"Software\"), to deal\nin the Software without restriction, including without limitation the rights\nto use, copy, modify, merge, publish, distribute, sublicense, and/or sell\ncopies of the Software, and to permit persons to whom the Software is\nfurnished to do so, subject to the following conditions:\n\nThe above copyright notice and this permission notice shall be included in all\ncopies or substantial portions of the Software.\n\nTHE SOFTWARE IS PROVIDED \"AS IS\", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR\nIMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,\nFITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE\nAUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER\nLIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,\nOUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE\nSOFTWARE.")
    sake_append_third_party_license(${OUTPUT_FILE} NAME "md4c" LICENSE "MIT" URL "https://github.com/mity/md4c"
        FILES "dependencies/md4c/LICENSE.md")
    sake_append_third_party_license(${OUTPUT_FILE} NAME "hnswlib" LICENSE "Apache-2.0" URL "https://github.com/nmslib/hnswlib"
        FILES "dependencies/hnswlib/LICENSE")

    string(REPEAT "=" 80 SAKE_SEPARATOR)
    file(APPEND ${OUTPUT_FILE} "${SAKE_SEPARATOR}\nPublic domain software\n${SAKE_SEPARATOR}\n\n")
    file(APPEND ${OUTPUT_FILE} "The following software included in llama.cpp is released into the public domain:\n")
    file(APPEND ${OUTPUT_FILE} "- subprocess.h by Neil Henning (https://github.com/sheredom/subprocess.h)\n")
endfunction()
