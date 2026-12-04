// Gap buffer (include/gw_gapbuffer.h). Ported from native-notes'
// gap_buffer.c (an FTIRdex fork) and generalized: position-based edits of
// whole strings, the gap moved with one memmove instead of byte by byte,
// forward deletion, and allocation failures leave the buffer unchanged.
//
// Layout: [0, gap_start) text before the gap, [gap_start, gap_end) the gap,
// [gap_end, size) text after it.
#include "gw_gapbuffer.h"
#include <stdlib.h>
#include <string.h>

struct GW_GapBuffer {
    char* buf;
    size_t size;
    size_t gap_start;
    size_t gap_end;
    unsigned version;
};

GW_GapBuffer* GW_CreateGapBuffer(size_t capacity) {
    if (capacity < 16) capacity = 16;
    GW_GapBuffer* gb = (GW_GapBuffer*)calloc(1, sizeof(GW_GapBuffer));
    if (!gb) return NULL;
    gb->buf = (char*)malloc(capacity);
    if (!gb->buf) { free(gb); return NULL; }
    gb->size = capacity;
    gb->gap_end = capacity;
    return gb;
}

void GW_FreeGapBuffer(GW_GapBuffer* gb) {
    if (!gb) return;
    free(gb->buf);
    free(gb);
}

size_t GW_GapBufferLength(const GW_GapBuffer* gb) {
    return gb ? gb->size - (gb->gap_end - gb->gap_start) : 0;
}

unsigned GW_GapBufferVersion(const GW_GapBuffer* gb) { return gb ? gb->version : 0; }

char GW_GapBufferAt(const GW_GapBuffer* gb, size_t pos) {
    if (!gb || pos >= GW_GapBufferLength(gb)) return 0;
    return pos < gb->gap_start ? gb->buf[pos] : gb->buf[pos + (gb->gap_end - gb->gap_start)];
}

size_t GW_GapBufferCopy(const GW_GapBuffer* gb, size_t pos, size_t n, char* out) {
    size_t len = GW_GapBufferLength(gb);
    if (!gb || !out || pos >= len) return 0;
    if (n > len - pos) n = len - pos;
    size_t done = 0;
    if (pos < gb->gap_start) { // part before the gap
        size_t k = gb->gap_start - pos;
        if (k > n) k = n;
        memcpy(out, gb->buf + pos, k);
        done = k;
    }
    if (done < n) { // part after the gap
        size_t from = pos + done + (gb->gap_end - gb->gap_start);
        memcpy(out + done, gb->buf + from, n - done);
    }
    return n;
}

char* GW_GapBufferGetText(const GW_GapBuffer* gb) {
    size_t len = GW_GapBufferLength(gb);
    char* s = (char*)malloc(len + 1);
    if (!s) return NULL;
    GW_GapBufferCopy(gb, 0, len, s);
    s[len] = 0;
    return s;
}

// Moves the gap so it starts at pos (pos <= length).
static void move_gap(GW_GapBuffer* gb, size_t pos) {
    if (pos < gb->gap_start) {
        size_t n = gb->gap_start - pos;
        memmove(gb->buf + gb->gap_end - n, gb->buf + pos, n);
        gb->gap_start -= n;
        gb->gap_end -= n;
    } else if (pos > gb->gap_start) {
        size_t n = pos - gb->gap_start;
        memmove(gb->buf + gb->gap_start, gb->buf + gb->gap_end, n);
        gb->gap_start += n;
        gb->gap_end += n;
    }
}

// Makes the gap at least `needed` bytes (doubling the buffer).
static int reserve(GW_GapBuffer* gb, size_t needed) {
    size_t gap = gb->gap_end - gb->gap_start;
    if (gap >= needed) return 1;
    size_t len = gb->size - gap;
    size_t new_size = gb->size * 2;
    if (new_size < len + needed + 64) new_size = len + needed + 64;
    char* nb = (char*)malloc(new_size);
    if (!nb) return 0;
    size_t after = gb->size - gb->gap_end;
    memcpy(nb, gb->buf, gb->gap_start);
    memcpy(nb + new_size - after, gb->buf + gb->gap_end, after);
    free(gb->buf);
    gb->buf = nb;
    gb->gap_end = new_size - after;
    gb->size = new_size;
    return 1;
}

int GW_GapBufferSetText(GW_GapBuffer* gb, const char* text, size_t len) {
    if (!gb) return 0;
    if (!text) len = 0;
    // Empty the buffer (all gap), then grow it if needed.
    size_t old_start = gb->gap_start, old_end = gb->gap_end;
    gb->gap_start = 0;
    gb->gap_end = gb->size;
    if (!reserve(gb, len)) { gb->gap_start = old_start; gb->gap_end = old_end; return 0; }
    if (len) memcpy(gb->buf, text, len);
    gb->gap_start = len;
    gb->version++;
    return 1;
}

int GW_GapBufferInsert(GW_GapBuffer* gb, size_t pos, const char* s, size_t n) {
    if (!gb) return 0;
    if (!s || n == 0) return 1;
    size_t len = GW_GapBufferLength(gb);
    if (pos > len) pos = len;
    if (!reserve(gb, n)) return 0;
    move_gap(gb, pos);
    memcpy(gb->buf + gb->gap_start, s, n);
    gb->gap_start += n;
    gb->version++;
    return 1;
}

void GW_GapBufferDelete(GW_GapBuffer* gb, size_t pos, size_t n) {
    if (!gb) return;
    size_t len = GW_GapBufferLength(gb);
    if (pos >= len || n == 0) return;
    if (n > len - pos) n = len - pos;
    move_gap(gb, pos);
    gb->gap_end += n; // the deleted bytes join the gap
    gb->version++;
}
