"""Offline package, BLE transfer, and optional real C receiver tests."""
import asyncio
import hashlib
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch
import zipfile

from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes
from ecdsa import BadSignatureError, NIST256p, SigningKey

import ota_package as package
from firmware_layout import make_recovery, validate_recovery, FW_RECOVERY_BASE, EMBEDDED_OFFSET
import ota_upgrade as upgrade

RECEIVER = sys.argv.pop(1) if len(sys.argv) > 1 else None


def image_fixture():
    image = bytearray((i * 7) % 256 for i in range(package.MAX_IMAGE))
    struct.pack_into("<II", image, 0, 0xC000, package.APP_BASE + 193)
    image[256:320] = package.public_key().to_string()
    payload = bytearray(1024)
    struct.pack_into("<II", payload, 0, 0xC000, FW_RECOVERY_BASE + 193)
    payload[256:320] = package.public_key().to_string()
    image[EMBEDDED_OFFSET:] = make_recovery(bytes(payload), 1)
    return bytes(image)


class FakeBLE:
    is_connected = True
    max_write_without_response_size = 244

    def __init__(self, lose_ack=False, reject_integrity=False, entry_status=0x80, stop_error=None,
                 firmware_version=b"TEST", lose_segment=None, drop_data=False):
        self.services = self
        self.writes = []
        self.lose_ack = lose_ack
        self.reject_integrity = reject_integrity
        self.entry_status = entry_status
        self.stop_error = stop_error
        self.firmware_version = firmware_version
        self.ack = bytes(27)
        self.plain = bytearray()
        self.committed = False
        self.aborted = False
        self.lose_segment = lose_segment
        self.drop_data = drop_data
        self.data_reads = 0

    def get_service(self, uuid):
        assert uuid == upgrade.SERVICE
        return self

    async def __aenter__(self):
        self.is_connected = True
        return self

    async def __aexit__(self, *_error):
        self.is_connected = False

    def get_characteristic(self, uuid):
        return uuid if uuid == upgrade.CONTROL else self

    async def start_notify(self, _char, callback):
        self.notify = callback

    async def stop_notify(self, _char):
        if self.stop_error:
            raise self.stop_error

    def reply(self, op, status, extra=b""):
        self.notify(None, bytes((0xFA, 0xCC, op, status)) + extra)

    async def write_gatt_char(self, char, packet, response):
        self.writes.append((1 if response else 4, bytes(packet)))
        if char == upgrade.CONTROL:
            op = packet[0]
            if op == 0x2B:
                self.reply(0x2C, 0x80, self.firmware_version)
            elif op == 0x2D:
                self.reply(0x2E, self.entry_status)
            elif op == 0x0a:
                self.iv = packet[1:]
                assert len(self.iv) == 16
            elif op == 2:
                _, base, size, segment = struct.unpack("<BIIH", packet)
                assert base == 0 and segment == 128
                self.size = size - 256
                source = package.ROOT / "src/recovery/ota/ota_keys.c"
                self.decrypt = Cipher(algorithms.AES(package.c_array(source, "ota_aes_key")),
                                      modes.CBC(self.iv)).decryptor()
                self.reply(3, 0)
            elif op == 4:
                self.sector = int.from_bytes(packet[1:], "little")
                self.ack = bytearray(27)
            elif op == 5:
                assert len(self.plain) >= self.size + 128
                assert int.from_bytes(self.plain[:4], "little") == self.size
                assert hashlib.sha256(self.plain[128:128 + self.size]).digest() == self.plain[4:36]
                self.reply(6, 0x80 if self.reject_integrity else 0)
            elif op == 7:
                self.committed = packet[1] == 7
                self.aborted = packet[1] == 0
                if self.committed:
                    self.reply(8, 0x80)
        else:
            assert not response and len(packet) == 129
            seg = packet[0]
            if self.drop_data:
                return
            if self.lose_segment == (self.sector, seg):
                self.lose_segment = None
                return
            expected = self.ack[25] + 1 if self.ack[26] == 0x80 else 0
            if seg == expected:
                assert len(self.plain) == self.sector * 4096 + seg * 128
                self.plain.extend(self.decrypt.update(packet[1:]))
                self.ack[seg >> 3] |= 1 << (seg & 7)
                self.ack[25] = seg
                self.ack[26] = 0x80

    async def read_gatt_char(self, _char):
        self.data_reads += 1
        if self.lose_ack:
            self.lose_ack = False
            return bytes(27)
        return bytes(self.ack)


