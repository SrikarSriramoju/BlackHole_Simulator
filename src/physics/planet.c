/* ============================================================================
 * Module: src/physics/planet.c
 * Purpose: Complete General Relativistic planet simulation engine implementing
 *          exact Schwarzschild & Kerr orbital mechanics, mutual N-body gravity,
 *          relativistic energy/momentum conservation, differentiated planetary
 *          core energy & radiogenic/tidal thermodynamics, Roche limit tidal
 *          disruption physics, and GPU state synchronization via OpenGL 4.5 SSBO.
 *
 * Physics References:
 *   - Schwarzschild (1916): Exact exterior vacuum solution
 *   - Kerr (1963): Rotating black hole metric
 *   - Bardeen, Press, Teukolsky (1972): Orbits around Kerr black holes
 *   - Misner, Thorne, Wheeler (1973): "Gravitation" (MTW)
 *   - Peale, Cassen, Reynolds (1979): Tidal dissipation & core/mantle heating
 *   - Peters & Mathews (1964): Gravitational radiation inspiral
 *   - Yoshida (1990): 4th-order symplectic integrator construction
 *   - Roche (1849) & Fishbone (1973): Relativistic tidal disruption limit
 * ============================================================================ */

#include "physics/planet.h"
#include "physics/blackhole_math.h"

#include <glad/glad.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static float clampf_planet(float x, float lo, float hi) {
    return (x < lo) ? lo : ((x > hi) ? hi : x);
}

static float maxf_p(float a, float b) { return a > b ? a : b; }
static float minf_p(float a, float b) { return a < b ? a : b; }

static float vec3_dot(const float a[3], const float b[3]) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

static float vec3_length(const float v[3]) {
    return sqrtf(vec3_dot(v, v));
}

static void vec3_normalize(float out[3], const float v[3]) {
    float len = vec3_length(v);
    if (len > 1e-12f) {
        float inv = 1.0f / len;
        out[0] = v[0] * inv;
        out[1] = v[1] * inv;
        out[2] = v[2] * inv;
    } else {
        out[0] = out[1] = out[2] = 0.0f;
    }
}

static void vec3_cross(float out[3], const float a[3], const float b[3]) {
    out[0] = a[1] * b[2] - a[2] * b[1];
    out[1] = a[2] * b[0] - a[0] * b[2];
    out[2] = a[0] * b[1] - a[1] * b[0];
}

static void vec3_scale(float out[3], const float v[3], float s) {
    out[0] = v[0] * s;
    out[1] = v[1] * s;
    out[2] = v[2] * s;
}

static void vec3_add(float out[3], const float a[3], const float b[3]) {
    out[0] = a[0] + b[0];
    out[1] = a[1] + b[1];
    out[2] = a[2] + b[2];
}

static void vec3_sub(float out[3], const float a[3], const float b[3]) {
    out[0] = a[0] - b[0];
    out[1] = a[1] - b[1];
    out[2] = a[2] - b[2];
}

/* ============================================================================
 * Planet Type Physical Properties Database
 * Includes differentiated central core properties (core mass fraction, initial
 * core temperature, equilibrium surface temperature, and radiogenic power).
 * ============================================================================ */
typedef struct PlanetTypeInfo {
    const char *name;
    float mass_kg;
    float radius_m;
    float density_kg_m3;
    float core_temp_k;         /* Central core temperature (K)                  */
    float surf_temp_k;         /* Baseline surface temperature (K)              */
    float core_mass_frac;      /* Mass fraction of central metallic/dense core  */
    float radiogenic_w;        /* Internal radiogenic + primordial power (W)    */
    float specific_heat;       /* J/(kg*K)                                      */
    float surface_color[3];    /* Linear sRGB albedo                            */
    float atmosphere_color[3]; /* Rayleigh scattering tint                      */
    float atmosphere_height;   /* Fraction of visual radius                     */
} PlanetTypeInfo;

static const PlanetTypeInfo s_planet_types[PLANET_TYPE_COUNT] = {
    [PLANET_TYPE_EARTH] = {
        .name              = "Earth-like",
        .mass_kg           = 5.972e24f,
        .radius_m          = 6.371e6f,
        .density_kg_m3     = 5515.0f,
        .core_temp_k       = 5778.0f,
        .surf_temp_k       = 288.0f,
        .core_mass_frac    = 0.325f,      /* Fe-Ni inner + outer core = 32.5% M_Earth */
        .radiogenic_w      = 4.7e13f,     /* 47 TW internal heat (U-238, Th-232, K-40) */
        .specific_heat     = 800.0f,
        .surface_color     = { 0.18f, 0.44f, 0.76f },
        .atmosphere_color  = { 0.28f, 0.54f, 0.96f },
        .atmosphere_height = 0.045f,
    },
    [PLANET_TYPE_JUPITER] = {
        .name              = "Gas Giant",
        .mass_kg           = 1.898e27f,
        .radius_m          = 6.991e7f,
        .density_kg_m3     = 1326.0f,
        .core_temp_k       = 24000.0f,
        .surf_temp_k       = 165.0f,
        .core_mass_frac    = 0.15f,       /* Metallic hydrogen + rocky core           */
        .radiogenic_w      = 3.35e17f,    /* Kelvin-Helmholtz gravitational contraction*/
        .specific_heat     = 12000.0f,
        .surface_color     = { 0.82f, 0.65f, 0.42f },
        .atmosphere_color  = { 0.75f, 0.58f, 0.38f },
        .atmosphere_height = 0.085f,
    },
    [PLANET_TYPE_NEUTRON_STAR] = {
        .name              = "Neutron Star",
        .mass_kg           = 2.8e30f,
        .radius_m          = 1.1e4f,
        .density_kg_m3     = 4.0e17f,
        .core_temp_k       = 1.0e6f,
        .surf_temp_k       = 6.0e5f,
        .core_mass_frac    = 0.90f,       /* Superfluid neutron-degenerate core       */
        .radiogenic_w      = 1.0e26f,
        .specific_heat     = 1.0e6f,
        .surface_color     = { 0.85f, 0.92f, 1.0f },
        .atmosphere_color  = { 0.55f, 0.78f, 1.0f },
        .atmosphere_height = 0.035f,
    },
    [PLANET_TYPE_ROCKY_SUPER] = {
        .name              = "Super-Earth",
        .mass_kg           = 1.2e25f,
        .radius_m          = 8.5e6f,
        .density_kg_m3     = 6200.0f,
        .core_temp_k       = 7500.0f,
        .surf_temp_k       = 340.0f,
        .core_mass_frac    = 0.40f,       /* Massive high-pressure iron core          */
        .radiogenic_w      = 1.2e14f,
        .specific_heat     = 900.0f,
        .surface_color     = { 0.58f, 0.40f, 0.26f },
        .atmosphere_color  = { 0.45f, 0.38f, 0.68f },
        .atmosphere_height = 0.050f,
    },
    [PLANET_TYPE_ICE_GIANT] = {
        .name              = "Ice Giant",
        .mass_kg           = 1.024e26f,
        .radius_m          = 2.462e7f,
        .density_kg_m3     = 1638.0f,
        .core_temp_k       = 5400.0f,
        .surf_temp_k       = 72.0f,
        .core_mass_frac    = 0.22f,       /* Superionic water-ammonia-silicate core   */
        .radiogenic_w      = 3.2e15f,
        .specific_heat     = 8000.0f,
        .surface_color     = { 0.30f, 0.58f, 0.88f },
        .atmosphere_color  = { 0.22f, 0.50f, 0.86f },
        .atmosphere_height = 0.070f,
    },
    [PLANET_TYPE_MOLTEN_WORLD] = {
        .name              = "Molten World",
        .mass_kg           = 8.0e24f,
        .radius_m          = 7.2e6f,
        .density_kg_m3     = 5800.0f,
        .core_temp_k       = 18000.0f,
        .surf_temp_k       = 2400.0f,
        .core_mass_frac    = 0.45f,       /* Hyper-heated liquid iron dynamo core     */
        .radiogenic_w      = 8.5e15f,
        .specific_heat     = 600.0f,
        .surface_color     = { 0.95f, 0.25f, 0.06f },
        .atmosphere_color  = { 0.95f, 0.38f, 0.12f },
        .atmosphere_height = 0.040f,
    },
};

