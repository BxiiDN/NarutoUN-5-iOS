# Stands in for raylib. PS2Recomp fetches raylib through FetchContent; the engine build points
# FETCHCONTENT_SOURCE_DIR_RAYLIB here, so upstream links this small host layer instead.
cmake_minimum_required(VERSION 3.21)
project(PortHost LANGUAGES CXX)
add_library(raylib STATIC host.cpp)
target_compile_features(raylib PUBLIC cxx_std_20)
target_include_directories(raylib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/../include)
