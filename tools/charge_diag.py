"""Listen to the FFE1 charging diagnostic stream and save reassembled text lines."""
import argparse
import asyncio
from datetime import datetime
from pathlib import Path

from bleak import BleakClient, BleakScanner

ROOT = Path(__file__).resolve().parents[1]
UART = "0000ffe1-0000-1000-8000-00805f9b34fb"
MARKER = b"$CHG,"


async def main(args):
    if args.scan:
        devices = await BleakScanner.discover(timeout=8, return_adv=True)
        for device, advertisement in devices.values():
            name = advertisement.local_name or device.name or "(unnamed)"
            print(f"{device.address}  {name}")
        return

    device = await BleakScanner.find_device_by_address(args.address, timeout=15)
    if device is None:
        raise RuntimeError(f"Device not found: {args.address}")
    output = Path(args.output) if args.output else ROOT / "build" / (
        "charge_diag_" + datetime.now().strftime("%Y%m%d_%H%M%S") + ".log")
    output.parent.mkdir(parents=True, exist_ok=True)
    pending = bytearray()

    with output.open("a", encoding="utf-8", buffering=1) as log:
        def notified(_sender, packet):
            pending.extend(packet)
            while True:
                start = pending.find(MARKER)
                if start < 0:
                    # Keep a possible marker split across two notifications.
                    del pending[:-len(MARKER) + 1]
                    return
                if start:
                    del pending[:start]
                end = pending.find(b"\n")
                if end < 0:
                    return
                raw = bytes(pending[:end]).rstrip(b"\r")
                del pending[:end + 1]
                line = raw.decode("ascii", errors="replace")
                stamp = datetime.now().astimezone().isoformat(timespec="milliseconds")
                log.write(stamp + " " + line + "\n")
                print(line, flush=True)

        async with BleakClient(device, timeout=20) as client:
            await client.start_notify(UART, notified)
            print(f"Connected: {device.address}; logging to {output}", flush=True)
            print("Leave this process running while plugging/unplugging the charger.", flush=True)
            try:
                while True:
                    await asyncio.sleep(1)
            finally:
                await client.stop_notify(UART)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    target = parser.add_mutually_exclusive_group(required=True)
    target.add_argument("--scan", action="store_true")
    target.add_argument("--address")
    parser.add_argument("--output")
    try:
        asyncio.run(main(parser.parse_args()))
    except (Exception, KeyboardInterrupt) as error:
        parser.exit(1, f"Charge diagnostic stopped: {error or 'interrupted'}\n")
