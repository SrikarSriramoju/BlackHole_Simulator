#ifndef PHYSICS_PLANET_H
#define PHYSICS_PLANET_H

/* ============================================================================
 * Module: src/physics/planet.h
 * Purpose: Full General Relativistic N-body planet simulation with:
 *
 *   GRAVITY & ORBITAL MECHANICS:
 *   - Newtonian gravitational acceleration with GR corrections
 *   - Mutual N-body planet-planet gravitational perturbations
 *   - Schwarzschild orbital precession (Mercury-like perihelion advance)
 *   - Kerr frame-dragging (Lense-Thirring precession) & quadrupole moment
 *   - Bardeen-Press-Teukolsky (1972) Kerr circular & eccentric orbital velocities
 *   - Tidal forces, Roche limit destruction, and prolate spaghettification
 *
 *   SPECIAL & GENERAL RELATIVITY:
 *   - Proper time dilation: d_tau/dt = sqrt(1 - r_s/r) * sqrt(1 - v^2/c^2)
 *   - Relativistic momentum p = gamma * m * v (speed capped at 0.999c)
 *   - Rest-mass energy E_0 = m * c^2 and relativistic energy E = gamma * m * c^2
 *   - Gravitational redshift z = 1/sqrt(1 - r_s/r) - 1
 *   - ISCO capture & Peters-Mathews (1964) gravitational-wave inspiral
 *
 *   CORE ENERGY & THERMODYNAMICS (Earth-Like Energetic Core):
 *   - Differentiated iron-nickel core + silicate mantle thermal model
 *   - Internal core thermal energy E_core (Joules) & core temperature T_core (K)
 *   - Radiogenic nuclear decay heating (U-238, Th-232, K-40 -> 47 TW for Earth)
 *   - Gravitational self-binding energy U_bind = (3/5) * G * M^2 / R
 *   - Core-to-surface conductive/convective heat flux (cracks open under stress)
 *   - Peale-Cassen-Reynolds (1979) viscoelastic tidal core heating
 *   - Stefan-Boltzmann radiative cooling: dE/dt = -sigma * A * T_surf^4
 *   - Accretion disk ram-pressure & plasma heating when crossing disk slab
 *
 *   GPU INTEGRATION:
 *   - SSBO (Shader Storage Buffer Object) for per-planet data to geodesic shader
 *   - Tidally deformed ellipsoid intersection, exposed glowing core, magma
 *     fissures, Rayleigh atmosphere, and tidal debris ring in ray-marching loop
 * ============================================================================ */

#include <glad/glad.h>
#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ============================================================================
 * Physical Constants (SI) for Thermodynamic & Radiative Calculations
 * Strictly float-suffixed to prevent -Wdouble-promotion under ISO C17
 * ============================================================================ */
#define PLANET_C_LIGHT          2.99792458e8f     /* Speed of light (m/s)          */
#define PLANET_G_NEWTON         6.67430e-11f      /* Gravitational constant (SI)   */
#define PLANET_STEFAN_BOLTZMANN 5.670374419e-8f   /* Stefan-Boltzmann (W/m^2/K^4)  */
#define PLANET_BOLTZMANN_KB     1.380649e-23f     /* Boltzmann constant (J/K)      */
#define PLANET_SOLAR_MASS_KG    1.98847e30f       /* Solar mass (kg)               */
#define PLANET_EARTH_MASS_KG    5.972e24f         /* Earth mass (kg)               */
#define PLANET_EARTH_RADIUS_M   6.371e6f          /* Earth radius (m)              */
#define PLANET_EARTH_CORE_TEMP  5778.0f           /* Earth inner core temp (K)     */
#define PLANET_EARTH_SURF_TEMP  288.0f            /* Earth mean surface temp (K)   */
#define PLANET_EARTH_RADIO_W    4.7e13f           /* Earth radiogenic heat (47 TW) */

/* Maximum number of simultaneous planets in the simulation */
#define PLANET_MAX_COUNT        8

/* Planet state flags */
#define PLANET_FLAG_ACTIVE          (1u << 0)
#define PLANET_FLAG_TIDALLY_LOCKED  (1u << 1)
#define PLANET_FLAG_DISRUPTED       (1u << 2)   /* Passed Roche limit, shredding   */
#define PLANET_FLAG_CAPTURED        (1u << 3)   /* Crossed event horizon           */
#define PLANET_FLAG_IN_DISK         (1u << 4)   /* Currently inside accretion disk */
#define PLANET_FLAG_INSPIRAL        (1u << 5)   /* Past ISCO, spiraling in         */

/* ============================================================================
 * Planet Type Presets — Each has physically accurate mass, radius, density,
 * core temperature, surface temperature, radiogenic core power, and composition
 * ============================================================================ */
