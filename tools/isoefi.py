#!/usr/bin/env python3
"""isoefi.py - add a UEFI El Torito entry to an ISO that already has a BIOS entry, and make it a hybrid.

usage: isoefi.py ISO
The ISO must contain the CCL FAT image as a file (found by its "TANDEMCC" boot sector).
After this, BIOS machines boot TandemBoot and UEFI machines boot CCL from the same disc. The ISO also gets a GPT
(in the 32 KB a disc leaves unused at its start) whose EFI partition is that same FAT image, so UEFI machines boot
it from a USB stick too.
"""
import struct, sys, uuid, zlib

p = sys.argv[1]
iso = bytearray(open(p, "rb").read())
br = 17 * 2048
if iso[br + 7:br + 30] != b"EL TORITO SPECIFICATION":
    raise SystemExit("no El Torito boot record")
cat = struct.unpack_from("<I", iso, br + 0x47)[0] * 2048
if iso[cat] != 1 or iso[cat + 30:cat + 32] != b"\x55\xAA":
    raise SystemExit("bad boot catalog")

lba = None
for off in range(0, len(iso), 2048):
    if iso[off + 3:off + 11] == b"TANDEMCC" and iso[off + 510:off + 512] == b"\x55\xAA":
        lba = off // 2048
        size = struct.unpack_from("<H", iso, off + 19)[0] or struct.unpack_from("<I", iso, off + 32)[0]
        break
if lba is None:
    raise SystemExit("CCL FAT image not found in ISO")
sectors = size  # FAT sectors are 512 bytes, same unit El Torito uses
if sectors > 0xFFFF:
    sectors = 0  # does not fit the 16-bit field; firmware then uses everything up to the end of the disc

# default entry is BIOS (x86); make its section the non-final one, add a final EFI section
sh = bytearray(32)
sh[0], sh[1] = 0x91, 0xEF                      # final section header, platform EFI
struct.pack_into("<H", sh, 2, 1)
sh[4:4 + 10] = b"Tandem CCL"
se = bytearray(32)
se[0], se[1] = 0x88, 0x00                      # bootable, no emulation
struct.pack_into("<HBBHI", se, 2, 0, 0, 0, sectors, lba)
iso[cat + 64:cat + 96] = sh
iso[cat + 96:cat + 128] = se

# the USB side: protective MBR, GPT and backup GPT, in 512-byte sectors
if any(iso[:32768]):
    raise SystemExit("the start of the ISO is already in use")
iso += bytes(-(len(iso) + 33 * 512) % 2048 + 33 * 512)
total, first = len(iso) // 512, lba * 4
ent = bytearray(128 * 128)
struct.pack_into("<16s16sQQQ", ent, 0, uuid.UUID("C12A7328-F81F-11D2-BA4B-00A0C93EC93B").bytes_le, uuid.uuid4().bytes_le, first, first + size - 1, 0)
name = "Tandem OS / CCL".encode("utf-16-le")
ent[56:56 + len(name)] = name
disk = uuid.uuid4().bytes_le
for my, alt, at in ((1, total - 1, 2), (total - 1, 1, total - 33)):
    h = bytearray(92)
    struct.pack_into("<8sIIIIQQQQ16sQIII", h, 0, b"EFI PART", 0x10000, 92, 0, 0, my, alt, 34, total - 34, disk, at, 128, 128, zlib.crc32(ent))
    struct.pack_into("<I", h, 16, zlib.crc32(h))
    iso[at * 512:at * 512 + len(ent)] = ent
    iso[my * 512:my * 512 + 92] = h
struct.pack_into("<BBBBBBBBII", iso, 446, 0, 0, 2, 0, 0xEE, 0xFF, 0xFF, 0xFF, 1, total - 1)
iso[510:512] = b"\x55\xAA"
open(p, "wb").write(iso)
print(f"{p}: added UEFI boot entry -> CCL image at LBA {lba} ({sectors} sectors), and a GPT for USB sticks")
