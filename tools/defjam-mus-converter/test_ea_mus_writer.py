#!/usr/bin/env python3
"""Synthetic end-to-end test for same-duration EA MUS section replacement."""
import importlib.util
import math
import struct
import tempfile
import wave
from pathlib import Path

HERE = Path(__file__).resolve().parent


def load(name, filename):
    spec = importlib.util.spec_from_file_location(name, HERE / filename)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


encoder = load("encoder", "ea_xa_encoder_prototype.py")
container = load("container", "ea_mus_container.py")
writer = load("writer", "ea_mus_writer.py")


def make_wav(path, samples):
    with wave.open(str(path), "wb") as wav:
        wav.setnchannels(2)
        wav.setsampwidth(2)
        wav.setframerate(36000)
        raw = bytearray()
        for i in range(samples):
            left = int(6000 * math.sin(2 * math.pi * 440 * i / 36000))
            right = int(5000 * math.sin(2 * math.pi * 660 * i / 36000))
            raw.extend(struct.pack("<hh", left, right))
        wav.writeframes(raw)


def main():
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        source = root / "source.mus"
        wav_path = root / "replacement.wav"
        output = root / "output.mus"

        sample_counts = [2408, 2380, 690]
        histories = [(0, 0), (0, 0)]
        chunks = []
        for count in sample_counts:
            silent = [[0] * count, [0] * count]
            block, histories = encoder.make_scdl_block_with_state(silent, histories)
            chunks.append(block)

        header = b"SCHl" + struct.pack("<I", 56) + bytes(48)
        control = b"SCCl" + struct.pack("<II", 12, 0x44)
        end = b"SCEl" + struct.pack("<I", 8)
        original = header + control + b"".join(chunks) + end
        source.write_bytes(original)

        total_samples = sum(sample_counts)
        make_wav(wav_path, total_samples)
        block_count, sample_count, output_size = writer.replace_section(
            source, wav_path, output, 0
        )

        rebuilt = output.read_bytes()
        sections, totals, _, _ = container.parse(rebuilt)
        scdl = [c for c in sections[0]["chunks"] if c["id"] == "SCDl"]
        assert block_count == 3
        assert sample_count == total_samples
        assert output_size == len(original) == len(rebuilt)
        assert len(scdl) == 3
        assert [c["size"] for c in scdl] == [2608, 2580, 780]
        assert rebuilt != original
        assert totals["SCHl"] == totals["SCCl"] == totals["SCEl"] == 1
        print(
            "EA MUS writer end-to-end test passed: "
            "3 SCDl blocks replaced, metadata preserved, file size unchanged."
        )


if __name__ == "__main__":
    main()
