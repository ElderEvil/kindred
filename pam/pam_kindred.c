/* PAM module: face plus a second factor.
 *
 *   auth sufficient pam_kindred.so
 *       Asks once. A PIN followed by a matching face succeeds. Anything that is not 6 to 12 digits is
 *       handed on as the password, so nobody is asked twice. The face alone or the PIN alone is never enough.
 *
 *   auth [success=ignore default=1] pam_kindred.so face
 *   auth sufficient pam_u2f.so authfile=/etc/u2f_mappings cue userpresence=1
 *       Only checks the face, without asking, for use together with another module such as a security
 *       key. Never use `face` with `sufficient`: a printed photo might pass.
 *
 *   auth sufficient pam_kindred.so unlock
 *       For the lock screen, which runs as the user: PIN and face through kindred-unlock. Whatever does not
 *       unlock is tried as the password, so there is one prompt and one failure, never a second question.
 *
 * Everything that goes wrong leads on to the password. */
#define _GNU_SOURCE
#include "../csrc/client.h"
#include "pin.h"
#include "unlock.h"
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <errno.h>
#include <pwd.h>
#include <security/pam_ext.h>
#include <security/pam_modules.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <syslog.h>
#include <unistd.h>

#ifndef KINDRED_SOCKET_DIR
#define KINDRED_SOCKET_DIR "/run/kindred"
#endif
#ifndef KINDRED_STORE_DIR
#define KINDRED_STORE_DIR "/var/lib/kindred"
#endif
#define WAIT_MS 4000

static int see(pam_handle_t *pamh, uid_t uid)
{
    pam_info(pamh, "Look at the camera.");
    uint32_t r = kindred_verify(KINDRED_SOCKET_DIR, uid, WAIT_MS);
    if (r == KINDRED_MATCH) return PAM_SUCCESS;
    pam_info(pamh, "%s", r == KINDRED_NO_MATCH ? "Face not recognised." :
                         r == KINDRED_BUSY ? "The camera is busy." :
                         r == KINDRED_REFUSED ? "Face check refused." : "Face check not available.");
    pam_syslog(pamh, LOG_NOTICE, "face check for uid %u: %08x", (unsigned)uid, r);
    return PAM_AUTH_ERR;
}

/* The PIN goes only to a socket that root made. */
static int unlock(pam_handle_t *pamh, const char *pin)
{
    struct sockaddr_un a = { .sun_family = AF_UNIX, .sun_path = KINDRED_UNLOCK_SOCKET };
    struct ucred who;
    socklen_t n = sizeof who;
    struct timeval limit = { .tv_sec = 1 };
    int ok = 0, fd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
    if (fd < 0) return 0;
    size_t len = strlen(pin);
    if (setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof limit) || connect(fd, (struct sockaddr *)&a, sizeof a) ||
        getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &who, &n) || n != sizeof who || who.uid != 0 ||
        send(fd, pin, len, MSG_NOSIGNAL) != (ssize_t)len)
        goto out;
    for (int looking = 0;;) {
        uint32_t word[2] = {0};
        struct pollfd p = { .fd = fd, .events = POLLIN };
        if (poll(&p, 1, looking ? WAIT_MS + 1000 : 3000) != 1) break;
        if (recv(fd, word, sizeof word, MSG_DONTWAIT) != (ssize_t)sizeof word[0]) break;
        if (word[0] == UNLOCK_LOOK && !looking) {
            looking = 1;
            pam_info(pamh, "Look at the camera.");
            continue;
        }
        if (looking && word[0] == KINDRED_MATCH) ok = 1;
        else if (word[0] == UNLOCK_PAUSED) pam_info(pamh, "The PIN is paused. Use your password.");
        else if (looking) pam_info(pamh, "%s", word[0] == KINDRED_NO_MATCH ? "Face not recognised." : "Face check not available.");
        break;
    }
out:
    close(fd);
    return ok;
}

static int enrolled(uid_t uid)
{
    char path[128];
    snprintf(path, sizeof path, "%s/%u.knd", KINDRED_STORE_DIR, (unsigned)uid);
    /* Not access(): under sudo the real uid is still the user's. */
    struct stat st;
    return stat(path, &st) == 0;
}

static void forget(char *s)
{
    if (!s) return;
    explicit_bzero(s, strlen(s));
    free(s);
}

int pam_sm_authenticate(pam_handle_t *pamh, int flags, int argc, const char **argv)
{
    (void)flags;
    int face_only = argc == 1 && strcmp(argv[0], "face") == 0;
    int unlocking = argc == 1 && strcmp(argv[0], "unlock") == 0;
    if (argc > 1 || (argc == 1 && !face_only && !unlocking)) {
        pam_syslog(pamh, LOG_ERR, "unknown option; not used");
        return PAM_IGNORE;
    }
    const int skip = face_only ? PAM_AUTHINFO_UNAVAIL : PAM_IGNORE;
    const void *rhost = NULL, *typed = NULL;
    const char *user = NULL;
    if ((!unlocking && geteuid() != 0) || pam_get_item(pamh, PAM_RHOST, &rhost) != PAM_SUCCESS || (rhost && *(const char *)rhost))
        return skip;
    if (pam_get_user(pamh, &user, NULL) != PAM_SUCCESS || !user) return skip;

    struct passwd pw, *found = NULL;
    char room[16384];
    if (getpwnam_r(user, &pw, room, sizeof room, &found) || !found || pw.pw_uid == 0) return skip;
    uid_t uid = pw.pw_uid;
    if (unlocking) {
        /* Only the lock screen of the person themselves. What they enrolled is hidden from here. */
        if (geteuid() != uid) return skip;
    } else {
        if (!enrolled(uid)) return skip;
        if (face_only) return see(pamh, uid);
        if (!kindred_pin_exists(uid)) return skip;
    }
    /* An earlier module already has the password. */
    if (pam_get_item(pamh, PAM_AUTHTOK, &typed) != PAM_SUCCESS || typed) return skip;
    char *answer = NULL;
    if (pam_prompt(pamh, PAM_PROMPT_ECHO_OFF, &answer, "PIN and face, or password: ") != PAM_SUCCESS || !answer) {
        forget(answer);
        return PAM_IGNORE;
    }
    int r = PAM_IGNORE;
    if (unlocking) {
        if (kindred_pin_shaped(answer) && unlock(pamh, answer)) r = PAM_SUCCESS;
        else pam_set_item(pamh, PAM_AUTHTOK, answer);
    } else if (*answer) {
        if (!kindred_pin_shaped(answer)) {
            /* Not a PIN, so it is the password: the next module takes it without asking again. */
            pam_set_item(pamh, PAM_AUTHTOK, answer);
        } else {
            /* A wrong PIN is never tried as a password: that could count against the account in
             * pam_faillock. The next module asks. A password of 6 to 12 digits is typed there. */
            r = PAM_AUTH_ERR;
            switch (kindred_pin_check(uid, answer)) {
            case PIN_RIGHT:
                kindred_pin_clear(uid);
                r = see(pamh, uid);
                break;
            case PIN_PAUSED:
                pam_error(pamh, "The PIN is paused after too many tries. Use your password.");
                break;
            case PIN_WRONG:
                pam_error(pamh, "Wrong PIN. Use your password.");
                break;
            }
        }
    }
    forget(answer);
    return r;
}

int pam_sm_setcred(pam_handle_t *pamh, int flags, int argc, const char **argv)
{
    (void)pamh; (void)flags; (void)argc; (void)argv;
    return PAM_SUCCESS;
}
