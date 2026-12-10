// Automated headless test for nui_wsi_get_config_dir (feat/wsi-dir-dialog-and-os-helpers).
#include "nui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks = 0, failures = 0;
#define CHECK(cond, msg) do { checks++; if (!(cond)) { failures++; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, (msg)); } } while (0)

int main(void) {
    char* base = nui_wsi_get_config_dir(NULL);
    CHECK(base != NULL && base[0] != '\0', "base config dir is non-empty");

    char* app = nui_wsi_get_config_dir("lukestackwalker");
    CHECK(app != NULL && strstr(app, "lukestackwalker") != NULL, "app config dir includes app name");
    if (base && app) {
        CHECK(strncmp(app, base, strlen(base)) == 0, "app config dir starts with base config dir");
    }

    nui_wsi_free(base);
    nui_wsi_free(app);
    CHECK(nui_wsi_open_url(NULL) == 0, "open_url(NULL) returns 0");
    CHECK(nui_wsi_open_url("") == 0, "open_url(\"\") returns 0");

    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
