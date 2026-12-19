#ifndef GRAPHICS_SKYBOX_H
#define GRAPHICS_SKYBOX_H

/* ============================================================================
 * Module: src/graphics/skybox.h
 * Purpose: Allocates and procedurally generates the 4K-per-face (6 x 4096 x 4096)
 *          GL_RGBA16F High-Dynamic-Range (HDR) deep-space nebula, Milky Way
 *          dust lane, and multi-spectral starfield cubemap (`skybox_gen.comp`).
 *          Exact VRAM Footprint:
 *            6 faces * 4096 * 4096 * 8 bytes (GL_RGBA16F) = 805,306,368 bytes
 *                                                         = 768.00 MB VRAM.
 * ============================================================================ */

#include <glad/glad.h>
#include <stdbool.h>
#include <stddef.h>

#define SKYBOX_FACE_RES 4096

typedef struct SkyboxHDR {
    GLuint cubemap_tex;
    GLuint compute_prog;
    size_t vram_bytes;
} SkyboxHDR;

/* Allocate the 6x4096x4096 GL_RGBA16F cubemap (768.00 MB VRAM) and synthesize
 * all 6 faces on the GPU via `shaders/skybox_gen.comp`. */
bool skybox_init(SkyboxHDR *sky, const char *comp_shader_path);

/* Release the 4K HDR cubemap texture and compute program. */
void skybox_destroy(SkyboxHDR *sky);

#endif /* GRAPHICS_SKYBOX_H */
