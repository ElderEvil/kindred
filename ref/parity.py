"""Compare the Blood engine with ONNX Runtime. Usage: parity.py KINDRED LFW_DIR"""
import glob, os, re, subprocess, sys, tempfile
import cv2, numpy as np, onnxruntime as ort
cv2.utils.logging.setLogLevel(cv2.utils.logging.LOG_LEVEL_ERROR)
exe, lfw = sys.argv[1:3]
def need(ok, why):
    """Like assert, but not removed by python -O."""
    if not ok: raise SystemExit(f"FAIL: {why}")
def session(p):
    o = ort.SessionOptions(); o.log_severity_level = 3
    return ort.InferenceSession(p, o, providers=["CPUExecutionProvider"])
S = {m: session(f"models/{m}.onnx") for m in ("yunet", "sface")}
def blood(m, x):
    with tempfile.TemporaryDirectory() as d:
        x.astype("<f4").tofile(d + "/i")
        r = subprocess.run([exe, "dev", "infer", f"models/{m}.kndm", d + "/i", *map(str, x.shape[1:]), d + "/o"], capture_output=True, text=True)
        if r.returncode: raise SystemExit(r.stderr)
        return np.fromfile(d + "/o", "<f4"), int(re.search(r"run_us=(\d+)", r.stdout)[1]) / 1e3
def ref(m, x):
    outs = S[m].run(None, {S[m].get_inputs()[0].name: x})
    # Blood returns channel-first maps, the ONNX file cell-first ones.
    return np.concatenate([o[0].T.ravel() if o.ndim == 3 else o.ravel() for o in outs])
rng = np.random.default_rng(1)
faces = [cv2.cvtColor(cv2.imread(p, 0), cv2.COLOR_GRAY2BGR) for p in sorted(glob.glob(os.path.join(lfw, "*", "*_0001.jpg")))[::700]]
nchw = lambda im: im.transpose(2, 0, 1)[None].astype(np.float32)
need(len(faces) >= 8, "LFW not found")
sets = {"yunet": [nchw(cv2.resize(f, (640, 640))) for f in faces[:4]] + [rng.uniform(0, 255, (1, 3, 640, 640)).astype(np.float32)],
        "sface": [nchw(cv2.resize(f, (112, 112))[:, :, ::-1]) for f in faces] + [rng.uniform(0, 255, (1, 3, 112, 112)).astype(np.float32)]}
bad = False
for m, xs in sets.items():
    A, B, T = [], [], []
    for x in xs:
        a, t = blood(m, x); A.append(a); B.append(ref(m, x)); T.append(t)
    need(all(a.shape == b.shape for a, b in zip(A, B)), "output sizes differ")
    A, B = np.array(A), np.array(B)
    need(np.isfinite(A).all() and np.isfinite(B).all(), "output not finite")
    err = np.abs(A - B).max(); bad |= not err <= 1e-3
    print(f"{m}: {len(xs)} inputs, max abs diff {err:.2e} (limit 1e-3), scale {np.abs(B).max():.1f}, time median {np.median(T):.0f} ms max {max(T):.0f} ms")
    if m == "sface":
        n = lambda v: v / np.linalg.norm(v, axis=1, keepdims=True)
        a, b = n(A.astype(np.float64)), n(B.astype(np.float64))
        c = (1 - (a * b).sum(1)).max(); d = np.abs(a @ a.T - b @ b.T).max(); bad |= not (c <= 1e-5 and d <= 1e-4)
        print(f"  1-cosine {c:.2e} (limit 1e-5), pair score diff {d:.2e} (limit 1e-4)")
print("FAIL" if bad else "PASS"); sys.exit(int(bad))
