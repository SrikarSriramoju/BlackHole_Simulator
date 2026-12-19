/* ============================================================================
 * Module: src/core/window.c
 * Purpose: Implements OpenGL 4.5 Core context initialization, NVIDIA Optimus
 *          dGPU offloading symbols, GL_KHR_debug logging, and input callbacks.
 * ============================================================================ */

#include "core/window.h"

#include <glad/glad.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ----------------------------------------------------------------------------
 * Hybrid GPU Symbols: Force NVIDIA GeForce RTX 3050 dGPU over Intel Iris Xe
 * when running on dual-GPU laptops under Linux/NVIDIA proprietary drivers.
 * ---------------------------------------------------------------------------- */
#if defined(__linux__) || defined(_WIN32)
__attribute__((visibility("default"))) uint32_t NvOptimusEnablement = 0x00000001;
__attribute__((visibility("default"))) int      AmdPowerXpressRequestHighPerformance = 1;
#endif

static void glfw_error_callback(int error_code, const char *description) {
    fprintf(stderr, "[GLFW Error 0x%04X]: %s\n", error_code, description);
}

static void framebuffer_size_callback(GLFWwindow *handle, int width, int height) {
    SimWindow *win = (SimWindow *)glfwGetWindowUserPointer(handle);
    if (win && width > 0 && height > 0) {
        win->width = width;
        win->height = height;
        win->framebuffer_resized = true;
        glViewport(0, 0, width, height);
    }
}

static void cursor_pos_callback(GLFWwindow *handle, double xpos, double ypos) {
    SimWindow *win = (SimWindow *)glfwGetWindowUserPointer(handle);
    if (!win) {
        return;
    }
    if (win->first_mouse_sample) {
        win->mouse_x = xpos;
        win->mouse_y = ypos;
        win->first_mouse_sample = false;
    }
    win->mouse_dx += (xpos - win->mouse_x);
    win->mouse_dy += (win->mouse_y - ypos); /* Invert Y so up is positive pitch */
    win->mouse_x = xpos;
    win->mouse_y = ypos;
}

