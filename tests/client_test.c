/* clang -std=c11 -g -fsanitize=address,undefined tests/client_test.c -o /tmp/client_test
 * Runs the client against good and hostile fake daemons, as an ordinary user. */
#define _GNU_SOURCE
#include <unistd.h>
#define KINDRED_TRUSTED_UID geteuid()
#include "../csrc/client.c"
#undef NDEBUG
#include <assert.h>
#include <dirent.h>
#include <fcntl.h>
#include <stdlib.h>
#include <signal.h>
#include <sys/wait.h>

enum how { GOOD, NO_MATCH, ZERO, NONCE, MAGIC, VERSION, RESERVED, SHORT, LONG, EMPTY, HANGUP, SILENT, LATE, FD, FLIP, HOWS };
static const char *names[] = { "good", "no match", "zero result", "wrong nonce", "wrong magic", "wrong version",
    "reserved word set", "short", "long", "empty", "hangup", "silent", "late", "passed descriptor", "one bit off" };

static void serve(int ls, enum how how)
{
    int c = accept(ls, NULL, NULL);
    uint8_t q[64], a[64] = {0};
    if (recv(c, q, sizeof q, 0) != 32 || how == HANGUP) _exit(0);
    put32(a, REPLY_MAGIC); put32(a + 4, 1); put32(a + 8, KINDRED_MATCH); memcpy(a + 16, q + 16, 16);
    size_t n = 32;
    if (how == NO_MATCH) put32(a + 8, KINDRED_NO_MATCH);
    if (how == ZERO) put32(a + 8, 0);
    if (how == NONCE) a[31] ^= 1;
    if (how == MAGIC) a[0] ^= 1;
    if (how == VERSION) a[4] = 2;
    if (how == RESERVED) a[12] = 1;
    if (how == SHORT) n = 31;
    if (how == LONG) n = 33;
    if (how == EMPTY) n = 0;
    if (how == FLIP) a[8] ^= 1;
    if (how == SILENT) { sleep(2); _exit(0); }
    if (how == LATE) usleep(500000);
    struct iovec iov = { a, n };
    struct msghdr h = { .msg_iov = &iov, .msg_iovlen = 1 };
    union { struct cmsghdr c; char room[CMSG_SPACE(sizeof(int))]; } u = {0};
    if (how == FD) {
        h.msg_control = &u; h.msg_controllen = sizeof u;
        u.c.cmsg_level = SOL_SOCKET; u.c.cmsg_type = SCM_RIGHTS; u.c.cmsg_len = CMSG_LEN(sizeof(int));
        int zero = 0; memcpy(CMSG_DATA(&u.c), &zero, sizeof zero);
    }
    sendmsg(c, &h, MSG_NOSIGNAL);
    _exit(0);
}

static int nfds(void) { int n = 0; DIR *d = opendir("/proc/self/fd"); while (readdir(d)) n++; closedir(d); return n; }

int main(void)
{
    /* The same vectors as protocol.blood. */
    const uint8_t want[32] = { 0x4b,0x4e,0x44,0x51, 1,0,0,0, 0xe8,3,0,0, 0xb8,0x0b,0,0, 0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15 };
    const uint8_t reply[32] = { 0x4b,0x4e,0x44,0x52, 1,0,0,0, 0xc5,0x91,0x3a,0x6d, 0,0,0,0, 0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15 };
    uint8_t got[32];
    kindred_encode_request(got, 1000, 3000, want + 16);
    assert(memcmp(got, want, 32) == 0);
    assert(kindred_decode_reply(reply, 32, want + 16) == KINDRED_MATCH);

    char dir[] = "/tmp/kindred-test-XXXXXX";
    assert(mkdtemp(dir));
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    snprintf(a.sun_path, sizeof a.sun_path, "%s/verify.sock", dir);
    int before = nfds();
    assert(kindred_verify(dir, 1000, 300) == 0); /* no daemon */
    for (int how = 0; how < HOWS; how++) {
        int ls = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
        umask(0177);
        assert(bind(ls, (struct sockaddr *)&a, sizeof a) == 0 && listen(ls, 1) == 0);
        pid_t p = fork();
        if (p < 0) { perror("fork"); return 1; } /* kill(-1) would signal every process */
        if (p == 0) serve(ls, how);
        close(ls);
        int64_t t = now_ms();
        uint32_t r = kindred_verify(dir, 1000, 300);
        t = now_ms() - t;
        uint32_t expect = how == GOOD ? KINDRED_MATCH : how == NO_MATCH ? KINDRED_NO_MATCH : 0;
        int ok = r == expect;
        printf("%-18s %08x %4lld ms %s\n", names[how], r, (long long)t, ok ? "ok" : "WRONG");
        assert(ok && t < 400);
        assert(p > 1);
        kill(p, SIGKILL); waitpid(p, NULL, 0); unlink(a.sun_path);
    }
    /* A listener that never accepts, then untrusted paths around a listening socket. */
    int ls = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
    assert(bind(ls, (struct sockaddr *)&a, sizeof a) == 0 && listen(ls, 1) == 0);
    assert(kindred_verify(dir, 1000, 100) == 0);
    chmod(a.sun_path, 0666); assert(!trusted_path(dir, a.sun_path));
    chmod(a.sun_path, 0600); assert(trusted_path(dir, a.sun_path));
    chmod(dir, 0777); assert(!trusted_path(dir, a.sun_path)); chmod(dir, 0700);
    close(ls); unlink(a.sun_path);
    int f = open(a.sun_path, O_CREAT | O_CLOEXEC, 0600); close(f); assert(!trusted_path(dir, a.sun_path)); unlink(a.sun_path);
    assert(kindred_verify(dir, 1000, 0) == 0 && kindred_verify(dir, 1000, 5001) == 0);
    rmdir(dir);
    assert(nfds() == before);
    puts("PASS");
}
