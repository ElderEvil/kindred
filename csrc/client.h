/* Asks kindredd whether the person at the camera is a given user. */
#ifndef KINDRED_CLIENT_H
#define KINDRED_CLIENT_H
#include <stddef.h>
#include <stdint.h>

#define KINDRED_MESSAGE_BYTES 32
#define KINDRED_MATCH 0x6d3a91c5u
#define KINDRED_NO_MATCH 0x92c56e3au
#define KINDRED_REFUSED 0x1be7485du
#define KINDRED_BUSY 0xe418b7a2u
#define KINDRED_UNAVAILABLE 0x57a20cf6u

/* Exactly KINDRED_MATCH if the daemon confirmed uid within timeout_ms (1 to 5000).
 * Anything else, including 0, is not a match. dir is the socket's directory. */
uint32_t kindred_verify(const char *dir, uint32_t uid, int timeout_ms);

/* For kindred_verify and its tests. */
void kindred_encode_request(uint8_t out[KINDRED_MESSAGE_BYTES], uint32_t uid,
                            uint32_t wait_ms, const uint8_t nonce[16]);
/* One of the five results above from a well-formed reply to this nonce, otherwise 0. */
uint32_t kindred_decode_reply(const uint8_t *buf, size_t len, const uint8_t nonce[16]);
#endif
