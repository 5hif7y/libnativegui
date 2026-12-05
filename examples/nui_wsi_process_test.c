// Automated checks for child processes (nui_wsi_spawn_process, read, write,
// close) and nui_wsi_search_path, Win32 and Linux/X11. The API starts a
// program found on PATH, without arguments: the child here is cat on POSIX
// (behind a pseudo terminal) and cmd.exe on Win32 (pipes, no console window).
// No window, no display.
//
// Build (Developer prompt, repo root, after building the library):
//   cl /nologo /MD /Iinclude examples\nui_wsi_process_test.c build\nativegui.lib user32.lib gdi32.lib comdlg32.lib shell32.lib /Fe:build\nui_wsi_process_test.exe
// Linux (X11):
//   cc -Iinclude examples/nui_wsi_process_test.c build/libnativegui.a -lX11 -lutil -lm -o build/nui_wsi_process_test
#ifdef _WIN32
#include <windows.h>
#else
#include <errno.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nui.h"

static int fails = 0, checks = 0;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

#ifdef _WIN32
#define PROG "cmd"
static int is_absolute(const char* p) { return p && ((p[0] && p[1] == ':') || (p[0] == '\\' && p[1] == '\\')); }
static void sleep_ms(int ms) { Sleep((DWORD)ms); }
#else
#define PROG "cat"
static int is_absolute(const char* p) { return p && p[0] == '/'; }
static void sleep_ms(int ms) {
    struct timespec ts = { ms / 1000, (ms % 1000) * 1000000L };
    nanosleep(&ts, NULL);
}
#endif

static int count(const char* s, const char* sub) {
    int n = 0;
    for (const char* p = strstr(s, sub); p; p = strstr(p + 1, sub)) n++;
    return n;
}

// Reads what the child prints until 'want' appears 'times' times (want NULL:
// until the end), or timeout_ms passes. *eof = 1 once read reported the end.
static int read_until(NuiProcess* p, const char* want, int times, int timeout_ms, int* eof) {
    static char acc[16384];
    int len = 0;
    acc[0] = '\0';
    *eof = 0;
    for (int waited = 0; waited < timeout_ms;) {
        int n = nui_wsi_read_process(p, acc + len, (int)sizeof(acc) - 1 - len);
        if (n < 0) { *eof = 1; break; }
        if (n == 0) { sleep_ms(10); waited += 10; continue; }
        len += n;
        acc[len] = '\0';
        if (want && count(acc, want) >= times) return 1;
        if (len > (int)sizeof(acc) / 2) {   // keep the tail
            memmove(acc, acc + len - 256, 257);
            len = 256;
        }
    }
    return want ? count(acc, want) >= times : *eof;
}

int main(void) {
    // search_path
    char* path = nui_wsi_search_path(PROG);
    CHECK(is_absolute(path), "search_path(%s): %s", PROG, path ? path : "(null)");
    nui_wsi_free(path);
    CHECK(nui_wsi_search_path("nui-no-such-program-xyz") == NULL, "search_path: unknown program -> NULL");
    CHECK(nui_wsi_search_path(NULL) == NULL && nui_wsi_search_path("") == NULL, "search_path: NULL and \"\" -> NULL");
    char longname[700];
    memset(longname, 'a', sizeof(longname) - 1);
    longname[sizeof(longname) - 1] = '\0';
    CHECK(nui_wsi_search_path(longname) == NULL, "search_path: 699-character name -> NULL");
#ifndef _WIN32
    path = nui_wsi_search_path("/bin/sh");
    CHECK(path && strcmp(path, "/bin/sh") == 0, "search_path: a path with '/' is checked as it is");
    nui_wsi_free(path);
#endif

    // spawn, write, read, end of output, close
    CHECK(nui_wsi_spawn_process("nui-no-such-program-xyz") == NULL, "spawn: unknown program -> NULL");
    CHECK(nui_wsi_spawn_process(NULL) == NULL, "spawn(NULL) -> NULL");
    NuiProcess* p = nui_wsi_spawn_process(PROG);
    CHECK(p != NULL, "spawn %s", PROG);
    if (p) {
        char tmp[8];
        CHECK(nui_wsi_read_process(p, tmp, 0) == 0 && nui_wsi_read_process(p, tmp, -5) == 0, "read with max_len <= 0 reads nothing");
        CHECK(nui_wsi_write_process(p, "x", 0) == 0 && nui_wsi_write_process(p, "x", -1) == 0, "write with len <= 0 writes nothing");
        // The line comes back twice: the terminal's echo and cat's output on
        // POSIX, the echoed command and its output from cmd.exe.
#ifdef _WIN32
        const char* line = "echo nui_ping_42\r\n";
        const char* bye = "exit\r\n";
#else
        const char* line = "nui_ping_42\n";
        const char* bye = "\x04";   // Ctrl-D at the start of a line: cat sees the end of its input
#endif
        int eof = 0;
        CHECK(nui_wsi_write_process(p, line, (int)strlen(line)) == (int)strlen(line), "write a line");
        CHECK(read_until(p, "nui_ping_42", 2, 5000, &eof), "the child answered");
        CHECK(nui_wsi_write_process(p, bye, (int)strlen(bye)) == (int)strlen(bye), "write the end");
        read_until(p, NULL, 0, 5000, &eof);
        CHECK(eof, "read returns -1 once the child has exited");
        nui_wsi_close_process(p);
    }
    char buf[4];
    CHECK(nui_wsi_read_process(NULL, buf, 4) == -1 && nui_wsi_write_process(NULL, "x", 1) == -1, "NULL process -> -1");
    nui_wsi_close_process(NULL);

#ifndef _WIN32
    // close_process ends a running child and reaps it: no zombie left behind.
    p = nui_wsi_spawn_process(PROG);
    CHECK(p != NULL, "spawn %s again", PROG);
    if (p) {
        nui_wsi_close_process(p);
        sleep_ms(100);
        int status = 0;
        pid_t z = waitpid(-1, &status, WNOHANG);
        CHECK(z == -1 && errno == ECHILD, "close_process reaped the child (waitpid(-1) = %d)", (int)z);
    }
#endif

    printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
