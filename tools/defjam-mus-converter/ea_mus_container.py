#!/usr/bin/env python3
"""Inspect and losslessly rebuild Def Jam: Fight for NY PS2 EA MUS containers.

The parser preserves all SCHl/SCCl/SCDl/SCEl bytes and inter-section padding.
"""
from __future__ import annotations
import argparse
import collections
import hashlib
import json
import struct
from pathlib import Path

CHUNKS = {b"SCHl", b"SCCl", b"SCDl", b"SCEl"}


def u32(data: bytes, off: int) -> int:
    return struct.unpack_from("<I", data, off)[0]


def parse(data: bytes):
    sections = []
    totals = collections.Counter()
    sizes = collections.Counter()
    sample_counts = collections.Counter()
    section_start = 0

    while section_start < len(data):
        if data[section_start:section_start + 4] != b"SCHl":
            raise ValueError(
                f"Expected SCHl at 0x{section_start:X}, "
                f"found {data[section_start:section_start + 4]!r}"
            )

        p = section_start
        chunks = []
        saw_end = False

        while p + 8 <= len(data):
            signature = data[p:p + 4]
            if signature not in CHUNKS:
                raise ValueError(f"Unknown chunk {signature!r} at 0x{p:X}")

            size = u32(data, p + 4)
            if size < 8 or p + size > len(data):
                raise ValueError(f"Invalid {signature.decode()} size {size} at 0x{p:X}")

            item = {
                "id": signature.decode(),
                "offset": p,
                "size": size,
                "raw": data[p:p + size],
            }

            if signature == b"SCDl":
                if size < 28:
                    raise ValueError(f"SCDl too short at 0x{p:X}")
                item["samples"] = u32(data, p + 8)
                item["left_offset"], item["right_offset"] = struct.unpack_from(
                    "<II", data, p + 12
                )
                if item["left_offset"] != 0:
                    raise ValueError(f"Unexpected left-channel offset at 0x{p:X}")
                if item["right_offset"] < 4 or 20 + item["right_offset"] > size:
                    raise ValueError(f"Invalid right-channel offset at 0x{p:X}")
                sample_counts[item["samples"]] += 1

            chunks.append(item)
            totals[item["id"]] += 1
            sizes[(item["id"], size)] += 1
            p += size

            if signature == b"SCEl":
                saw_end = True
                break

        if not saw_end:
            raise ValueError(f"Section at 0x{section_start:X} has no SCEl")

        next_start = data.find(b"SCHl", p)
        if next_start < 0:
            next_start = len(data)
        padding = data[p:next_start]
        if any(padding):
            raise ValueError(f"Non-zero data between sections at 0x{p:X}")

        sections.append({
            "start": section_start,
            "end": next_start,
            "chunks": chunks,
            "padding": padding,
        })
        section_start = next_start

    if not sections:
        raise ValueError("No SCHl sections found")
    return sections, totals, sizes, sample_counts


def inspect(path: Path):
    data = path.read_bytes()
    sections, totals, sizes, sample_counts = parse(data)
    section_report = []
    for index, section in enumerate(sections):
        audio = [chunk for chunk in section["chunks"] if chunk["id"] == "SCDl"]
        samples = sum(chunk["samples"] for chunk in audio)
        section_report.append({
            "index": index,
            "scdl_blocks": len(audio),
            "samples_per_channel": samples,
            "duration_seconds": round(samples / 36000, 6),
            "bytes": section["end"] - section["start"],
        })

    report = {
        "file": path.name,
        "bytes": len(data),
        "sha256": hashlib.sha256(data).hexdigest(),
        "sections": len(sections),
        "chunks": dict(totals),
        "scdl_size_counts": {
            str(key[1]): value for key, value in sizes.items() if key[0] == "SCDl"
        },
        "scdl_sample_counts": dict(sample_counts),
        "section_lengths": {
            "min": min(section["end"] - section["start"] for section in sections),
            "max": max(section["end"] - section["start"] for section in sections),
        },
        "padding_bytes_total": sum(len(section["padding"]) for section in sections),
        "section_audio": section_report,
    }
    print(json.dumps(report, indent=2))
    return data, sections


def rebuild(data: bytes, sections) -> bytes:
    """Reassemble the original chunks and inter-section padding byte-for-byte."""
    output = bytearray()
    for section in sections:
        for chunk in section["chunks"]:
            output.extend(chunk["raw"])
        output.extend(section["padding"])
    return bytes(output)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)

    inspect_parser = commands.add_parser("inspect")
    inspect_parser.add_argument("input", type=Path)

    roundtrip_parser = commands.add_parser("roundtrip")
    roundtrip_parser.add_argument("input", type=Path)
    roundtrip_parser.add_argument("output", type=Path)

    args = parser.parse_args()
    data, sections = inspect(args.input)

    if args.command == "roundtrip":
        output = rebuild(data, sections)
        if output != data:
            raise SystemExit("FAIL: rebuilt bytes differ from original")
        args.output.write_bytes(output)
        digest = hashlib.sha256(output).hexdigest()
        print(f"ROUNDTRIP OK: {len(output)} bytes; SHA-256 {digest}")


if __name__ == "__main__":
    main()
