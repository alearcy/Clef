"""D139: reference values for Clef's port of Dettato's decoders and front ends (Tests/DettatoTests.cpp).

The inputs are synthetic and built by integer recipes that Tests/DettatoTests.cpp repeats exactly (the test audio by a sine
formula), so the fixture holds only Dettato's outputs on them: no music, no weights. The networks are replaced by fixed
formulas of their inputs; the decoders around them run unmodified.

usage: python -I make_fixtures.py OUT.bin     (with the dettato package 2.0.1 importable)

Format: "DTF1", then per array: u32 name length, name, u8 type (f: float32, d: float64, q: int64), u32 rank, u32 dims, data.
"""
import math
import struct
import sys

import numpy as np
import torch

T_FRAMES = 1300                 # 26 s of 20 ms frames: three repairer windows and three grouper windows
C_H = 368


# ------------------------------------------------------------------------------------------- the shared recipes
def test_audio(n, sr, seed=12345):
    """A few harmonic tones, a slow tremolo, noise and decaying clicks every 0.25 s (float64 sines, float32 result)."""
    t = np.arange(n, dtype=np.float64) / sr
    s = np.empty(n, np.uint64)
    v = seed
    for i in range(n):
        v = (v * 1664525 + 1013904223) & 0xFFFFFFFF
        s[i] = v
    noise = (s >> np.uint64(8)).astype(np.float64) / 16777216.0 - 0.5
    x = (0.25 * np.sin(2 * math.pi * 220.0 * t) + 0.15 * np.sin(2 * math.pi * 440.0 * t + 0.3)
         + 0.1 * np.sin(2 * math.pi * 659.25 * t) * (0.5 + 0.5 * np.sin(2 * math.pi * 0.5 * t))
         + 0.08 * np.sin(2 * math.pi * 110.0 * t) + 0.02 * noise
         + 0.5 * np.exp(-np.mod(t, 0.25) * 60.0) * noise)
    return x.astype(np.float32)


def detuned_audio(n, sr):
    """Harmonic tones 23 cents above A440."""
    t = np.arange(n, dtype=np.float64) / sr
    f = 220.0 * 2 ** (23 / 1200)
    x = sum(a * np.sin(2 * math.pi * f * m * t) for a, m in ((0.3, 1), (0.15, 2), (0.1, 3), (0.2, 1.5), (0.1, 3.0 * 1.25)))
    return x.astype(np.float32)


