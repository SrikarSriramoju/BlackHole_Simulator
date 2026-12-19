#ifndef GRAPHICS_VOLUME_GEN_H
#define GRAPHICS_VOLUME_GEN_H

/* ============================================================================
 * Module: src/graphics/volume_gen.h
 * Purpose: Allocates and populates the two GPU 3D RGBA16F Volumetric Accretion
 *          Disk textures using `shaders/volume_gen.comp`:
 *          1. Primary 3D Disk Volume (1024 x 1024 x 128, GL_RGBA16F + Mips):
 *             - Base Level: 1024.00 MB
 *             - 10 Mip Levels: 146.29 MB (Total = 1,170.29 MB)
 *          2. Secondary 3D MRI Fine Filament Volume (512 x 512 x 128, GL_RGBA16F + Mips):
 *             - Base Level: 256.00 MB
 *             - 9 Mip Levels: 36.57 MB (Total = 292.57 MB)
 *          Combined Volumetric Subsystem VRAM = 1,462.86 MB (~1.43 GB).
 * ============================================================================ */

#include <glad/glad.h>
#include <stdbool.h>
#include <stddef.h>

#define VOL_PRIMARY_X 1024
#define VOL_PRIMARY_Y 1024
#define VOL_PRIMARY_Z 128
#define VOL_PRIMARY_MIPS 11

#define VOL_DETAIL_X  512
#define VOL_DETAIL_Y  512
#define VOL_DETAIL_Z  128
#define VOL_DETAIL_MIPS 10

typedef struct AccretionVolumeGPU {
    GLuint primary_tex3d;
    GLuint detail_tex3d;
    GLuint compute_prog;
    size_t primary_vram_bytes;
    size_t detail_vram_bytes;
} AccretionVolumeGPU;

/* Allocate the 3D RGBA16F textures on the GPU, dispatch `volume_gen.comp` in
 * z-slices to avoid Linux NVIDIA X11/Wayland watchdog timeouts (TDR), and build
 * trilinear mipmap pyramids. */
bool volume_gen_init(AccretionVolumeGPU *vol, const char *comp_shader_path);

/* Re-dispatch procedural 3D turbulence generation if seed/turbulence changes. */
void volume_gen_rebuild(AccretionVolumeGPU *vol, float seed_offset);

/* Release 3D textures and compute shader program. */
void volume_gen_destroy(AccretionVolumeGPU *vol);

#endif /* GRAPHICS_VOLUME_GEN_H */
