"""Verify flash layout, SDK boot/stack output, signatures and both Recovery copies."""
import hashlib
from pathlib import Path
import struct
import sys
from intelhex import IntelHex
from firmware_layout import *
from ota_package import public_key, validate_image


def check(ok, message):
    if not ok:
        raise ValueError(message)


def main(bin_path, hex_path, production_path, ota_path, limit):
    try:
        image, app = (Path(p).read_bytes() for p in (bin_path, ota_path))
        check(len(image) == FLASH_SIZE, "Flash image length")
        check(len(app) <= int(limit, 0), "APP size limit")
        check(image[FW_APP_BASE - FW_FLASH_BASE:FW_BOOT_BASE - FW_FLASH_BASE] == app, "Signed APP bytes")
        production = IntelHex(str(production_path))
        for start, end in production.segments():
            check(FW_FLASH_BASE <= start < end <= FW_BOOT_BASE, "Production HEX range")
        reference = production.tobinstr(start=FW_FLASH_BASE, size=FW_APP_BASE - FW_FLASH_BASE)
        check(image[:len(reference)] == reference, "SDK Info/SBL/stack bytes")
        check(struct.unpack_from("<I", image, 36)[0] == FW_RECOVERY_BASE, "Recovery boot address")
        check(image[FW_STORAGE_BASE - FW_FLASH_BASE:] == b"\xff" * (0x80000 - (FW_STORAGE_BASE - FW_FLASH_BASE)), "Persistent settings not blank")
        ih = IntelHex(str(hex_path))
        check(ih.minaddr() == FW_FLASH_BASE and ih.maxaddr() == FW_FLASH_BASE + FLASH_SIZE - 1, "HEX range")
        check(ih.tobinstr(start=FW_FLASH_BASE, size=FLASH_SIZE) == image, "HEX/BIN differ")
        public = public_key()
        validate_image(app, public)
        recovery = image[FW_RECOVERY_BASE - FW_FLASH_BASE:FW_STORAGE_BASE - FW_FLASH_BASE]
        validate_recovery(recovery)
        check(app[EMBEDDED_OFFSET:] == recovery, "Recovery copies differ")
        record = image[FW_BOOT_BASE - FW_FLASH_BASE:FW_BOOT_BASE - FW_FLASH_BASE + FW_PAGE_SIZE]
        magic, fmt, sequence, flags, failures, size = struct.unpack_from("<IIIIII", record)
        check((magic, fmt, sequence, flags, failures, size) == (FW_BOOT_MAGIC, FW_FORMAT, 1, 0, 0, len(app)), "Factory boot record")
        check(hashlib.sha256(record[:-32]).digest() == record[-32:], "Boot record checksum")
        check(record[24:56] == hashlib.sha256(app).digest(), "APP digest")
        public.verify(record[56:120], app, hashfunc=hashlib.sha256)
        check(image[FW_BOOT_BASE - FW_FLASH_BASE + FW_PAGE_SIZE:FW_RECOVERY_BASE - FW_FLASH_BASE] == b"\xff" * (0x2000 - FW_PAGE_SIZE), "Journal tail")
    except Exception as error:
        print(f"verify_image: FAILED: {error}")
        return 1
    print(f"verify_image: APP {len(app)}/{FW_APP_SIZE} bytes; signed embedded Recovery matches resident Recovery")
    return 0


if __name__ == "__main__":
    sys.exit(main(*sys.argv[1:6]))
