/* try_pam SERVICE USER ANSWER...: one PAM login without a terminal, as a lock screen does it. */
#include <security/pam_appl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static char **answers; static int asked;
static int talk(int n, const struct pam_message **m, struct pam_response **r, void *x)
{
    (void)x; *r = calloc((size_t)n, sizeof **r);
    for (int i = 0; i < n; i++) {
        printf("[%s]", m[i]->msg);
        if (m[i]->msg_style > PAM_PROMPT_ECHO_ON) continue;
        asked++;
        if (!*answers) return PAM_CONV_ERR;
        r[0][i].resp = strdup(*answers++);
    }
    return PAM_SUCCESS;
}
int main(int c, char **v)
{
    (void)c; answers = v + 3; struct pam_conv conv = { talk, NULL }; pam_handle_t *h;
    if (pam_start(v[1], v[2], &conv, &h)) return 2;
    int r = pam_authenticate(h, 0); if (!r) r = pam_setcred(h, PAM_REFRESH_CRED);
    printf(" asked %d %s\n", asked, r ? "LOCKED" : "UNLOCKED"); pam_end(h, r); return r != 0;
}
