"""D146: export Demucs 4.1.0's six-stem network (htdemucs_6s) to ONNX for Clef, without its STFT and inverse STFT.

The STFT, its inverse, the normalisation and the window overlap are Clef's (Source/Demucs.cpp).
Inputs: mix (1, 2, 343980) samples at 44.1 kHz; spec (1, 4, 2048, 336), the spectrogram as channels
[left re, left im, right re, right im]. Outputs: freq (1, 6, 4, 2048, 336), the same layout per source, and
time (1, 6, 2, 343980). Sources: drums, bass, other, vocals, guitar, piano.
The published weights are half precision: they are stored so, each with a Cast, and the network computes in single.

usage: python -I export.py OUT_FOLDER
needs: demucs @ git+https://github.com/adefossez/demucs@6a604bb002d12c4fbabb303ba64db40b5c5743f0, onnx, onnxruntime
"""
import sys
from pathlib import Path

import numpy as np
import onnx
import onnxruntime
import torch
from demucs.hf import load_safetensors_model
from huggingface_hub import hf_hub_download
from onnx import TensorProto, helper, numpy_helper

REPOSITORY, REVISION, SIGNATURE = "adefossez/HTDemucs-6s", "3c5ee475be622df764938de97e4281a7b07ffa58", "5c90dfd2"
SOURCES = ["drums", "bass", "other", "vocals", "guitar", "piano"]
SAMPLES = 343980


def load():
    model = load_safetensors_model(hf_hub_download(REPOSITORY, f"{SIGNATURE}.safetensors", revision=REVISION)).eval()
    assert model.sources == SOURCES and model.samplerate == 44100 and int(model.segment * model.samplerate) == SAMPLES
    return model


class Core(torch.nn.Module):
    """HTDemucs.forward with the spectrogram given and both branches returned before the inverse STFT and the sum."""

    def __init__(self, model):
        super().__init__()
        self.model = model

    def forward(self, mix, spec):
        found = {}

        def mask(_, x):
            found["freq"] = x
            return None

        replaced = {"_spec": lambda x: None, "_magnitude": lambda z: spec, "_mask": mask,
                    "_ispec": lambda z, length=None, scale=0: 0.0}
        self.model.__dict__.update(replaced)
        try:
            time = self.model(mix)
        finally:
            for name in replaced:
                del self.model.__dict__[name]
        return found["freq"], time


def halve(graph):
    """Single-precision weights that half precision holds exactly are stored so, behind a Cast."""
    casts, halved = [], 0
    for tensor in graph.initializer:
        if tensor.data_type != TensorProto.FLOAT:
            continue
        values = numpy_helper.to_array(tensor)
        with np.errstate(over="ignore"):
            half = values.astype(np.float16)
        if values.size < 16 or not np.array_equal(half.astype(np.float32), values):
            continue
        name = tensor.name
        tensor.CopyFrom(numpy_helper.from_array(half, name + "_half"))
        casts.append(helper.make_node("Cast", [name + "_half"], [name], name=name + "_cast", to=TensorProto.FLOAT))
        halved += half.size
    nodes = casts + list(graph.node)
    del graph.node[:]
    graph.node.extend(nodes)
    return halved


def main():
    folder = Path(sys.argv[1])
    folder.mkdir(parents=True, exist_ok=True)
    target = folder / "htdemucs_6s.onnx"
    torch.backends.mha.set_fastpath_enabled(False)  # the fast path has no ONNX form
    model = load()
    mix = torch.randn(1, 2, SAMPLES, generator=torch.Generator().manual_seed(0)) * 0.1
    with torch.no_grad():
        spec = model._magnitude(model._spec(mix))
        freq, time = Core(model)(mix, spec)
        whole = model(mix)
        assert (model._ispec(model._mask(None, freq), SAMPLES) + time - whole).abs().max() < 1e-6
        torch.onnx.export(Core(model), (mix, spec), str(target), input_names=["mix", "spec"], output_names=["freq", "time"],
                          opset_version=17, dynamo=False)
    graph = onnx.load(str(target))
    total = sum(p.numel() for p in model.parameters())
    print("weights", total, "stored in half precision", halve(graph.graph))
    onnx.checker.check_model(graph)
    onnx.save(graph, str(target))
    session = onnxruntime.InferenceSession(str(target), providers=["CPUExecutionProvider"])
    for name, got, want in zip(("freq", "time"), session.run(None, {"mix": mix.numpy(), "spec": spec.numpy()}), (freq, time)):
        want = want.numpy()
        print(name, "error", round(float(10 * np.log10(((got - want) ** 2).sum() / (want ** 2).sum())), 1), "dB")
    print(target, target.stat().st_size, "bytes")


if __name__ == "__main__":
    main()
