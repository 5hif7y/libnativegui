/* tabbed_nui: a tab container on libnativegui, after suckless tabbed
 * (https://tools.suckless.org/tabbed/). It starts two notepad.exe and one
 * cmd.exe and embeds their windows as tabs (SetParent); click a tab to
 * switch, its "x" to close it. tabbed's MIT/X LICENSE is kept in this
 * folder.
 *
 * Win32 only: it reparents Win32 windows of other processes. On X11 the
 * same job is XEmbed, which suckless tabbed itself already does; this file
 * builds there as a stub that says so. */
#include <stdio.h>

#ifndef _WIN32
int main(void) {
    fprintf(stderr, "tabbed_nui: Win32 only (it embeds Win32 windows with SetParent).\n"
                    "On X11 use suckless tabbed (XEmbed): https://tools.suckless.org/tabbed/\n");
    return 1;
}
#else
#include "nui_internal.h"
#include "../port_font.h"
#include <stdlib.h>
#include <string.h>
#include <windows.h>

typedef struct {
    char name[256];
    HWND hwnd;
    HANDLE hProcess;
    DWORD pid;
} Client;

static NuiWindow* app_win = NULL;
static NuiFont* tab_font = NULL;

static Client** clients = NULL;
static int nclients = 0;
static int sel = -1;

static int ww = 800;
static int wh = 600;
static int font_height = 16;

static int hovered_tab = -1;
static int hovered_close = -1;
static int draw_needed = 0;

struct PIDHwndData {
    DWORD pid;
    HWND hwnd;
};

BOOL CALLBACK EnumWindowsProc(HWND hwnd, LPARAM lParam) {
    struct PIDHwndData* data = (struct PIDHwndData*)lParam;
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == data->pid) {
        if (IsWindowVisible(hwnd) && GetParent(hwnd) == NULL) {
            data->hwnd = hwnd;
            return FALSE;
        }
    }
    return TRUE;
}

static HWND get_hwnd_for_pid(DWORD pid) {
    struct PIDHwndData data = { pid, NULL };
    for (int i = 0; i < 30; i++) {
        EnumWindows(EnumWindowsProc, (LPARAM)&data);
        if (data.hwnd != NULL) {
            return data.hwnd;
        }
        Sleep(100);
    }
    return NULL;
}

static HWND get_hwnd_for_cmd(const char* unique_title) {
    for (int i = 0; i < 30; i++) {
        HWND hwnd = FindWindowA(NULL, unique_title);
        if (hwnd != NULL) {
            return hwnd;
        }
        Sleep(100);
    }
    return NULL;
}

static void draw_text_utf8(NuiWindow *win, NuiFont *font, int x, int y, const char *utf8, uint32_t color) {
    wchar_t wide[1024] = {0};
    nui_wsi_utf8_to_wide(utf8, wide, 1024);
    nui_gfx_draw_text(win, font, x, y, wide, color);
}

static void kill_client_by_idx(int i) {
    if (i < 0 || i >= nclients) return;

    TerminateProcess(clients[i]->hProcess, 0);
    CloseHandle(clients[i]->hProcess);
    ShowWindow(clients[i]->hwnd, SW_HIDE);

    free(clients[i]);
    for (int j = i; j < nclients - 1; j++) {
        clients[j] = clients[j + 1];
    }
    nclients--;

    if (nclients == 0) {
        sel = -1;
    } else {
        if (sel >= nclients) sel = nclients - 1;
        ShowWindow(clients[sel]->hwnd, SW_SHOW);
        MoveWindow(clients[sel]->hwnd, 0, 32, ww, wh - 32, TRUE);
        SetFocus(clients[sel]->hwnd);
    }
    draw_needed = 1;
}

static void check_dead_clients(void) {
    for (int i = 0; i < nclients; i++) {
        DWORD exit_code = 0;
        if (GetExitCodeProcess(clients[i]->hProcess, &exit_code)) {
            if (exit_code != STILL_ACTIVE) {
                CloseHandle(clients[i]->hProcess);
                ShowWindow(clients[i]->hwnd, SW_HIDE);
                
                free(clients[i]);
                for (int j = i; j < nclients - 1; j++) {
                    clients[j] = clients[j + 1];
                }
                nclients--;
                i--;

                if (nclients == 0) {
                    sel = -1;
                } else {
                    if (sel >= nclients) sel = nclients - 1;
                    ShowWindow(clients[sel]->hwnd, SW_SHOW);
                    MoveWindow(clients[sel]->hwnd, 0, 32, ww, wh - 32, TRUE);
                    SetFocus(clients[sel]->hwnd);
                }
                draw_needed = 1;
            }
        }
    }
}

