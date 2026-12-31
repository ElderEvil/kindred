/* kindred-unlock: started by systemd for one lock screen at a time, with the connection as stdin. Whose
 * PIN and face it checks comes from the kernel, never from the message. */
#define _GNU_SOURCE
#include "../csrc/client.h"
#include "../csrc/session.h"
#include "pin.h"
#include "unlock.h"
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>

static int answer(uint32_t word)
{
    return send(0, &word, sizeof word, MSG_NOSIGNAL) == (ssize_t)sizeof word;
}

int main(void)
{
    struct ucred who;
    socklen_t n = sizeof who;
    if (getsockopt(0, SOL_SOCKET, SO_PEERCRED, &who, &n) || n != sizeof who || who.uid == 0) return 1;
    char pin[PIN_MAX + 2] = {0};
    struct pollfd p = { .fd = 0, .events = POLLIN };
    if (poll(&p, 1, 1000) != 1) return 1;
    ssize_t got = recv(0, pin, sizeof pin - 1, MSG_DONTWAIT | MSG_TRUNC);
    /* First the session, so that a PIN cannot be tried here while the desktop is in use. */
    if (got <= 0 || got > PIN_MAX || strlen(pin) != (size_t)got || !kindred_pin_shaped(pin) || !kindred_session_may_unlock(0, who.uid)) {
        explicit_bzero(pin, sizeof pin);
        answer(KINDRED_REFUSED);
        return 0;
    }
    if (!kindred_pin_exists(who.uid)) {
        explicit_bzero(pin, sizeof pin);
        answer(KINDRED_UNAVAILABLE);
        return 0;
    }
    enum kindred_pin r = kindred_pin_check(who.uid, pin);
    explicit_bzero(pin, sizeof pin);
    if (r != PIN_RIGHT) {
        fprintf(stderr, "uid %u: %s\n", (unsigned)who.uid, r == PIN_PAUSED ? "PIN paused" : "wrong PIN");
        answer(r == PIN_PAUSED ? UNLOCK_PAUSED : KINDRED_REFUSED);
        return 0;
    }
    kindred_pin_clear(who.uid);
    if (!answer(UNLOCK_LOOK)) return 0;
    uint32_t v = kindred_verify("/run/kindred", who.uid, 4000);
    /* The camera took seconds. The same screen must still be locked and waiting. */
    if (v == KINDRED_MATCH && !kindred_session_may_unlock(0, who.uid)) v = KINDRED_REFUSED;
    fprintf(stderr, "uid %u: %s\n", (unsigned)who.uid, v == KINDRED_MATCH ? "unlocked" : "face not accepted");
    answer(v);
    return 0;
}
