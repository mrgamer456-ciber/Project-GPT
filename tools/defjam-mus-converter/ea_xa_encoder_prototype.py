#!/usr/bin/env python3
"""Experimental EA-XA v1 frame/SCDl encoder for Def Jam PS2 research.

This is NOT a complete .MUS writer yet. It emits SCDl chunks only; SCHl/SCCl
section metadata and the game's multi-section container still need rebuilding.
"""
from __future__ import annotations

import argparse
import math
import struct
import wave
from pathlib import Path

COEF1 = (0, 240, 460, 392)
COEF2 = (0, 0, -208, -220)
FRAME_SAMPLES = 28
FRAME_BYTES = 15
BLOCKS_PER_SECOND = 15


def _clamp16(value: int) -> int:
    return max(-32768, min(32767, value))


def _decode_nibble(nibble: int, shift: int, c1: int, c2: int,
                   hist1: int, hist2: int) -> int:
    # Exact integer form of vgmstream's EA-XA v1 decoder.
    signed_nibble = nibble if nibble < 8 else nibble - 16
    delta = (signed_nibble << 28) >> (shift + 8)
    return _clamp16((delta + c1 * hist1 + c2 * hist2 + 128) >> 8)


def encode_frame(samples: list[int], hist1: int, hist2: int):
    """Encode up to 28 mono PCM16 samples; returns 15-byte frame and new history."""
    if not samples or len(samples) > FRAME_SAMPLES:
        raise ValueError("A frame must contain 1..28 samples")
    padded = samples + [0] * (FRAME_SAMPLES - len(samples))
    best = None

    # Exhaustive predictor/scale search with decoder-identical feedback.
    for predictor in range(4):
        c1, c2 = COEF1[predictor], COEF2[predictor]
        for shift in range(16):
            h1, h2 = hist1, hist2
            nibbles = []
            error = 0
            for target in padded:
                predicted = (c1 * h1 + c2 * h2 + 128) >> 8
                step = 1 << (12 - shift) if shift <= 12 else 1
                q = int(round((target - predicted) / step))
                q = max(-8, min(7, q))
                decoded = _decode_nibble(q & 0xF, shift, c1, c2, h1, h2)
                error += (target - decoded) ** 2
                nibbles.append(q & 0xF)
                h2, h1 = h1, decoded
            candidate = (error, predictor, shift, nibbles, h1, h2)
            if best is None or candidate[0] < best[0]:
                best = candidate

    _, predictor, shift, nibbles, new_h1, new_h2 = best
    frame = bytearray(FRAME_BYTES)
    frame[0] = (predictor << 4) | shift
    for i in range(14):
        frame[1 + i] = (nibbles[2 * i] << 4) | nibbles[2 * i + 1]
    return bytes(frame), new_h1, new_h2


def encode_channel(samples: list[int]) -> tuple[bytes, bytes]:
    if not samples:
        raise ValueError("Audio channel is empty")
    # EA-XA v1 stores the two starting predictor samples before frame data.
    hist1 = hist2 = _clamp16(samples[0])
    history = struct.pack("<hh", hist1, hist2)
    encoded = bytearray()
    for pos in range(0, len(samples), FRAME_SAMPLES):
        frame, hist1, hist2 = encode_frame(samples[pos:pos + FRAME_SAMPLES],
                                           hist1, hist2)
        encoded.extend(frame)
    return history, bytes(encoded)


def make_scdl_block(channels: list[list[int]]) -> bytes:
    if len(channels) not in (1, 2):
        raise ValueError("Only mono or stereo is supported")
    sample_count = len(channels[0])
    if sample_count == 0 or any(len(ch) != sample_count for ch in channels):
        raise ValueError("Channels must have the same non-zero sample count")

    channel_payloads = []
    for ch in channels:
        history, frames = encode_channel(ch)
        channel_payloads.append(history + frames)

    header_size = 12 + 4 * len(channels)
    offsets = []
    cursor = 0
    for payload in channel_payloads:
        offsets.append(cursor)
        cursor += len(payload)

    body = b"".join(struct.pack("<I", off) for off in offsets)
    body += b"".join(channel_payloads)
    total_size = header_size + len(body)
    return (b"SCDl" + struct.pack("<II", total_size, sample_count) + body)


def read_wav(path: Path):
    with wave.open(str(path), "rb") as wav:
        channels = wav.getnchannels()
        rate = wav.getframerate()
        width = wav.getsampwidth()
        frames = wav.getnframes()
        raw = wav.readframes(frames)
    if channels not in (1, 2) or width != 2:
        raise ValueError("Input must be mono/stereo PCM16 WAV")
    if rate != 36000:
        raise ValueError(f"Expected 36000 Hz for MAIN.MUS, got {rate} Hz")
    values = struct.unpack("<" + "h" * (len(raw) // 2), raw)
    split = [list(values[c::channels]) for c in range(channels)]
    return split


def encode_wav_to_scdl(wav_path: Path, output_path: Path):
    channels = read_wav(wav_path)
    total = len(channels[0])
    block_no = 1
    coded = 0
    with output_path.open("wb") as out:
        while coded < total:
            target = (block_no * 36000) // BLOCKS_PER_SECOND
            count = target - coded
            count = max(FRAME_SAMPLES, math.ceil(count / FRAME_SAMPLES) * FRAME_SAMPLES)
            count = min(count, total - coded)
            block_channels = [ch[coded:coded + count] for ch in channels]
            out.write(make_scdl_block(block_channels))
            coded += count
            block_no += 1


def main():
    parser = argparse.ArgumentParser(description="Experimental WAV to EA-XA SCDl encoder")
    parser.add_argument("input_wav", type=Path)
    parser.add_argument("output_scdl", type=Path)
    args = parser.parse_args()
    encode_wav_to_scdl(args.input_wav, args.output_scdl)
    print(f"Wrote experimental SCDl stream: {args.output_scdl}")


if __name__ == "__main__":
    main()
