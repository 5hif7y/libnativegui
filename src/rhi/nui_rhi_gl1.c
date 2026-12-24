// nui_rhi OpenGL 1.x backend (fixed function, no shaders): interprets the
// recorded commands with client-side vertex arrays (OpenGL 1.1), so the
// same command buffers as the software backend draw on any OpenGL driver.
//
// Built with -DNATIVEGUI_RENDERER_GL1=ON. Window targets only (no
// offscreen device):
//   Win32: WGL on the NuiWindow's HWND (links opengl32).
//   X11:   GLX on the NuiWindow's Window, with the window's own visual
//          (the window is created with the default visual, which Mesa and
//          the proprietary drivers expose as double-buffered with depth).
//          libGL.so.1 is opened at run time (dlopen, like the Vulkan
//          loader): without it nui_rhi_create_device returns NULL. Only
//          the GL/glx.h headers are needed to build.
//
// Mapping of the fixed-function pipeline:
//   push constants -> GL_PROJECTION = mvp, GL_MODELVIEW = identity;
//                     tint = glColor4f (or multiplied into the colour array)
//   vertex colour  -> glColorPointer; texture -> GL_TEXTURE_2D, GL_MODULATE
//   pipeline       -> depth test LESS, back-face culling, blending
// Textures whose size is not a power of two are padded on drivers without
// non-power-of-two support (OpenGL < 2.0); the texture matrix rescales the
// coordinates (NUI_RHI_TEXTURE_REPEAT then wraps at the padded size).
//
// Caveat: libnativegui repaints its GDI backbuffer on WM_PAINT; with OpenGL on the
// same window that paint shows the backbuffer until the next Present (on
// X11 the same holds for nui_wsi_present). Render loops that redraw on
// NUI_EVT_TYPE_WINDOW_EXPOSE are unaffected.
//
// Ported from recreating-learnopengl-book/renderer_explicit_gl1.c (WGL
// setup, NuiRhiFrontFace mapping, swap interval), with draws turned from
// glBegin/glEnd per triangle into vertex arrays and without its per-face
// demo colours.

#ifdef NATIVEGUI_RENDERER_GL1

#include "nui_rhi_internal.h"
#include "nui_internal.h"
#ifdef _WIN32
#include <windows.h>
#include <GL/gl.h>
#else
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <GL/gl.h>
#include <GL/glx.h>
#include <dlfcn.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef GL_BGRA_EXT
#define GL_BGRA_EXT 0x80E1
#endif
#ifndef GL_CLAMP_TO_EDGE
#define GL_CLAMP_TO_EDGE 0x812F
#endif

#ifdef _WIN32

typedef BOOL (WINAPI* PFN_wglSwapIntervalEXT)(int interval);

#else // X11

