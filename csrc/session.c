/* Session rules for face approval. See the table in docs/DAEMON.md. */
#define _GNU_SOURCE
#include "session.h"
#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

/* From systemd/sd-login.h and sd-bus.h. Declared here because this system ships the library
 * without its headers; libsystemd.so.0 keeps these signatures stable. */
typedef struct sd_bus sd_bus;
typedef struct sd_bus_error sd_bus_error;
extern int sd_pidfd_get_session(int pidfd, char **session);
extern int sd_pidfd_get_unit(int pidfd, char **unit);
extern int sd_pidfd_get_owner_uid(int pidfd, uid_t *uid);
extern int sd_session_get_uid(const char *session, uid_t *uid);
extern int sd_session_get_class(const char *session, char **class_name);
extern int sd_session_is_remote(const char *session);
extern int sd_session_is_active(const char *session);
extern int sd_seat_get_active(const char *seat, char **session, uid_t *uid);
extern int sd_bus_open_system(sd_bus **bus);
extern int sd_bus_set_method_call_timeout(sd_bus *bus, uint64_t usec);
extern int sd_bus_path_encode(const char *prefix, const char *external_id, char **path);
extern int sd_bus_get_property_trivial(sd_bus *bus, const char *dest, const char *path,
                                       const char *interface, const char *member, sd_bus_error *error,
                                       char type, void *out);
extern sd_bus *sd_bus_flush_close_unref(sd_bus *bus);

#ifndef SO_PEERPIDFD
#define SO_PEERPIDFD 77
#endif

static int at_the_desk(const struct kindred_facts *f, uid_t target)
{
    return f->seat_session && f->seat_uid == target && !f->seat_remote;
}

/* The asker is in the target's own local login. */
static int own_login(const struct kindred_facts *f, uid_t target)
{
    if (f->asker_remote || f->asker_uid != target) return 0;
    if (f->asker == KINDRED_CLASS_USER) {
        if (!f->asker_active) return 0;
    } else if (f->asker != KINDRED_CLASS_BACKGROUND) {
        return 0;
    }
    return 1;
}

int kindred_session_allowed(const struct kindred_facts *f, uid_t target)
{
    if (f->lookup_failed || !at_the_desk(f, target)) return 0;
    if (f->asker == KINDRED_CLASS_UNLOCKER) return f->seat_locked != 0;
    return own_login(f, target) && !f->seat_locked;
}

static int class_of(const char *session, enum kindred_class *out)
{
    char *c = NULL;
    int r = sd_session_get_class(session, &c);
    if (r < 0) return r;
    *out = strcmp(c, "user") == 0 ? KINDRED_CLASS_USER
                                    : KINDRED_CLASS_OTHER;
    free(c);
    return 0;
}

static int locked_hint(const char *session, int *out)
{
    sd_bus *bus = NULL;
    char *path = NULL;
    int r = sd_bus_open_system(&bus);
    if (r >= 0) r = sd_bus_set_method_call_timeout(bus, 200000);
    if (r >= 0) r = sd_bus_path_encode("/org/freedesktop/login1/session", session, &path);
    if (r >= 0)
        r = sd_bus_get_property_trivial(bus, "org.freedesktop.login1", path,
                                        "org.freedesktop.login1.Session", "LockedHint", NULL, 'b', out);
    free(path);
    sd_bus_flush_close_unref(bus);
    return r;
}

/* Which sessions the facts were read from: asker's ('-' for none) and seat's. */
struct origin { char asker[64], seat[64]; };

static int keep(char *out, const char *id)
{
    return (size_t)snprintf(out, 64, "%s", id) < 64 ? 0 : -ENAMETOOLONG;
}

/* A system unit, which only root can start. A user's own unit of that name would be reported as
 * user@UID.service instead. */
static int is_unlocker(const char *unit)
{
    static const char start[] = "kindred-unlock@", end[] = ".service";
    size_t n = strlen(unit);
    return n > sizeof start + sizeof end && strncmp(unit, start, sizeof start - 1) == 0 &&
           strcmp(unit + n - (sizeof end - 1), end) == 0;
}

