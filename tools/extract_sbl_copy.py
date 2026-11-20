"""Compile the unchanged SDK SBL's exact copy loop into the host fault-injection test."""
from pathlib import Path
import re
import sys

source = Path(sys.argv[1]).read_text(encoding="utf-8")
match = re.search(r"static void fw_copy\([^\n]+\)\s*\{.*?\n\}", source, re.S)
if match is None:
    raise ValueError("SDK SBL copy function not found")
Path(sys.argv[2]).write_text(match[0] + "\n", encoding="utf-8")
