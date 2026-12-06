/* dmenu_nui: suckless dmenu 5.2 (https://tools.suckless.org/dmenu/) on
 * libnativegui. Reads items from stdin, prints the chosen one. MIT/X license: see
 * LICENSE in this folder. Extra option -c: a centred box, half the screen
 * wide. -fn takes a .ttf path (default: a monospace system font).
 *
 * Platform bits (nui_internal.h gives the native window):
 * Win32: borderless topmost popup, closes when it loses the foreground.
 * X11:   override-redirect window that grabs the keyboard, like dmenu. */
#include "nui_internal.h"
#include "../port_font.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <locale.h>

#ifdef _WIN32
#include <windows.h>
typedef intptr_t ssize_t;
#define strdup _strdup
#else
#include <strings.h>
#include <time.h>
#include <unistd.h>
#include <X11/Xlib.h>
#define _strnicmp strncasecmp
#endif

#define VERSION "5.2"
#define SchemeNorm 0
#define SchemeSel  1
#define SchemeOut  2
#define SchemeLast 3

struct item {
	char *text;
	struct item *left, *right;
	int out;
};

static char text[1024] = "";
static int bh, mw, mh;
static int inputw = 0, promptw;
static int lrpad;
static size_t cursor;
static struct item *items = NULL;
static struct item *matches, *matchend;
static struct item *prev, *curr, *next, *sel;
static int topbar = 1;
static int center = 0; // -c option

static const char *prompt = NULL;
static const char *font_name = NULL; // -fn: a .ttf path
static int font_size = 14;
static int font_height = 16;

static uint32_t col_norm_fg = 0xFFBBBBBB;
static uint32_t col_norm_bg = 0xFF222222;
static uint32_t col_sel_fg  = 0xFFEEEEEE;
static uint32_t col_sel_bg  = 0xFF005577;
static uint32_t col_out_fg  = 0xFF000000;
static uint32_t col_out_bg  = 0xFF00FFFF;

static unsigned int lines = 0;
static const char worddelimiters[] = " ";

// Set in main: with a DLL C runtime (MSVC /MD) a CRT function's address is
// not a constant initializer.
static int (*fstrncmp)(const char *, const char *, size_t);
static char *(*fstrstr)(const char *, const char *);

static NuiFont* dmenu_font = NULL;

static uint32_t parse_color(const char *color_str, uint32_t default_color) {
    if (!color_str) return default_color;
    if (color_str[0] == '#') {
        unsigned int val = 0;
        if (strlen(color_str) == 7) {
            if (sscanf(color_str + 1, "%06x", &val) == 1) {
                return 0xFF000000 | val;
            }
        } else if (strlen(color_str) == 9) {
            if (sscanf(color_str + 1, "%08x", &val) == 1) {
                return val;
            }
        }
    } else if (strcmp(color_str, "black") == 0) {
        return 0xFF000000;
    } else if (strcmp(color_str, "white") == 0) {
        return 0xFFFFFFFF;
    }
    return default_color;
}

static void draw_text_utf8(NuiWindow *win, NuiFont *font, int x, int y, const char *utf8, uint32_t color) {
    wchar_t wide[1024] = {0};
    nui_wsi_utf8_to_wide(utf8, wide, 1024);
    nui_gfx_draw_text(win, font, x, y, wide, color);
}

static int textw(NuiFont *font, const char *utf8) {
    wchar_t wide[1024] = {0};
    nui_wsi_utf8_to_wide(utf8, wide, 1024);
    int w = 0, h = 0;
    nui_gfx_measure_text(font, wide, &w, &h);
    return w + lrpad;
}

static int textw_clamp(NuiFont *font, const char *utf8, int n) {
    int w = textw(font, utf8);
    return w < n ? w : n;
}

static void appenditem(struct item *item, struct item **list, struct item **last)
{
	if (*last)
		(*last)->right = item;
	else
		*list = item;

	item->left = *last;
	item->right = NULL;
	*last = item;
}

static void calcoffsets(NuiWindow *win)
{
	int i, n;

	if (lines > 0)
		n = lines * bh;
	else
		n = mw - (promptw + inputw + textw(dmenu_font, "<") + textw(dmenu_font, ">"));

	for (i = 0, next = curr; next; next = next->right)
		if ((i += (lines > 0) ? bh : textw_clamp(dmenu_font, next->text, n)) > n)
			break;
	for (i = 0, prev = curr; prev && prev->left; prev = prev->left)
		if ((i += (lines > 0) ? bh : textw_clamp(dmenu_font, prev->left->text, n)) > n)
			break;
}

