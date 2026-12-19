/* ============================================================================
 * Module: src/ui/hud.c
 * Purpose: Integrates single-header `nuklear.h` with a dedicated OpenGL 4.5
 *          Core Profile vertex/index streaming renderer and GLFW input bridge.
 *          Provides real-time telemetry (FPS, frame time, NVIDIA VRAM meter
 *          via GL_NVX_gpu_memory_info), relativistic metric readouts, sliders,
 *          camera presets, and General Relativistic Planet Physics controls.
 * ============================================================================ */

#include "ui/hud.h"

#include <glad/glad.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Activate single-header Nuklear implementation with standard C math & allocators */
#define NK_INCLUDE_FIXED_TYPES
#define NK_INCLUDE_STANDARD_IO
#define NK_INCLUDE_STANDARD_VARARGS
#define NK_INCLUDE_DEFAULT_ALLOCATOR
#define NK_INCLUDE_VERTEX_BUFFER_OUTPUT
#define NK_INCLUDE_FONT_BAKING
#define NK_INCLUDE_DEFAULT_FONT
#define NK_IMPLEMENTATION

/* Suppress pedantic warnings inside third-party single-header nuklear.h */
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wsign-conversion"
#pragma GCC diagnostic ignored "-Wdouble-promotion"
#endif

#include "nuklear.h"

#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

#define HUD_MAX_VERTEX_BUFFER  (512 * 1024)
#define HUD_MAX_ELEMENT_BUFFER (128 * 1024)

typedef struct HudVertex {
    float   position[2];
    float   uv[2];
    nk_byte col[4];
} HudVertex;

struct HudContext {
    struct nk_context           ctx;
    struct nk_font_atlas        atlas;
    struct nk_buffer            cmds;
    struct nk_draw_null_texture tex_null;

    GLuint prog;
    GLuint vao;
    GLuint vbo;
    GLuint ebo;
    GLuint font_tex;
    GLint  u_proj_loc;
    GLint  u_tex_loc;
};

static const char *s_hud_vert_glsl =
    "#version 450 core\n"
    "layout(location = 0) in vec2 a_pos;\n"
    "layout(location = 1) in vec2 a_uv;\n"
    "layout(location = 2) in vec4 a_col;\n"
    "uniform mat4 u_proj;\n"
    "out vec2 v_uv;\n"
    "out vec4 v_col;\n"
    "void main() {\n"
    "    v_uv = a_uv;\n"
    "    v_col = a_col;\n"
    "    gl_Position = u_proj * vec4(a_pos.xy, 0.0, 1.0);\n"
    "}\n";

static const char *s_hud_frag_glsl =
    "#version 450 core\n"
    "in vec2 v_uv;\n"
    "in vec4 v_col;\n"
    "uniform sampler2D u_tex;\n"
    "out vec4 out_color;\n"
    "void main() {\n"
    "    out_color = v_col * texture(u_tex, v_uv);\n"
    "}\n";

