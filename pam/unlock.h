/* Between the lock screen, which runs as the user, and kindred-unlock, which runs as root. The lock
 * screen sends the typed PIN; the answers are single 32-bit words. */
#ifndef KINDRED_UNLOCK_H
#define KINDRED_UNLOCK_H
#include <stdint.h>
#ifndef KINDRED_UNLOCK_SOCKET
#define KINDRED_UNLOCK_SOCKET "/run/kindred/unlock.sock"
#endif
#define UNLOCK_LOOK 0x3ac95e17u   /* the PIN is right, the camera starts */
#define UNLOCK_PAUSED 0x71e60d9bu
/* Afterwards one of the results in client.h. Only KINDRED_MATCH unlocks. A wrong PIN is KINDRED_REFUSED. */
#endif
