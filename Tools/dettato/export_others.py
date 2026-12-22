"""D139 probe: export Dettato's repairer, grouper and drum-kit networks to ONNX and compare them with PyTorch on real inputs.

Each graph leaves out what Clef computes itself (the audio front ends, the repairer's context and beat-grid features, the drum
model's chunking) and keeps every learned weight. Real inputs are captured from one pipeline run on AUDIO.

usage: python -I export_others.py WEIGHTS_DIR OUT_DIR AUDIO [seconds]
"""
import os
import sys
import time

import numpy as np
import torch
import torch.nn as nn

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from export_transcriber import _pmix_forward  # noqa: E402  (same banded pitch mixing as the transcriber)


def _rope_time(x, pos, base=10000.0):
    """grouper.model.rope_time without the empty tail slice (even head size)."""
    half = x.shape[-1] // 2
    freqs = 1.0 / (base ** (torch.arange(half, dtype=torch.float32) / half))
    ang = pos.float()[:, None, :, None] * freqs[None, None, None, :]
    cos, sin = ang.cos().to(x.dtype), ang.sin().to(x.dtype)
    x1, x2 = x[..., :half], x[..., half:]
    return torch.cat([x1 * cos - x2 * sin, x1 * sin + x2 * cos], -1)


class RepairerCore(nn.Module):
    """Repairer.forward with the context (8) and beat-grid (28) features as inputs."""

    def __init__(self, m):
        super().__init__()
        self.m = m

    def forward(self, inst, pitch, vel, on, dur, mask, ev, ctx, grid):
        from dettato.evidence.model import fourier
        e = self.m.emb
        drum = (inst == 128).long()
        x = e.inst(inst) + e.pitch(pitch + 128 * drum) + e.vel(vel // 8)
        ld = torch.log(dur.clamp(min=1e-4))
        c = [fourier(on, 12, 0.01, 32.0), fourier(ld, 12, 0.04, 40.0), fourier(on + dur, 12, 0.01, 32.0),
             (ld[..., None] + 3) / 3, dur[..., None].clamp(max=8) / 2, ctx, grid]
        x = e.norm(x + e.cont(torch.cat(c, -1)) + e.evm(ev))
        h = self.m.bb(x, {"on": on, "pitch": pitch, "mask": mask})
        m = self.m
        return m.keep(h).squeeze(-1), m.don(h), m.dur(h), torch.stack([q(h) for q in m.ins], 2)


class GrouperCore(nn.Module):
    """NoteNet.forward from the front end's output (X, P) on."""

    def __init__(self, m):
        super().__init__()
        self.m = m

    def forward(self, X, P, notes, mask, feat):
        m = self.m
        x = m.pitch_emb(notes[..., 2].round().long().clamp(0, 127)) + m.feat(__import__("dettato.grouper.model", fromlist=["x"]).note_scalars(notes))
        x = x + m.hd(P, notes, mask) + m.prof(X, notes) + m.lanes(X, notes, mask).to(x.dtype)
        f = feat[:, :, list(m.s15_taps)].float()
        mk = mask[:, :, None, None].float()
        n = mk.sum(1, keepdim=True).clamp(min=1.0)
        mu = (f * mk).sum(1, keepdim=True) / n
        sd = (((f - mu) ** 2) * mk).sum(1, keepdim=True).div(n).sqrt().clamp(min=1e-3)
        x = m.ln_in(x + m.s15_net(m.s15_ln((f - mu) / sd).flatten(2)))
        pos = notes[..., 0] * m.pos_scale
        for blk in m.blocks:
            x = blk(x, pos, mask)
        o = m.heads(m.ln_out(x))
        return o["inst"], o["emb"], o["keep"], o["h"]


class DrumEmbed(nn.Module):
    def __init__(self, m):
        super().__init__()
        self.m = m

    def forward(self, x):
        return self.m.embed(x)


class DrumTrunk(nn.Module):
    def __init__(self, m):
        super().__init__()
        self.m = m

    def forward(self, c):
        _, z, v = self.m.trunk(c)
        return z, v


def export_and_compare(name, mod, inputs, names, outs, dyn, out_dir, coreml=False):
    import onnxruntime as ort
    path = os.path.join(out_dir, name + ".onnx")
    with torch.no_grad():
        ref = mod(*inputs)
        ref = ref if isinstance(ref, tuple) else (ref,)
        torch.onnx.export(mod, tuple(inputs), path, input_names=names, output_names=outs, dynamic_axes=dyn, opset_version=18,
                          dynamo=False)
    feed = {n: t.numpy() for n, t in zip(names, inputs)}
    provs = [["CPUExecutionProvider"]] + ([[("CoreMLExecutionProvider", {"ModelFormat": "MLProgram"}), "CPUExecutionProvider"]] if coreml else [])
    for p in provs:
        so = ort.SessionOptions(); so.log_severity_level = 3
        s = ort.InferenceSession(path, so, providers=p)
        try:
            s.run(None, feed)
        except Exception as e:
            print("%-14s %-22s FAIL %s" % (name, s.get_providers()[0], str(e)[-160:]))
            continue
        t0 = time.time(); got = s.run(None, feed); dt = time.time() - t0
        err = [float(np.max(np.abs(g - r.numpy()))) if g.size else 0.0 for g, r in zip(got, ref)]
        print("%-14s %-22s %.1f MB  run %.3f s  max abs err %s" % (name, s.get_providers()[0], os.path.getsize(path) / 1e6, dt,
                                                                   ["%.1e" % e for e in err]))
    return path


def export_track_head(m, out_dir):
    """The grouper's track head (grouper.core: self.th), which Clef evaluates in float64: DTH1, the layer count, then
    per Linear layer out, in (uint32), weights [out][in] and bias [out] (float32, little-endian)."""
    import struct
    layers = [l for l in m.grouper.model.heads.th if isinstance(l, torch.nn.Linear)]
    path = os.path.join(out_dir, "grouper_track_head.bin")
    with open(path, "wb") as f:
        f.write(b"DTH1" + struct.pack("<I", len(layers)))
        for l in layers:
            w = l.weight.detach().float().cpu().numpy().astype("<f4")
            f.write(struct.pack("<II", w.shape[0], w.shape[1]) + w.tobytes()
                    + l.bias.detach().float().cpu().numpy().astype("<f4").tobytes())
    print("grouper track head", [tuple(l.weight.shape) for l in layers], path)


def main():
    weights, out_dir, src = sys.argv[1], sys.argv[2], sys.argv[3]
    secs = float(sys.argv[4]) if len(sys.argv) > 4 else 60.0
    os.environ["DETTATO_WEIGHTS"] = weights
    os.makedirs(out_dir, exist_ok=True)
    from dettato import audio as A
    from dettato.pipeline import Dettato
    from dettato.evidence import model as EM
    from dettato.drums.features import features
    m = Dettato.from_pretrained("cpu")
    export_track_head(m, out_dir)
    a = A.load(src)
    a = A.Audio(a.at(44100)[44100 * 30:int(44100 * (30 + secs))], 44100)

    cap = {}
    orig_cand = EM.Repairer.candidates
    def cand(self, b, tol_on=0.05):
        if "rep" not in cap or b["on"].shape[1] > cap["rep"]["on"].shape[1]:
            cap["rep"] = {k: v.clone() for k, v in b.items()}
        return orig_cand(self, b, tol_on)
    EM.Repairer.candidates = cand
    orig_fwd = type(m.grouper.model).forward
    def gfwd(self, batch):
        if "grp" not in cap:
            cap["grp"] = {k: v.clone() for k, v in batch.items()}
        return orig_fwd(self, batch)
    type(m.grouper.model).forward = gfwd
    with torch.no_grad():
        m.pitched(a.at(16000))

    b = cap["rep"]
    ctx, grid = EM.context_features(b), EM.grid_features(b)
    rep = RepairerCore(m.repairer.model).eval()
    with torch.no_grad():
        full = m.repairer.model(b)
        mine = rep(b["inst"], b["pitch"], b["vel"], b["on"], b["dur"], b["mask"], b["ev"], ctx, grid)
    print("repairer wrapper vs original", float(max((x - full[k]).abs().max() for x, k in zip(mine, ("keep", "don", "dur", "ins")))),
          "notes in window", b["on"].shape[1])
    N = {0: "b", 1: "n"}
    export_and_compare("repairer", rep, [b["inst"], b["pitch"], b["vel"], b["on"], b["dur"], b["mask"], b["ev"], ctx, grid],
                       ["inst", "pitch", "vel", "on", "dur", "mask", "ev", "ctx", "grid"], ["keep", "don", "dur_ratio", "ins"],
                       {k: N for k in ["inst", "pitch", "vel", "on", "dur", "mask", "ev", "ctx", "grid", "keep", "don", "dur_ratio", "ins"]},
                       out_dir, coreml=True)

    g = cap["grp"]
    with torch.no_grad():
        X, P = m.grouper.model.front(g["audio"])
    from dettato.grouper import model as GM
    GM.rope_time = _rope_time
    GM.PitchMix.forward = _pmix_forward
    grp = GrouperCore(m.grouper.model).eval()
    with torch.no_grad():
        full = m.grouper.model(g)
        mine = grp(X, P, g["notes"], g["mask"], g["feat"])
    print("grouper wrapper vs original", float(max((x - full[k]).float().abs().max() for x, k in zip(mine, ("inst", "emb", "keep", "h")))),
          "X", tuple(X.shape), "P", tuple(P.shape), "notes", tuple(g["notes"].shape))
    export_and_compare("grouper", grp, [X, P, g["notes"], g["mask"], g["feat"]], ["X", "P", "notes", "mask", "feat"],
                       ["inst", "emb", "keep", "h"], {k: N for k in ["notes", "mask", "feat", "inst", "emb", "keep", "h"]}, out_dir,
                       coreml=True)
    print("note: the repairer stays on the CPU provider (Core ML returns wrong values for it)")

    f = torch.from_numpy(features(a.at(44100)).astype(np.float32))[None]
    T = f.shape[1] // 2 * 2
    kit = m.drums.kit
    xk = f[:, :T, :160]
    with torch.no_grad():
        c = kit.embed(xk)
    T1 = {1: "t"}
    export_and_compare("drum_embed", DrumEmbed(kit).eval(), [xk], ["x"], ["c"], {"x": T1, "c": T1}, out_dir, coreml=True)
    export_and_compare("drum_trunk", DrumTrunk(kit).eval(), [c], ["c"], ["onset", "velocity"],
                       {"c": T1, "onset": T1, "velocity": T1}, out_dir, coreml=True)


if __name__ == "__main__":
    main()
