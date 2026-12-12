#!/usr/bin/env python3
"""Independent EA-XA v1 frame decoder oracle and short encoder round-trip test."""
import importlib.util
import math
import struct
from pathlib import Path

ENCODER = Path(__file__).with_name("ea_xa_encoder_prototype.py")
spec = importlib.util.spec_from_file_location("encoder", ENCODER)
enc = importlib.util.module_from_spec(spec)
spec.loader.exec_module(enc)

COEF1 = (0, 240, 460, 392)
COEF2 = (0, 0, -208, -220)


def oracle_decode(payload: bytes, sample_count: int):
    h1, h2 = struct.unpack_from("<hh", payload, 0)
    frames = payload[4:]
    result = []
    needed = math.ceil(sample_count / 28)
    assert len(frames) == needed * 15, (len(frames), needed)
    for frame_no in range(needed):
        frame = frames[frame_no * 15:(frame_no + 1) * 15]
        info = frame[0]
        predictor, shift = info >> 4, (info & 0x0F) + 8
        c1, c2 = COEF1[predictor], COEF2[predictor]
        for i in range(28):
            byte = frame[1 + i // 2]
            nibble = (byte >> 4) & 0x0F if i % 2 == 0 else byte & 0x0F
            signed = nibble if nibble < 8 else nibble - 16
            expanded = (signed << 28) >> shift
            sample = (expanded + c1 * h1 + c2 * h2 + 128) >> 8
            sample = max(-32768, min(32767, sample))
            result.append(sample)
            h2, h1 = h1, sample
    return result[:sample_count]


def make_signal(n, phase):
    # Quiet two-tone test signal avoids clipping and exercises predictor changes.
    return [int(9000 * math.sin(2 * math.pi * 440 * i / 36000 + phase)
                + 2500 * math.sin(2 * math.pi * 997 * i / 36000))
            for i in range(n)]


def main():
    n = 3600
    source = [make_signal(n, 0.0), make_signal(n, 0.37)]
    block = enc.make_scdl_block(source)
    assert block[:4] == b"SCDl"
    block_size, samples = struct.unpack_from("<II", block, 4)
    assert block_size == len(block) and samples == n
    off_l, off_r = struct.unpack_from("<II", block, 12)
    base = 20
    payload_len = 4 + math.ceil(n / 28) * 15
    assert off_l == 0 and off_r == payload_len, (off_l, off_r, payload_len)

    errors = []
    for channel, offset in enumerate((off_l, off_r)):
        payload = block[base + offset:base + offset + payload_len]
        decoded = oracle_decode(payload, n)
        assert len(decoded) == n
        mse = sum((a - b) ** 2 for a, b in zip(source[channel], decoded)) / n
        rmse = math.sqrt(mse)
        errors.append(rmse)
        assert rmse < 1800, f"channel {channel} RMSE too high: {rmse:.2f}"
    print(f"Independent EA-XA v1 round-trip passed; RMSE L/R = {errors[0]:.1f}/{errors[1]:.1f}")

if __name__ == "__main__":
    main()
