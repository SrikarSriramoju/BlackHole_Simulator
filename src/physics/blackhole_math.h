#ifndef PHYSICS_BLACKHOLE_MATH_H
#define PHYSICS_BLACKHOLE_MATH_H

/* ============================================================================
 * Module: src/physics/blackhole_math.h
 * Purpose: General Relativistic constants, Schwarzschild & Kerr metric helper
 *          functions (Event Horizon r_+, Photon Sphere r_ph, Bardeen-Press-
 *          Teukolsky ISCO radius r_ISCO), std140-aligned Uniform Buffer Object
 *          (UBO) struct for GLSL 450, and precomputed 2D Planck Blackbody +
 *          Relativistic Doppler Shift LUT texture generation.
 * ============================================================================ */

#include <glad/glad.h>
#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Physical constants in SI units for Planck Blackbody integration */
#define PHYS_PLANCK_H       6.62607015e-34
#define PHYS_LIGHT_C        2.99792458e8
#define PHYS_BOLTZMANN_KB   1.380649e-23
#define PHYS_GRAV_G         6.67430e-11
#define PHYS_SOLAR_MASS_KG  1.98847e30

/* 2D Blackbody + Relativistic Doppler LUT dimensions:
 * 2048 (Temperature T in [1000 K, 120000 K]) x 2048 (Doppler factor g in [0.05, 4.5])
 * Format: GL_RGBA16F (8 bytes/texel) -> 2048 * 2048 * 8 = 33,554,432 bytes (32.00 MB) */
#define BLACKBODY_LUT_WIDTH  2048
#define BLACKBODY_LUT_HEIGHT 2048

/* ============================================================================
 * CPU-Side Simulation Parameters (controlled live via Nuklear HUD)
 * ============================================================================ */
typedef struct BlackHoleParams {
    float mass_solar;          /* Black hole mass M in geometric/solar scale [0.5, 5.0] */
    float kerr_spin;           /* Dimensionless spin parameter a* = a/M in [0.0, 0.998] */
    float disk_inner_mult;     /* Inner accretion radius multiplier relative to r_ISCO  */
    float disk_outer_rs;       /* Outer accretion disk radius in units of r_s [6, 30]   */
    float disk_thickness_rs;   /* Vertical half-thickness scale H/r_s [0.1, 2.5]        */
    float disk_temperature_k;  /* Peak inner accretion disk temperature in Kelvin       */
    float disk_density;        /* Optical depth / volumetric opacity multiplier         */
    float step_size_base;      /* Base RK4 affine step size d_lambda [0.01, 0.15]       */
    int32_t max_rk4_steps;     /* Maximum geodesic integration steps per pixel [128..1024] */
    float camera_beta;         /* Relativistic camera speed v/c in [0.0, 0.85]          */
    bool  enable_beaming;      /* Toggle relativistic Doppler beaming (I ~ g^4)         */
    bool  enable_redshift;     /* Toggle gravitational redshift (1 + z)                 */
    bool  enable_aberration;   /* Toggle special relativistic camera aberration         */
    bool  enable_kerr_metric;  /* Toggle Kerr frame-dragging vs pure Schwarzschild      */
    bool  enable_photon_ring;  /* Toggle high-order secondary/tertiary Einstein rings   */
    float bloom_intensity;     /* Physical Kawase/Gaussian bloom strength [0.0, 2.5]    */
    float exposure;            /* ACES filmic exposure multiplier [0.1, 5.0]            */
    float chromatic_aberration;/* Subtle lens dispersion strength [0.0, 0.015]          */
    float temporal_blend;      /* Temporal accumulation blend factor [0.0, 0.95]        */

    /* Derived relativistic radii in geometric units (updated every frame) */
    float rs;                  /* Schwarzschild radius r_s = 2M                         */
    float r_horizon;           /* Kerr/Schwarzschild outer event horizon r_+            */
    float r_photon_sphere;     /* Prograde photon sphere radius r_ph                    */
    float r_isco;              /* Innermost Stable Circular Orbit radius r_ISCO         */
} BlackHoleParams;

/* ============================================================================
 * GPU-Side std140 Uniform Buffer Object (UBO Binding = 0)
 * Strictly aligned to 16-byte vec4 boundaries to match `geodesic.comp`.
 * ============================================================================ */
