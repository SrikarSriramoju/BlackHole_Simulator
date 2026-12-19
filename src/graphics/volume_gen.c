/* ============================================================================
 * Module: src/graphics/volume_gen.c
 * Purpose: Allocates the 1024x1024x128 (1170.29 MB with mips) and 512x512x128
 *          (292.57 MB with mips) GL_RGBA16F 3D volumetric textures and populates
 *          them via sliced compute dispatches (`shaders/volume_gen.comp`).
 * ============================================================================ */

#include "graphics/volume_gen.h"
#include "graphics/shader.h"

#include <stdio.h>
#include <string.h>

static size_t compute_3d_mip_chain_bytes(size_t w, size_t h, size_t d, int mips, size_t bytes_per_voxel) {
    size_t total = 0;
    for (int m = 0; m < mips; ++m) {
        size_t mw = (w >> m) > 0 ? (w >> m) : 1;
        size_t mh = (h >> m) > 0 ? (h >> m) : 1;
        size_t md = (d >> m) > 0 ? (d >> m) : 1;
        total += mw * mh * md * bytes_per_voxel;
    }
    return total;
}

static GLuint create_3d_rgba16f_texture(GLsizei w, GLsizei h, GLsizei d, GLsizei mips) {
    GLuint tex = 0;
    glCreateTextures(GL_TEXTURE_3D, 1, &tex);
    glTextureStorage3D(tex, mips, GL_RGBA16F, w, h, d);

    glTextureParameteri(tex, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTextureParameteri(tex, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTextureParameteri(tex, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTextureParameteri(tex, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTextureParameteri(tex, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    return tex;
}

static void dispatch_volume_slices(
    GLuint prog,
    GLuint tex3d,
    int32_t width,
    int32_t height,
    int32_t depth,
    int32_t volume_mode,
    float seed_offset
) {
    glUseProgram(prog);
    glBindImageTexture(0, tex3d, 0, GL_TRUE, 0, GL_WRITE_ONLY, GL_RGBA16F);

    shader_set_vec3(prog, "u_volume_dims", (float)width, (float)height, (float)depth);
    shader_set_int(prog, "u_volume_mode", volume_mode);
    shader_set_float(prog, "u_seed_offset", seed_offset);

    /* Dispatch in chunks of 16 Z-slices at a time and flush so the NVIDIA Xorg/Wayland
     * display server stays responsive during startup generation */
    const int32_t slice_step = 16;
    const GLuint groups_x = (GLuint)((width + 7) / 8);
    const GLuint groups_y = (GLuint)((height + 7) / 8);

    for (int32_t z_offset = 0; z_offset < depth; z_offset += slice_step) {
        int32_t z_count = (z_offset + slice_step <= depth) ? slice_step : (depth - z_offset);
        GLuint groups_z = (GLuint)((z_count + 3) / 4);

        shader_set_int(prog, "u_z_offset", z_offset);
        glDispatchCompute(groups_x, groups_y, groups_z);
        glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
        glFlush();
    }

    glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);
    glGenerateTextureMipmap(tex3d);
}

bool volume_gen_init(AccretionVolumeGPU *vol, const char *comp_shader_path) {
    if (!vol) {
        return false;
    }
    memset(vol, 0, sizeof(AccretionVolumeGPU));

    vol->compute_prog = shader_create_compute_from_file(comp_shader_path);
    if (!vol->compute_prog) {
        fprintf(stderr, "Fatal: Failed to compile 3D volume generator compute shader.\n");
        return false;
    }

    fprintf(stdout, "[Graphics] Allocating Primary 3D Accretion Volume (1024x1024x128 RGBA16F + Mips = 1170.29 MB)...\n");
    vol->primary_tex3d = create_3d_rgba16f_texture(
        VOL_PRIMARY_X, VOL_PRIMARY_Y, VOL_PRIMARY_Z, VOL_PRIMARY_MIPS
    );
    vol->primary_vram_bytes = compute_3d_mip_chain_bytes(
        VOL_PRIMARY_X, VOL_PRIMARY_Y, VOL_PRIMARY_Z, VOL_PRIMARY_MIPS, 8u
    );

    fprintf(stdout, "[Graphics] Allocating Secondary 3D MRI Detail Volume (512x512x128 RGBA16F + Mips = 292.57 MB)...\n");
    vol->detail_tex3d = create_3d_rgba16f_texture(
        VOL_DETAIL_X, VOL_DETAIL_Y, VOL_DETAIL_Z, VOL_DETAIL_MIPS
    );
    vol->detail_vram_bytes = compute_3d_mip_chain_bytes(
        VOL_DETAIL_X, VOL_DETAIL_Y, VOL_DETAIL_Z, VOL_DETAIL_MIPS, 8u
    );

    volume_gen_rebuild(vol, 0.0f);
    return true;
}

void volume_gen_rebuild(AccretionVolumeGPU *vol, float seed_offset) {
    if (!vol || !vol->compute_prog) {
        return;
    }
    fprintf(stdout, "[Graphics] Synthesizing 3D Keplerian FBM & Spiral Wave Plasma Volumes on GPU...\n");
    dispatch_volume_slices(
        vol->compute_prog,
        vol->primary_tex3d,
        VOL_PRIMARY_X, VOL_PRIMARY_Y, VOL_PRIMARY_Z,
        0,
        seed_offset
    );

    dispatch_volume_slices(
        vol->compute_prog,
        vol->detail_tex3d,
        VOL_DETAIL_X, VOL_DETAIL_Y, VOL_DETAIL_Z,
        1,
        seed_offset + 137.5f
    );
    glFinish();
    fprintf(stdout, "[Graphics] 3D Volumetric Accretion Disk synthesis complete.\n");
}

void volume_gen_destroy(AccretionVolumeGPU *vol) {
    if (!vol) {
        return;
    }
    if (vol->primary_tex3d) {
        glDeleteTextures(1, &vol->primary_tex3d);
        vol->primary_tex3d = 0;
    }
    if (vol->detail_tex3d) {
        glDeleteTextures(1, &vol->detail_tex3d);
        vol->detail_tex3d = 0;
    }
    if (vol->compute_prog) {
        glDeleteProgram(vol->compute_prog);
        vol->compute_prog = 0;
    }
}