static void apply_sleek_dark_theme(struct nk_context *ctx) {
    struct nk_color table[NK_COLOR_COUNT];
    table[NK_COLOR_TEXT]                    = nk_rgba(230, 238, 248, 255);
    table[NK_COLOR_WINDOW]                  = nk_rgba(14,  18,  26,  218);
    table[NK_COLOR_HEADER]                  = nk_rgba(24,  32,  48,  235);
    table[NK_COLOR_BORDER]                  = nk_rgba(65,  90,  130, 160);
    table[NK_COLOR_BUTTON]                  = nk_rgba(32,  48,  72,  230);
    table[NK_COLOR_BUTTON_HOVER]            = nk_rgba(52,  82,  126, 245);
    table[NK_COLOR_BUTTON_ACTIVE]           = nk_rgba(74,  122, 192, 255);
    table[NK_COLOR_TOGGLE]                  = nk_rgba(38,  46,  62,  230);
    table[NK_COLOR_TOGGLE_HOVER]            = nk_rgba(62,  84,  118, 240);
    table[NK_COLOR_TOGGLE_CURSOR]           = nk_rgba(245, 162, 54,  255);
    table[NK_COLOR_SELECT]                  = nk_rgba(35,  48,  68,  230);
    table[NK_COLOR_SELECT_ACTIVE]           = nk_rgba(64,  105, 165, 255);
    table[NK_COLOR_SLIDER]                  = nk_rgba(28,  36,  50,  230);
    table[NK_COLOR_SLIDER_CURSOR]           = nk_rgba(235, 148, 42,  255);
    table[NK_COLOR_SLIDER_CURSOR_HOVER]     = nk_rgba(255, 175, 68,  255);
    table[NK_COLOR_SLIDER_CURSOR_ACTIVE]    = nk_rgba(255, 195, 95,  255);
    table[NK_COLOR_PROPERTY]                = nk_rgba(26,  34,  48,  230);
    table[NK_COLOR_EDIT]                    = nk_rgba(22,  28,  40,  235);
    table[NK_COLOR_EDIT_CURSOR]             = nk_rgba(235, 235, 235, 255);
    table[NK_COLOR_COMBO]                   = nk_rgba(24,  32,  46,  235);
    table[NK_COLOR_CHART]                   = nk_rgba(28,  38,  54,  230);
    table[NK_COLOR_CHART_COLOR]             = nk_rgba(240, 152, 48,  255);
    table[NK_COLOR_CHART_COLOR_HIGHLIGHT]   = nk_rgba(255, 80,  60,  255);
    table[NK_COLOR_SCROLLBAR]               = nk_rgba(22,  28,  40,  220);
    table[NK_COLOR_SCROLLBAR_CURSOR]        = nk_rgba(58,  82,  118, 240);
    table[NK_COLOR_SCROLLBAR_CURSOR_HOVER]  = nk_rgba(78,  110, 158, 255);
    table[NK_COLOR_SCROLLBAR_CURSOR_ACTIVE] = nk_rgba(98,  138, 195, 255);
    table[NK_COLOR_TAB_HEADER]              = nk_rgba(26,  36,  54,  235);
    nk_style_from_table(ctx, table);

    ctx->style.window.rounding = 6.0f;
    ctx->style.button.rounding = 4.0f;
}

