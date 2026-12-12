#!/usr/bin/env python3
"""Replace one MAIN.MUS section with same-duration PCM16 WAV audio.

The writer preserves SCHl/SCCl/SCEl metadata and all untouched sections. It
requires the replacement WAV to match the selected section's exact sample count.
This is a constrained first writer; it does not resize tracks or edit durations.
"""
from __future__ import annotations
import argparse
import importlib.util
from pathlib import Path


HERE = Path(__file__).resolve().parent


def load_module(name: str, filename: str):
    spec = importlib.util.spec_from_file_location(name, HERE / filename)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


container = load_module("ea_mus_container", "ea_mus_container.py")
encoder = load_module("ea_xa_encoder", "ea_xa_encoder_prototype.py")


def replace_section(input_mus: Path, input_wav: Path, output_mus: Path, section_index: int):
    original = input_mus.read_bytes()
    sections, _, _, _ = container.parse(original)
    if not 0 <= section_index < len(sections):
        raise ValueError(f"Section index must be 0..{len(sections) - 1}")

    section = sections[section_index]
    audio_chunks = [chunk for chunk in section["chunks"] if chunk["id"] == "SCDl"]
    if not audio_chunks:
        raise ValueError(f"Section {section_index} has no SCDl audio chunks")

    channels = encoder.read_wav(input_wav)
    if len(channels) == 1:
        channels = [channels[0], channels[0][:]]

    total_needed = sum(chunk["samples"] for chunk in audio_chunks)
    if len(channels[0]) != total_needed:
        raise ValueError(
            f"WAV length mismatch: section {section_index} needs {total_needed} "
            f"samples ({total_needed / 36000:.3f}s) per channel, but WAV has "
            f"{len(channels[0])}. Resample/trim/pad the WAV to this exact duration first."
        )

    cursor = 0
    # EA-XA decoder state continues across SCDl chunks; start a new stream at zero.
    histories = [(0, 0), (0, 0)]
    for chunk in audio_chunks:
        count = chunk["samples"]
        part = [channel[cursor:cursor + count] for channel in channels]
        block, histories = encoder.make_scdl_block_with_state(part, histories)
        if len(block) != chunk["size"]:
            raise ValueError(
                f"Encoded SCDl size mismatch at 0x{chunk['offset']:X}: "
                f"expected {chunk['size']}, got {len(block)}"
            )
        if int.from_bytes(block[8:12], "little") != count:
            raise ValueError("Encoded sample count mismatch")
        chunk["raw"] = block
        cursor += count

    rebuilt = container.rebuild(original, sections)
    if len(rebuilt) != len(original):
        raise ValueError("Rebuilt file changed size; refusing to write")

    verified_sections, totals, _, _ = container.parse(rebuilt)
    expected_blocks = sum(
        1 for parsed_section in sections
        for chunk in parsed_section["chunks"] if chunk["id"] == "SCDl"
    )
    if len(verified_sections) != len(sections) or totals["SCDl"] != expected_blocks:
        raise ValueError("Rebuilt container failed structural verification")

    output_mus.write_bytes(rebuilt)
    return len(audio_chunks), total_needed, len(rebuilt)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input_mus", type=Path)
    parser.add_argument("input_wav", type=Path)
    parser.add_argument("output_mus", type=Path)
    parser.add_argument("--section", type=int, required=True,
                        help="Zero-based SCHl section index to replace")
    args = parser.parse_args()

    blocks, samples, size = replace_section(
        args.input_mus, args.input_wav, args.output_mus, args.section
    )
    print(
        f"Wrote {args.output_mus}: section {args.section}, {blocks} SCDl blocks, "
        f"{samples} samples/channel, {size} bytes. Structural validation passed."
    )


if __name__ == "__main__":
    main()
