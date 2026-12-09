"""Packs the engine's data folder into DATA.PAK, the single archive the PS2 reads from the disc.

ISO9660 on the PS2 only allows short 8.3 names, so the real paths ("data/maps/gm_construct.pmap")
live in this archive's directory instead (see ps2/pakfs.c for the reader).

    python3 mkpak.py <data folder> <out DATA.PAK> [--autoload file] [--skip-low]

Past --part-mb, the rest goes into DATA1.PAK, DATA2.PAK... next to it.
"""

import argparse
import os
import struct

ALIGN = 2048
ENTRY = 64
PATH_MAX = 52


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("data")
    ap.add_argument("out")
    ap.add_argument("--autoload", help="text file to include as data/autoload.txt (test runs)")
    ap.add_argument("--skip-low", action="store_true", help="leave out the PSP-1000 .low files")
    ap.add_argument("--maps", help="comma-separated map names to include (default: all)")
    ap.add_argument("--alias", action="append", default=[],
                    help="SRC:DST adds map DST sharing SRC's files (no extra space), e.g. gm_construct:gm_construct_13")
    ap.add_argument("--part-mb", type=int, default=1900, help="largest archive part in MB (the PS2 can't seek past 2GB)")
    args = ap.parse_args()

    wanted = set(args.maps.split(",")) if args.maps else None
    files = []
    for root, _dirs, names in os.walk(args.data):
        for name in names:
            full = os.path.join(root, name)
            rel = os.path.relpath(full, args.data).replace(os.sep, "/")
            arch = ("data/" + rel).lower()
            if arch == "data/autoload.txt":
                continue  # only added on purpose, below
            if args.skip_low and ".low." in arch:
                continue
            if wanted is not None and arch.startswith("data/maps/"):
                stem = os.path.basename(arch).split(".")[0]
                if stem not in wanted:
                    continue
            files.append((arch, full))
    if args.autoload:
        files.append(("data/autoload.txt", args.autoload))
    # Everything the game needs to start (UI, sounds, props, NPCs) first, then the maps: the parts
    # past the first lie beyond 2GB on the disc, so only maps should depend on reading there
    # (gm_ maps lead the maps: the menu's background is gm_flatgrass)
    files.sort(key=lambda f: (f[0].startswith("data/maps/"), not f[0].startswith("data/maps/gm_"), f[0]))

    for arch, _ in files:
        if len(arch) >= PATH_MAX:
            raise SystemExit(f"path too long for the archive: {arch}")

    # The PS2 seeks with signed 32-bit offsets, so no archive may pass 2GB: the files are spread
    # over DATA.PAK, DATA1.PAK, DATA2.PAK... (ps2/pakfs.c reads every part's directory)
    limit = args.part_mb << 20
    parts = [[]]
    used = 0
    for arch, full in files:
        size = (os.path.getsize(full) + ALIGN - 1) // ALIGN * ALIGN
        if parts[-1] and used + size > limit:
            parts.append([])
            used = 0
        parts[-1].append((arch, full))
        used += size
    stem, ext = os.path.splitext(args.out)
    for k, part in enumerate(parts):
        write_part(part, args.out if k == 0 else f"{stem}{k}{ext}", args.alias)
    # Parts left over from a bigger build would be read as part of this one
    k = len(parts)
    while os.path.exists(f"{stem}{k}{ext}"):
        os.remove(f"{stem}{k}{ext}")
        k += 1


def write_part(files, out_path, aliases):
    header_size = 16 + ENTRY * len(files)
    offset = (header_size + ALIGN - 1) // ALIGN * ALIGN
    entries = []
    for arch, full in files:
        size = os.path.getsize(full)
        entries.append((arch, full, offset, size))
        offset = (offset + size + ALIGN - 1) // ALIGN * ALIGN

    # Aliases: extra directory entries pointing at existing data (the header grows, so shift data)
    alias_entries = []
    for spec in aliases:
        src, dst = spec.split(":")
        for arch, _full, off, size in entries:
            name = os.path.basename(arch)
            if arch.startswith("data/maps/") and name.split(".")[0] == src:
                alias_entries.append(("data/maps/" + dst + name[len(src):], off, size))
    if alias_entries:
        new_header = 16 + ENTRY * (len(entries) + len(alias_entries))
        shift = (new_header + ALIGN - 1) // ALIGN * ALIGN - (header_size + ALIGN - 1) // ALIGN * ALIGN
        entries = [(a, f, o + shift, s) for a, f, o, s in entries]
        alias_entries = [(a, o + shift, s) for a, o, s in alias_entries]
    directory = sorted([(a, o, s) for a, _f, o, s in entries] + alias_entries)
    for arch, _o, _s in directory:
        if len(arch) >= PATH_MAX:
            raise SystemExit(f"path too long for the archive: {arch}")

    with open(out_path, "wb") as out:
        out.write(struct.pack("<4sIII", b"P2PK", len(directory), 0, 0))
        for arch, off, size in directory:
            out.write(struct.pack(f"<{PATH_MAX}sIII", arch.encode("ascii"), off, size, 0))
        for _arch, full, off, size in entries:
            out.write(b"\0" * (off - out.tell()))
            with open(full, "rb") as f:
                while True:
                    chunk = f.read(1 << 20)
                    if not chunk:
                        break
                    out.write(chunk)
        out.write(b"\0" * ((ALIGN - out.tell() % ALIGN) % ALIGN))
        total = out.tell()
    print(f"{out_path}: {len(entries)} files (+{len(alias_entries)} aliases), {total / (1 << 20):.1f} MB")


if __name__ == "__main__":
    main()
