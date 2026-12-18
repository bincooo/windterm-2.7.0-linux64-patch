#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>
#include <sys/select.h>

/*
 * WindTerm / xterm mouse-report probe.
 * Usage: ./mouse_probe [1000|1002|1003] [1006]
 * Enable mouse modes, read raw reports, and always reset terminal state.
 */
static struct termios saved;
static int have_saved;
static volatile sig_atomic_t stopping;

static void restore(void) {
    if (have_saved) tcsetattr(STDIN_FILENO, TCSAFLUSH, &saved);
    /* Disable all modes this probe may enable; leave alternate screen untouched. */
    static const char reset[] = "\033[?1006l\033[?1003l\033[?1002l\033[?1000l\033[?1004l\033[?25h\n";
    (void)write(STDOUT_FILENO, reset, sizeof(reset) - 1);
}
static void on_signal(int sig) { (void)sig; stopping = 1; }

int main(int argc, char **argv) {
    int tracking = 1000, sgr = 1;
    if (argc > 1) tracking = atoi(argv[1]);
    if (argc > 2) sgr = atoi(argv[2]) != 0;
    if (tracking != 1000 && tracking != 1002 && tracking != 1003) {
        fprintf(stderr, "tracking mode must be 1000, 1002, or 1003\n"); return 2;
    }
    if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) {
        fprintf(stderr, "Run this directly in a terminal (stdin/stdout must be TTYs).\n"); return 2;
    }
    if (tcgetattr(STDIN_FILENO, &saved) != 0) { perror("tcgetattr"); return 1; }
    have_saved = 1;
    struct termios raw = saved;
    raw.c_lflag &= (tcflag_t) ~(ICANON | ECHO);
    raw.c_iflag &= (tcflag_t) ~(IXON | ICRNL);
    raw.c_cc[VMIN] = 0; raw.c_cc[VTIME] = 0;
    if (tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw) != 0) { perror("tcsetattr"); return 1; }
    atexit(restore);
    signal(SIGINT, on_signal); signal(SIGTERM, on_signal); signal(SIGHUP, on_signal);

    char seq[64];
    int n = snprintf(seq, sizeof(seq), "\033[?%dh\033[?%dh\033[?1004h\033[?25l", tracking, sgr ? 1006 : 1005);
    (void)write(STDOUT_FILENO, seq, (size_t)n);
    const char *intro = "Mouse probe active. Click, drag, and use wheel; press q or Ctrl-C to quit.\r\n";
    (void)write(STDOUT_FILENO, intro, strlen(intro));

    unsigned char buf[256];
    while (!stopping) {
        fd_set rfds; FD_ZERO(&rfds); FD_SET(STDIN_FILENO, &rfds);
        struct timeval tv = { .tv_sec = 0, .tv_usec = 250000 };
        int r = select(STDIN_FILENO + 1, &rfds, NULL, NULL, &tv);
        if (r < 0) { if (errno == EINTR) continue; perror("select"); break; }
        if (!r) continue;
        ssize_t got = read(STDIN_FILENO, buf, sizeof(buf));
        if (got <= 0) continue;
        for (ssize_t i = 0; i < got; ++i) {
            if (buf[i] == 'q' || buf[i] == 3) { stopping = 1; break; }
            char line[8];
            int k = snprintf(line, sizeof(line), "%02X ", buf[i]);
            (void)write(STDOUT_FILENO, line, (size_t)k);
            if (buf[i] == 'M' || buf[i] == 'm') (void)write(STDOUT_FILENO, "\r\n", 2);
        }
    }
    return 0;
}
