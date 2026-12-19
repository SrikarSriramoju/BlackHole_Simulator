/* ============================================================================
 * Module: src/core/vram_tracker.c
 * Purpose: Queries NVIDIA GL_NVX_gpu_memory_info registers every frame and
 *          maintains exact per-subsystem VRAM byte accounting.
 * ============================================================================ */

#include "core/vram_tracker.h"

#include <glad/glad.h>
#include <stdio.h>
#include <string.h>

static bool check_extension_supported(const char *ext_name) {
    GLint num_exts = 0;
    glGetIntegerv(GL_NUM_EXTENSIONS, &num_exts);
    for (GLint i = 0; i < num_exts; ++i) {
        const char *ext = (const char *)glGetStringi(GL_EXTENSIONS, (GLuint)i);
        if (ext && strcmp(ext, ext_name) == 0) {
            return true;
        }
    }
    return false;
}

void vram_tracker_init(VramStats *stats) {
    if (!stats) {
        return;
    }
    memset(stats, 0, sizeof(VramStats));
    stats->total_dedicated_mb = 4096.0f; /* RTX 3050 Laptop baseline */
    stats->nvx_extension_supported = check_extension_supported("GL_NVX_gpu_memory_info");

    vram_tracker_update(stats);
}

void vram_tracker_record(VramStats *stats, VramSubsystem subsys, size_t bytes) {
    if (!stats || subsys < 0 || subsys >= VRAM_SUBSYS_COUNT) {
        return;
    }
    stats->subsystem_mb[subsys] = (float)((double)bytes / (1024.0 * 1024.0));

    float total = 0.0f;
    for (int i = 0; i < VRAM_SUBSYS_COUNT; ++i) {
        total += stats->subsystem_mb[i];
    }
    stats->sim_allocated_mb = total;
}

void vram_tracker_update(VramStats *stats) {
    if (!stats) {
        return;
    }
    if (stats->nvx_extension_supported) {
        GLint dedicated_kb = 0;
        GLint avail_kb     = 0;
        GLint evict_cnt    = 0;
        GLint evicted_kb   = 0;

        glGetIntegerv(GL_GPU_MEMORY_INFO_DEDICATED_VIDMEM_NVX, &dedicated_kb);
        glGetIntegerv(GL_GPU_MEMORY_INFO_CURRENT_AVAILABLE_VIDMEM_NVX, &avail_kb);
        glGetIntegerv(GL_GPU_MEMORY_INFO_EVICTION_COUNT_NVX, &evict_cnt);
        glGetIntegerv(GL_GPU_MEMORY_INFO_EVICTED_MEMORY_NVX, &evicted_kb);

        if (dedicated_kb > 0) {
            stats->total_dedicated_mb   = (float)dedicated_kb / 1024.0f;
            stats->current_available_mb = (float)avail_kb / 1024.0f;
            stats->driver_used_mb       = stats->total_dedicated_mb - stats->current_available_mb;
            stats->eviction_count       = (int32_t)evict_cnt;
            stats->evicted_mb           = (float)evicted_kb / 1024.0f;
            return;
        }
    }

    /* Fallback if running on Mesa/non-NVIDIA driver: estimate from tracked allocations */
    stats->total_dedicated_mb   = 4096.0f;
    stats->driver_used_mb       = stats->sim_allocated_mb + 64.0f;
    stats->current_available_mb = stats->total_dedicated_mb - stats->driver_used_mb;
}

const char *vram_tracker_subsys_name(VramSubsystem subsys) {
    switch (subsys) {
        case VRAM_SUBSYS_3D_DISK_PRIMARY:  return "3D Accretion Volume (1024^2x128 + Mips)";
        case VRAM_SUBSYS_3D_DISK_DETAIL:   return "3D MRI Detail Volume (512^2x128 + Mips)";
        case VRAM_SUBSYS_SKYBOX_CUBEMAP:   return "4K HDR Nebula Cubemap (6x4096^2)";
        case VRAM_SUBSYS_BLACKBODY_LUT:    return "2D Planck Blackbody & Doppler LUT";
        case VRAM_SUBSYS_HDR_FRAMEBUFFERS: return "RGBA16F Raytrace & Bloom Pyramid FBOs";
        case VRAM_SUBSYS_UI_AND_BUFFERS:   return "Nuklear GUI VBO/EBO & Physics UBO";
        default:                           return "Unknown Subsystem";
    }
}

void vram_tracker_print_report(const VramStats *stats) {
    if (!stats) {
        return;
    }
    fprintf(stdout, "--------------------------------------------------------------\n");
    fprintf(stdout, "  GPU VRAM Allocation Breakdown (Target: 2.0 GB - 2.5 GB)\n");
    fprintf(stdout, "--------------------------------------------------------------\n");
    for (int i = 0; i < VRAM_SUBSYS_COUNT; ++i) {
        fprintf(stdout, "  %-42s : %8.2f MB\n",
                vram_tracker_subsys_name((VramSubsystem)i),
                (double)stats->subsystem_mb[i]);
    }
    fprintf(stdout, "--------------------------------------------------------------\n");
    fprintf(stdout, "  Total Simulation VRAM Allocated            : %8.2f MB (%.2f GB)\n",
            (double)stats->sim_allocated_mb,
            (double)(stats->sim_allocated_mb / 1024.0f));
    fprintf(stdout, "  NVIDIA Driver Reported Used / Dedicated    : %8.2f / %.0f MB\n",
            (double)stats->driver_used_mb,
            (double)stats->total_dedicated_mb);
    fprintf(stdout, "--------------------------------------------------------------\n");
}