static char * cistrstr(const char *h, const char *n)
{
	size_t i;
	if (!n[0])
		return (char *)h;

	for (; *h; ++h) {
		for (i = 0; n[i] && tolower((unsigned char)n[i]) ==
		            tolower((unsigned char)h[i]); ++i)
			;
		if (n[i] == '\0')
			return (char *)h;
	}
	return NULL;
}

static void match(NuiWindow *win)
{
	static char **tokv = NULL;
	static int tokn = 0;

	char buf[sizeof text], *s;
	int i, tokc = 0;
	size_t len, textsize;
	struct item *item, *lprefix, *lsubstr, *prefixend, *substrend;

	strcpy(buf, text);
	for (s = strtok(buf, " "); s; tokv[tokc - 1] = s, s = strtok(NULL, " ")) {
		if (++tokc > tokn) {
			tokn++;
			tokv = realloc(tokv, tokn * sizeof(*tokv));
		}
	}
	len = tokc ? strlen(tokv[0]) : 0;

	matches = lprefix = lsubstr = matchend = prefixend = substrend = NULL;
	textsize = strlen(text) + 1;
	for (item = items; item && item->text; item++) {
		for (i = 0; i < tokc; i++)
			if (!fstrstr(item->text, tokv[i]))
				break;
		if (i != tokc)
			continue;
		if (!tokc || !fstrncmp(text, item->text, textsize))
			appenditem(item, &matches, &matchend);
		else if (!fstrncmp(tokv[0], item->text, len))
			appenditem(item, &lprefix, &prefixend);
		else
			appenditem(item, &lsubstr, &substrend);
	}
	if (lprefix) {
		if (matches) {
			matchend->right = lprefix;
			lprefix->left = matchend;
		} else
			matches = lprefix;
		matchend = prefixend;
	}
	if (lsubstr) {
		if (matches) {
			matchend->right = lsubstr;
			lsubstr->left = matchend;
		} else
			matches = lsubstr;
		matchend = substrend;
	}
	curr = sel = matches;
	if (win)
		calcoffsets(win);
}

static void insert(NuiWindow *win, const char *str, int n)
{
	if (strlen(text) + n > sizeof text - 1)
		return;
	memmove(&text[cursor + n], &text[cursor], sizeof text - cursor - (n > 0 ? n : 0));
	if (n > 0)
		memcpy(&text[cursor], str, n);
	cursor += n;
	match(win);
}

static size_t nextrune(int inc)
{
	ssize_t n;
	for (n = cursor + inc; n + inc >= 0 && (text[n] & 0xc0) == 0x80; n += inc)
		;
	return n;
}

static void movewordedge(int dir)
{
	if (dir < 0) {
		while (cursor > 0 && strchr(worddelimiters, text[nextrune(-1)]))
			cursor = nextrune(-1);
		while (cursor > 0 && !strchr(worddelimiters, text[nextrune(-1)]))
			cursor = nextrune(-1);
	} else {
		while (text[cursor] && strchr(worddelimiters, text[cursor]))
			cursor = nextrune(+1);
		while (text[cursor] && !strchr(worddelimiters, text[cursor]))
			cursor = nextrune(+1);
	}
}

static void drawitem(NuiWindow *win, struct item *item, int x, int y, int w)
{
	uint32_t bg, fg;
	if (item == sel) {
		bg = col_sel_bg;
		fg = col_sel_fg;
	} else if (item->out) {
		bg = col_out_bg;
		fg = col_out_fg;
	} else {
		bg = col_norm_bg;
		fg = col_norm_fg;
	}

	nui_gfx_fill_rect(win, x, y, w, bh, bg);
	draw_text_utf8(win, dmenu_font, x + lrpad / 2, y + (bh - font_height) / 2, item->text, fg);
}

