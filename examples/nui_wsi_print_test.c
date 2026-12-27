// Automated checks for native printing (feat/print): nui_wsi_print_begin_device,
// nui_wsi_print_run and nui_wsi_print_cancel. The caller renders each page to
// an ARGB buffer and the library sends it to a printer through a GDI print DC.
//
// The test prints to "Microsoft Print to PDF" with the output redirected to a
// file (DOCINFO.lpszOutput), so it runs with no dialog and no window on
// screen: a real end-to-end print whose result is a PDF we can open and check.
// It SKIPs where that printer is not installed (and everywhere off Win32,
// where printing is not implemented yet). NULL arguments must be safe.
//
// Build: CMake (NATIVEGUI_BUILD_EXAMPLES), or
//   cl /nologo /Iinclude examples\nui_wsi_print_test.c build\nativegui.lib user32.lib gdi32.lib comdlg32.lib shell32.lib /Fe:build\nui_wsi_print_test.exe
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nui.h"

#ifdef _WIN32
#include <windows.h>
#endif

static int fails = 0, checks = 0;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

// Page source: fills each requested page with a white background and a few
// colored shapes so the PDF has real content. Two pages, then stop.
typedef struct {
    int w, h;       // page image size in pixels
    int pages;      // number of pages to yield
    int calls;      // how many times the callback was invoked
    uint32_t* buf;  // reused ARGB scratch buffer
} PageState;

static int page_cb(int index, NuiPrintPage* page, void* user) {
    PageState* st = (PageState*)user;
    st->calls++;
    if (index >= st->pages) return 0;   // document finished
    int w = st->w, h = st->h;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            uint32_t c = 0xFFFFFFFF;                 // white paper
            if (x < w / 2) c = 0xFF3366CC;           // left half: blue block
            if (x == y || (w - 1 - x) == y) c = 0xFF000000; // diagonals
            if (index == 1 && y < h / 4) c = 0xFFCC3333; // page 2 marker band
            st->buf[y * w + x] = c;
        }
    }
    page->pixels = st->buf;
    page->width = w;
    page->height = h;
    return 1;
}

static int make_temp_pdf_path(char* out, int cap, const char* name) {
#ifdef _WIN32
    char tmp[MAX_PATH];
    DWORD n = GetTempPathA(MAX_PATH, tmp);
    if (n == 0 || n > MAX_PATH) { snprintf(out, cap, "%s.pdf", name); return 1; }
    snprintf(out, cap, "%s%s.pdf", tmp, name);
    return 1;
#else
    snprintf(out, cap, "/tmp/%s.pdf", name);
    return 1;
#endif
}

int main(void) {
    // NULL arguments must not crash and must report failure.
    CHECK(nui_wsi_print_begin_dialog(NULL, NULL) == 0, "begin_dialog(NULL) is 0");
    CHECK(nui_wsi_print_begin_device("x", NULL) == 0, "begin_device(,NULL) is 0");
    CHECK(nui_wsi_print_run(NULL, "x", NULL, page_cb, NULL) == 0, "run(NULL) is 0");
    nui_wsi_print_cancel(NULL);   // must be safe

    NuiPrintJob job;
    if (!nui_wsi_print_begin_device("Microsoft Print to PDF", &job)) {
        printf("SKIP: 'Microsoft Print to PDF' not available (printing not testable here)\n");
        printf("%d checks, %d failures\n", checks, fails);
        return fails ? 1 : 0;
    }

    CHECK(job.ok == 1, "device opened");
    CHECK(job.dpi_x > 0 && job.dpi_y > 0, "resolution %dx%d dpi", job.dpi_x, job.dpi_y);
    CHECK(job.printable_px_w > 0 && job.printable_px_h > 0,
          "printable area %dx%d px", job.printable_px_w, job.printable_px_h);
    CHECK(job.page_px_w >= job.printable_px_w && job.page_px_h >= job.printable_px_h,
          "page %dx%d >= printable %dx%d",
          job.page_px_w, job.page_px_h, job.printable_px_w, job.printable_px_h);

    char outpath[1024] = {0};
    make_temp_pdf_path(outpath, (int)sizeof(outpath), "nui_wsi_print_test_out");
    remove(outpath);   // start clean

    PageState st = {0};
    st.w = 200; st.h = 260; st.pages = 2;
    st.buf = (uint32_t*)malloc((size_t)st.w * st.h * sizeof(uint32_t));
    CHECK(st.buf != NULL, "scratch buffer");

    int ran = nui_wsi_print_run(&job, "diagram editor print test", outpath, page_cb, &st);
    CHECK(ran == 1, "print_run succeeded");
    CHECK(st.calls >= 3, "callback asked for 2 pages then stop (%d calls)", st.calls);
    CHECK(job.ok == 0, "job released after run");

    // The job is already released; a second cancel must be a safe no-op.
    nui_wsi_print_cancel(&job);

    FILE* f = fopen(outpath, "rb");
    CHECK(f != NULL, "output file created: %s", outpath);
    if (f) {
        char hdr[4] = {0};
        size_t got = fread(hdr, 1, 4, f);
        fseek(f, 0, SEEK_END);
        long sz = ftell(f);
        fclose(f);
        CHECK(got == 4 && memcmp(hdr, "%PDF", 4) == 0, "output begins with %%PDF");
        CHECK(sz > 400, "output is a non-trivial PDF (%ld bytes)", sz);
        remove(outpath);
    }

    free(st.buf);
    printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
