/* ============================================================================
 * Module: src/graphics/postprocess.c
 * Purpose: Implements RGBA16F HDR ping-pong ray-tracing buffers, a 6-stage
 *          downsample/upsample Kawase-Gaussian Bloom FBO hierarchy, and ACES
 *          Filmic tone mapping with radial lens chromatic dispersion.
 * ============================================================================ */

#include "graphics/postprocess.h"
#include "graphics/shader.h"

#include <stdio.h>
#include <string.h>

static void destroy_resolution_targets(PostProcessPipeline *pp) {
    if (pp->hdr_raytrace_tex[0] || pp->hdr_raytrace_tex[1]) {
        glDeleteTextures(2, pp->hdr_raytrace_tex);
        pp->hdr_raytrace_tex[0] = 0;
        pp->hdr_raytrace_tex[1] = 0;
    }

    for (int i = 0; i < BLOOM_MIP_LEVELS; ++i) {
        if (pp->bloom_fbos[i][0] || pp->bloom_fbos[i][1]) {
            glDeleteFramebuffers(2, pp->bloom_fbos[i]);
            pp->bloom_fbos[i][0] = 0;
            pp->bloom_fbos[i][1] = 0;
        }
        if (pp->bloom_texs[i][0] || pp->bloom_texs[i][1]) {
            glDeleteTextures(2, pp->bloom_texs[i]);
            pp->bloom_texs[i][0] = 0;
            pp->bloom_texs[i][1] = 0;
        }
    }
    pp->total_vram_bytes = 0;
}

