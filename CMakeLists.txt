# This builds the framework as a library target and indicates where to find its
# public headers and dependencies.
#
# To build this as a shared library, use `-DSTAGEHAND_SHARED=ON` or call
# `set(STAGEHAND_SHARED ON)` before `add_subdirectory()` in your project's
# `CMakeLists.txt`. Otherwise, it will build as a static library by default.
#
# Building this framework standalone turns warnings into errors for when you're
# developing the framework itself. To build it standalone:
#     ```
#     cmake -G Ninja -B build/
#     cmake --build build/
#     ```
cmake_minimum_required(VERSION 4.0)
project(stagehand VERSION 0.2.0 LANGUAGES C)

# We build however the parent project wants, defaulting to CMake's global
# `BUILD_SHARED_LIBS` option.
option(STAGEHAND_SHARED
       "Build ${PROJECT_NAME} as a shared library"
       ${BUILD_SHARED_LIBS})
# Only treat warnings as errors when building standalone so that compiler
# updates that add new warnings don't break users' builds.
option(STAGEHAND_WARNINGS_AS_ERRORS
       "Treat warnings as errors"
       ${PROJECT_IS_TOP_LEVEL})

find_package(SDL3 REQUIRED)
find_package(SDL3_image REQUIRED)
find_package(SDL3_ttf REQUIRED)

if(STAGEHAND_SHARED)
    add_library(${PROJECT_NAME} SHARED)
else()
    add_library(${PROJECT_NAME} STATIC)
endif()
# Optional: an alias lets the game link `stagehand::stagehand`, which is
# guaranteed to be a target. That allows CMake to fail at configure-time if it
# can't find the library rather than falling back to passing `-lstagehand` to
# the linker, causing more confusing link-time errors later in the process.
add_library(${PROJECT_NAME}::${PROJECT_NAME} ALIAS ${PROJECT_NAME})

target_sources(${PROJECT_NAME} PRIVATE
    src/stagehand.c
    src/graphics.c
    src/text.c
)
target_include_directories(${PROJECT_NAME}
    # Public headers go in `include/` so that they can be consumed through a
    # namespaced folder, avoiding collisions with a user's headers:
    # ```
    # #include "stagehand/header.h" // Obviously a library header
    # #include "header.h"           // Obviously a user header
    # ```
    PUBLIC include
    PRIVATE src # Private headers (if any) can stay in `src/`.
)
# We also link SDL headers publicly so that the game can see them too.
target_link_libraries(${PROJECT_NAME} PUBLIC
    SDL3::SDL3-shared
    SDL3_image::SDL3_image-shared
    SDL3_ttf::SDL3_ttf-shared
)

# The framework's project policy flags
# `PUBLIC c_std_23` is only really needed if any public headers require C23,
# causing consumers to get compiled as "at least C23" automatically.
target_compile_features(${PROJECT_NAME} PUBLIC c_std_23)
set_target_properties(${PROJECT_NAME} PROPERTIES C_EXTENSIONS OFF)
target_compile_options(${PROJECT_NAME} PRIVATE
    -Wall -Wextra -Wpedantic -Wconversion -Wshadow
    -Wformat-security -Wnull-dereference -Wfatal-errors
    -Wdouble-promotion -Wcast-align
    $<$<BOOL:${STAGEHAND_WARNINGS_AS_ERRORS}>:-Werror>
)

# Build configuration is global policy, inherited from the consumer project.