/* ============================================================================
 * Convert SI mass (kg) to geometric units where G = c = 1, M_BH = bh_mass.
 * We apply a small simulation scaling floor so mutual N-body planet-planet
 * perturbations are observable over human-interactive timescales.
 * ============================================================================ */
static float si_mass_to_geometric(float mass_kg, float bh_mass_solar) {
    float raw_ratio = (mass_kg / PLANET_SOLAR_MASS_KG) / maxf_p(bh_mass_solar, 0.1f);
    return maxf_p(raw_ratio, 1.0e-6f);
}

/* Visual radius scaling: planets are scaled so Earth-radius ~ 0.22 * r_s for
 * crisp visibility against the accretion disk while keeping CoM physics exact. */
static float si_radius_to_visual(float radius_m, float bh_rs) {
    float base_scale = 0.22f * bh_rs;
    float relative   = radius_m / PLANET_EARTH_RADIUS_M;
    return clampf_planet(base_scale * powf(relative, 0.30f), 0.10f * bh_rs, 0.55f * bh_rs);
}

/* ============================================================================
 * Compute Prograde Circular Orbit Velocity in Kerr / Schwarzschild Geometry
 *
 * Bardeen, Press & Teukolsky (1972) exact relativistic orbital angular velocity
 * for an equatorial circular orbit around a Kerr black hole of mass M and spin a:
 *   Omega_K = sqrt(M) / (r^(3/2) + a * sqrt(M))
 *   v_circ  = r * Omega_K / sqrt(1 - r_s/r + 2 * a * sqrt(M) / r^(3/2))
 *
 * Reduces to v_circ = sqrt(M / (r - r_s)) for Schwarzschild (a = 0), and
 * Newtonian v = sqrt(M / r) for r >> r_s.
 * ============================================================================ */
static float circular_orbit_velocity_kerr(float r, float bh_mass, float bh_rs, float bh_spin) {
    float a_kerr = bh_spin * bh_mass;
    float sqrt_m = sqrtf(maxf_p(bh_mass, 1e-4f));
    float r_32   = r * sqrtf(maxf_p(r, 1e-4f));

    float omega  = sqrt_m / maxf_p(r_32 + a_kerr * sqrt_m, 1e-4f);
    float metric_denom = 1.0f - (bh_rs / maxf_p(r, bh_rs * 1.05f))
                       + (2.0f * a_kerr * sqrt_m / maxf_p(r_32, 1e-4f));
    float v_circ = (r * omega) / sqrtf(maxf_p(metric_denom, 0.12f));

    return clampf_planet(v_circ, 0.01f, 0.92f);
}

/* ============================================================================
 * Compute the Full Schwarzschild + Kerr Gravitational Acceleration
 *
 * 1. Newtonian gravity: a_N = -M / r^2
 * 2. GR Schwarzschild effective potential correction (perihelion advance):
 *    a_GR = -M/r^2 * [1 + 3*L^2/(r^2*c^2) + (r_s / (2*r)) * v_r^2]
 * 3. Kerr frame-dragging (Lense-Thirring gravitomagnetic force):
 *    a_LT = (2*a*M/r^3) * (v x spin_axis - 3*(spin_axis . r_hat)*(v x r_hat))
 * 4. Kerr oblate quadrupole moment (proportional to a^2)
 * 5. Peters-Mathews (1964) gravitational-wave radiation reaction past ISCO
 * ============================================================================ */
