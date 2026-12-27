// Shared, platform-independent policy for nui_wsi_open_url.
//
// nui_wsi_open_url hands a string to the OS default handler (ShellExecuteW on
// Win32, xdg-open on POSIX), which will happily run an executable, open a
// local file, follow a UNC path or dispatch an arbitrary URL scheme. Opening
// an untrusted string there is therefore a code-execution risk (see audit
// finding LNG-P-09). This file keeps the decision about what may be opened in
// one place, used by both backends, so the default is safe and the loosening
// knob lives in exactly one spot.

#include "nui_wsi.h"
#include <stddef.h>

static NuiOpenUrlPolicy g_open_url_policy = NUI_WSI_OPEN_URL_WEB_ONLY;

void nui_wsi_set_open_url_policy(NuiOpenUrlPolicy policy) {
    g_open_url_policy = policy;
}

NuiOpenUrlPolicy nui_wsi_get_open_url_policy(void) {
    return g_open_url_policy;
}

static char ascii_lower(char c) {
    return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
}

// A URI scheme per RFC 3986: ALPHA *( ALPHA / DIGIT / "+" / "-" / "." ) ":".
// Returns the scheme length (characters before ':'), or 0 if the string does
// not begin with a valid scheme followed by ':'. A bare Windows drive path
// such as "C:\\x" yields length 1 ("C"), which is not in the allowlist below.
static size_t scheme_length(const char* s) {
    if (!(((s[0] >= 'a') && (s[0] <= 'z')) || ((s[0] >= 'A') && (s[0] <= 'Z')))) {
        return 0;
    }
    size_t i = 1;
    for (;;) {
        char c = s[i];
        if (c == ':') return i;
        int ok = ((c >= 'a') && (c <= 'z')) || ((c >= 'A') && (c <= 'Z')) ||
                 ((c >= '0') && (c <= '9')) || (c == '+') || (c == '-') || (c == '.');
        if (!ok) return 0;
        i++;
    }
}

static int scheme_is_web_safe(const char* s, size_t len) {
    static const char* const allow[] = { "http", "https", "mailto", "tel" };
    for (size_t a = 0; a < sizeof(allow) / sizeof(allow[0]); a++) {
        const char* w = allow[a];
        size_t j = 0;
        for (; j < len; j++) {
            if (w[j] == '\0' || ascii_lower(s[j]) != w[j]) break;
        }
        if (j == len && w[len] == '\0') return 1;
    }
    return 0;
}

int nui_wsi_open_url_allowed(const char* url_or_path) {
    if (!url_or_path || !url_or_path[0]) return 0;
    if (g_open_url_policy == NUI_WSI_OPEN_URL_ALLOW_ALL) return 1;
    // Never let a target be taken as a command-line option (e.g. xdg-open -x).
    if (url_or_path[0] == '-') return 0;
    size_t len = scheme_length(url_or_path);
    if (len == 0) return 0; // no scheme: a local or relative path, refuse.
    return scheme_is_web_safe(url_or_path, len);
}
