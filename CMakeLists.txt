cmake_minimum_required(VERSION 3.18)

# ==============================================================================
# Project: Gargantua — Real-Time 3D Black Hole Ray-Tracing & Geodesic Simulation
# Language: Strict ISO C17
# Target Hardware:
#   - CPU: Intel Core i5-12500H (12C/16T Alder Lake, AVX2/FMA)
#   - GPU: NVIDIA GeForce RTX 3050 Laptop GPU (4096 MB GDDR6, Ampere GA107)
#   - OS:  Linux Ubuntu (GCC + OpenGL 4.5 Core Profile + GLSL 450 Compute)
# ==============================================================================
project(BlackHoleSim
    VERSION 1.0.0
    DESCRIPTION "Real-Time 3D General Relativistic Black Hole & Volumetric Accretion Disk Simulation"
    LANGUAGES C
)

# Enforce strict ISO C17 without GNU extensions for clean portability and compliance
set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

# Export compile_commands.json for clangd / VS Code / Cursor IDE integration
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Default to Release build if not specified so -O3 and -march=native are active
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    message(STATUS "Setting build type to 'Release' as none was specified.")
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Choose the type of build." FORCE)
endif()

# ==============================================================================
# Compiler Optimization & Warning Flags (Tuned for Intel Core i5-12500H / GCC)
# ==============================================================================
set(COMMON_WARNINGS
    -Wall
    -Wextra
    -Wpedantic
    -Wshadow
    -Wdouble-promotion
    -Wformat=2
    -Wundef
    -Wvla
    -Wmissing-prototypes
    -Wstrict-prototypes
)

set(RELEASE_FLAGS
    -O3
    -march=native
    -mtune=native
    -ffast-math
    -funroll-loops
    -flto
    -DNDEBUG
)

set(DEBUG_FLAGS
    -O0
    -g3
    -ggdb
    -fsanitize=address,undefined
    -fno-omit-frame-pointer
)

# ==============================================================================
# System Dependencies (OpenGL 4.5, GLFW3, Threads, Math, Dynamic Loader)
# ==============================================================================
cmake_policy(SET CMP0072 NEW)
set(OpenGL_GL_PREFERENCE GLVND)

find_package(OpenGL REQUIRED)
find_package(glfw3 3.3 REQUIRED)
find_package(Threads REQUIRED)

# ==============================================================================
# External Single-File / Loader Libraries (GLAD + Nuklear)
# ==============================================================================
# Note: glad.c is compiled with relaxed pedantic warnings because auto-generated
# OpenGL function pointer casts trigger ISO C pedantic warnings on void* -> fn*.
add_library(glad STATIC
    external/glad/src/glad.c
)
target_include_directories(glad PUBLIC
    external/glad/include
)
target_compile_options(glad PRIVATE -O3 -w)

# ==============================================================================
# Primary Executable Target & Modular Source Tree
# ==============================================================================
set(SIM_SOURCES
    src/main.c
    src/core/window.c
    src/core/vram_tracker.c
    src/physics/blackhole_math.c
    src/physics/planet.c
    src/graphics/shader.c
    src/graphics/volume_gen.c
    src/graphics/skybox.c
    src/graphics/postprocess.c
    src/scene/camera.c
    src/ui/hud.c
)

set(SIM_HEADERS
    src/core/window.h
    src/core/vram_tracker.h
    src/physics/blackhole_math.h
    src/physics/planet.h
    src/graphics/shader.h
    src/graphics/volume_gen.h
    src/graphics/skybox.h
    src/graphics/postprocess.h
    src/scene/camera.h
    src/ui/hud.h
)

add_executable(${PROJECT_NAME} ${SIM_SOURCES} ${SIM_HEADERS})

target_include_directories(${PROJECT_NAME} PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/external
    ${CMAKE_CURRENT_SOURCE_DIR}/external/glad/include
)

target_compile_options(${PROJECT_NAME} PRIVATE
    ${COMMON_WARNINGS}
    $<$<CONFIG:Release>:${RELEASE_FLAGS}>
    $<$<CONFIG:Debug>:${DEBUG_FLAGS}>
)

target_link_options(${PROJECT_NAME} PRIVATE
    $<$<CONFIG:Release>:-flto>
    $<$<CONFIG:Debug>:-fsanitize=address,undefined>
)

target_link_libraries(${PROJECT_NAME} PRIVATE
    glad
    glfw
    OpenGL::GL
    Threads::Threads
    m
    dl
)

# Define SHADER_DIR macro so C modules can load GLSL compute/fragment shaders
# seamlessly from the build directory or project root, plus enable NVIDIA GPU
# affinity hints in code.
target_compile_definitions(${PROJECT_NAME} PRIVATE
    SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/shaders"
    _POSIX_C_SOURCE=200809L
)

# ==============================================================================
# Post-Build Asset Symlinking (Shaders)
# ==============================================================================
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E create_symlink
        ${CMAKE_CURRENT_SOURCE_DIR}/shaders
        $<TARGET_FILE_DIR:${PROJECT_NAME}>/shaders
    COMMENT "Symlinking GLSL 450 shaders directory into build output directory..."
)

# ==============================================================================
# Build Summary Output
# ==============================================================================
message(STATUS "==============================================================")
message(STATUS "  BlackHoleSim C17 / OpenGL 4.5 Configuration Summary")
message(STATUS "  Build Type     : ${CMAKE_BUILD_TYPE}")
message(STATUS "  C Compiler     : ${CMAKE_C_COMPILER_ID} (${CMAKE_C_COMPILER_VERSION})")
message(STATUS "  Target VRAM    : ~2225.5 MB / 4096.0 MB (RTX 3050 Laptop)")
message(STATUS "  Shader Path    : ${CMAKE_CURRENT_SOURCE_DIR}/shaders")
message(STATUS "==============================================================")