static void drawmenu(NuiWindow *win)
{
	struct item *item;
	int x = 0, y = 0, w;

	nui_gfx_fill_rect(win, 0, 0, mw, mh, col_norm_bg);

	if (prompt && *prompt) {
		nui_gfx_fill_rect(win, x, 0, promptw, bh, col_sel_bg);
		draw_text_utf8(win, dmenu_font, x + lrpad / 2, (bh - font_height) / 2, prompt, col_sel_fg);
		x += promptw;
	}

	w = (lines > 0 || !matches) ? mw - x : inputw;
	draw_text_utf8(win, dmenu_font, x + lrpad / 2, (bh - font_height) / 2, text, col_norm_fg);

	char cursor_sub[1024];
	strncpy(cursor_sub, text, cursor);
	cursor_sub[cursor] = '\0';
	int cur_w = 0, cur_h = 0;
	wchar_t wcursor_sub[1024] = {0};
	nui_wsi_utf8_to_wide(cursor_sub, wcursor_sub, 1024);
	nui_gfx_measure_text(dmenu_font, wcursor_sub, &cur_w, &cur_h);
	int curpos = cur_w + lrpad / 2;
	if (curpos < w) {
		nui_gfx_fill_rect(win, x + curpos, 2, 2, bh - 4, col_norm_fg);
	}

	if (lines > 0) {
		for (item = curr; item != next; item = item->right) {
			drawitem(win, item, x, y += bh, mw - x);
		}
	} else if (matches) {
		x += inputw;
		w = textw(dmenu_font, "<");
		if (curr->left) {
			draw_text_utf8(win, dmenu_font, x + lrpad / 2, (bh - font_height) / 2, "<", col_norm_fg);
		}
		x += w;
		for (item = curr; item != next; item = item->right) {
			int item_w = textw_clamp(dmenu_font, item->text, mw - x - textw(dmenu_font, ">"));
			drawitem(win, item, x, 0, item_w);
			x += item_w;
		}
		if (next) {
			w = textw(dmenu_font, ">");
			draw_text_utf8(win, dmenu_font, mw - w + lrpad / 2, (bh - font_height) / 2, ">", col_norm_fg);
		}
	}

	nui_wsi_present(win);
}

static void readstdin(void)
{
	char line[1024];
	size_t i = 0, itemsiz = 0;

	while (fgets(line, sizeof(line), stdin)) {
		int len = strlen(line);
		if (len > 0 && line[len - 1] == '\n') {
			line[len - 1] = '\0';
			len--;
		}
		if (len > 0 && line[len - 1] == '\r') {
			line[len - 1] = '\0';
		}

		if (i + 1 >= itemsiz) {
			itemsiz += 256;
			items = realloc(items, itemsiz * sizeof(*items));
		}
		items[i].text = strdup(line);
		items[i].out = 0;
		items[i].left = items[i].right = NULL;
		i++;
	}
	if (items) {
		items[i].text = NULL;
	}
	lines = (lines < i) ? lines : i;
}

static void usage(void)
{
	fprintf(stderr, "usage: dmenu [-bcfiv] [-l lines] [-p prompt] [-fn font] [-fs size]\n"
	                "             [-nb color] [-nf color] [-sb color] [-sf color]\n");
	exit(1);
}

int main(int argc, char *argv[])
{
	int i;

	fstrncmp = strncmp;
	fstrstr = strstr;
	for (i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "-v")) {
			puts("dmenu-" VERSION);
			exit(0);
		} else if (!strcmp(argv[i], "-b")) {
			topbar = 0;
		} else if (!strcmp(argv[i], "-c")) {
			center = 1;
		} else if (!strcmp(argv[i], "-i")) {
			fstrncmp = _strnicmp;
			fstrstr = cistrstr;
		} else if (!strcmp(argv[i], "-l")) {
			if (i + 1 < argc) lines = atoi(argv[++i]);
		} else if (!strcmp(argv[i], "-p")) {
			if (i + 1 < argc) prompt = argv[++i];
		} else if (!strcmp(argv[i], "-fn")) {
			if (i + 1 < argc) font_name = argv[++i];
		} else if (!strcmp(argv[i], "-fs")) {
			if (i + 1 < argc) font_size = atoi(argv[++i]);
		} else if (!strcmp(argv[i], "-nb")) {
			if (i + 1 < argc) col_norm_bg = parse_color(argv[++i], col_norm_bg);
		} else if (!strcmp(argv[i], "-nf")) {
			if (i + 1 < argc) col_norm_fg = parse_color(argv[++i], col_norm_fg);
		} else if (!strcmp(argv[i], "-sb")) {
			if (i + 1 < argc) col_sel_bg = parse_color(argv[++i], col_sel_bg);
		} else if (!strcmp(argv[i], "-sf")) {
			if (i + 1 < argc) col_sel_fg = parse_color(argv[++i], col_sel_fg);
		} else {
			usage();
		}
	}

	readstdin();

	// Initialize the window with default parameters
	NuiWindow *win = nui_wsi_create_window("dmenu", 800, 30);
	if (!win) {
		fprintf(stderr, "dmenu: failed to create the window\n");
		return 1;
	}

	dmenu_font = port_load_font(font_name, (float)font_size, PORT_FONT_MONO);
	if (!dmenu_font) {
		fprintf(stderr, "dmenu: no font (use -fn or NUI_FONT with a .ttf path)\n");
		nui_wsi_destroy_window(win);
		return 1;
	}

	int temp_w = 0;
	wchar_t wtemp[4] = L"Ap";
	nui_gfx_measure_text(dmenu_font, wtemp, &temp_w, &font_height);
	bh = font_height + 6;
	lrpad = font_height;

	// Query screen dimensions
	int sw = 800, sh = 600;
