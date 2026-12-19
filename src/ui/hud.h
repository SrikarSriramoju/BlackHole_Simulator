#ifndef UI_HUD_H
#define UI_HUD_H

/* ============================================================================
 * Module: src/ui/hud.h
 * Purpose: Pure C17 Immediate-Mode GUI HUD overlay powered by single-header
 *          `nuklear.h` with a custom OpenGL 4.5 Core Profile DSA renderer.
 *          Displays live FPS, frame time, real-time NVIDIA RTX 3050 VRAM usage
 *          (`GL_NVX_gpu_memory_info` in MB / 4096 MB), relativistic radii
 *          readouts, interactive parameter sliders, and camera preset buttons.
 * ============================================================================ */

#include "core/vram_tracker.h"
#include "core/window.h"
#include "physics/blackhole_math.h"
#include "physics/planet.h"
#include "scene/camera.h"

#include <stdbool.h>
#include <stddef.h>

typedef struct HudContext HudContext;

typedef struct HudOverlay {
    HudContext *internal;
    bool        wants_mouse_input;
    bool        regenerate_volumes_requested;
    size_t      vram_bytes;
} HudOverlay;

/* Initialize Nuklear context, font atlas texture, and OpenGL 4.5 VBO/EBO/VAO. */
bool hud_init(HudOverlay *hud, SimWindow *win);

/* Poll input events into Nuklear and construct the translucent HUD layout. */
void hud_update_and_build(
    HudOverlay *hud,
    SimWindow *win,
    BlackHoleParams *params,
    Camera *cam,
    const VramStats *vram,
    PlanetSystem *planet_sys
);

/* Render the Nuklear draw command list over the tone-mapped scene. */
void hud_render(HudOverlay *hud, int32_t width, int32_t height);

/* Destroy Nuklear context, font texture, and OpenGL 4.5 buffers. */
void hud_destroy(HudOverlay *hud);

#endif /* UI_HUD_H */
