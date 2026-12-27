// Automated headless test for the nui_wsi_open_url scheme policy (audit
// LNG-P-09 fix). It checks the pure decision function nui_wsi_open_url_allowed
// and the setter/getter, and that nui_wsi_open_url itself refuses a
// disallowed target. It never asks the OS to open an allowed target (that
// would launch a browser), so no window or external process appears.
#include "nui.h"
#include <stdio.h>

static int checks = 0, failures = 0;
#define CHECK(cond, msg) do { checks++; if (!(cond)) { failures++; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, (msg)); } } while (0)

int main(void) {
    // Default policy must be the safe one.
    CHECK(nui_wsi_get_open_url_policy() == NUI_WSI_OPEN_URL_WEB_ONLY, "default policy is WEB_ONLY");

    // --- Under the default (web-only) policy ---

    // Allowed: safe web schemes, case-insensitive.
    CHECK(nui_wsi_open_url_allowed("http://example.com") == 1, "http allowed");
    CHECK(nui_wsi_open_url_allowed("https://example.com/path?q=1") == 1, "https allowed");
    CHECK(nui_wsi_open_url_allowed("HTTPS://EXAMPLE.COM") == 1, "HTTPS (upper) allowed");
    CHECK(nui_wsi_open_url_allowed("mailto:user@example.com") == 1, "mailto allowed");
    CHECK(nui_wsi_open_url_allowed("tel:+15551234") == 1, "tel allowed");

    // Refused: everything that could run code or open a local/remote file.
    CHECK(nui_wsi_open_url_allowed(NULL) == 0, "NULL refused");
    CHECK(nui_wsi_open_url_allowed("") == 0, "empty refused");
    CHECK(nui_wsi_open_url_allowed("file:///C:/Windows/System32/cmd.exe") == 0, "file:// refused");
    CHECK(nui_wsi_open_url_allowed("\\\\server\\share\\evil.exe") == 0, "UNC path refused");
    CHECK(nui_wsi_open_url_allowed("C:\\Windows\\System32\\cmd.exe") == 0, "drive path refused");
    CHECK(nui_wsi_open_url_allowed("/usr/bin/xterm") == 0, "absolute posix path refused");
    CHECK(nui_wsi_open_url_allowed("./evil.sh") == 0, "relative path refused");
    CHECK(nui_wsi_open_url_allowed("evil.exe") == 0, "bare filename refused");
    CHECK(nui_wsi_open_url_allowed("javascript:alert(1)") == 0, "javascript scheme refused");
    CHECK(nui_wsi_open_url_allowed("vbscript:x") == 0, "vbscript scheme refused");
    CHECK(nui_wsi_open_url_allowed("ftp://host/x") == 0, "ftp scheme refused (not on allowlist)");
    CHECK(nui_wsi_open_url_allowed("-http://x") == 0, "leading '-' refused");
    CHECK(nui_wsi_open_url_allowed("httpx://x") == 0, "scheme prefix of http refused");
    CHECK(nui_wsi_open_url_allowed("mailto") == 0, "scheme without ':' refused");

    // open_url must refuse a disallowed target without launching anything.
    CHECK(nui_wsi_open_url(NULL) == 0, "open_url(NULL) returns 0");
    CHECK(nui_wsi_open_url("") == 0, "open_url(\"\") returns 0");
    CHECK(nui_wsi_open_url("C:\\Windows\\System32\\cmd.exe") == 0, "open_url(cmd.exe) returns 0 (not launched)");
    CHECK(nui_wsi_open_url("file:///etc/passwd") == 0, "open_url(file://) returns 0 (not launched)");

    // --- Opt-in loosening ---
    nui_wsi_set_open_url_policy(NUI_WSI_OPEN_URL_ALLOW_ALL);
    CHECK(nui_wsi_get_open_url_policy() == NUI_WSI_OPEN_URL_ALLOW_ALL, "policy set to ALLOW_ALL");
    CHECK(nui_wsi_open_url_allowed("C:\\Windows\\System32\\cmd.exe") == 1, "ALLOW_ALL permits a local path");
    CHECK(nui_wsi_open_url_allowed("anything-at-all") == 1, "ALLOW_ALL permits an arbitrary string");
    CHECK(nui_wsi_open_url_allowed(NULL) == 0, "ALLOW_ALL still refuses NULL");

    // Restore the safe default.
    nui_wsi_set_open_url_policy(NUI_WSI_OPEN_URL_WEB_ONLY);
    CHECK(nui_wsi_open_url_allowed("file:///x") == 0, "WEB_ONLY restored");

    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
