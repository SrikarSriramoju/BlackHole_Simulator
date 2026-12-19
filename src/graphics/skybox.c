/* ============================================================================
 * Module: src/graphics/skybox.c
 * Purpose: Allocates the 6 x 4096 x 4096 GL_RGBA16F cubemap texture (768.00 MB)
 *          using OpenGL 4.5 Direct State Access (`glCreateTextures(GL_TEXTURE_CUBE_MAP)`)
 *          and dispatches `shaders/skybox_gen.comp` face-by-face to populate
 *          the deep-space HDR starfield and emission nebula for crisp Einstein
 *          ring gravitational lensing.
 * ============================================================================ */

#include "graphics/skybox.h"
#include "graphics/shader.h"

#include <stdio.h>
#include <string.h>

bool skybox_init(SkyboxHDR *sky, const char *comp_shader_path) {
    if (!sky) {
        return false;
    }
    memset(sky, 0, sizeof(SkyboxHDR));

    sky->compute_prog = shader_create_compute_from_file(comp_shader_path);
    if (!sky->compute_prog) {
        fprintf(stderr, "Fatal: Failed to compile 4K HDR skybox compute shader.\n");
        return false;
    }

    fprintf(stdout, "[Graphics] Allocating 4K-per-Face HDR Deep-Space Cubemap (6x4096x4096 RGBA16F = 768.00 MB)...\n");

    glCreateTextures(GL_TEXTURE_CUBE_MAP, 1, &sky->cubemap_tex);
    glTextureStorage2D(
        sky->cubemap_tex,
        1,
        GL_RGBA16F,
        SKYBOX_FACE_RES,
        SKYBOX_FACE_RES
    );

    glTextureParameteri(sky->cubemap_tex, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTextureParameteri(sky->cubemap_tex, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTextureParameteri(sky->cubemap_tex, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTextureParameteri(sky->cubemap_tex, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTextureParameteri(sky->cubemap_tex, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);

    /* Bind all 6 faces of the cubemap as a layered imageCube / image2DArray target
     * and dispatch face-by-face so the GPU watchdog never triggers on 100M texels */
    glUseProgram(sky->compute_prog);
    glBindImageTexture(
        0,
        sky->cubemap_tex,
        0,
        GL_TRUE,
        0,
        GL_WRITE_ONLY,
        GL_RGBA16F
    );

    shader_set_int(sky->compute_prog, "u_face_res", SKYBOX_FACE_RES);

    const GLuint groups_xy = (GLuint)((SKYBOX_FACE_RES + 15) / 16);
    for (int face = 0; face < 6; ++face) {
        shader_set_int(sky->compute_prog, "u_face_index", face);
        glDispatchCompute(groups_xy, groups_xy, 1);
        glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
        glFlush();
    }

    glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);
    glFinish();

    /* Exact VRAM byte calculation: 6 * 4096 * 4096 * 8 bytes = 768.00 MB */
    sky->vram_bytes = 6ULL * (size_t)SKYBOX_FACE_RES * (size_t)SKYBOX_FACE_RES * 8ULL;
    fprintf(stdout, "[Graphics] 4K HDR Deep-Space Nebula & Starfield Cubemap ready.\n");
    return true;
}

void skybox_destroy(SkyboxHDR *sky) {
    if (!sky) {
        return;
    }
    if (sky->cubemap_tex) {
        glDeleteTextures(1, &sky->cubemap_tex);
        sky->cubemap_tex = 0;
    }
    if (sky->compute_prog) {
        glDeleteProgram(sky->compute_prog);
        sky->compute_prog = 0;
    }
}