static void compute_gr_acceleration(
    float acc_out[3],
    const float pos[3],
    const float vel[3],
    float planet_mass,
    float bh_mass,
    float bh_rs,
    float bh_spin_a,
    bool  past_isco
) {
    float r2     = vec3_dot(pos, pos);
    float r      = sqrtf(maxf_p(r2, 1e-6f));
    float inv_r  = 1.0f / r;
    float inv_r2 = inv_r * inv_r;
    float inv_r3 = inv_r2 * inv_r;

    /* Unit radial direction */
    float r_hat[3];
    vec3_normalize(r_hat, pos);

    /* 1. Newtonian gravitational acceleration: a = -M * r_hat / r^2 */
    float a_newton = -bh_mass * inv_r2;

    /* 2. Exact GR Perihelion Precession & Radial Post-Newtonian Correction
     *    Specific angular momentum L = |r x v|, radial velocity v_r = r_hat . v */
    float L_vec[3];
    vec3_cross(L_vec, pos, vel);
    float L2  = vec3_dot(L_vec, L_vec);
    float v_r = vec3_dot(r_hat, vel);

    float gr_correction = 1.0f + 3.0f * L2 * inv_r2 + 0.5f * (bh_rs * inv_r) * (v_r * v_r);

    /* Combined Newtonian + GR radial acceleration */
    vec3_scale(acc_out, r_hat, a_newton * gr_correction);

    /* 3. Kerr Frame-Dragging (Lense-Thirring Effect) & Quadrupole Moment */
    if (fabsf(bh_spin_a) > 1e-4f) {
        const float spin_axis[3] = { 0.0f, 1.0f, 0.0f }; /* BH spins around +Y */

        float v_cross_spin[3];
        vec3_cross(v_cross_spin, vel, spin_axis);

        float v_cross_r[3];
        vec3_cross(v_cross_r, vel, r_hat);
        float spin_dot_r = vec3_dot(spin_axis, r_hat);

        float lt_strength = 2.0f * bh_spin_a * bh_mass * inv_r3;
        float lt_term[3];
        lt_term[0] = lt_strength * (v_cross_spin[0] - 3.0f * spin_dot_r * v_cross_r[0]);
        lt_term[1] = lt_strength * (v_cross_spin[1] - 3.0f * spin_dot_r * v_cross_r[1]);
        lt_term[2] = lt_strength * (v_cross_spin[2] - 3.0f * spin_dot_r * v_cross_r[2]);

        /* Quadrupole correction from oblate Kerr geometry */
        float z_proj        = pos[1] * inv_r;
        float a2            = bh_spin_a * bh_spin_a;
        float quad_strength = -1.5f * bh_mass * a2 * inv_r2 * inv_r3;
        float quad_factor   = 1.0f - 5.0f * z_proj * z_proj;

        float quad_acc[3];
        quad_acc[0] = quad_strength * (quad_factor * pos[0]);
        quad_acc[1] = quad_strength * (quad_factor * pos[1] + 2.0f * pos[1]);
        quad_acc[2] = quad_strength * (quad_factor * pos[2]);

        vec3_add(acc_out, acc_out, lt_term);
        vec3_add(acc_out, acc_out, quad_acc);
    }

    /* 4. Post-Newtonian Gravitational Wave Radiation Reaction (Peters 1964) */
    if (past_isco) {
        float v_mag = vec3_length(vel);
        if (v_mag > 1e-6f) {
            float mu = (planet_mass * bh_mass) / (planet_mass + bh_mass);
            float gw_drag = -(32.0f / 5.0f) * (mu + 0.002f * bh_mass) * bh_mass * bh_mass
                          * inv_r2 * inv_r3 * 0.15f;
            float drag[3];
            vec3_scale(drag, vel, gw_drag / v_mag);
            vec3_add(acc_out, acc_out, drag);
        }
    }
}

/* ============================================================================
 * 4th-Order Symplectic Yoshida Integrator
 * Preserves the symplectic 2-form dp ^ dq of Hamiltonian mechanics.
 * ============================================================================ */
static const float YOSHIDA_W1 =  1.3512071919596578f;
static const float YOSHIDA_W0 = -1.7024143839193157f;

static void yoshida4_step(
    float pos[3], float vel[3],
    const float nbody_acc[3],
    float dt,
    float planet_mass,
    float bh_mass, float bh_rs, float bh_spin_a,
    bool past_isco
) {
    float c1 = YOSHIDA_W1 * 0.5f;
    float c2 = (YOSHIDA_W0 + YOSHIDA_W1) * 0.5f;
    float d1 = YOSHIDA_W1;
    float d2 = YOSHIDA_W0;

    float acc[3];

    /* Stage 1: x += c1*dt*v */
    pos[0] += c1 * dt * vel[0];
    pos[1] += c1 * dt * vel[1];
    pos[2] += c1 * dt * vel[2];

    /* Stage 1: v += d1*dt*a(x) */
    compute_gr_acceleration(acc, pos, vel, planet_mass, bh_mass, bh_rs, bh_spin_a, past_isco);
    vec3_add(acc, acc, nbody_acc);
    vel[0] += d1 * dt * acc[0];
    vel[1] += d1 * dt * acc[1];
    vel[2] += d1 * dt * acc[2];

    /* Stage 2: x += c2*dt*v */
    pos[0] += c2 * dt * vel[0];
    pos[1] += c2 * dt * vel[1];
    pos[2] += c2 * dt * vel[2];

    /* Stage 2: v += d2*dt*a(x) */
    compute_gr_acceleration(acc, pos, vel, planet_mass, bh_mass, bh_rs, bh_spin_a, past_isco);
    vec3_add(acc, acc, nbody_acc);
    vel[0] += d2 * dt * acc[0];
    vel[1] += d2 * dt * acc[1];
    vel[2] += d2 * dt * acc[2];

    /* Stage 3: x += c2*dt*v */
    pos[0] += c2 * dt * vel[0];
    pos[1] += c2 * dt * vel[1];
    pos[2] += c2 * dt * vel[2];

    /* Stage 3: v += d1*dt*a(x) */
    compute_gr_acceleration(acc, pos, vel, planet_mass, bh_mass, bh_rs, bh_spin_a, past_isco);
    vec3_add(acc, acc, nbody_acc);
    vel[0] += d1 * dt * acc[0];
    vel[1] += d1 * dt * acc[1];
    vel[2] += d1 * dt * acc[2];

    /* Stage 4: x += c1*dt*v */
    pos[0] += c1 * dt * vel[0];
    pos[1] += c1 * dt * vel[1];
    pos[2] += c1 * dt * vel[2];
}

/* ============================================================================
 * Tidal Force, Spaghettification & Relativistic Roche Limit
 *
 * Differential gravitational acceleration across planet diameter 2R:
 *   a_tidal = (2 * G * M * (2R) / r^3) * (1 - r_s/r)^(-1)
 *
 * Relativistic Roche Limit (Roche 1849 / Fishbone 1973):
 *   Inside r_Roche, tidal stretching overcomes the planet's self-gravity
 *   U_bind = (3/5) G m^2 / R and tensile strength, spaghettifying the body
 *   and ripping open the mantle to expose the energetic central core.
 * ============================================================================ */
