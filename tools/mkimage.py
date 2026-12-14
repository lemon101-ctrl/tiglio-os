"""Crea un disco raw (MBR + partizione EFI FAT16) con BOOTX64.EFI. Solo libreria standard.
SPDX-License-Identifier: MIT"""
import struct
import sys

SECTOR = 512
START = 2048
TOTAL = 48 * 1024 * 1024 // SECTOR
PART = TOTAL - START
SPC = 4            # settori per cluster
RESERVED = 1
FATS = 2
ROOT_ENTRIES = 512
FAT_SECTORS = 96


def entry(name, attr, cluster, size=0):
    return struct.pack("<11sB14xHI", name, attr, cluster, size)


def main(efi_path, out_path):
    with open(efi_path, "rb") as f:
        efi = f.read()
    disk = bytearray(TOTAL * SECTOR)

    # MBR con una partizione di tipo EFI (0xEF)
    disk[446:462] = struct.pack("<B3sB3sII", 0, b"\0\2\0", 0xEF, b"\xff\xff\xff", START, PART)
    disk[510:512] = b"\x55\xaa"

    base = START * SECTOR
    boot = struct.pack("<3s8sHBHBHHBHHHII", b"\xeb\x3c\x90", b"TIGLIO  ", SECTOR, SPC,
                       RESERVED, FATS, ROOT_ENTRIES, 0, 0xF8, FAT_SECTORS, 63, 255,
                       START, PART)
    boot += struct.pack("<BBBI11s8s", 0x80, 0, 0x29, 0x71600001, b"TIGLIO OS  ", b"FAT16   ")
    disk[base:base + len(boot)] = boot
    disk[base + 510:base + 512] = b"\x55\xaa"

    root_start = RESERVED + FATS * FAT_SECTORS
    data_start = root_start + ROOT_ENTRIES * 32 // SECTOR
    csize = SPC * SECTOR

    def cluster_offset(n):
        return base + (data_start + (n - 2) * SPC) * SECTOR

    n_file = max(1, -(-len(efi) // csize))
    fat = [0xFFF8, 0xFFFF, 0xFFFF, 0xFFFF]          # cluster 2 = EFI, 3 = BOOT
    for i in range(n_file):
        fat.append(0xFFFF if i == n_file - 1 else 4 + i + 1)
    raw = struct.pack("<%dH" % len(fat), *fat)
    for copy in range(FATS):
        off = base + (RESERVED + copy * FAT_SECTORS) * SECTOR
        disk[off:off + len(raw)] = raw

    def write(off, data):
        disk[off:off + len(data)] = data

    write(base + root_start * SECTOR, entry(b"EFI        ", 0x10, 2))
    write(cluster_offset(2), entry(b".          ", 0x10, 2) + entry(b"..         ", 0x10, 0)
          + entry(b"BOOT       ", 0x10, 3))
    write(cluster_offset(3), entry(b".          ", 0x10, 3) + entry(b"..         ", 0x10, 2)
          + entry(b"BOOTX64 EFI", 0x20, 4, len(efi)))
    write(cluster_offset(4), efi)

    with open(out_path, "wb") as f:
        f.write(disk)
    print("Immagine creata: %d byte di kernel" % len(efi))


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
