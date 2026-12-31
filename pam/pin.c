#define _GNU_SOURCE
#include "pin.h"
#include <crypt.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define TRIES 5
#define PAUSE_S 600

struct failures { uint32_t count, spare; int64_t last; };

int kindred_pin_shaped(const char *s)
{
    size_t n = strlen(s);
    return n >= PIN_MIN && n <= PIN_MAX && strspn(s, "0123456789") == n;
}

static int64_t now_s(void)
{
    struct timespec t;
    return clock_gettime(CLOCK_BOOTTIME, &t) ? -1 : (int64_t)t.tv_sec;
}

/* A directory that is really root's (or the tester's) alone. */
static int private_dir(const char *dir)
{
    int fd = open(dir, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return -errno;
    struct stat st;
    if (fstat(fd, &st) || st.st_uid != geteuid() || (st.st_mode & 077)) {
        close(fd);
        return -EPERM;
    }
    return fd;
}

static int open_file(const char *dir, uid_t uid, int flags)
{
    int d = private_dir(dir);
    if (d < 0) return d;
    char name[16];
    snprintf(name, sizeof name, "%u", (unsigned)uid);
    int fd = openat(d, name, flags | O_NOFOLLOW | O_CLOEXEC, 0600);
    int e = errno;
    close(d);
    if (fd < 0) return -e;
    struct stat st;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_uid != geteuid() || (st.st_mode & 077)) {
        close(fd);
        return -EPERM;
    }
    return fd;
}

int kindred_pin_exists(uid_t uid)
{
    int fd = open_file(KINDRED_PIN_DIR, uid, O_RDONLY);
    if (fd < 0) return 0;
    close(fd);
    return 1;
}

int kindred_pin_set(uid_t uid, const char *pin)
{
    if (!kindred_pin_shaped(pin)) return -EINVAL;
    char salt[CRYPT_GENSALT_OUTPUT_SIZE];
    if (!crypt_gensalt_rn("$y$", 0, NULL, 0, salt, sizeof salt)) return -errno;
    struct crypt_data c = {0};
    char *h = crypt_r(pin, salt, &c);
    if (!h || h[0] == '*') return -EINVAL;
    int d = private_dir(KINDRED_PIN_DIR);
    if (d < 0) return d;
    char name[16], next[24];
    snprintf(name, sizeof name, "%u", (unsigned)uid);
    snprintf(next, sizeof next, "%s.new", name);
    unlinkat(d, next, 0);
    int r = 0, fd = openat(d, next, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) r = -errno;
    else {
        size_t n = strlen(h);
        if (write(fd, h, n) != (ssize_t)n || fsync(fd)) r = -EIO;
        if (close(fd) && !r) r = -EIO;
        if (!r && renameat(d, next, d, name)) r = -errno;
        if (r) unlinkat(d, next, 0);
    }
    fsync(d);
    close(d);
    explicit_bzero(&c, sizeof c);
    return r;
}

int kindred_pin_remove(uid_t uid)
{
    int d = private_dir(KINDRED_PIN_DIR);
    if (d < 0) return d;
    char name[16];
    snprintf(name, sizeof name, "%u", (unsigned)uid);
    int r = unlinkat(d, name, 0) ? -errno : 0;
    close(d);
    return r;
}

enum kindred_pin kindred_pin_check(uid_t uid, const char *pin)
{
    if (!kindred_pin_shaped(pin)) return PIN_WRONG;
    /* Count first, under a lock, so parallel or killed tries cannot win extra ones. */
    if (mkdir(KINDRED_PIN_RUN, 0700) && errno != EEXIST) return PIN_PAUSED;
    int f = open_file(KINDRED_PIN_RUN, uid, O_RDWR | O_CREAT);
    if (f < 0) return PIN_PAUSED;
    struct failures w = {0};
    int64_t now = now_s();
    if (now < 0 || flock(f, LOCK_EX)) goto paused;
    ssize_t got = pread(f, &w, sizeof w, 0);
    if (got != 0 && got != (ssize_t)sizeof w) goto paused;
    if (got == 0 || now - w.last >= PAUSE_S) w.count = 0;
    if (w.count >= TRIES) goto paused;
    w.count++;
    w.last = now;
    if (pwrite(f, &w, sizeof w, 0) != (ssize_t)sizeof w) goto paused;
    close(f);

    char want[CRYPT_OUTPUT_SIZE] = {0};
    int fd = open_file(KINDRED_PIN_DIR, uid, O_RDONLY);
    if (fd < 0) return PIN_WRONG;
    ssize_t n = read(fd, want, sizeof want - 1);
    close(fd);
    if (n < 20 || want[0] != '$') return PIN_WRONG;
    struct crypt_data c = {0};
    char *h = crypt_r(pin, want, &c);
    unsigned diff = 1;
    if (h && h[0] == '$' && strlen(h) == (size_t)n) {
        diff = 0;
        for (ssize_t i = 0; i < n; i++) diff |= (unsigned)(h[i] ^ want[i]);
    }
    explicit_bzero(&c, sizeof c);
    return diff == 0 ? PIN_RIGHT : PIN_WRONG;
paused:
    close(f);
    return PIN_PAUSED;
}

void kindred_pin_clear(uid_t uid)
{
    int f = open_file(KINDRED_PIN_RUN, uid, O_WRONLY);
    if (f < 0) return;
    if (flock(f, LOCK_EX) == 0 && ftruncate(f, 0)) { /* stays counted, which is safe */ }
    close(f);
}
