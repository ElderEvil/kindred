/* Socket side of the daemon. All functions return a value >= 0 or -errno. */
#define _GNU_SOURCE
#include "session.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#define BACKLOG 4

/* Who may ask: whoever runs the development daemon, or root for the real one. */
static uint32_t trusted_uid = UINT32_MAX;

/* Development only: systemd will create the real sockets. The caller has checked that the
 * directory is private. Refuses to replace an existing path. */
int32_t kindred_srv_listen(const uint8_t *path, size_t len)
{
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    if (len == 0 || len >= sizeof a.sun_path || memchr(path, 0, len)) return -EINVAL;
    memcpy(a.sun_path, path, len);
    int fd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (fd < 0) return -errno;
    mode_t old = umask(0177);
    int r = bind(fd, (struct sockaddr *)&a, sizeof a) < 0 || listen(fd, BACKLOG) < 0 ? -errno : fd;
    umask(old);
    if (r < 0) close(fd);
    else trusted_uid = geteuid();
    return r;
}

/* The one socket systemd passes in (sd_listen_fds(3)), if it is what it should be. Only root may
 * ask on it. */
int32_t kindred_srv_inherit(const uint8_t *path, size_t len)
{
    const char *pid = getenv("LISTEN_PID"), *count = getenv("LISTEN_FDS");
    if (!pid || !count || strtol(pid, NULL, 10) != getpid() || strcmp(count, "1") != 0) return -ENOENT;
    int fd = 3, type = 0, listening = 0;
    socklen_t n = sizeof type;
    if (getsockopt(fd, SOL_SOCKET, SO_TYPE, &type, &n) || type != SOCK_SEQPACKET) return -EINVAL;
    n = sizeof listening;
    if (getsockopt(fd, SOL_SOCKET, SO_ACCEPTCONN, &listening, &n) || !listening) return -EINVAL;
    struct sockaddr_un a = {0};
    n = sizeof a;
    if (getsockname(fd, (struct sockaddr *)&a, &n) || a.sun_family != AF_UNIX || len >= sizeof a.sun_path ||
        memcmp(a.sun_path, path, len) != 0 || a.sun_path[len] != 0)
        return -EINVAL;
    if (fcntl(fd, F_SETFD, FD_CLOEXEC) || fcntl(fd, F_SETFL, O_NONBLOCK)) return -errno;
    trusted_uid = 0;
    return fd;
}

static int64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/* Exactly len bytes in one packet with nothing attached. */
static int receive(int fd, uint8_t *out, size_t len)
{
    union { struct cmsghdr align; char room[CMSG_SPACE(sizeof(int))]; } control;
    struct iovec iov = { .iov_base = out, .iov_len = len };
    struct msghdr h = { .msg_iov = &iov, .msg_iovlen = 1,
                        .msg_control = &control, .msg_controllen = sizeof control };
    ssize_t got = recvmsg(fd, &h, MSG_CMSG_CLOEXEC | MSG_DONTWAIT);
    if (got < 0) return -errno;
    if (h.msg_controllen != 0) {
        for (struct cmsghdr *c = CMSG_FIRSTHDR(&h); c; c = CMSG_NXTHDR(&h, c))
            if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS)
                for (size_t i = 0; CMSG_LEN((i + 1) * sizeof(int)) <= c->cmsg_len; i++) {
                    int passed;
                    memcpy(&passed, CMSG_DATA(c) + i * sizeof(int), sizeof passed);
                    close(passed);
                }
        return -EPROTO;
    }
    return (h.msg_flags & (MSG_TRUNC | MSG_CTRUNC)) || (size_t)got != len ? -EPROTO : 0;
}

/* Connected clients that have not sent their request yet, separately for each listening socket
 * so that neither can receive or crowd out the other's. The daemon is one thread. */
#define PENDING 8
struct queue {
    int used, listener, n;
    struct { int fd; int64_t until; } c[PENDING];
};
static struct queue queues[2];

