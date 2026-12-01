cmake_minimum_required(VERSION 3.21)
project(keel_json VERSION 1.1.0 LANGUAGES CXX)

option(KEEL_JSON_NO_EXCEPTIONS_RTTI "Compile keel_json without C++ exceptions and RTTI" OFF)
option(KEEL_JSON_WARNINGS_AS_ERRORS "Treat compiler warnings as errors in keel_json" ${PROJECT_IS_TOP_LEVEL})
option(KEEL_JSON_BUILD_TESTS "Build keel_json unit tests and header purity checks" ${PROJECT_IS_TOP_LEVEL})

if(NOT TARGET keel::keel)
    find_package(keel QUIET CONFIG)
endif()
if(NOT TARGET keel::keel)
    include(FetchContent)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../keel/CMakeLists.txt" AND NOT DEFINED FETCHCONTENT_SOURCE_DIR_KEEL)
        set(FETCHCONTENT_SOURCE_DIR_KEEL "${CMAKE_CURRENT_SOURCE_DIR}/../keel" CACHE PATH "Local keel checkout")
    endif()
    if(KEEL_JSON_NO_EXCEPTIONS_RTTI)
        set(KEEL_NO_EXCEPTIONS_RTTI ON CACHE BOOL "" FORCE)
    endif()
    FetchContent_Declare(
        keel
        GIT_REPOSITORY https://github.com/keelcpp/keel.git
        GIT_TAG        1ab4765c8c79f29ee2e705061829ead5deb243df
    )
    FetchContent_MakeAvailable(keel)
endif()

add_library(keel_json STATIC
    src/error.cpp
    src/parser.cpp
    src/value.cpp
    src/writer.cpp
)
add_library(keel::json ALIAS keel_json)

target_link_libraries(keel_json PUBLIC keel::keel)
target_compile_features(keel_json PUBLIC cxx_std_20)
set_target_properties(keel_json PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF
    POSITION_INDEPENDENT_CODE ON
)

target_include_directories(keel_json PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)

if(MSVC)
    target_compile_options(keel_json PRIVATE /W4 /utf-8)
    if(KEEL_JSON_WARNINGS_AS_ERRORS)
        target_compile_options(keel_json PRIVATE /WX)
    endif()
    if(KEEL_JSON_NO_EXCEPTIONS_RTTI)
        string(REGEX REPLACE "/EH[a-z]+" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
        string(REGEX REPLACE "/GR" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
        target_compile_options(keel_json PUBLIC /EHs-c- /GR-)
        target_compile_definitions(keel_json PUBLIC _HAS_EXCEPTIONS=0)
    endif()
else()
    target_compile_options(keel_json PRIVATE -Wall -Wextra -Wpedantic)
    if(KEEL_JSON_WARNINGS_AS_ERRORS)
        target_compile_options(keel_json PRIVATE -Werror)
    endif()
    if(KEEL_JSON_NO_EXCEPTIONS_RTTI)
        target_compile_options(keel_json PUBLIC -fno-exceptions -fno-rtti)
    endif()
endif()

if(KEEL_JSON_BUILD_TESTS)
    enable_testing()
endif()

if(COMMAND keel_enforce_guidelines)
    keel_enforce_guidelines(keel_json
        SCOPE ALL
        BAN_STL ON
        BAN_RAW_INTS ALL
        BAN_RAW_FLOATS ALL
        ALLOW_STDEXCEPT OFF
        HEADERS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/include"
        STANDALONE_HEADERS ${KEEL_JSON_BUILD_TESTS}
        TEST_NAME test_guidelines_headers
        WARNINGS OFF
    )
endif()

include(CMakePackageConfigHelpers)
install(TARGETS keel_json EXPORT keel_jsonTargets
    ARCHIVE DESTINATION lib
    LIBRARY DESTINATION lib
    RUNTIME DESTINATION bin
)
install(DIRECTORY include/keel DESTINATION include)
install(EXPORT keel_jsonTargets
    FILE keel_jsonTargets.cmake
    NAMESPACE keel::
    DESTINATION lib/cmake/keel_json
)
configure_package_config_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/keel_jsonConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/keel_jsonConfig.cmake"
    INSTALL_DESTINATION lib/cmake/keel_json
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/keel_jsonConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMinorVersion
)
install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/keel_jsonConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/keel_jsonConfigVersion.cmake"
    DESTINATION lib/cmake/keel_json
)

if(KEEL_JSON_BUILD_TESTS)
    enable_testing()

    add_executable(test_json tests/test_json.cpp)
    target_link_libraries(test_json PRIVATE keel::json)
    if(MSVC)
        target_compile_options(test_json PRIVATE /W4 /utf-8)
        if(KEEL_JSON_WARNINGS_AS_ERRORS)
            target_compile_options(test_json PRIVATE /WX)
        endif()
    else()
        target_compile_options(test_json PRIVATE -Wall -Wextra -Wpedantic)
        if(KEEL_JSON_WARNINGS_AS_ERRORS)
            target_compile_options(test_json PRIVATE -Werror)
        endif()
    endif()
    if(COMMAND keel_enforce_guidelines)
        keel_enforce_guidelines(test_json
            SCOPE ALL
            BAN_STL ON
            BAN_RAW_INTS ALL
            BAN_RAW_FLOATS ALL
            ALLOW_STDEXCEPT OFF
            WARNINGS OFF
        )
    endif()
    add_test(NAME test_json COMMAND test_json)

    get_target_property(KEEL_CORE_INC_DIRS keel::keel INTERFACE_INCLUDE_DIRECTORIES)
    set(KEEL_CORE_INC_CLEAN "")
    foreach(IDIR IN LISTS KEEL_CORE_INC_DIRS)
        string(REGEX REPLACE "\\$<BUILD_INTERFACE:([^>]+)>" "\\1" IDIR_STRIPPED "${IDIR}")
        if(NOT IDIR_STRIPPED MATCHES "\\$<INSTALL_INTERFACE:" AND EXISTS "${IDIR_STRIPPED}")
            list(APPEND KEEL_CORE_INC_CLEAN "${IDIR_STRIPPED}")
        endif()
    endforeach()
    string(REPLACE ";" "|" KEEL_DEP_INC_JOINED "${KEEL_CORE_INC_CLEAN}")
    string(REPLACE ";" "|" KEEL_STD_INC_JOINED "${CMAKE_CXX_STANDARD_INCLUDE_DIRECTORIES}")

    add_test(
        NAME test_header_purity
        COMMAND ${CMAKE_COMMAND}
            "-DKEEL_INCLUDE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/include"
            "-DKEEL_DEP_INC_DIRS=${KEEL_DEP_INC_JOINED}"
            "-DCOMPILER_PATH=${CMAKE_CXX_COMPILER}"
            "-DCOMPILER_ID=${CMAKE_CXX_COMPILER_ID}"
            "-DSTD_INC_DIRS=${KEEL_STD_INC_JOINED}"
            "-DCMAKE_BINARY_DIR=${CMAKE_CURRENT_BINARY_DIR}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckHeaderPurity.cmake"
    )
endif()
