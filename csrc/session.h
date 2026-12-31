#ifndef KINDRED_SESSION_H
#define KINDRED_SESSION_H
#include <stdint.h>
#include <sys/types.h>

/* Where the asking process lives. BACKGROUND: in no session, but under the user's own service
 * manager (user@UID.service), which is where KDE and GNOME start applications. UNLOCKER: our own
 * kindred-unlock@.service, asking for a lock screen it has checked itself. */
enum kindred_class { KINDRED_CLASS_NONE, KINDRED_CLASS_USER, KINDRED_CLASS_BACKGROUND, KINDRED_CLASS_OTHER, KINDRED_CLASS_UNLOCKER };

/* What logind says, gathered first and judged separately so every case can be tested. */
struct kindred_facts {
    int lookup_failed;           /* any error, anywhere */
    enum kindred_class asker;    
    uid_t asker_uid;             /* owner of that session or manager */
    int asker_remote, asker_active;
    int seat_session;            /* seat0 has an active session of class user */
    uid_t seat_uid;
    int seat_remote, seat_locked;
};

/* 1 only if every rule in docs/DAEMON.md holds. */
int kindred_session_allowed(const struct kindred_facts *f, uid_t target);

/* 1 if the process at the other end of conn belongs to uid's desktop, which is in front and locked.
 * Asked again about the same conn, it must also be the same session as the first time. */
int kindred_session_may_unlock(int conn, uid_t uid);

/* The first approval of a connection fixes who asked from where and which desktop session was
 * in front. Later ones must find the same. Called when the connection closes. */
void kindred_session_unbind(int conn);
#endif
