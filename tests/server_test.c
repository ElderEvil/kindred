/* The socket side of the daemon against rude clients. Everything runs in one process. */
#include "../csrc/server.c"
#undef NDEBUG
void kindred_session_unbind(int conn) { (void)conn; } /* session.c is tested on its own */
#include <assert.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>

static char path[64];
static int fds(void)
{
    int n = 0;
    DIR *d = opendir("/proc/self/fd");
    while (readdir(d)) n++;
    closedir(d);
    return n;
}
static int dial(void)
{
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    strcpy(a.sun_path, path);
    int c = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    assert(c >= 0 && connect(c, (struct sockaddr *)&a, sizeof a) == 0);
    return c;
}
static void pass(int c, int count) /* a full-size request with descriptors attached */
{
    char body[32] = {0}, room[CMSG_SPACE(8 * sizeof(int))] = {0};
    struct iovec iov = { body, sizeof body };
    struct msghdr h = { .msg_iov = &iov, .msg_iovlen = 1, .msg_control = room,
                        .msg_controllen = CMSG_SPACE((size_t)count * sizeof(int)) };
    struct cmsghdr *m = CMSG_FIRSTHDR(&h);
    m->cmsg_level = SOL_SOCKET; m->cmsg_type = SCM_RIGHTS; m->cmsg_len = CMSG_LEN((size_t)count * sizeof(int));
    for (int i = 0; i < count; i++) memcpy(CMSG_DATA(m) + (size_t)i * sizeof(int), &c, sizeof c);
    assert(sendmsg(c, &h, 0) == 32);
}
int main(void)
{
    char dir[] = "/tmp/kindred-test-XXXXXX";
    assert(mkdtemp(dir));
    snprintf(path, sizeof path, "%s/s", dir);
    int l = kindred_srv_listen((const uint8_t *)path, strlen(path));
    assert(l >= 0 && kindred_srv_listen((const uint8_t *)path, strlen(path)) == -EADDRINUSE);
    uint8_t in[32], big[64] = {0};
    uint32_t me = geteuid();
    int before = fds();

    for (int round = 0; round < 200; round++) {
        int c = dial();
        switch (round % 7) {
        case 0: send(c, big, 31, 0); break;
        case 1: send(c, big, 33, 0); break;
        case 2: pass(c, 1); break;
        case 3: pass(c, 2); break;
        case 4: pass(c, 8); break;
        case 5: send(c, big, 0, 0); break;
        case 6: break; /* hangs up without a word */
        }
        if (round % 7 == 6) close(c);
        assert(kindred_srv_next(l, 0, 1000, in, 32) == -ETIMEDOUT);
        if (round % 7 != 6) close(c);
    }
    assert(queues[0].n == 0 && fds() == before);
    puts("200 malformed clients: none accepted, no descriptor left open");

    int c = dial();
    send(c, big, 32, 0);
    trusted_uid = me + 1;
    assert(kindred_srv_next(l, 0, 1000, in, 32) == -ETIMEDOUT);
    trusted_uid = me;
    close(c);
    assert(queues[0].n == 0 && fds() == before);
    puts("wrong uid: disconnected");

    int quiet[3];
    for (int i = 0; i < 3; i++) quiet[i] = dial();
    c = dial();
    memset(big, 7, 32);
    send(c, big, 32, 0);
    int64_t t = now_ms();
    int got = kindred_srv_next(l, 1000, 1000, in, 32);
    assert(got >= 0 && in[0] == 7 && now_ms() - t < 50 && queues[0].n == 3);
    assert(!kindred_srv_gone(got) && kindred_srv_finish(got, big, 32) == 0);
    assert(recv(c, in, 32, 0) == 32);
    close(c);
    puts("three silent clients: the fourth is served at once");

    t = now_ms();
    assert(kindred_srv_next(l, 1300, 1000, in, 32) == -ETIMEDOUT && now_ms() - t < 1400);
    assert(queues[0].n == 0 && fds() == before + 3);
    for (int i = 0; i < 3; i++) close(quiet[i]);
    puts("silent clients: dropped after their second");

    c = dial();
    send(c, big, 32, 0);
    got = kindred_srv_next(l, 100, 1000, in, 32);
    close(c);
    assert(kindred_srv_gone(got) && kindred_srv_finish(got, big, 32) == -EIO);
    assert(fds() == before);
    puts("reply to a client that left: reported as failed");

    char first[64];
    strcpy(first, path);
    strcat(path, "2");
    int l2 = kindred_srv_listen((const uint8_t *)path, strlen(path));
    c = dial();
    assert(kindred_srv_next(l2, 0, 1000, in, 32) == -ETIMEDOUT && queues[1].n == 1);
    send(c, big, 32, 0);
    assert(kindred_srv_next(l, 0, 1000, in, 32) == -ETIMEDOUT);
    got = kindred_srv_next(l2, 0, 1000, in, 32);
    assert(got >= 0);
    close(got); close(c); close(l2);
    unlink(path);
    strcpy(path, first);
    puts("two sockets: requests never cross over");
    close(l);
    assert(kindred_srv_next(l, 100, 1000, in, 32) == -EBADF);
    unlink(path); rmdir(dir);
    puts("PASS");
}
