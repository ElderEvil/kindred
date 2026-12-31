"""Operator inventory, multiply count and single-thread ONNX Runtime baseline."""
import collections, time, sys
import numpy as np, onnx, onnxruntime as ort
from onnx import shape_inference

for path in sys.argv[1:]:
    m = shape_inference.infer_shapes(onnx.load(path))
    g = m.graph
    shp = {v.name: [d.dim_value for d in v.type.tensor_type.shape.dim]
           for v in list(g.value_info) + list(g.input) + list(g.output)}
    ini = {i.name: list(i.dims) for i in g.initializer}
    ops, kinds, macs = collections.Counter(), collections.Counter(), 0
    for n in g.node:
        ops[n.op_type] += 1
        if n.op_type == "Conv":
            a = {x.name: onnx.helper.get_attribute_value(x) for x in n.attribute}
            w, out = ini[n.input[1]], shp.get(n.output[0])
            grp = a.get("group", 1)
            kinds[f"k{w[2]}x{w[3]} s{a.get('strides', [1])[0]} {'depthwise' if grp > 1 else 'dense'}"] += 1
            if out: macs += w[0] * w[1] * w[2] * w[3] * out[2] * out[3]
        elif n.op_type in ("Gemm", "MatMul"):
            w = ini.get(n.input[1])
            if w: macs += w[0] * w[1]
    params = sum(int(np.prod(d)) for d in ini.values())
    print(f"\n{path}: opset {m.opset_import[0].version}, {params/1e6:.2f}M params, {macs/1e6:.0f}M MACs")
    print("  inputs ", [(i.name, shp[i.name]) for i in g.input if i.name not in ini])
    print("  outputs", [(o.name, shp[o.name]) for o in g.output])
    print("  ops    ", dict(ops)); print("  convs  ", dict(kinds))
    o = ort.SessionOptions(); o.intra_op_num_threads = 1; o.log_severity_level = 3
    s = ort.InferenceSession(path, o, providers=["CPUExecutionProvider"])
    i = s.get_inputs()[0]
    x = np.random.default_rng(0).uniform(0, 255, i.shape).astype(np.float32)
    t = []
    for _ in range(60):
        a = time.perf_counter(); s.run(None, {i.name: x}); t.append((time.perf_counter() - a) * 1e3)
    t = sorted(t[10:]); print(f"  ORT 1 thread: median {t[24]:.1f} ms, p95 {t[47]:.1f} ms")
