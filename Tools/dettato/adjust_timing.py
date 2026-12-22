"""D139 probe: the time an Adjust takes once the transcriber's pass is cached: decode with new thresholds -> evidence features ->
repairer (ONNX, CPU) -> grouper (ONNX, CPU, batch 4). The front ends run in PyTorch here; Clef computes them natively.

usage: python -I adjust_timing.py WEIGHTS_DIR ONNX_DIR AUDIO
"""
import os
import sys
import time

import numpy as np
import torch


class OrtNoteNet(torch.nn.Module):
    def __init__(self, net, path):
        super().__init__()
        import onnxruntime as ort
        so = ort.SessionOptions()
        so.log_severity_level = 3
        self.net, self.s = net, ort.InferenceSession(path, so, providers=["CPUExecutionProvider"])
        self.seconds, self.front_seconds = 0.0, 0.0
        self.heads = net.heads

    def forward(self, batch):
        if batch["audio"].shape[0] > 4:                 # the graph takes 4 windows: run larger batches in groups of 4
            parts = [self.forward({k: v[i:i + 4] for k, v in batch.items()}) for i in range(0, batch["audio"].shape[0], 4)]
            return {k: torch.cat([p[k] for p in parts]) for k in parts[0]}
        B = batch["audio"].shape[0]
        pad = lambda t: torch.cat([t, t[:1].expand(4 - B, *t.shape[1:])]) if B < 4 else t
        t0 = time.time()
        X, P = self.net.front(pad(batch["audio"]))
        self.front_seconds += time.time() - t0
        t0 = time.time()
        o = self.s.run(None, dict(X=X.numpy(), P=P.numpy(), notes=pad(batch["notes"]).numpy(), mask=pad(batch["mask"]).numpy(),
                                  feat=pad(batch["feat"]).numpy()))
        self.seconds += time.time() - t0
        return {k: torch.from_numpy(v[:B]) for k, v in zip(("inst", "emb", "keep", "h"), o)}


class OrtRepairer(torch.nn.Module):
    def __init__(self, net, path):
        super().__init__()
        import onnxruntime as ort
        self.net, self.s = net, ort.InferenceSession(path, providers=["CPUExecutionProvider"])
        self.seconds = 0.0

    def forward(self, b):
        from dettato.evidence.model import context_features, grid_features
        feed = {k: b[k].numpy() for k in ("inst", "pitch", "vel", "on", "dur", "mask", "ev")}
        feed["ctx"], feed["grid"] = context_features(b).numpy(), grid_features(b).numpy()
        t0 = time.time()
        o = self.s.run(None, feed)
        self.seconds += time.time() - t0
        return dict(keep=torch.from_numpy(o[0]), don=torch.from_numpy(o[1]), dur=torch.from_numpy(o[2]), ins=torch.from_numpy(o[3]))


def main():
    os.environ["DETTATO_WEIGHTS"] = sys.argv[1]
    from dettato import audio as A
    from dettato.evidence.features import evidence_from_run
    from dettato.grouper import retune
    from dettato.pipeline import MIN_END_S, Dettato
    from dettato.evidence import model as EM
    from dettato.grouper import model as GM
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    from export_others import _rope_time
    from export_transcriber import _pmix_forward
    GM.rope_time, GM.PitchMix.forward = _rope_time, _pmix_forward
    m = Dettato.from_pretrained("mps")
    x = A.load(sys.argv[3]).at(16000)
    with torch.no_grad():
        tun = retune.ratio(x)
        y = retune.resample(x, tun[3]) if tun[2] else x
        maps, bufs, sub = m.transcriber.run(y, hop_frac=0.25, batch=2, taps=("hidden",), sub_hop_frac=0.5, sub_taps=("hidden", "stem"))
        m.transcriber.model.cpu(); m.transcriber.device = torch.device("cpu")
        bufs = {k: v.cpu() for k, v in bufs.items()}
        sub = (sub[0], {k: v.cpu() for k, v in sub[1].items()})
        rep_m = m.repairer.model.cpu(); m.repairer.device = torch.device("cpu")
        m.repairer.model = OrtRepairer(rep_m, os.path.join(sys.argv[2], "repairer.onnx"))
        m.repairer.model.candidates = EM.Repairer.candidates.__get__(m.repairer.model)
        m.repairer.model._dur_matrix = EM.Repairer._dur_matrix.__get__(rep_m)
        g = m.grouper.model.cpu(); m.grouper.device = torch.device("cpu")
        m.grouper.model = OrtNoteNet(g, os.path.join(sys.argv[2], "grouper.onnx"))
        for on_th in (0.25, 0.15, 0.40):
            m.transcriber.th["on_th"] = on_th
            m.repairer.model.seconds = m.grouper.model.seconds = m.grouper.model.front_seconds = 0.0
            t0 = time.time()
            res, ev = evidence_from_run(m.transcriber, maps, bufs["hidden"]); t1 = time.time()
            rep, _, info = m.repairer._run(res, ev); t2 = time.time()
            notes = np.stack([rep["onset"], np.maximum(rep["offset"], rep["onset"] + MIN_END_S), rep["pitch"].astype(np.float64)], 1)
            groups, _ = m.grouper.group(y, notes, m.transcriber, tuning=tun, run=sub); t3 = time.time()
            print("on_th %.2f: %d notes | decode+evidence %.2f s | repairer %.2f s (network %.2f) | grouper %.2f s (network %.2f, front %.2f)"
                  % (on_th, len(rep["onset"]), t1 - t0, t2 - t1, m.repairer.model.seconds, t3 - t2, m.grouper.model.seconds,
                     m.grouper.model.front_seconds))


if __name__ == "__main__":
    main()
