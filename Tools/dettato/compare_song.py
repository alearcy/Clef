"""D139 probe: one whole song through Dettato with the transcriber network replaced by the exported ONNX graph (Core ML), against
the unmodified PyTorch pipeline on the CPU. Reports the time of each run and how the final notes differ.

usage: python -I compare_song.py WEIGHTS_DIR TRANSCRIBER.onnx AUDIO
"""
import os
import sys
import time

import numpy as np
import torch


class OrtLaneNet(torch.nn.Module):
    """Stands in for LaneNet: the HCQT front end in PyTorch, the rest in ONNX Runtime, one window at a time."""

    def __init__(self, net, path):
        super().__init__()
        import onnxruntime as ort
        so = ort.SessionOptions()
        so.log_severity_level = 3
        self.net = net
        self.s = ort.InferenceSession(path, so, providers=[("CoreMLExecutionProvider", {"ModelFormat": "MLProgram", "MLComputeUnits": "ALL"}),
                                                           "CPUExecutionProvider"])
        self.hop_out, self.head = net.hop_out, net.head
        self.seconds = 0.0

    def forward(self, audio, taps=None):
        spec = self.net.front(audio).numpy()
        t0 = time.time()
        outs = [self.s.run(None, {"spec": spec[i:i + 1]}) for i in range(spec.shape[0])]
        self.seconds += time.time() - t0
        logits, hidden, stem = (torch.from_numpy(np.concatenate([o[k] for o in outs])) for k in range(3))
        if taps is not None:
            taps["stem"], taps["hidden"] = stem, hidden
        return {n: logits[:, i] for i, n in enumerate(self.net.head_names)}


def notes_of(groups):
    rows = [(round(n[0], 3), round(n[1], 3), int(n[2]), g["instrument"]) for g in groups for n in g["notes"]]
    return sorted(rows)


def main():
    os.environ["DETTATO_WEIGHTS"] = sys.argv[1]
    from dettato import audio as A
    from dettato.pipeline import Dettato
    x = A.load(sys.argv[3]).at(16000)
    m = Dettato.from_pretrained("cpu")
    with torch.no_grad():
        t0 = time.time(); ref = m.pitched(x); t_ref = time.time() - t0
        m.transcriber.model = OrtLaneNet(m.transcriber.model, sys.argv[2])
        t0 = time.time(); got = m.pitched(x); t_got = time.time() - t0
    a, b = notes_of(ref[3]), notes_of(got[3])
    same_inst = len(set(a) & set(b))
    print("audio %.1f s | pytorch cpu %.1f s | onnx %.1f s (network %.1f s)" % (len(x) / 16000, t_ref, t_got, m.transcriber.model.seconds))
    print("repaired notes: pytorch %d, onnx %d, same onset (1 ms) and pitch %d" % (len(ref[0]["onset"]), len(got[0]["onset"]),
          len(set(zip(np.round(ref[0]["onset"], 3), ref[0]["pitch"])) & set(zip(np.round(got[0]["onset"], 3), got[0]["pitch"])))))
    print("tracks: pytorch %s | onnx %s | notes identical incl. track %d of %d" % (
        [(g["instrument"], len(g["notes"])) for g in ref[3]], [(g["instrument"], len(g["notes"])) for g in got[3]], same_inst, len(a)))


if __name__ == "__main__":
    main()