// libGL.so.1, opened once at run time and kept open (closing it while
// Mesa's threads or atexit handlers are around is not safe). Every GL and
// GLX entry point this file uses is a pointer filled from it; the macros
// below send the calls of the shared code to them.
#define NUI_GL1_FUNCS(X) \
    X(void, glBindTexture, (GLenum, GLuint)) \
    X(void, glBlendFunc, (GLenum, GLenum)) \
    X(void, glClear, (GLbitfield)) \
    X(void, glClearColor, (GLclampf, GLclampf, GLclampf, GLclampf)) \
    X(void, glClearDepth, (GLclampd)) \
    X(void, glColor4f, (GLfloat, GLfloat, GLfloat, GLfloat)) \
    X(void, glColorPointer, (GLint, GLenum, GLsizei, const GLvoid*)) \
    X(void, glCullFace, (GLenum)) \
    X(void, glDeleteTextures, (GLsizei, const GLuint*)) \
    X(void, glDepthFunc, (GLenum)) \
    X(void, glDepthMask, (GLboolean)) \
    X(void, glDisable, (GLenum)) \
    X(void, glDisableClientState, (GLenum)) \
    X(void, glDrawArrays, (GLenum, GLint, GLsizei)) \
    X(void, glDrawBuffer, (GLenum)) \
    X(void, glDrawElements, (GLenum, GLsizei, GLenum, const GLvoid*)) \
    X(void, glEnable, (GLenum)) \
    X(void, glEnableClientState, (GLenum)) \
    X(void, glFinish, (void)) \
    X(void, glFlush, (void)) \
    X(void, glFrontFace, (GLenum)) \
    X(void, glGenTextures, (GLsizei, GLuint*)) \
    X(GLenum, glGetError, (void)) \
    X(const GLubyte*, glGetString, (GLenum)) \
    X(void, glHint, (GLenum, GLenum)) \
    X(void, glLoadIdentity, (void)) \
    X(void, glLoadMatrixf, (const GLfloat*)) \
    X(void, glMatrixMode, (GLenum)) \
    X(void, glPixelStorei, (GLenum, GLint)) \
    X(void, glReadBuffer, (GLenum)) \
    X(void, glReadPixels, (GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, GLvoid*)) \
    X(void, glScalef, (GLfloat, GLfloat, GLfloat)) \
    X(void, glScissor, (GLint, GLint, GLsizei, GLsizei)) \
    X(void, glShadeModel, (GLenum)) \
    X(void, glTexCoordPointer, (GLint, GLenum, GLsizei, const GLvoid*)) \
    X(void, glTexEnvi, (GLenum, GLenum, GLint)) \
    X(void, glTexImage2D, (GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const GLvoid*)) \
    X(void, glTexParameteri, (GLenum, GLenum, GLint)) \
    X(void, glTexSubImage2D, (GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, const GLvoid*)) \
    X(void, glVertexPointer, (GLint, GLenum, GLsizei, const GLvoid*)) \
    X(void, glViewport, (GLint, GLint, GLsizei, GLsizei)) \
    X(Bool, glXQueryExtension, (Display*, int*, int*)) \
    X(int, glXGetConfig, (Display*, XVisualInfo*, int, int*)) \
    X(GLXContext, glXCreateContext, (Display*, XVisualInfo*, GLXContext, Bool)) \
    X(void, glXDestroyContext, (Display*, GLXContext)) \
    X(Bool, glXMakeCurrent, (Display*, GLXDrawable, GLXContext)) \
    X(GLXContext, glXGetCurrentContext, (void)) \
    X(void, glXSwapBuffers, (Display*, GLXDrawable)) \
    X(const char*, glXQueryExtensionsString, (Display*, int)) \
    X(void*, glXGetProcAddressARB, (const GLubyte*))

#define NUI_GL1_DECLARE(ret, name, args) static ret (*nui_gl1_##name) args;
NUI_GL1_FUNCS(NUI_GL1_DECLARE)
#undef NUI_GL1_DECLARE

#define glBindTexture nui_gl1_glBindTexture
#define glBlendFunc nui_gl1_glBlendFunc
#define glClear nui_gl1_glClear
#define glClearColor nui_gl1_glClearColor
#define glClearDepth nui_gl1_glClearDepth
#define glColor4f nui_gl1_glColor4f
#define glColorPointer nui_gl1_glColorPointer
#define glCullFace nui_gl1_glCullFace
#define glDeleteTextures nui_gl1_glDeleteTextures
#define glDepthFunc nui_gl1_glDepthFunc
#define glDepthMask nui_gl1_glDepthMask
#define glDisable nui_gl1_glDisable
#define glDisableClientState nui_gl1_glDisableClientState
#define glDrawArrays nui_gl1_glDrawArrays
#define glDrawBuffer nui_gl1_glDrawBuffer
#define glDrawElements nui_gl1_glDrawElements
#define glEnable nui_gl1_glEnable
#define glEnableClientState nui_gl1_glEnableClientState
#define glFinish nui_gl1_glFinish
#define glFlush nui_gl1_glFlush
#define glFrontFace nui_gl1_glFrontFace
#define glGenTextures nui_gl1_glGenTextures
#define glGetError nui_gl1_glGetError
#define glGetString nui_gl1_glGetString
#define glHint nui_gl1_glHint
#define glLoadIdentity nui_gl1_glLoadIdentity
#define glLoadMatrixf nui_gl1_glLoadMatrixf
#define glMatrixMode nui_gl1_glMatrixMode
#define glPixelStorei nui_gl1_glPixelStorei
#define glReadBuffer nui_gl1_glReadBuffer
#define glReadPixels nui_gl1_glReadPixels
#define glScalef nui_gl1_glScalef
#define glScissor nui_gl1_glScissor
#define glShadeModel nui_gl1_glShadeModel
#define glTexCoordPointer nui_gl1_glTexCoordPointer
#define glTexEnvi nui_gl1_glTexEnvi
#define glTexImage2D nui_gl1_glTexImage2D
#define glTexParameteri nui_gl1_glTexParameteri
#define glTexSubImage2D nui_gl1_glTexSubImage2D
#define glVertexPointer nui_gl1_glVertexPointer
#define glViewport nui_gl1_glViewport
#define glXQueryExtension nui_gl1_glXQueryExtension
#define glXGetConfig nui_gl1_glXGetConfig
#define glXCreateContext nui_gl1_glXCreateContext
#define glXDestroyContext nui_gl1_glXDestroyContext
#define glXMakeCurrent nui_gl1_glXMakeCurrent
#define glXGetCurrentContext nui_gl1_glXGetCurrentContext
#define glXSwapBuffers nui_gl1_glXSwapBuffers
#define glXQueryExtensionsString nui_gl1_glXQueryExtensionsString
#define glXGetProcAddressARB nui_gl1_glXGetProcAddressARB

