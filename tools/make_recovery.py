"""Pad an independently linked Recovery and attach its final-page manifest."""
import sys
from pathlib import Path
from firmware_layout import make_recovery, validate_recovery

if __name__ == "__main__":
    source, target, version = sys.argv[1:]
    image = make_recovery(Path(source).read_bytes(), None if version == "auto" else int(version, 0))
    version = validate_recovery(image)
    Path(target).write_bytes(image)
    print(f"Recovery: {len(image)} bytes, version 0x{version:08X}")
