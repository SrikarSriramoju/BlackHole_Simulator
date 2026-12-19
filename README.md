# Black Hole Simulator · Gargantua

An interactive, GPU-rendered black hole visualization written in C17 and GLSL 4.50. The application combines a real-time geodesic ray tracer, volumetric accretion disk rendering, a procedural deep-space background, and an interactive simulation HUD.

## Features

- Schwarzschild and Kerr-inspired black hole rendering with adjustable mass and spin.
- GPU compute shader ray tracing with RK4 integration and shortcuts for rays far from the disk.
- Volumetric accretion disks with adjustable radius, thickness, temperature and density.
- Optional photon-ring refinement, gravitational redshift, Doppler beaming and camera aberration.
- Procedural HDR skybox, bloom, ACES tone mapping and temporal accumulation.
- Orbital and free-flight camera modes with preset views.
- Spawn and monitor planets and other bodies using the HUD, with simulated orbital motion, tidal effects and heating.
- Live frame timing and VRAM telemetry in the terminal and HUD where supported.

This is a visualization and numerical simulation project. Some effects use approximations and illustrative parameters. It has not been validated as a scientific prediction tool.

## Requirements

| Component | Requirement |
| --- | --- |
| OS | Ubuntu Linux is the intended environment. Windows and macOS builds are not configured or verified. |
| Compiler | GCC or a compatible C17 compiler supporting the flags in CMakeLists.txt |
| Build system | CMake 3.18 or later |
| Graphics | OpenGL 4.5 core profile and GLSL 4.50 compute shader support |
| Libraries | GLFW 3.3+, OpenGL development libraries, threads, libm and libdl |
| GPU memory | The code targets roughly 2.2–2.3 GB of application GPU allocations. Allow extra headroom for the driver and desktop. |
| Optional | NVIDIA drivers supporting `GL_NVX_gpu_memory_info` for driver VRAM reporting |

The source targets an RTX 3050 Laptop GPU with 4 GB VRAM. Actual performance depends on GPU, resolution and integration settings. A 60 FPS target is not a guaranteed benchmark.

## Build and run on Ubuntu

### 1. Install system dependencies

```bash
sudo apt-get update
sudo apt-get install -y build-essential cmake pkg-config libgl1-mesa-dev libglfw3-dev
```

Install a suitable GPU driver if needed. The development packages alone do not guarantee OpenGL 4.5 hardware support.

### 2. Open the project directory

If the repository contains the source when you clone it

```bash
git clone https://github.com/SrikarSriramoju/BlackHole_Simulator.git
cd BlackHole_Simulator
```

If using the supplied ZIP, extract it and enter the `BlackHoleSim` directory containing `CMakeLists.txt`.

### 3. Configure and compile

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

### 4. Run

```bash
./build/BlackHoleSim
```

Run from the project root for the simplest shader lookup. CMake also embeds the absolute shader directory path and creates a shader symlink beside the executable. Reconfigure if you move the source tree.

For a hybrid NVIDIA laptop using PRIME offload, try

```bash
__NV_PRIME_RENDER_OFFLOAD=1 __GLX_VENDOR_LIBRARY_NAME=nvidia ./build/BlackHoleSim
```

### Optional bootstrap script

```bash
bash setup_external.sh
```

This script uses sudo to install Ubuntu packages, attempts to install and run the GLAD generator, downloads Nuklear from its upstream master branch, and builds the release executable. The ZIP already includes GLAD and Nuklear, so the manual build above can use the bundled copies without regenerating them. The script may encounter Python externally managed environment restrictions on newer Ubuntu installations. In that case use the manual build.

## Controls

| Input | Action |
| --- | --- |
| Right mouse button + drag | Rotate the orbital view or look around in free flight |
| Mouse wheel | Change orbit distance or field of view in free flight |
| W / S | Move closer / farther in orbit mode, or forward / backward in free flight |
| A / D | Rotate around the black hole or move left / right in free flight |
| Q / E | Lower / raise the view or move down / up |
| Left Shift | Increase movement speed |
| Tab or H | Show or hide the HUD |
| V | Toggle VSync |
| Esc | Close the application |

Use the HUD to adjust physical parameters, rendering quality, camera mode, visual effects and planet settings. Mouse interaction over the HUD can suppress camera movement.

## Project structure

```text
BlackHoleSim/
├── CMakeLists.txt
├── setup_external.sh
├── external/
│   ├── glad/
│   │   ├── include/glad/glad.h
│   │   ├── include/KHR/khrplatform.h
│   │   └── src/glad.c
│   └── nuklear.h
├── src/
│   ├── main.c
│   ├── core/
│   │   ├── window.c
│   │   ├── window.h
│   │   ├── vram_tracker.c
│   │   └── vram_tracker.h
│   ├── physics/
│   │   ├── blackhole_math.c
│   │   ├── blackhole_math.h
│   │   ├── planet.c
│   │   └── planet.h
│   ├── graphics/
│   │   ├── shader.c
│   │   ├── shader.h
│   │   ├── volume_gen.c
│   │   ├── volume_gen.h
│   │   ├── skybox.c
│   │   ├── skybox.h
│   │   ├── postprocess.c
│   │   └── postprocess.h
│   ├── scene/
│   │   ├── camera.c
│   │   └── camera.h
│   └── ui/
│       ├── hud.c
│       └── hud.h
└── shaders/
    ├── geodesic.comp
    ├── volume_gen.comp
    ├── skybox_gen.comp
    ├── fullscreen.vert
    ├── bloom.frag
    └── tonemap.frag
```