def note_events():
    ev, i = [], 0
    while True:
        s = 8 + 23 * i + (i * i * 7) % 11
        if s >= T_FRAMES - 5:
            return ev
        ev.append((s, (i * 29 + (i // 7) * 5) % 60 + 14, 6 + (i * 13) % 45, 2 if i % 6 == 5 else 1))
        i += 1


def test_maps():
    t = np.arange(T_FRAMES, dtype=np.uint64)[:, None]
    k = np.arange(88, dtype=np.uint64)[None, :]
    M = np.stack([((t * np.uint64(73856093)) ^ (k * np.uint64(19349663)) ^ np.uint64((h + 1) * 83492791)) & np.uint64(0xFFFFFFFF)
                  for h in range(6)]).astype(np.int64) % 251
    for s, key, dur, voice in note_events():
        h0 = 0 if voice == 1 else 3
        for dt in range(-2, 3):
            if 0 <= s + dt < T_FRAMES:
                M[h0, s + dt, key] = max(M[h0, s + dt, key], 3900 - 1100 * abs(dt))
        for tt in range(s, min(s + dur, T_FRAMES)):
            M[h0 + 1, tt, key] = max(M[h0 + 1, tt, key], 3300 + (tt * 7 + key) % 300)
        e = s + dur
        for dt in range(-2, 3):
            if 0 <= e + dt < T_FRAMES:
                M[h0 + 2, e + dt, key] = max(M[h0 + 2, e + dt, key], 3000 - 1000 * abs(dt))
        if key + 12 < 88:
            M[h0, s, key + 12] = max(M[h0, s, key + 12], 1500)
    maps = (M.astype(np.float64) / 4096.0).astype(np.float32)
    return {name: maps[i] for i, name in enumerate(("onset", "frame", "offset", "onset2", "frame2", "offset2"))}


def test_states(stem):
    out = np.empty((T_FRAMES, 88, C_H), np.float16)
    k = np.arange(88, dtype=np.int64)[:, None]
    c = np.arange(C_H, dtype=np.int64)[None, :]
    for t in range(T_FRAMES):
        if stem:
            v = (t * 61 + k * 43 + c * 29 + (t + k * c) % 89) % 251 - 125
        else:
            v = (t * 131 + k * 31 + c * 17 + (t * k + c) % 97) % 257 - 128
        out[t] = (v / 64.0).astype(np.float16)
    return out


def repair_logits(pitch):
    """The repairer's outputs for one window's notes (pitch [n] int64) -> keep [n], don [n,201], dur [n,161], ins [n,2,579]."""
    n = len(pitch)
    q = np.arange(n)[:, None]
    p = pitch[:, None]
    keep = (((q * 37 + p * 3) % 23 - 8) / np.float32(4.0)).astype(np.float32)[:, 0]
    j = np.arange(201)[None, :]
    don = (-((j - (100 + (q * 7 + p) % 21 - 10)) ** 2) / np.float32(40.0)).astype(np.float32)
    j = np.arange(161)[None, :]
    dur = (-((j - (80 + (q * 5 + p) % 9 - 4)) ** 2) / np.float32(10.0)).astype(np.float32)
    ins = np.zeros((n, 2, 579), np.float32)
    for s in range(2):
        ins[:, s, 0] = (((q * 11 + s * 5 + p) % 13 - 9) / np.float32(2.0))[:, 0]
        j = np.arange(49)[None, :]
        ins[:, s, 1:50] = -((j - (24 + (q + s * 3) % 7 - 3)) ** 2) / np.float32(4.0)
        j = np.arange(401)[None, :]
        ins[:, s, 50:451] = -((j - (100 + (q * 3 + s) % 40)) ** 2) / np.float32(30.0)
        j = np.arange(128)[None, :]
        ins[:, s, 451:] = -((j - (40 + (q + s) % 30)) ** 2) / np.float32(20.0)
    return keep, don, dur, ins


def grouper_outputs(notes):
    """The grouper network's outputs from its note inputs (B, N, 12): instrument logits, embeddings, note states."""
    p = notes[..., 2]
    band = (p >= 48).float() + (p >= 72).float()
    pref = torch.where(band == 0, 27, torch.where(band == 1, 0, 30))
    c = torch.arange(73, dtype=torch.float32)
    inst = (c == pref[..., None]).float() * 5.0 + 0.3 * torch.sin(0.7 * c + 0.05 * p[..., None])
    d = torch.arange(32, dtype=torch.float32)
    emb = torch.cos(0.9 * d + band[..., None] * 2.1) + 0.05 * torch.sin(0.3 * d + p[..., None] * 0.1)
    d = torch.arange(176, dtype=torch.float32)
    h = torch.sin(0.13 * d * (band[..., None] + 1) + 0.01 * p[..., None])
    return dict(inst=inst, emb=emb, h=h)


def track_head():
    dims, layers = (182, 24, 24, 73), []
    for li in range(3):
        o = np.arange(dims[li + 1])[:, None]
        i = np.arange(dims[li])[None, :]
        layers.append(((((o * 7 + i * 13 + li * 5) % 17) - 8) / 40.0, (((np.arange(dims[li + 1]) * 3 + li) % 5) - 2) / 10.0))
    return layers


# ------------------------------------------------------------------------------------------- the references
class Writer:
    def __init__(self, path):
        self.f = open(path, "wb")
        self.f.write(b"DTF1")

    def add(self, name, a, kind="f"):
        a = np.ascontiguousarray(a, {"f": np.float32, "d": np.float64, "q": np.int64}[kind])
        nb = name.encode()
        self.f.write(struct.pack("<I", len(nb)) + nb + kind.encode() + struct.pack("<I", a.ndim))
        self.f.write(struct.pack(f"<{a.ndim}I", *a.shape))
        self.f.write(a.tobytes())


def frame_sample(x, frames):
    return x[:, frames, :]


def main():
    import importlib
    DF = importlib.import_module("dettato.drums.features")
    from dettato.drums.infer import peaks
    from dettato.evidence import model as EM
    from dettato.evidence.features import evidence_from_run
    from dettato.evidence.repair import EvidenceRepairer, _window_batch, input_notes
    from dettato.grouper import retune
    from dettato.grouper.core import Grouper, _Song, song_windows
    from dettato.grouper.decode import decode
    from dettato.grouper.front import Front
    from dettato.transcriber.core import Transcriber
    from dettato.transcriber.frontend import HCQT

    torch.set_num_threads(1)
    w = Writer(sys.argv[1])

    # front ends
    audio = test_audio(26 * 16000, 16000)
    frames = [0, 1, 2] + list(range(100, 800, 100)) + [798, 799]
    w.add("hcqt.frames", np.array(frames), "q")
    with torch.no_grad():
        X = HCQT()(torch.from_numpy(audio[:128000])[None])[0].numpy()
        w.add("hcqt", frame_sample(X, frames))
        gX, gP = Front()(torch.from_numpy(audio[:64000])[None])
    gframes = list(range(0, 400, 50)) + [199, 200, 201, 399]
    w.add("front.frames", np.array(gframes), "q")
    w.add("front.X", frame_sample(gX[0].numpy(), gframes))
    w.add("front.P", gP[0].numpy()[:, gframes])

    x44 = test_audio(int(1.5 * 44100), 44100, seed=777)
    import soxr
    x16 = soxr.resample(x44, 44100, 16000).astype(np.float32)
    w.add("drums.audio16k", x16)
    full = DF.features(x44).astype(np.float32)
    w.add("drums.features", full[:, :160])

    delta, strength, shift, r = retune.ratio(detuned_audio(8 * 16000, 16000))
    w.add("tuning", np.array([delta, strength, shift, r]), "d")
    delta, strength, shift, r = retune.ratio(audio[:8 * 16000])
    w.add("tuning.plain", np.array([delta, strength, shift, r]), "d")

    # drum peaks on a formula of probabilities
    t = np.arange(300)[:, None]
    k = np.arange(61)[None, :]
    logits = (((t * 17 + k * 5) % 41) - 30) / np.float32(4.0)
    vel = (((t * 3 + k * 11) % 29) - 14) / np.float32(5.0)
    prob = torch.sigmoid(torch.from_numpy(logits.astype(np.float32))).numpy()
    vprob = torch.sigmoid(torch.from_numpy(vel.astype(np.float32))).numpy()
    fr, ln = peaks(prob, 0.5)
    w.add("drums.hits", np.stack([fr / 50.0, ln + 27.0, np.clip(vprob[fr, ln], 0.05, 1.0)], 1) if len(fr) else np.zeros((0, 3)), "d")

    # transcriber notes, evidence, repairer
    maps = test_maps()
    H = torch.from_numpy(test_states(False))
    S = torch.from_numpy(test_states(True))
    tr = Transcriber.__new__(Transcriber)
    tr.th = dict(on_th=0.25, off_th=0.3, fr_th=0.4, fr_low_frames=2, on_nms=3, v2_th=0.3)
    tr.hop, tr.device = 0.02, torch.device("cpu")
    res, ev = evidence_from_run(tr, maps, H)
    w.add("notes", np.stack([res["onset"], res["offset"], res["pitch"], res["conf"], res["slot"]], 1), "d")
    w.add("evidence", ev[:40])                  # the first rows only: the fixture stays small

    class Fake(EM.Repairer):
        def forward(self, b):
            keep, don, dur, ins = repair_logits(b["pitch"][0].numpy())
            return dict(keep=torch.from_numpy(keep)[None], don=torch.from_numpy(don)[None], dur=torch.from_numpy(dur)[None],
                        ins=torch.from_numpy(ins)[None])

    k_in, order = input_notes(res)
    w.add("repair.order", order, "q")
    w.add("repair.inputs", np.stack([k_in["pitch"], k_in["vel"], k_in["on"], k_in["off"]], 1), "d")
    ev_sorted = ev[order]
    ctx, grid = [], []
    end, on = float(k_in["off"].max()), k_in["on"]
    for t0 in np.arange(0, end + EM.L_WIN, EM.L_WIN):
        lo, hi = int(np.searchsorted(on, t0)), int(np.searchsorted(on, t0 + EM.L_WIN))
        if hi <= lo:
            continue
        b = _window_batch(k_in[lo:hi], ev_sorted[lo:hi], float(t0), "cpu")
        ctx.append(EM.context_features(b)[0].numpy())
        grid.append(EM.grid_features(b)[0].numpy())
    w.add("repair.context", np.concatenate(ctx))
    w.add("repair.grid", np.concatenate(grid))
    rep = EvidenceRepairer(Fake(), keep_th=0.4, insert_th=0.6)
    e = rep.edits(k_in, ev_sorted)
    w.add("repair.edits", np.stack(e[:3], 1), "d")
    w.add("repair.inserts", np.array(e[3], np.float64).reshape(-1, 4), "d")
    out = rep.apply(k_in, e)
    w.add("repair.notes", np.stack([out["onset"], out["offset"], out["pitch"], out["score"], out["inserted"]], 1), "d")

    # grouper
    notes = np.stack([out["onset"], np.maximum(out["offset"], out["onset"] + 0.03), out["pitch"].astype(np.float64)], 1)
    meta, feat, fsc = Grouper.features_from_run(None, maps, {"hidden": H, "stem": S}, notes, tr)
    w.add("group.meta", meta)
    w.add("group.taps", (feat.astype(np.float32) * fsc.astype(np.float32)[..., None])[:24])
    wins = song_windows(meta[:, 0], 24.0, 12.0, 768)
    song = _Song(audio, meta, feat, fsc)
    probes = []
    for t0, sel in wins:
        a = song.audio_slice(t0 - 0.5, 408000)
        probes.append([t0, len(sel), sel[0], sel[-1], float(a.astype(np.float64).sum()), a[0], a[8000], a[100000], a[407999]])
    w.add("group.windows", np.array(probes), "d")

    class FakeNet(torch.nn.Module):
        def forward(self, batch):
            return grouper_outputs(batch["notes"])

    g = Grouper.__new__(Grouper)
    g.device, g.model = torch.device("cpu"), FakeNet()
    g.window_s, g.window_hop, g.max_notes, g.batch = 24.0, 0.5, 768, 8
    th = track_head()
    on, off, pitch = meta[:, 0].astype(np.float64), meta[:, 1].astype(np.float64), meta[:, 2].round().astype(np.int64)
    conf = np.where(meta[:, 3] > 0.5, meta[:, 5], meta[:, 4])
    groups = decode(g.predict(song), (on, off, pitch.astype(np.float64)), th)
    rows = []
    for ti, trk in enumerate(Grouper._tracks(on, off, pitch, conf, groups)):
        from dettato.grouper.instruments import INSTRUMENTS
        for n in trk["notes"]:
            rows.append([ti, INSTRUMENTS.index(trk["instrument"]), *n])
    w.add("group.tracks", np.array(rows, np.float64).reshape(-1, 6), "d")
    print("notes", len(res["onset"]), "repaired", len(out["onset"]), "windows", len(wins), "tracks",
          len({r[0] for r in rows}), "drum hits", len(fr))


if __name__ == "__main__":
    main()
