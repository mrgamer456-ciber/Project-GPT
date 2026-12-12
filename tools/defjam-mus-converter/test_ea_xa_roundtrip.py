#!/usr/bin/env python3
"""EA-XA v1 encoder/decoder round-trip and real MAIN.MUS block-shape tests."""
import importlib.util
import math
import struct
from pathlib import Path

ENCODER = Path(__file__).with_name("ea_xa_encoder_prototype.py")
spec = importlib.util.spec_from_file_location("encoder", ENCODER)
enc = importlib.util.module_from_spec(spec)
spec.loader.exec_module(enc)

COEF1 = (0, 240, 460, 392)


def oracle_decode(payload: bytes, sample_count: int):
    h1, h2 = struct.unpack_from("<hh", payload, 0)
    needed = math.ceil(sample_count / 28)
    frames = payload[4:4 + needed * 15]
    assert len(frames) == needed * 15
    result = []
    for frame_no in range(needed):
        frame = frames[frame_no * 15:(frame_no + 1) * 15]
        info = frame[0]
        predictor, shift = info >> 4, (info & 0x0F) + 8
        c1, c2 = COEF1[predictor], (0, 0, -208, -220)[predictor]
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
    return [
        int(9000 * math.sin(2 * math.pi * 440 * i / 36000 + phase)
            + 2500 * math.sin(2 * math.pi * 997 * i / 36000))
        for i in range(n)
    ]


def check_block(n, expected_size):
    source = [make_signal(n, 0.0), make_signal(n, 0.37)]
    block = enc.make_scdl_block(source)
    size, samples = struct.unpack_from("<II", block, 4)
    off_l, off_r = struct.unpack_from("<II", block, 12)
    assert size == len(block) == expected_size, (n, size, len(block), expected_size)
    assert samples == n and off_l == 0
    channel_len = 4 + math.ceil(n / 28) * 15
    channel_len += channel_len & 1
    assert off_r == channel_len, (n, off_r, channel_len)

    errors = []
    for channel, offset in enumerate((off_l, off_r)):
        payload = block[20 + offset:20 + offset + channel_len]
        decoded = oracle_decode(payload, n)
        rmse = math.sqrt(
            sum((a - b) ** 2 for a, b in zip(source[channel], decoded)) / n
        )
        errors.append(rmse)
        assert rmse < 1800, f"channel {channel} RMSE too high: {rmse:.2f}"
    return errors


def main():
    errors = check_block(3600, 3900)
    check_block(2408, 2608)
    check_block(2380, 2580)
    print(
        "EA-XA v1 round-trip passed; RMSE L/R = "
        f"{errors[0]:.1f}/{errors[1]:.1f}"
    )
    print("MAIN.MUS SCDl shapes passed: 2408 samples -> 2608 bytes; 2380 -> 2580 bytes")


if __name__ == "__main__":
    main()
