"""Write the 16-bit stereo 48 kHz WAV sources of the T20 media import fixtures.

Usage: python3 -I make_sources.py <output-folder>
See fixtures/t20/README.md for the encoder commands and the expected decoded content.
"""
import math
import struct
import sys
import wave

out = sys.argv[1]
N = 9600


def pattern(i, seed):
    if 480 <= i < 4000 or 5600 <= i < 9120:
        left = ((i * 37 + seed * 101) % 2001) - 1000
        right = -(((i * 53 + seed * 211) % 1601) - 800)
        return left, right
    return 0, 0


def tone(i):
    if 2400 <= i < 7200:
        v = round(8192 * math.sin(2 * math.pi * 1000 * i / 48000))
        return v, -v
    return 0, 0


def write(path, fn):
    w = wave.open(path, 'wb')
    w.setnchannels(2)
    w.setsampwidth(2)
    w.setframerate(48000)
    w.writeframes(b''.join(struct.pack('<hh', *fn(i)) for i in range(N)))
    w.close()


write(out + '/aiff-source.wav', lambda i: pattern(i, 1))
write(out + '/flac-source.wav', lambda i: pattern(i, 2))
write(out + '/mp3-source.wav', tone)
