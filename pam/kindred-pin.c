/* sudo kindred-pin [--remove] [LOGIN]: sets the PIN that goes with the face. */
#define _GNU_SOURCE
#include "pin.h"
#include <errno.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

static int ask(const char *what, char *out, size_t size)
{
    struct termios old, quiet;
    int tty = tcgetattr(0, &old) == 0;
    if (tty) {
        quiet = old;
        quiet.c_lflag &= ~(tcflag_t)ECHO;
        tcsetattr(0, TCSAFLUSH, &quiet);
    }
    fputs(what, stderr);
    char *got = fgets(out, (int)size, stdin);
    if (tty) { tcsetattr(0, TCSAFLUSH, &old); fputc('\n', stderr); }
    if (!got) return -1;
    out[strcspn(out, "\n")] = 0;
    return 0;
}

int main(int argc, char **argv)
{
    int removing = argc > 1 && strcmp(argv[1], "--remove") == 0;
    if (argc > 2 + removing || (argc > 1 + removing && argv[1 + removing][0] == '-')) {
        fprintf(stderr, "usage: sudo kindred-pin [--remove] [LOGIN]\n");
        return 2;
    }
    if (geteuid() != 0) { fprintf(stderr, "run it with sudo: sudo kindred-pin\n"); return 1; }
    const char *login = argc > 1 + removing ? argv[1 + removing] : getenv("SUDO_USER");
    struct passwd *p = login ? getpwnam(login) : NULL;
    if (!p || p->pw_uid == 0) { fprintf(stderr, "say whose PIN: sudo kindred-pin LOGIN\n"); return 1; }
    uid_t uid = p->pw_uid;
    int st = system("/usr/libexec/kindred/confirm");
    if (st == -1 || !WIFEXITED(st) || WEXITSTATUS(st) != 0) { fprintf(stderr, "Nothing was changed.\n"); return 1; }
    if (removing) {
        int r = kindred_pin_remove(uid);
        if (r && r != -ENOENT) { fprintf(stderr, "failed: %s\n", strerror(-r)); return 1; }
        puts("PIN removed");
        return 0;
    }
    char a[64], b[64];
    if (ask("New PIN, 6 to 12 digits: ", a, sizeof a) || !kindred_pin_shaped(a)) { fprintf(stderr, "A PIN is 6 to 12 digits.\n"); return 1; }
    if (ask("Again: ", b, sizeof b) || strcmp(a, b)) { fprintf(stderr, "They are not the same. Nothing was changed.\n"); return 1; }
    int r = kindred_pin_set(uid, a);
    explicit_bzero(a, sizeof a);
    explicit_bzero(b, sizeof b);
    if (r) { fprintf(stderr, "failed: %s\n", strerror(-r)); return 1; }
    printf("PIN set for %s. It works only together with an enrolled face.\n", p->pw_name);
    return 0;
}
