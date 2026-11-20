"""BLE OTA client for the project's signed application packages."""
import argparse
import asyncio
import hashlib
import secrets
import struct

from bleak import BleakClient, BleakScanner
from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes

from ota_package import DEFAULT_PACKAGE, ROOT, c_array, load_package

SERVICE = "00002600-0000-1000-8000-00805f9b34fb"
CONTROL = "00007000-0000-1000-8000-00805f9b34fb"
DATA = "00007001-0000-1000-8000-00805f9b34fb"
APP_SERVICE = "0000ffe0-0000-1000-8000-00805f9b34fb"
APP_CONTROL = "0000ffe1-0000-1000-8000-00805f9b34fb"
RECOVERY_TIMEOUT = 30
SEGMENT = 128


class OTARejected(RuntimeError):
    """The device explicitly refused a control command."""


def encrypted_stream(image, iv):
    source = ROOT / "src/recovery/ota/ota_keys.c"
    key = c_array(source, "ota_aes_key")
    header = struct.pack("<I", len(image)) + hashlib.sha256(image).digest()
    plain = header.ljust(SEGMENT, b"\0") + image
    plain += b"\xff" * (-len(plain) % SEGMENT)
    cipher = Cipher(algorithms.AES(key), modes.CBC(iv)).encryptor()
    return cipher.update(plain) + cipher.finalize()


