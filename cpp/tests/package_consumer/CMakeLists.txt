cmake_minimum_required(VERSION 3.24)
project(LayerProCGenPackageConsumer LANGUAGES CXX)

find_package(LayerProCGen 0.1 CONFIG REQUIRED)

add_executable(layerprocgen_package_consumer main.cpp)
target_link_libraries(layerprocgen_package_consumer PRIVATE LayerProCGen::layerprocgen)