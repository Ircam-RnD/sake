# The dependencies are Git submodules in the dependencies directory (clone with --recursive, or run git submodule update --init --recursive).
# JUCE, llama.cpp, md4c and hnswlib use the forks and the commits of Partiels, so that the RAG engine behaves and
# scores like the reference implementation.

foreach(SAKE_SUBMODULE IN ITEMS JUCE llama.cpp md4c hnswlib)
    if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/dependencies/${SAKE_SUBMODULE}/CMakeLists.txt")
        message(FATAL_ERROR "The submodule dependencies/${SAKE_SUBMODULE} is missing: run git submodule update --init --recursive")
    endif()
endforeach()

### JUCE ###
# The sources of the JUCE modules are grouped by module in the IDEs
set(JUCE_ENABLE_MODULE_SOURCE_GROUPS ON CACHE BOOL "Enable source groups for the JUCE modules" FORCE)
add_subdirectory(dependencies/JUCE)

### llama.cpp ###
set(BUILD_SHARED_LIBS OFF CACHE BOOL "ggml: build shared libraries" FORCE)
set(GGML_NATIVE OFF CACHE BOOL "ggml: optimize the build for the current system" FORCE)
set(GGML_METAL_EMBED_LIBRARY ON CACHE BOOL "ggml: embed Metal library" FORCE)
set(GGML_OPENMP OFF CACHE BOOL "ggml: use OpenMP" FORCE)
set(GGML_CCACHE OFF CACHE BOOL "ggml: use ccache" FORCE)
if(APPLE)
    set(GGML_BLAS OFF CACHE BOOL "ggml: use BLAS" FORCE)
endif()
set(GGML_CPU ON CACHE BOOL "ggml: enable CPU backend" FORCE)
set(LLAMA_BUILD_COMMON ON CACHE BOOL "llama: build common utils library" FORCE)
set(LLAMA_BUILD_MTMD OFF CACHE BOOL "llama: build tools/mtmd library standalone" FORCE)
set(LLAMA_BUILD_TESTS OFF CACHE BOOL "llama: build tests" FORCE)
set(LLAMA_BUILD_EXAMPLES OFF CACHE BOOL "llama: build examples" FORCE)
set(LLAMA_BUILD_TOOLS OFF CACHE BOOL "llama: build tools" FORCE)
set(LLAMA_BUILD_SERVER OFF CACHE BOOL "llama: build server" FORCE)
set(LLAMA_HTTPLIB OFF CACHE BOOL "llama: httplib for downloading functionality" FORCE)
set(LLAMA_OPENSSL OFF CACHE BOOL "llama: use openssl to support HTTPS" FORCE)
# The warnings of the third-party libraries are not fixed in Sake (-Wpedantic reports the compound literals of ggml)
set(LLAMA_ALL_WARNINGS OFF CACHE BOOL "llama: enable all compiler warnings" FORCE)
add_subdirectory(dependencies/llama.cpp EXCLUDE_FROM_ALL)
if(MSVC AND TARGET cpp-httplib)
    # MSBuild ignores the /w of cpp-httplib and adds its default warning level (D9025: overriding '/W1' with '/w'),
    # whereas /W0 replaces it
    get_target_property(SAKE_HTTPLIB_OPTIONS cpp-httplib COMPILE_OPTIONS)
    list(TRANSFORM SAKE_HTTPLIB_OPTIONS REPLACE "^/w$" "/W0")
    set_target_properties(cpp-httplib PROPERTIES COMPILE_OPTIONS "${SAKE_HTTPLIB_OPTIONS}")
endif()

### md4c ###
set(BUILD_MD2HTML_EXECUTABLE OFF CACHE BOOL "Whether to compile the md2html executable" FORCE)
set(BUILD_HTML_LIBRARY ON CACHE BOOL "Whether to compile the HTML renderer library" FORCE)
add_subdirectory(dependencies/md4c EXCLUDE_FROM_ALL)

### hnswlib ###
set(HNSWLIB_EXAMPLES OFF CACHE BOOL "Build examples and tests." FORCE)
add_subdirectory(dependencies/hnswlib EXCLUDE_FROM_ALL)

# The warnings of the third-party libraries are not fixed in Sake (same options as Partiels)
function(sake_set_third_party_options)
    foreach(target IN LISTS ARGN)
        if(NOT TARGET ${target})
            continue()
        endif()
        if(CMAKE_GENERATOR STREQUAL "Xcode")
            target_compile_options(${target} PRIVATE -Wno-shorten-64-to-32 -Wno-implicit-float-conversion -Wno-shadow-field-in-constructor -Wno-missing-noreturn -Wno-unused-parameter -Wno-unused-function)
            set_target_properties(${target} PROPERTIES XCODE_ATTRIBUTE_GCC_WARN_64_TO_32_BIT_CONVERSION "NO")
            set_target_properties(${target} PROPERTIES STATIC_LIBRARY_OPTIONS "-no_warning_for_no_symbols")
        elseif(MSVC)
            # /Zc:__cplusplus: llama.cpp checks __cplusplus for C++20 (u8 literals of type char8_t), which MSVC leaves
            # at 199711L by default
            target_compile_options(${target} PRIVATE /wd4005 /wd4068 /wd4244 /wd4305 $<$<COMPILE_LANGUAGE:CXX>:/Zc:__cplusplus>)
        else()
            target_compile_options(${target} PRIVATE -Wno-unused-function -Wno-unused-parameter)
        endif()
        set_target_properties(${target} PROPERTIES FOLDER "dependencies")
    endforeach()
endfunction()
sake_set_third_party_options(llama ggml ggml-base ggml-cpu ggml-metal ggml-blas llama-common llama-common-base cpp-httplib md4c md4c-html)
