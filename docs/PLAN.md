# Kindred: plan

Native facial authentication for Linux, written in Blood (github.com/anomalyco/blood, v0.0.28, pre-alpha).

Status: Codex QA 2026-12-31: approved with changes, incorporated below. Approval covers
milestones 1 and 1.5 only, not live authentication.

## Goal and limits

- Convenience unlock for `sudo` and the KDE lock screen. The password always keeps working.
- Not for initial login (KWallet needs the password).
- Assurance level: this is single-factor. A face match alone authorizes the operation; the
  password is an alternative, not a second factor. Convenience grade, weaker than a password
  against someone with a targeted spoof.
- Deliberate action required: for `sudo`, a key press at the prompt before the camera starts,
  so a background process cannot use a face that happens to be in view. A process that controls
  the terminal can still fake the key press; that is an accepted risk to confirm with the user
  before milestone 6.
- Fail closed: only an explicit, fresh match authenticates. Errors, crashes, timeouts and
  a missing daemon all fall through to the password.

## Known environment

- Bazzite 45 (Kinoite, immutable `/usr`), SELinux enforcing, Ryzen 5800X, RTX 3080, TPM present.
- Logitech BRIO (046d:085e). `/dev/video3` offers GREY 340x340 at 30 fps.
  Unverified: whether the IR emitter fires on Linux.
- `/dev/video0` is an OBS v4l2loopback device, so node numbers and names must not be trusted.
- PAM development headers are not on the host. Clang 23 is.

## Components

| Part | Language | Job |
|---|---|---|
| `kindredd` | Blood | system daemon: capture, detect, embed, match, store templates |
| `kindred` | Blood | CLI: enroll, test, list, remove |
| `pam_kindred.so` | C, small | Unix socket client; maps an explicit match to PAM_SUCCESS |

### Why the PAM module is C

`docs/guide/ffi.md` says a native `cdylib` export returns 0 when Blood code traps.
`PAM_SUCCESS` is 0, so a trap in a Blood `pam_sm_authenticate` would authenticate the user.
C also keeps the Blood runtime out of sudo and the screen locker.

### Inference

- YuNet (detection) and SFace (embedding), with licences confirmed before use.
- The needed operators are written in Blood, CPU only. ONNX Runtime is a development-time
  reference only, never shipped.
- Fallback if parity or speed fails: ONNX Runtime through C FFI, in the daemon only.

### Security

- IR stream only. Pin the camera by USB ids and driver; reject virtual devices.
- Liveness checks: IR response plus changes across frames. These are unproven against moving
  photos, replay and masks, and USB ids do not authenticate a device. Tested in milestone 3.
- Reject multiple faces and stale frames. Never accept caller-supplied frames.
- Enrollment and template changes need separate password authentication; verification and
  management are separate permissions.
- The client verifies the daemon (root-owned socket path and peer uid). Replies are bound to a
  request nonce, with deadlines and cancellation. Success is a distinct nonzero value and every
  unexpected reply is a failure.
- The daemon checks SO_PEERCRED. Root may ask about any user, others only about themselves.
- Rate limit and lockout. Templates root-only, frames never written by default.
- Require an active local session; refuse remote ones.
- Saved frames are opt-in, mode 0600, kept only in `captures/` (git-ignored), never sent off
  the machine, and deleted when the milestone that needed them closes.

## Milestones

1. Install Blood. Capture IR frames through V4L2 and check the emitter. A minimal C shim built
   against the Linux headers is allowed for ioctl structs. Validate negotiated format, stride,
   buffer lengths, dequeue deadlines and buffer ownership; test disconnect and cleanup.
   Done when: a Blood program saves a valid 340x340 frame, and lit/unlit is measured.
   Unplug run, 2026-12-31: the user ran `cam_hw unplug` and unplugged and replugged when asked.
   The replug prompt appears only after the bounded-failure, cleanup and sysfs checks pass. The
   kernel log shows the reconnect at 18:02:49, and a new process then streamed from the camera.
   The final PASS line itself was not recorded.
1.5. Feasibility gate. Run reference YuNet/SFace on real IR captures; check detection, alignment
   and identity separation. Inventory operators, benchmark representative Blood kernels, set
   numerical tolerances and an end-to-end p95 target (initially 500 ms).
   Done when: native Blood inference or the ONNX Runtime fallback is chosen from that data.
2. Inference. Done when, against ONNX Runtime on frozen inputs (random tensors and public LFW
   faces), fixed before implementation:
   - every raw YuNet output differs by at most 1e-3, every SFace output by at most 1e-3;
   - 1 - cosine between embeddings is at most 1e-5, and pairwise scores differ by at most 1e-4;
   - decoded boxes and landmarks differ by at most 0.05 px, with the same number of faces;
   - alignment crops differ from OpenCV's by at most 1 grey level on average, and end-to-end
     scores by at most 0.01;
   - detection plus alignment plus embedding has p95 under 250 ms on one thread.
   Camera warm-up is measured separately and resolved before milestone 3: cold and warm
   request-to-decision p50 and p95.
3. CLI enroll and verify (commands built; measurements wait for more people). Done when: false accept and false reject rates have sample counts and
   confidence intervals on held-out IR data, and presentation attacks are tested separately.
   Inadequate spoof resistance fails this milestone.
4. Daemon, socket protocol, access control, rate limiting. The daemon loads only model files
   whose SHA-256 is built in.
5. Bazzite packaging and SELinux policy, validated in enforcing mode.
6. PAM on an isolated service: malformed replies, daemon crash, concurrency, cancellation,
   lockout, immediate password availability. Then `sudo`, then the lock screen separately, after
   confirming which PAM service KDE uses. Each real PAM file change needs the user's explicit
   approval and a tested rollback with a root shell open.

QA: Codex reviews this plan and each milestone before the next one starts.

## As packaged (31 December 2026), where it differs from the above

- The face is one of two factors, by the user's decision. `pam_kindred.so` asks once for "PIN and face, or
  password"; `pam_kindred.so face` is only for stacking with a security key.
- No separate management service. `setup`, `enroll`, `remove` and `kindred-pin` run under sudo, ask for the
  password again through the PAM service `kindred-manage`, and step down to the user `kindred` to touch faces.
- `kindred test` asks the installed service, as sudo would.
- The package leaves out everything under `kindred dev`. Build: `packaging/build-rpm.sh`; test:
  `tests/package/run.sh` (three containers, real systemd, sudo, pam_faillock and pam_u2f, no camera).
- The installed service recognised its user on the real host, with SELinux enforcing, on 31 December 2026.
