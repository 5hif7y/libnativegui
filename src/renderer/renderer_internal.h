#ifndef RENDERER_INTERNAL_H
#define RENDERER_INTERNAL_H

// Private to the IRenderer module: objects shared by the core
// (renderer_core.c) and the backends. Buffers, pipelines and command
// buffers are backend-independent (CPU memory); textures keep their pixels
// on the CPU and the backend may mirror them (backend_handle).

#include "IRenderer.h"

typedef struct IRendererOps IRendererOps;

struct IRenderBuffer {
    GW_BufferType type;
    unsigned char* data;
    size_t size;
    size_t capacity;
};

struct IRenderTexture {
    int width, height;
    unsigned flags;
    uint32_t* pixels;          // 0xAARRGGBB, rows top-down
    uintptr_t backend_handle;  // e.g. the OpenGL texture name
    float backend_su, backend_sv; // UV scale (OpenGL power-of-two padding)
};

struct IRenderPipeline {
    IRenderPipelineDesc desc;
};

typedef enum {
    IRCMD_BEGIN_PASS,
    IRCMD_END_PASS,
    IRCMD_CLEAR,
    IRCMD_BIND_PIPELINE,
    IRCMD_BIND_VERTEX_BUFFER,
    IRCMD_BIND_INDEX_BUFFER,
    IRCMD_BIND_TEXTURE,
    IRCMD_PUSH_CONSTANTS,
    IRCMD_SET_SCISSOR,
    IRCMD_RESET_SCISSOR,
    IRCMD_DRAW,
    IRCMD_DRAW_INDEXED
} IRCommandType;

typedef struct {
    IRCommandType type;
    union {
        struct { unsigned flags; RColor color; } clear;   // BEGIN_PASS, CLEAR
        const IRenderPipeline* pipeline;
        const IRenderBuffer* buffer;
        const IRenderTexture* texture;
        struct { uint32_t size; float data[20]; } push;   // IRenderPushConstants
        struct { int x, y, w, h; } scissor;
        struct { uint32_t count, first; } draw;
    } u;
} IRCommand;

struct IRenderCommandBuffer {
    IRenderer* owner;
    IRCommand* cmds;
    int count;
    int capacity;
};

struct IRendererOps {
    const char* name;
    void (*destroy)(IRenderer* r);
    void (*get_size)(IRenderer* r, int* w, int* h);
    int  (*resize)(IRenderer* r, int w, int h);              // offscreen only (may be NULL)
    int  (*texture_created)(IRenderer* r, IRenderTexture* t); // may be NULL
    void (*texture_destroyed)(IRenderer* r, IRenderTexture* t);
    void (*submit)(IRenderer* r, const IRenderCommandBuffer* cmd);
    void (*present)(IRenderer* r);
    int  (*read_pixels)(IRenderer* r, uint32_t* dst);
    void (*set_vsync)(IRenderer* r, int on);                  // may be NULL
};

struct IRenderer {
    const IRendererOps* ops;
    GW_RendererBackend backend;
    GW_Window* window;     // NULL for offscreen targets
    void* state;           // backend state
    void* r2d;             // 2D layer state (renderer_2d.c), created lazily
};

// Floats per vertex and attribute offsets (-1 = absent) of a layout.
static inline int ir_layout_floats(GW_VertexLayout l) {
    switch (l) {
        case GW_VERTEX_LAYOUT_POS_UV: return 5;
        case GW_VERTEX_LAYOUT_POS_COLOR: return 7;
        case GW_VERTEX_LAYOUT_POS_UV_COLOR: return 9;
        default: return 3;
    }
}
static inline int ir_layout_uv(GW_VertexLayout l) {
    return (l == GW_VERTEX_LAYOUT_POS_UV || l == GW_VERTEX_LAYOUT_POS_UV_COLOR) ? 3 : -1;
}
static inline int ir_layout_color(GW_VertexLayout l) {
    return l == GW_VERTEX_LAYOUT_POS_COLOR ? 3 : l == GW_VERTEX_LAYOUT_POS_UV_COLOR ? 5 : -1;
}

// Validates a draw against the bound buffers: 1 if every vertex it reads
// exists (indices are checked one by one).
int ir_draw_in_range(const IRenderBuffer* vb, const IRenderBuffer* ib, int floats_per_vertex,
                     int indexed, uint32_t count, uint32_t first);

// Backend constructors (renderer_software.c, renderer_gl1.c). They fill
// r->ops and r->state and return 0 on failure.
int ir_software_init_window(IRenderer* r, GW_Window* win);
int ir_software_init_offscreen(IRenderer* r, int w, int h);
#ifdef NATIVEGUI_RENDERER_GL1
int ir_gl1_init_window(IRenderer* r, GW_Window* win);
#endif

// 2D layer teardown, called by GW_DestroyRenderer.
void ir_2d_destroy(IRenderer* r);

// Renderer_CreateTextTexture draws the text this many pixels from the left
// edge (room for glyphs that overhang their advance).
#define IR_TEXT_PAD 2

#endif // RENDERER_INTERNAL_H
