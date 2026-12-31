/* set-pin UID [--remove]: sets the PIN that goes with the face. Run by `sudo kindred pin`. */
#define _GNU_SOURCE
#include "pin.h"
#include <errno.h>
#include <pwd.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

static volatile sig_atomic_t interrupted;
static void interrupt(int sig) { (void)sig; interrupted = 1; }

/* Ctrl-C and the like must not leave the terminal without echo: they only end the read below. */
static void catch_interrupts(void)
{
    struct sigaction a = { .sa_handler = interrupt }; /* no SA_RESTART */
    static const int all[] = { SIGINT, SIGTERM, SIGHUP, SIGQUIT };
    for (size_t i = 0; i < sizeof all / sizeof *all; i++) sigaction(all[i], &a, NULL);
    signal(SIGTSTP, SIG_IGN);
}

/* Never reads a PIN that would show on the screen. */
static int ask(const char *what, char *out, size_t size)
{
    struct termios old, quiet;
    int tty = isatty(0);
    if (tty) {
        if (tcgetattr(0, &old)) return -1;
        quiet = old;
        quiet.c_lflag &= ~(tcflag_t)ECHO;
        if (tcsetattr(0, TCSAFLUSH, &quiet) || tcgetattr(0, &quiet) || (quiet.c_lflag & ECHO)) {
            tcsetattr(0, TCSANOW, &old);
            fprintf(stderr, "Could not hide the PIN on this terminal.\n");
            return -1;
        }
    }
    fputs(what, stderr);
    char *got = interrupted ? NULL : fgets(out, (int)size, stdin);
    if (tty) { tcsetattr(0, TCSAFLUSH, &old); fputc('\n', stderr); }
    if (!got || interrupted) return -1;
    out[strcspn(out, "\n")] = 0;
    return 0;
}

static int confirmed(void)
{
    static const char helper[] = "/usr/libexec/kindred/confirm";
    pid_t p = fork();
    if (p < 0) return 0;
    if (p == 0) {
        execl(helper, helper, (char *)NULL);
        _exit(127);
    }
    int st;
    while (waitpid(p, &st, 0) < 0)
        if (errno != EINTR) return 0;
    return WIFEXITED(st) && WEXITSTATUS(st) == 0;
}

int main(int argc, char **argv)
{
    int removing = argc == 3 && strcmp(argv[2], "--remove") == 0;
    if (geteuid() != 0 || argc != 2 + removing) { fprintf(stderr, "use: sudo kindred pin\n"); return 2; }
    char *end;
    errno = 0;
    unsigned long id = strtoul(argv[1], &end, 10);
    struct passwd *p = errno || end == argv[1] || *end || id == 0 || id >= UINT32_MAX ? NULL : getpwuid((uid_t)id);
    if (!p) { fprintf(stderr, "there is no such user\n"); return 1; }
    uid_t uid = p->pw_uid;
    if (!confirmed()) { fprintf(stderr, "Nothing was changed.\n"); return 1; }
    catch_interrupts();
    if (removing) {
        int r = kindred_pin_remove(uid);
        if (r && r != -ENOENT) { fprintf(stderr, "failed: %s\n", strerror(-r)); return 1; }
        puts("PIN removed");
        return 0;
    }
    char a[64], b[64];
    if (ask("New PIN, 6 to 12 digits: ", a, sizeof a)) { fprintf(stderr, "Nothing was changed.\n"); return 1; }
    if (!kindred_pin_shaped(a)) { fprintf(stderr, "A PIN is 6 to 12 digits.\n"); return 1; }
    if (ask("Again: ", b, sizeof b) || strcmp(a, b)) { fprintf(stderr, "They are not the same. Nothing was changed.\n"); return 1; }
    int r = kindred_pin_set(uid, a);
    explicit_bzero(a, sizeof a);
    explicit_bzero(b, sizeof b);
    if (r) { fprintf(stderr, "failed: %s\n", strerror(-r)); return 1; }
    printf("PIN set for %s. It works only together with an enrolled face. Take it to the grave.\n", p->pw_name);
    return 0;
}