class OTATests(unittest.TestCase):
    def test_app_entry_reconnects_same_address_and_service(self):
        class AppBLE(FakeBLE):
            def get_service(self, uuid):
                return self if uuid == upgrade.APP_SERVICE else None

            def get_characteristic(self, uuid):
                self_test.assertEqual(uuid, upgrade.APP_CONTROL)
                return uuid

            async def write_gatt_char(self, char, packet, response):
                self_test.assertEqual((char, packet, response),
                                     (upgrade.APP_CONTROL, b"\xfa\x2d\x2d\x8a", True))
                self.writes.append(bytes(packet))
                if outcome == "rejected":
                    self.notify(None, b"\xfa\x01\x01\x8a\xfa\x2e")
                    self.notify(None, b"\x03\x31\x8a")
                elif outcome != "entry_timeout":
                    self.is_connected = False
                    self.disconnected(self)
                    if outcome == "reset_before_ack":
                        raise RuntimeError("Link reset before write acknowledgement")

        self_test = self
        for outcome in ("success", "reset_before_ack", "rejected", "entry_timeout", "scan_timeout"):
            with self.subTest(outcome=outcome):
                app, recovery = AppBLE(), FakeBLE()
                device = SimpleNamespace(address="AA:BB:CC:DD:EE:FF")
                found_recovery = SimpleNamespace(address=device.address.lower())
                connections, scans = [], []

                def connect(found, **options):
                    self.assertFalse(options["winrt"]["use_cached_services"])
                    connections.append(found)
                    if len(connections) == 1:
                        app.disconnected = options["disconnected_callback"]
                        return app
                    self.assertIs(found, found_recovery)
                    return recovery

                async def discover(predicate, timeout):
                    self.assertEqual(timeout, 0.01)
                    self.assertFalse(predicate(SimpleNamespace(address="11:22:33:44:55:66"),
                                               SimpleNamespace(service_uuids=[upgrade.SERVICE])))
                    self.assertFalse(predicate(device, SimpleNamespace(service_uuids=[upgrade.APP_SERVICE])))
                    self.assertTrue(predicate(found_recovery, SimpleNamespace(service_uuids=[upgrade.SERVICE])))
                    scans.append(True)
                    return None if outcome == "scan_timeout" else found_recovery

                with patch.object(upgrade, "BleakClient", side_effect=connect), \
                        patch.object(upgrade.BleakScanner, "find_device_by_filter", side_effect=discover), \
                        patch.object(upgrade, "RECOVERY_TIMEOUT", 0.01):
                    call = upgrade.upgrade_device(device, bytes(127), bytes(64), progress=lambda _: None)
                    if outcome == "rejected":
                        with self.assertRaises(upgrade.OTARejected):
                            asyncio.run(call)
                    elif outcome in ("entry_timeout", "scan_timeout"):
                        with self.assertRaisesRegex(RuntimeError, "timeout"):
                            asyncio.run(call)
                    else:
                        asyncio.run(call)
                self.assertEqual(len(app.writes), 1)
                self.assertEqual(len(scans), int(outcome not in ("rejected", "entry_timeout")))
                self.assertEqual(len(connections), 2 if outcome in ("success", "reset_before_ack") else 1)
                self.assertEqual(recovery.committed, outcome in ("success", "reset_before_ack"))

    def test_already_in_recovery_skips_app_entry(self):
        recovery = FakeBLE()
        with patch.object(upgrade, "BleakClient", return_value=recovery), \
                patch.object(upgrade.BleakScanner, "find_device_by_filter") as scan:
            asyncio.run(upgrade.upgrade_device(SimpleNamespace(address="AA"), bytes(127), bytes(64),
                                              progress=lambda _: None))
        scan.assert_not_called()
        self.assertTrue(recovery.committed)

    def test_one_ack_per_sector(self):
        for size in (127, 128, 3968, 4096, 4097, package.MAX_IMAGE):
            with self.subTest(size=size):
                client = FakeBLE()
                image = bytes(size)
                asyncio.run(upgrade.transfer(client, image, bytes(64), progress=lambda _: None))
                stream_size = ((size + 127) // 128 + 1) * 128
                self.assertEqual(client.data_reads, (stream_size + 4095) // 4096)
                self.assertEqual(client.plain[128:128 + size], image)
                self.assertTrue(client.committed)

    def test_missing_segment_retries_contiguous_suffix(self):
        for segment in (0, 15, 31):
            with self.subTest(segment=segment):
                client = FakeBLE(lose_segment=(0, segment))
                image = bytes(8192)
                asyncio.run(upgrade.transfer(client, image, bytes(64), progress=lambda _: None))
                self.assertEqual(client.plain[128:128 + len(image)], image)
                self.assertEqual(client.data_reads, 4)
                packets = [packet[0] for att, packet in client.writes if att == 4]
                self.assertEqual(packets[32], segment)
                self.assertTrue(client.committed)

    def test_missing_sector_ack_aborts(self):
        client = FakeBLE(drop_data=True)
        with self.assertRaisesRegex(RuntimeError, "sector 0, segment 0"):
            asyncio.run(upgrade.transfer(client, bytes(8192), bytes(64), progress=lambda _: None))
        self.assertEqual(client.data_reads, 3)
        self.assertTrue(client.aborted)
        self.assertFalse(client.committed)

    def test_incomplete_ack_bitmap_is_retried(self):
        class IncompleteACK(FakeBLE):
            async def read_gatt_char(self, char):
                ack = bytearray(await super().read_gatt_char(char))
                if self.data_reads == 1:
                    ack[0] &= ~1
                return bytes(ack)
        client = IncompleteACK()
        asyncio.run(upgrade.transfer(client, bytes(8192), bytes(64), progress=lambda _: None))
        self.assertEqual(client.data_reads, 4)
        self.assertTrue(client.committed)

    def test_recovery_auto_version(self):
        payload = image_fixture()[EMBEDDED_OFFSET:EMBEDDED_OFFSET + 1024]
        first = make_recovery(payload)
        version = validate_recovery(first)
        self.assertEqual(version, int.from_bytes(hashlib.sha256(payload).digest()[:4], "little"))
        self.assertEqual(make_recovery(payload), first)
        changed = bytearray(payload)
        changed[200] ^= 1
        self.assertNotEqual(validate_recovery(make_recovery(bytes(changed))), version)
        self.assertNotEqual(validate_recovery(make_recovery(payload + b"\xff")), version)
        self.assertEqual(validate_recovery(make_recovery(payload, 0)), 0)
        with tempfile.TemporaryDirectory() as directory:
            source, target = (Path(directory) / name for name in ("recovery.raw.bin", "recovery.bin"))
            source.write_bytes(payload)
            script = package.ROOT / "tools/make_recovery.py"
            for setting, expected in (("auto", first), ("4", make_recovery(payload, 4))):
                subprocess.run([sys.executable, str(script), str(source), str(target), setting],
                               check=True, capture_output=True)
                self.assertEqual(target.read_bytes(), expected)

    def test_recovery_metadata_and_bounds(self):
        recovery = image_fixture()[EMBEDDED_OFFSET:]
        self.assertEqual(validate_recovery(recovery), 1)
        for offset in (0, 200, len(recovery) - 256, len(recovery) - 220, len(recovery) - 1):
            changed = bytearray(recovery)
            changed[offset] ^= 1
            with self.subTest(offset=offset), self.assertRaises(ValueError):
                validate_recovery(changed)
        for payload, version in ((bytes(10), 1), (bytes(65536), 1), (bytes(1024), 1),
                                 (recovery[:1024], -1), (recovery[:1024], 1 << 32)):
            with self.assertRaises(ValueError):
                make_recovery(payload, version)


    def test_package_and_tampering(self):
        image = image_fixture()
        with tempfile.TemporaryDirectory() as directory:
            source = Path(directory) / "app.bin"
            archive = Path(directory) / "app.zip"
            source.write_bytes(image)
            package.package(source, archive)
            actual, signature = package.load_package(archive)
            self.assertEqual(actual, image)
            for name, payload, sig in (
                ("bad-image", image[:-1] + bytes((image[-1] ^ 1,)), signature),
                ("bad-signature", image, bytes(64)),
                ("wrong-key", image, SigningKey.generate(curve=NIST256p).sign_deterministic(image, hashfunc=hashlib.sha256)),
            ):
                with self.subTest(name=name):
                    with zipfile.ZipFile(archive, "w") as output:
                        output.writestr("firmware.bin", payload)
                        output.writestr("signature.bin", sig)
                    with self.assertRaises((BadSignatureError, ValueError)):
                        package.load_package(archive)
            with zipfile.ZipFile(archive, "w") as output:
                output.writestr("firmware.bin", image)
            with self.assertRaises(ValueError):
                package.load_package(archive)
        for invalid in (bytes(10), bytes(package.MAX_IMAGE + 1), bytes(len(image))):
            with self.assertRaises(ValueError):
                package.validate_image(invalid, package.public_key())

    def test_keygen_refuses_overwrite(self):
        before = hashlib.sha256((package.KEYS / "signing_key.pem").read_bytes()).digest()
        with self.assertRaises(FileExistsError):
            package.generate_keys()
        self.assertEqual(before, hashlib.sha256((package.KEYS / "signing_key.pem").read_bytes()).digest())

    def test_wrong_private_key(self):
        with patch.object(package.SigningKey, "from_pem", return_value=SigningKey.generate(curve=NIST256p)):
            with self.assertRaises(ValueError):
                package.check_key()

    def test_random_iv_changes_ciphertext(self):
        image = image_fixture()
        first = upgrade.encrypted_stream(image, bytes(16))
        second = upgrade.encrypted_stream(image, bytes([1]) * 16)
        self.assertNotEqual(first[:16], second[:16])

    def test_transfer_and_real_receiver(self):
        image = image_fixture()
        signature = package.check_key().sign_deterministic(image, hashfunc=hashlib.sha256)
        client = FakeBLE(lose_ack=True)
        asyncio.run(upgrade.transfer(client, image, signature, progress=lambda _: None))
        self.assertTrue(client.committed)
        self.assertFalse(client.aborted)
        self.assertEqual(client.plain[128:128 + len(image)], image)
        if RECEIVER:
            with tempfile.TemporaryDirectory() as directory:
                transcript = Path(directory) / "writes.bin"
                result = Path(directory) / "flash.bin"
                for tamper in (None, "signature", "ciphertext"):
                    records = []
                    changed = False
                    for att, raw in client.writes:
                        data = bytearray(raw)
                        if not changed and ((tamper == "signature" and att == 1 and data[0] == 0) or
                                            (tamper == "ciphertext" and att == 4 and data[0] == 2)):
                            data[-1] ^= 1
                            changed = True
                        records.append(struct.pack("<BH", att, len(data)) + data)
                    transcript.write_bytes(b"".join(records))
                    run = subprocess.run([RECEIVER, str(transcript), str(result)], capture_output=True)
                    self.assertEqual(run.returncode, 0 if tamper is None else 2, run.stderr)
                    if tamper is None:
                        self.assertEqual(result.read_bytes(), image)

    def test_integrity_failure_aborts(self):
        client = FakeBLE(reject_integrity=True)
        with self.assertRaises(RuntimeError):
            asyncio.run(upgrade.transfer(client, image_fixture(), bytes(64), progress=lambda _: None))
        self.assertTrue(client.aborted)
        self.assertFalse(client.committed)

    def test_low_mtu_stops_before_entry(self):
        client = FakeBLE()
        client.max_write_without_response_size = 20
        with self.assertRaises(RuntimeError):
            asyncio.run(upgrade.transfer(client, image_fixture(), bytes(64), progress=lambda _: None))
        self.assertEqual(client.writes, [])

    def test_entry_rejection_does_not_abort(self):
        for status in (3, 4):
            with self.subTest(status=status):
                client = FakeBLE(entry_status=status)
                with self.assertRaises(upgrade.OTARejected):
                    asyncio.run(upgrade.transfer(client, image_fixture(), bytes(64), progress=lambda _: None))
                self.assertEqual([packet for _, packet in client.writes], [b"\x2b", b"\x2d"])
                self.assertFalse(client.aborted)
                self.assertFalse(client.committed)

    def test_all_versions_use_fresh_iv(self):
        for firmware_version in (b"40C_V2.2", b"40C_V2.3", b"40C_V2.4"):
            with self.subTest(firmware_version=firmware_version):
                image = image_fixture()
                signature = package.check_key().sign_deterministic(image, hashfunc=hashlib.sha256)
                client = FakeBLE(firmware_version=firmware_version)
                asyncio.run(upgrade.transfer(client, image, signature, progress=lambda _: None))
                self.assertTrue(client.committed)
                self.assertTrue(any(packet[0] == 0x0A for _, packet in client.writes))
                self.assertEqual(client.plain[128:128 + len(image)], image)
                fixed = package.c_array(package.ROOT / "src/recovery/ota/ota_keys.c", "ota_aes_iv")
                self.assertNotEqual(client.iv, fixed)

    def test_cleanup_error_preserves_entry_rejection(self):
        client = FakeBLE(entry_status=3, stop_error=RuntimeError("Invalid Handle"))
        with self.assertRaises(upgrade.OTARejected) as raised:
            asyncio.run(upgrade.transfer(client, image_fixture(), bytes(64), progress=lambda _: None))
        self.assertIn("device could not start OTA", str(raised.exception))
        self.assertFalse(client.aborted)


if __name__ == "__main__":
    unittest.main()
