/* The PIN that goes with the face. Files are root's alone: a hash in PIN_DIR/UID, failures in
 * PIN_RUN/UID until reboot. */
#ifndef KINDRED_PIN_H
#define KINDRED_PIN_H
#include <sys/types.h>

#ifndef KINDRED_PIN_DIR
#define KINDRED_PIN_DIR "/etc/kindred/pins"
#endif
#ifndef KINDRED_PIN_RUN
#define KINDRED_PIN_RUN "/run/kindred-pin"
#endif

enum { PIN_MIN = 6, PIN_MAX = 12 };
enum kindred_pin { PIN_WRONG, PIN_RIGHT, PIN_PAUSED };

/* 6 to 12 digits and nothing else. Anything else typed is a password, and never counted. */
int kindred_pin_shaped(const char *s);
int kindred_pin_exists(uid_t uid);
int kindred_pin_set(uid_t uid, const char *pin); /* 0 or -errno */
int kindred_pin_remove(uid_t uid);
/* Counts the try before checking it. After 5 wrong ones the PIN is off for ten minutes. */
enum kindred_pin kindred_pin_check(uid_t uid, const char *pin);
/* After the right PIN: whoever knows it has nothing left to guess. */
void kindred_pin_clear(uid_t uid);
#endif
