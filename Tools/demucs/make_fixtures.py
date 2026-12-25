"""D146: reference values for Clef's port of Demucs's framing (Tests/DemucsTests.cpp, and the real network's check).

The input is synthetic and built by a recipe that the tests repeat, so the fixture holds only Demucs's outputs on it,
thinned out: no music, no weights. Demucs 4.1.0 runs unmodified; its random shift is off, as in Clef.

usage: python -I make_fixtures.py OUT.bin     (same environment as export.py)

Format: "DTF1", then per array: u32 name length, name, u8 type (f: float32), u32 rank, u32 dims, data.
"""
import importlib.util
import math
import struct
import sys
from pathlib import Path

import numpy as np
import torch
from demucs.apply import apply_model

RATE, SAMPLES = 44100, 343980


def signal(n):
    """Stereo: tones that differ per side, a bass line, noise bursts and clicks (float64 sines, float32 result)."""
    t = np.arange(n, dtype=np.float64) / RATE
    noise = np.empty(n)
    v = 2463534242
    for i in range(n):
        v = (v * 1664525 + 1013904223) & 0xFFFFFFFF
        noise[i] = (v >> 8) / 16777216.0 - 0.5
    beat = np.mod(t, 0.5)
    low = 0.2 * np.sin(2 * math.pi * 55.0 * t)
    drum = 0.6 * np.exp(-beat * 40.0) * noise
    left = 0.15 * np.sin(2 * math.pi * 220.0 * t) + 0.05 * np.sin(2 * math.pi * 1760.0 * t + 0.3)
    right = 0.12 * np.sin(2 * math.pi * 329.63 * t) * (0.5 + 0.5 * np.sin(2 * math.pi * 0.5 * t))
    return torch.from_numpy(np.stack([low + drum + left + 0.01, low + drum + right + 0.01]).astype(np.float32))


class Stand(torch.nn.Module):
    """In place of the network: each source is the window scaled by its number and by the position in the window."""
    samplerate, segment, sources = RATE, SAMPLES / RATE, list(range(6))

    def __init__(self):
        super().__init__()
        self.unused = torch.nn.Parameter(torch.zeros(1))

    def valid_length(self, length):
        return SAMPLES

    def forward(self, mix):
        ramp = 0.5 + 0.5 * torch.arange(mix.shape[-1], dtype=torch.float32) / SAMPLES
        return torch.stack([mix * (s + 1) / 7 * ramp for s in range(6)], 1)


def separate(model, wav):
    """demucs.api.Separator.separate_tensor without its random shift."""
    ref = wav.mean(0)
    mean, std = ref.mean(), ref.std() + 1e-8
    with torch.no_grad():
        out = apply_model(model, ((wav - mean) / std)[None], shifts=0, overlap=0.25)
    return out[0] * std + mean


def main():
    torch.set_num_threads(6)
    path = Path(__file__).resolve().parent / "export.py"
    spec = importlib.util.spec_from_file_location("clef_demucs_export", path)
    export = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(export)
    model = export.load()
    arrays = {}
    with torch.no_grad():
        channels = model._magnitude(model._spec(signal(SAMPLES)[None]))
        arrays["spec"] = channels.reshape(-1)[::997]
        # Not the spectrogram of any signal, so the inverse's overlap has to be the same too.
        uneven = channels * ((torch.arange(2048) % 7 + 1) / 8)[None, None, :, None]
        arrays["inverse"] = model._ispec(model._mask(None, uneven[:, None]), SAMPLES)[0, 0][:, ::101]
        for name, length in (("overlap", 700001), ("short", 100000), ("exact", 257985 * 2)):
            arrays[name] = separate(Stand(), signal(length))[:, :, ::501]
        arrays["network"] = separate(model, signal(RATE * 12))[:, :, ::211]
    with open(sys.argv[1], "wb") as f:
        f.write(b"DTF1")
        for name, value in arrays.items():
            value = value.contiguous().numpy().astype(np.float32)
            f.write(struct.pack("<I", len(name)) + name.encode() + b"f" + struct.pack("<I", value.ndim)
                    + struct.pack(f"<{value.ndim}I", *value.shape) + value.tobytes())
            print(name, value.shape, "rms", float(np.sqrt((value ** 2).mean())))


if __name__ == "__main__":
    main()
