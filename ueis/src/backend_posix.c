#include "../include/ueis.h"

#ifndef _WIN32
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <termios.h>
#include <sys/time.h>
#include <sys/select.h>

static uint64_t get_time_ms(void) {
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (uint64_t)(tv.tv_sec) * 1000 + (uint64_t)(tv.tv_usec) / 1000;
}

static UE_Subsystem g_subsys = UE_SUBSYS_GUI;
static struct termios orig_termios;

void ue_backend_init(UE_Subsystem subsys) {
    g_subsys = subsys;
    if (subsys == UE_SUBSYS_TUI) {
        tcgetattr(STDIN_FILENO, &orig_termios);
        struct termios raw = orig_termios;
        raw.c_lflag &= ~(ECHO | ICANON | IEXTEN);
        raw.c_iflag &= ~(IXON);
        tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw);
        // Enable mouse tracking via ANSI
        printf("\033[?1000h\033[?1003h\033[?1015h\033[?1006h");
        fflush(stdout);
    }
}

void ue_backend_quit(void) {
    if (g_subsys == UE_SUBSYS_TUI) {
        // Disable mouse tracking
        printf("\033[?1000l\033[?1003l\033[?1015l\033[?1006l");
        fflush(stdout);
        tcsetattr(STDIN_FILENO, TCSAFLUSH, &orig_termios);
    }
}

void ue_pump_events(void) {
    if (g_subsys == UE_SUBSYS_TUI) {
        // This is a skeleton for POSIX TUI input.
        // The ANSI escape sequence parser will be integrated here 
        // to translate vt100/vt220/kitty keys into NG_Events.
    }
}

void ue_wait_for_events(void) {
    if (g_subsys == UE_SUBSYS_TUI) {
        fd_set readfds;
        FD_ZERO(&readfds);
        FD_SET(STDIN_FILENO, &readfds);
        select(STDIN_FILENO + 1, &readfds, NULL, NULL, NULL);
    }
}
#endif // !_WIN32
