"""Convert the two ONNX models to Kindred's flat format (see nn.blood).
Batch norm is folded into the layer before it where there is one. YuNet's final transpose and
reshape are dropped, so its outputs are the raw channel-first maps."""
import struct, sys
if sys.flags.optimize: sys.exit("run without -O: the checks below are assertions")
import numpy as np, onnx
from onnx import helper, numpy_helper

CONV1, CONV3, DW3, RELU, PRELU, POOL, UP, ADD, AFFINE, GEMM, SIGMOID = range(11)

def export(src, dst):
    g = onnx.load(src).graph
    ini = {i.name: numpy_helper.to_array(i) for i in g.initializer}
    slot, ops, producer = {}, [], {}
    inp = [i.name for i in g.input if i.name not in ini]
    assert len(inp) == 1
    slot[inp[0]] = 0
    def new(name): slot[name] = len(set(slot.values())); return slot[name]
    def emit(kind, n, cin, cout, stride=1, w=None, b=None, src2=0):
        o = dict(kind=kind, src=slot[n.input[0]], src2=src2, cin=cin, cout=cout, stride=stride, w=w, b=b)
        o["dst"] = new(n.output[0]); producer[n.output[0]] = o; ops.append(o)
    chan = {inp[0]: 3}
    uses = {}
    for n in g.node:
        for i in n.input: uses[i] = uses.get(i, 0) + 1
    for n in g.node:
        a = {x.name: helper.get_attribute_value(x) for x in n.attribute}
        x, y = n.input[0], n.output[0]
        c = chan[x]; chan[y] = c
        if n.op_type == "Conv":
            w = ini[n.input[1]]; b = ini[n.input[2]] if len(n.input) > 2 else np.zeros(w.shape[0], np.float32)
            k, s, grp = w.shape[2], a["strides"][0], a["group"]
            assert a["strides"] == [s, s] and a["pads"] == [k // 2] * 4 and a.get("dilations", [1, 1]) == [1, 1]
            if k == 1: assert s == 1 and grp == 1; kind = CONV1
            else:
                assert k == 3 and grp in (1, c); kind = DW3 if grp == c and c > 1 else CONV3
            emit(kind, n, c, w.shape[0], s, w.astype(np.float64), b.astype(np.float64)); chan[y] = w.shape[0]
        elif n.op_type == "BatchNormalization":
            gm, be, mu, var = (ini[i].astype(np.float64) for i in n.input[1:5])
            sc = gm / np.sqrt(var + a["epsilon"]); of = be - mu * sc
            p = producer.get(x)
            if p and p["kind"] in (CONV1, CONV3, DW3, GEMM) and uses[x] == 1:
                p["w"] = p["w"] * (sc[None, :] if p["kind"] == GEMM else sc[:, None, None, None])
                p["b"] = p["b"] * sc + of
                slot[y] = slot[x]; producer[y] = p
            else: emit(AFFINE, n, c, c, w=sc, b=of)
        elif n.op_type in ("Sub", "Mul"):
            v = float(ini[n.input[1]].reshape(-1)[0])
            emit(AFFINE, n, c, c, w=np.full(c, v if n.op_type == "Mul" else 1.0), b=np.full(c, -v if n.op_type == "Sub" else 0.0))
        elif n.op_type == "PRelu": emit(PRELU, n, c, c, w=ini[n.input[1]].reshape(-1))
        elif n.op_type == "Relu": emit(RELU, n, c, c)
        elif n.op_type == "Sigmoid": emit(SIGMOID, n, c, c)
        elif n.op_type == "MaxPool": assert a["kernel_shape"] == a["strides"] == [2, 2]; emit(POOL, n, c, c, 2)
        elif n.op_type == "Resize": assert list(ini[n.input[-1]]) == [1, 1, 2, 2]; emit(UP, n, c, c)
        elif n.op_type == "Add": emit(ADD, n, c, c, src2=slot[n.input[1]])
        elif n.op_type == "Gemm":
            w = ini[n.input[1]].astype(np.float64); assert a["transB"] == 1 and a["alpha"] == a["beta"] == 1
            emit(GEMM, n, w.shape[1], w.shape[0], w=w.T, b=ini[n.input[2]].astype(np.float64)); chan[y] = w.shape[0]
        elif n.op_type in ("Transpose", "Reshape"):
            # Only the final channel-last flattening may be dropped, never a layout change mid-network.
            if n.op_type == "Transpose": assert list(a["perm"]) == [0, 2, 3, 1]
            else: assert len(ini[n.input[1]]) == 3
            tail = {y}
            for k in g.node:
                if tail & set(k.input):
                    assert k.op_type in ("Reshape", "Sigmoid"), f"{k.op_type} after a layout change"
                    tail.add(k.output[0])
            slot[y] = slot[x]; producer[y] = producer.get(x)
        elif n.op_type in ("Dropout", "Flatten"):
            slot[y] = slot[x]; producer[y] = producer.get(x)
        else: raise SystemExit(f"unsupported {n.op_type}")
    blob, words, n = [], [], 0
    for o in ops:
        off = []
        for k in ("w", "b"):
            v = o[k]
            off.append(n)
            if v is not None: v = np.asarray(v, np.float32).reshape(-1); blob.append(v); n += v.size
        words.append([o["kind"], o["src"], o["src2"], o["dst"], o["cin"], o["cout"], o["stride"], *off])
    outs = [slot[o.name] for o in g.output]
    with open(dst, "wb") as f:
        f.write(b"KNDM" + struct.pack("<5I", 1, len(ops), max(slot.values()) + 1, len(outs), n))
        f.write(struct.pack(f"<{len(outs)}I", *outs))
        for w in words: f.write(struct.pack("<9I", *w))
        f.write(np.concatenate(blob).tobytes())
    print(dst, len(ops), "ops", n, "weights", "outputs", [o.name for o in g.output])

export("models/yunet.onnx", "models/yunet.kndm")
export("models/sface.onnx", "models/sface.kndm")