typedef struct BlackHoleUBOData {
    /* Camera & Viewport Block (4 x vec4 = 64 bytes) */
    alignas(16) float cam_pos[4];      /* xyz: world position, w: elapsed time (seconds)        */
    alignas(16) float cam_forward[4];  /* xyz: unit forward vector, w: tan(fov_y / 2)           */
    alignas(16) float cam_right[4];    /* xyz: unit right vector, w: aspect ratio (W / H)       */
    alignas(16) float cam_up[4];       /* xyz: unit up vector, w: camera speed beta = v/c       */

    /* Relativistic Metric & Radii Block (4 x vec4 = 64 bytes) */
    alignas(16) float cam_vel_dir[4];  /* xyz: unit camera motion direction, w: Lorentz gamma   */
    alignas(16) float metric_params[4];/* x: Mass M, y: r_s = 2M, z: spin a* = a/M, w: a = a*M  */
    alignas(16) float radii_params[4]; /* x: r_horizon, y: r_photon_sphere, z: r_isco, w: unused*/
    alignas(16) float disk_params[4];  /* x: r_inner, y: r_outer, z: half_thickness, w: density */

    /* Radiative Transfer & Integrator Block (2 x vec4 = 32 bytes) */
    alignas(16) float thermal_params[4];/* x: T_peak (K), y: step_base, z: frame_idx, w: blend  */
    alignas(16) int32_t flags[4];       /* x: max_steps, y: packed bitflags, z: W, w: H         */
} BlackHoleUBOData;

/* Bitflags packed into flags[1] for branch-coherent GLSL execution */
#define BH_FLAG_BEAMING      (1 << 0)
#define BH_FLAG_REDSHIFT     (1 << 1)
#define BH_FLAG_ABERRATION   (1 << 2)
#define BH_FLAG_KERR_SPIN    (1 << 3)
#define BH_FLAG_PHOTON_RING  (1 << 4)

typedef struct BlackHolePhysicsGPU {
    GLuint ubo_handle;
    GLuint blackbody_lut_tex;
    size_t lut_vram_bytes;
} BlackHolePhysicsGPU;

/* Initialize default Gargantua-like relativistic parameters. */
void bh_params_set_defaults(BlackHoleParams *params);

/* Recompute derived General Relativistic radii (r_s, r_+, r_ph, r_ISCO). */
void bh_params_update_derived(BlackHoleParams *params);

/* Compute exact Kerr Outer Event Horizon radius:
 *   r_+ = M + sqrt(M^2 - a^2) */
float bh_compute_event_horizon(float mass_m, float spin_a_star);

/* Compute exact Prograde Equatorial Photon Sphere radius (Bardeen 1972):
 *   r_ph = 2M * [1 + cos((2/3) * arccos(-a*))] */
float bh_compute_photon_sphere(float mass_m, float spin_a_star);

/* Compute exact Bardeen-Press-Teukolsky (1972) ISCO radius:
 *   Z1 = 1 + (1 - a*^2)^(1/3) * [(1 + a*)^(1/3) + (1 - a*)^(1/3)]
 *   Z2 = sqrt(3*a*^2 + Z1^2)
 *   r_ISCO = M * (3 + Z2 - sqrt((3 - Z1)*(3 + Z1 + 2*Z2))) */
float bh_compute_isco_radius(float mass_m, float spin_a_star);

/* Initialize the GPU UBO and precompute the 2048x2048 RGBA16F Blackbody +
 * Relativistic Doppler LUT texture (32.00 MB VRAM). */
bool bh_physics_gpu_init(BlackHolePhysicsGPU *gpu);

/* Pack CPU parameters + Camera state into the std140 UBO and upload via DSA. */
void bh_physics_gpu_upload_ubo(
    const BlackHolePhysicsGPU *gpu,
    const BlackHoleParams *params,
    const float cam_pos[3],
    const float cam_fwd[3],
    const float cam_right[3],
    const float cam_up[3],
    const float cam_vel_dir[3],
    float fov_y_rad,
    int32_t width,
    int32_t height,
    float elapsed_time,
    uint32_t frame_index
);

/* Release UBO and 2D Blackbody LUT texture. */
void bh_physics_gpu_destroy(BlackHolePhysicsGPU *gpu);

#endif /* PHYSICS_BLACKHOLE_MATH_H */
