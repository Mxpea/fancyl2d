cmake_minimum_required(VERSION 3.21)

if(POLICY CMP0091)
    cmake_policy(SET CMP0091 NEW)
endif()

if(APPLE AND NOT DEFINED CMAKE_OSX_DEPLOYMENT_TARGET)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS deployment version")
endif()

project(fancyl2d_native LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_C_VISIBILITY_PRESET hidden)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)

if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

option(FL2D_BUILD_TESTS "Build the OpenGL 3.3 Core smoke test executable" OFF)
set(FL2D_CUBISM_FRAMEWORK_DIR "" CACHE PATH "Optional local CubismNativeFramework directory")
set(FL2D_CUBISM_CORE_INCLUDE_DIR "" CACHE PATH "Optional local directory containing Live2DCubismCore.h")

# --- Pinned upstream dependencies (never committed to git) ---
set(FL2D_FRAMEWORK_TAG "5-r.6")
set(FL2D_FRAMEWORK_URL "https://github.com/Live2D/CubismNativeFramework/archive/refs/tags/${FL2D_FRAMEWORK_TAG}.zip")
set(FL2D_FRAMEWORK_SHA256 "c358a0cdb6fbff880938220cb2552cc71f9d850c12578a6963da0ae3c9aebfac")

set(FL2D_CORE_SDK_TAG "5-r.6")
set(FL2D_CORE_SDK_URL "https://cubism.live2d.com/sdk-native/bin/CubismSdkForNative-${FL2D_CORE_SDK_TAG}.zip")
set(FL2D_CORE_SDK_SHA256 "bfe9bf89cdced9b4a2dbc354441efdf5cf64e5a27504e303a91a1aef019b6423")
set(FL2D_CORE_HEADER_SHA256 "6f1802780d1eb36ff39705e0764f9eeed9b41c313a13ac155270c6f4ad51d53f")

# --- Resolve CubismNativeFramework ---
if(FL2D_CUBISM_FRAMEWORK_DIR AND EXISTS "${FL2D_CUBISM_FRAMEWORK_DIR}/src/CubismFramework.cpp")
    set(FRAMEWORK_ROOT "${FL2D_CUBISM_FRAMEWORK_DIR}")
    message(STATUS "Using local CubismNativeFramework: ${FRAMEWORK_ROOT}")
else()
    set(FRAMEWORK_DEPS_DIR "${CMAKE_BINARY_DIR}/_deps/cubism-framework")
    set(FRAMEWORK_ROOT "${FRAMEWORK_DEPS_DIR}/CubismNativeFramework-${FL2D_FRAMEWORK_TAG}")
    if(NOT EXISTS "${FRAMEWORK_ROOT}/src/CubismFramework.cpp")
        set(FRAMEWORK_ZIP "${CMAKE_BINARY_DIR}/_deps/CubismNativeFramework-${FL2D_FRAMEWORK_TAG}.zip")
        message(STATUS "Downloading CubismNativeFramework ${FL2D_FRAMEWORK_TAG}...")
        file(MAKE_DIRECTORY "${FRAMEWORK_DEPS_DIR}")
        file(DOWNLOAD "${FL2D_FRAMEWORK_URL}" "${FRAMEWORK_ZIP}"
            EXPECTED_HASH "SHA256=${FL2D_FRAMEWORK_SHA256}"
            SHOW_PROGRESS)
        file(ARCHIVE_EXTRACT INPUT "${FRAMEWORK_ZIP}" DESTINATION "${FRAMEWORK_DEPS_DIR}")
        file(REMOVE "${FRAMEWORK_ZIP}")
    endif()
    message(STATUS "Using downloaded CubismNativeFramework: ${FRAMEWORK_ROOT}")
endif()

# --- Resolve Live2DCubismCore.h (header only; NEVER statically linked) ---
if(FL2D_CUBISM_CORE_INCLUDE_DIR AND EXISTS "${FL2D_CUBISM_CORE_INCLUDE_DIR}/Live2DCubismCore.h")
    set(CORE_INCLUDE_DIR "${FL2D_CUBISM_CORE_INCLUDE_DIR}")
    message(STATUS "Using local Live2DCubismCore.h from: ${CORE_INCLUDE_DIR}")
