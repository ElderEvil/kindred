/* clang ... tests/session_test.c /usr/lib64/libsystemd.so.0. Tests every combination of facts, then prints
 * what logind says about this process (read only). */
#include "../csrc/session.c"
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <sys/un.h>
#include <sys/wait.h>
int main(void)
{
    int allowed = 0, total = 0;
    for (int failed = 0; failed < 2; failed++) for (int cls = 0; cls < 5; cls++) for (int mine = 0; mine < 2; mine++)
    for (int remote = 0; remote < 2; remote++) for (int active = 0; active < 2; active++) for (int seat = 0; seat < 2; seat++)
    for (int seat_mine = 0; seat_mine < 2; seat_mine++) for (int seat_remote = 0; seat_remote < 2; seat_remote++) for (int locked = 0; locked < 2; locked++) {
        struct kindred_facts f = { failed, cls, mine ? 1000 : 1001, remote, active, seat, seat_mine ? 1000 : 1001, seat_remote, locked };
        int desk = !failed && seat && seat_mine && !seat_remote;
        int want = desk && (cls == KINDRED_CLASS_UNLOCKER ? locked : mine && !remote && !locked &&
                   ((cls == KINDRED_CLASS_USER && active) || cls == KINDRED_CLASS_BACKGROUND));
        assert(kindred_session_allowed(&f, 1000) == want);
        allowed += want; total++;
    }
    struct kindred_facts none = {0};
    assert(!kindred_session_allowed(&none, 0)); /* cleared memory is not permission, even for root */
    printf("%d of %d combinations allowed\n", allowed, total);

    assert(is_unlocker("kindred-unlock@3-41-0.service") && !is_unlocker("kindred-unlock@.service"));
    assert(!is_unlocker("user@1000.service") && !is_unlocker("kindred-unlock.service") && !is_unlocker("xkindred-unlock@3-41-0.service"));
    int p[2];
    assert(socketpair(AF_UNIX, SOCK_SEQPACKET, 0, p) == 0);
    int pidfd = -1; socklen_t n = sizeof pidfd;
    assert(getsockopt(p[0], SOL_SOCKET, SO_PEERPIDFD, &pidfd, &n) == 0);
    struct kindred_facts f = {0};
    struct origin o = {0};
    int r = gather(pidfd, &f, &o);
    printf("here: lookup %d class %d uid %d remote %d active %d | seat %d uid %d remote %d locked %d\n", r, f.asker,
           (int)f.asker_uid, f.asker_remote, f.asker_active, f.seat_session, (int)f.seat_uid, f.seat_remote, f.seat_locked);
    printf("allowed for me: %d, for another uid: %d, on a bad descriptor: %d\n", kindred_srv_allowed(p[0], geteuid()),
           kindred_srv_allowed(p[0], geteuid() + 1), kindred_srv_allowed(-1, geteuid()));
    if (kindred_srv_allowed(p[0], geteuid())) {
        assert(!kindred_session_may_unlock(p[0], geteuid())); /* it is not locked */
        strcpy(bound.seat, "other"); /* as if the first look had seen another session */
        assert(!kindred_srv_allowed(p[0], geteuid()));
        kindred_session_unbind(p[0]);
        assert(kindred_srv_allowed(p[0], geteuid()));
        puts("a change of session during the attempt: refused");
    }
    /* A process that has exited cannot be approved. */
    int q[2];
    assert(socketpair(AF_UNIX, SOCK_SEQPACKET, 0, q) == 0);
    int ls = socket(AF_UNIX, SOCK_SEQPACKET, 0);
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    socklen_t al = sizeof(sa_family_t); /* autobind: an unnamed abstract address */
    assert(bind(ls, (struct sockaddr *)&a, al) == 0 && listen(ls, 1) == 0);
    al = sizeof a;
    assert(getsockname(ls, (struct sockaddr *)&a, &al) == 0);
    pid_t child = fork();
    assert(child >= 0);
    if (child == 0) {
        int c = socket(AF_UNIX, SOCK_SEQPACKET, 0);
        _exit(connect(c, (struct sockaddr *)&a, al) != 0);
    }
    int st, conn = accept(ls, NULL, NULL);
    assert(waitpid(child, &st, 0) == child && st == 0);
    assert(!kindred_srv_allowed(conn, geteuid()));
    puts("an asker that has exited: refused");
    puts("PASS");
}
