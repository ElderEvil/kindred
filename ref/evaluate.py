"""Reference YuNet + SFace on local IR captures. Prints numbers only, never images."""
import glob, itertools, os, re, collections
import cv2, numpy as np
cv2.utils.logging.setLogLevel(cv2.utils.logging.LOG_LEVEL_ERROR)
det = cv2.FaceDetectorYN.create("models/yunet.onnx", "", (340, 340), 0.6)
rec = cv2.FaceRecognizerSF.create("models/sface.onnx", "")
emb, stats = {}, collections.defaultdict(list)
for p in sorted(glob.glob("captures/*-?-?.pgm")):
    who, pose, n = re.match(r"(.+)-(\d)-(\d)\.pgm", os.path.basename(p)).groups()
    g = cv2.imread(p, 0); im = cv2.cvtColor(g, cv2.COLOR_GRAY2BGR)
    _, f = det.detect(im)
    k = 0 if f is None else len(f)
    sat = (g >= 250).mean() * 100
    if k == 1:
        x, y, w, h = f[0][:4].astype(int)
        face = g[max(y, 0):y + h, max(x, 0):x + w]
        stats[who, pose].append((1, f[0][14], w, face.mean(), int((face >= 250).sum())))
        v = rec.feature(rec.alignCrop(im, f[0])).ravel()
        emb[who, pose, n] = v / np.linalg.norm(v)
    else:
        stats[who, pose].append((k, 0, 0, g.mean(), sat))
print("set pose  one-face  score(min)  width(px)  face-mean  saturated-px")
for (who, pose), r in sorted(stats.items()):
    ok = [x for x in r if x[0] == 1]
    c = f"{len(ok)}/{len(r)}"
    if ok:
        a = np.array(ok)
        print(f"{who:8s}{pose}  {c:8s} {a[:,1].min():.2f}       {a[:,2].min():.0f}-{a[:,2].max():.0f}   {a[:,3].mean():6.0f}   {a[:,4].sum():6.0f}")
    else: print(f"{who:8s}{pose}  {c:8s} faces seen: {[x[0] for x in r]}")
def show(name, s):
    if s: print(f"{name}: n={len(s)} min {min(s):.3f} p5 {np.percentile(s,5):.3f} median {np.median(s):.3f} max {max(s):.3f}")
same, diff = [], collections.defaultdict(list)
for a, b in itertools.combinations(emb, 2):
    s = float(emb[a] @ emb[b])
    if a[0] == b[0]: same.append(s)
    else: diff[a[0], b[0]].append(s)
show("\nwithin one set (all pose pairs)", same)
for k, s in diff.items(): show(f"between {k[0]} and {k[1]}", s)
for who in sorted({k[0] for k in emb}):
    base = [v for k, v in emb.items() if k[0] == who and k[1] == "1"]
    if base:
        t = np.mean(base, 0); t /= np.linalg.norm(t)
        for pose in "2345": show(f"{who}: frontal template vs pose {pose}", [float(t @ v) for k, v in emb.items() if k[0] == who and k[1] == pose])
print("OpenCV's published SFace cosine threshold (colour photos): 0.363")
