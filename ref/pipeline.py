"""Compare the whole Blood pipeline with OpenCV's. Usage: pipeline.py KINDRED LFW_DIR
Local IR captures are included when present; only numbers are printed."""
import glob, os, re, subprocess, sys, tempfile
import cv2, numpy as np
cv2.utils.logging.setLogLevel(cv2.utils.logging.LOG_LEVEL_ERROR)
exe, lfw = sys.argv[1:3]
def need(ok, why):
    """Like assert, but not removed by python -O."""
    if not ok: raise SystemExit(f"FAIL: {why}")
rec = cv2.FaceRecognizerSF.create("models/sface.onnx", "")
def blood(g):
    with tempfile.TemporaryDirectory() as d:
        g.tofile(d + "/i")
        r = subprocess.run([exe, "dev", "face", d + "/i", str(g.shape[1]), str(g.shape[0]), d + "/o"], capture_output=True, text=True)
        if r.returncode: raise SystemExit(r.stderr)
        v = np.fromfile(d + "/o", "<f4")
        ms = [int(x) / 1e3 for x in re.findall(r"_us=(\d+)", r.stdout)]
    need(np.isfinite(v).all() and len(v) == 1 + 15 * int(v[0]) + (112 * 112 + 128) * (v[0] > 0), "Blood output malformed")
    n = int(v[0]); f = v[1:1 + 15 * n].reshape(n, 15); rest = v[1 + 15 * n:]
    return f, rest[:112 * 112].reshape(-1, 112), rest[112 * 112:], ms
def ref(g):
    im = cv2.cvtColor(g, cv2.COLOR_GRAY2BGR)
    _, f = cv2.FaceDetectorYN.create("models/yunet.onnx", "", im.shape[1::-1], 0.6).detect(im)
    if f is None: return np.zeros((0, 15)), None, None
    f = f[np.argsort(-f[:, 14], kind="stable")]
    c = rec.alignCrop(im, f[0]); e = rec.feature(c).ravel()
    need(np.isfinite(f).all() and c.shape == (112, 112, 3) and np.isfinite(e).all() and np.linalg.norm(e) > 0, "OpenCV output malformed")
    return f, c[:, :, 0].astype(float), e / np.linalg.norm(e)
sets = {"lfw": sorted(glob.glob(os.path.join(lfw, "*", "*_0001.jpg")))[::60], "ir": sorted(glob.glob("captures/*-?-?.pgm"))}
bad = False
for name, ps in sets.items():
    if name == "ir" and not ps: print("ir: SKIPPED, no captures"); continue
    need(len(ps) >= 40, f"{name}: only {len(ps)} images")
    box, crop, cos, T, wrong, A, B = 0, [], [], [], 0, [], []
    for p in ps:
        g = cv2.imread(p, 0); f, c, e, ms = blood(g); rf, rc, re_ = ref(g); T.append(ms)
        if len(f) != len(rf): wrong += 1; continue
        if len(f) == 0: continue
        box = max(box, np.abs(f - rf)[:, :14].max()); crop.append(np.abs(c - rc).mean()); cos.append(1 - e @ re_); A.append(e); B.append(re_)
    need(len(cos) >= 0.9 * len(ps), "too few faces compared")
    A, B, T = np.array(A), np.array(B), np.array(T)
    d = np.abs(A @ A.T - B @ B.T).max()
    p95 = np.percentile(T[:, 1], 95)
    need(np.isfinite([box, max(crop), max(cos), d, p95]).all(), "a metric is not finite")
    bad |= wrong > 0 or box > 0.05 or max(crop) > 1 or d > 0.01 or not p95 < 250
    print(f"{name}: {len(ps)} images, different face count {wrong}, box/marks {box:.4f} px (limit 0.05), crop {max(crop):.3f} levels (limit 1), "
          f"score diff {d:.4f} (limit 0.01)\n     1-cos max {max(cos):.1e}, detect median {np.median(T[:,0]):.0f} ms, total median {np.median(T[:,1]):.0f} ms p95 {p95:.0f} ms (limit 250)")
print("FAIL" if bad else "PASS"); sys.exit(int(bad))
