<img src="docs/img/banner.png" alt="Kindred: Blood recognizes its own. An engraved gothic portrait in profile before a red moon, the veins at the temple turning into circuit lines." width="100%">

**Native facial authentication for Linux, written in Blood.** Type a short PIN, look at the camera, and you are in.
No cloud, no account, no pictures kept. It runs in your computer's veins and nowhere else.

> [!WARNING]
> Early and experimental: one person's project, tested on one computer (Bazzite, Fedora 45, KDE Plasma 6.8) with one
> camera, without an independent security audit. A mistake in a login file can lock you out, so keep the way back
> described below.

## In cold blood: the facts

| | |
|---|---|
| **0.8 seconds** | median time from question to match, over ten live checks on one PC |
| **2 factors, always** | your face plus a PIN or a security key. A face alone is never enough |
| **0 pictures saved** | an enrolled face is kept as numbers, readable only by Kindred's own system user and root |
| **0 network** | the camera service is cut off from it by systemd |
| **110 checks** | on the installed package, with real systemd, `sudo` and a locked session |

It needs an infrared camera, the kind sold for "Windows Hello". Ordinary webcams are the wrong blood type: a phone
screen can fool them.

## Circulation: how a check flows

<img src="docs/img/flow.svg" alt="You type the PIN at the lock screen. A root helper checks it. Only then does the camera service look for your face. If both match, the screen opens. Anything else goes to your password." width="100%">

The parts trust each other as little as possible. The lock screen never sees your PIN's hash, the camera service never
sees your PIN, and only a complete yes from both counts. For `sudo` there is no helper: `sudo` is root already and asks
the camera service itself.

## Transfusion: build and install

    models/get.sh               # once: downloads, checks and converts the two models
    packaging/build-rpm.sh      # makes dist/kindred-*.rpm in a Fedora container
    tests/package/run.sh        # blood work: tests that package in containers, without a camera

You need podman, and the toolchain of Blood, Anomaly's pre-alpha language, in `~/.blood`. On Bazzite and other
rpm-ostree systems, install the result and restart:

    rpm-ostree install ./dist/kindred-*.rpm

It adds a system user `kindred` that may use cameras (group `video`), a socket only root can reach, and one
for lock screens that stays off until you switch it on. The service starts when something asks and stops after a quiet
minute. No login setting is touched.

## Give blood: set up your face

    sudo kindred setup          # finds the infrared camera
    sudo kindred add me         # look at the camera
    sudo kindred test           # does it recognise you?
    sudo kindred pin            # choose a PIN of 6 to 12 digits

Most of these ask for your password again, even if `sudo` still remembers it. Nothing about logging in has changed yet.

If something does not work, `sudo kindred doctor` checks every part, without taking a picture, and says what to do.

`doctor` takes your vital signs:

    ok   service       ready
    ok   PIN           set
    off  sudo          does not use Kindred
    ok   lock screen   PIN and face, or the password
    ok   camera        infrared, 340x340, plugged in
    ok   models        in place
    ok   faces         me

## Sworn in: use it for sudo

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

## Out for blood: the KDE lock screen (experimental)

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

## Blood oath: a security key instead of the PIN

Register the key in a file only root can change, not in your home folder:

    pamu2fcfg -u "$USER" | sudo tee -a /etc/u2f_mappings

and use these two lines, always together:

    auth       [success=ignore default=1]   pam_kindred.so face
    auth       sufficient                   pam_u2f.so authfile=/etc/u2f_mappings cue userpresence=1

`pam_kindred.so face` reports the face alone. Never write `sufficient` before it, and delete both lines, not
one, to undo this.

## Clotting: when it steps aside

You are asked for the password as usual if the camera is missing or busy, over SSH, for `sudo`
while the screen is locked, when somebody else is at the desk, or after 5 failed faces or PINs (for ten minutes).

## Bad blood: know the limits

- Kindred cannot tell your terminal from a hidden program already running in your account. Such a
  program could wait until you sit down, but it would also need your PIN.
  The same is true while the screen is locked: it could ask, but an answer given to it does not open the screen.
- Recognition has been tested on very few people and on public photos.
- Tested with a Logitech BRIO only. Others must offer an 8-bit grey picture, and some need extra software to
  switch on their infrared light. Kindred cannot tell an infrared camera from an ordinary grey one, so it
  asks you to choose.
- Works for `sudo` and the KDE lock screen. The login screen after starting the computer is not supported: your
  password there also opens the saved-password wallet.

## Stop the bleeding: remove it

Delete the lines from `/etc/pam.d/sudo` and `/etc/pam.d/kde` first, then remove the package. Your enrolled faces are in
`/var/lib/kindred` and the PINs in `/etc/kindred/pins`.

## Bloodline: licence and credits

Kindred is MIT, see `LICENSE`. The two models are downloaded and not part of this repository: YuNet (MIT) finds the
face and SFace (Apache 2.0) recognises it. Their licences are in `models/`. The banner art was made with AI and shows
an invented person; its lettering is Grenze Gotisch (SIL Open Font License).
