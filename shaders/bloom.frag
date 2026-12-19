#version 450 core

/* ============================================================================
 * Shader: shaders/bloom.frag
 * Purpose: Multi-Pass Physical Kawase / Separable Gaussian HDR Bloom Pipeline:
 *          - Mode 0: Soft-knee HDR luminance threshold + Dual-Kawase 5-tap
 *                    anti-firefly downsample.
 *          - Mode 1: 9-tap Separable Gaussian Blur along `u_blur_dir`.
 *          - Mode 2: 9-tap Tent-Filter Progressive Mip Pyramid Upsample.
 * ============================================================================ */

in  vec2 v_uv;
out vec4 out_frag;

uniform sampler2D u_source_tex;
uniform sampler2D u_prev_mip_tex;
uniform int       u_pass_mode;
uniform vec2      u_texel_size;
uniform vec2      u_blur_dir;

/* Soft-knee HDR highlight extraction to isolate intense relativistic beaming
 * and photon-ring glow without washing out the dark black hole shadow */
vec3 soft_threshold_karis(vec3 c) {
    /* Karis weight suppresses single-pixel sub-pixel specular fireflies */
    float luma = dot(c, vec3(0.2126, 0.7152, 0.0722));
    const float threshold = 0.85;
    const float knee      = 0.45;

    float soft = clamp(luma - threshold + knee, 0.0, 2.0 * knee);
    soft = (soft * soft) / (4.0 * knee + 1e-5);
    float contrib = max(soft, luma - threshold) / max(luma, 1e-4);
    return c * clamp(contrib, 0.0, 1.0);
}

void main() {
    if (u_pass_mode == 0) {
        /* 5-tap Dual-Kawase Downsample + Soft-Knee HDR Bright Pass */
        vec2 d = u_texel_size;
        vec3 c0 = soft_threshold_karis(texture(u_source_tex, v_uv).rgb);
        vec3 c1 = soft_threshold_karis(texture(u_source_tex, v_uv + vec2(-d.x, -d.y)).rgb);
        vec3 c2 = soft_threshold_karis(texture(u_source_tex, v_uv + vec2( d.x, -d.y)).rgb);
        vec3 c3 = soft_threshold_karis(texture(u_source_tex, v_uv + vec2(-d.x,  d.y)).rgb);
        vec3 c4 = soft_threshold_karis(texture(u_source_tex, v_uv + vec2( d.x,  d.y)).rgb);

        out_frag = vec4(c0 * 0.50 + (c1 + c2 + c3 + c4) * 0.125, 1.0);
    } else if (u_pass_mode == 1) {
        /* 9-Tap Separable Gaussian Blur */
        if (length(u_blur_dir) < 0.001) {
            out_frag = texture(u_source_tex, v_uv);
            return;
        }
        const float weights[5] = float[](0.227027, 0.1945946, 0.1216216, 0.054054, 0.016216);
        vec2 step_uv = u_blur_dir * u_texel_size;
        vec3 accum   = texture(u_source_tex, v_uv).rgb * weights[0];

        for (int i = 1; i < 5; ++i) {
            vec2 off = step_uv * float(i) * 1.35;
            accum += texture(u_source_tex, v_uv + off).rgb * weights[i];
            accum += texture(u_source_tex, v_uv - off).rgb * weights[i];
        }
        out_frag = vec4(accum, 1.0);
    } else {
        /* 3x3 Tent-Filter Progressive Pyramid Upsample + Additive Combine */
        vec2 d = u_texel_size * 1.25;
        vec3 tent = vec3(0.0);
        tent += texture(u_prev_mip_tex, v_uv + vec2(-d.x, -d.y)).rgb * 1.0;
        tent += texture(u_prev_mip_tex, v_uv + vec2( 0.0, -d.y)).rgb * 2.0;
        tent += texture(u_prev_mip_tex, v_uv + vec2( d.x, -d.y)).rgb * 1.0;
        tent += texture(u_prev_mip_tex, v_uv + vec2(-d.x,  0.0)).rgb * 2.0;
        tent += texture(u_prev_mip_tex, v_uv                   ).rgb * 4.0;
        tent += texture(u_prev_mip_tex, v_uv + vec2( d.x,  0.0)).rgb * 2.0;
        tent += texture(u_prev_mip_tex, v_uv + vec2(-d.x,  d.y)).rgb * 1.0;
        tent += texture(u_prev_mip_tex, v_uv + vec2( 0.0,  d.y)).rgb * 2.0;
        tent += texture(u_prev_mip_tex, v_uv + vec2( d.x,  d.y)).rgb * 1.0;
        tent *= (1.0 / 16.0);

        vec3 base_mip = texture(u_source_tex, v_uv).rgb;
        out_frag = vec4(base_mip + tent * 0.82, 1.0);
    }
}
