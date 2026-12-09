"""Builds a bootable PS2 disc image (plain ISO9660, files in the root directory).

    python3 mkiso.py <out.iso> <ELF> <DATA.PAK>

The disc holds SYSTEM.CNF (which tells the PS2 what to boot), SLUS_999.99 (the ELF, named like a game serial so the PS2 menu accepts the disc) and DATA.PAK.
It boots in PCSX2 and, through OPL, on a real PS2.

The first 12 sectors get the boot logo from tools/bootlogo.raw (see make_bootlogo.py), which the
BIOS start-up screen shows in place of the "PlayStation 2" logo; an empty area shows as a white box.
"""

import os
import struct
import sys
import time

SECTOR = 2048
SERIAL = "SLUS_999.99"
LOGO_SECTORS = 12
LOGO_PATH = os.path.join(os.path.dirname(os.path.abspath(__file__)), "bootlogo.raw")


def logo_key(serial):
    """The byte the BIOS unscrambles the logo with. It comes from the serial (PCSX2 and the drive work
    it out the same way): bits of the 5-digit number and the first letter."""
    letters = 0
    for k, ch in enumerate(serial[:4]):
        letters |= (ord(ch) & 0x7F) << (7 * (3 - k))
    number = int(serial[5:8] + serial[9:11])
    return (((number & 0x1F) << 3) | ((letters & 0x0E000000) >> 25)) & 0xFF


def logo_sectors(serial):
    """The scrambled logo for the start of the disc: each pixel rotated left 5 bits, then XORed with
    the key (the BIOS XORs and rotates left 3). Zeros if there's no logo file."""
    size = LOGO_SECTORS * SECTOR
    if not os.path.exists(LOGO_PATH):
        return bytes(size)
    with open(LOGO_PATH, "rb") as f:
        pixels = f.read()[:size].ljust(size, b"\0")
    key = logo_key(serial)
    return bytes((((p << 5) | (p >> 3)) & 0xFF) ^ key for p in pixels)


def both16(v):
    return struct.pack("<H", v) + struct.pack(">H", v)


def both32(v):
    return struct.pack("<I", v) + struct.pack(">I", v)


def dir_date(t):
    return bytes([t.tm_year - 1900, t.tm_mon, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec, 0])


def vd_date(t):
    return time.strftime("%Y%m%d%H%M%S00", t).encode("ascii") + b"\0"


def dir_record(name, lba, size, is_dir, t):
    rec = bytearray()
    length = 33 + len(name) + (1 if len(name) % 2 == 0 else 0)
    rec += bytes([length, 0])
    rec += both32(lba) + both32(size) + dir_date(t)
    rec += bytes([2 if is_dir else 0, 0, 0]) + both16(1) + bytes([len(name)]) + name
    if len(name) % 2 == 0:
        rec += b"\0"
    return bytes(rec)


def pad_text(s, n):
    return s.encode("ascii").ljust(n, b" ")


CD_MAX_BYTES = 650 << 20  # bigger than this, the image is a DVD
DVD_FIRST_FILE_LBA = 12232


