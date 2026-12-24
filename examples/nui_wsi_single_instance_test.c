// Automated checks for single instance (feat/single-instance):
// nui_wsi_claim_instance, nui_wsi_register_instance_window and
// nui_wsi_send_to_instance. Within one process the second claim of the same
// id must fail, and a message sent to the registered (hidden) window must
// arrive as NUI_EVT_TYPE_INSTANCE_MESSAGE with its text; then the same from
// other processes (this program run again). Skips without a display.
//
// Build: CMake (NATIVEGUI_BUILD_EXAMPLES), or
//   cl /nologo /Iinclude examples\nui_wsi_single_instance_test.c build\nativegui.lib user32.lib gdi32.lib comdlg32.lib shell32.lib /Fe:build\nui_wsi_single_instance_test.exe
#include <stdio.h>
#include <string.h>
#include "nui.h"
#ifdef _WIN32
#include <process.h>
#else
#include <sys/wait.h>
#include <unistd.h>
#endif

// Runs this program again as a later instance that sends text; its exit code.
static int spawn_sender(const char* self, const char* id, const char* text, intptr_t* pid) {
#ifdef _WIN32
    char arg[256];
    snprintf(arg, sizeof(arg), "\"%s\"", text);
    *pid = _spawnl(_P_NOWAIT, self, "sender", "--send", id, arg, (char*)NULL);
#else
    *pid = fork();
    if (*pid == 0) { execl(self, "sender", "--send", id, text, (char*)NULL); _exit(9); }
#endif
    return *pid > 0;
}
static int sender_result(intptr_t pid) {
    int st = -1;
#ifdef _WIN32
    if (_cwait(&st, pid, 0) < 0) return -1;
    return st;
#else
    if (waitpid((pid_t)pid, &st, 0) < 0 || !WIFEXITED(st)) return -1;
    return WEXITSTATUS(st);
#endif
}

static int fails = 0, checks = 0;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

// Polls until an instance message arrives (or ~1 s passes).
static char* next_message(int* length) {
    for (int i = 0; i < 100; i++) {
        NuiEvent ev;
        while (nui_evt_poll(&ev)) {
            if (ev.type == NUI_EVT_TYPE_INSTANCE_MESSAGE) {
                *length = ev.instance.length;
                return ev.instance.text;
            }
        }
        nui_evt_wait_timeout(&ev, 10);
        if (ev.type == NUI_EVT_TYPE_INSTANCE_MESSAGE) {
            *length = ev.instance.length;
            return ev.instance.text;
        }
    }
    return NULL;
}

int main(int argc, char** argv) {
    if (argc == 4 && strcmp(argv[1], "--send") == 0) { // the later instance
        if (nui_wsi_claim_instance(argv[2]) != 0) return 2;
        return nui_wsi_send_to_instance(argv[2], argv[3], 3000) == 1 ? 0 : 3;
    }
    const char* id = "nui.single-instance_test";
    int first = nui_wsi_claim_instance(id);
    if (first < 0) { printf("SKIP: single instance not supported here\n"); return 0; }
    CHECK(first == 1, "first claim: %d", first);
    CHECK(nui_wsi_claim_instance(id) == 0, "second claim of the same id must fail");
    CHECK(nui_wsi_claim_instance("bad id/with spaces") == -1, "invalid id");

    // Nothing registered yet: nobody to deliver to.
    CHECK(nui_wsi_send_to_instance("nui.nobody-here", "x", 100) == 0, "send without a window");

    NuiWindow* win = nui_wsi_create_window("single instance test", 200, 100);
    CHECK(win != NULL, "window");
    if (!win) { printf("%d checks, %d failures\n", checks, fails); return 1; }
    CHECK(nui_wsi_register_instance_window(win, id) == 1, "register");

    const char* text = "C:/docs/ejemplo con espacios/\xC3\xB1" "and\xC3\xBA" ".txt"; // UTF-8
    CHECK(nui_wsi_send_to_instance(id, text, 1000) == 1, "send");
    int len = -1;
    char* got = next_message(&len);
    CHECK(got != NULL, "message event");
    if (got) {
        CHECK(len == (int)strlen(text), "length %d", len);
        CHECK(strcmp(got, text) == 0, "text '%s'", got);
        nui_wsi_free(got);
    }

    // An empty message (just "come to the front") is delivered too.
    CHECK(nui_wsi_send_to_instance(id, NULL, 1000) == 1, "send empty");
    got = next_message(&len);
    CHECK(got != NULL && len == 0 && got[0] == 0, "empty message");
    if (got) nui_wsi_free(got);

    // From another process: it must see the claim, deliver and be answered.
    intptr_t pid = 0;
    CHECK(spawn_sender(argv[0], id, "from another process", &pid), "spawn");
    got = next_message(&len);
    CHECK(got != NULL && strcmp(got, "from another process") == 0, "message of another process");
    if (got) nui_wsi_free(got);
    CHECK((len = sender_result(pid)) == 0, "sender: %d", len);
    // Nobody reads its messages: the sender must give up, and leave nothing.
    pid = 0;
    if (nui_wsi_register_instance_window(win, id) && spawn_sender(argv[0], id, "unread", &pid)) {
        int r = sender_result(pid);
        CHECK(r == 3, "a sender without an answer: %d", r);
    }
    nui_wsi_destroy_window(win);
    CHECK(nui_wsi_send_to_instance(id, "late", 200) == 0, "send after the window is gone");

    printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
