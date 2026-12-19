#ifndef CORE_VRAM_TRACKER_H
#define CORE_VRAM_TRACKER_H

/* ============================================================================
 * Module: src/core/vram_tracker.h
 * Purpose: Real-time GPU VRAM telemetry using NVIDIA's proprietary extension
 *          GL_NVX_gpu_memory_info (with fallback to explicit subsystem accounting)
 *          engineered for the NVIDIA GeForce RTX 3050 Laptop (4096 MB VRAM).
 * ============================================================================ */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Official Khronos / NVIDIA token constants for GL_NVX_gpu_memory_info */
#ifndef GL_GPU_MEMORY_INFO_DEDICATED_VIDMEM_NVX
#define GL_GPU_MEMORY_INFO_DEDICATED_VIDMEM_NVX          0x9047
#define GL_GPU_MEMORY_INFO_TOTAL_AVAILABLE_MEMORY_NVX    0x9048
#define GL_GPU_MEMORY_INFO_CURRENT_AVAILABLE_VIDMEM_NVX  0x9049
#define GL_GPU_MEMORY_INFO_EVICTION_COUNT_NVX            0x904A
#define GL_GPU_MEMORY_INFO_EVICTED_MEMORY_NVX            0x904B
#endif

typedef enum VramSubsystem {
    VRAM_SUBSYS_3D_DISK_PRIMARY = 0, /* 1024x1024x128 RGBA16F + Mips: 1170.29 MB */
    VRAM_SUBSYS_3D_DISK_DETAIL,      /* 512x512x128 RGBA16F + Mips:    292.57 MB */
    VRAM_SUBSYS_SKYBOX_CUBEMAP,      /* 6x4096x4096 RGBA16F:           768.00 MB */
    VRAM_SUBSYS_BLACKBODY_LUT,       /* 2048x2048 RGBA16F:              32.00 MB */
    VRAM_SUBSYS_HDR_FRAMEBUFFERS,    /* Raytrace + Bloom FBO pyramid:   42.19 MB */
    VRAM_SUBSYS_UI_AND_BUFFERS,      /* Nuklear VBO/EBO + UBOs:          4.00 MB */
    VRAM_SUBSYS_COUNT
} VramSubsystem;

typedef struct VramStats {
    bool   nvx_extension_supported;
    float  total_dedicated_mb;       /* 4096.0 MB on RTX 3050 Laptop */
    float  current_available_mb;     /* Free dedicated VRAM reported by NVIDIA driver */
    float  driver_used_mb;           /* Total - Available (includes X11/Wayland + app) */
    float  sim_allocated_mb;         /* Exact tracked allocation by our textures/FBOs */
    float  subsystem_mb[VRAM_SUBSYS_COUNT];
    int32_t eviction_count;
    float  evicted_mb;
} VramStats;

/* Initialize VRAM tracker and detect GL_NVX_gpu_memory_info support. */
void vram_tracker_init(VramStats *stats);

/* Record or update exact byte allocation for a specific simulation subsystem. */
void vram_tracker_record(VramStats *stats, VramSubsystem subsys, size_t bytes);

/* Query live NVIDIA hardware counters (`GL_NVX_gpu_memory_info`). */
void vram_tracker_update(VramStats *stats);

/* Return human-readable label for each subsystem in the HUD breakdown. */
const char *vram_tracker_subsys_name(VramSubsystem subsys);

/* Print detailed VRAM budget report to stdout. */
void vram_tracker_print_report(const VramStats *stats);

#endif /* CORE_VRAM_TRACKER_H */
