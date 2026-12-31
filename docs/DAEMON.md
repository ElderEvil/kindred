# Milestone 4 design: the daemon

Status: revised after Codex QA (approved with changes). Nothing here is installed. No PAM file changes before milestone 6.

## Processes

| Process | Runs as | Does |
|---|---|---|
| `kindredd` | its own system user `kindred`, not root | owns the camera, models and store; answers yes or no |
| `pam_kindred.so` | root, inside `sudo`; the lock screen is not supported yet | small C client, no Blood runtime |
| `kindred` | root through `sudo`, for management only | enroll, list, remove |

A crash or trap in the daemon closes the connection. The client reads that as "no answer" and
PAM goes on to the password.

## Sockets

Created by systemd socket units in `/run/kindred/`, root-owned, mode 0755. Type `SOCK_SEQPACKET`,
both sockets root-owned with mode 0600. Ordinary processes cannot ask directly. They still can
indirectly, by running `sudo`, so the limits below are per target user and cover that.

| Socket | Accepts |
|---|---|
| `verify.sock` | VERIFY |
| `manage.sock` | ENROLL, LIST, REMOVE |

- The client checks the directory (real, root-owned, not writable by others) and the socket (a
  socket, root-owned, mode 0600) separately, then that `SO_PEERCRED` reports uid 0. That names
  who called `listen`, which is systemd, and not the worker; the protected directory is what
  keeps others from offering a socket there.
- The daemon checks each inherited descriptor (type, listening, bound path) and gives each
  socket its own handler. A management message on `verify.sock` is malformed, and the reverse.
- It checks `SO_PEERCRED` on every accepted connection again and drops anything but uid 0.

## Protocol

One request and one reply per connection, 32 bytes each, little-endian. See `protocol.blood` and
`csrc/client.c`; both test the same byte vectors.

- VERIFY request: magic, version, target uid, time allowed in ms (1 to 5000), 16 random bytes.
- Reply: magic, version, result, a zero word, the same 16 bytes.
- Results are distinct nonzero words. The client returns success only for a reply of exactly 32
  bytes with the right magic, version, zero word and random bytes, and exactly MATCH.
- Both sides refuse short, long or truncated packets and any ancillary data.
- The daemon turns the allowed time into an absolute monotonic deadline on receipt. Every wait gets
  the time remaining. A result that arrives late is discarded, even a match.
- Only frames whose capture timestamp is after the request arrived, and not in the future, are
  used. The camera must report the monotonic clock. Nothing is kept
  from one connection to the next.
- The daemon decides 150 ms before the allowed time ends (half the time if that is shorter), so
  its answer still reaches the client.
- Opening the camera blocks the daemon for up to a second, so BUSY can take that long.
- A closed connection cancels the attempt. The daemon checks between frames and once more right
  before it sends MATCH or commits an enrollment.
- The client has its own deadline and does not rely on the daemon's.

## Who may ask

- Only uid 0, for the uid whose password `sudo` would ask for.
- Where the asking process lives decides. The kernel names the exact process that connected
  (`SO_PEERPIDFD`), and libsystemd reads its place from its cgroup:

  | The asker is in | Answer |
  |---|---|
  | Lookup failed, or the process is gone | refuse |
  | A remote session (SSH) | refuse, whoever is at the desk |
  | A local session of class `user`, owned by the target | allowed if active |
  | No session, but the target's own service manager, `user@UID.service` exactly (Konsole here) | go by the target's seat, below |
  | Neither, such as a system service | refuse |
  | Anything else, or another user's | refuse |

- In every allowed case the target must also have the active, unlocked, local session on `seat0`.
- Both are looked up again right before MATCH, after the camera has closed, so switching user or locking mid-attempt refuses.
  The later answer must name the same sessions as the first, the front session must not change
  while it is being read, and the asking process must still be running.
- The PAM module also refuses when `PAM_RHOST` is set.
- **Known gap, to be accepted or not by the user before milestone 6.** On this desktop Konsole
  runs under `user@1000.service` and in no logind session (checked 2026-12-31), exactly like a
  process an SSH intruder starts with `systemd-run --user`. The two cannot be told apart. So an
  intruder who already controls the account could wait until the user sits down and trigger face
  approval of their own `sudo`. Such an intruder can also steal the password, by replacing the
  user's shell or `sudo` command, but the face makes it quicker and quieter. `sshd` is running
  on this machine.
- **Lock screen: deferred.** It runs as the user, so it would need a public socket, and nothing
  proves that a process of that user is the real lock screen. It needs its own design and review.

## Limits

- One attempt at a time, at most eight clients that have not sent their request, each with
  one second to do so and none holding up another. Others
  get BUSY at once and never delay the password.
