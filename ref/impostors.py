"""Compare local IR captures with strangers from LFW in greyscale. Prints numbers only.
LFW is colour photography, not IR, so this is a sanity check and not a false accept rate."""
import glob, os, sys, cv2, numpy as np
cv2.utils.logging.setLogLevel(cv2.utils.logging.LOG_LEVEL_ERROR)
rec = cv2.FaceRecognizerSF.create("models/sface.onnx", "")
count = [0, 0, 0]
def embed(p):
    im = cv2.cvtColor(cv2.imread(p, 0), cv2.COLOR_GRAY2BGR)
    d = cv2.FaceDetectorYN.create("models/yunet.onnx", "", im.shape[1::-1], 0.6)
    _, f = d.detect(im)
    n = 0 if f is None else len(f)
    count[min(n, 2)] += 1
    if n != 1: return None  # same rule as authentication: exactly one face
    f = f[0]
    v = rec.feature(rec.alignCrop(im, f)).ravel(); return v / np.linalg.norm(v)
me = {p: embed(p) for p in sorted(glob.glob("captures/me-?-?.pgm"))}
assert all(v is not None for v in me.values()); count[:] = [0, 0, 0]
t = np.mean([v for p, v in me.items() if "me-1-" in p], 0); t /= np.linalg.norm(t)
own = np.array([t @ v for p, v in me.items() if "me-1-" not in p])
ps = sorted(glob.glob(os.path.join(sys.argv[1], "*", "*_0001.jpg")))[::3]
E = np.array([v for v in map(embed, ps) if v is not None])
print(f"strangers: {len(ps)} attempted, {count[0]} no face, {count[2]} several faces, {count[1]} scored")
s, a = E @ t, (E @ np.array(list(me.values())).T).max(1)
print(f"you vs your template: n={len(own)} min {own.min():.3f} median {np.median(own):.3f}")
print(f"strangers vs your template: n={len(s)} median {np.median(s):.3f} p99 {np.percentile(s,99):.3f} max {s.max():.3f}")
print(f"strangers, best of all 40 frames: p99 {np.percentile(a,99):.3f} max {a.max():.3f}")
for th in (0.363, 0.45, 0.5, 0.55): print(f"threshold {th}: you rejected {(own<th).sum()}/{len(own)}, strangers accepted {(s>=th).sum()}/{len(s)}")