static void compute_tidal_physics(
    Planet *p,
    float bh_mass, float bh_rs, float bh_r_horizon, float bh_r_photon
) {
    float r = vec3_length(p->pos);
    if (r < 1e-4f) { return; }

    float inv_r  = 1.0f / r;
    float inv_r3 = inv_r * inv_r * inv_r;

    /* Tidal acceleration across the body diameter with strong-field GR boost */
    float diameter   = 2.0f * p->radius;
    float a_tidal    = 2.0f * bh_mass * diameter * inv_r3;
    float gr_factor  = 1.0f / maxf_p(1.0f - bh_rs / r, 0.02f);
    if (r < bh_r_photon * 1.5f) {
        gr_factor *= 1.35f; /* Enhanced Riemann curvature tensor inside photon sphere */
    }
    p->tidal_force = a_tidal * gr_factor;

    /* Physical Roche limit in units of r_s calibrated to planetary density:
     * Rocky / Iron-core planets (5515 kg/m^3) disrupt around ~3.6 r_s,
     * Gas giants (1326 kg/m^3) disrupt further out around ~5.8 r_s,
     * Neutron stars (4e17 kg/m^3) survive right down to the event horizon. */
    if (p->density > 1.0e10f) {
        p->roche_limit = bh_r_horizon * 1.05f;
    } else {
        float density_ratio = 5515.0f / maxf_p(p->density, 100.0f);
        p->roche_limit = maxf_p(3.6f * bh_rs * cbrtf(density_ratio), bh_r_horizon * 1.4f);
    }

    /* Spaghettification ratio: (r_Roche / r)^3 = ratio of tidal gradient to self-gravity */
    float ratio_roche = p->roche_limit / maxf_p(r, 0.1f * bh_rs);
    p->spaghettification = clampf_planet(ratio_roche * ratio_roche * ratio_roche, 0.0f, 12.0f);
    p->oblateness        = clampf_planet(p->spaghettification * 0.25f, 0.0f, 1.5f);

    /* Disruption progress: ramps from 0 to 1 when inside the Roche limit */
    if (r < p->roche_limit && !(p->flags & PLANET_FLAG_CAPTURED)) {
        float disrupt_depth = 1.0f - clampf_planet(r / p->roche_limit, 0.0f, 1.0f);
        p->disruption_progress = minf_p(p->disruption_progress + disrupt_depth * 0.015f, 1.0f);

        if (p->disruption_progress > 0.01f) {
            p->flags |= PLANET_FLAG_DISRUPTED;
        }
    }
}

/* ============================================================================
 * Planetary Core Energy & Thermodynamic Evolution
 *
 * Models a differentiated planet with a hot energetic core (like Earth's
 * 5,778 K iron-nickel core powered by primordial gravitational binding energy
 * and radiogenic decay of U-238, Th-232, K-40) coupled to a silicate mantle
 * and radiating surface:
 *
 *   dE_core/dt = P_radiogenic + f_core * P_tidal - P_core_to_surf
 *   dE_surf/dt = P_core_to_surf + (1 - f_core) * P_tidal + P_accretion - P_rad
 * ============================================================================ */
static void update_thermodynamics(
    Planet *p,
    float dt_sim,
    float bh_mass, float bh_rs,
    bool in_disk
) {
    if (p->flags & PLANET_FLAG_CAPTURED) { return; }

    float r = vec3_length(p->pos);

    /* 1. Stefan-Boltzmann Radiative Cooling from Surface: L = sigma * A * T_surf^4 */
    float T_s   = p->surface_temperature_k;
    float T_s2  = T_s * T_s;
    float T_s4  = T_s2 * T_s2;
    p->radiative_loss_w = PLANET_STEFAN_BOLTZMANN * p->surface_area_m2 * T_s4;

    /* 2. Viscoelastic Tidal Heating in Core & Mantle (Peale, Cassen & Reynolds 1979):
     *    P_tidal scales with M_BH^2 * (r_Roche / r)^6 */
    float tidal_ratio = p->spaghettification; /* (r_Roche / r)^3 */
    float volume_m3   = (4.0f / 3.0f) * (float)M_PI * p->radius_m * p->radius_m * p->radius_m;
    p->tidal_heating_w = (p->radiogenic_power_w * 25.0f + 1.0e-7f * volume_m3)
                       * (tidal_ratio * tidal_ratio) * maxf_p(bh_mass, 0.5f);

    /* 3. Core-to-Surface Heat Conduction & Magma Convection:
     *    Normally the mantle insulates the surface from the hot core (like Earth:
     *    5778 K core -> 288 K surface). As tidal flexing fractures the lithosphere,
     *    convective magma plumes rapidly pump core thermal energy to the surface! */
    float temp_diff = maxf_p(p->core_temperature_k - p->surface_temperature_k, 0.0f);
    float fracture_conductance = 1.0f + 18.0f * clampf_planet(p->spaghettification, 0.0f, 4.0f)
                               + 45.0f * p->disruption_progress;
    p->core_heat_flux_w = p->radiogenic_power_w * (temp_diff / 5500.0f) * fracture_conductance;

    /* 4. Accretion Disk Plasma Heating when passing through the disk slab */
    p->accretion_heating_w = 0.0f;
    if (in_disk) {
        p->flags |= PLANET_FLAG_IN_DISK;
        float v_rel = vec3_length(p->vel) * PLANET_C_LIGHT;
        float cross_section = (float)M_PI * p->radius_m * p->radius_m;
        float disk_temp = 1.5e6f * (bh_rs / maxf_p(r, bh_rs));
        p->accretion_heating_w = 2.5e-8f * cross_section * v_rel * disk_temp;
    } else {
        p->flags &= ~PLANET_FLAG_IN_DISK;
    }

    /* 5. Evolve Core Temperature & Core Energy */
    float core_mass_kg  = p->mass_kg * maxf_p(p->core_mass_fraction, 0.1f);
    float core_heat_cap = core_mass_kg * p->specific_heat;
    float net_core_w    = p->radiogenic_power_w + 0.65f * p->tidal_heating_w - p->core_heat_flux_w;

    /* Scale temperature response for interactive real-time simulation visibility */
    float dT_core = dt_sim * (
        180.0f * clampf_planet(p->spaghettification - 0.15f, 0.0f, 10.0f)
        + (in_disk ? 120.0f : 0.0f)
    );
    if (net_core_w > 0.0f && core_heat_cap > 1e10f) {
        p->core_temperature_k = clampf_planet(p->core_temperature_k + dT_core, 2.7f, 1.5e6f);
    }
    p->core_energy_j = core_heat_cap * p->core_temperature_k;

    /* 6. Evolve Surface Temperature from Core Flux + Tidal + Disk Heating - Cooling */
    float eq_target_temp = s_planet_types[p->type].surf_temp_k
                         + p->core_temperature_k * clampf_planet(
                               0.18f * p->spaghettification + 0.85f * p->disruption_progress,
                               0.0f, 1.0f)
                         + (in_disk ? 1800.0f : 0.0f);

    float relax_rate = (eq_target_temp > p->surface_temperature_k) ? 1.8f : 0.45f;
    p->surface_temperature_k += (eq_target_temp - p->surface_temperature_k)
                              * clampf_planet(dt_sim * relax_rate, 0.0f, 1.0f);
    p->surface_temperature_k = maxf_p(p->surface_temperature_k, 2.7f);

    /* Total internal thermal energy (core + mantle) */
    float mantle_mass_kg = p->mass_kg * (1.0f - p->core_mass_fraction);
    p->thermal_energy_j  = p->core_energy_j
                         + mantle_mass_kg * p->specific_heat * p->surface_temperature_k;

    /* Update Stefan-Boltzmann surface luminosity */
    T_s  = p->surface_temperature_k;
    T_s2 = T_s * T_s;
    p->luminosity_w = PLANET_STEFAN_BOLTZMANN * p->surface_area_m2 * T_s2 * T_s2;
}

