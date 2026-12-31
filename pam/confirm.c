/* Asks for the password of the person who ran sudo, even if sudo still remembers it. Exit 0 if right.
 * Protects a terminal left open. It does not protect against root, which can edit the files. */
#include <errno.h>
#include <pwd.h>
#include <security/pam_appl.h>
#include <security/pam_misc.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

int main(void)
{
    if (geteuid() != 0) return 1;
    const char *id = getenv("SUDO_UID");
    if (!id) return 0; /* a root login: there is nobody else's password to ask for */
    char *end;
    errno = 0;
    unsigned long uid = strtoul(id, &end, 10);
    struct passwd *p = errno || end == id || *end ? NULL : getpwuid((uid_t)uid);
    if (!p) return 1;
    if (p->pw_uid == 0) return 0;
    fprintf(stderr, "Confirm it is you, %s.\n", p->pw_name);
    struct pam_conv conv = { misc_conv, NULL };
    pam_handle_t *h = NULL;
    int r = pam_start("kindred-manage", p->pw_name, &conv, &h);
    if (r == PAM_SUCCESS) r = pam_authenticate(h, PAM_DISALLOW_NULL_AUTHTOK);
    if (r == PAM_SUCCESS) r = pam_acct_mgmt(h, 0);
    if (h) pam_end(h, r);
    if (r != PAM_SUCCESS) fprintf(stderr, "That was not right.\n");
    return r != PAM_SUCCESS;
}
