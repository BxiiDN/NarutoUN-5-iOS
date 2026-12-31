cmake_minimum_required(VERSION 3.21)
project(PortEngine LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

set(PORT_UPSTREAM "${CMAKE_CURRENT_SOURCE_DIR}/../third_party/PS2Recomp" CACHE PATH "Patched PS2Recomp checkout")
set(PORT_GENERATED "${CMAKE_CURRENT_SOURCE_DIR}/generated" CACHE PATH "Output of tools/recomp.py; optional")
option(PORT_BUILD_TESTS "Build the host-side test runner" OFF)

if(NOT EXISTS "${PORT_UPSTREAM}/ps2xRuntime/include/port_hooks.h")
    message(FATAL_ERROR "PS2Recomp is missing or unpatched. Run tools/fetch_upstream.sh first.")
endif()

# ---- Compiler setup shared by every engine library ------------------------------------------
if(CMAKE_OSX_ARCHITECTURES MATCHES "arm64" OR CMAKE_SYSTEM_PROCESSOR MATCHES "arm64|aarch64|ARM64")
    include(FetchContent)
    FetchContent_Declare(sse2neon GIT_REPOSITORY https://github.com/DLTcollab/sse2neon.git GIT_TAG v1.9.1 GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(sse2neon)
    include_directories(SYSTEM ${sse2neon_SOURCE_DIR})
    add_compile_definitions(USE_SSE2NEON)
else()
    add_compile_options(-msse4.1)
endif()
# Fused multiply-add would change results compared with the PS2's separate multiply and add.
add_compile_options(-ffp-contract=off -fvisibility=hidden)
add_compile_options("SHELL:-include \"${CMAKE_CURRENT_SOURCE_DIR}/include/port_threads.h\"") # no effect outside Apple
# iOS executables default to app bundles, which upstream's install rules do not describe.
set(CMAKE_MACOSX_BUNDLE OFF)

# ---- Upstream runtime, with raylib replaced by Engine/host -----------------------------------
set(FETCHCONTENT_SOURCE_DIR_RAYLIB "${CMAKE_CURRENT_SOURCE_DIR}/host" CACHE PATH "" FORCE)
foreach(option PS2X_ENABLE_FFMPEG PS2X_ENABLE_DEBUG_UI PS2X_ENABLE_AGRESSIVE_LOGS PS2X_ENABLE_LTO PS2X_ENABLE_RUNNER_PCH)
    set(${option} OFF CACHE BOOL "" FORCE)
endforeach()
add_subdirectory("${PORT_UPSTREAM}/ps2xIOP" ps2xIOP)
target_include_directories(ps2_iop PRIVATE include) # port_disc_layout.h
add_subdirectory("${PORT_UPSTREAM}/ps2xRuntime" ps2xRuntime EXCLUDE_FROM_ALL)

# ---- Engine library: C API, importers, recompiled game code ----------------------------------
file(GLOB GENERATED_SOURCES CONFIGURE_DEPENDS "${PORT_GENERATED}/*.cpp")
file(GLOB OVERRIDE_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/overrides/*.cpp")
if(GENERATED_SOURCES)
    list(LENGTH GENERATED_SOURCES count)
    message(STATUS "Game code: ${count} files from ${PORT_GENERATED}")
else()
    message(STATUS "Game code: none, building the shell engine")
    set(GENERATED_SOURCES stub/port_identity.cpp "${PORT_UPSTREAM}/ps2xRuntime/src/runner/register_functions.cpp")
endif()

add_library(port_engine STATIC src/port_engine.cpp src/port_disc.cpp src/port_card.cpp ${GENERATED_SOURCES} ${OVERRIDE_SOURCES})
target_include_directories(port_engine PUBLIC include PRIVATE host "${PORT_GENERATED}")
target_link_libraries(port_engine PUBLIC ps2_runtime)
set_target_properties(port_engine PROPERTIES UNITY_BUILD ON UNITY_BUILD_BATCH_SIZE 32)
set_source_files_properties(src/port_engine.cpp src/port_disc.cpp src/port_card.cpp ${OVERRIDE_SOURCES}
    PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)

if(APPLE)
    # The app embeds the engine as a framework, so that tools/build_game_linux.sh can build one with game code
    # elsewhere and put it into a finished launcher.
    set(framework "${CMAKE_BINARY_DIR}/PortEngine.framework")
    add_library(port_engine_framework SHARED src/framework.cpp)
    set_target_properties(port_engine_framework PROPERTIES OUTPUT_NAME PortEngine PREFIX "" SUFFIX ""
        LIBRARY_OUTPUT_DIRECTORY "${framework}" BUILD_WITH_INSTALL_NAME_DIR ON INSTALL_NAME_DIR "@rpath/PortEngine.framework")
    foreach(part port_engine ps2_runtime ps2_iop raylib)
        # Whole archives: game overrides register themselves and nothing references them by name.
        target_link_options(port_engine_framework PRIVATE "LINKER:-force_load,$<TARGET_FILE:${part}>")
        add_dependencies(port_engine_framework ${part})
        set_property(TARGET port_engine_framework APPEND PROPERTY LINK_DEPENDS "$<TARGET_FILE:${part}>")
    endforeach()
    target_link_options(port_engine_framework PRIVATE LINKER:-dead_strip LINKER:-headerpad,0x4000)
    configure_file(src/framework.plist "${framework}/Info.plist" COPYONLY)
endif()

if(PORT_BUILD_TESTS)
    add_executable(port_tests ../tests/engine_tests.cpp)
    target_link_libraries(port_tests PRIVATE port_engine)
    target_include_directories(port_tests PRIVATE host)
    add_executable(port_play EXCLUDE_FROM_ALL ../tests/play.cpp)
    target_link_libraries(port_play PRIVATE port_engine)
endif()
