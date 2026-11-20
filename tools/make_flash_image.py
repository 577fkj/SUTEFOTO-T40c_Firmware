"""Assemble a signed single-bank factory image without changing the official SBL."""
import hashlib
import struct
import sys
from pathlib import Path
from intelhex import IntelHex
from firmware_layout import (FLASH_SIZE, FW_FLASH_BASE as FLASH_BASE, FW_APP_BASE,
                             FW_APP_SIZE, FW_BOOT_BASE, FW_RECOVERY_BASE,
                             FW_RECOVERY_SIZE, FW_STORAGE_BASE, FW_PAGE_SIZE,
                             EMBEDDED_OFFSET, boot_record, validate_recovery)
from ota_package import check_key, validate_image


def build(production_hex, app_path, recovery_path):
    image = bytearray(b"\xff" * FLASH_SIZE)
    ih = IntelHex(production_hex)
    for start, end in ih.segments():
        if not FLASH_BASE <= start < end <= FW_BOOT_BASE:
            raise ValueError("Production HEX exceeds the APP boundary")
        image[start - FLASH_BASE:end - FLASH_BASE] = ih.tobinstr(start=start, size=end - start)
    app = Path(app_path).read_bytes()
    recovery = Path(recovery_path).read_bytes()
    key = check_key()
    validate_image(app, key.verifying_key)
    validate_recovery(recovery)
    if app[EMBEDDED_OFFSET:EMBEDDED_OFFSET + FW_RECOVERY_SIZE] != recovery:
        raise ValueError("Embedded and standalone Recovery differ")
    # objcopy's inter-section bytes must match the signed APP exactly, including padding.
    image[FW_APP_BASE - FLASH_BASE:FW_APP_BASE - FLASH_BASE + len(app)] = app
    if struct.unpack_from("<I", image, 36)[0] != FW_RECOVERY_BASE:
        raise ValueError("SBL must boot resident Recovery")
    signature = key.sign_deterministic(app, hashfunc=hashlib.sha256)
    record = boot_record(app, signature)
    offset = FW_BOOT_BASE - FLASH_BASE
    image[offset:offset + len(record)] = record
    offset = FW_RECOVERY_BASE - FLASH_BASE
    image[offset:offset + len(recovery)] = recovery
    if (len(image) != FLASH_SIZE or image[FW_STORAGE_BASE - FLASH_BASE:] !=
            b"\xff" * (FLASH_SIZE - (FW_STORAGE_BASE - FLASH_BASE))):
        raise ValueError("Invalid factory image size or persistent storage overlap")
    return bytes(image)


def main(production_hex, out_bin, out_hex, app_path, recovery_path):
    image = build(production_hex, app_path, recovery_path)
    Path(out_bin).write_bytes(image)
    ih = IntelHex()
    ih.frombytes(image, offset=FLASH_BASE)
    ih.write_hex_file(out_hex)
    print(f"{out_bin}: {len(image)} bytes")


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8")
    main(*sys.argv[1:])
