import struct
import tempfile
import unittest
from contextlib import redirect_stdout
from io import StringIO
from pathlib import Path
from unittest.mock import Mock, patch

import firmware_layout as layout
import verify_image


class DummyDigest:
    def digest(self):
        return bytes(32)


class VerifyImageTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        root = Path(self.temp.name)
        self.bin_path = root / 'image.bin'
        self.hex_path = root / 'image.hex'
        self.production_path = root / 'production.hex'
        self.app_path = root / 'app.bin'

        prefix_size = layout.FW_APP_BASE - layout.FW_FLASH_BASE
        self.reference = bytearray(b'\xff' * prefix_size)
        self.reference[:48] = bytes(range(48))
        struct.pack_into('<I', self.reference, 36, layout.FW_RECOVERY_BASE)
        self.reference[0x300:0x400] = bytes((i * 7 + 1) & 0xff for i in range(0x100))

        self.app = bytes([0x5a]) * layout.FW_APP_SIZE
        image = bytearray(b'\xff' * layout.FLASH_SIZE)
        image[:prefix_size] = self.reference
        app_start = layout.FW_APP_BASE - layout.FW_FLASH_BASE
        boot_start = layout.FW_BOOT_BASE - layout.FW_FLASH_BASE
        recovery_start = layout.FW_RECOVERY_BASE - layout.FW_FLASH_BASE
        storage_start = layout.FW_STORAGE_BASE - layout.FW_FLASH_BASE
        image[app_start:boot_start] = self.app
        image[recovery_start:storage_start] = self.app[layout.EMBEDDED_OFFSET:]

        record = bytearray(b'\xff' * layout.FW_PAGE_SIZE)
        struct.pack_into('<IIIIII', record, 0, layout.FW_BOOT_MAGIC, layout.FW_FORMAT,
                         1, 0, 0, len(self.app))
        record[24:56] = bytes(32)
        record[56:120] = bytes(64)
        record[-32:] = bytes(32)
        image[boot_start:boot_start + layout.FW_PAGE_SIZE] = record
        self.image = bytes(image)
        self.bin_path.write_bytes(self.image)
        self.app_path.write_bytes(self.app)

    def run_image_check(self, image=None, reference=None, production_segments=None, hex_image=None):
        image = self.image if image is None else bytes(image)
        reference = self.reference if reference is None else bytes(reference)
        production_segments = production_segments or [
            (layout.FW_FLASH_BASE, layout.FW_FLASH_BASE + 48),
            (layout.FW_FLASH_BASE + 0x300, layout.FW_FLASH_BASE + 0x400),
        ]
        hex_image = image if hex_image is None else bytes(hex_image)
        self.bin_path.write_bytes(image)

        production = Mock()
        production.segments.return_value = production_segments
        production.tobinstr.return_value = reference
        full_hex = Mock()
        full_hex.minaddr.return_value = layout.FW_FLASH_BASE
        full_hex.maxaddr.return_value = layout.FW_FLASH_BASE + layout.FLASH_SIZE - 1
        full_hex.tobinstr.return_value = hex_image

        def open_hex(path):
            return production if Path(path) == self.production_path else full_hex

        public = Mock()
        sha256 = Mock(side_effect=lambda *args, **kwargs: DummyDigest())
        with patch.object(verify_image, 'IntelHex', side_effect=open_hex), \
             patch.object(verify_image.hashlib, 'sha256', sha256), \
             patch.object(verify_image, 'public_key', return_value=public), \
             patch.object(verify_image, 'validate_image') as validate_image, \
             patch.object(verify_image, 'validate_recovery') as validate_recovery, \
             redirect_stdout(StringIO()) as output:
            result = verify_image.main(str(self.bin_path), str(self.hex_path),
                                       str(self.production_path), str(self.app_path),
                                       hex(layout.FW_APP_SIZE))
        return result, output.getvalue(), validate_image, validate_recovery, public, sha256

    def test_valid_sparse_production_boot_and_stack(self):
        result, _, validate_image, validate_recovery, public, sha256 = self.run_image_check()
        self.assertEqual(result, 0)
        validate_image.assert_called_once()
        validate_recovery.assert_called_once()
        public.verify.assert_called_once()
        self.assertEqual(sha256.call_count, 2)

    def test_corruption_before_app_is_rejected_including_recovery_vector(self):
        for offset, expected in ((0x300, 'SDK Info/SBL/stack bytes'),
                                 (36, 'Recovery boot address')):
            with self.subTest(offset=offset):
                image = bytearray(self.image)
                reference = bytearray(self.reference)
                image[offset] ^= 1
                if offset == 36:
                    reference[offset] ^= 1
                    image[:len(reference)] = reference
                result, message, *_ = self.run_image_check(
                    image=image, reference=reference, hex_image=image)
                self.assertEqual(result, 1)
                self.assertIn(expected, message)

    def test_production_hex_out_of_range_is_rejected(self):
        for segment in ((layout.FW_FLASH_BASE - 1, layout.FW_FLASH_BASE),
                        (layout.FW_BOOT_BASE, layout.FW_BOOT_BASE + 1)):
            with self.subTest(segment=segment):
                result, message, *_ = self.run_image_check(production_segments=[segment])
                self.assertEqual(result, 1)
                self.assertIn('Production HEX range', message)

    def test_wrong_flash_image_length_is_rejected(self):
        result, message, *_ = self.run_image_check(image=self.image[:-1])
        self.assertEqual(result, 1)
        self.assertIn('Flash image length', message)

    def test_full_hex_difference_is_rejected(self):
        changed_hex = bytearray(self.image)
        changed_hex[0x200] ^= 1
        result, message, *_ = self.run_image_check(hex_image=changed_hex)
        self.assertEqual(result, 1)
        self.assertIn('HEX/BIN differ', message)


if __name__ == '__main__':
    unittest.main()
