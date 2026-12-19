/* ============================================================================
 * Module: src/scene/camera.c
 * Purpose: Implements smooth orbital & WASD free-flight camera kinematics,
 *          orthonormal basis reconstruction, and cinematic presets.
 * ============================================================================ */

#include "scene/camera.h"

#include <math.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static float clampf(float x, float lo, float hi) {
    return (x < lo) ? lo : ((x > hi) ? hi : x);
}

static void vec3_normalize(float v[3]) {
    float len = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (len > 1e-7f) {
        float inv = 1.0f / len;
        v[0] *= inv;
        v[1] *= inv;
        v[2] *= inv;
    }
}

static void vec3_cross(const float a[3], const float b[3], float out[3]) {
    out[0] = a[1] * b[2] - a[2] * b[1];
    out[1] = a[2] * b[0] - a[0] * b[2];
    out[2] = a[0] * b[1] - a[1] * b[0];
}

static void camera_rebuild_basis(Camera *cam) {
    const float world_up[3] = { 0.0f, 1.0f, 0.0f };

    if (cam->orbital_mode) {
        float cos_el = cosf(cam->orbit_elevation_rad);
        float sin_el = sinf(cam->orbit_elevation_rad);
        float cos_az = cosf(cam->orbit_Azimuth_rad);
        float sin_az = sinf(cam->orbit_Azimuth_rad);

        cam->position[0] = cam->orbit_radius * cos_el * sin_az;
        cam->position[1] = cam->orbit_radius * sin_el;
        cam->position[2] = cam->orbit_radius * cos_el * cos_az;

        /* Look directly toward the black hole singularity at (0, 0, 0) */
        cam->forward[0] = -cam->position[0];
        cam->forward[1] = -cam->position[1];
        cam->forward[2] = -cam->position[2];
        vec3_normalize(cam->forward);

        vec3_cross(cam->forward, world_up, cam->right);
        vec3_normalize(cam->right);

        vec3_cross(cam->right, cam->forward, cam->up);
        vec3_normalize(cam->up);

        /* Prograde tangential orbital direction for relativistic aberration */
        cam->velocity_dir[0] =  cos_az;
        cam->velocity_dir[1] =  0.0f;
        cam->velocity_dir[2] = -sin_az;
        vec3_normalize(cam->velocity_dir);
    } else {
        float cos_p = cosf(cam->pitch_rad);
        float sin_p = sinf(cam->pitch_rad);
        float cos_y = cosf(cam->yaw_rad);
        float sin_y = sinf(cam->yaw_rad);

        cam->forward[0] = cos_p * sin_y;
        cam->forward[1] = sin_p;
        cam->forward[2] = -cos_p * cos_y;
        vec3_normalize(cam->forward);

        vec3_cross(cam->forward, world_up, cam->right);
        vec3_normalize(cam->right);

        vec3_cross(cam->right, cam->forward, cam->up);
        vec3_normalize(cam->up);
    }
}

void camera_init(Camera *cam) {
    if (!cam) {
        return;
    }
    memset(cam, 0, sizeof(Camera));

    cam->orbital_mode      = true;
    cam->auto_orbit        = true;
    cam->orbit_speed_rad_s = 0.12f;
    cam->fov_deg           = 52.0f;
    cam->move_speed        = 8.0f;
    cam->mouse_sensitivity = 0.0028f;

    camera_apply_preset(cam, CAM_PRESET_GARGANTUA_INCLINED, 2.0f);
}

void camera_apply_preset(Camera *cam, CameraPreset preset, float rs) {
    if (!cam) {
        return;
    }
    float r_scale = (rs > 0.1f) ? rs : 2.0f;
    cam->orbital_mode = true;

    switch (preset) {
        case CAM_PRESET_GARGANTUA_INCLINED:
            /* Iconic Interstellar view: ~8.5 deg above disk plane, 13.5 r_s distance */
            cam->orbit_radius        = 13.5f * r_scale;
            cam->orbit_Azimuth_rad   = 0.35f;
            cam->orbit_elevation_rad = 0.148f; /* ~8.5 degrees */
            cam->fov_deg             = 50.0f;
            break;

        case CAM_PRESET_EQUATORIAL_EDGE_ON:
            /* Nearly razor-edge equatorial view showing symmetric upper/lower lensing */
            cam->orbit_radius        = 14.0f * r_scale;
            cam->orbit_Azimuth_rad   = 0.0f;
            cam->orbit_elevation_rad = 0.025f; /* ~1.4 degrees */
            cam->fov_deg             = 48.0f;
            break;

        case CAM_PRESET_POLAR_ORBIT:
            /* High-inclination polar view showcasing the circular photon ring */
            cam->orbit_radius        = 16.0f * r_scale;
            cam->orbit_Azimuth_rad   = 0.0f;
            cam->orbit_elevation_rad = 1.38f;  /* ~79 degrees */
            cam->fov_deg             = 55.0f;
            break;

        case CAM_PRESET_PHOTON_SPHERE_CLOSEUP:
            /* Deep inside the gravitational well near r = 3.6 r_s */
            cam->orbit_radius        = 3.6f * r_scale;
            cam->orbit_Azimuth_rad   = 0.8f;
            cam->orbit_elevation_rad = 0.11f;
            cam->fov_deg             = 68.0f;
            break;
    }

    camera_rebuild_basis(cam);
    cam->moved_this_frame = true;
}