typedef void (*PFN_nui_glXSwapIntervalEXT)(Display* dpy, GLXDrawable drawable, int interval);
typedef int (*PFN_nui_glXSwapIntervalMESA)(unsigned int interval);
typedef int (*PFN_nui_glXSwapIntervalSGI)(int interval);

// 1 once every entry point is loaded; -1 after a failed attempt (not
// retried). Devices are created on the thread that owns the windows.
static int g_gl1_loaded = 0;

static int load_libgl(void) {
    if (g_gl1_loaded) return g_gl1_loaded > 0;
    g_gl1_loaded = -1;
    void* lib = dlopen("libGL.so.1", RTLD_NOW | RTLD_LOCAL);
    if (!lib) lib = dlopen("libGL.so", RTLD_NOW | RTLD_LOCAL);
    if (!lib) {
        fprintf(stderr, "nui_rhi/OpenGL1: libGL.so.1 not found\n");
        return 0;
    }
    const char* missing = NULL;
#define NUI_GL1_LOAD(ret, name, args) \
    *(void**)(&nui_gl1_##name) = dlsym(lib, #name); \
    if (!nui_gl1_##name && !missing) missing = #name;
    NUI_GL1_FUNCS(NUI_GL1_LOAD)
#undef NUI_GL1_LOAD
    if (missing) {
        fprintf(stderr, "nui_rhi/OpenGL1: %s missing from libGL\n", missing);
        dlclose(lib);
        return 0;
    }
    g_gl1_loaded = 1;
    return 1;
}

#endif

typedef struct {
#ifdef _WIN32
    HWND hwnd;
    HDC hdc;
    HGLRC rc;
    PFN_wglSwapIntervalEXT swap_interval;
#else
    Display* dpy;
    Window win;
    GLXContext ctx;
    PFN_nui_glXSwapIntervalEXT swap_interval_ext;
    PFN_nui_glXSwapIntervalMESA swap_interval_mesa;
    PFN_nui_glXSwapIntervalSGI swap_interval_sgi;
#endif
    int doublebuffer;    // 0: single-buffered visual, draw and read the front buffer
    int npot;            // non-power-of-two textures supported
    int clamp_to_edge;   // OpenGL >= 1.2
    float* scratch;      // colours multiplied by the tint
    size_t scratch_cap;
} GL1State;

static int make_current(NuiRhiDevice* r) {
    GL1State* s = (GL1State*)r->state;
#ifdef _WIN32
    return wglMakeCurrent(s->hdc, s->rc) ? 1 : 0;
#else
    if (glXGetCurrentContext() == s->ctx) return 1;
    return glXMakeCurrent(s->dpy, (GLXDrawable)s->win, s->ctx) ? 1 : 0;
#endif
}

static void gl1_get_size(NuiRhiDevice* r, int* w, int* h) {
    nui_wsi_get_window_size(r->window, w, h);
}

static int is_pot(int v) {
    return v > 0 && (v & (v - 1)) == 0;
}

static int next_pot(int v) {
    int p = 1;
    while (p < v) p <<= 1;
    return p;
}

static int gl1_texture_created(NuiRhiDevice* r, NuiRhiTexture* t) {
    GL1State* s = (GL1State*)r->state;
    if (!make_current(r)) return 0;
    GLuint name = 0;
    glGenTextures(1, &name);
    if (!name) return 0;
    glBindTexture(GL_TEXTURE_2D, name);
    GLint filter = (t->flags & NUI_RHI_TEXTURE_LINEAR) ? GL_LINEAR : GL_NEAREST;
    GLint wrap = (t->flags & NUI_RHI_TEXTURE_REPEAT) ? GL_REPEAT : (s->clamp_to_edge ? GL_CLAMP_TO_EDGE : GL_CLAMP);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    if (s->npot || (is_pot(t->width) && is_pot(t->height))) {
        // 0xAARRGGBB in little-endian memory is B, G, R, A.
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, t->width, t->height, 0, GL_BGRA_EXT, GL_UNSIGNED_BYTE, t->pixels);
    } else {
        int pw = next_pot(t->width), ph = next_pot(t->height);
        uint32_t* pad = (uint32_t*)calloc((size_t)pw * ph, sizeof(uint32_t));
        if (!pad) {
            glDeleteTextures(1, &name);
            return 0;
        }
        for (int y = 0; y < ph; y++) {
            int sy = y < t->height ? y : t->height - 1;   // repeat the edge for filtering
            for (int x = 0; x < pw; x++) {
                int sx = x < t->width ? x : t->width - 1;
                pad[(size_t)y * pw + x] = t->pixels[(size_t)sy * t->width + sx];
            }
        }
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, pw, ph, 0, GL_BGRA_EXT, GL_UNSIGNED_BYTE, pad);
        free(pad);
        t->backend_su = (float)t->width / pw;
        t->backend_sv = (float)t->height / ph;
    }
    t->backend_handle = (uintptr_t)name;
    return glGetError() == GL_NO_ERROR;
}