typedef enum PlanetType {
    PLANET_TYPE_EARTH = 0,       /* Rocky, 32.5% Fe-Ni core, 5778 K core, 288 K surf */
    PLANET_TYPE_JUPITER,         /* Gas giant, metallic H core, 24000 K core         */
    PLANET_TYPE_NEUTRON_STAR,    /* Ultra-dense remnant, ~4e17 kg/m^3, 10^6 K core   */
    PLANET_TYPE_ROCKY_SUPER,     /* Super-Earth, 2x mass, 7500 K active iron core    */
    PLANET_TYPE_ICE_GIANT,       /* Neptune-like, superionic water-ammonia core      */
    PLANET_TYPE_MOLTEN_WORLD,    /* Close-orbit lava world, 18000 K core, 2200 K surf*/
    PLANET_TYPE_COUNT
} PlanetType;

/* ============================================================================
 * Core Planet State Structure — CPU-Side Full Physics State
 * ============================================================================ */
typedef struct Planet {
    /* --- Identity & Configuration --- */
    int32_t    id;
    uint32_t   flags;
    PlanetType type;
    char       name[32];

    /* --- Orbital State (Geometric Units: G = c = 1) --- */
    float      pos[3];            /* Position in simulation coordinates            */
    float      vel[3];            /* Coordinate velocity dx/dt                     */
    float      acc[3];            /* Current acceleration (for integrator)         */

    /* --- Physical Properties --- */
    float      mass;              /* Mass in geometric units (relative to BH M)    */
    float      radius;            /* Equatorial radius in geometric units          */
    float      density;           /* Mean density (kg/m^3) for Roche calculation   */
    float      oblateness;        /* J2 oblateness / tidal elongation factor       */

    /* --- Relativistic State --- */
    float      proper_time;       /* Accumulated proper time (planet's own clock)  */
    float      time_dilation;     /* d_tau/dt: combined gravitational + kinematic  */
    float      lorentz_gamma;     /* Lorentz factor gamma = 1/sqrt(1 - v^2/c^2)    */
    float      grav_redshift_z;   /* Gravitational redshift z at current position  */
    float      speed_fraction_c;  /* |v|/c — fraction of light speed               */
    float      rest_energy_mc2;   /* Relativistic rest energy m*c^2 (geom units)   */

    /* --- Core Energy & Thermodynamic State --- */
    float      core_temperature_k;     /* Internal core temperature (Kelvin)       */
    float      surface_temperature_k;  /* Effective surface temperature (Kelvin)   */
    float      core_energy_j;          /* Internal core thermal + dynamo energy (J)*/
    float      thermal_energy_j;       /* Total internal thermal energy (Joules)   */
    float      binding_energy_j;       /* Gravitational binding energy (3/5)GM^2/R */
    float      radiogenic_power_w;     /* Internal nuclear decay power (Watts)     */
    float      core_heat_flux_w;       /* Conductive/convective core->surface flux */
    float      core_mass_fraction;     /* Fraction of planet mass in central core  */
    float      luminosity_w;           /* Total radiated surface power (Watts)     */
    float      specific_heat;          /* J/(kg*K) — material specific heat        */
    float      mass_kg;                /* Physical mass in kg for thermodynamics   */
    float      radius_m;               /* Physical radius in meters                */
    float      surface_area_m2;        /* 4 * pi * R^2 in m^2                      */

    /* --- Tidal & Structural --- */
    float      tidal_force;            /* Magnitude of differential tidal accel    */
    float      roche_limit;            /* Roche limit distance from BH center      */
    float      disruption_progress;    /* 0.0 (intact) to 1.0 (fully shredded)     */
    float      spaghettification;      /* Ratio of tidal gradient to self-gravity  */

    /* --- Energy Budget (Updated Each Frame) --- */
    float      tidal_heating_w;        /* Power injected into core by tidal flexing*/
    float      radiative_loss_w;       /* Stefan-Boltzmann surface cooling         */
    float      accretion_heating_w;    /* Heating from passing through disk plasma */
    float      kinetic_energy;         /* Relativistic KE: (gamma - 1) * m * c^2   */
    float      potential_energy;       /* Effective GR gravitational potential     */
    float      total_energy;           /* Conserved orbital mechanical energy      */
    float      angular_momentum;       /* Specific angular momentum |r x p| / m    */

    /* --- Orbital Elements (Osculating) --- */
    float      semi_major_axis;        /* a: mean orbital distance                 */
    float      eccentricity;           /* e: orbital shape (0=circle, <1=ellipse)  */
    float      inclination_rad;        /* i: orbital plane tilt relative to BH spin*/
    float      periapsis;              /* Closest approach distance r_p = a(1-e)   */
    float      apoapsis;               /* Furthest distance r_a = a(1+e)           */
    float      orbital_period;         /* Kepler period with GR correction         */
    float      perihelion_precession_rate; /* GR perihelion advance (rad/orbit)    */

    /* --- Visual & Rendering --- */
    float      surface_color[3];       /* Base albedo color (linear sRGB)          */
    float      glow_color[3];          /* Thermal emission color                   */
    float      glow_intensity;         /* Emission brightness multiplier           */
    float      atmosphere_height;      /* Atmosphere shell thickness (frac of R)   */
    float      atmosphere_color[3];    /* Rayleigh scattering tint                 */
    float      ring_opacity;           /* For tidal debris ring during disruption  */

} Planet;