static Client* spawn_client(HWND parent_hwnd, const char* path, const char* name, int is_console) {
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);
    memset(&pi, 0, sizeof(pi));

    char cmdline[512];
    strncpy(cmdline, path, sizeof(cmdline) - 1);
    cmdline[sizeof(cmdline) - 1] = '\0';

    char unique_title[128];
    if (is_console) {
        snprintf(unique_title, sizeof(unique_title), "TabbedCmdEmbed_%u_%lu", (unsigned int)GetCurrentProcessId(), (unsigned long)GetTickCount());
        si.lpTitle = unique_title;
    }

    if (!CreateProcessA(NULL, cmdline, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
        fprintf(stderr, "tabbed: failed to spawn %s\n", path);
        return NULL;
    }

    HWND hwnd_client = NULL;
    if (is_console) {
        hwnd_client = get_hwnd_for_cmd(unique_title);
        if (hwnd_client) {
            SetWindowTextA(hwnd_client, name);
        }
    } else {
        hwnd_client = get_hwnd_for_pid(pi.dwProcessId);
    }

    if (!hwnd_client) {
        fprintf(stderr, "tabbed: failed to find HWND for spawned process %s\n", path);
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
        return NULL;
    }

    LONG style = GetWindowLong(hwnd_client, GWL_STYLE);
    style &= ~(WS_CAPTION | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU);
    style |= WS_CHILD;
    SetWindowLong(hwnd_client, GWL_STYLE, style);

    SetParent(hwnd_client, parent_hwnd);

    Client* c = (Client*)malloc(sizeof(Client));
    strncpy(c->name, name, sizeof(c->name) - 1);
    c->name[sizeof(c->name) - 1] = '\0';
    c->hwnd = hwnd_client;
    c->hProcess = pi.hProcess;
    c->pid = pi.dwProcessId;

    CloseHandle(pi.hThread);
    return c;
}

static void drawbar(NuiWindow *win) {
    nui_gfx_fill_rect(win, 0, 0, ww, 32, 0xFF2D2D2D);

    if (nclients == 0) {
        draw_text_utf8(win, tab_font, 10, (32 - font_height) / 2, "No clients embedded", 0xFF888888);
        nui_wsi_present(win);
        return;
    }

    int tab_w = ww / nclients;
    if (tab_w > 200) tab_w = 200;

    for (int i = 0; i < nclients; i++) {
        int tx = i * tab_w;
        uint32_t bg = (i == sel) ? 0xFF1E1E1E : 0xFF2D2D2D;
        uint32_t fg = (i == sel) ? 0xFFFFFFFF : 0xFF888888;

        if (i != sel && hovered_tab == i) {
            bg = 0xFF3D3D3D;
            fg = 0xFFCCCCCC;
        }

        nui_gfx_fill_rect(win, tx, 0, tab_w, 32, bg);

        if (i == sel) {
            nui_gfx_fill_rect(win, tx, 0, tab_w, 3, 0xFF0078D7);
        }

        int close_x = tx + tab_w - 20;
        int close_y = (32 - font_height) / 2;
        uint32_t close_color = (hovered_close == i) ? 0xFFFF0000 : fg;
        draw_text_utf8(win, tab_font, close_x, close_y, "x", close_color);

        char tab_title[128];
        strncpy(tab_title, clients[i]->name, sizeof(tab_title) - 1);
        tab_title[sizeof(tab_title) - 1] = '\0';

        int tw = 0, th = 0;
        wchar_t wtitle[128];
        nui_wsi_utf8_to_wide(tab_title, wtitle, 128);
        nui_gfx_measure_text(tab_font, wtitle, &tw, &th);
        if (tw > tab_w - 30) {
            int len = strlen(tab_title);
            while (len > 3 && tw > tab_w - 30) {
                tab_title[len - 3] = '\0';
                strcat(tab_title, "...");
                nui_wsi_utf8_to_wide(tab_title, wtitle, 128);
                nui_gfx_measure_text(tab_font, wtitle, &tw, &th);
                len = strlen(tab_title);
            }
        }
        draw_text_utf8(win, tab_font, tx + 10, (32 - th) / 2, tab_title, fg);
    }
    nui_wsi_present(win);
}

