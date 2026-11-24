cmake_minimum_required(VERSION 3.24)
project(shift_starter LANGUAGES C CXX)

# Write compile_commands.json so clangd sees the real includes and flags
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Get the version from git describe
execute_process(
    COMMAND git describe --tags --always
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    OUTPUT_VARIABLE GAME_VERSION
    ERROR_VARIABLE GAME_VERSION_ERROR
    RESULT_VARIABLE GAME_VERSION_RESULT
    OUTPUT_STRIP_TRAILING_WHITESPACE
)

if(NOT GAME_VERSION_RESULT STREQUAL "0")
    message(WARNING "Git version unavailable: ${GAME_VERSION_RESULT} ${GAME_VERSION_ERROR}")
    set(GAME_VERSION "dev")
endif()

message(STATUS "Game version: ${GAME_VERSION}")

if(EMSCRIPTEN)
    set(PLATFORM Web CACHE STRING "" FORCE)
else()
    set(PLATFORM Desktop CACHE STRING "" FORCE)
endif()
set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)

include(FetchContent)
FetchContent_Declare(raylib
    URL https://github.com/raysan5/raylib/archive/refs/tags/5.5.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(raylib)

add_executable(game source/main.cpp)
target_compile_definitions(game PRIVATE "GAME_VERSION=\"${GAME_VERSION}\"")
target_compile_features(game PRIVATE cxx_std_20)
target_link_libraries(game PRIVATE raylib)
if(MSVC)
    target_compile_options(game PRIVATE /W4)
else()
    target_compile_options(game PRIVATE -Wall -Wextra)
endif()
if(EMSCRIPTEN)
# Shared by both web builds
set(WEB_LINK_FLAGS
    "-sALLOW_MEMORY_GROWTH=1"
    # raylib's audio backend (miniaudio) reads Module.HEAPF32 from JS.
    "-sEXPORTED_RUNTIME_METHODS=HEAPF32"
    "--shell-file=${CMAKE_CURRENT_SOURCE_DIR}/shell.html"
)
# Relink when an asset or the shell page changes
file(GLOB_RECURSE GAME_ASSETS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/assets/*")
set(WEB_LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shell.html;${GAME_ASSETS}")

# Build 1: itch.io (html + js + wasm + data)
target_link_options(game PRIVATE
    ${WEB_LINK_FLAGS}
    "--preload-file=${CMAKE_CURRENT_SOURCE_DIR}/assets@/assets"
)
set_target_properties(game PROPERTIES
    OUTPUT_NAME index
    SUFFIX ".html"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/web"
    LINK_DEPENDS "${WEB_LINK_DEPENDS}"
)

# Build 2: one standalone html file
add_executable(game_single source/main.cpp)
target_compile_definitions(game_single PRIVATE "GAME_VERSION=\"${GAME_VERSION}\"")
target_compile_features(game_single PRIVATE cxx_std_20)
target_link_libraries(game_single PRIVATE raylib)
target_link_options(game_single PRIVATE
    ${WEB_LINK_FLAGS}
    "-sSINGLE_FILE=1"                                         # wasm + js inlined into the html
    "--embed-file=${CMAKE_CURRENT_SOURCE_DIR}/assets@/assets" # assets baked in, no .data file
)
set_target_properties(game_single PROPERTIES
    OUTPUT_NAME index
    SUFFIX ".html"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/web-single" # own folder so it doesn't overwrite build 1
    LINK_DEPENDS "${WEB_LINK_DEPENDS}"
)

# Package both into dist
add_custom_target(package_web
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_SOURCE_DIR}/dist"
    COMMAND "${CMAKE_COMMAND}" -E tar cf "${CMAKE_CURRENT_SOURCE_DIR}/dist/game.zip"
        --format=zip index.html index.js index.wasm index.data
    COMMAND "${CMAKE_COMMAND}" -E copy
        "$<TARGET_FILE:game_single>" "${CMAKE_CURRENT_SOURCE_DIR}/dist/RowShift.html"
    DEPENDS game game_single
    WORKING_DIRECTORY "$<TARGET_FILE_DIR:game>"
    COMMENT "Packaging web builds: itch zip + standalone html"
    VERBATIM
)
else()
add_custom_command(TARGET game POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/assets" "$<TARGET_FILE_DIR:game>/assets"
    VERBATIM
)
endif()
