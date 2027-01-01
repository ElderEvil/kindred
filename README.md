<img src="docs/img/banner.png" alt="Kindred: Blood recognizes its own. An engraved gothic portrait in profile before a red moon, the veins at the temple turning into circuit lines." width="100%">

**Native facial authentication for Linux, written in Blood.** Type a short PIN, look at the camera, and you are in.
No cloud, no online account, no pictures kept. It runs in your computer's veins and nowhere else.

[Install](#transfusion-install) · [Log in with it](docs/LOGIN.md) · [What is tested](#blood-type-what-has-been-tested) · [Security](SECURITY.md) · [Releases](https://github.com/ElderEvil/kindred/releases)

> [!WARNING]
> Early and experimental: one person's project, tested on one computer (Bazzite, Fedora 45, KDE Plasma 6.8) with one
> camera, without an independent security audit. A mistake in a login file can lock you out, so follow
> [docs/LOGIN.md](docs/LOGIN.md) step by step.

## In cold blood: the facts

- **Never your face alone.** It always takes a PIN or a security key as well.
- **0.8 seconds** from question to match: the median of ten live checks on one PC.
- **No pictures saved, no network.** A face is kept as numbers only Kindred's own system user and root can read.
- **Your password stays the way in** when the camera is missing or busy, over SSH, or for ten minutes after five
  failures. Your system's own lockout rules still apply: a failed try at the lock screen can count as a wrong password.

- **The rules are checked in every reachable state** of two small models: one runs the real code that limits face
  attempts, the other is a hand-written copy of the PIN-and-face steps with three tries at once. Time moves in steps of
  minutes, and the camera, the face recognition and the C code itself are not covered.

<img src="docs/img/flow.svg" alt="You type the PIN at the lock screen. A root helper checks it. Only then does the camera service look for your face. If both match, the screen opens. Anything else goes to your password." width="100%">

## Transfusion: install

You need an infrared camera, the kind sold for "Windows Hello". Download the package from
[Releases](https://github.com/ElderEvil/kindred/releases). It is for Fedora 45 on x86_64, and not signed.

    sudo dnf install ./kindred-*.rpm        # Fedora
    rpm-ostree install ./kindred-*.rpm      # Bazzite and other rpm-ostree systems, then restart

This adds a system user `kindred` that may use cameras (group `video`), a socket only root can reach, and one for lock
screens that stays off until you switch it on. No login setting is touched.

## Give blood: set up your face

    sudo kindred setup          # finds the infrared camera
    sudo kindred add me         # look at the camera
    sudo kindred test           # does it recognise you?
    sudo kindred pin            # choose a PIN of 6 to 12 digits
    sudo kindred doctor         # vital signs: checks every part and says what to fix

## Sworn in: use it to log in

Follow **[docs/LOGIN.md](docs/LOGIN.md)** for `sudo`, the KDE lock screen, or a security key instead of the PIN. You add
the line yourself, with a way back open in case it goes wrong. The login screen after starting the computer is not
supported.

## Blood type: what has been tested

| | |
|---|---|
| KDE Plasma 6.8 lock screen, on Bazzite | works, on one PC |
| `sudo` | works in Fedora 45 containers, not yet used on a real desktop |
| Logitech BRIO | works |
| Arch | package works in containers, no real desktop yet |
| Other infrared cameras, other distributions | not tested |
| Different people | very few, plus public photos |
| Printed photos | not tested; a good one might pass the face check |
| Phone screens | no reliable result. In one early, badly controlled test a video was accepted once |

## Bad blood: know the limits

- A hidden program already running in your account could ask for your face too, but it would also need your PIN.
- Kindred cannot tell an infrared camera from an ordinary grey one, which a phone screen can fool. It asks you to choose.
- Some cameras need extra software to switch on their infrared light.

## Lab work: build it yourself

    models/get.sh               # once: downloads, checks and converts the two models
    packaging/build-rpm.sh      # makes dist/kindred-*.rpm in a Fedora container
    tests/package/run.sh        # tests that package in containers, without a camera

You need podman, and the toolchain of Blood, Anomaly's pre-alpha language, in `~/.blood`. `blood test` runs the unit
tests and the rule checks in `rules_tests.blood`.

Or paste this into your coding agent. It builds and tests only; do the login files yourself, with
[docs/LOGIN.md](docs/LOGIN.md):

```text
Clone https://github.com/ElderEvil/kindred, read its README, then build it and run its tests. Do not install it or change any login file.
```

## Stop the bleeding: remove it

Delete the lines from `/etc/pam.d/sudo` and `/etc/pam.d/kde` first, then remove the package. Your enrolled faces are in
`/var/lib/kindred` and the PINs in `/etc/kindred/pins`.

## Bloodline: licence and credits

Kindred is MIT, see `LICENSE`. The two models are downloaded and not part of this repository: YuNet (MIT) finds the
face and SFace (Apache 2.0) recognises it. Their licences are in `models/`. The banner art was made with AI and shows
an invented person; its lettering is Grenze Gotisch (SIL Open Font License).