static void gl1_texture_destroyed(NuiRhiDevice* r, NuiRhiTexture* t) {
    if (!t->backend_handle || !make_current(r)) return;
    GLuint name = (GLuint)t->backend_handle;
    glDeleteTextures(1, &name);
    t->backend_handle = 0;
}

#ifndef GL_UNPACK_ROW_LENGTH
#define GL_UNPACK_ROW_LENGTH 0x0CF2
#endif
#ifndef GL_UNPACK_SKIP_ROWS
#define GL_UNPACK_SKIP_ROWS 0x0CF3
#endif
#ifndef GL_UNPACK_SKIP_PIXELS
#define GL_UNPACK_SKIP_PIXELS 0x0CF4
#endif

static int gl1_texture_updated(NuiRhiDevice* r, NuiRhiTexture* t, int x, int y, int w, int h) {
    if (!t->backend_handle || !make_current(r)) return 0;
    if (t->backend_su != 1.0f || t->backend_sv != 1.0f) {
        // Padded to a power of two: the padding repeats the edge pixels,
        // so upload the whole texture again.
        gl1_texture_destroyed(r, t);
        return gl1_texture_created(r, t);
    }
    glBindTexture(GL_TEXTURE_2D, (GLuint)t->backend_handle);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, t->width);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, x);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, y);
    glTexSubImage2D(GL_TEXTURE_2D, 0, x, y, w, h, GL_BGRA_EXT, GL_UNSIGNED_BYTE, t->pixels);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
    return glGetError() == GL_NO_ERROR;
}

typedef struct {
    const NuiRhiPipelineDesc* pd;
    const NuiRhiBuffer* vb;
    const NuiRhiBuffer* ib;
    const NuiRhiTexture* tex;
    NuiRhiPushConstants pc;
    int w, h;
    int scissor;
    int sx, sy, sw, sh;
} GLCtx;

static const NuiRhiPipelineDesc k_default_pipeline = {
    NUI_RHI_VERTEX_LAYOUT_POS, 0, 0, 0, NUI_RHI_FRONT_FACE_CCW, 0, NULL, NULL
};

static void apply_pipeline(const NuiRhiPipelineDesc* pd) {
    if (pd->depth_test) {
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LESS);
        glDepthMask(GL_TRUE);
    } else {
        glDisable(GL_DEPTH_TEST);
    }
    if (pd->cull_back_faces) {
        glEnable(GL_CULL_FACE);
        glCullFace(GL_BACK);
        glFrontFace(pd->front_face == NUI_RHI_FRONT_FACE_CCW ? GL_CCW : GL_CW);
    } else {
        glDisable(GL_CULL_FACE);
    }
    if (pd->blend) {
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    } else {
        glDisable(GL_BLEND);
    }
}