else()
    set(CORE_INCLUDE_DIR "${CMAKE_BINARY_DIR}/_deps/cubism-core")
    set(CORE_HEADER "${CORE_INCLUDE_DIR}/Live2DCubismCore.h")
    if(NOT EXISTS "${CORE_HEADER}")
        set(CORE_ZIP "${CMAKE_BINARY_DIR}/_deps/CubismSdkForNative-${FL2D_CORE_SDK_TAG}.zip")
        set(CORE_EXTRACT_DIR "${CMAKE_BINARY_DIR}/_deps/cubism-core-tmp")
        message(STATUS "Downloading CubismSdkForNative ${FL2D_CORE_SDK_TAG} for Live2DCubismCore.h...")
        file(MAKE_DIRECTORY "${CORE_INCLUDE_DIR}")
        file(DOWNLOAD "${FL2D_CORE_SDK_URL}" "${CORE_ZIP}"
            EXPECTED_HASH "SHA256=${FL2D_CORE_SDK_SHA256}"
            SHOW_PROGRESS)
        file(REMOVE_RECURSE "${CORE_EXTRACT_DIR}")
        file(MAKE_DIRECTORY "${CORE_EXTRACT_DIR}")
        file(ARCHIVE_EXTRACT INPUT "${CORE_ZIP}"
            DESTINATION "${CORE_EXTRACT_DIR}"
            PATTERNS "CubismSdkForNative-${FL2D_CORE_SDK_TAG}/Core/include/Live2DCubismCore.h")
        file(COPY_FILE
            "${CORE_EXTRACT_DIR}/CubismSdkForNative-${FL2D_CORE_SDK_TAG}/Core/include/Live2DCubismCore.h"
            "${CORE_HEADER}")
        file(REMOVE_RECURSE "${CORE_EXTRACT_DIR}")
        file(REMOVE "${CORE_ZIP}")
        file(SHA256 "${CORE_HEADER}" ACTUAL_HEADER_HASH)
        if(NOT ACTUAL_HEADER_HASH STREQUAL FL2D_CORE_HEADER_SHA256)
            file(REMOVE "${CORE_HEADER}")
            message(FATAL_ERROR "Live2DCubismCore.h SHA-256 mismatch: ${ACTUAL_HEADER_HASH}")
        endif()
    endif()
    message(STATUS "Using downloaded Live2DCubismCore.h from: ${CORE_INCLUDE_DIR}")
endif()

# --- Platform-agnostic CubismFramework static library ---
file(GLOB FRAMEWORK_SOURCES
    "${FRAMEWORK_ROOT}/src/*.cpp"
    "${FRAMEWORK_ROOT}/src/Effect/*.cpp"
    "${FRAMEWORK_ROOT}/src/Id/*.cpp"
    "${FRAMEWORK_ROOT}/src/Math/*.cpp"
    "${FRAMEWORK_ROOT}/src/Model/*.cpp"
    "${FRAMEWORK_ROOT}/src/Motion/*.cpp"
    "${FRAMEWORK_ROOT}/src/Physics/*.cpp"
    "${FRAMEWORK_ROOT}/src/Type/*.cpp"
    "${FRAMEWORK_ROOT}/src/Utils/*.cpp"
    "${FRAMEWORK_ROOT}/src/Rendering/CubismRenderer.cpp"
    "${FRAMEWORK_ROOT}/src/Rendering/csmBlendMode.cpp"
)

add_library(CubismFramework STATIC ${FRAMEWORK_SOURCES})
target_include_directories(CubismFramework
    PUBLIC
        "${FRAMEWORK_ROOT}/src"
        "${CORE_INCLUDE_DIR}"
)
if(MSVC)
    target_compile_options(CubismFramework PRIVATE /utf-8 /W3)
    target_compile_definitions(CubismFramework PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
endif()

# --- FancyL2D native shared library ---
add_library(fancyl2d_native SHARED
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/glad/src/glad.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/error_state.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/path_guard.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core_loader.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/gl_state_guard.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/renderer_gl33.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/fl2d_model.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/fl2d_api.cpp"
)

target_include_directories(fancyl2d_native
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/glad/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/stb"
        "${FRAMEWORK_ROOT}/src"
        "${CORE_INCLUDE_DIR}"
)

target_link_libraries(fancyl2d_native PRIVATE CubismFramework)
target_compile_definitions(fancyl2d_native PRIVATE FL2D_BUILDING_DLL)

if(MSVC)
    target_compile_options(fancyl2d_native PRIVATE /utf-8 /W3)
    target_compile_definitions(fancyl2d_native PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
elseif(UNIX AND NOT APPLE)
    find_package(Threads REQUIRED)
    target_link_libraries(fancyl2d_native PRIVATE ${CMAKE_DL_LIBS} Threads::Threads)
    target_link_options(fancyl2d_native PRIVATE -static-libstdc++ -static-libgcc -Wl,--exclude-libs,ALL)
elseif(APPLE)
    find_package(Threads REQUIRED)
    target_link_libraries(fancyl2d_native PRIVATE ${CMAKE_DL_LIBS} Threads::Threads)
endif()

# Explicitly avoid any direct link against opengl32 / libGL / OpenGL.framework / GLFW / Live2DCubismCore.

# --- Optional Windows OpenGL 3.3 Core smoke test ---
if(FL2D_BUILD_TESTS AND WIN32)
    add_executable(fl2d_smoke_test
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/smoke_test.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/path_guard.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/glad/src/glad.c"
    )
    target_include_directories(fl2d_smoke_test PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/glad/include"
    )
    target_link_libraries(fl2d_smoke_test PRIVATE fancyl2d_native opengl32 gdi32 user32)
    if(MSVC)
        target_compile_options(fl2d_smoke_test PRIVATE /utf-8 /W3)
        target_compile_definitions(fl2d_smoke_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
    endif()
endif()