#ifdef _WIN32
	sw = GetSystemMetrics(SM_CXSCREEN);
	sh = GetSystemMetrics(SM_CYSCREEN);
#else
	Display *dpy = (Display *)win->dpy;
	Window xwin = (Window)win->win;
	sw = DisplayWidth(dpy, DefaultScreen(dpy));
	sh = DisplayHeight(dpy, DefaultScreen(dpy));
#endif

	mw = sw;
	mh = (lines + 1) * bh;

	int wx = 0, wy = 0;
	if (center) {
		mw = sw / 2;
		wx = (sw - mw) / 2;
		wy = (sh - mh) / 2;
	} else {
		wx = 0;
		wy = topbar ? 0 : (sh - mh);
	}

#ifdef _WIN32
	HWND hwnd = (HWND)win->hwnd;
	SetWindowLongPtr(hwnd, GWL_STYLE, WS_POPUP);
	SetWindowLongPtr(hwnd, GWL_EXSTYLE, WS_EX_TOPMOST | WS_EX_TOOLWINDOW);
	SetWindowPos(hwnd, HWND_TOPMOST, wx, wy, mw, mh, SWP_FRAMECHANGED);
#else
	// No window manager decoration or placement, as in dmenu.
	XSetWindowAttributes swa;
	swa.override_redirect = True;
	XChangeWindowAttributes(dpy, xwin, CWOverrideRedirect, &swa);
	XMoveResizeWindow(dpy, xwin, wx, wy, (unsigned)mw, (unsigned)mh);
#endif

	promptw = (prompt && *prompt) ? textw(dmenu_font, prompt) - lrpad / 4 : 0;
	inputw = mw / 3;

	match(win);
	nui_wsi_show_window(win, 1);
#ifndef _WIN32
	// The window manager does not focus an override-redirect window: take
	// the focus and grab the keyboard (dmenu's grabfocus / grabkeyboard).
	{
		struct timespec ts = { 0, 1000000 };
		XWindowAttributes wa;
		int grabbed = 0;
		for (i = 0; i < 1000 && !grabbed; i++) {
			if (XGetWindowAttributes(dpy, xwin, &wa) && wa.map_state == IsViewable) {
				XSetInputFocus(dpy, xwin, RevertToParent, CurrentTime);
				grabbed = XGrabKeyboard(dpy, DefaultRootWindow(dpy), True, GrabModeAsync,
				                        GrabModeAsync, CurrentTime) == GrabSuccess;
			}
			if (!grabbed) nanosleep(&ts, NULL);
		}
		if (!grabbed) fprintf(stderr, "dmenu: cannot grab keyboard\n");
	}