static void apply_scissor(const GLCtx* c) {
    if (c->scissor) {
        glEnable(GL_SCISSOR_TEST);
        glScissor(c->sx, c->h - (c->sy + c->sh), c->sw, c->sh);
    } else {
        glDisable(GL_SCISSOR_TEST);
    }
}

static void do_clear(const GLCtx* c, unsigned flags, NuiRhiColor col) {
    GLbitfield bits = 0;
    if (flags & NUI_RHI_CLEAR_COLOR) bits |= GL_COLOR_BUFFER_BIT;
    if (flags & NUI_RHI_CLEAR_DEPTH) bits |= GL_DEPTH_BUFFER_BIT;
    if (!bits) return;
    glDisable(GL_SCISSOR_TEST);   // clears cover the whole target
    glDepthMask(GL_TRUE);
    glClearColor(col.r / 255.0f, col.g / 255.0f, col.b / 255.0f, 1.0f);
    glClearDepth(1.0);
    glClear(bits);
    apply_scissor(c);
}

static void do_draw(NuiRhiDevice* r, GLCtx* c, int indexed, uint32_t count, uint32_t first) {
    GL1State* s = (GL1State*)r->state;
    NuiRhiVertexLayout layout = c->pd->layout;
    int stride_f = nui__rhi_layout_floats(layout);
    if (!nui__rhi_draw_in_range(c->vb, c->ib, stride_f, indexed, count, first)) return;
    count -= count % 3;
    const float* base = (const float*)c->vb->data;
    GLsizei stride = (GLsizei)(stride_f * sizeof(float));
    int uv = nui__rhi_layout_uv(layout), col = nui__rhi_layout_color(layout);
    const float* tint = c->pc.tint;

    glEnableClientState(GL_VERTEX_ARRAY);
    glVertexPointer(3, GL_FLOAT, stride, base);

    if (uv >= 0 && c->tex && c->tex->backend_handle) {
        glEnable(GL_TEXTURE_2D);
        glBindTexture(GL_TEXTURE_2D, (GLuint)c->tex->backend_handle);
        glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
        glMatrixMode(GL_TEXTURE);
        glLoadIdentity();
        glScalef(c->tex->backend_su, c->tex->backend_sv, 1.0f);
        glEnableClientState(GL_TEXTURE_COORD_ARRAY);
        glTexCoordPointer(2, GL_FLOAT, stride, base + uv);
    } else {
        glDisable(GL_TEXTURE_2D);
        glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    }

    int white = tint[0] == 1.0f && tint[1] == 1.0f && tint[2] == 1.0f && tint[3] == 1.0f;
    if (col >= 0 && white) {
        glEnableClientState(GL_COLOR_ARRAY);
        glColorPointer(4, GL_FLOAT, stride, base + col);
    } else if (col >= 0) {
        // Fixed function cannot multiply the colour array by a constant:
        // premultiply into a scratch array (whole buffer, indices may point
        // anywhere in it).
        size_t vcount = c->vb->size / stride;
        if (vcount * 4 > s->scratch_cap) {
            float* p = (float*)realloc(s->scratch, vcount * 4 * sizeof(float));
            if (!p) return;
            s->scratch = p;
            s->scratch_cap = vcount * 4;
        }
        for (size_t i = 0; i < vcount; i++) {
            for (int k = 0; k < 4; k++) s->scratch[i * 4 + k] = base[i * stride_f + col + k] * tint[k];
        }
        glEnableClientState(GL_COLOR_ARRAY);
        glColorPointer(4, GL_FLOAT, 0, s->scratch);
    } else {
        glDisableClientState(GL_COLOR_ARRAY);
        glColor4f(tint[0], tint[1], tint[2], tint[3]);
    }

    if (indexed) {
        glDrawElements(GL_TRIANGLES, (GLsizei)count, GL_UNSIGNED_INT, (const uint32_t*)c->ib->data + first);
    } else {
        glDrawArrays(GL_TRIANGLES, (GLint)first, (GLsizei)count);
    }
}

static void reset_push(NuiRhiPushConstants* pc) {
    memset(pc, 0, sizeof(*pc));
    pc->mvp[0] = pc->mvp[5] = pc->mvp[10] = pc->mvp[15] = 1.0f;
    pc->tint[0] = pc->tint[1] = pc->tint[2] = pc->tint[3] = 1.0f;
}

static void load_matrices(const NuiRhiPushConstants* pc) {
    glMatrixMode(GL_PROJECTION);
    glLoadMatrixf(pc->mvp);   // column-major, as OpenGL expects
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
}

