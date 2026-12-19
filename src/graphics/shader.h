#ifndef GRAPHICS_SHADER_H
#define GRAPHICS_SHADER_H

/* ============================================================================
 * Module: src/graphics/shader.h
 * Purpose: OpenGL 4.5 GLSL 450 shader compilation, program linking, detailed
 *          diagnostic error reporting (with line numbers), and uniform setters.
 * ============================================================================ */

#include <glad/glad.h>
#include <stdbool.h>
#include <stdint.h>

/* Compile and link a Compute Shader (.comp) from disk into a GLuint program.
 * Returns 0 on failure and prints detailed GLSL compiler diagnostics. */
GLuint shader_create_compute_from_file(const char *comp_path);

/* Compile and link a Vertex (.vert) + Fragment (.frag) pipeline from disk.
 * Returns 0 on failure. */
GLuint shader_create_graphics_from_files(const char *vert_path, const char *frag_path);

/* Uniform helper functions */
void shader_set_int(GLuint program, const char *name, int32_t value);
void shader_set_float(GLuint program, const char *name, float value);
void shader_set_vec2(GLuint program, const char *name, float x, float y);
void shader_set_vec3(GLuint program, const char *name, float x, float y, float z);
void shader_set_vec4(GLuint program, const char *name, float x, float y, float z, float w);

#endif /* GRAPHICS_SHADER_H */