def main():
    out_path, elf_path = sys.argv[1:3]
    paks = sys.argv[3:]  # DATA.PAK, then any further parts (DATA1.PAK...)
    t = time.gmtime()
    cnf = f"BOOT2 = cdrom0:\\{SERIAL};1\r\nVER = 1.00\r\nVMODE = NTSC\r\n".encode("ascii")

    # (ISO name, source path or bytes); directory entries must be sorted by name
    # On the disc the boot files come first, then the archives: the BIOS doesn't boot a disc whose
    # SYSTEM.CNF and ELF lie past 2GB (it went straight back to the browser once DATA.PAK outgrew that)
    placed = [(b"SYSTEM.CNF;1", cnf), (f"{SERIAL};1".encode("ascii"), elf_path)]
    placed += [(os.path.basename(p).upper().encode("ascii") + b";1", p) for p in paks]
    sizes_placed = [len(src) if isinstance(src, bytes) else os.path.getsize(src) for _, src in placed]

    # PCSX2 reads an image as a CD when its root directory is exactly one sector, and as a DVD otherwise;
    # a DVD-sized disc read as a CD can't be opened by the console's own disc driver ("open fail"
    # for the ELF), so past CD size the root directory gets a second, empty sector
    dvd = sum(sizes_placed) > CD_MAX_BYTES
    root_sectors = int(os.environ.get("MKISO_ROOT_SECTORS", 0)) or (2 if dvd else 1)  # (override: tests)
    root_lba, ptl_lba, ptm_lba = 20, 18, 19
    lba = root_lba + root_sectors
    if dvd:
        # On a DVD the console's disc driver can't open files sitting this close to the start ("open
        # fail" for SYSTEM.CNF and the ELF); PS2 master discs start them past sector 12231
        lba = DVD_FIRST_FILE_LBA
    lba_of = {}
    for (name, _), size in zip(placed, sizes_placed):
        lba_of[name] = lba
        lba += (size + SECTOR - 1) // SECTOR
    total = lba
    # The directory lists them sorted by name, as ISO9660 requires
    files = sorted(placed, key=lambda f: f[0])
    sizes = [len(src) if isinstance(src, bytes) else os.path.getsize(src) for _, src in files]
    lbas = [lba_of[name] for name, _ in files]

    root = bytearray()
    root += dir_record(b"\0", root_lba, SECTOR * root_sectors, True, t)
    root += dir_record(b"\1", root_lba, SECTOR * root_sectors, True, t)
    for (name, _), lb, size in zip(files, lbas, sizes):
        root += dir_record(name, lb, size, False, t)
    assert len(root) <= SECTOR

    path_l = struct.pack("<BBIH", 1, 0, root_lba, 1) + b"\0\0"
    path_m = struct.pack(">BBIH", 1, 0, root_lba, 1) + b"\0\0"

    pvd = bytearray(SECTOR)
    pvd[0:8] = b"\x01CD001\x01\x00"
    pvd[8:40] = pad_text("PLAYSTATION", 32)
    pvd[40:72] = pad_text("PS2GMOD", 32)
    pvd[80:88] = both32(total)
    pvd[120:124] = both16(1)
    pvd[124:128] = both16(1)
    pvd[128:132] = both16(SECTOR)
    pvd[132:140] = both32(len(path_l))  # the whole table: one 9-byte entry for the root, padded to 10
    pvd[140:144] = struct.pack("<I", ptl_lba)
    pvd[148:152] = struct.pack(">I", ptm_lba)
    pvd[156:190] = dir_record(b"\0", root_lba, SECTOR * root_sectors, True, t)
    pvd[190:318] = pad_text("", 128)
    pvd[318:446] = pad_text("", 128)
    pvd[446:574] = pad_text("", 128)
    pvd[574:702] = pad_text("PS2GMOD", 128)
    pvd[702:813] = pad_text("", 111)
    pvd[813:830] = vd_date(t)
    pvd[830:847] = vd_date(t)
    pvd[847:864] = b"0" * 16 + b"\0"
    pvd[864:881] = b"0" * 16 + b"\0"
    pvd[881] = 1

    term = bytearray(SECTOR)
    term[0:7] = b"\xffCD001\x01"

    with open(out_path, "wb") as out:
        out.write(logo_sectors(SERIAL))
        out.write(b"\0" * ((16 - LOGO_SECTORS) * SECTOR))
        out.write(pvd)
        out.write(term)
        out.write(path_l.ljust(SECTOR, b"\0"))
        out.write(path_m.ljust(SECTOR, b"\0"))
        out.write(bytes(root).ljust(SECTOR * root_sectors, b"\0"))
        for (name, src), size in zip(placed, sizes_placed):
            out.write(b"\0" * (lba_of[name] * SECTOR - out.tell()))  # the gap before a DVD's first file
            assert out.tell() == lba_of[name] * SECTOR
            if isinstance(src, bytes):
                out.write(src)
            else:
                with open(src, "rb") as f:
                    while True:
                        chunk = f.read(1 << 20)
                        if not chunk:
                            break
                        out.write(chunk)
            out.write(b"\0" * ((SECTOR - size % SECTOR) % SECTOR))
    print(f"{out_path}: {total * SECTOR / (1 << 20):.1f} MB")


if __name__ == "__main__":
    main()
