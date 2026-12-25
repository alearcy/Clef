# Demucs's six-stem network for Clef (D146)

`htdemucs_6s.onnx` is the network of [Demucs](https://github.com/adefossez/demucs) 4.1.0 (tag `v4.1.0`, commit
`6a604bb002d12c4fbabb303ba64db40b5c5743f0`, MIT, Copyright Meta Platforms) with the weights `5c90dfd2` of
[adefossez/HTDemucs-6s](https://huggingface.co/adefossez/HTDemucs-6s), revision
`3c5ee475be622df764938de97e4281a7b07ffa58`, exported by `Tools/demucs/export.py` of
[Clef](https://github.com/alearcy/Clef). The spectrogram and its inverse are not in the graph; the weights keep their
published half precision.

The page of the weights states no licence of its own. The network was trained on MUSDB18, which is for non-commercial
use, and 800 other songs.

- `export.py OUT_FOLDER` writes the network and compares it with PyTorch.
- `make_fixtures.py OUT.bin` writes `Tests/Fixtures/demucs-parity.bin`.
