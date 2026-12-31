/* Asks a simulated daemon as an ordinary user: ask DIR UID TIMEOUT_MS. Prints result and time. */
#define _GNU_SOURCE
#include <unistd.h>
#define KINDRED_TRUSTED_UID geteuid()
#include "../csrc/client.c"
#include <stdlib.h>
int main(int argc, char **argv)
{
    if (argc != 4) return 2;
    int64_t t = now_ms();
    uint32_t r = kindred_verify(argv[1], (uint32_t)strtoul(argv[2], NULL, 10), atoi(argv[3]));
    const char *name = r == KINDRED_MATCH ? "MATCH" : r == KINDRED_NO_MATCH ? "NO_MATCH" : r == KINDRED_REFUSED ? "REFUSED"
        : r == KINDRED_BUSY ? "BUSY" : r == KINDRED_UNAVAILABLE ? "UNAVAILABLE" : "nothing";
    printf("%s %lldms\n", name, (long long)(now_ms() - t));
    return r == KINDRED_MATCH ? 0 : 1;
}