static int gather(int pidfd, struct kindred_facts *f, struct origin *o)
{
    char *s = NULL;
    int r = sd_pidfd_get_session(pidfd, &s);
    if (r == -ENODATA) {
        /* Both answers come from the cgroup path, which an ordinary user cannot choose. Any
         * other unit, such as a system service, stays NONE and is refused. */
        r = sd_pidfd_get_unit(pidfd, &s);
        if (r == -ENODATA) r = 0;
        else if (r < 0) return r;
        else if (is_unlocker(s)) f->asker = KINDRED_CLASS_UNLOCKER;
        else r = sd_pidfd_get_owner_uid(pidfd, &f->asker_uid);
        if (r >= 0 && s && f->asker != KINDRED_CLASS_UNLOCKER) {
            char own[40];
            snprintf(own, sizeof own, "user@%u.service", (unsigned)f->asker_uid);
            if (strcmp(s, own) == 0) f->asker = KINDRED_CLASS_BACKGROUND;
        }
        free(s);
        if (r < 0) return r;
        keep(o->asker, "-");
    } else if (r < 0) {
        return r;
    } else {
        r = class_of(s, &f->asker);
        if (r >= 0) r = keep(o->asker, s);
        if (r >= 0) r = sd_session_get_uid(s, &f->asker_uid);
        if (r >= 0) r = f->asker_remote = sd_session_is_remote(s);
        if (r >= 0) r = f->asker_active = sd_session_is_active(s);
        free(s);
        if (r < 0) return r;
    }

    char *seat = NULL;
    r = sd_seat_get_active("seat0", &seat, &f->seat_uid);
    if (r == -ENXIO || r == -ENODATA) return 0; /* nobody at the desk */
    if (r < 0) return r;
    enum kindred_class c = KINDRED_CLASS_NONE;
    r = class_of(seat, &c);
    f->seat_session = c == KINDRED_CLASS_USER; /* not the greeter or a lock screen session */
    if (r >= 0) r = keep(o->seat, seat);
    if (r >= 0) r = f->seat_remote = sd_session_is_remote(seat);
    if (r >= 0) r = locked_hint(seat, &f->seat_locked);
    free(seat);
    if (r < 0) return r;

    /* These were separate questions. They only describe one moment if the same session is still
     * in front and the asker still exists. */
    uid_t uid = 0;
    seat = NULL;
    r = sd_seat_get_active("seat0", &seat, &uid);
    if (r >= 0 && (strcmp(seat, o->seat) != 0 || uid != f->seat_uid)) r = -ESTALE;
    free(seat);
    if (r < 0) return r;
    struct pollfd p = { .fd = pidfd, .events = POLLIN };
    return poll(&p, 1, 0) == 0 ? 0 : -ESRCH;
}

static int bound_conn = -1;
static struct origin bound;

void kindred_session_unbind(int conn)
{
    if (bound_conn == conn) bound_conn = -1;
}

/* What logind says about the process at the other end of conn. */
static struct kindred_facts look(int conn, struct origin *o)
{
    struct kindred_facts f = {0};
    int pidfd = -1;
    socklen_t n = sizeof pidfd;
    if (getsockopt(conn, SOL_SOCKET, SO_PEERPIDFD, &pidfd, &n) != 0 || pidfd < 0) {
        f.lookup_failed = 1;
        return f;
    }
    if (gather(pidfd, &f, o) < 0) f.lookup_failed = 1;
    close(pidfd);
    return f;
}

/* 1 if the process on the other end of conn may use target's face right now, else 0. The pidfd
 * names the exact process that connected, so a reused pid cannot stand in for it. */
int32_t kindred_srv_allowed(int32_t conn, uint32_t target)
{
    struct origin o = {0};
    struct kindred_facts f = look(conn, &o);
    if (!kindred_session_allowed(&f, target)) {
        fprintf(stderr, "refusing uid %u: %s\n", (unsigned)target,
                f.lookup_failed ? "could not look up the sessions" :
                f.asker == KINDRED_CLASS_UNLOCKER ? (f.seat_locked ? "they are not at the desk" : "the screen is not locked") :
                f.asker_uid != target ? "asked from another user's session" :
                f.asker_remote ? "asked from a remote login" :
                f.asker == KINDRED_CLASS_NONE || f.asker == KINDRED_CLASS_OTHER ? "not asked from a login of theirs" :
                f.asker == KINDRED_CLASS_USER && !f.asker_active ? "asked from a session in the background" :
                !f.seat_session || f.seat_uid != target || f.seat_remote ? "they are not at the desk" :
                "the screen is locked");
        return 0;
    }
    if (bound_conn != conn) {
        bound_conn = conn;
        bound = o;
    }
    return strcmp(bound.asker, o.asker) == 0 && strcmp(bound.seat, o.seat) == 0;
}

int kindred_session_may_unlock(int conn, uid_t uid)
{
    struct origin o = {0};
    struct kindred_facts f = look(conn, &o);
    if (f.lookup_failed || !own_login(&f, uid) || !at_the_desk(&f, uid) || !f.seat_locked) return 0;
    if (bound_conn != conn) {
        bound_conn = conn;
        bound = o;
    }
    return strcmp(bound.asker, o.asker) == 0 && strcmp(bound.seat, o.seat) == 0;
}
