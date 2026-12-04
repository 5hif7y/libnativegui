#ifndef LOGL_MATH_H
#define LOGL_MATH_H

// Matrix/vector maths of the 3D examples.
//
// With LOGL_USE_CGLM (CMake: NATIVEGUI_CGLM_DIR=<cglm>/include) this is
// just cglm (MIT, https://github.com/recp/cglm). Otherwise it is the small
// fallback below: the handful of functions the examples use, with cglm's
// names, argument order and conventions (column-major mat4[col][row],
// right-handed, OpenGL clip space with z in [-w, w]), so the examples
// compile the same way against either. The fallback is written for this
// repository (no code copied from cglm).

#ifdef LOGL_USE_CGLM
#include <cglm/cglm.h>
#else

#include <math.h>
#include <string.h>

typedef float vec3[3];
typedef float vec4[4];
typedef float mat4[4][4];

static inline float glm_rad(float deg) { return deg * 0.017453292519943295f; }

static inline float glm_vec3_dot(const vec3 a, const vec3 b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

static inline void glm_vec3_add(const vec3 a, const vec3 b, vec3 dest) {
    dest[0] = a[0] + b[0]; dest[1] = a[1] + b[1]; dest[2] = a[2] + b[2];
}

static inline void glm_vec3_sub(const vec3 a, const vec3 b, vec3 dest) {
    dest[0] = a[0] - b[0]; dest[1] = a[1] - b[1]; dest[2] = a[2] - b[2];
}

static inline void glm_vec3_scale(const vec3 v, float s, vec3 dest) {
    dest[0] = v[0] * s; dest[1] = v[1] * s; dest[2] = v[2] * s;
}

static inline void glm_vec3_cross(const vec3 a, const vec3 b, vec3 dest) {
    float x = a[1] * b[2] - a[2] * b[1];
    float y = a[2] * b[0] - a[0] * b[2];
    float z = a[0] * b[1] - a[1] * b[0];
    dest[0] = x; dest[1] = y; dest[2] = z;
}

static inline void glm_vec3_normalize_to(const vec3 v, vec3 dest) {
    float n = sqrtf(glm_vec3_dot(v, v));
    if (n == 0.0f) { dest[0] = dest[1] = dest[2] = 0.0f; return; }
    glm_vec3_scale(v, 1.0f / n, dest);
}

static inline void glm_vec3_normalize(vec3 v) { glm_vec3_normalize_to(v, v); }

static inline void glm_mat4_identity(mat4 m) {
    memset(m, 0, sizeof(mat4));
    m[0][0] = m[1][1] = m[2][2] = m[3][3] = 1.0f;
}

// dest = a * b (dest may be a or b)
static inline void glm_mat4_mul(mat4 a, mat4 b, mat4 dest) {
    mat4 r;
    for (int c = 0; c < 4; c++) {
        for (int row = 0; row < 4; row++) {
            r[c][row] = a[0][row] * b[c][0] + a[1][row] * b[c][1] + a[2][row] * b[c][2] + a[3][row] * b[c][3];
        }
    }
    memcpy(dest, r, sizeof(mat4));
}

// m = m * translate(v)
static inline void glm_translate(mat4 m, vec3 v) {
    for (int row = 0; row < 4; row++) {
        m[3][row] += m[0][row] * v[0] + m[1][row] * v[1] + m[2][row] * v[2];
    }
}

// m = m * rotate(angle, axis); axis need not be normalized.
static inline void glm_rotate(mat4 m, float angle, vec3 axis) {
    vec3 a;
    glm_vec3_normalize_to(axis, a);
    float c = cosf(angle), s = sinf(angle), k = 1.0f - c;
    mat4 r;
    glm_mat4_identity(r);
    r[0][0] = c + a[0] * a[0] * k;
    r[0][1] = a[1] * a[0] * k + a[2] * s;
    r[0][2] = a[2] * a[0] * k - a[1] * s;
    r[1][0] = a[0] * a[1] * k - a[2] * s;
    r[1][1] = c + a[1] * a[1] * k;
    r[1][2] = a[2] * a[1] * k + a[0] * s;
    r[2][0] = a[0] * a[2] * k + a[1] * s;
    r[2][1] = a[1] * a[2] * k - a[0] * s;
    r[2][2] = c + a[2] * a[2] * k;
    glm_mat4_mul(m, r, m);
}

// OpenGL perspective projection (clip z in [-w, w]).
static inline void glm_perspective(float fovy, float aspect, float nearz, float farz, mat4 dest) {
    float f = 1.0f / tanf(fovy * 0.5f);
    memset(dest, 0, sizeof(mat4));
    dest[0][0] = f / aspect;
    dest[1][1] = f;
    dest[2][2] = (nearz + farz) / (nearz - farz);
    dest[2][3] = -1.0f;
    dest[3][2] = 2.0f * nearz * farz / (nearz - farz);
}

// Right-handed view matrix looking from eye at center.
static inline void glm_lookat(vec3 eye, vec3 center, vec3 up, mat4 dest) {
    vec3 f, s, u;
    glm_vec3_sub(center, eye, f);
    glm_vec3_normalize(f);
    glm_vec3_cross(f, up, s);
    glm_vec3_normalize(s);
    glm_vec3_cross(s, f, u);
    glm_mat4_identity(dest);
    dest[0][0] = s[0]; dest[1][0] = s[1]; dest[2][0] = s[2];
    dest[0][1] = u[0]; dest[1][1] = u[1]; dest[2][1] = u[2];
    dest[0][2] = -f[0]; dest[1][2] = -f[1]; dest[2][2] = -f[2];
    dest[3][0] = -glm_vec3_dot(s, eye);
    dest[3][1] = -glm_vec3_dot(u, eye);
    dest[3][2] = glm_vec3_dot(f, eye);
}

#endif // LOGL_USE_CGLM
#endif // LOGL_MATH_H