static void mouse_button_callback(GLFWwindow *handle, int button, int action, int mods) {
    (void)mods;
    SimWindow *win = (SimWindow *)glfwGetWindowUserPointer(handle);
    if (!win) {
        return;
    }
    if (button == GLFW_MOUSE_BUTTON_RIGHT) {
        if (action == GLFW_PRESS) {
            win->right_mouse_down = true;
            win->cursor_captured = true;
            win->first_mouse_sample = true;
            glfwSetInputMode(handle, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
        } else if (action == GLFW_RELEASE) {
            win->right_mouse_down = false;
            win->cursor_captured = false;
            glfwSetInputMode(handle, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
        }
    }
}

static void scroll_callback(GLFWwindow *handle, double xoffset, double yoffset) {
    (void)xoffset;
    SimWindow *win = (SimWindow *)glfwGetWindowUserPointer(handle);
    if (win) {
        win->scroll_dy += yoffset;
    }
}

static void key_callback(GLFWwindow *handle, int key, int scancode, int action, int mods) {
    (void)scancode;
    (void)mods;
    SimWindow *win = (SimWindow *)glfwGetWindowUserPointer(handle);
    if (!win) {
        return;
    }
    if (action == GLFW_PRESS) {
        if (key == GLFW_KEY_ESCAPE) {
            glfwSetWindowShouldClose(handle, GLFW_TRUE);
        } else if (key == GLFW_KEY_TAB || key == GLFW_KEY_H) {
            win->hud_visible = !win->hud_visible;
        } else if (key == GLFW_KEY_V) {
            window_set_vsync(win, !win->vsync_enabled);
        }
    }
}

static void APIENTRY gl_debug_callback(
    GLenum source,
    GLenum type,
    GLuint id,
    GLenum severity,
    GLsizei length,
    const GLchar *message,
    const void *user_param
) {
    (void)source;
    (void)length;
    (void)user_param;

    /* Ignore non-significant NVIDIA driver buffer residency info notifications */
    if (id == 131169 || id == 131185 || id == 131218 || id == 131204 ||
        severity == GL_DEBUG_SEVERITY_NOTIFICATION) {
        return;
    }

    const char *sev_str = "INFO";
    if (severity == GL_DEBUG_SEVERITY_HIGH)   sev_str = "HIGH";
    if (severity == GL_DEBUG_SEVERITY_MEDIUM) sev_str = "MEDIUM";
    if (severity == GL_DEBUG_SEVERITY_LOW)    sev_str = "LOW";

    fprintf(stderr, "[OpenGL Debug | %s | Type 0x%X | ID %u]: %s\n",
            sev_str, type, id, message);
}

bool window_init(SimWindow *win, int32_t width, int32_t height, const char *title) {
    if (!win) {
        return false;
    }
    memset(win, 0, sizeof(SimWindow));
    win->width = (width > 0) ? width : SIM_DEFAULT_WIDTH;
    win->height = (height > 0) ? height : SIM_DEFAULT_HEIGHT;
    win->vsync_enabled = true;
    win->hud_visible = true;
    win->first_mouse_sample = true;

    glfwSetErrorCallback(glfw_error_callback);
    if (!glfwInit()) {
        fprintf(stderr, "Fatal: Failed to initialize GLFW3.\n");
        return false;
    }

    /* Request strict OpenGL 4.5 Core Profile context */
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 5);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
    glfwWindowHint(GLFW_DOUBLEBUFFER, GLFW_TRUE);
    glfwWindowHint(GLFW_RED_BITS, 8);
    glfwWindowHint(GLFW_GREEN_BITS, 8);
    glfwWindowHint(GLFW_BLUE_BITS, 8);
    glfwWindowHint(GLFW_ALPHA_BITS, 8);
    glfwWindowHint(GLFW_DEPTH_BITS, 24);
    glfwWindowHint(GLFW_STENCIL_BITS, 8);

#ifndef NDEBUG
    glfwWindowHint(GLFW_OPENGL_DEBUG_CONTEXT, GLFW_TRUE);
#endif

    win->handle = glfwCreateWindow(win->width, win->height, title, NULL, NULL);
    if (!win->handle) {
        fprintf(stderr, "Fatal: Failed to create OpenGL 4.5 window. Verify NVIDIA drivers.\n");
        glfwTerminate();
        return false;
    }

    glfwMakeContextCurrent(win->handle);
    glfwSetWindowUserPointer(win->handle, win);

    /* Load OpenGL 4.5 entry points via GLAD */
    if (!gladLoadGLLoader((GLADloadproc)glfwGetProcAddress)) {
        fprintf(stderr, "Fatal: Failed to initialize GLAD OpenGL 4.5 loader.\n");
        glfwDestroyWindow(win->handle);
        glfwTerminate();
        return false;
    }

    /* Register GLFW input and resize callbacks */
    glfwSetFramebufferSizeCallback(win->handle, framebuffer_size_callback);
    glfwSetCursorPosCallback(win->handle, cursor_pos_callback);
    glfwSetMouseButtonCallback(win->handle, mouse_button_callback);
    glfwSetScrollCallback(win->handle, scroll_callback);
    glfwSetKeyCallback(win->handle, key_callback);

    window_set_vsync(win, true);

    /* Enable seamless cubemap filtering across the 4K HDR starfield faces */
    glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS);

    /* Enable OpenGL 4.5 Debug Output in Debug builds */
    GLint context_flags = 0;
    glGetIntegerv(GL_CONTEXT_FLAGS, &context_flags);
    if (context_flags & GL_CONTEXT_FLAG_DEBUG_BIT) {
        glEnable(GL_DEBUG_OUTPUT);
        glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
        glDebugMessageCallback(gl_debug_callback, NULL);
        glDebugMessageControl(GL_DONT_CARE, GL_DONT_CARE, GL_DONT_CARE, 0, NULL, GL_TRUE);
    }

    /* Print verified GPU and driver diagnostics */
    fprintf(stdout, "==============================================================\n");
    fprintf(stdout, "  OpenGL Vendor   : %s\n", (const char *)glGetString(GL_VENDOR));
    fprintf(stdout, "  OpenGL Renderer : %s\n", (const char *)glGetString(GL_RENDERER));
    fprintf(stdout, "  OpenGL Version  : %s\n", (const char *)glGetString(GL_VERSION));
    fprintf(stdout, "  GLSL Version    : %s\n", (const char *)glGetString(GL_SHADING_LANGUAGE_VERSION));
    fprintf(stdout, "==============================================================\n");

    win->last_time_sec = glfwGetTime();
    win->fps_smoothed = 60.0;
    win->frame_time_ms = 16.67;

    return true;
}

void window_begin_frame(SimWindow *win) {
    if (!win) {
        return;
    }
    win->mouse_dx = 0.0;
    win->mouse_dy = 0.0;
    win->scroll_dy = 0.0;

    glfwPollEvents();

    double now = glfwGetTime();
    double raw_dt = now - win->last_time_sec;
    win->last_time_sec = now;

    if (raw_dt <= 1e-6) {
        raw_dt = 1.0 / 60.0;
    }

    /* Compute true instantaneous FPS & frame time BEFORE clamping simulation physics dt */
    double inst_fps = 1.0 / raw_dt;
    double inst_ms  = raw_dt * 1000.0;
    win->fps_smoothed  = win->fps_smoothed * 0.85 + inst_fps * 0.15;
    win->frame_time_ms = win->frame_time_ms * 0.85 + inst_ms * 0.15;

    /* Clamp physics/camera integration step so orbital motion never jumps on lag spikes */
    win->delta_time_sec = (raw_dt > 0.1) ? 0.1 : raw_dt;
    win->elapsed_time_sec += win->delta_time_sec;
}

void window_end_frame(SimWindow *win) {
    if (win && win->handle) {
        glfwSwapBuffers(win->handle);
    }
}

bool window_should_close(const SimWindow *win) {
    if (!win || !win->handle) {
        return true;
    }
    return glfwWindowShouldClose(win->handle) != 0;
}

void window_set_vsync(SimWindow *win, bool enabled) {
    if (!win) {
        return;
    }
    win->vsync_enabled = enabled;
    glfwSwapInterval(enabled ? 1 : 0);
}

void window_destroy(SimWindow *win) {
    if (!win) {
        return;
    }
    if (win->handle) {
        glfwDestroyWindow(win->handle);
        win->handle = NULL;
    }
    glfwTerminate();
}