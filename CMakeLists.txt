cmake_minimum_required(VERSION 3.24)
project(shift_starter LANGUAGES C CXX)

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
target_compile_features(game PRIVATE cxx_std_17)
target_link_libraries(game PRIVATE raylib)
if(MSVC)
    target_compile_options(game PRIVATE /W4)
else()
    target_compile_options(game PRIVATE -Wall -Wextra)
endif()
if(EMSCRIPTEN)
target_link_options(game PRIVATE
    "-sALLOW_MEMORY_GROWTH=1"
    # raylib's audio backend (miniaudio) reads Module.HEAPF32 from JS.
    "-sEXPORTED_RUNTIME_METHODS=HEAPF32"
    "--shell-file=${CMAKE_CURRENT_SOURCE_DIR}/shell.html"
    "--preload-file=${CMAKE_CURRENT_SOURCE_DIR}/assets@/assets"
)
file(GLOB_RECURSE GAME_ASSETS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/assets/*")
set_target_properties(game PROPERTIES
    OUTPUT_NAME index
    SUFFIX ".html"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/web"
    LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shell.html;${GAME_ASSETS}"
)

add_custom_target(package_web
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_SOURCE_DIR}/dist"
    COMMAND "${CMAKE_COMMAND}" -E tar cf "${CMAKE_CURRENT_SOURCE_DIR}/dist/game.zip"
        --format=zip index.html index.js index.wasm index.data
    DEPENDS game
    WORKING_DIRECTORY "$<TARGET_FILE_DIR:game>"
    COMMENT "Packaging browser build for itch.io"
    VERBATIM
)
else()
add_custom_command(TARGET game POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/assets" "$<TARGET_FILE_DIR:game>/assets"
    VERBATIM
)
endif()