- Five failed attempts for a user within ten minutes turn face unlock off for that user for ten
  minutes. Kept in the service's runtime directory, cleared on reboot. If that
  file is damaged or cannot be written, face unlock stays off. An attempt is marked as running before the
  camera opens; one cut short by a crash or restart, or a match that could not be delivered, counts
  as a failure.
- A request that is not allowed is refused before the limits are touched. There is no overall
  limit on such requests: it would let one user turn off another's face.
- At most ten allowed attempts of any kind per user per minute, so cancelling before the first frame
  cannot keep the camera flashing.
- None of this touches the password, which works while the face is off.
- Only an attempt that delivered a frame counts, including one cancelled after that. BUSY,
  malformed requests and camera or model errors do not.
- The camera is opened per attempt and closed at the end. No idle streaming.

## The prompt

The module asks once, without echo: "Press Enter to use your face, or type your password". An
empty answer starts the camera. Anything else is stored as `PAM_AUTHTOK` and the module returns
`PAM_IGNORE`, so the password module after it (with `try_first_pass`) uses it without asking
again. If the face fails, that module prompts as usual. Without a terminal the module does nothing.

## Management

- `sudo kindred enroll NAME` and `remove NAME` first ask for the target user's password through a
  separate PAM service, `kindred-manage`. It contains only password authentication: no face, no
  cached credentials. The uid that passed is the uid whose faces change. A user name from
  the environment is never trusted on its own.
- This stops a face from quietly adding a face through the normal tool. It does **not** protect
  against someone with unrestricted root, including root gained through face-approved `sudo`:
  root can talk to the socket or edit the store directly. Root is trusted.
- Enrollment is done by the daemon from its own camera. No client can send frames, and
  the `--from` option does not exist in the daemon or the installed tool.

## Data

- Store `/var/lib/kindred`, owned by `kindred`, mode 0700, format as in `store.blood`. The daemon
  opens it once and works relative to that descriptor, with a unique temporary file per save.
- Model files are read once at start and must match SHA-256 values built into the program.
- Frames stay in memory and are never written. Core dumps are off. Logs hold results and
  timings, never scores, images or embeddings.

## Sandbox (systemd unit)

`NoNewPrivileges`, `ProtectSystem=strict`, `ProtectHome`, `PrivateTmp`, `PrivateNetwork`,
`RestrictAddressFamilies=AF_UNIX`, `DevicePolicy=closed` with only `char-video4linux`,
`CapabilityBoundingSet=` empty, `MemoryDenyWriteExecute`, `SystemCallFilter=@system-service`,
`LimitCORE=0`, a memory limit, a watchdog. SELinux policy in milestone 5.

## Order of work

1. Protocol encoding and decoding in Blood and C, with malformed-message tests on both sides.
2. The daemon run as an ordinary user on a private socket, camera replaced by a test layer.
3. Peer, session and rate-limit rules, tested with fake peers. libsystemd is linked without its headers.
4. The C client as a plain test program, not a PAM module.
5. The real camera, then cold and warm timing with failures included. Camera and cold starts done
   2026-12-31 (`docs/FEASIBILITY.md`); warm starts and a dependable 95th percentile still open.

## Open questions

- Which spoof checks milestone 3 shows are worth having; the lit/dark strobe is the first candidate.
- Threshold and enrollment agreement, which need more people. Until then the daemon uses 0.45 and
  must not be wired to any real login. False accepts are to be measured per attempt, since one
  attempt tries many frames against up to eight faces.

## As packaged (31 December 2026), where it differs from the above

- The face is one of two factors, by the user's decision. `pam_kindred.so` asks once for "PIN and face, or
  password"; `pam_kindred.so face` is only for stacking with a security key.
- No separate management service. `setup`, `enroll`, `remove` and `kindred-pin` run under sudo, ask for the
  password again through the PAM service `kindred-manage`, and step down to the user `kindred` to touch faces.
- `kindred test` asks the installed service, as sudo would.
- The package leaves out everything under `kindred dev`. Build: `packaging/build-rpm.sh`; test:
  `tests/package/run.sh` (three containers, real systemd, sudo, pam_faillock and pam_u2f, no camera).
- The installed service recognised its user on the real host, with SELinux enforcing, on 31 December 2026.

## Lock screen (0.2.0)

This replaces the earlier decision to leave lock screens out. The user chose PIN plus face. KDE's lock screen runs as
the user, so `pam_kindred.so unlock` hands the PIN to `kindred-unlock@.service` (root, one per connection), which takes
the uid from the kernel, requires that user's own local desktop in front and locked, counts and checks the PIN, and asks
the camera service. That accepts the unit `kindred-unlock@*.service` only while the desktop is locked. The socket is
off by default. Worked with the real KDE 6.8.4 lock screen on 31 December 2026: PIN and face, about one second.