static void gl1_submit(NuiRhiDevice* r, const NuiRhiCmdBuffer* cmd) {
    if (!make_current(r)) return;
    GLCtx c;
    memset(&c, 0, sizeof(c));
    gl1_get_size(r, &c.w, &c.h);
    if (c.w <= 0 || c.h <= 0) return;
    c.pd = &k_default_pipeline;
    reset_push(&c.pc);

    glViewport(0, 0, c.w, c.h);
    glDisable(GL_LIGHTING);
    glShadeModel(GL_SMOOTH);
    glHint(GL_PERSPECTIVE_CORRECTION_HINT, GL_NICEST);
    apply_pipeline(c.pd);
    apply_scissor(&c);
    glDisable(GL_TEXTURE_2D);
    load_matrices(&c.pc);

    for (int i = 0; i < cmd->count; i++) {
        const NuiRhiCmd* k = &cmd->cmds[i];
        switch (k->type) {
            case NUI__RHI_CMD_BEGIN_PASS:
                c.scissor = 0;
                apply_scissor(&c);
                do_clear(&c, k->u.clear.flags, k->u.clear.color);
                break;
            case NUI__RHI_CMD_END_PASS:
                break;
            case NUI__RHI_CMD_CLEAR:
                do_clear(&c, k->u.clear.flags, k->u.clear.color);
                break;
            case NUI__RHI_CMD_BIND_PIPELINE:
                c.pd = k->u.pipeline ? &k->u.pipeline->desc : &k_default_pipeline;
                apply_pipeline(c.pd);
                break;
            case NUI__RHI_CMD_BIND_VERTEX_BUFFER:
                c.vb = k->u.buffer;
                break;
            case NUI__RHI_CMD_BIND_INDEX_BUFFER:
                c.ib = k->u.buffer;
                break;
            case NUI__RHI_CMD_BIND_TEXTURE:
                c.tex = k->u.texture;
                break;
            case NUI__RHI_CMD_PUSH_CONSTANTS:
                memcpy(&c.pc, k->u.push.data, k->u.push.size);
                load_matrices(&c.pc);
                break;
            case NUI__RHI_CMD_SET_SCISSOR:
                c.scissor = 1;
                c.sx = k->u.scissor.x;
                c.sy = k->u.scissor.y;
                c.sw = k->u.scissor.w;
                c.sh = k->u.scissor.h;
                apply_scissor(&c);
                break;
            case NUI__RHI_CMD_RESET_SCISSOR:
                c.scissor = 0;
                apply_scissor(&c);
                break;
            case NUI__RHI_CMD_DRAW:
                do_draw(r, &c, 0, k->u.draw.count, k->u.draw.first);
                break;
            case NUI__RHI_CMD_DRAW_INDEXED:
                do_draw(r, &c, 1, k->u.draw.count, k->u.draw.first);
                break;
        }
    }
    glDisableClientState(GL_VERTEX_ARRAY);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glDisableClientState(GL_COLOR_ARRAY);
    glFlush();
}

static void gl1_present(NuiRhiDevice* r) {
    GL1State* s = (GL1State*)r->state;
#ifdef _WIN32
    SwapBuffers(s->hdc);
#else
    if (!make_current(r)) return;
    if (s->doublebuffer) {
        glXSwapBuffers(s->dpy, (GLXDrawable)s->win);
    } else {
        glFlush();
    }
#endif
}

static int gl1_read_pixels(NuiRhiDevice* r, uint32_t* dst) {
    GL1State* s = (GL1State*)r->state;
    int w = 0, h = 0;
    gl1_get_size(r, &w, &h);
    if (w <= 0 || h <= 0 || !make_current(r)) return 0;
    uint32_t* tmp = (uint32_t*)malloc((size_t)w * h * sizeof(uint32_t));
    if (!tmp) return 0;
    glFinish();
    glReadBuffer(s->doublebuffer ? GL_BACK : GL_FRONT);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glReadPixels(0, 0, w, h, GL_BGRA_EXT, GL_UNSIGNED_BYTE, tmp);
    int ok = glGetError() == GL_NO_ERROR;
    // OpenGL rows are bottom-up.
    for (int y = 0; y < h; y++) {
        const uint32_t* src = tmp + (size_t)(h - 1 - y) * w;
        uint32_t* d = dst + (size_t)y * w;
        for (int x = 0; x < w; x++) d[x] = src[x] | 0xFF000000u;
    }
    free(tmp);
    return ok;
}

