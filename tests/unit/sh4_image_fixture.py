"""Generate a synthetic two-part image using the same compiler as the USA build."""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

compiler, directory = map(Path, sys.argv[1:])
directory.mkdir(parents=True, exist_ok=True)
with tempfile.TemporaryDirectory(dir=directory) as tmp:
    stage = Path(tmp)
    words = [0] * 8197
    # Load a callee from a runtime pointer table, call it and increment R0 in the slot.
    words[0:6] = [0x6122, 0x410B, 0x7001, 0x0018, 0x8D01, 0x0008]
    words[6:9] = [0x70FF, 0x7004, 0xC30A]
    words[12:16] = [0x011F, 0x411F, 0x000B, 0x0009]
    words[16:18] = [0xA000, 0xA000]  # invalid slot
    words[8191:8195] = [0xA000, 0x7002, 0x000B, 0x7008]  # branch slot crosses source files
    words[8196] = 0x000B  # missing slot
    image = stage / "image.bin"
    image.write_bytes(struct.pack(f"<{len(words)}H", *words))
    output = stage / "cpp"
    subprocess.run([compiler.resolve(), image, output], check=True)
    for name in ("dispatch.cpp", "part_0.cpp", "part_1.cpp"):
        (output / name).replace(directory / name)

