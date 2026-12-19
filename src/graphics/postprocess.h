#ifndef GRAPHICS_POSTPROCESS_H
#define GRAPHICS_POSTPROCESS_H

/* ============================================================================
 * Module: src/graphics/postprocess.h
 * Purpose: Manages the RGBA16F High-Dynamic-Range (HDR) ray-tracing output
 *          buffers (with double-buffered temporal accumulation), a 6-level
 *          ping-pong physical Kawase/Gaussian Bloom mipmap pyramid for the
 *          relativistically beamed photon sphere glow, radial chromatic
 *          aberration, and Narkowicz ACES Filmic tone mapping.
 * ============================================================================ */

#include <glad/glad.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define BLOOM_MIP_LEVELS 6

typedef struct PostProcessPipeline {
    int32_t width;
    int32_t height;

    /* Double-buffered RGBA16F ray-tracing accumulation targets (1920x1080x8B x 2) */
    GLuint  hdr_raytrace_tex[2];
    int32_t current_read_idx;
    int32_t current_write_idx;

    /* Multi-pass Ping-Pong RGBA16F Bloom FBO & Texture Pyramid (6 levels x 2) */
    GLuint  bloom_fbos[BLOOM_MIP_LEVELS][2];
    GLuint  bloom_texs[BLOOM_MIP_LEVELS][2];
    int32_t bloom_widths[BLOOM_MIP_LEVELS];
    int32_t bloom_heights[BLOOM_MIP_LEVELS];

    /* Empty VAO for attribute-less fullscreen triangle rendering (3 vertices) */
    GLuint  fullscreen_vao;

    /* Post-processing shader programs */
    GLuint  bloom_prog;
    GLuint  tonemap_prog;

    size_t  total_vram_bytes;
} PostProcessPipeline;

/* Initialize HDR ray-trace image targets, bloom FBO pyramid, and shaders. */
bool postprocess_init(
    PostProcessPipeline *pp,
    int32_t width,
    int32_t height,
    const char *vert_path,
    const char *bloom_frag_path,
    const char *tonemap_frag_path
);

/* Recreate resolution-dependent HDR targets and bloom pyramid on window resize. */
bool postprocess_resize(PostProcessPipeline *pp, int32_t new_width, int32_t new_height);

/* Swap temporal read/write ping-pong indices before dispatching `geodesic.comp`. */
void postprocess_swap_temporal_buffers(PostProcessPipeline *pp);

/* Execute the multi-pass Kawase/Gaussian bloom pyramid and render the ACES
 * tone-mapped + chromatically aberrated final image to the default framebuffer. */
void postprocess_render(
    const PostProcessPipeline *pp,
    float bloom_intensity,
    float exposure,
    float chromatic_aberration
);

/* Destroy all HDR textures, FBOs, VAO, and post-processing shader programs. */
void postprocess_destroy(PostProcessPipeline *pp);

#endif /* GRAPHICS_POSTPROCESS_H */