The ZIP also contains a generated `build/` directory. Generate a fresh build on your own machine because CMake caches and binaries may contain machine-specific paths and settings.

## File descriptions

### Build and external dependencies

| File | Purpose |
| --- | --- |
| `CMakeLists.txt` | Defines the C17 executable, compiler flags, libraries, shader path and post-build symlink. |
| `setup_external.sh` | Optional Ubuntu dependency bootstrap, GLAD generation, Nuklear download and release build. |
| `external/glad/include/glad/glad.h` | OpenGL API declarations and function pointers. |
| `external/glad/include/KHR/khrplatform.h` | Platform type definitions used by the OpenGL loader. |
| `external/glad/src/glad.c` | Implements loading OpenGL function pointers. |
| `external/nuklear.h` | Single-header immediate-mode GUI library used by the HUD. |

### Application and core

| File | Purpose |
| --- | --- |
| `src/main.c` | Initializes subsystems, runs the frame loop, dispatches compute rendering, renders the HUD and releases resources. |
| `src/core/window.h` | Declares window state, dimensions and window functions. |
| `src/core/window.c` | Creates the GLFW OpenGL context, loads GL functions and handles input, timing, resizing and VSync. |
| `src/core/vram_tracker.h` | Declares VRAM statistics and tracking interfaces. |
| `src/core/vram_tracker.c` | Tracks application allocations and queries NVIDIA VRAM telemetry when the extension is available. |

### Physics

| File | Purpose |
| --- | --- |
| `src/physics/blackhole_math.h` | Declares black hole parameters, GPU uniform layouts, constants and radius calculations. |
| `src/physics/blackhole_math.c` | Computes derived radii, initializes defaults and uploads physics parameters and the blackbody lookup texture. |
| `src/physics/planet.h` | Defines planet types, state, flags and system interfaces. |
| `src/physics/planet.c` | Handles spawning, orbital integration, tidal and thermal calculations, and GPU state updates. |

### Graphics

| File | Purpose |
| --- | --- |
| `src/graphics/shader.h` | Declares shader loading and program creation functions. |
| `src/graphics/shader.c` | Reads GLSL files, compiles and links programs, and reports driver errors. |
| `src/graphics/volume_gen.h` | Declares the accretion volume textures and generation interfaces. |
| `src/graphics/volume_gen.c` | Allocates and regenerates 3D disk textures using GPU compute. |
| `src/graphics/skybox.h` | Declares the HDR cubemap and its lifecycle functions. |
| `src/graphics/skybox.c` | Allocates and generates the procedural sky cubemap. |
| `src/graphics/postprocess.h` | Declares render targets and post-processing interfaces. |
| `src/graphics/postprocess.c` | Manages HDR and temporal buffers, bloom passes and final tone mapping. |

### Scene and interface

| File | Purpose |
| --- | --- |
| `src/scene/camera.h` | Declares camera state, modes and camera functions. |
| `src/scene/camera.c` | Updates orbital and free-flight movement, orientation, zoom and presets. |
| `src/ui/hud.h` | Declares HUD state and lifecycle functions. |
| `src/ui/hud.c` | Builds and renders Nuklear controls for physics, visuals, camera, telemetry and planets. |

### GPU shaders

| File | Purpose |
| --- | --- |
| `shaders/geodesic.comp` | Computes per-pixel ray paths, samples the disk and sky, and writes HDR output. |
| `shaders/volume_gen.comp` | Generates procedural 3D accretion disk density textures. |
| `shaders/skybox_gen.comp` | Generates the deep-space HDR cubemap. |
| `shaders/fullscreen.vert` | Supplies geometry and texture coordinates for full-screen passes. |
| `shaders/bloom.frag` | Performs bloom filtering and composition stages. |
| `shaders/tonemap.frag` | Maps HDR colors to display output using tone mapping and visual adjustments. |

## How rendering works

1. GLFW creates the OpenGL context and initializes input handling.
2. The CPU calculates derived black hole radii and prepares the GPU parameters and lookup texture.
3. Compute shaders generate the disk volumes and sky cubemap.
4. Each frame updates the camera and planet state, then uploads the current parameters to GPU buffers.
5. The geodesic compute shader traces rays for the image and writes an HDR texture.
6. Post-processing applies bloom and tone mapping, then the HUD is drawn over the image.

## Troubleshooting

| Problem | What to check |
| --- | --- |
| CMake cannot find GLFW | Install `libglfw3-dev` and rerun CMake. |
| OpenGL context creation fails | Check the active GPU and driver for OpenGL 4.5 core support. Remote desktops and virtual machines may lack it. |
| Shader compilation fails | Read the GLSL compiler log in the terminal and check the active driver and shader files. |
| Shader file cannot be opened | Run from the project root or reconfigure CMake after moving the project. |
| Low frame rate or GPU memory errors | Reduce the window size and RK4 step limit in the HUD, and check available VRAM. The fixed-size generated textures still consume memory. |
| NVIDIA VRAM readings are unavailable | Driver telemetry depends on `GL_NVX_gpu_memory_info`. The application can track its own allocations separately. |
| Build cache errors after extracting ZIP | Use a fresh build directory with `cmake -S . -B build-local -DCMAKE_BUILD_TYPE=Release` and `cmake --build build-local --parallel`. Run `./build-local/BlackHoleSim`. |

## Author

Srikar Sriramoju · [GitHub](https://github.com/SrikarSriramoju)