static void gl1_set_vsync(NuiRhiDevice* r, int on) {
    GL1State* s = (GL1State*)r->state;
#ifdef _WIN32
    if (s->swap_interval && make_current(r)) s->swap_interval(on ? 1 : 0);
#else
    if (!make_current(r)) return;
    if (s->swap_interval_ext) {
        s->swap_interval_ext(s->dpy, (GLXDrawable)s->win, on ? 1 : 0);
    } else if (s->swap_interval_mesa) {
        s->swap_interval_mesa(on ? 1u : 0u);
    } else if (s->swap_interval_sgi && on) {
        s->swap_interval_sgi(1);   // SGI cannot turn it off (interval 0 is an error)
    }
#endif
}

static void gl1_destroy(NuiRhiDevice* r) {
    GL1State* s = (GL1State*)r->state;
    if (!s) return;
#ifdef _WIN32
    if (wglGetCurrentContext() == s->rc) wglMakeCurrent(NULL, NULL);
    if (s->rc) wglDeleteContext(s->rc);
    if (s->hdc) ReleaseDC(s->hwnd, s->hdc);
#else
    if (s->ctx) {
        if (glXGetCurrentContext() == s->ctx) glXMakeCurrent(s->dpy, None, NULL);
        glXDestroyContext(s->dpy, s->ctx);
    }
#endif
    free(s->scratch);
    free(s);
    r->state = NULL;
}

static const NuiRhiBackendOps k_gl1_ops = {
    "opengl1",
    gl1_destroy,
    gl1_get_size,
    NULL,
    gl1_texture_created,
    gl1_texture_destroyed,
    gl1_submit,
    gl1_present,
    gl1_read_pixels,
    gl1_set_vsync,
    gl1_texture_updated
};

// Called with the new context current: reads the driver's capabilities.
static void query_caps(GL1State* s) {
    const char* version = (const char*)glGetString(GL_VERSION);
    const char* ext = (const char*)glGetString(GL_EXTENSIONS);
    int major = 1, minor = 0;
    if (version) sscanf(version, "%d.%d", &major, &minor);
    s->npot = major >= 2 || (ext && strstr(ext, "GL_ARB_texture_non_power_of_two"));
    s->clamp_to_edge = major > 1 || minor >= 2;
}

#ifdef _WIN32

int nui__rhi_gl1_init_window(NuiRhiDevice* r, NuiWindow* win) {
    GL1State* s = (GL1State*)calloc(1, sizeof(GL1State));
    if (!s) return 0;
    s->hwnd = (HWND)win->hwnd;
    s->hdc = GetDC(s->hwnd);
    if (!s->hdc) {
        free(s);
        return 0;
    }
    // A window's pixel format can be set only once: reuse it if a previous
    // OpenGL device already chose one.
    if (GetPixelFormat(s->hdc) == 0) {
        PIXELFORMATDESCRIPTOR pfd;
        memset(&pfd, 0, sizeof(pfd));
        pfd.nSize = sizeof(pfd);
        pfd.nVersion = 1;
        pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
        pfd.iPixelType = PFD_TYPE_RGBA;
        pfd.cColorBits = 32;
        pfd.cDepthBits = 24;
        pfd.cStencilBits = 8;
        pfd.iLayerType = PFD_MAIN_PLANE;
        int format = ChoosePixelFormat(s->hdc, &pfd);
        if (format == 0 || !SetPixelFormat(s->hdc, format, &pfd)) {
            fprintf(stderr, "nui_rhi/OpenGL1: no suitable pixel format\n");
            ReleaseDC(s->hwnd, s->hdc);
            free(s);
            return 0;
        }
    }
    s->rc = wglCreateContext(s->hdc);
    if (!s->rc || !wglMakeCurrent(s->hdc, s->rc)) {
        fprintf(stderr, "nui_rhi/OpenGL1: cannot create the WGL context\n");
        if (s->rc) wglDeleteContext(s->rc);
        ReleaseDC(s->hwnd, s->hdc);
        free(s);
        return 0;
    }
    s->doublebuffer = 1;
    query_caps(s);
    s->swap_interval = (PFN_wglSwapIntervalEXT)(void*)wglGetProcAddress("wglSwapIntervalEXT");
    r->ops = &k_gl1_ops;
    r->state = s;
    return 1;
}

