cmake_minimum_required(VERSION 3.24)
project(LayerProCGen VERSION 0.1.0 LANGUAGES CXX)

option(LPCG_BUILD_TESTS "Build LayerProCGen tests" OFF)
option(LPCG_FETCH_CATCH2 "Fetch Catch2 when it is unavailable" OFF)
option(LPCG_BUILD_RAYLIB_EXAMPLE "Build the raylib example" OFF)
option(LPCG_FETCH_RAYLIB "Fetch raylib when it is unavailable" OFF)
option(LPCG_ENABLE_SANITIZERS "Enable ASan and UBSan where supported" OFF)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(CompilerWarnings)
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

add_library(layerprocgen STATIC src/version.cpp)
add_library(LayerProCGen::layerprocgen ALIAS layerprocgen)
set_target_properties(layerprocgen PROPERTIES EXPORT_NAME layerprocgen)
target_compile_features(layerprocgen PUBLIC cxx_std_20)
target_include_directories(layerprocgen PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_compile_definitions(layerprocgen PRIVATE LPCG_VERSION="${PROJECT_VERSION}")
lpcg_enable_warnings(layerprocgen)
lpcg_enable_sanitizers(layerprocgen)

if(LPCG_BUILD_TESTS)
    include(CTest)
    find_package(Catch2 3 CONFIG QUIET)
    if(NOT TARGET Catch2::Catch2WithMain AND LPCG_FETCH_CATCH2)
        include(FetchContent)
        FetchContent_Declare(Catch2
            GIT_REPOSITORY https://github.com/catchorg/Catch2.git
            GIT_TAG v3.8.1
            GIT_SHALLOW TRUE)
        FetchContent_MakeAvailable(Catch2)
    endif()
    if(NOT TARGET Catch2::Catch2WithMain)
        message(FATAL_ERROR
            "Catch2 3 is required for LPCG_BUILD_TESTS. Install it or enable LPCG_FETCH_CATCH2.")
    endif()
    add_subdirectory(tests)
endif()

if(LPCG_BUILD_RAYLIB_EXAMPLE)
    find_package(raylib 6.0 CONFIG QUIET)
    if(NOT TARGET raylib AND LPCG_FETCH_RAYLIB)
        include(FetchContent)
        FetchContent_Declare(raylib
            GIT_REPOSITORY https://github.com/raysan5/raylib.git
            GIT_TAG 6.0
            GIT_SHALLOW TRUE)
        FetchContent_MakeAvailable(raylib)
    endif()
    if(NOT TARGET raylib)
        message(FATAL_ERROR
            "raylib is required for LPCG_BUILD_RAYLIB_EXAMPLE. Install it or enable LPCG_FETCH_RAYLIB.")
    endif()
    add_subdirectory(examples/raylib_simple)
endif()

set(LPCG_INSTALL_CMAKEDIR "${CMAKE_INSTALL_LIBDIR}/cmake/LayerProCGen")

install(TARGETS layerprocgen
    EXPORT LayerProCGenTargets
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
    INCLUDES DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
install(DIRECTORY include/ DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
install(EXPORT LayerProCGenTargets
    FILE LayerProCGenTargets.cmake
    NAMESPACE LayerProCGen::
    DESTINATION "${LPCG_INSTALL_CMAKEDIR}")

configure_package_config_file(
    cmake/LayerProCGenConfig.cmake.in
    "${CMAKE_CURRENT_BINARY_DIR}/LayerProCGenConfig.cmake"
    INSTALL_DESTINATION "${LPCG_INSTALL_CMAKEDIR}")
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/LayerProCGenConfigVersion.cmake"
    VERSION "${PROJECT_VERSION}"
    COMPATIBILITY SameMajorVersion)
install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/LayerProCGenConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/LayerProCGenConfigVersion.cmake"
    DESTINATION "${LPCG_INSTALL_CMAKEDIR}")
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/../LICENSE"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/LayerProCGen")
