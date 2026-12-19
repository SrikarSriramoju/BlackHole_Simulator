#ifndef SCENE_CAMERA_H
#define SCENE_CAMERA_H

/* ============================================================================
 * Module: src/scene/camera.h
 * Purpose: 3D Orbital & Free-Flight Relativistic Camera with smooth damping,
 *          WASD/QE keyboard navigation, right-mouse look, scroll zoom,
 *          instant camera motion detection (for temporal accumulation reset),
 *          and cinematic presets ("Equatorial Edge-On", "Inclined Gargantua
 *          View", "Polar Orbit", "Photon Sphere Skim").
 * ============================================================================ */

#include "core/window.h"
#include <stdbool.h>

typedef enum CameraPreset {
    CAM_PRESET_GARGANTUA_INCLINED = 0, /* Interstellar iconic 8.5 deg inclined view */
    CAM_PRESET_EQUATORIAL_EDGE_ON,     /* Exact theta = 90 deg equatorial plane     */
    CAM_PRESET_POLAR_ORBIT,            /* High latitude top-down Einstein ring view */
    CAM_PRESET_PHOTON_SPHERE_CLOSEUP   /* Grazing orbit near r = 3.2 r_s            */
} CameraPreset;

typedef struct Camera {
    /* Spherical orbital coordinates around black hole origin */
    bool  orbital_mode;
    bool  auto_orbit;
    float orbit_radius;
    float orbit_Azimuth_rad;
    float orbit_elevation_rad;
    float orbit_speed_rad_s;

    /* World-space Cartesian basis vectors */
    float position[3];
    float forward[3];
    float right[3];
    float up[3];
    float velocity_dir[3]; /* Unit vector of instantaneous motion for aberration */

    /* Free-look Euler angles (radians) */
    float yaw_rad;
    float pitch_rad;
    float fov_deg;
    float move_speed;
    float mouse_sensitivity;

    /* Set to true on any frame where camera moved/rotated (resets TAA blend) */
    bool  moved_this_frame;
} Camera;

/* Initialize camera to the default "Inclined Gargantua View" preset. */
void camera_init(Camera *cam);

/* Apply one of the named cinematic camera presets. */
void camera_apply_preset(Camera *cam, CameraPreset preset, float rs);

/* Process GLFW keyboard/mouse inputs and update camera basis vectors. */
void camera_update(Camera *cam, const SimWindow *win, float rs, bool ui_wants_input);

#endif /* SCENE_CAMERA_H */
