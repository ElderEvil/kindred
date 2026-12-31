/* Ownership checks Blood's Stat does not expose. */
#define _GNU_SOURCE
#include "client.h"
#include <errno.h>
#include <grp.h>
#include <limits.h>
#include <pwd.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

uint32_t kindred_sys_euid(void) { return (uint32_t)geteuid(); }

/* 0 if path is a real directory (not a symlink) owned by the caller with no access for
 * anyone else, otherwise -errno. */
int32_t kindred_sys_private_dir(const uint8_t *path, size_t len)
{
    char p[PATH_MAX];
    struct stat st;
    if (len == 0 || len >= sizeof p || memchr(path, 0, len)) return -EINVAL;
    memcpy(p, path, len);
    p[len] = '\0';
    /* A trailing slash would make lstat follow a symlink. */
    while (len > 1 && p[len - 1] == '/') p[--len] = '\0';
    if (lstat(p, &st) < 0) return -errno;
    if (!S_ISDIR(st.st_mode)) return -ENOTDIR;
    if (st.st_uid != geteuid() || (st.st_mode & 077)) return -EPERM;
    return 0;
}

/* The uid of a user name, or -1. */
int64_t kindred_sys_uid_of(const uint8_t *name, size_t len)
{
    char n[256];
    if (len == 0 || len >= sizeof n || memchr(name, 0, len)) return -1;
    memcpy(n, name, len);
    n[len] = '\0';
    struct passwd *p = getpwnam(n);
    return p ? (int64_t)p->pw_uid : -1;
}

/* Root becomes the `kindred` system user for good: its groups (camera access), no way back.
 * Everything that touches the camera, the models or the store runs like that. */
int32_t kindred_sys_step_down(void)
{
    if (geteuid() != 0 || getuid() != 0) return -EPERM;
    struct passwd *p = getpwnam("kindred");
    if (!p || p->pw_uid == 0 || p->pw_gid == 0 || p->pw_uid >= 1000) return -ENOENT;
    uid_t uid = p->pw_uid;
    gid_t gid = p->pw_gid;
    if (initgroups("kindred", gid) || setresgid(gid, gid, gid) || setresuid(uid, uid, uid)) return -errno;
    if (setuid(0) == 0 || geteuid() != uid) return -EPERM;
    umask(077);
    return 0;
}

/* Runs one of our own helpers and waits. Its exit code, or 1 for anything unusual. */
static int run_helper(char *const argv[])
{
    pid_t p = fork();
    if (p < 0) return 1;
    if (p == 0) {
        execv(argv[0], argv);
        _exit(127);
    }
    int st;
    while (waitpid(p, &st, 0) < 0)
        if (errno != EINTR) return 1;
    return WIFEXITED(st) ? WEXITSTATUS(st) : 1;
}

/* Asks for the password of whoever ran sudo. 0 if right. A plain root shell has nobody to ask and
 * passes. */
int32_t kindred_sys_confirm(void)
{
    char *argv[] = { "/usr/libexec/kindred/confirm", NULL };
    return run_helper(argv) == 0 ? 0 : -EACCES;
}

/* Sets or removes the PIN of uid. The helper asks for the password and the PIN itself. */
int32_t kindred_sys_pin(uint32_t uid, int32_t remove)
{
    char id[12];
    snprintf(id, sizeof id, "%u", (unsigned)uid);
    char *argv[] = { "/usr/libexec/kindred/set-pin", id, remove ? "--remove" : NULL, NULL };
    return run_helper(argv);
}

/* sudo runs its command in a new session of root's, but asks its login modules before that, from the
 * user's own terminal. To be judged the same way, go back to the control group of the nearest
 * ancestor that is not root: the shell sudo was typed in. If that is an SSH login, the service sees
 * so and refuses. Failing changes nothing except that the service will refuse. */
static void rejoin_caller(void)
{
    char path[64], line[4096];
    pid_t p = getppid();
    for (int depth = 0; p > 1 && depth < 16; depth++) {
        pid_t parent = 0;
        unsigned real, effective = 0;
        snprintf(path, sizeof path, "/proc/%d/status", (int)p);
        FILE *f = fopen(path, "re");
        if (!f) return;
        while (fgets(line, sizeof line, f)) {
            int n;
            if (sscanf(line, "PPid: %d", &n) == 1) parent = n;
            else if (sscanf(line, "Uid: %u %u", &real, &effective) == 2) break;
        }
        fclose(f);
        if (effective != 0) break;
        p = parent;
    }
    if (p <= 1) return;
    snprintf(path, sizeof path, "/proc/%d/cgroup", (int)p);
    FILE *f = fopen(path, "re");
    if (!f) return;
    char *got = fgets(line, sizeof line, f);
    fclose(f);
    if (!got || strncmp(line, "0::/", 4) != 0) return;
    line[strcspn(line, "\n")] = 0;
    char procs[4200];
    snprintf(procs, sizeof procs, "/sys/fs/cgroup%s/cgroup.procs", line + 3);
    f = fopen(procs, "we");
    if (!f) return;
    fprintf(f, "%d", (int)getpid());
    fclose(f);
}

/* Asks the installed service, just as the login module does. 1 match, 0 no match, 2 refused, 3 busy,
 * 4 anything else. */
int32_t kindred_sys_ask(uint32_t uid)
{
    rejoin_caller();
    switch (kindred_verify("/run/kindred", uid, 4000)) {
    case KINDRED_MATCH: return 1;
    case KINDRED_NO_MATCH: return 0;
    case KINDRED_REFUSED: return 2;
    case KINDRED_BUSY: return 3;
    default: return 4;
    }
}