#else // X11

static int has_glx_extension(const char* list, const char* name) {
    size_t n = strlen(name);
    for (const char* p = list; p && (p = strstr(p, name)) != NULL; p += n) {
        if ((p == list || p[-1] == ' ') && (p[n] == ' ' || p[n] == '\0')) return 1;
    }
    return 0;
}

int nui__rhi_gl1_init_window(NuiRhiDevice* r, NuiWindow* win) {
    if (!win || !win->dpy || !win->win || !load_libgl()) return 0;
    Display* dpy = (Display*)win->dpy;
    Window xwin = (Window)win->win;
    int err_base = 0, ev_base = 0;
    if (!glXQueryExtension(dpy, &err_base, &ev_base)) {
        fprintf(stderr, "nui_rhi/OpenGL1: the X server has no GLX extension\n");
        return 0;
    }
    // The window already exists with its visual (the default one), and an
    // X window's visual cannot change: the context must use that visual.
    XWindowAttributes wa;
    if (!XGetWindowAttributes(dpy, xwin, &wa) || !wa.visual) return 0;
    XVisualInfo tmpl;
    memset(&tmpl, 0, sizeof(tmpl));
    tmpl.visualid = XVisualIDFromVisual(wa.visual);
    tmpl.screen = XScreenNumberOfScreen(wa.screen);
    int nvi = 0;
    XVisualInfo* vi = XGetVisualInfo(dpy, VisualIDMask | VisualScreenMask, &tmpl, &nvi);
    if (!vi || nvi < 1) {
        if (vi) XFree(vi);
        return 0;
    }
    int use_gl = 0, rgba = 0, db = 0, depth = 0;
    if (glXGetConfig(dpy, vi, GLX_USE_GL, &use_gl) != 0 || !use_gl ||
        glXGetConfig(dpy, vi, GLX_RGBA, &rgba) != 0 || !rgba) {
        fprintf(stderr, "nui_rhi/OpenGL1: the window's visual (0x%lx) does not support RGBA OpenGL\n",
                (unsigned long)tmpl.visualid);
        XFree(vi);
        return 0;
    }
    glXGetConfig(dpy, vi, GLX_DOUBLEBUFFER, &db);
    glXGetConfig(dpy, vi, GLX_DEPTH_SIZE, &depth);
    if (depth == 0) {
        fprintf(stderr, "nui_rhi/OpenGL1: the window's visual has no depth buffer (depth tests will not work)\n");
    }

    GL1State* s = (GL1State*)calloc(1, sizeof(GL1State));
    if (!s) {
        XFree(vi);
        return 0;
    }
    s->dpy = dpy;
    s->win = xwin;
    s->doublebuffer = db != 0;
    s->ctx = glXCreateContext(dpy, vi, NULL, True);
    if (!s->ctx) s->ctx = glXCreateContext(dpy, vi, NULL, False);   // indirect rendering
    XFree(vi);
    if (!s->ctx || !glXMakeCurrent(dpy, (GLXDrawable)xwin, s->ctx)) {
        fprintf(stderr, "nui_rhi/OpenGL1: cannot create the GLX context\n");
        if (s->ctx) glXDestroyContext(dpy, s->ctx);
        free(s);
        return 0;
    }
    if (!s->doublebuffer) {
        glDrawBuffer(GL_FRONT);
        glReadBuffer(GL_FRONT);
    }
    query_caps(s);
    const char* glx_ext = glXQueryExtensionsString(dpy, tmpl.screen);
    if (has_glx_extension(glx_ext, "GLX_EXT_swap_control")) {
        *(void**)(&s->swap_interval_ext) = glXGetProcAddressARB((const GLubyte*)"glXSwapIntervalEXT");
    }
    if (has_glx_extension(glx_ext, "GLX_MESA_swap_control")) {
        *(void**)(&s->swap_interval_mesa) = glXGetProcAddressARB((const GLubyte*)"glXSwapIntervalMESA");
    }
    if (has_glx_extension(glx_ext, "GLX_SGI_swap_control")) {
        *(void**)(&s->swap_interval_sgi) = glXGetProcAddressARB((const GLubyte*)"glXSwapIntervalSGI");
    }
    r->ops = &k_gl1_ops;
    r->state = s;
    return 1;
}

#endif // _WIN32
#endif // NATIVEGUI_RENDERER_GL1