/* ============================================================================
 * GPU-Side Planet Data — SSBO struct for GLSL 450 Compute Shader
 * Packed to 16-byte alignment for efficient GPU access.
 * Each planet occupies exactly 128 bytes (8 x vec4) for cache-line alignment.
 * ============================================================================ */
typedef struct PlanetGPUData {
    alignas(16) float pos_radius[4];     /* xyz: position, w: visual_radius        */
    alignas(16) float surface_color[4];  /* rgb: albedo, w: glow_intensity         */
    alignas(16) float glow_color[4];     /* rgb: thermal emission, w: surf_temp_k  */
    alignas(16) float atmo_color[4];     /* rgb: atmosphere, w: atmo_height_frac   */
    alignas(16) float vel_disruption[4]; /* xyz: velocity, w: disruption[0..1]     */
    alignas(16) float physics_data[4];   /* x: time_dilation, y: redshift_z,       */
                                         /* z: ring_opacity, w: flags (as float)   */
    alignas(16) float core_tidal_data[4];/* x: core_temp_k, y: spaghettification,  */
                                         /* z: core_radius_frac, w: planet_type    */
    alignas(16) float reserved_1[4];     /* x: proper_time, y: roche_limit, z,w: 0 */
} PlanetGPUData;

/* ============================================================================
 * Planet System Manager — Owns all planets and the GPU SSBO
 * ============================================================================ */
typedef struct PlanetSystem {
    Planet         planets[PLANET_MAX_COUNT];
    int32_t        count;
    bool           simulation_paused;
    float          time_scale;         /* Speed multiplier for orbital motion      */
    float          spawn_eccentricity; /* Initial orbital eccentricity [0.0..0.75] */
    float          spawn_inclination_deg; /* Initial orbital inclination (deg)     */

    /* GPU resources */
    GLuint         ssbo_handle;        /* GL_SHADER_STORAGE_BUFFER binding = 1     */
    PlanetGPUData  gpu_data[PLANET_MAX_COUNT];
    size_t         ssbo_vram_bytes;

    /* Simulation statistics */
    float          total_system_energy;
    float          total_angular_momentum;
} PlanetSystem;

/* ============================================================================
 * API: Initialization & Lifecycle
 * ============================================================================ */

/* Initialize planet system, allocate GPU SSBO, and spawn a default Earth. */
bool planet_system_init(PlanetSystem *sys);

/* Release all GPU resources (SSBO). */
void planet_system_destroy(PlanetSystem *sys);

/* ============================================================================
 * API: Planet Creation
 * ============================================================================ */

/* Spawn a planet of the given type at (orbit_radius_rs * r_s) with exact
 * Kerr/Schwarzschild prograde orbital velocity and configured eccentricity. */
int32_t planet_spawn(PlanetSystem *sys, PlanetType type, float orbit_radius_rs,
                     float bh_mass, float bh_spin);

/* Spawn a planet with fully custom initial conditions. */
int32_t planet_spawn_custom(PlanetSystem *sys, const char *name,
                            float mass_kg, float radius_m, float density,
                            float core_temp_k, const float pos[3],
                            const float vel[3], const float color[3],
                            float bh_mass);

/* Remove a planet by index. */
void planet_remove(PlanetSystem *sys, int32_t index);

/* Remove all planets. */
void planet_remove_all(PlanetSystem *sys);

/* ============================================================================
 * API: Physics Simulation (called once per frame)
 * ============================================================================ */

/* Advance all planet physics by dt (in simulation time). */
void planet_system_update(PlanetSystem *sys, float dt,
                          float bh_mass, float bh_spin,
                          float bh_rs, float bh_r_horizon,
                          float bh_r_isco, float bh_r_photon,
                          float disk_inner, float disk_outer,
                          float disk_half_height);

/* Upload current planet state to GPU SSBO for shader access. */
void planet_system_upload_gpu(PlanetSystem *sys);

/* ============================================================================
 * API: Query Functions
 * ============================================================================ */

/* Get human-readable name for a planet type. */
const char *planet_type_name(PlanetType type);

/* Get a brief physics status string for the HUD. */
void planet_get_status_string(const Planet *p, char *buf, size_t buf_size);

#endif /* PHYSICS_PLANET_H */