"""Run the real C journal/synchronizer with signed fixtures and the exact SDK SBL copy loop."""
import hashlib
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
from firmware_layout import *
from ota_package import check_key
def image_fixture():
    image = bytearray((i * 7) % 256 for i in range(FW_APP_SIZE))
    struct.pack_into("<II", image, 0, 0xc000, FW_APP_BASE + 193)
    payload = bytearray(1024)
    struct.pack_into("<II", payload, 0, 0xc000, FW_RECOVERY_BASE + 193)
    image[EMBEDDED_OFFSET:] = make_recovery(bytes(payload), 1)
    return bytes(image)


def main(executable):
    key = check_key()
    app = image_fixture()
    flash = bytearray(b"\xff" * FLASH_SIZE)
    flash[:FW_APP_BASE - FW_FLASH_BASE] = b"\xa5" * (FW_APP_BASE - FW_FLASH_BASE)
    flash[FW_APP_BASE - FW_FLASH_BASE:FW_BOOT_BASE - FW_FLASH_BASE] = app
    record = boot_record(app, key.sign_deterministic(app, hashfunc=hashlib.sha256))
    flash[FW_BOOT_BASE - FW_FLASH_BASE:FW_BOOT_BASE - FW_FLASH_BASE + FW_PAGE_SIZE] = record
    flash[FW_RECOVERY_BASE - FW_FLASH_BASE:FW_STORAGE_BASE - FW_FLASH_BASE] = app[EMBEDDED_OFFSET:]
    with tempfile.TemporaryDirectory() as directory:
        source = Path(directory) / "fixture.bin"
        source.write_bytes(flash)
        flash[FW_EMBEDDED_BASE - FW_FLASH_BASE + 200] ^= 1
        invalid_app = bytes(flash[FW_APP_BASE - FW_FLASH_BASE:FW_BOOT_BASE - FW_FLASH_BASE])
        flash[FW_BOOT_BASE - FW_FLASH_BASE:FW_BOOT_BASE - FW_FLASH_BASE + FW_PAGE_SIZE] = boot_record(
            invalid_app, key.sign_deterministic(invalid_app, hashfunc=hashlib.sha256))
        invalid = Path(directory) / "invalid.bin"
        invalid.write_bytes(flash)
        return subprocess.run([executable, str(source), str(invalid)], check=False).returncode


if __name__ == "__main__":
    sys.exit(main(sys.argv[1]))
