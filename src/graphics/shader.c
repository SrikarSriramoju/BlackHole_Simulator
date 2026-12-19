/* ============================================================================
 * Module: src/graphics/shader.c
 * Purpose: Reads GLSL 450 source files from `shaders/` (checking both relative
 *          working directory and compile-time SHADER_DIR), compiles compute and
 *          graphics stages, and reports detailed driver info logs.
 * ============================================================================ */

#include "graphics/shader.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool defined_shader_dir_fallback(const char *rel_path, FILE **out_fp) {
#ifdef SHADER_DIR
    char full_path[1024];
    const char *slash = strrchr(rel_path, '/');
    const char *basename = slash ? (slash + 1) : rel_path;
    snprintf(full_path, sizeof(full_path), "%s/%s", SHADER_DIR, basename);
    *out_fp = fopen(full_path, "rb");
    return (*out_fp != NULL);
#else
    (void)rel_path;
    (void)out_fp;
    return false;
#endif
}

static char *read_text_file(const char *filepath) {
    FILE *fp = fopen(filepath, "rb");
    if (!fp && !defined_shader_dir_fallback(filepath, &fp)) {
        fprintf(stderr, "[Shader Error] Failed to open shader file: %s\n", filepath);
        return NULL;
    }

    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return NULL;
    }
    long len = ftell(fp);
    if (len < 0) {
        fclose(fp);
        return NULL;
    }
    rewind(fp);

    char *buf = (char *)malloc((size_t)len + 1u);
    if (!buf) {
        fclose(fp);
        return NULL;
    }

    size_t read_bytes = fread(buf, 1, (size_t)len, fp);
    buf[read_bytes] = '\0';
    fclose(fp);
    return buf;
}

static GLuint compile_single_stage(GLenum stage_type, const char *source, const char *debug_name) {
    GLuint shader = glCreateShader(stage_type);
    glShaderSource(shader, 1, &source, NULL);
    glCompileShader(shader);

    GLint compiled = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
    if (compiled != GL_TRUE) {
        GLint log_len = 0;
        glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &log_len);
        char *log_buf = (char *)malloc((size_t)(log_len > 1 ? log_len : 1));
        if (log_buf) {
            glGetShaderInfoLog(shader, log_len, NULL, log_buf);
            fprintf(stderr, "[GLSL Compile Error in %s]:\n%s\n", debug_name, log_buf);
            free(log_buf);
        }
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

static bool link_shader_program(GLuint program, const char *debug_name) {
    glLinkProgram(program);
    GLint linked = GL_FALSE;
    glGetProgramiv(program, GL_LINK_STATUS, &linked);
    if (linked != GL_TRUE) {
        GLint log_len = 0;
        glGetProgramiv(program, GL_INFO_LOG_LENGTH, &log_len);
        char *log_buf = (char *)malloc((size_t)(log_len > 1 ? log_len : 1));
        if (log_buf) {
            glGetProgramInfoLog(program, log_len, NULL, log_buf);
            fprintf(stderr, "[GLSL Link Error in %s]:\n%s\n", debug_name, log_buf);
            free(log_buf);
        }
        return false;
    }
    return true;
}

GLuint shader_create_compute_from_file(const char *comp_path) {
    char *src = read_text_file(comp_path);
    if (!src) {
        return 0;
    }

    GLuint cs = compile_single_stage(GL_COMPUTE_SHADER, src, comp_path);
    free(src);
    if (!cs) {
        return 0;
    }

    GLuint prog = glCreateProgram();
    glAttachShader(prog, cs);
    bool ok = link_shader_program(prog, comp_path);
    glDetachShader(prog, cs);
    glDeleteShader(cs);

    if (!ok) {
        glDeleteProgram(prog);
        return 0;
    }
    return prog;
}

GLuint shader_create_graphics_from_files(const char *vert_path, const char *frag_path) {
    char *vsrc = read_text_file(vert_path);
    if (!vsrc) {
        return 0;
    }
    char *fsrc = read_text_file(frag_path);
    if (!fsrc) {
        free(vsrc);
        return 0;
    }

    GLuint vs = compile_single_stage(GL_VERTEX_SHADER, vsrc, vert_path);
    GLuint fs = compile_single_stage(GL_FRAGMENT_SHADER, fsrc, frag_path);
    free(vsrc);
    free(fsrc);

    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return 0;
    }

    GLuint prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    bool ok = link_shader_program(prog, frag_path);
    glDetachShader(prog, vs);
    glDetachShader(prog, fs);
    glDeleteShader(vs);
    glDeleteShader(fs);

    if (!ok) {
        glDeleteProgram(prog);
        return 0;
    }
    return prog;
}

void shader_set_int(GLuint program, const char *name, int32_t value) {
    GLint loc = glGetUniformLocation(program, name);
    if (loc >= 0) {
        glProgramUniform1i(program, loc, value);
    }
}

void shader_set_float(GLuint program, const char *name, float value) {
    GLint loc = glGetUniformLocation(program, name);
    if (loc >= 0) {
        glProgramUniform1f(program, loc, value);
    }
}

void shader_set_vec2(GLuint program, const char *name, float x, float y) {
    GLint loc = glGetUniformLocation(program, name);
    if (loc >= 0) {
        glProgramUniform2f(program, loc, x, y);
    }
}

void shader_set_vec3(GLuint program, const char *name, float x, float y, float z) {
    GLint loc = glGetUniformLocation(program, name);
    if (loc >= 0) {
        glProgramUniform3f(program, loc, x, y, z);
    }
}

void shader_set_vec4(GLuint program, const char *name, float x, float y, float z, float w) {
    GLint loc = glGetUniformLocation(program, name);
    if (loc >= 0) {
        glProgramUniform4f(program, loc, x, y, z, w);
    }
}
