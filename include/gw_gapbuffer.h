#ifndef GW_GAPBUFFER_H
#define GW_GAPBUFFER_H

/* Gap buffer: a byte array with a movable hole (the gap) at the edit
 * point, so inserting or deleting next to the previous edit costs O(1)
 * amortized and only moving the edit point copies bytes. Positions are
 * byte offsets in the logical text [0, length); the library treats the
 * bytes as opaque (GWUI_TextArea keeps them UTF-8). Not thread-safe. */

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct GW_GapBuffer GW_GapBuffer;

// capacity: initial size in bytes (grows as needed). NULL if out of memory.
GW_GapBuffer* GW_CreateGapBuffer(size_t capacity);
void   GW_FreeGapBuffer(GW_GapBuffer* gb);

size_t GW_GapBufferLength(const GW_GapBuffer* gb);
// Byte at pos (0 past the end).
char   GW_GapBufferAt(const GW_GapBuffer* gb, size_t pos);
// Copies up to n bytes from pos into out (not NUL-terminated); returns the
// number copied.
size_t GW_GapBufferCopy(const GW_GapBuffer* gb, size_t pos, size_t n, char* out);
// The whole text, NUL-terminated; free with GW_Free. NULL if out of memory.
char*  GW_GapBufferGetText(const GW_GapBuffer* gb);

// Edits (pos is clamped to the text). Return 1 on success, 0 if out of
// memory (the buffer is then unchanged).
int    GW_GapBufferSetText(GW_GapBuffer* gb, const char* text, size_t len);
int    GW_GapBufferInsert(GW_GapBuffer* gb, size_t pos, const char* s, size_t n);
void   GW_GapBufferDelete(GW_GapBuffer* gb, size_t pos, size_t n);
// Changed by every edit (a cheap "is this still the text I measured?").
unsigned GW_GapBufferVersion(const GW_GapBuffer* gb);

#ifdef __cplusplus
}
#endif

#endif // GW_GAPBUFFER_H