static struct queue *queue_for(int listener)
{
    for (int i = 0; i < 2; i++)
        if (queues[i].used && queues[i].listener == listener) return &queues[i];
    for (int i = 0; i < 2; i++)
        if (!queues[i].used) {
            queues[i].used = 1;
            queues[i].listener = listener;
            return &queues[i];
        }
    return NULL;
}

static void forget(struct queue *q, int i)
{
    q->n--;
    memmove(&q->c[i], &q->c[i + 1], (size_t)(q->n - i) * sizeof q->c[0]);
}

static int trusted(int fd)
{
    struct ucred cred;
    socklen_t n = sizeof cred;
    return getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &n) == 0 && n == sizeof cred && cred.uid == trusted_uid;
}

/* The next complete request within wait_ms: fills out and returns its connection. Clients wait
 * side by side, each with its own request_ms, so a silent one holds nobody up. Anyone but
 * trusted_uid, and anything malformed, is disconnected. -ETIMEDOUT when there is none. */
int32_t kindred_srv_next(int32_t listener, int32_t wait_ms, int32_t request_ms,
                         uint8_t *out, size_t len)
{
    struct queue *q = queue_for(listener);
    if (!q) return -EINVAL;
    int64_t end = now_ms() + wait_ms;
    /* The turn limit keeps a flood from holding up an attempt in progress (wait_ms 0). */
    for (int turn = 0; wait_ms > 0 || turn < 4 * PENDING; turn++) {
        int64_t now = now_ms(), until = end;
        while (q->n && q->c[0].until <= now) { /* oldest first */
            close(q->c[0].fd);
            forget(q, 0);
        }
        if (q->n && q->c[0].until < until) until = q->c[0].until;

        struct pollfd p[PENDING + 1];
        int n = q->n;
        for (int i = 0; i < n; i++) p[i] = (struct pollfd){ .fd = q->c[i].fd, .events = POLLIN };
        p[n] = (struct pollfd){ .fd = n < PENDING ? listener : -1, .events = POLLIN };
        int r = poll(p, (nfds_t)n + 1, until > now ? (int)(until - now) : 0);
        if (r < 0 && errno != EINTR) return -errno;
        if (r <= 0) {
            if (now_ms() >= end) return -ETIMEDOUT;
            continue;
        }
        for (int i = 0; i < n; i++) {
            if (!p[i].revents) continue;
            int fd = q->c[i].fd;
            forget(q, i);
            if (receive(fd, out, len) == 0) return fd;
            close(fd);
            break; /* the slots moved: poll again */
        }
        if (p[n].revents & (POLLERR | POLLNVAL)) return -EBADF;
        if (!(p[n].revents & POLLIN) || q->n == PENDING) continue;
        int fd = accept4(listener, NULL, NULL, SOCK_CLOEXEC | SOCK_NONBLOCK);
        if (fd < 0) {
            int e = errno;
            if (e == EAGAIN || e == EINTR || e == ECONNABORTED) continue;
            /* Out of descriptors or memory: the listener stays readable, so do not spin. */
            if (wait_ms > 0) poll(NULL, 0, 100);
            return -e;
        }
        if (!trusted(fd)) {
            close(fd);
            continue;
        }
        q->c[q->n].fd = fd;
        q->c[q->n++].until = now_ms() + request_ms;
    }
    return -ETIMEDOUT;
}

/* 1 once the client hung up or sent anything after its request. Errors count as gone. */
int32_t kindred_srv_gone(int32_t fd)
{
    struct pollfd p = { .fd = fd, .events = POLLIN | POLLRDHUP };
    int n = poll(&p, 1, 0);
    return n != 0;
}

/* Sends one reply if there is one, then closes the connection either way. */
int32_t kindred_srv_finish(int32_t fd, const uint8_t *reply, size_t len)
{
    int r = 0;
    kindred_session_unbind(fd);
    if (len && send(fd, reply, len, MSG_NOSIGNAL | MSG_DONTWAIT) != (ssize_t)len) r = -EIO;
    close(fd);
    return r;
}
