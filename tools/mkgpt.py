#!/usr/bin/env python3
"""mkgpt.py - wrap a FAT image as the EFI System Partition of a GPT disk image.

usage: mkgpt.py FAT.img OUT.img
The result can be written to a USB stick (see docs/REAL-HARDWARE.md) and boots on UEFI
PCs, Intel Macs, ARM UEFI machines, and Apple silicon Macs through m1n1 + U-Boot.
"""
import os, struct, sys, uuid, zlib

SECTOR = 512
fat = open(sys.argv[1], "rb").read()
fat += b"\0" * (-len(fat) % SECTOR)
first = 2048                                   # 1 MiB aligned
last = first + len(fat) // SECTOR - 1
total = last + 1 + 2048                        # 1 MiB tail, room for the backup GPT
entries_lba, nent, esz = 2, 128, 128

ent = bytearray(nent * esz)
esp_type = uuid.UUID("C12A7328-F81F-11D2-BA4B-00A0C93EC93B").bytes_le
struct.pack_into("<16s16sQQQ", ent, 0, esp_type, uuid.uuid4().bytes_le, first, last, 0)
name = "Tandem OS / CCL".encode("utf-16-le")
ent[56:56 + len(name)] = name
ent_crc = zlib.crc32(ent) & 0xFFFFFFFF
disk_guid = uuid.uuid4().bytes_le


def header(my, alt, ent_lba):
    h = bytearray(92)
    struct.pack_into("<8sIIIIQQQQ16sQIII", h, 0, b"EFI PART", 0x00010000, 92, 0, 0,
                     my, alt, 34, total - 34, disk_guid, ent_lba, nent, esz, ent_crc)
    struct.pack_into("<I", h, 16, zlib.crc32(h) & 0xFFFFFFFF)
    return bytes(h) + b"\0" * (SECTOR - 92)


mbr = bytearray(SECTOR)
struct.pack_into("<BBBBBBBBII", mbr, 446, 0, 0, 2, 0, 0xEE, 0xFF, 0xFF, 0xFF, 1, min(total - 1, 0xFFFFFFFF))
mbr[510:512] = b"\x55\xAA"

with open(sys.argv[2], "wb") as f:
    f.write(mbr)
    f.write(header(1, total - 1, entries_lba))
    f.write(ent)
    f.seek(first * SECTOR); f.write(fat)
    f.seek((total - 33) * SECTOR); f.write(ent)
    f.write(header(total - 1, 1, total - 33))
print(f"{sys.argv[2]}: GPT disk, {total * SECTOR // (1 << 20)} MiB, EFI System Partition at LBA {first}")