bool hud_init(HudOverlay *hud, SimWindow *win) {
    if (!hud || !win) {
        return false;
    }
    memset(hud, 0, sizeof(HudOverlay));

    HudContext *hc = (HudContext *)calloc(1, sizeof(HudContext));
    if (!hc) {
        return false;
    }
    hud->internal = hc;

    /* 1. Compile embedded OpenGL 4.5 Nuklear UI shader */
    GLuint vs = glCreateShader(GL_VERTEX_SHADER);
    glShaderSource(vs, 1, &s_hud_vert_glsl, NULL);
    glCompileShader(vs);

    GLuint fs = glCreateShader(GL_FRAGMENT_SHADER);
    glShaderSource(fs, 1, &s_hud_frag_glsl, NULL);
    glCompileShader(fs);

    hc->prog = glCreateProgram();
    glAttachShader(hc->prog, vs);
    glAttachShader(hc->prog, fs);
    glLinkProgram(hc->prog);
    glDeleteShader(vs);
    glDeleteShader(fs);

    hc->u_proj_loc = glGetUniformLocation(hc->prog, "u_proj");
    hc->u_tex_loc  = glGetUniformLocation(hc->prog, "u_tex");

    /* 2. Create OpenGL 4.5 VAO, VBO, and EBO via Direct State Access */
    glCreateVertexArrays(1, &hc->vao);
    glCreateBuffers(1, &hc->vbo);
    glCreateBuffers(1, &hc->ebo);

    glNamedBufferData(hc->vbo, HUD_MAX_VERTEX_BUFFER, NULL, GL_STREAM_DRAW);
    glNamedBufferData(hc->ebo, HUD_MAX_ELEMENT_BUFFER, NULL, GL_STREAM_DRAW);

    glVertexArrayVertexBuffer(hc->vao, 0, hc->vbo, 0, sizeof(HudVertex));
    glVertexArrayElementBuffer(hc->vao, hc->ebo);

    glEnableVertexArrayAttrib(hc->vao, 0);
    glEnableVertexArrayAttrib(hc->vao, 1);
    glEnableVertexArrayAttrib(hc->vao, 2);

    glVertexArrayAttribFormat(hc->vao, 0, 2, GL_FLOAT, GL_FALSE, (GLuint)offsetof(HudVertex, position));
    glVertexArrayAttribFormat(hc->vao, 1, 2, GL_FLOAT, GL_FALSE, (GLuint)offsetof(HudVertex, uv));
    glVertexArrayAttribFormat(hc->vao, 2, 4, GL_UNSIGNED_BYTE, GL_TRUE, (GLuint)offsetof(HudVertex, col));

    glVertexArrayAttribBinding(hc->vao, 0, 0);
    glVertexArrayAttribBinding(hc->vao, 1, 0);
    glVertexArrayAttribBinding(hc->vao, 2, 0);

    /* 3. Bake default crisp monospace font atlas & upload to GPU texture */
    nk_font_atlas_init_default(&hc->atlas);
    nk_font_atlas_begin(&hc->atlas);
    struct nk_font *font = nk_font_atlas_add_default(&hc->atlas, 15.0f, NULL);

    int atlas_w = 0, atlas_h = 0;
    const void *image = nk_font_atlas_bake(&hc->atlas, &atlas_w, &atlas_h, NK_FONT_ATLAS_RGBA32);

    glCreateTextures(GL_TEXTURE_2D, 1, &hc->font_tex);
    glTextureStorage2D(hc->font_tex, 1, GL_RGBA8, atlas_w, atlas_h);
    glTextureSubImage2D(hc->font_tex, 0, 0, 0, atlas_w, atlas_h, GL_RGBA, GL_UNSIGNED_BYTE, image);
    glTextureParameteri(hc->font_tex, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTextureParameteri(hc->font_tex, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

    nk_font_atlas_end(&hc->atlas, nk_handle_id((int)hc->font_tex), &hc->tex_null);

    nk_init_default(&hc->ctx, &font->handle);
    nk_buffer_init_default(&hc->cmds);
    apply_sleek_dark_theme(&hc->ctx);

    hud->vram_bytes = (size_t)HUD_MAX_VERTEX_BUFFER
                    + (size_t)HUD_MAX_ELEMENT_BUFFER
                    + (size_t)(atlas_w * atlas_h * 4);
    return true;
}

static void hud_forward_glfw_input(struct nk_context *ctx, SimWindow *win) {
    nk_input_begin(ctx);

    if (win->cursor_captured) {
        /* Do not forward mouse clicks to UI while right-mouse camera look is active */
        nk_input_end(ctx);
        return;
    }

    int mx = (int)win->mouse_x;
    int my = (int)win->mouse_y;
    nk_input_motion(ctx, mx, my);

    nk_input_button(ctx, NK_BUTTON_LEFT, mx, my,
                    glfwGetMouseButton(win->handle, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS);
    nk_input_button(ctx, NK_BUTTON_MIDDLE, mx, my,
                    glfwGetMouseButton(win->handle, GLFW_MOUSE_BUTTON_MIDDLE) == GLFW_PRESS);
    nk_input_button(ctx, NK_BUTTON_RIGHT, mx, my,
                    glfwGetMouseButton(win->handle, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS);

    if (fabs(win->scroll_dy) > 1e-4) {
        nk_input_scroll(ctx, nk_vec2(0.0f, (float)win->scroll_dy));
    }

    nk_input_end(ctx);
}

void hud_update_and_build(
    HudOverlay *hud,
    SimWindow *win,
    BlackHoleParams *params,
    Camera *cam,
    const VramStats *vram,
    PlanetSystem *planet_sys
) {
    if (!hud || !hud->internal || !win || !params || !cam || !vram) {
        return;
    }
    HudContext *hc = hud->internal;
    struct nk_context *ctx = &hc->ctx;

    hud->regenerate_volumes_requested = false;
    hud_forward_glfw_input(ctx, win);

    if (!win->hud_visible) {
        hud->wants_mouse_input = false;
        return;
    }

    const nk_flags win_flags = NK_WINDOW_BORDER
                             | NK_WINDOW_MOVABLE
                             | NK_WINDOW_SCALABLE
                             | NK_WINDOW_MINIMIZABLE
                             | NK_WINDOW_TITLE;

    if (nk_begin(ctx, "GARGANTUA // GR GEODESIC & VOLUMETRIC ENGINE",
                 nk_rect(18.0f, 18.0f, 430.0f, 840.0f), win_flags)) {

        char buf[160];

        /* ====================================================================
         * 1. REAL-TIME TELEMETRY & NVIDIA RTX 3050 VRAM MONITOR
         * ==================================================================== */
        if (nk_tree_push(ctx, NK_TREE_TAB, "1. GPU Performance & VRAM Telemetry", NK_MAXIMIZED)) {
            nk_layout_row_dynamic(ctx, 20.0f, 2);
            snprintf(buf, sizeof(buf), "FPS: %.1f (VSync: %s)",
                     win->fps_smoothed, win->vsync_enabled ? "ON" : "OFF");
            nk_label(ctx, buf, NK_TEXT_LEFT);

            snprintf(buf, sizeof(buf), "Frame Time: %.2f ms", win->frame_time_ms);
            nk_label(ctx, buf, NK_TEXT_RIGHT);

            nk_layout_row_dynamic(ctx, 20.0f, 1);
            snprintf(buf, sizeof(buf), "Sim VRAM Budget: %.1f MB / %.0f MB (%.2f GB)",
                     (double)vram->sim_allocated_mb,
                     (double)vram->total_dedicated_mb,
                     (double)(vram->sim_allocated_mb / 1024.0f));
            nk_label_colored(ctx, buf, NK_TEXT_LEFT, nk_rgb(255, 185, 75));

            /* Visual VRAM Progress Bar (scaled to 4096 MB dedicated GDDR6) */
            nk_size vram_cur = (nk_size)(vram->driver_used_mb > vram->sim_allocated_mb
                                         ? vram->driver_used_mb : vram->sim_allocated_mb);
            nk_size vram_max = (nk_size)(vram->total_dedicated_mb > 0.0f
                                         ? vram->total_dedicated_mb : 4096.0f);
            nk_prog(ctx, vram_cur, vram_max, NK_FIXED);

            snprintf(buf, sizeof(buf), "GL_NVX Driver Total Used: %.1f / %.0f MB (Free: %.1f MB)",
                     (double)vram->driver_used_mb,
                     (double)vram->total_dedicated_mb,
                     (double)vram->current_available_mb);
            nk_label(ctx, buf, NK_TEXT_LEFT);

            /* Per-subsystem breakdown */
            for (int i = 0; i < VRAM_SUBSYS_COUNT; ++i) {
                snprintf(buf, sizeof(buf), "  - %-34s: %6.1f MB",
                         vram_tracker_subsys_name((VramSubsystem)i),
                         (double)vram->subsystem_mb[i]);
                nk_label(ctx, buf, NK_TEXT_LEFT);
            }
            nk_tree_pop(ctx);
        }

        /* ====================================================================
         * 2. GENERAL RELATIVITY & METRIC PARAMETERS
         * ==================================================================== */
        if (nk_tree_push(ctx, NK_TREE_TAB, "2. Spacetime Metric & Geodesic Integrator", NK_MAXIMIZED)) {
            nk_layout_row_dynamic(ctx, 20.0f, 1);
            snprintf(buf, sizeof(buf), "r_s = %.2f | r_+ = %.2f | r_ph = %.2f | r_ISCO = %.2f",
                     (double)params->rs,
                     (double)params->r_horizon,
                     (double)params->r_photon_sphere,
                     (double)params->r_isco);
            nk_label_colored(ctx, buf, NK_TEXT_LEFT, nk_rgb(130, 210, 255));

            nk_property_float(ctx, "Black Hole Mass (M):", 0.50f, &params->mass_solar, 3.00f, 0.02f, 0.01f);
            nk_property_float(ctx, "Kerr Spin (a* = J/M^2):", 0.00f, &params->kerr_spin, 0.998f, 0.01f, 0.005f);
            nk_property_float(ctx, "RK4 Base Step (d_lambda):", 0.015f, &params->step_size_base, 0.12f, 0.002f, 0.001f);
            nk_property_int(ctx,   "Max RK4 Geodesic Steps:", 128, &params->max_rk4_steps, 900, 16, 4.0f);

            nk_layout_row_dynamic(ctx, 22.0f, 2);
            params->enable_kerr_metric = nk_check_label(ctx, "Kerr Frame-Dragging", params->enable_kerr_metric) != 0;
            params->enable_photon_ring = nk_check_label(ctx, "Photon Ring Sub-Step", params->enable_photon_ring) != 0;
            params->enable_beaming     = nk_check_label(ctx, "Doppler Beaming (g^4)", params->enable_beaming) != 0;
            params->enable_redshift    = nk_check_label(ctx, "Grav. Redshift (1+z)", params->enable_redshift) != 0;

            nk_layout_row_dynamic(ctx, 22.0f, 1);
            params->enable_aberration  = nk_check_label(ctx, "Relativistic Camera Aberration (SR)", params->enable_aberration) != 0;
            if (params->enable_aberration) {
                nk_property_float(ctx, "Camera Speed (beta = v/c):", 0.0f, &params->camera_beta, 0.80f, 0.01f, 0.005f);
            }

            bh_params_update_derived(params);
            nk_tree_pop(ctx);
        }

        /* ====================================================================
         * 3. VOLUMETRIC ACCRETION DISK & RADIATIVE TRANSFER
         * ==================================================================== */
        if (nk_tree_push(ctx, NK_TREE_TAB, "3. Volumetric Accretion Disk (3D RGBA16F)", NK_MAXIMIZED)) {
            nk_layout_row_dynamic(ctx, 22.0f, 1);
            nk_property_float(ctx, "Inner Radius (x r_ISCO):", 0.85f, &params->disk_inner_mult, 2.50f, 0.02f, 0.01f);
            nk_property_float(ctx, "Outer Radius (x r_s):", 6.0f, &params->disk_outer_rs, 26.0f, 0.25f, 0.1f);
            nk_property_float(ctx, "Disk Thickness (H / r_s):", 0.10f, &params->disk_thickness_rs, 1.50f, 0.02f, 0.01f);
            nk_property_float(ctx, "Peak Plasma Temp (K):", 2500.0f, &params->disk_temperature_k, 28000.0f, 200.0f, 50.0f);
            nk_property_float(ctx, "Optical Density (tau):", 0.20f, &params->disk_density, 6.00f, 0.05f, 0.02f);

            if (nk_button_label(ctx, "Reseed 3D Turbulence Volumes (GPU Compute)")) {
                hud->regenerate_volumes_requested = true;
            }
            nk_tree_pop(ctx);
        }

        /* ====================================================================
         * 4. CINEMATIC HDR POST-PROCESSING & CAMERA PRESETS
         * ==================================================================== */
        if (nk_tree_push(ctx, NK_TREE_TAB, "4. HDR Post-Processing & Camera Presets", NK_MAXIMIZED)) {
            nk_layout_row_dynamic(ctx, 22.0f, 1);
            nk_property_float(ctx, "Kawase Bloom Intensity:", 0.0f, &params->bloom_intensity, 2.50f, 0.03f, 0.01f);
            nk_property_float(ctx, "ACES Filmic Exposure:", 0.20f, &params->exposure, 4.00f, 0.03f, 0.01f);
            nk_property_float(ctx, "Chromatic Dispersion:", 0.0f, &params->chromatic_aberration, 0.015f, 0.0005f, 0.0002f);
            nk_property_float(ctx, "Temporal Accumulation:", 0.0f, &params->temporal_blend, 0.94f, 0.02f, 0.01f);

            nk_layout_row_dynamic(ctx, 22.0f, 2);
            cam->orbital_mode = nk_check_label(ctx, "Orbital Camera Mode", cam->orbital_mode) != 0;
            cam->auto_orbit   = nk_check_label(ctx, "Auto-Orbit Rotation", cam->auto_orbit) != 0;

            nk_layout_row_dynamic(ctx, 20.0f, 1);
            nk_label_colored(ctx, "Camera Presets (Hold Right-Mouse + WASD/Scroll):",
                             NK_TEXT_LEFT, nk_rgb(180, 200, 230));

            nk_layout_row_dynamic(ctx, 26.0f, 2);
            if (nk_button_label(ctx, "Inclined Gargantua View")) {
                camera_apply_preset(cam, CAM_PRESET_GARGANTUA_INCLINED, params->rs);
            }
            if (nk_button_label(ctx, "Equatorial Edge-On")) {
                camera_apply_preset(cam, CAM_PRESET_EQUATORIAL_EDGE_ON, params->rs);
            }
            if (nk_button_label(ctx, "Polar Orbit (Einstein Ring)")) {
                camera_apply_preset(cam, CAM_PRESET_POLAR_ORBIT, params->rs);
            }
            if (nk_button_label(ctx, "Photon Sphere Skim")) {
                camera_apply_preset(cam, CAM_PRESET_PHOTON_SPHERE_CLOSEUP, params->rs);
            }

            nk_layout_row_dynamic(ctx, 24.0f, 1);
            if (nk_button_label(ctx, "Reset All Physics & Visual Defaults")) {
                bh_params_set_defaults(params);
                camera_apply_preset(cam, CAM_PRESET_GARGANTUA_INCLINED, params->rs);
            }
            nk_tree_pop(ctx);
        }

        /* ====================================================================
         * 5. GENERAL RELATIVISTIC PLANET & CORE ENERGY ENGINE
         * ==================================================================== */
        if (planet_sys && nk_tree_push(ctx, NK_TREE_TAB,
            "5. Planet Physics & Core Energy (GR N-Body)", NK_MAXIMIZED)) {

            nk_layout_row_dynamic(ctx, 20.0f, 1);
            nk_label_colored(ctx, "Spawn Planet (Kerr Geodesic + Energetic Core):",
                             NK_TEXT_LEFT, nk_rgb(130, 255, 180));

            static float spawn_orbit_rs = 8.5f;
            nk_property_float(ctx, "Orbit Radius (x r_s):", 2.2f,
                              &spawn_orbit_rs, 24.0f, 0.25f, 0.1f);
            nk_property_float(ctx, "Eccentricity (e):", 0.0f,
                              &planet_sys->spawn_eccentricity, 0.72f, 0.02f, 0.01f);
            nk_property_float(ctx, "Inclination (deg):", -45.0f,
                              &planet_sys->spawn_inclination_deg, 45.0f, 1.0f, 0.5f);

            nk_layout_row_dynamic(ctx, 24.0f, 3);
            if (nk_button_label(ctx, "Earth")) {
                planet_spawn(planet_sys, PLANET_TYPE_EARTH,
                             spawn_orbit_rs, params->mass_solar, params->kerr_spin);
            }
            if (nk_button_label(ctx, "Jupiter")) {
                planet_spawn(planet_sys, PLANET_TYPE_JUPITER,
                             spawn_orbit_rs, params->mass_solar, params->kerr_spin);
            }
            if (nk_button_label(ctx, "Neutron Star")) {
                planet_spawn(planet_sys, PLANET_TYPE_NEUTRON_STAR,
                             spawn_orbit_rs, params->mass_solar, params->kerr_spin);
            }

            nk_layout_row_dynamic(ctx, 24.0f, 3);
            if (nk_button_label(ctx, "Super-Earth")) {
                planet_spawn(planet_sys, PLANET_TYPE_ROCKY_SUPER,
                             spawn_orbit_rs, params->mass_solar, params->kerr_spin);
            }
            if (nk_button_label(ctx, "Ice Giant")) {
                planet_spawn(planet_sys, PLANET_TYPE_ICE_GIANT,
                             spawn_orbit_rs, params->mass_solar, params->kerr_spin);
            }
            if (nk_button_label(ctx, "Molten World")) {
                planet_spawn(planet_sys, PLANET_TYPE_MOLTEN_WORLD,
                             spawn_orbit_rs, params->mass_solar, params->kerr_spin);
            }

            /* Quick Scenario Button: Tidal Plunge inside Roche Limit */
            nk_layout_row_dynamic(ctx, 24.0f, 1);
            if (nk_button_label(ctx, "Scenario: Earth Tidal Plunge (Roche Disruption)")) {
                float saved_ecc = planet_sys->spawn_eccentricity;
                planet_sys->spawn_eccentricity = 0.52f;
                planet_spawn(planet_sys, PLANET_TYPE_EARTH,
                             5.2f, params->mass_solar, params->kerr_spin);
                planet_sys->spawn_eccentricity = saved_ecc;
            }

            /* Simulation Controls */
            nk_layout_row_dynamic(ctx, 22.0f, 2);
            planet_sys->simulation_paused =
                nk_check_label(ctx, "Pause Physics",
                               planet_sys->simulation_paused) != 0;
            if (nk_button_label(ctx, "Remove All")) {
                planet_remove_all(planet_sys);
            }

            nk_layout_row_dynamic(ctx, 22.0f, 1);
            nk_property_float(ctx, "Time Scale:", 0.05f,
                              &planet_sys->time_scale, 20.0f, 0.1f, 0.05f);

            /* Per-Planet Live Telemetry */
            if (planet_sys->count > 0) {
                nk_layout_row_dynamic(ctx, 2.0f, 1);
                nk_spacing(ctx, 1);

                nk_layout_row_dynamic(ctx, 18.0f, 1);
                snprintf(buf, sizeof(buf), "Active Planets: %d / %d",
                         planet_sys->count, PLANET_MAX_COUNT);
                nk_label_colored(ctx, buf, NK_TEXT_LEFT, nk_rgb(255, 220, 120));

                for (int32_t pi = 0; pi < planet_sys->count; pi++) {
                    const Planet *p = &planet_sys->planets[pi];
                    if (!(p->flags & PLANET_FLAG_ACTIVE) &&
                        !(p->flags & PLANET_FLAG_CAPTURED)) {
                        continue;
                    }

                    float r_dist = sqrtf(p->pos[0] * p->pos[0]
                                       + p->pos[1] * p->pos[1]
                                       + p->pos[2] * p->pos[2]);

                    struct nk_color status_col = nk_rgb(130, 210, 255);
                    if (p->flags & PLANET_FLAG_CAPTURED) {
                        status_col = nk_rgb(255, 60, 60);
                    } else if (p->flags & PLANET_FLAG_INSPIRAL) {
                        status_col = nk_rgb(255, 140, 40);
                    } else if (p->flags & PLANET_FLAG_DISRUPTED) {
                        status_col = nk_rgb(255, 200, 50);
                    }

                    nk_layout_row_dynamic(ctx, 18.0f, 1);
                    snprintf(buf, sizeof(buf), "[%d] %s — r=%.2f r_s | v=%.3f c",
                             pi, p->name,
                             (double)(r_dist / params->rs),
                             (double)p->speed_fraction_c);
                    nk_label_colored(ctx, buf, NK_TEXT_LEFT, status_col);

                    /* Relativistic readout */
                    nk_layout_row_dynamic(ctx, 16.0f, 1);
                    snprintf(buf, sizeof(buf),
                             "  tau=%.2f | d_tau/dt=%.4f | z=%.3f | gamma=%.3f",
                             (double)p->proper_time,
                             (double)p->time_dilation,
                             (double)p->grav_redshift_z,
                             (double)p->lorentz_gamma);
                    nk_label(ctx, buf, NK_TEXT_LEFT);

                    /* Core Energy & Thermodynamic readout */
                    snprintf(buf, sizeof(buf),
                             "  T_core=%.0f K | T_surf=%.0f K | E_core=%.2e J",
                             (double)p->core_temperature_k,
                             (double)p->surface_temperature_k,
                             (double)p->core_energy_j);
                    nk_label_colored(ctx, buf, NK_TEXT_LEFT, nk_rgb(255, 175, 95));

                    /* Orbital elements */
                    snprintf(buf, sizeof(buf),
                             "  e=%.3f | a=%.2f | P=%.1f | dw=%.3f rad/orb",
                             (double)p->eccentricity,
                             (double)p->semi_major_axis,
                             (double)p->orbital_period,
                             (double)p->perihelion_precession_rate);
                    nk_label(ctx, buf, NK_TEXT_LEFT);

                    /* Tidal / structural readout */
                    snprintf(buf, sizeof(buf),
                             "  Tidal=%.3f | Spaghet=%.2f | Roche=%.2f r_s",
                             (double)p->tidal_force,
                             (double)p->spaghettification,
                             (double)(p->roche_limit / params->rs));
                    nk_label(ctx, buf, NK_TEXT_LEFT);

                    /* Energy readout */
                    snprintf(buf, sizeof(buf),
                             "  E_tot=%.4e | L=%.3f | P_tidal=%.2e W",
                             (double)p->total_energy,
                             (double)p->angular_momentum,
                             (double)p->tidal_heating_w);
                    nk_label(ctx, buf, NK_TEXT_LEFT);

                    /* Remove button per planet */
                    nk_layout_row_dynamic(ctx, 20.0f, 2);
                    snprintf(buf, sizeof(buf), "Remove #%d", pi);
                    if (nk_button_label(ctx, buf)) {
                        planet_remove(planet_sys, pi);
                        break;
                    }
                    nk_spacing(ctx, 1);
                }

                /* System conservation readout */
                nk_layout_row_dynamic(ctx, 2.0f, 1);
                nk_spacing(ctx, 1);
                nk_layout_row_dynamic(ctx, 16.0f, 1);
                snprintf(buf, sizeof(buf),
                         "System: E_total=%.4e | L_total=%.4f",
                         (double)planet_sys->total_system_energy,
                         (double)planet_sys->total_angular_momentum);
                nk_label_colored(ctx, buf, NK_TEXT_LEFT, nk_rgb(180, 180, 180));
            }

            nk_tree_pop(ctx);
        }
    }
    nk_end(ctx);

    hud->wants_mouse_input = (nk_item_is_any_active(ctx) != 0) || (nk_window_is_any_hovered(ctx) != 0);
}

void hud_render(HudOverlay *hud, int32_t width, int32_t height) {
    if (!hud || !hud->internal || width <= 0 || height <= 0) {
        return;
    }
    HudContext *hc = hud->internal;

    /* Orthographic projection matrix mapping [0..W, 0..H] to NDC [-1..1] */
    const float ortho[4][4] = {
        {  2.0f / (float)width,  0.0f,                  0.0f, 0.0f },
        {  0.0f,                -2.0f / (float)height,  0.0f, 0.0f },
        {  0.0f,                 0.0f,                 -1.0f, 0.0f },
        { -1.0f,                 1.0f,                  0.0f, 1.0f }
    };

    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_CULL_FACE);
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_SCISSOR_TEST);

    glUseProgram(hc->prog);
    glUniform1i(hc->u_tex_loc, 0);
    glUniformMatrix4fv(hc->u_proj_loc, 1, GL_FALSE, &ortho[0][0]);

    glBindVertexArray(hc->vao);

    /* Map VBO/EBO buffers and convert Nuklear draw commands into triangles */
    void *vertices = glMapNamedBuffer(hc->vbo, GL_WRITE_ONLY);
    void *elements = glMapNamedBuffer(hc->ebo, GL_WRITE_ONLY);

    if (vertices && elements) {
        static const struct nk_draw_vertex_layout_element vertex_layout[] = {
            { NK_VERTEX_POSITION, NK_FORMAT_FLOAT,    offsetof(HudVertex, position) },
            { NK_VERTEX_TEXCOORD, NK_FORMAT_FLOAT,    offsetof(HudVertex, uv)       },
            { NK_VERTEX_COLOR,    NK_FORMAT_R8G8B8A8, offsetof(HudVertex, col)      },
            { NK_VERTEX_LAYOUT_END }
        };

        struct nk_convert_config config;
        memset(&config, 0, sizeof(config));
        config.vertex_layout        = vertex_layout;
        config.vertex_size          = sizeof(HudVertex);
        config.vertex_alignment     = NK_ALIGNOF(HudVertex);
        config.tex_null             = hc->tex_null;
        config.circle_segment_count = 22;
        config.curve_segment_count  = 22;
        config.arc_segment_count    = 22;
        config.global_alpha         = 1.0f;
        config.shape_AA             = NK_ANTI_ALIASING_ON;
        config.line_AA              = NK_ANTI_ALIASING_ON;

        struct nk_buffer vbuf, ebuf;
        nk_buffer_init_fixed(&vbuf, vertices, (nk_size)HUD_MAX_VERTEX_BUFFER);
        nk_buffer_init_fixed(&ebuf, elements, (nk_size)HUD_MAX_ELEMENT_BUFFER);
        nk_convert(&hc->ctx, &hc->cmds, &vbuf, &ebuf, &config);
    }

    glUnmapNamedBuffer(hc->vbo);
    glUnmapNamedBuffer(hc->ebo);

    const struct nk_draw_command *cmd = NULL;
    uintptr_t offset_bytes = 0;

    nk_draw_foreach(cmd, &hc->ctx, &hc->cmds) {
        if (!cmd->elem_count) {
            continue;
        }
        glBindTextureUnit(0, (GLuint)cmd->texture.id);
        glScissor(
            (GLint)(cmd->clip_rect.x),
            (GLint)((float)height - (cmd->clip_rect.y + cmd->clip_rect.h)),
            (GLint)(cmd->clip_rect.w),
            (GLint)(cmd->clip_rect.h)
        );
        glDrawElements(
            GL_TRIANGLES,
            (GLsizei)cmd->elem_count,
            GL_UNSIGNED_SHORT,
            (const void *)offset_bytes
        );
        offset_bytes += (uintptr_t)cmd->elem_count * sizeof(nk_draw_index);
    }

    nk_clear(&hc->ctx);
    nk_buffer_clear(&hc->cmds);

    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glBindVertexArray(0);
}

void hud_destroy(HudOverlay *hud) {
    if (!hud || !hud->internal) {
        return;
    }
    HudContext *hc = hud->internal;
    nk_font_atlas_clear(&hc->atlas);
    nk_buffer_free(&hc->cmds);
    nk_free(&hc->ctx);

    if (hc->prog)     glDeleteProgram(hc->prog);
    if (hc->font_tex) glDeleteTextures(1, &hc->font_tex);
    if (hc->vbo)      glDeleteBuffers(1, &hc->vbo);
    if (hc->ebo)      glDeleteBuffers(1, &hc->ebo);
    if (hc->vao)      glDeleteVertexArrays(1, &hc->vao);

    free(hc);
    hud->internal = NULL;
}