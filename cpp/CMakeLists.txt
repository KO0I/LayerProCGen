cmake_minimum_required(VERSION 3.24)
project(LayerProCGen VERSION 0.1.0 LANGUAGES CXX)

option(LPCG_BUILD_TESTS "Build LayerProCGen tests" ON)
option(LPCG_BUILD_RAYLIB_EXAMPLE "Build the raylib example" OFF)
option(LPCG_FETCH_RAYLIB "Fetch raylib when it is unavailable" OFF)
option(LPCG_ENABLE_SANITIZERS "Enable ASan and UBSan where supported" OFF)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(CompilerWarnings)

add_library(layerprocgen STATIC src/version.cpp)
add_library(LayerProCGen::layerprocgen ALIAS layerprocgen)
target_compile_features(layerprocgen PUBLIC cxx_std_20)
target_include_directories(layerprocgen PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>)
target_compile_definitions(layerprocgen PRIVATE LPCG_VERSION="${PROJECT_VERSION}")
lpcg_enable_warnings(layerprocgen)
lpcg_enable_sanitizers(layerprocgen)

if(LPCG_BUILD_TESTS)
    include(CTest)
    include(FetchContent)
    FetchContent_Declare(Catch2
        GIT_REPOSITORY https://github.com/catchorg/Catch2.git
        GIT_TAG v3.8.1
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(Catch2)
    add_subdirectory(tests)
endif()

if(LPCG_BUILD_RAYLIB_EXAMPLE)
    find_package(raylib 6.0 CONFIG QUIET)
    if(NOT raylib_FOUND AND LPCG_FETCH_RAYLIB)
        FetchContent_Declare(raylib
            GIT_REPOSITORY https://github.com/raysan5/raylib.git
            GIT_TAG 6.0
            GIT_SHALLOW TRUE)
        FetchContent_MakeAvailable(raylib)
    endif()
    if(NOT TARGET raylib)
        message(FATAL_ERROR "raylib is required for LPCG_BUILD_RAYLIB_EXAMPLE. Install it or enable LPCG_FETCH_RAYLIB.")
    endif()
    add_subdirectory(examples/raylib_simple)
endif()
