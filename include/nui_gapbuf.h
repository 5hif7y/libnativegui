#ifndef NUI_GAPBUF_H
#define NUI_GAPBUF_H

/* Gap buffer: a byte array with a movable hole (the gap) at the edit
 * point, so inserting or deleting next to the previous edit costs O(1)
 * amortized and only moving the edit point copies bytes. Positions are
 * byte offsets in the logical text [0, length); the library treats the
 * bytes as opaque (nui_ui_text_area keeps them UTF-8). Not thread-safe. */

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct NuiGapBuf NuiGapBuf;

// capacity: initial size in bytes (grows as needed). NULL if out of memory.
NuiGapBuf* nui_gapbuf_create(size_t capacity);
void   nui_gapbuf_destroy(NuiGapBuf* gb);

size_t nui_gapbuf_length(const NuiGapBuf* gb);
// Byte at pos (0 past the end).
char   nui_gapbuf_at(const NuiGapBuf* gb, size_t pos);
// Copies up to n bytes from pos into out (not NUL-terminated); returns the
// number copied.
size_t nui_gapbuf_copy(const NuiGapBuf* gb, size_t pos, size_t n, char* out);
// The whole text, NUL-terminated; free with nui_wsi_free. NULL if out of memory.
char*  nui_gapbuf_get_text(const NuiGapBuf* gb);

// Edits (pos is clamped to the text). Return 1 on success, 0 if out of
// memory (the buffer is then unchanged).
int    nui_gapbuf_set_text(NuiGapBuf* gb, const char* text, size_t len);
int    nui_gapbuf_insert(NuiGapBuf* gb, size_t pos, const char* s, size_t n);
void   nui_gapbuf_delete(NuiGapBuf* gb, size_t pos, size_t n);
// Changed by every edit (a cheap "is this still the text I measured?").
unsigned nui_gapbuf_version(const NuiGapBuf* gb);

#ifdef __cplusplus
}
#endif

#endif // NUI_GAPBUF_H