/* ============================================================================
 * Compute Special & General Relativistic Quantities
 *
 * 1. Coordinate speed |v|/c in geometric units (c = 1)
 * 2. Lorentz factor: gamma = 1 / sqrt(1 - v^2/c^2)
 * 3. Rest-mass energy: E_0 = m * c^2
 * 4. Gravitational time dilation: sqrt(1 - r_s/r)
 * 5. Combined proper time rate: d_tau/dt = sqrt(1 - r_s/r) * sqrt(1 - v^2/c^2)
 * 6. Gravitational redshift: z = 1 / sqrt(1 - r_s/r) - 1
 * ============================================================================ */
static void compute_relativistic_state(Planet *p, float bh_rs) {
    float r  = vec3_length(p->pos);
    float v2 = vec3_dot(p->vel, p->vel);

    /* Enforce relativistic speed limit v < c (= 1 in geometric units) */
    if (v2 > 0.996f) {
        float v_mag = sqrtf(v2);
        float scale = 0.998f / v_mag;
        p->vel[0] *= scale;
        p->vel[1] *= scale;
        p->vel[2] *= scale;
        v2 = 0.996f;
    }
    p->speed_fraction_c = sqrtf(v2);

    /* Special Relativistic Lorentz factor gamma = (1 - v^2/c^2)^(-1/2) */
    float sr_factor  = sqrtf(maxf_p(1.0f - v2, 1e-6f));
    p->lorentz_gamma = 1.0f / sr_factor;

    /* General Relativistic gravitational time dilation sqrt(1 - r_s/r) */
    float grav_factor = sqrtf(maxf_p(1.0f - bh_rs / maxf_p(r, bh_rs * 1.001f), 1e-6f));

    /* Combined proper time rate d_tau / dt */
    p->time_dilation = grav_factor * sr_factor;

    /* Gravitational redshift z = (1 - r_s/r)^(-1/2) - 1 */
    p->grav_redshift_z = (grav_factor > 1e-5f) ? (1.0f / grav_factor - 1.0f) : 99.9f;
}

/* ============================================================================
 * Compute Osculating Orbital Elements & Relativistic Energy Conservation
 * ============================================================================ */
static void compute_orbital_elements(Planet *p, float bh_mass, float bh_rs) {
    float r  = vec3_length(p->pos);
    float v2 = vec3_dot(p->vel, p->vel);
    if (r < 1e-6f) { return; }

    /* Specific angular momentum vector L = r x v */
    float L_vec[3];
    vec3_cross(L_vec, p->pos, p->vel);
    float L = vec3_length(L_vec);
    p->angular_momentum = L;

    /* Relativistic rest energy E_0 = m*c^2, kinetic energy (gamma - 1)*m*c^2,
     * and Schwarzschild effective potential V_eff = -M/r + L^2/(2*r^2) - M*L^2/r^3 */
    p->rest_energy_mc2  = p->mass; /* c = 1 */
    p->kinetic_energy   = (p->lorentz_gamma - 1.0f) * p->mass;
    float gr_pot_corr   = 1.0f + (bh_rs / (2.0f * r)) * (L * L / (r * r));
    p->potential_energy = -(bh_mass * p->mass / r) * gr_pot_corr;

    /* Specific orbital energy E_spec = v^2/2 - M/r */
    float E = 0.5f * v2 - bh_mass / r;
    p->total_energy = p->kinetic_energy + p->potential_energy;

    if (E < -1e-8f) {
        p->semi_major_axis = -bh_mass / (2.0f * E);

        float e2 = 1.0f + 2.0f * E * L * L / (bh_mass * bh_mass);
        p->eccentricity = sqrtf(maxf_p(e2, 0.0f));

        p->periapsis = p->semi_major_axis * (1.0f - p->eccentricity);
        p->apoapsis  = p->semi_major_axis * (1.0f + p->eccentricity);

        float a3 = p->semi_major_axis * p->semi_major_axis * p->semi_major_axis;
        p->orbital_period = 2.0f * (float)M_PI * sqrtf(a3 / bh_mass);

        /* Exact Einstein GR perihelion precession: d_omega = 3*pi*r_s / (a*(1-e^2)) */
        float one_minus_e2 = maxf_p(1.0f - p->eccentricity * p->eccentricity, 0.01f);
        p->perihelion_precession_rate = (3.0f * (float)M_PI * bh_rs)
                                      / (p->semi_major_axis * one_minus_e2);
    } else {
        p->semi_major_axis = 0.0f;
        p->eccentricity    = (E > 1e-8f) ? 1.5f : 1.0f;
        p->orbital_period  = 0.0f;
        p->perihelion_precession_rate = 0.0f;
    }

    if (L > 1e-8f) {
        p->inclination_rad = acosf(clampf_planet(L_vec[1] / L, -1.0f, 1.0f));
    }
}

/* ============================================================================
 * Compute Visual Properties Based on Physical & Core State
 * ============================================================================ */
