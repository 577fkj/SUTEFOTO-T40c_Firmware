"""Shared on-device formats; addresses come from the firmware's layout header."""
import hashlib
from pathlib import Path
import re
import struct

ROOT = Path(__file__).resolve().parents[1]
_header = (ROOT / "src/config/flash_layout.h").read_text(encoding="utf-8")
globals().update({name: int(value, 0) for name, value in
                  re.findall(r"^#define\s+(FW_\w+)\s+(0x[0-9A-Fa-f]+|\d+)u?\s*$", _header, re.M)})
FLASH_SIZE = 0x80000
EMBEDDED_OFFSET = FW_EMBEDDED_BASE - FW_APP_BASE


def vectors_valid(data, base):
    if len(data) < 192:
        return False
    stack, reset = struct.unpack_from("<II", data)
    return 0 < stack <= 0xC000 and stack % 8 == 0 and reset & 1 and base <= (reset & ~1) < base + len(data)


def make_recovery(payload, version=None):
    if version is None:
        version = int.from_bytes(hashlib.sha256(payload).digest()[:4], "little")
    if not 0 <= version <= 0xFFFFFFFF or not 192 <= len(payload) <= FW_RECOVERY_SIZE - FW_PAGE_SIZE:
        raise ValueError("Recovery version or size is out of range")
    if not vectors_valid(payload, FW_RECOVERY_BASE):
        raise ValueError("Invalid Recovery vectors")
    body = payload.ljust(FW_RECOVERY_SIZE - FW_PAGE_SIZE, b"\xff")
    manifest = struct.pack("<IIIII", FW_RECOVERY_MAGIC, FW_FORMAT, version, FW_RECOVERY_SIZE, len(payload))
    manifest += hashlib.sha256(body).digest()
    manifest += hashlib.sha256(manifest).digest()
    return body + manifest.ljust(FW_PAGE_SIZE, b"\xff")


def validate_recovery(image):
    if len(image) != FW_RECOVERY_SIZE:
        raise ValueError("Recovery must be exactly 64 KiB")
    body, manifest = image[:-FW_PAGE_SIZE], image[-FW_PAGE_SIZE:]
    magic, fmt, version, size, used = struct.unpack_from("<IIIII", manifest)
    if (magic != FW_RECOVERY_MAGIC or fmt != FW_FORMAT or size != FW_RECOVERY_SIZE or
            not 192 <= used <= len(body) or not vectors_valid(body[:used], FW_RECOVERY_BASE) or
            hashlib.sha256(body).digest() != manifest[20:52] or
            hashlib.sha256(manifest[:52]).digest() != manifest[52:84] or
            manifest[84:] != b"\xff" * (FW_PAGE_SIZE - 84) or
            body[used:] != b"\xff" * (len(body) - used)):
        raise ValueError("Invalid Recovery manifest or digest")
    return version


def boot_record(image, signature):
    if not 192 <= len(image) <= FW_APP_SIZE or len(signature) != 64:
        raise ValueError("Invalid factory APP or signature")
    record = struct.pack("<IIIIII", FW_BOOT_MAGIC, FW_FORMAT, 1, 0, 0, len(image))
    record += hashlib.sha256(image).digest() + signature + bytes(104)
    record += hashlib.sha256(record).digest()
    if len(record) != FW_PAGE_SIZE:
        raise ValueError("Boot record does not fit a page")
    return record
