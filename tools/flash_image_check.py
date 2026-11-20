"""Factory-image boundary and corruption regressions."""
from contextlib import redirect_stdout
from io import StringIO
from pathlib import Path
import struct
from tempfile import TemporaryDirectory
from intelhex import IntelHex
from make_flash_image import build, main
from firmware_layout import *
from ota_tools_check import image_fixture
from verify_image import main as verify


def check():
    with TemporaryDirectory() as directory:
        root = Path(directory)
        production, binary, hexfile, app, recovery = (root / name for name in
            ("production.hex", "image.bin", "image.hex", "app.bin", "recovery.bin"))
        data = image_fixture()
        app.write_bytes(data)
        recovery.write_bytes(data[EMBEDDED_OFFSET:])
        ih = IntelHex()
        ih.frombytes(b"\xff" * 48, offset=FW_FLASH_BASE)
        ih.puts(FW_FLASH_BASE + 36, struct.pack("<I", FW_RECOVERY_BASE))
        ih.frombytes(data, offset=FW_APP_BASE)
        ih.write_hex_file(str(production))
        with redirect_stdout(StringIO()):
            main(str(production), str(binary), str(hexfile), str(app), str(recovery))
        image = binary.read_bytes()
        with redirect_stdout(StringIO()):
            assert verify(binary, str(hexfile), production, app, hex(FW_APP_SIZE)) == 0
            for offset in (0, 36, 0x34000, 0x6a000, 0x6bfff, 0x6c000, 0x7bfff, 0x7c000, 0x7f000):
                corrupt = bytearray(image); corrupt[offset] ^= 1
                binary.write_bytes(corrupt)
                bad = IntelHex(); bad.frombytes(corrupt, offset=FW_FLASH_BASE); bad.write_hex_file(str(hexfile))
                assert verify(binary, str(hexfile), production, app, hex(FW_APP_SIZE)) == 1, hex(offset)
        for address in (FW_FLASH_BASE - 1, FW_BOOT_BASE, FW_RECOVERY_BASE, FW_STORAGE_BASE):
            bad = IntelHex(); bad[address] = 0x42; bad.write_hex_file(str(production))
            try:
                build(str(production), str(app), str(recovery))
            except ValueError:
                pass
            else:
                raise AssertionError("Accepted production data outside APP")
    print("flash_image_check: signed layout, immutable regions, corruption and write boundaries passed")


if __name__ == "__main__":
    check()