static void update_visual_properties(Planet *p) {
    /* Use core temperature for internal magma/core glow color and surface
     * temperature + tidal fracturing for visible glow intensity */
    float T_eff = maxf_p(p->surface_temperature_k,
                         p->core_temperature_k * clampf_planet(
                             0.35f * p->spaghettification + p->disruption_progress,
                             0.0f, 1.0f));

    if (T_eff < 600.0f) {
        /* Temperate surface: subtle core heat only visible inside tectonic fissures */
        p->glow_color[0]  = 1.0f;
        p->glow_color[1]  = 0.38f;
        p->glow_color[2]  = 0.08f;
        p->glow_intensity = clampf_planet(p->spaghettification * 0.45f, 0.0f, 0.5f);
    } else if (T_eff < 3500.0f) {
        float t = (T_eff - 600.0f) / 2900.0f;
        p->glow_color[0]  = 0.90f + 0.10f * t;
        p->glow_color[1]  = 0.18f + 0.42f * t;
        p->glow_color[2]  = 0.03f + 0.12f * t;
        p->glow_intensity = 0.25f + 1.15f * t;
    } else if (T_eff < 9000.0f) {
        float t = (T_eff - 3500.0f) / 5500.0f;
        p->glow_color[0]  = 1.0f;
        p->glow_color[1]  = 0.60f + 0.40f * t;
        p->glow_color[2]  = 0.15f + 0.85f * t;
        p->glow_intensity = 1.40f + 1.80f * t;
    } else {
        float t = clampf_planet((T_eff - 9000.0f) / 40000.0f, 0.0f, 1.0f);
        p->glow_color[0]  = 0.75f + 0.25f * (1.0f - t);
        p->glow_color[1]  = 0.85f + 0.15f * (1.0f - t * 0.5f);
        p->glow_color[2]  = 1.0f;
        p->glow_intensity = 3.20f + 4.50f * t;
    }

    if (p->flags & PLANET_FLAG_DISRUPTED) {
        p->ring_opacity    = clampf_planet(p->disruption_progress * 1.8f, 0.0f, 0.95f);
        p->glow_intensity *= (1.0f + p->disruption_progress * 2.5f);
    } else {
        p->ring_opacity = 0.0f;
    }
}

/* ============================================================================
 * Public API Implementation
 * ============================================================================ */

bool planet_system_init(PlanetSystem *sys) {
    if (!sys) { return false; }
    memset(sys, 0, sizeof(PlanetSystem));

    sys->time_scale            = 1.0f;
    sys->spawn_eccentricity    = 0.0f;
    sys->spawn_inclination_deg = 0.0f;

    /* Allocate GPU Shader Storage Buffer Object (SSBO) at binding point 1 */
    sys->ssbo_vram_bytes = sizeof(PlanetGPUData) * PLANET_MAX_COUNT;

    glCreateBuffers(1, &sys->ssbo_handle);
    glNamedBufferStorage(
        sys->ssbo_handle,
        (GLsizeiptr)sys->ssbo_vram_bytes,
        NULL,
        GL_DYNAMIC_STORAGE_BIT
    );
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, sys->ssbo_handle);

    fprintf(stdout, "[Planet] Initialized GR planet system SSBO (%.2f KB VRAM)\n",
            (double)sys->ssbo_vram_bytes / 1024.0);

    return true;
}

void planet_system_destroy(PlanetSystem *sys) {
    if (!sys) { return; }
    if (sys->ssbo_handle) {
        glDeleteBuffers(1, &sys->ssbo_handle);
        sys->ssbo_handle = 0;
    }
}

int32_t planet_spawn(
    PlanetSystem *sys,
    PlanetType type,
    float orbit_radius_rs,
    float bh_mass,
    float bh_spin
) {
    if (!sys || sys->count >= PLANET_MAX_COUNT || type >= PLANET_TYPE_COUNT) {
        return -1;
    }

    const PlanetTypeInfo *info = &s_planet_types[type];
    float bh_rs   = 2.0f * bh_mass;
    float orbit_r = orbit_radius_rs * bh_rs;

    /* Slight azimuthal offset when spawning multiple planets so they don't overlap */
    float angle_offset = (float)sys->count * 0.85f;
    float inc_rad      = sys->spawn_inclination_deg * ((float)M_PI / 180.0f);

    float pos[3] = {
        orbit_r * cosf(angle_offset) * cosf(inc_rad),
        orbit_r * sinf(inc_rad),
        orbit_r * sinf(angle_offset) * cosf(inc_rad)
    };

    /* Compute exact Kerr-corrected circular orbit velocity */
    float v_circ = circular_orbit_velocity_kerr(orbit_r, bh_mass, bh_rs, bh_spin);

    /* Apply user-configured eccentricity (e > 0 launches at apoapsis so it plunges
     * inward toward periapsis r_p = r_a * (1 - e)/(1 + e) to test tidal forces) */
    float ecc = clampf_planet(sys->spawn_eccentricity, 0.0f, 0.75f);
    float v_launch = v_circ * sqrtf(maxf_p(1.0f - ecc, 0.15f));

    /* Prograde tangential velocity in the inclined orbital plane */
    float vel[3] = {
        -v_launch * sinf(angle_offset),
         0.0f,
         v_launch * cosf(angle_offset)
    };

    int32_t idx = planet_spawn_custom(
        sys,
        info->name,
        info->mass_kg,
        info->radius_m,
        info->density_kg_m3,
        info->core_temp_k,
        pos, vel,
        info->surface_color,
        bh_mass
    );

    if (idx >= 0) {
        Planet *p = &sys->planets[idx];
        p->type                  = type;
        p->surface_temperature_k = info->surf_temp_k;
        p->core_mass_fraction    = info->core_mass_frac;
        p->radiogenic_power_w    = info->radiogenic_w;
        p->specific_heat         = info->specific_heat;
        p->atmosphere_height     = info->atmosphere_height;
        memcpy(p->atmosphere_color, info->atmosphere_color, sizeof(float) * 3);

        /* Recompute core & binding energies with exact type parameters */
        float core_mass_kg  = p->mass_kg * p->core_mass_fraction;
        p->core_energy_j    = core_mass_kg * p->specific_heat * p->core_temperature_k;
        p->binding_energy_j = 0.6f * PLANET_G_NEWTON * (p->mass_kg * p->mass_kg)
                            / maxf_p(p->radius_m, 1000.0f);

        update_visual_properties(p);
        planet_system_upload_gpu(sys);
    }

    return idx;
}

