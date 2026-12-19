#ifndef CORE_WINDOW_H
#define CORE_WINDOW_H

/* ============================================================================
 * Module: src/core/window.h
 * Purpose: OpenGL 4.5 Core Profile window & context creation via GLFW3,
 *          high-resolution monotonic frame delta timer, keyboard/mouse input
 *          state management, and OpenGL KHR_debug callback registration.
 * Target:  Linux Ubuntu / Intel Core i5-12500H / NVIDIA RTX 3050 Laptop GPU
 * ============================================================================ */

#include <stdbool.h>
#include <stdint.h>

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#define SIM_DEFAULT_WIDTH  1920
#define SIM_DEFAULT_HEIGHT 1080

typedef struct SimWindow {
    GLFWwindow *handle;
    int32_t     width;
    int32_t     height;
    bool        framebuffer_resized;
    bool        vsync_enabled;
    bool        cursor_captured;
    bool        hud_visible;
    bool        wireframe_debug;

    /* High-precision timing state */
    double      last_time_sec;
    double      delta_time_sec;
    double      elapsed_time_sec;
    double      fps_smoothed;
    double      frame_time_ms;

    /* Mouse tracking state for camera look vs Nuklear UI interaction */
    double      mouse_x;
    double      mouse_y;
    double      mouse_dx;
    double      mouse_dy;
    double      scroll_dy;
    bool        first_mouse_sample;
    bool        right_mouse_down;
} SimWindow;

/* Initialize GLFW, create an OpenGL 4.5 Core context, load GLAD, and register
 * callbacks. Returns true on success, false on failure. */
bool window_init(SimWindow *win, int32_t width, int32_t height, const char *title);

/* Poll events, update high-precision delta time, and compute smoothed FPS. */
void window_begin_frame(SimWindow *win);

/* Swap front and back buffers. */
void window_end_frame(SimWindow *win);

/* Returns true when the user requests window closure (ESC or X button). */
bool window_should_close(const SimWindow *win);

/* Toggle VSync at runtime (0 = uncapped, 1 = 60Hz/144Hz synced). */
void window_set_vsync(SimWindow *win, bool enabled);

/* Cleanly destroy the GLFW window and terminate GLFW. */
void window_destroy(SimWindow *win);

#endif /* CORE_WINDOW_H */
