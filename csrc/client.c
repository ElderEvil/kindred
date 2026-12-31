/* Runs inside sudo, so: no allocation, no global state, no signals, no Blood runtime.
 * Every failure path returns 0. The Blood side is protocol.blood. */
#define _GNU_SOURCE
#include "client.h"
#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/random.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#ifndef KINDRED_TRUSTED_UID
#define KINDRED_TRUSTED_UID 0 /* tests override this */
#endif

#define REQUEST_MAGIC 0x51444e4bu
#define REPLY_MAGIC 0x52444e4bu
#define PROTOCOL 1u

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}

static uint32_t get32(const uint8_t *p)
{
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

void kindred_encode_request(uint8_t out[KINDRED_MESSAGE_BYTES], uint32_t uid,
                            uint32_t wait_ms, const uint8_t nonce[16])
{
    put32(out, REQUEST_MAGIC);
    put32(out + 4, PROTOCOL);
    put32(out + 8, uid);
    put32(out + 12, wait_ms);
    memcpy(out + 16, nonce, 16);
}

uint32_t kindred_decode_reply(const uint8_t *buf, size_t len, const uint8_t nonce[16])
{
    if (len != KINDRED_MESSAGE_BYTES || get32(buf) != REPLY_MAGIC ||
        get32(buf + 4) != PROTOCOL || get32(buf + 12) != 0 || memcmp(buf + 16, nonce, 16) != 0)
        return 0;
    uint32_t r = get32(buf + 8);
    switch (r) {
    case KINDRED_MATCH: case KINDRED_NO_MATCH: case KINDRED_REFUSED: case KINDRED_BUSY: case KINDRED_UNAVAILABLE:
        return r;
    }
    return 0;
}

static int64_t now_ms(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return INT64_MAX; /* reads as expired */
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/* 1 when fd is ready for events before the deadline. */
static int wait_for(int fd, short events, int64_t deadline)
{
    for (;;) {
        int64_t left = deadline - now_ms();
        if (left <= 0) return 0;
        struct pollfd p = { .fd = fd, .events = events };
        int n = poll(&p, 1, (int)left);
        if (n < 0 && errno == EINTR) continue;
        return n == 1 && (p.revents & events);
    }
}

/* The directory keeps others from offering a socket; the socket must be private too. */
static int trusted_path(const char *dir, const char *path)
{
    struct stat st;
    if (lstat(dir, &st) != 0 || !S_ISDIR(st.st_mode) || st.st_uid != KINDRED_TRUSTED_UID ||
        (st.st_mode & 022))
        return 0;
    return lstat(path, &st) == 0 && S_ISSOCK(st.st_mode) && st.st_uid == KINDRED_TRUSTED_UID &&
           (st.st_mode & 0777) == 0600;
}

static uint32_t exchange(int fd, const struct sockaddr_un *addr, uint32_t uid, int64_t deadline)
{
    if (connect(fd, (const struct sockaddr *)addr, sizeof *addr) != 0) return 0;
    struct ucred cred;
    socklen_t n = sizeof cred;
    if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &n) != 0 || n != sizeof cred ||
        cred.uid != KINDRED_TRUSTED_UID)
        return 0;

    uint8_t nonce[16], msg[KINDRED_MESSAGE_BYTES];
    if (getrandom(nonce, sizeof nonce, GRND_NONBLOCK) != (ssize_t)sizeof nonce) return 0;
    if (!wait_for(fd, POLLOUT, deadline)) return 0;
    int64_t left = deadline - now_ms(); /* after waiting, so the daemon gets the true remainder */
    if (left <= 0) return 0;
    kindred_encode_request(msg, uid, (uint32_t)left, nonce);
    if (send(fd, msg, sizeof msg, MSG_NOSIGNAL) != (ssize_t)sizeof msg) return 0;

    if (!wait_for(fd, POLLIN, deadline)) return 0;
    union { struct cmsghdr align; char room[CMSG_SPACE(sizeof(int))]; } control;
    struct iovec iov = { .iov_base = msg, .iov_len = sizeof msg };
    struct msghdr h = { .msg_iov = &iov, .msg_iovlen = 1,
                        .msg_control = &control, .msg_controllen = sizeof control };
    ssize_t got = recvmsg(fd, &h, MSG_CMSG_CLOEXEC);
    if (got < 0) return 0;
    if (h.msg_controllen != 0) { /* never expected; do not leak a passed descriptor */
        for (struct cmsghdr *c = CMSG_FIRSTHDR(&h); c; c = CMSG_NXTHDR(&h, c))
            if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS)
                for (size_t i = 0; CMSG_LEN((i + 1) * sizeof(int)) <= c->cmsg_len; i++) {
                    int passed;
                    memcpy(&passed, CMSG_DATA(c) + i * sizeof(int), sizeof passed);
                    close(passed);
                }
        return 0;
    }
    if (h.msg_flags & (MSG_TRUNC | MSG_CTRUNC)) return 0;
    if (now_ms() >= deadline) return 0;
    return kindred_decode_reply(msg, (size_t)got, nonce);
}

uint32_t kindred_verify(const char *dir, uint32_t uid, int timeout_ms)
{
    if (timeout_ms < 1 || timeout_ms > 5000) return 0;
    int64_t now = now_ms();
    if (now == INT64_MAX) return 0;
    struct sockaddr_un addr = { .sun_family = AF_UNIX };
    int n = snprintf(addr.sun_path, sizeof addr.sun_path, "%s/verify.sock", dir);
    if (n < 0 || (size_t)n >= sizeof addr.sun_path || !trusted_path(dir, addr.sun_path)) return 0;
    int fd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (fd < 0) return 0;
    uint32_t r = exchange(fd, &addr, uid, now + timeout_ms);
    close(fd);
    return r;
}