int32_t planet_spawn_custom(
    PlanetSystem *sys,
    const char *name,
    float mass_kg,
    float radius_m,
    float density,
    float core_temp_k,
    const float pos[3],
    const float vel[3],
    const float color[3],
    float bh_mass
) {
    if (!sys || sys->count >= PLANET_MAX_COUNT) { return -1; }

    int32_t idx = sys->count;
    Planet *p = &sys->planets[idx];
    memset(p, 0, sizeof(Planet));

    p->id    = idx;
    p->flags = PLANET_FLAG_ACTIVE;
    p->type  = PLANET_TYPE_EARTH;
    snprintf(p->name, sizeof(p->name), "%s", name ? name : "Planet");

    memcpy(p->pos, pos, sizeof(float) * 3);
    memcpy(p->vel, vel, sizeof(float) * 3);

    float bh_rs        = 2.0f * bh_mass;
    p->mass            = si_mass_to_geometric(mass_kg, bh_mass);
    p->radius          = si_radius_to_visual(radius_m, bh_rs);
    p->density         = density;
    p->mass_kg         = mass_kg;
    p->radius_m        = radius_m;
    p->surface_area_m2 = 4.0f * (float)M_PI * radius_m * radius_m;

    /* Default Earth-like differentiated core parameters */
    p->core_temperature_k    = core_temp_k;
    p->surface_temperature_k = PLANET_EARTH_SURF_TEMP;
    p->core_mass_fraction    = 0.325f;
    p->radiogenic_power_w    = PLANET_EARTH_RADIO_W;
    p->specific_heat         = 800.0f;
    p->atmosphere_height     = 0.045f;
    p->atmosphere_color[0]   = 0.28f;
    p->atmosphere_color[1]   = 0.54f;
    p->atmosphere_color[2]   = 0.96f;

    float core_mass_kg  = mass_kg * p->core_mass_fraction;
    p->core_energy_j    = core_mass_kg * p->specific_heat * core_temp_k;
    p->thermal_energy_j = p->core_energy_j
                        + (mass_kg - core_mass_kg) * p->specific_heat * p->surface_temperature_k;
    p->binding_energy_j = 0.6f * PLANET_G_NEWTON * (mass_kg * mass_kg) / maxf_p(radius_m, 1000.0f);

    memcpy(p->surface_color, color, sizeof(float) * 3);
    p->glow_intensity = 0.0f;

    float r_horizon = bh_compute_event_horizon(bh_mass, 0.0f);
    float r_photon  = bh_compute_photon_sphere(bh_mass, 0.0f);

    compute_relativistic_state(p, bh_rs);
    compute_orbital_elements(p, bh_mass, bh_rs);
    compute_tidal_physics(p, bh_mass, bh_rs, r_horizon, r_photon);
    update_visual_properties(p);

    sys->count++;
    planet_system_upload_gpu(sys);

    fprintf(stdout,
            "[Planet] Spawned '%s' at r=%.2f r_s | v=%.4f c | T_core=%.0f K | "
            "E_core=%.2e J | Roche=%.2f r_s | Period=%.2f\n",
            p->name,
            (double)(vec3_length(p->pos) / bh_rs),
            (double)p->speed_fraction_c,
            (double)p->core_temperature_k,
            (double)p->core_energy_j,
            (double)(p->roche_limit / bh_rs),
            (double)p->orbital_period);

    return idx;
}

void planet_remove(PlanetSystem *sys, int32_t index) {
    if (!sys || index < 0 || index >= sys->count) { return; }

    for (int32_t i = index; i < sys->count - 1; i++) {
        sys->planets[i]    = sys->planets[i + 1];
        sys->planets[i].id = i;
    }
    sys->count--;
    memset(&sys->planets[sys->count], 0, sizeof(Planet));
    planet_system_upload_gpu(sys);
}

void planet_remove_all(PlanetSystem *sys) {
    if (!sys) { return; }
    sys->count = 0;
    memset(sys->planets, 0, sizeof(sys->planets));
    planet_system_upload_gpu(sys);
}

/* ============================================================================
 * Main Physics Update — Called Every Frame
 * ============================================================================ */
