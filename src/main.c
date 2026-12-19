/* ============================================================================
 * Module: src/main.c
 * Purpose: Primary C17 application entry point, GPU subsystem orchestration,
 *          VRAM budget verification (~2,311.05 MB / 2.26 GB on RTX 3050),
 *          live CLI FPS/VRAM status bar, and real-time OpenGL 4.5 Compute
 *          Geodesic Ray-Tracing + GR Planet Physics loop.
 * ============================================================================ */

#include "core/vram_tracker.h"
#include "core/window.h"
#include "graphics/postprocess.h"
#include "graphics/shader.h"
#include "graphics/skybox.h"
#include "graphics/volume_gen.h"
#include "physics/blackhole_math.h"
#include "physics/planet.h"
#include "scene/camera.h"
#include "ui/hud.h"

#include <glad/glad.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

int main(void) {
    SimWindow           window;
    VramStats           vram;
    BlackHoleParams     params;
    BlackHolePhysicsGPU physics_gpu;
    AccretionVolumeGPU  volumes;
    SkyboxHDR           skybox;
    PostProcessPipeline postproc;
    Camera              camera;
    HudOverlay          hud;
    PlanetSystem        planet_sys;

    /* 1. Initialize OpenGL 4.5 Core Window & GLFW Context */
    if (!window_init(&window, SIM_DEFAULT_WIDTH, SIM_DEFAULT_HEIGHT,
                     "Gargantua — Real-Time C17 / OpenGL 4.5 Black Hole Geodesic Simulation")) {
        return EXIT_FAILURE;
    }

    /* 2. Initialize NVIDIA GL_NVX_gpu_memory_info VRAM Telemetry */
    vram_tracker_init(&vram);

    /* 3. Initialize Relativistic Parameters, UBO, and 2D Blackbody/Doppler LUT (32.00 MB) */
    bh_params_set_defaults(&params);
    if (!bh_physics_gpu_init(&physics_gpu)) {
        window_destroy(&window);
        return EXIT_FAILURE;
    }
    vram_tracker_record(&vram, VRAM_SUBSYS_BLACKBODY_LUT, physics_gpu.lut_vram_bytes);

    /* 4. Allocate & Synthesize 3D RGBA16F Volumetric Accretion Disks (1,462.86 MB) */
    if (!volume_gen_init(&volumes, "shaders/volume_gen.comp")) {
        bh_physics_gpu_destroy(&physics_gpu);
        window_destroy(&window);
        return EXIT_FAILURE;
    }
    vram_tracker_record(&vram, VRAM_SUBSYS_3D_DISK_PRIMARY, volumes.primary_vram_bytes);
    vram_tracker_record(&vram, VRAM_SUBSYS_3D_DISK_DETAIL,  volumes.detail_vram_bytes);

    /* 5. Allocate & Synthesize 4K-per-Face RGBA16F HDR Deep-Space Cubemap (768.00 MB) */
    if (!skybox_init(&skybox, "shaders/skybox_gen.comp")) {
        volume_gen_destroy(&volumes);
        bh_physics_gpu_destroy(&physics_gpu);
        window_destroy(&window);
        return EXIT_FAILURE;
    }
    vram_tracker_record(&vram, VRAM_SUBSYS_SKYBOX_CUBEMAP, skybox.vram_bytes);

    /* 6. Initialize RGBA16F HDR Ray-Tracing Buffers & 6-Level Bloom Pyramid (42.19 MB) */
    if (!postprocess_init(&postproc, window.width, window.height,
                          "shaders/fullscreen.vert",
                          "shaders/bloom.frag",
                          "shaders/tonemap.frag")) {
        skybox_destroy(&skybox);
        volume_gen_destroy(&volumes);
        bh_physics_gpu_destroy(&physics_gpu);
        window_destroy(&window);
        return EXIT_FAILURE;
    }
    vram_tracker_record(&vram, VRAM_SUBSYS_HDR_FRAMEBUFFERS, postproc.total_vram_bytes);

    /* 7. Compile Primary General Relativistic RK4 Geodesic Compute Shader */
    GLuint geodesic_comp = shader_create_compute_from_file("shaders/geodesic.comp");
    if (!geodesic_comp) {
        postprocess_destroy(&postproc);
        skybox_destroy(&skybox);
        volume_gen_destroy(&volumes);
        bh_physics_gpu_destroy(&physics_gpu);
        window_destroy(&window);
        return EXIT_FAILURE;
    }

    /* 8. Initialize Camera & Nuklear OpenGL 4.5 Immediate-Mode HUD */
    camera_init(&camera);
    if (!hud_init(&hud, &window)) {
        glDeleteProgram(geodesic_comp);
        postprocess_destroy(&postproc);
        skybox_destroy(&skybox);
        volume_gen_destroy(&volumes);
        bh_physics_gpu_destroy(&physics_gpu);
        window_destroy(&window);
        return EXIT_FAILURE;
    }

    /* 9. Initialize GR Planet Physics System (SSBO ~1.0 KB VRAM) & Spawn Default Earth */
    if (!planet_system_init(&planet_sys)) {
        fprintf(stderr, "[Error] Failed to initialize planet system.\n");
        hud_destroy(&hud);
        glDeleteProgram(geodesic_comp);
        postprocess_destroy(&postproc);
        skybox_destroy(&skybox);
        volume_gen_destroy(&volumes);
        bh_physics_gpu_destroy(&physics_gpu);
        window_destroy(&window);
        return EXIT_FAILURE;
    }
    planet_spawn(&planet_sys, PLANET_TYPE_EARTH, 8.5f, params.mass_solar, params.kerr_spin);

    vram_tracker_record(&vram, VRAM_SUBSYS_UI_AND_BUFFERS,
                        hud.vram_bytes + sizeof(BlackHoleUBOData) + planet_sys.ssbo_vram_bytes);

    vram_tracker_update(&vram);
    vram_tracker_print_report(&vram);

    uint32_t frame_index        = 0;
    float    seed_counter       = 1.0f;
    double   cli_last_print_sec = window.last_time_sec;
    uint32_t cli_frame_counter  = 0;

    /* ========================================================================
     * MAIN REAL-TIME SIMULATION LOOP
     * ======================================================================== */
    while (!window_should_close(&window)) {
        window_begin_frame(&window);
        cli_frame_counter++;

        /* Handle dynamic framebuffer resize */
        if (window.framebuffer_resized) {
            postprocess_resize(&postproc, window.width, window.height);
            vram_tracker_record(&vram, VRAM_SUBSYS_HDR_FRAMEBUFFERS, postproc.total_vram_bytes);
            window.framebuffer_resized = false;
            frame_index = 0;
        }

        /* Update live NVIDIA VRAM telemetry (`GL_NVX_gpu_memory_info`) */
        vram_tracker_update(&vram);

        /* Live CLI FPS, Frame Time & VRAM Telemetry Monitor (updates every 0.25s) */
        double cli_elapsed = window.last_time_sec - cli_last_print_sec;
        if (cli_elapsed >= 0.25) {
            double avg_fps = (double)cli_frame_counter / cli_elapsed;
            double avg_ms  = (cli_elapsed * 1000.0) / (double)(cli_frame_counter > 0 ? cli_frame_counter : 1);

            fprintf(stdout,
                    "\r\033[K[CLI Telemetry] FPS: %6.1f (EMA: %5.1f) | Frame: %5.2f ms | "
                    "VRAM: %6.1f / %.0f MB (Sim: %.1f MB) | Planets: %d | Spin a*: %.3f",
                    avg_fps,
                    window.fps_smoothed,
                    avg_ms,
                    (double)vram.driver_used_mb,
                    (double)vram.total_dedicated_mb,
                    (double)vram.sim_allocated_mb,
                    planet_sys.count,
                    (double)params.kerr_spin);
            fflush(stdout);

            cli_last_print_sec = window.last_time_sec;
            cli_frame_counter  = 0;
        }

        /* Build Nuklear HUD and process interactive sliders/toggles */
        hud_update_and_build(&hud, &window, &params, &camera, &vram, &planet_sys);

        if (hud.regenerate_volumes_requested) {
            fprintf(stdout, "\n");
            volume_gen_rebuild(&volumes, seed_counter * 43.17f);
            seed_counter += 1.0f;
            frame_index = 0;
        }

        /* Update orbital / WASD camera kinematics */
        camera_update(&camera, &window, params.rs, hud.wants_mouse_input);
        if (camera.moved_this_frame) {
            frame_index = 0;
        }

        /* Update General Relativistic Planet Physics (Yoshida 4th-order symplectic) */
        float disk_inner_r = params.r_isco * fmaxf(0.8f, params.disk_inner_mult);
        float disk_outer_r = fmaxf(disk_inner_r + 1.0f, params.disk_outer_rs * params.rs);
        float disk_half_h  = params.disk_thickness_rs * params.rs;
        planet_system_update(
            &planet_sys,
            (float)window.delta_time_sec,
            params.mass_solar,
            params.kerr_spin,
            params.rs,
            params.r_horizon,
            params.r_isco,
            params.r_photon_sphere,
            disk_inner_r,
            disk_outer_r,
            disk_half_h
        );

        /* Swap temporal accumulation buffers and upload std140 UBO */
        postprocess_swap_temporal_buffers(&postproc);

        float fov_rad = camera.fov_deg * ((float)M_PI / 180.0f);
        /* Reset temporal blend on frame 0 after camera movement, and cap blend
         * when planets are actively moving so orbiting planets never ghost */
        BlackHoleParams frame_params = params;
        if (frame_index == 0) {
            frame_params.temporal_blend = 0.0f;
        } else if (planet_sys.count > 0 && !planet_sys.simulation_paused) {
            frame_params.temporal_blend = fminf(frame_params.temporal_blend, 0.35f);
        }

        bh_physics_gpu_upload_ubo(
            &physics_gpu,
            &frame_params,
            camera.position,
            camera.forward,
            camera.right,
            camera.up,
            camera.velocity_dir,
            fov_rad,
            window.width,
            window.height,
            (float)window.elapsed_time_sec,
            frame_index
        );

        /* ====================================================================
         * STAGE 1: Dispatch General Relativistic RK4 Geodesic Compute Shader
         * Workgroup size = 16 x 16 threads (256 threads / Ampere SM warp-aligned)
         * ==================================================================== */
        glUseProgram(geodesic_comp);

        /* Bind current HDR write target (unit 0) and previous temporal frame (unit 1) */
        glBindImageTexture(
            0,
            postproc.hdr_raytrace_tex[postproc.current_write_idx],
            0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA16F
        );
        glBindImageTexture(
            1,
            postproc.hdr_raytrace_tex[postproc.current_read_idx],
            0, GL_FALSE, 0, GL_READ_ONLY, GL_RGBA16F
        );

        /* Bind 3D Accretion Volumes, 4K HDR Skybox Cubemap, and 2D Blackbody LUT */
        glBindTextureUnit(0, volumes.primary_tex3d);
        glBindTextureUnit(1, volumes.detail_tex3d);
        glBindTextureUnit(2, skybox.cubemap_tex);
        glBindTextureUnit(3, physics_gpu.blackbody_lut_tex);

        /* Bind Planet System SSBO at binding = 1 for sphere intersection */
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, planet_sys.ssbo_handle);

        /* Upload planet count as a uniform */
        GLint planet_count_loc = glGetUniformLocation(geodesic_comp, "u_planet_count");
        if (planet_count_loc >= 0) {
            glUniform1i(planet_count_loc, planet_sys.count);
        }

        GLuint groups_x = (GLuint)((window.width  + 15) / 16);
        GLuint groups_y = (GLuint)((window.height + 15) / 16);
        glDispatchCompute(groups_x, groups_y, 1);

        /* Ensure all compute shader image writes complete before Bloom sampling */
        glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);

        /* ====================================================================
         * STAGE 2: Multi-Pass HDR Kawase/Gaussian Bloom & ACES Tone Mapping
         * ==================================================================== */
        postprocess_render(
            &postproc,
            params.bloom_intensity,
            params.exposure,
            params.chromatic_aberration
        );

        /* ====================================================================
         * STAGE 3: Render Translucent Nuklear Immediate-Mode HUD Overlay
         * ==================================================================== */
        if (window.hud_visible) {
            hud_render(&hud, window.width, window.height);
        }

        window_end_frame(&window);
        frame_index++;
    }

    fprintf(stdout, "\n[BlackHoleSim] Shutting down cleanly.\n");

    /* Cleanly release all GPU and CPU resources with zero memory leaks */
    hud_destroy(&hud);
    planet_system_destroy(&planet_sys);
    glDeleteProgram(geodesic_comp);
    postprocess_destroy(&postproc);
    skybox_destroy(&skybox);
    volume_gen_destroy(&volumes);
    bh_physics_gpu_destroy(&physics_gpu);
    window_destroy(&window);

    return EXIT_SUCCESS;
}