async def transfer(client, image, signature, progress=print):
    service = client.services.get_service(SERVICE)
    if service is None:
        raise RuntimeError("Enter Recovery with the mode key held while powering on")
    control = service.get_characteristic(CONTROL)
    data = service.get_characteristic(DATA)
    if control is None or data is None:
        raise RuntimeError("Missing OTA characteristics")
    # Some backends update this after service discovery.
    for _ in range(20):
        if data.max_write_without_response_size >= SEGMENT + 1:
            break
        await asyncio.sleep(0.1)
    if data.max_write_without_response_size < SEGMENT + 1:
        raise RuntimeError("BLE connection requires ATT MTU >= 132; reconnect with a compatible adapter")

    replies = asyncio.Queue()

    def notified(_sender, packet):
        if len(packet) >= 4 and packet[:2] == b"\xfa\xcc":
            replies.put_nowait(bytes(packet))

    async def command(packet, expected=None, status=None):
        try:
            await client.write_gatt_char(control, packet, response=True)
        except Exception as error:
            raise RuntimeError(f"OTA command 0x{packet[0]:02x} write failed: {error}") from error
        if expected is None:
            return
        async with asyncio.timeout(20):
            while True:
                reply = await replies.get()
                if reply[2] == expected:
                    if reply[3] != status:
                        reason = {1: "signature rejected", 2: "invalid size/segment", 3: "device could not start OTA", 4: "device is off"}
                        raise OTARejected(f"OTA 0x{expected:02x}: status 0x{reply[3]:02x} ({reason.get(reply[3], 'verification failed')})")
                    return reply

    await client.start_notify(control, notified)
    entered = False
    committed = False
    try:
        version = await command(b"\x2b", 0x2C, 0x80)
        progress("Device version: " + version[4:].decode("ascii", errors="replace"))
        # Mark the attempted entry too: a lost indication may follow a successful entry.
        entered = True
        try:
            await command(b"\x2d", 0x2E, 0x80)
        except OTARejected:
            # No OTA task was started; abort would strand the receiver in TIMEOUT.
            entered = False
            raise
        for opcode, content in ((0, signature), (1, hashlib.sha256(image).digest())):
            for offset in range(0, len(content), 16):
                await command(bytes((opcode, offset // 16)) + content[offset:offset + 16])
        iv = secrets.token_bytes(16)
        await command(b"\x0a" + iv)
        await command(struct.pack("<BIIH", 2, 0, len(image) + 256, SEGMENT), 3, 0)
        stream = encrypted_stream(image, iv)
        for offset in range(0, len(stream), 4096):
            sector = offset // 4096
            await command(struct.pack("<BH", 4, sector))
            block = stream[offset:offset + 4096]
            count = len(block) // SEGMENT
            acknowledged = 0
            for _ in range(3):
                for segment in range(acknowledged, count):
                    local = segment * SEGMENT
                    packet = bytes((segment,)) + block[local:local + SEGMENT]
                    await client.write_gatt_char(data, packet, response=False)
                async with asyncio.timeout(5):
                    ack = await client.read_gatt_char(data)
                # The receiver accepts only a contiguous CBC prefix and ignores duplicates.
                if len(ack) == 27 and ack[26] == 0x80:
                    received = ack[25] + 1
                    if acknowledged <= received <= count and all(
                        ack[i >> 3] & (1 << (i & 7)) for i in range(received)
                    ):
                        acknowledged = received
                if acknowledged == count:
                    break
            else:
                raise RuntimeError(f"Missing acknowledgement at sector {sector}, segment {acknowledged}")
            percent = (offset + len(block)) * 100 // len(stream)
            progress(f"OTA {percent}%")
        await command(b"\x05", 6, 0)
        # From this point a lost reply is ambiguous: do not send an abort after commit.
        committed = True
        finish = bytes((7, 7)) + len(image).to_bytes(3, "little") + bytes(12)
        await command(finish, 8, 0x80)
        progress("Device verified image and accepted reboot.")
    finally:
        if entered and not committed and client.is_connected:
            try:
                await client.write_gatt_char(control, b"\x07" + bytes(16), response=True)
            except Exception:
                pass  # Preserve the transfer error; firmware timeout also exits OTA.
        if client.is_connected:
            try:
                await client.stop_notify(control)
            except Exception:
                # Disconnecting the client also releases the subscription. Never let
                # cleanup (for example, a stale Windows handle) mask the transfer result.
                pass


async def upgrade_device(device, image, signature, progress=print):
    entry_result = asyncio.get_running_loop().create_future()

    def disconnected(_client):
        if not entry_result.done():
            entry_result.set_result(None)

    async with BleakClient(device, timeout=20, disconnected_callback=disconnected,
                           winrt={"use_cached_services": False}) as client:
        if client.services.get_service(SERVICE) is not None:
            await transfer(client, image, signature, progress)
            return
        service = client.services.get_service(APP_SERVICE)
        control = service.get_characteristic(APP_CONTROL) if service else None
        if control is None:
            raise RuntimeError("Device has neither Recovery OTA nor APP control service")

        received = bytearray()

        def notified(_sender, packet):
            received.extend(packet) # FFE1 is a stream: replies can be coalesced or split by MTU.
            if b"\xfa\x2e\x03\x31\x8a" in received and not entry_result.done():
                entry_result.set_result("APP could not save settings or request Recovery")
            del received[:-4]

        await client.start_notify(control, notified)
        progress("Requesting Recovery from APP...")
        write_error = None
        try:
            await client.write_gatt_char(control, b"\xfa\x2d\x2d\x8a", response=True)
        except Exception as error:
            write_error = error # Reset can disconnect before the write acknowledgement arrives.
        try:
            rejection = await asyncio.wait_for(entry_result, RECOVERY_TIMEOUT)
        except TimeoutError as error:
            raise RuntimeError("APP did not restart into Recovery before timeout") from (write_error or error)
        if rejection:
            raise OTARejected(rejection)

    progress("Reconnecting to Recovery...")
    recovery = await BleakScanner.find_device_by_filter(
        lambda found, advertisement: found.address.casefold() == device.address.casefold() and
        SERVICE in advertisement.service_uuids, timeout=RECOVERY_TIMEOUT)
    if recovery is None:
        raise RuntimeError("Recovery advertisement not found before timeout")
    async with BleakClient(recovery, timeout=20,
                           winrt={"use_cached_services": False}) as client:
        await transfer(client, image, signature, progress)


async def main(args):
    if args.scan:
        devices = await BleakScanner.discover(timeout=8, return_adv=True)
        for device, advertisement in devices.values():
            name = advertisement.local_name or device.name or "(unnamed)"
            ota = " OTA" if SERVICE in advertisement.service_uuids else ""
            print(f"{device.address}  {name}{ota}")
        if not devices:
            print("No BLE devices found.")
        return
    image, signature = load_package(args.package)
    print(f"Package verified: {len(image)} bytes")
    device = await BleakScanner.find_device_by_address(args.address, timeout=10)
    if device is None:
        raise RuntimeError(f"Device not found: {args.address}")
    await upgrade_device(device, image, signature)
    print("Transfer complete. Wait for the device to restart; application startup is not verified by this script.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    target = parser.add_mutually_exclusive_group(required=True)
    target.add_argument("--scan", action="store_true")
    target.add_argument("--address")
    parser.add_argument("--package", default=DEFAULT_PACKAGE)
    try:
        asyncio.run(main(parser.parse_args()))
    except (Exception, KeyboardInterrupt) as error:
        parser.exit(1, f"OTA stopped: {error or 'interrupted'}\n")
