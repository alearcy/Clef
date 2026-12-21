"""D139 probe: export Dettato's transcriber network (without its front end) to ONNX and compare it with PyTorch.

Input of the exported graph: the HCQT front end's output for one 8 s window, spec (B, 9, 800, 288) float32.
Outputs: logits (B, 6, 400, 88) [onset, frame, offset, onset2, frame2, offset2], hidden (B, 368, 400, 88), stem (B, 368, 400, 96).
The front end is ported to C++ separately (Clef computes it with vDSP); here it runs in PyTorch to feed both graphs.

usage: python -I export_transcriber.py WEIGHTS_DIR OUT.onnx [audio.wav] [batch]
"""
import os
import sys
import time

import numpy as np
import torch
import torch.nn as nn
import torch.nn.functional as F


def _rope(x):
    """AxialAttn.rope without the empty tail slice (head size 46 is even, so x[..., 2 * half:] is always empty)."""
    N, H, L, D = x.shape
    half = D // 2
    freqs = 1.0 / (10000 ** (torch.arange(half, dtype=torch.float32) / half))
    ang = torch.arange(L, dtype=torch.float32)[:, None] * freqs[None]
    cos, sin = ang.cos().to(x.dtype), ang.sin().to(x.dtype)
    x1, x2 = x[..., :half], x[..., half:]
    return torch.cat([x1 * cos - x2 * sin, x1 * sin + x2 * cos], -1)


def _attn_forward(self, x):
    """AxialAttn.forward with q, k, v split by one Split (Core ML takes no scalar Gather on a rank-5 tensor)."""
    B, C, T, P = x.shape
    s = x.permute(0, 3, 2, 1).reshape(B * P, T, C) if self.axis == "time" else x.permute(0, 2, 3, 1).reshape(B * T, P, C)
    h = self.ln(s)
    N, L, _ = h.shape
    q, k, v = (t.reshape(N, L, self.heads, C // self.heads).transpose(1, 2) for t in self.qkv(h).split(C, dim=-1))
    mask = None
    if self.axis == "time":
        q, k = _rope(q), _rope(k)
    else:
        mask = self.rel_bias[:, self.rel_idx[:L, :L]].to(q.dtype)[None]
    a = F.scaled_dot_product_attention(q, k, v, attn_mask=mask)
    o = self.out(a.transpose(1, 2).reshape(N, L, C)) * self.gamma
    o = o.view(B, P, T, C).permute(0, 3, 2, 1) if self.axis == "time" else o.view(B, T, P, C).permute(0, 3, 1, 2)
    return x + o


def _pmix_forward(self, x):
    """PitchMix.forward as two MatMuls (Core ML takes no Einsum): W[c] = sum_k taps[c, k] S[k]; out[b, c, t] = x[b, c, t] W[c]^T."""
    k, P = self.S.shape[0], self.S.shape[1]
    W = (self.taps.to(x.dtype) @ self.S.to(x.dtype).reshape(k, P * P)).reshape(-1, P, P)
    return x @ W.transpose(1, 2)


class Core(nn.Module):
    """LaneNet.forward from the stem on, with every head stacked in one tensor."""

    def __init__(self, net):
        super().__init__()
        self.net = net

    def forward(self, spec):
        n = self.net
        h = n.stem(spec)
        stem = h
        h = h[:, :, :, :n.n_lanes]
        skip, T = h, h.shape[2]
        h = n.down(h)
        for layer in n.layers:
            h = layer(h)
        h = n.up_norm(h.repeat_interleave(2, dim=2)[:, :, :T] + skip)
        for layer in n.refine:
            h = layer(h)
        hidden = h[:, :, :, :88]
        return n.head(hidden), hidden, stem


def main():
    weights, out = sys.argv[1], sys.argv[2]
    os.environ["DETTATO_WEIGHTS"] = weights
    from dettato.transcriber import Transcriber
    t = Transcriber.from_pretrained("cpu")
    from dettato.transcriber.model import AxialAttn, PitchMix
    core = Core(t.model).eval()
    rng = np.random.default_rng(1)
    B = int(sys.argv[4]) if len(sys.argv) > 4 else 2
    if len(sys.argv) > 3:
        from dettato import audio as A
        x = A.load(sys.argv[3]).at(16000)
        x = x[16000 * 30:16000 * 30 + 128000 * B].reshape(B, 128000)
    else:
        x = (rng.standard_normal((B, 128000)) * 0.1).astype(np.float32)
    with torch.no_grad():
        spec = t.model.front(torch.from_numpy(x))
        print("spec", tuple(spec.shape))
        ref = core(spec)
        AxialAttn.forward = _attn_forward
        PitchMix.forward = _pmix_forward
        alt = core(spec)
        print("rewritten attention and pitch mixing vs original, max abs err", float(max((a - r).abs().max() for a, r in zip(alt, ref))))
        t0 = time.time()
        torch.onnx.export(core, (spec,), out, input_names=["spec"], output_names=["logits", "hidden", "stem"],
                          opset_version=18, dynamo=False)
        import onnx
        m = onnx.load(out)
        for v in list(m.graph.input) + list(m.graph.output):
            v.type.tensor_type.shape.dim[0].dim_value = spec.shape[0]
        onnx.save(m, out)
        print("exported in %.1f s, %.1f MB" % (time.time() - t0, os.path.getsize(out) / 1e6))
    import onnxruntime as ort
    np.save(out + ".spec.npy", spec.numpy())
    coreml = ("CoreMLExecutionProvider", {"ModelFormat": "MLProgram", "MLComputeUnits": "ALL"})
    for prov in (["CPUExecutionProvider"], [coreml, "CPUExecutionProvider"]):
        so = ort.SessionOptions()
        so.log_severity_level = 3
        s = ort.InferenceSession(out, so, providers=prov)
        t0 = time.time()
        got = s.run(None, {"spec": spec.numpy()})
        dt = time.time() - t0
        t0 = time.time()
        got = s.run(None, {"spec": spec.numpy()})
        dt2 = time.time() - t0
        errs = [float(np.max(np.abs(g - r.numpy()))) for g, r in zip(got, ref)]
        pa = 1 / (1 + np.exp(-got[0])); pb = torch.sigmoid(ref[0]).numpy()
        print(prov[0] if isinstance(prov[0], str) else prov[0][0], "first %.2f s, second %.2f s (%d windows)" % (dt, dt2, B), "max abs err logits/hidden/stem", errs,
              "prob err %.2e" % float(np.max(np.abs(pa - pb))), "active providers", s.get_providers()[0])


if __name__ == "__main__":
    main()