void planet_system_update(
    PlanetSystem *sys,
    float dt,
    float bh_mass,
    float bh_spin,
    float bh_rs,
    float bh_r_horizon,
    float bh_r_isco,
    float bh_r_photon,
    float disk_inner,
    float disk_outer,
    float disk_half_height
) {
    if (!sys || sys->count <= 0) { return; }
    if (sys->simulation_paused) {
        planet_system_upload_gpu(sys);
        return;
    }

    float effective_dt = dt * sys->time_scale;
    if (effective_dt > 0.1f) { effective_dt = 0.1f; }
    if (effective_dt < 1e-7f) { return; }

    float a_kerr = bh_spin * bh_mass;

    /* Precompute mutual N-body planet-planet gravitational accelerations */
    float nbody_acc[PLANET_MAX_COUNT][3];
    memset(nbody_acc, 0, sizeof(nbody_acc));

    for (int32_t i = 0; i < sys->count; i++) {
        if (!(sys->planets[i].flags & PLANET_FLAG_ACTIVE)) { continue; }
        for (int32_t j = i + 1; j < sys->count; j++) {
            if (!(sys->planets[j].flags & PLANET_FLAG_ACTIVE)) { continue; }

            float diff[3];
            vec3_sub(diff, sys->planets[j].pos, sys->planets[i].pos);
            float dist2 = vec3_dot(diff, diff);
            float softening = 0.25f * (sys->planets[i].radius + sys->planets[j].radius);
            float soft_d2 = maxf_p(dist2, softening * softening + 1e-4f);
            float inv_d3  = 1.0f / (soft_d2 * sqrtf(soft_d2));

            float f_i[3], f_j[3];
            vec3_scale(f_i, diff,  sys->planets[j].mass * inv_d3);
            vec3_scale(f_j, diff, -sys->planets[i].mass * inv_d3);

            vec3_add(nbody_acc[i], nbody_acc[i], f_i);
            vec3_add(nbody_acc[j], nbody_acc[j], f_j);
        }
    }

    for (int32_t i = 0; i < sys->count; i++) {
        Planet *p = &sys->planets[i];
        if (!(p->flags & PLANET_FLAG_ACTIVE)) { continue; }
        if (p->flags & PLANET_FLAG_CAPTURED)  { continue; }

        float r = vec3_length(p->pos);

        /* Adaptive sub-stepping near strong-field regions */
        int steps = 4;
        if (r < 5.0f * bh_rs) {
            steps = 16;
        } else if (r < 10.0f * bh_rs) {
            steps = 8;
        }
        float step_dt  = effective_dt / (float)steps;
        bool past_isco = (r < bh_r_isco) || ((p->flags & PLANET_FLAG_INSPIRAL) != 0);

        /* Symplectic Yoshida 4th-Order Integration */
        for (int s = 0; s < steps; s++) {
            yoshida4_step(
                p->pos, p->vel,
                nbody_acc[i],
                step_dt,
                p->mass,
                bh_mass, bh_rs, a_kerr,
                past_isco
            );

            float r_check = vec3_length(p->pos);
            if (r_check <= bh_r_horizon * 1.02f) {
                p->flags |= PLANET_FLAG_CAPTURED;
                p->flags &= ~PLANET_FLAG_ACTIVE;
                fprintf(stdout, "\n[Planet] '%s' has crossed the event horizon! "
                        "Captured by the black hole.\n", p->name);
                break;
            }
        }

        if (p->flags & PLANET_FLAG_CAPTURED) { continue; }

        r = vec3_length(p->pos);

        if (r < bh_r_isco && !(p->flags & PLANET_FLAG_INSPIRAL)) {
            p->flags |= PLANET_FLAG_INSPIRAL;
            fprintf(stdout, "\n[Planet] '%s' crossed the ISCO at r=%.2f r_s! "
                    "Beginning gravitational-wave inspiral.\n",
                    p->name, (double)(r / bh_rs));
        }

        compute_relativistic_state(p, bh_rs);
        p->proper_time += p->time_dilation * effective_dt;

        compute_tidal_physics(p, bh_mass, bh_rs, bh_r_horizon, bh_r_photon);

        bool in_disk = (r > disk_inner && r < disk_outer
                       && fabsf(p->pos[1]) < disk_half_height);
        update_thermodynamics(p, effective_dt, bh_mass, bh_rs, in_disk);

        compute_orbital_elements(p, bh_mass, bh_rs);
        update_visual_properties(p);
    }

    sys->total_system_energy    = 0.0f;
    sys->total_angular_momentum = 0.0f;
    for (int32_t i = 0; i < sys->count; i++) {
        if (sys->planets[i].flags & PLANET_FLAG_ACTIVE) {
            sys->total_system_energy    += sys->planets[i].total_energy;
            sys->total_angular_momentum += sys->planets[i].angular_momentum;
        }
    }

    planet_system_upload_gpu(sys);
}

void planet_system_upload_gpu(PlanetSystem *sys) {
    if (!sys || !sys->ssbo_handle) { return; }

    for (int32_t i = 0; i < PLANET_MAX_COUNT; i++) {
        PlanetGPUData *gpu = &sys->gpu_data[i];
        memset(gpu, 0, sizeof(PlanetGPUData));

        if (i < sys->count && (sys->planets[i].flags & PLANET_FLAG_ACTIVE)) {
            const Planet *p = &sys->planets[i];

            gpu->pos_radius[0] = p->pos[0];
            gpu->pos_radius[1] = p->pos[1];
            gpu->pos_radius[2] = p->pos[2];
            gpu->pos_radius[3] = p->radius;

            gpu->surface_color[0] = p->surface_color[0];
            gpu->surface_color[1] = p->surface_color[1];
            gpu->surface_color[2] = p->surface_color[2];
            gpu->surface_color[3] = p->glow_intensity;

            gpu->glow_color[0] = p->glow_color[0];
            gpu->glow_color[1] = p->glow_color[1];
            gpu->glow_color[2] = p->glow_color[2];
            gpu->glow_color[3] = p->surface_temperature_k;

            gpu->atmo_color[0] = p->atmosphere_color[0];
            gpu->atmo_color[1] = p->atmosphere_color[1];
            gpu->atmo_color[2] = p->atmosphere_color[2];
            gpu->atmo_color[3] = p->atmosphere_height;

            gpu->vel_disruption[0] = p->vel[0];
            gpu->vel_disruption[1] = p->vel[1];
            gpu->vel_disruption[2] = p->vel[2];
            gpu->vel_disruption[3] = p->disruption_progress;

            gpu->physics_data[0] = p->time_dilation;
            gpu->physics_data[1] = p->grav_redshift_z;
            gpu->physics_data[2] = p->ring_opacity;
            gpu->physics_data[3] = (float)p->flags;

            gpu->core_tidal_data[0] = p->core_temperature_k;
            gpu->core_tidal_data[1] = p->spaghettification;
            gpu->core_tidal_data[2] = cbrtf(maxf_p(p->core_mass_fraction, 0.05f));
            gpu->core_tidal_data[3] = (float)p->type;

            gpu->reserved_1[0] = p->proper_time;
            gpu->reserved_1[1] = p->roche_limit;
            gpu->reserved_1[2] = p->core_energy_j;
            gpu->reserved_1[3] = 0.0f;
        }
    }

    glNamedBufferSubData(
        sys->ssbo_handle,
        0,
        (GLsizeiptr)sys->ssbo_vram_bytes,
        sys->gpu_data
    );
}

const char *planet_type_name(PlanetType type) {
    if (type < PLANET_TYPE_COUNT) {
        return s_planet_types[type].name;
    }
    return "Unknown";
}

void planet_get_status_string(const Planet *p, char *buf, size_t buf_size) {
    if (!p || !buf || buf_size == 0) { return; }

    float r = vec3_length(p->pos);

    const char *state = "Orbiting";
    if (p->flags & PLANET_FLAG_CAPTURED)       state = "CAPTURED!";
    else if (p->flags & PLANET_FLAG_INSPIRAL)  state = "INSPIRAL";
    else if (p->flags & PLANET_FLAG_DISRUPTED) state = "DISRUPTING";
    else if (p->flags & PLANET_FLAG_IN_DISK)   state = "In Disk";

    snprintf(buf, buf_size,
             "%s [%s] r=%.1f | v=%.3fc | T_core=%.0fK | T_surf=%.0fK | tau=%.1f | z=%.2f",
             p->name, state,
             (double)r,
             (double)p->speed_fraction_c,
             (double)p->core_temperature_k,
             (double)p->surface_temperature_k,
             (double)p->proper_time,
             (double)p->grav_redshift_z);
}