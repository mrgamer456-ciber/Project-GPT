#!/usr/bin/env python3
"""Experimental EA-XA v1 frame/SCDl encoder for Def Jam PS2 research.

This emits EA-XA SCDl blocks. The complete container writer is implemented
separately in ea_mus_writer.py and currently supports same-duration section replacement.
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
    signed_nibble = nibble if nibble < 8 else nibble - 16
    delta = (signed_nibble << 28) >> (shift + 8)
    return _clamp16((delta + c1 * hist1 + c2 * hist2 + 128) >> 8)


def encode_frame(samples: list[int], hist1: int, hist2: int):
    if not samples or len(samples) > FRAME_SAMPLES:
        raise ValueError("A frame must contain 1..28 samples")
    padded = samples + [0] * (FRAME_SAMPLES - len(samples))
    best = None
    for predictor in range(4):
        c1, c2 = COEF1[predictor], COEF2[predictor]
        for shift in range(16):
            h1, h2 = hist1, hist2
            nibbles = []
            error = 0
            for target in padded:
                predicted = (c1 * h1 + c2 * h2 + 128) >> 8
                step = 2.0 ** (12 - shift)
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


def encode_channel(samples: list[int], hist1: int = 0, hist2: int = 0):
    """Return 4-byte starting history, coded frames, and final decoder history."""
    if not samples:
        raise ValueError("Audio channel is empty")
    history = struct.pack("<hh", _clamp16(hist1), _clamp16(hist2))
    encoded = bytearray()
    for pos in range(0, len(samples), FRAME_SAMPLES):
        frame, hist1, hist2 = encode_frame(
            samples[pos:pos + FRAME_SAMPLES], hist1, hist2
        )
        encoded.extend(frame)
    return history, bytes(encoded), hist1, hist2


def make_scdl_block_with_state(channels: list[list[int]], histories=None):
    if len(channels) not in (1, 2):
        raise ValueError("Only mono or stereo is supported")
    sample_count = len(channels[0])
    if sample_count == 0 or any(len(ch) != sample_count for ch in channels):
        raise ValueError("Channels must have the same non-zero sample count")
    if histories is None:
        histories = [(0, 0) for _ in channels]
    if len(histories) != len(channels):
        raise ValueError("One history pair is required per channel")

    payloads = []
    final_histories = []
    for channel, (hist1, hist2) in zip(channels, histories):
        history, frames, end_h1, end_h2 = encode_channel(channel, hist1, hist2)
        payload = bytearray(history + frames)
        if len(payload) & 1:
            payload.append(0)
        payloads.append(bytes(payload))
        final_histories.append((end_h1, end_h2))

    offsets = []
    cursor = 0
    for payload in payloads:
        offsets.append(cursor)
        cursor += len(payload)
    body = b"".join(struct.pack("<I", off) for off in offsets) + b"".join(payloads)
    block = b"SCDl" + struct.pack("<II", 12 + len(body), sample_count) + body
    return block, final_histories


def make_scdl_block(channels: list[list[int]]) -> bytes:
    block, _ = make_scdl_block_with_state(channels)
    return block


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
    return [list(values[c::channels]) for c in range(channels)]


def encode_wav_to_scdl(wav_path: Path, output_path: Path):
    channels = read_wav(wav_path)
    total = len(channels[0])
    block_no = 1
    coded = 0
    histories = [(0, 0) for _ in channels]
    with output_path.open("wb") as out:
        while coded < total:
            target = (block_no * 36000) // BLOCKS_PER_SECOND
            count = target - coded
            count = max(FRAME_SAMPLES, math.ceil(count / FRAME_SAMPLES) * FRAME_SAMPLES)
            count = min(count, total - coded)
            block_channels = [ch[coded:coded + count] for ch in channels]
            block, histories = make_scdl_block_with_state(block_channels, histories)
            out.write(block)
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
