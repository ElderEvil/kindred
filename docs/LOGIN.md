# Logging in with Kindred

Three ways to use it, each a line or two in a login file. **A mistake here can lock you out**, so read a section to its
end before you start. No puns on this page.

First set up your face and PIN, as the README says.

## sudo

`sudo kindred test` must say "recognised" first: it asks the same service in the same way as `sudo` will.

Open a second terminal, run `sudo -s` there, and leave it open until the three tests below have passed. If
anything goes wrong, undo the change from it.

Look at `/etc/pam.d/sudo` and the files it includes first. A `sufficient` line skips every `auth` line after
it. On a normal desktop that is only the password. If yours has more, such as a one-time code or `pam_faillock
preauth`, put the new line after those. Then add:

    auth       sufficient   pam_kindred.so

`sudo` now asks "PIN and face, or password:". Type the PIN and look at the camera, or type your
password as always. A password that is itself 6 to 12 digits long is taken for a PIN first; just type it
again when asked. Change only `/etc/pam.d/sudo`, never a shared file such as `system-auth`.

Now test in the first terminal. `-k` matters: without it `sudo` may remember you and check nothing.

    sudo -k id -u     # the right PIN and your face: prints 0
    sudo -k id -u     # a wrong PIN, then your password when asked: prints 0
    sudo -k id -u     # only your password: prints 0

Unplug the camera and try the PIN once more: it must go on to the password. Only then close the root
terminal. To undo everything, delete the line.

## The KDE lock screen (experimental)

Do this after `sudo` works. It has opened a real KDE 6.8 lock screen, but on one computer only, so treat your first
try as a test.

As with `sudo`, read `/etc/pam.d/kde` and the files it includes first. A `sufficient` line skips every `auth` line
after it. If your system requires more than a password there (a one-time code, `pam_faillock preauth`), put the line
after those; if they are mixed into the password file, do not use Kindred here.

1. Prepare a way back. Press Ctrl+Alt+F3, log in, run `sudo -s` and then `loginctl`. Note the session number of your
   desktop (the one on `seat0` that is not `tty3`). Return to the desktop, usually Ctrl+Alt+F1 or F2. While
   that console is open, anyone at the keyboard can get past your lock screen: stay at the computer.
2. Switch on the helper: `sudo systemctl enable --now kindred-unlock.socket`
3. In `/etc/pam.d/kde`, put this line after every required check and before the password. If that is impossible
   without editing a shared file, stop. On a plain Fedora it is the first `auth` line:

       auth       sufficient   pam_kindred.so unlock

4. Lock the screen and try: the PIN, Enter, and a look at the camera; only your password; a wrong PIN and then
   your password.

5. Whatever the result, go back to Ctrl+Alt+F3 and type `exit` twice, until it asks for a login again.

If it will not unlock, press Ctrl+Alt+F3, delete the line and run `loginctl unlock-session NUMBER` there. To undo
everything, delete the line and run `sudo systemctl disable --now kindred-unlock.socket`.

There is one box and one answer. Whatever does not unlock is also tried as your password: a wrong PIN, a
right PIN with a face that was not recognised, or a camera that is missing. If your system uses `pam_faillock`, each
counts as one wrong password. Do not use the `kde-face` slot: it is for a face alone, which Kindred does not offer.

## On Arch

Read the section above for what you are setting up first, then use these lines instead of its own. Arch locks an account
after three wrong passwords, and that check is inside the shared file `system-auth`. Kindred's line alone would skip it,
so the check goes in front. Keep every line that is already there: without the `include` line below them, these lines
would let anyone in.

Switch the service on first: `sudo systemctl enable --now kindred.socket`

**sudo:** in `/etc/pam.d/sudo`, directly above `auth include system-auth`:

    auth       required     pam_faillock.so preauth
    auth       required     pam_env.so
    auth       sufficient   pam_kindred.so

and directly above `account include system-auth`, so that getting in also forgets earlier wrong passwords:

    account    required     pam_faillock.so

**The KDE lock screen:** Arch keeps its file in `/usr/lib/pam.d`, where updates replace it. Your own copy counts
instead. If `/etc/pam.d/kde` already exists, somebody set it up on purpose: stop here. Otherwise:

    test -e /etc/pam.d/kde && echo STOP || sudo cp /usr/lib/pam.d/kde /etc/pam.d/kde

In the copy, directly above `auth include system-local-login`:

    auth       required     pam_shells.so
    auth       requisite    pam_nologin.so
    auth       required     pam_faillock.so preauth
    auth       required     pam_env.so
    auth       sufficient   pam_kindred.so unlock

Three wrong PINs there lock the account like three wrong passwords, normally for ten minutes. Unlocking with Kindred does
not forget earlier wrong ones; unlocking with the password does. To undo it, delete the `/etc/pam.d/kde` you made.

`sudo kindred doctor` checks that the account lock is not skipped. These lines are tested in a container only, not on a
real Arch desktop. A security key instead of the PIN works for `sudo`
only: there, the two lines below take the place of the `pam_kindred.so` line, and the others stay.

## A security key instead of the PIN

For `sudo` only, not for the lock screen. Register the key in a file only root can change, not in your home folder:

    pamu2fcfg -u "$USER" | sudo tee -a /etc/u2f_mappings

and use these two lines, always together:

    auth       [success=ignore default=1]   pam_kindred.so face
    auth       sufficient                   pam_u2f.so authfile=/etc/u2f_mappings cue userpresence=1

`pam_kindred.so face` reports the face alone. Never write `sufficient` before it, and delete both lines, not
one, to undo this.