void camera_update(Camera *cam, const SimWindow *win, float rs, bool ui_wants_input) {
    if (!cam || !win || !win->handle) {
        return;
    }

    cam->moved_this_frame = false;
    float dt = (float)win->delta_time_sec;
    float min_safe_r = fmaxf(1.65f * rs, 2.2f);

    /* Automatic slow orbital rotation if enabled */
    if (cam->orbital_mode && cam->auto_orbit && !win->right_mouse_down) {
        cam->orbit_Azimuth_rad += cam->orbit_speed_rad_s * dt;
        cam->moved_this_frame = true;
    }

    /* Mouse drag (Right-Mouse held) rotates orbital camera or free-flight yaw/pitch */
    if (win->right_mouse_down && (fabs(win->mouse_dx) > 1e-5 || fabs(win->mouse_dy) > 1e-5)) {
        float dx = (float)win->mouse_dx * cam->mouse_sensitivity;
        float dy = (float)win->mouse_dy * cam->mouse_sensitivity;

        if (cam->orbital_mode) {
            cam->orbit_Azimuth_rad   -= dx;
            cam->orbit_elevation_rad  = clampf(cam->orbit_elevation_rad - dy, -1.52f, 1.52f);
        } else {
            cam->yaw_rad   += dx;
            cam->pitch_rad  = clampf(cam->pitch_rad + dy, -1.52f, 1.52f);
        }
        cam->moved_this_frame = true;
    }

    /* Mouse scroll wheel zooms orbital distance or FOV when not hovering Nuklear HUD */
    if (!ui_wants_input && fabs(win->scroll_dy) > 1e-5) {
        if (cam->orbital_mode) {
            cam->orbit_radius *= (1.0f - (float)win->scroll_dy * 0.08f);
            cam->orbit_radius  = clampf(cam->orbit_radius, min_safe_r, 85.0f * rs);
        } else {
            cam->fov_deg = clampf(cam->fov_deg - (float)win->scroll_dy * 2.0f, 20.0f, 95.0f);
        }
        cam->moved_this_frame = true;
    }

    /* Keyboard WASD + QE navigation */
    if (!ui_wants_input) {
        float speed = cam->move_speed * dt;
        if (glfwGetKey(win->handle, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS) {
            speed *= 2.5f;
        }

        if (cam->orbital_mode) {
            if (glfwGetKey(win->handle, GLFW_KEY_W) == GLFW_PRESS) {
                cam->orbit_radius = fmaxf(min_safe_r, cam->orbit_radius - speed);
                cam->moved_this_frame = true;
            }
            if (glfwGetKey(win->handle, GLFW_KEY_S) == GLFW_PRESS) {
                cam->orbit_radius = fminf(85.0f * rs, cam->orbit_radius + speed);
                cam->moved_this_frame = true;
            }
            if (glfwGetKey(win->handle, GLFW_KEY_A) == GLFW_PRESS) {
                cam->orbit_Azimuth_rad -= 1.2f * dt;
                cam->moved_this_frame = true;
            }
            if (glfwGetKey(win->handle, GLFW_KEY_D) == GLFW_PRESS) {
                cam->orbit_Azimuth_rad += 1.2f * dt;
                cam->moved_this_frame = true;
            }
            if (glfwGetKey(win->handle, GLFW_KEY_E) == GLFW_PRESS) {
                cam->orbit_elevation_rad = clampf(cam->orbit_elevation_rad + 0.9f * dt, -1.52f, 1.52f);
                cam->moved_this_frame = true;
            }
            if (glfwGetKey(win->handle, GLFW_KEY_Q) == GLFW_PRESS) {
                cam->orbit_elevation_rad = clampf(cam->orbit_elevation_rad - 0.9f * dt, -1.52f, 1.52f);
                cam->moved_this_frame = true;
            }
        } else {
            float move_vec[3] = { 0.0f, 0.0f, 0.0f };
            if (glfwGetKey(win->handle, GLFW_KEY_W) == GLFW_PRESS) {
                move_vec[0] += cam->forward[0];
                move_vec[1] += cam->forward[1];
                move_vec[2] += cam->forward[2];
            }
            if (glfwGetKey(win->handle, GLFW_KEY_S) == GLFW_PRESS) {
                move_vec[0] -= cam->forward[0];
                move_vec[1] -= cam->forward[1];
                move_vec[2] -= cam->forward[2];
            }
            if (glfwGetKey(win->handle, GLFW_KEY_D) == GLFW_PRESS) {
                move_vec[0] += cam->right[0];
                move_vec[1] += cam->right[1];
                move_vec[2] += cam->right[2];
            }
            if (glfwGetKey(win->handle, GLFW_KEY_A) == GLFW_PRESS) {
                move_vec[0] -= cam->right[0];
                move_vec[1] -= cam->right[1];
                move_vec[2] -= cam->right[2];
            }
            if (glfwGetKey(win->handle, GLFW_KEY_E) == GLFW_PRESS) {
                move_vec[1] += 1.0f;
            }
            if (glfwGetKey(win->handle, GLFW_KEY_Q) == GLFW_PRESS) {
                move_vec[1] -= 1.0f;
            }

            float mlen = sqrtf(move_vec[0]*move_vec[0] + move_vec[1]*move_vec[1] + move_vec[2]*move_vec[2]);
            if (mlen > 1e-5f) {
                vec3_normalize(move_vec);
                cam->position[0] += move_vec[0] * speed;
                cam->position[1] += move_vec[1] * speed;
                cam->position[2] += move_vec[2] * speed;
                memcpy(cam->velocity_dir, move_vec, sizeof(float) * 3);
                cam->moved_this_frame = true;
            }
        }
    }

    camera_rebuild_basis(cam);
}
