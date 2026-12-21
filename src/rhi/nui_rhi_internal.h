#ifndef NUI_RHI_INTERNAL_H
#define NUI_RHI_INTERNAL_H

// Private to the nui_rhi module: objects shared by the core
// (nui_rhi_core.c) and the backends. Buffers, pipelines and command
// buffers are backend-independent (CPU memory); textures keep their pixels
// on the CPU and the backend may mirror them (backend_handle).

#include "nui_rhi.h"

typedef struct NuiRhiBackendOps NuiRhiBackendOps;

struct NuiRhiBuffer {
    NuiRhiBufferType type;
    unsigned char* data;
    size_t size;
    size_t capacity;
    uint64_t generation;
    uintptr_t backend_handle;  // optional backend-owned GPU cache (e.g. Vulkan static buffer)
};

struct NuiRhiTexture {
    int width, height;
    unsigned flags;
    uint32_t* pixels;          // 0xAARRGGBB, rows top-down
    uintptr_t backend_handle;  // e.g. the OpenGL texture name
    float backend_su, backend_sv; // UV scale (OpenGL power-of-two padding)
};

struct NuiRhiPipeline {
    NuiRhiPipelineDesc desc;
};

typedef enum {
    NUI__RHI_CMD_BEGIN_PASS,
    NUI__RHI_CMD_END_PASS,
    NUI__RHI_CMD_CLEAR,
    NUI__RHI_CMD_BIND_PIPELINE,
    NUI__RHI_CMD_BIND_VERTEX_BUFFER,
    NUI__RHI_CMD_BIND_INDEX_BUFFER,
    NUI__RHI_CMD_BIND_TEXTURE,
    NUI__RHI_CMD_PUSH_CONSTANTS,
    NUI__RHI_CMD_SET_SCISSOR,
    NUI__RHI_CMD_RESET_SCISSOR,
    NUI__RHI_CMD_DRAW,
    NUI__RHI_CMD_DRAW_INDEXED
} NuiRhiCmdType;

typedef struct {
    NuiRhiCmdType type;
    union {
        struct { unsigned flags; NuiRhiColor color; } clear;   // BEGIN_PASS, CLEAR
        const NuiRhiPipeline* pipeline;
        const NuiRhiBuffer* buffer;
        const NuiRhiTexture* texture;
        struct { uint32_t size; float data[20]; } push;   // NuiRhiPushConstants
        struct { int x, y, w, h; } scissor;
        struct { uint32_t count, first; } draw;
    } u;
} NuiRhiCmd;

struct NuiRhiCmdBuffer {
    NuiRhiDevice* owner;
    NuiRhiCmd* cmds;
    int count;
    int capacity;
};

struct NuiRhiBackendOps {
    const char* name;
    void (*destroy)(NuiRhiDevice* r);
    void (*get_size)(NuiRhiDevice* r, int* w, int* h);
    int  (*resize)(NuiRhiDevice* r, int w, int h);              // offscreen only (may be NULL)
    int  (*texture_created)(NuiRhiDevice* r, NuiRhiTexture* t); // may be NULL
    void (*texture_destroyed)(NuiRhiDevice* r, NuiRhiTexture* t);
    void (*submit)(NuiRhiDevice* r, const NuiRhiCmdBuffer* cmd);
    void (*present)(NuiRhiDevice* r);
    int  (*read_pixels)(NuiRhiDevice* r, uint32_t* dst);
    void (*set_vsync)(NuiRhiDevice* r, int on);                  // may be NULL
    // The rectangle of t->pixels changed (nui_rhi_update_texture); mirror
    // it. NULL: the backend reads t->pixels directly.
    int  (*texture_updated)(NuiRhiDevice* r, NuiRhiTexture* t, int x, int y, int w, int h);
    void (*buffer_destroyed)(NuiRhiDevice* r, NuiRhiBuffer* b); // may be NULL
};

struct NuiRhiDevice {
    const NuiRhiBackendOps* ops;
    NuiRhiBackend backend;
    NuiWindow* window;     // NULL for offscreen targets
    void* state;           // backend state
    void* r2d;             // 2D layer state (nui_rhi_2d.c), created lazily
};

// Floats per vertex and attribute offsets (-1 = absent) of a layout.
static inline int nui__rhi_layout_floats(NuiRhiVertexLayout l) {
    switch (l) {
        case NUI_RHI_VERTEX_LAYOUT_POS_UV: return 5;
        case NUI_RHI_VERTEX_LAYOUT_POS_COLOR: return 7;
        case NUI_RHI_VERTEX_LAYOUT_POS_UV_COLOR: return 9;
        default: return 3;
    }
}
static inline int nui__rhi_layout_uv(NuiRhiVertexLayout l) {
    return (l == NUI_RHI_VERTEX_LAYOUT_POS_UV || l == NUI_RHI_VERTEX_LAYOUT_POS_UV_COLOR) ? 3 : -1;
}
static inline int nui__rhi_layout_color(NuiRhiVertexLayout l) {
    return l == NUI_RHI_VERTEX_LAYOUT_POS_COLOR ? 3 : l == NUI_RHI_VERTEX_LAYOUT_POS_UV_COLOR ? 5 : -1;
}

// Validates a draw against the bound buffers: 1 if every vertex it reads
// exists (indices are checked one by one).
int nui__rhi_draw_in_range(const NuiRhiBuffer* vb, const NuiRhiBuffer* ib, int floats_per_vertex,
                           int indexed, uint32_t count, uint32_t first);

// Backend constructors (nui_rhi_software.c, nui_rhi_gl1.c,
// nui_rhi_vulkan.c). They fill r->ops and r->state and return 0 on failure.
int nui__rhi_software_init_window(NuiRhiDevice* r, NuiWindow* win);
int nui__rhi_software_init_offscreen(NuiRhiDevice* r, int w, int h);
#ifdef NATIVEGUI_RENDERER_GL1
int nui__rhi_gl1_init_window(NuiRhiDevice* r, NuiWindow* win);
#endif
#ifdef NATIVEGUI_RENDERER_VULKAN
int nui__rhi_vulkan_init_window(NuiRhiDevice* r, NuiWindow* win);
int nui__rhi_vulkan_init_offscreen(NuiRhiDevice* r, int w, int h);
#endif

// 2D layer teardown, called by nui_rhi_destroy_device.
void nui__rhi2d_destroy(NuiRhiDevice* r);

// nui_rhi_create_text_texture draws the text this many pixels from the left
// edge (room for glyphs that overhang their advance).
#define NUI__RHI_TEXT_PAD 2

#endif // NUI_RHI_INTERNAL_H
