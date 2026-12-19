#version 450 core

/* ============================================================================
 * Shader: shaders/tonemap.frag
 * Purpose: Final Cinematic Composite:
 *          1. Radial Lens Chromatic Aberration (R/G/B spectral dispersion).
 *          2. Physical HDR Kawase/Gaussian Bloom Composite.
 *          3. Narkowicz ACES (Academy Color Encoding System) Filmic Curve:
 *               f(x) = clamp((x*(2.51*x + 0.03)) / (x*(2.43*x + 0.59) + 0.14), 0, 1)
 *          4. Linear -> sRGB OETF Gamma Correction (gamma = 1 / 2.2).
 * ============================================================================ */

in  vec2 v_uv;
out vec4 out_color;

uniform sampler2D u_hdr_scene;
uniform sampler2D u_bloom_tex;
uniform float     u_bloom_intensity;
uniform float     u_exposure;
uniform float     u_chromatic_aberration;

vec3 aces_filmic_tonemap(vec3 x) {
    const float a = 2.51;
    const float b = 0.03;
    const float c = 2.43;
    const float d = 0.59;
    const float e = 0.14;
    return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
}

void main() {
    vec2 center_offset = v_uv - vec2(0.5);
    float r2           = dot(center_offset, center_offset);
    vec2 dispersion    = center_offset * r2 * u_chromatic_aberration * 2.5;

    /* Sample HDR ray-traced scene with subtle radial chromatic dispersion */
    vec3 hdr_color;
    hdr_color.r = texture(u_hdr_scene, clamp(v_uv + dispersion, 0.0, 1.0)).r;
    hdr_color.g = texture(u_hdr_scene, v_uv).g;
    hdr_color.b = texture(u_hdr_scene, clamp(v_uv - dispersion, 0.0, 1.0)).b;

    /* Sample multi-scale physical Bloom pyramid */
    vec3 bloom_color = texture(u_bloom_tex, v_uv).rgb;

    /* Combine HDR scene radiance + bloom and apply exposure */
    vec3 combined_hdr = (hdr_color + bloom_color * u_bloom_intensity) * u_exposure;

    /* Subtle natural optical vignette */
    float vignette = clamp(1.0 - 0.28 * r2, 0.0, 1.0);
    combined_hdr *= vignette;

    /* ACES Filmic Tone Mapping + sRGB Gamma Correction */
    vec3 mapped = aces_filmic_tonemap(combined_hdr);
    vec3 srgb   = pow(mapped, vec3(1.0 / 2.2));

    out_color = vec4(srgb, 1.0);
}
