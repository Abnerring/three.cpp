# Build the WGSL reader and SPIR-V writer directly from the Dawn source archive.
include(FetchContent)

set(THREECPP_TINT_ARCHIVE_DIR "" CACHE PATH "Directory with the pinned Tint and Abseil ZIP archives")
function(threecpp_tint_archive name file url sha)
    string(TOUPPER "${name}" upper)
    if(FETCHCONTENT_SOURCE_DIR_${upper})
        message(FATAL_ERROR "Unverified source override is not allowed for ${name}; use THREECPP_TINT_ARCHIVE_DIR")
    endif()
    if(THREECPP_TINT_ARCHIVE_DIR)
        set(url "${THREECPP_TINT_ARCHIVE_DIR}/${file}")
        if(NOT EXISTS "${url}")
            message(FATAL_ERROR "Missing pinned Tint archive: ${url}")
        endif()
    endif()
    FetchContent_Declare(${name} URL "${url}" URL_HASH "SHA256=${sha}"
        DOWNLOAD_EXTRACT_TIMESTAMP FALSE SOURCE_SUBDIR _threecpp_no_auto_add)
endfunction()

threecpp_tint_archive(threecpp_tint dawn-e233c2.zip
    https://codeload.github.com/google/dawn/zip/e233c20776f58353e0bcdfd8e7c6490f98bbb3c8
    7d572e310be71aedc2b20336b2fd9c83f87fc60999c1e2552b7744c13651ec9a)
# Use the upstream Abseil archive from the same day as the Tint revision.
threecpp_tint_archive(threecpp_tint_abseil abseil-60f173.zip
    https://codeload.github.com/abseil/abseil-cpp/zip/60f173160384d96c690ecd29728105ad95ee665c
    601bc97c066f1437430768d486f37b2cd04d4e8d9e04dc213367308c5d039f4c)

if(NOT TARGET SPIRV-Tools-static OR NOT EXISTS "${threecpp_spirv_headers_SOURCE_DIR}/include/spirv/unified1/spirv.h")
    message(FATAL_ERROR "Native Tint requires the pinned SPIRV-Tools target and headers from NativeEssl.cmake")
endif()
if(NOT TARGET SPIRV-Headers)
    # NativeEssl gives SPIRV-Tools the include directory without adding the headers project.
    add_library(SPIRV-Headers INTERFACE)
    target_include_directories(SPIRV-Headers INTERFACE "${threecpp_spirv_headers_SOURCE_DIR}/include")
endif()
FetchContent_MakeAvailable(threecpp_tint threecpp_tint_abseil)

set(BUILD_SHARED_LIBS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(ABSL_BUILD_TESTING OFF)
set(ABSL_ENABLE_INSTALL OFF)
set(ABSL_PROPAGATE_CXX_STD ON)
add_subdirectory("${threecpp_tint_abseil_SOURCE_DIR}" "${threecpp_tint_abseil_BINARY_DIR}" EXCLUDE_FROM_ALL)

set(TINT_ROOT_SOURCE_DIR "${threecpp_tint_SOURCE_DIR}")
set(TINT_SPIRV_HEADERS_DIR "${threecpp_spirv_headers_SOURCE_DIR}")
set(TINT_SPIRV_TOOLS_DIR "${threecpp_spirv_tools_SOURCE_DIR}")
set(TINT_BUILD_WGSL_READER ON)
set(TINT_BUILD_SPV_WRITER ON)
foreach(component GLSL_VALIDATOR GLSL_WRITER HLSL_WRITER IR_BINARY MSL_WRITER NULL_WRITER
        SPV_READER WGSL_WRITER MESA CMD_TOOLS TESTS BENCHMARKS FUZZERS FUZZER_VULKAN_SUPPORT AS_OTHER_OS)
    set(TINT_BUILD_${component} OFF)
endforeach()
set(TINT_ENABLE_INSTALL OFF)
set(DAWN_BUILD_PROTOBUF OFF)
set(DAWN_ENABLE_RTTI ON)
set(DAWN_WERROR OFF)
foreach(sanitizer ASAN MSAN TSAN UBSAN)
    set(DAWN_ENABLE_${sanitizer} OFF)
endforeach()

if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    set(COMPILER_IS_GNU ON)
    set(COMPILER_IS_LIKE_GNU ON)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    if(MSVC)
        set(COMPILER_IS_CLANG_CL ON)
    else()
        set(COMPILER_IS_CLANG ON)
        set(COMPILER_IS_LIKE_GNU ON)
    endif()
endif()
include("${threecpp_tint_SOURCE_DIR}/src/cmake/DawnCompilerExtraFlags.cmake")

# Tint shares the assertion and logging utilities with Dawn.
add_library(dawn_shared_utils STATIC
    "${threecpp_tint_SOURCE_DIR}/src/utils/assert.cc"
    "${threecpp_tint_SOURCE_DIR}/src/utils/log.cc")
target_include_directories(dawn_shared_utils PUBLIC "${threecpp_tint_SOURCE_DIR}")
target_compile_definitions(dawn_shared_utils PUBLIC DAWN_HAVE_UTILS_BUILD_CONFIG
    "$<$<NOT:$<CONFIG:Release,RelWithDebInfo,MinSizeRel>>:DAWN_ENABLE_ASSERTS>")
if(WIN32)
    target_compile_definitions(dawn_shared_utils PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN)
elseif(ANDROID)
    target_link_libraries(dawn_shared_utils PRIVATE log)
endif()
common_compile_options(dawn_shared_utils)
add_subdirectory("${threecpp_tint_SOURCE_DIR}/src/tint" "${threecpp_tint_BINARY_DIR}" EXCLUDE_FROM_ALL)

set(threecpp_root "${CMAKE_CURRENT_LIST_DIR}/../..")
add_library(threecpp_tint_native STATIC "${threecpp_root}/src/renderers/vulkan/VulkanWgslCompiler.cpp")
target_include_directories(threecpp_tint_native PUBLIC "${threecpp_root}/src")
target_compile_features(threecpp_tint_native PUBLIC cxx_std_20)
target_link_libraries(threecpp_tint_native PRIVATE
    tint_lang_wgsl_reader tint_lang_spirv_writer tint_api_helpers dawn_shared_utils absl::strings SPIRV-Tools-static)
target_compile_definitions(threecpp_tint_native PUBLIC THREECPP_HAS_NATIVE_TINT=1)