#endif
	drawmenu(win);

	NuiEvent ev;
	while (nui_evt_wait(&ev)) {
#ifdef _WIN32
		// Auto-dismiss dmenu if foreground window is lost
		if (GetForegroundWindow() != (HWND)win->hwnd) {
			break;
		}
#endif

		if (ev.type == NUI_EVT_TYPE_QUIT) {
			break;
		}

		// X11 resizes the backbuffer when the move/resize above arrives.
		if (ev.type == NUI_EVT_TYPE_WINDOW_EXPOSE || ev.type == NUI_EVT_TYPE_WINDOW_RESIZE) {
			drawmenu(win);
			continue;
		}

		if (ev.type == NUI_EVT_TYPE_KEY_DOWN) {
			int key = ev.key.keycode;
			int ctrl = (ev.key.mod & NUI_EVT_MOD_CTRL) != 0;
			int shift = (ev.key.mod & NUI_EVT_MOD_SHIFT) != 0;

			if (ctrl) {
				switch (key) {
				case 'a': case 'A': key = NUI_EVT_KEY_HOME; break;
				case 'e': case 'E': key = NUI_EVT_KEY_END; break;
				case 'h': case 'H': key = NUI_EVT_KEY_BACKSPACE; break;
				case 'n': case 'N': key = NUI_EVT_KEY_DOWN; break;
				case 'p': case 'P': key = NUI_EVT_KEY_UP; break;
				case 'k': case 'K':
					text[cursor] = '\0';
					match(win);
					drawmenu(win);
					continue;
				case 'u': case 'U':
					insert(win, NULL, 0 - cursor);
					drawmenu(win);
					continue;
				case 'w': case 'W':
					while (cursor > 0 && strchr(worddelimiters, text[nextrune(-1)]))
						insert(win, NULL, nextrune(-1) - cursor);
					while (cursor > 0 && !strchr(worddelimiters, text[nextrune(-1)]))
						insert(win, NULL, nextrune(-1) - cursor);
					drawmenu(win);
					continue;
				case 'j': case 'J':
				case 'm': case 'M':
					key = NUI_EVT_KEY_ENTER;
					break;
				default:
					continue;
				}
			}

			switch (key) {
			case NUI_EVT_KEY_ESCAPE:
				nui_wsi_destroy_window(win);
				nui_gfx_free_font(dmenu_font);
				exit(1);
			case NUI_EVT_KEY_ENTER:
				puts((sel && !shift) ? sel->text : text);
				nui_wsi_destroy_window(win);
				nui_gfx_free_font(dmenu_font);
				exit(0);
			case NUI_EVT_KEY_BACKSPACE:
				if (cursor > 0) {
					insert(win, NULL, nextrune(-1) - cursor);
					drawmenu(win);
				}
				break;
			case NUI_EVT_KEY_DELETE:
				if (text[cursor] != '\0') {
					cursor = nextrune(+1);
					insert(win, NULL, nextrune(-1) - cursor);
					drawmenu(win);
				}
				break;
			case NUI_EVT_KEY_LEFT:
				if (cursor > 0 && (!sel || !sel->left || lines > 0)) {
					cursor = nextrune(-1);
					drawmenu(win);
				} else if (lines == 0 && sel && sel->left) {
					sel = sel->left;
					if (sel->right == curr) {
						curr = prev;
						calcoffsets(win);
					}
					drawmenu(win);
				}
				break;
			case NUI_EVT_KEY_RIGHT:
				if (text[cursor] != '\0') {
					cursor = nextrune(+1);
					drawmenu(win);
				} else if (lines == 0 && sel && sel->right) {
					sel = sel->right;
					if (sel == next) {
						curr = next;
						calcoffsets(win);
					}
					drawmenu(win);
				}
				break;
			case NUI_EVT_KEY_UP:
				if (lines > 0 && sel && sel->left) {
					sel = sel->left;
					if (sel->right == curr) {
						curr = prev;
						calcoffsets(win);
					}
					drawmenu(win);
				}
				break;
			case NUI_EVT_KEY_DOWN:
				if (lines > 0 && sel && sel->right) {
					sel = sel->right;
					if (sel == next) {
						curr = next;
						calcoffsets(win);
					}
					drawmenu(win);
				}
				break;
			case NUI_EVT_KEY_TAB:
				if (sel) {
					strncpy(text, sel->text, sizeof(text) - 1);
					text[sizeof(text) - 1] = '\0';
					cursor = strlen(text);
					match(win);
					drawmenu(win);
				}
				break;
			case NUI_EVT_KEY_HOME:
				cursor = 0;
				sel = curr = matches;
				calcoffsets(win);
				drawmenu(win);
				break;
			case NUI_EVT_KEY_END:
				cursor = strlen(text);
				sel = matchend;
				if (sel) {
					curr = matchend;
					calcoffsets(win);
					curr = prev;
					calcoffsets(win);
					while (next && (curr = curr->right))
						calcoffsets(win);
				}
				drawmenu(win);
				break;
			default:
				break;
			}
		}

		if (ev.type == NUI_EVT_TYPE_TEXT_INPUT) {
			char utf8_char[8] = {0};
			wchar_t wstr[2] = { ev.text.character, 0 };
			nui_wsi_wide_to_utf8(wstr, utf8_char, sizeof(utf8_char));
			insert(win, utf8_char, (int)strlen(utf8_char));
			drawmenu(win);
		}
	}

	nui_wsi_destroy_window(win);
	nui_gfx_free_font(dmenu_font);
	return 1;
}