static GLuint create_rgba16f_2d_texture(int32_t w, int32_t h) {
    GLuint tex = 0;
    glCreateTextures(GL_TEXTURE_2D, 1, &tex);
    glTextureStorage2D(tex, 1, GL_RGBA16F, w, h);
    glTextureParameteri(tex, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTextureParameteri(tex, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTextureParameteri(tex, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTextureParameteri(tex, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return tex;
}

bool postprocess_resize(PostProcessPipeline *pp, int32_t new_width, int32_t new_height) {
    if (!pp || new_width <= 0 || new_height <= 0) {
        return false;
    }

    destroy_resolution_targets(pp);

    pp->width  = new_width;
    pp->height = new_height;
    pp->current_read_idx  = 0;
    pp->current_write_idx = 1;

    size_t vram_accum = 0;

    /* 1. Allocate double-buffered RGBA16F primary ray-tracing & temporal targets */
    for (int i = 0; i < 2; ++i) {
        pp->hdr_raytrace_tex[i] = create_rgba16f_2d_texture(new_width, new_height);
        /* Clear initial history to black */
        const uint16_t zero_rgba[4] = { 0, 0, 0, 0 };
        glClearTexImage(pp->hdr_raytrace_tex[i], 0, GL_RGBA, GL_HALF_FLOAT, zero_rgba);
        vram_accum += (size_t)new_width * (size_t)new_height * 8u;
    }

    /* 2. Allocate 6-level Ping-Pong RGBA16F Bloom FBO pyramid (1/2 -> 1/64 res) */
    int32_t mip_w = new_width / 2;
    int32_t mip_h = new_height / 2;

    for (int level = 0; level < BLOOM_MIP_LEVELS; ++level) {
        if (mip_w < 2) mip_w = 2;
        if (mip_h < 2) mip_h = 2;

        pp->bloom_widths[level]  = mip_w;
        pp->bloom_heights[level] = mip_h;

        glCreateFramebuffers(2, pp->bloom_fbos[level]);

        for (int ping = 0; ping < 2; ++ping) {
            pp->bloom_texs[level][ping] = create_rgba16f_2d_texture(mip_w, mip_h);
            glNamedFramebufferTexture(
                pp->bloom_fbos[level][ping],
                GL_COLOR_ATTACHMENT0,
                pp->bloom_texs[level][ping],
                0
            );

            GLenum status = glCheckNamedFramebufferStatus(
                pp->bloom_fbos[level][ping],
                GL_FRAMEBUFFER
            );
            if (status != GL_FRAMEBUFFER_COMPLETE) {
                fprintf(stderr, "Error: Bloom FBO level %d (ping %d) incomplete (0x%X)\n",
                        level, ping, status);
                return false;
            }
            vram_accum += (size_t)mip_w * (size_t)mip_h * 8u;
        }

        mip_w /= 2;
        mip_h /= 2;
    }

    pp->total_vram_bytes = vram_accum;
    return true;
}

bool postprocess_init(
    PostProcessPipeline *pp,
    int32_t width,
    int32_t height,
    const char *vert_path,
    const char *bloom_frag_path,
    const char *tonemap_frag_path
) {
    if (!pp) {
        return false;
    }
    memset(pp, 0, sizeof(PostProcessPipeline));

    pp->bloom_prog   = shader_create_graphics_from_files(vert_path, bloom_frag_path);
    pp->tonemap_prog = shader_create_graphics_from_files(vert_path, tonemap_frag_path);
    if (!pp->bloom_prog || !pp->tonemap_prog) {
        fprintf(stderr, "Fatal: Failed to compile HDR post-processing shaders.\n");
        return false;
    }

    glCreateVertexArrays(1, &pp->fullscreen_vao);

    return postprocess_resize(pp, width, height);
}

void postprocess_swap_temporal_buffers(PostProcessPipeline *pp) {
    if (!pp) {
        return;
    }
    int32_t tmp           = pp->current_read_idx;
    pp->current_read_idx  = pp->current_write_idx;
    pp->current_write_idx = tmp;
}

void postprocess_render(
    const PostProcessPipeline *pp,
    float bloom_intensity,
    float exposure,
    float chromatic_aberration
) {
    if (!pp) {
        return;
    }

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);

    glBindVertexArray(pp->fullscreen_vao);

    /* ========================================================================
     * Stage 1: Multi-Pass Physical Kawase + Separable Gaussian Bloom Pyramid
     *   Pass Mode 0: Bright-pass soft-knee threshold + 13-tap downsample
     *   Pass Mode 1: Horizontal 9-tap Gaussian + Kawase blur
     *   Pass Mode 2: Vertical 9-tap Gaussian + progressive tent upsample
     * ======================================================================== */
    glUseProgram(pp->bloom_prog);
    shader_set_int(pp->bloom_prog, "u_source_tex", 0);
    shader_set_int(pp->bloom_prog, "u_Prev_mip_tex", 1);

    /* 1A. Downsample & Blur across all 6 pyramid levels */
    for (int level = 0; level < BLOOM_MIP_LEVELS; ++level) {
        int32_t w = pp->bloom_widths[level];
        int32_t h = pp->bloom_heights[level];
        glViewport(0, 0, w, h);

        /* Pass 0: Threshold / Downsample into ping buffer [level][0] */
        glBindFramebuffer(GL_FRAMEBUFFER, pp->bloom_fbos[level][0]);
        GLuint src_tex = (level == 0)
            ? pp->hdr_raytrace_tex[pp->current_write_idx]
            : pp->bloom_texs[level - 1][1];

        glBindTextureUnit(0, src_tex);
        shader_set_int(pp->bloom_prog, "u_pass_mode", (level == 0) ? 0 : 1);
        shader_set_vec2(pp->bloom_prog, "u_texel_size", 1.0f / (float)w, 1.0f / (float)h);
        shader_set_vec2(pp->bloom_prog, "u_blur_dir", 1.0f, 0.0f);
        glDrawArrays(GL_TRIANGLES, 0, 3);

        /* Pass 1: Vertical Gaussian blur into pong buffer [level][1] */
        glBindFramebuffer(GL_FRAMEBUFFER, pp->bloom_fbos[level][1]);
        glBindTextureUnit(0, pp->bloom_texs[level][0]);
        shader_set_int(pp->bloom_prog, "u_pass_mode", 1);
        shader_set_vec2(pp->bloom_prog, "u_blur_dir", 0.0f, 1.0f);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }

    /* 1B. Progressive Tent-Filter Upsample from Level 5 -> Level 0 */
    for (int level = BLOOM_MIP_LEVELS - 2; level >= 0; --level) {
        int32_t w = pp->bloom_widths[level];
        int32_t h = pp->bloom_heights[level];
        glViewport(0, 0, w, h);

        glBindFramebuffer(GL_FRAMEBUFFER, pp->bloom_fbos[level][0]);
        glBindTextureUnit(0, pp->bloom_texs[level][1]);     /* Current level blurred */
        glBindTextureUnit(1, pp->bloom_texs[level + 1][1]); /* Coarser level upsampled */

        shader_set_int(pp->bloom_prog, "u_pass_mode", 2);
        shader_set_vec2(
            pp->bloom_prog,
            "u_texel_size",
            1.0f / (float)pp->bloom_widths[level + 1],
            1.0f / (float)pp->bloom_heights[level + 1]
        );
        glDrawArrays(GL_TRIANGLES, 0, 3);

        /* Copy combined upsample into [level][1] for next stage */
        glBindFramebuffer(GL_FRAMEBUFFER, pp->bloom_fbos[level][1]);
        glBindTextureUnit(0, pp->bloom_texs[level][0]);
        shader_set_int(pp->bloom_prog, "u_pass_mode", 1);
        shader_set_vec2(pp->bloom_prog, "u_texel_size", 1.0f / (float)w, 1.0f / (float)h);
        shader_set_vec2(pp->bloom_prog, "u_blur_dir", 0.0f, 0.0f);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }

    /* ========================================================================
     * Stage 2: Final Composite, Chromatic Aberration & ACES Filmic Tone Mapping
     * ======================================================================== */
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, pp->width, pp->height);

    glUseProgram(pp->tonemap_prog);
    glBindTextureUnit(0, pp->hdr_raytrace_tex[pp->current_write_idx]);
    glBindTextureUnit(1, pp->bloom_texs[0][1]);

    shader_set_int(pp->tonemap_prog, "u_hdr_scene", 0);
    shader_set_int(pp->tonemap_prog, "u_bloom_tex", 1);
    shader_set_float(pp->tonemap_prog, "u_bloom_intensity", bloom_intensity);
    shader_set_float(pp->tonemap_prog, "u_exposure", exposure);
    shader_set_float(pp->tonemap_prog, "u_chromatic_aberration", chromatic_aberration);

    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
}

void postprocess_destroy(PostProcessPipeline *pp) {
    if (!pp) {
        return;
    }
    destroy_resolution_targets(pp);
    if (pp->fullscreen_vao) {
        glDeleteVertexArrays(1, &pp->fullscreen_vao);
        pp->fullscreen_vao = 0;
    }
    if (pp->bloom_prog) {
        glDeleteProgram(pp->bloom_prog);
        pp->bloom_prog = 0;
    }
    if (pp->tonemap_prog) {
        glDeleteProgram(pp->tonemap_prog);
        pp->tonemap_prog = 0;
    }
}