int main(int argc, char* argv[]) {
    app_win = nui_wsi_create_window("tabbed container", ww, wh);
    if (!app_win) {
        fprintf(stderr, "tabbed: failed to create the window\n");
        return 1;
    }

    tab_font = port_load_font(NULL, 14.0f, PORT_FONT_SANS);
    if (!tab_font) {
        fprintf(stderr, "tabbed: no font (set NUI_FONT to a .ttf path)\n");
        nui_wsi_destroy_window(app_win);
        return 1;
    }

    int temp_w = 0;
    wchar_t wtemp[4] = L"Ap";
    nui_gfx_measure_text(tab_font, wtemp, &temp_w, &font_height);

    HWND parent_hwnd = (HWND)app_win->hwnd;

    // Spawning initial set of client applications as requested:
    // 2 notepad.exe and 1 cmd.exe
    clients = (Client**)malloc(3 * sizeof(Client*));
    
    printf("tabbed: spawning notepad 1...\n");
    Client* c1 = spawn_client(parent_hwnd, "notepad.exe", "notepad 1", 0);
    if (c1) clients[nclients++] = c1;

    printf("tabbed: spawning notepad 2...\n");
    Client* c2 = spawn_client(parent_hwnd, "notepad.exe", "notepad 2", 0);
    if (c2) clients[nclients++] = c2;

    printf("tabbed: spawning cmd...\n");
    Client* c3 = spawn_client(parent_hwnd, "cmd.exe", "cmd", 1);
    if (c3) clients[nclients++] = c3;

    if (nclients > 0) {
        sel = 0;
        for (int i = 0; i < nclients; i++) {
            if (i == sel) {
                ShowWindow(clients[i]->hwnd, SW_SHOW);
                MoveWindow(clients[i]->hwnd, 0, 32, ww, wh - 32, TRUE);
            } else {
                ShowWindow(clients[i]->hwnd, SW_HIDE);
            }
        }
    }

    nui_wsi_show_window(app_win, 1);
    drawbar(app_win);

    NuiEvent ev;
    while (1) {
        int got_event = nui_evt_poll(&ev);
        
        check_dead_clients();

        if (got_event) {
            if (ev.type == NUI_EVT_TYPE_QUIT) {
                break;
            }

            if (ev.type == NUI_EVT_TYPE_WINDOW_RESIZE) {
                ww = ev.resize.width;
                wh = ev.resize.height;
                if (sel >= 0 && sel < nclients) {
                    MoveWindow(clients[sel]->hwnd, 0, 32, ww, wh - 32, TRUE);
                }
                draw_needed = 1;
            }

            if (ev.type == NUI_EVT_TYPE_MOUSE_MOTION) {
                int mx = ev.mouse_motion.x;
                int my = ev.mouse_motion.y;
                
                int old_h_tab = hovered_tab;
                int old_h_close = hovered_close;

                hovered_tab = -1;
                hovered_close = -1;

                if (my < 32 && nclients > 0) {
                    int tab_w = ww / nclients;
                    if (tab_w > 200) tab_w = 200;
                    
                    int tab_idx = mx / tab_w;
                    if (tab_idx < nclients) {
                        int tab_end_x = (tab_idx + 1) * tab_w;
                        if (mx >= tab_end_x - 25 && mx <= tab_end_x - 5) {
                            hovered_close = tab_idx;
                        } else {
                            hovered_tab = tab_idx;
                        }
                    }
                }

                if (hovered_tab != old_h_tab || hovered_close != old_h_close) {
                    draw_needed = 1;
                }
            }

            if (ev.type == NUI_EVT_TYPE_MOUSE_BUTTON_DOWN) {
                int mx = ev.mouse_button.x;
                int my = ev.mouse_button.y;

                if (my < 32 && nclients > 0) {
                    int tab_w = ww / nclients;
                    if (tab_w > 200) tab_w = 200;

                    int tab_idx = mx / tab_w;
                    if (tab_idx < nclients) {
                        int tab_end_x = (tab_idx + 1) * tab_w;
                        if (mx >= tab_end_x - 25 && mx <= tab_end_x - 5) {
                            kill_client_by_idx(tab_idx);
                        } else {
                            if (sel >= 0 && sel < nclients) {
                                ShowWindow(clients[sel]->hwnd, SW_HIDE);
                            }
                            sel = tab_idx;
                            ShowWindow(clients[sel]->hwnd, SW_SHOW);
                            MoveWindow(clients[sel]->hwnd, 0, 32, ww, wh - 32, TRUE);
                            SetFocus(clients[sel]->hwnd);
                            draw_needed = 1;
                        }
                    }
                }
            }
        } else {
            Sleep(20);
        }

        if (draw_needed) {
            drawbar(app_win);
            draw_needed = 0;
        }
    }

    // Terminate all remaining clients gracefully on exit
    for (int i = nclients - 1; i >= 0; i--) {
        TerminateProcess(clients[i]->hProcess, 0);
        CloseHandle(clients[i]->hProcess);
        free(clients[i]);
    }
    free(clients);

    nui_wsi_destroy_window(app_win);
    nui_gfx_free_font(tab_font);

    return 0;
}
#endif // _WIN32
