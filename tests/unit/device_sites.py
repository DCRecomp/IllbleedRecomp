# The search for device accesses on a small invented program: what it must find, what it must not,
# and that an incomplete table is an error.
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

BASE = 0x8C010000
CODE = [
    0x2FE6,          # 00 mov.l r14,@-r15       the function begins
    0x4F22,          # 02 sts.l pr,@-r15
    0xDE07,          # 04 mov.l @(20,pc),r14    r14 = ff000038, kept over the call
    0xD308,          # 06 mov.l @(24,pc),r3     r3 = the function below
    0x430B,          # 08 jsr @r3
    0xE401,          # 0a mov #1,r4
    0x2E02,          # 0c mov.l r0,@r14         device: ff000038
    0x1E01,          # 0e mov.l r0,@(4,r14)     device: ff00003c
    0xD206,          # 10 mov.l @(24,pc),r2     r2 = main RAM
    0x2202,          # 12 mov.l r0,@r2          not a device
    0x4F26,          # 14 lds.l @r15+,pr
    0x000B,          # 16 rts
    0x6EF6,          # 18 mov.l @r15+,r14
    0x0009,          # 1a
    0xD104,          # 1c mov.l @(16,pc),r1     the called function: r1 = a05f6908
    0x000B,          # 1e rts
    0x6012,          # 20 mov.l @r1,r0          device, in the delay slot
    0x0009,          # 22
]
LITERALS = [0xFF000038, BASE + 0x1C, 0x8C200000, 0xA05F6908]  # at 24, 28, 2c, 30


def main():
    tool = Path(sys.argv[1])
    # The displacements above are written for this layout: check it before the search.
    for address, literal in ((0x04, 0x24), (0x06, 0x28), (0x10, 0x2C), (0x1C, 0x30)):
        word = CODE[address // 2]
        assert (address & ~3) + 4 + (word & 255) * 4 == literal, hex(address)
    with tempfile.TemporaryDirectory() as folder:
        image, table = Path(folder) / "image.bin", Path(folder) / "table.tsv"
        image.write_bytes(struct.pack(f"<{len(CODE)}H", *CODE) + struct.pack("<4I", *LITERALS))

        def run(rows, *options):
            if rows is not None:
                table.write_text("# header\n" + "".join(rows), encoding="ascii")
            done = subprocess.run([sys.executable, "-I", os.fspath(tool), os.fspath(image), f"{BASE:x}", os.fspath(table), *options],
                                  capture_output=True, text=True, timeout=60)
            assert not done.stderr, done.stderr
            return done.returncode, done.stdout

        complete = ["8c01000c 20 cache  # ff000038\n", "8c01000e 20 cache  # ff00003c\n", "8c010020 7 interrupts  # a05f6908\n"]
        status, text = run([])
        assert status == 1 and "3 places found" in text and "3 missing" in text, text
        for expected in ("8c01000c 20 cache", "8c01000e 20 cache", "8c010020 7 interrupts"):
            assert expected in text, text
        assert "8c010012" not in text, text
        assert run(complete)[0] == 0
        for left_out in range(3):  # any missing row is an error
            assert run(complete[:left_out] + complete[left_out + 1:])[0] == 1
        assert run(complete[:1], "--add")[0] == 0
        rows = table.read_text(encoding="ascii").splitlines()
        assert rows[0] == "# header" and [r.split()[0] for r in rows[1:]] == ["8c01000c", "8c01000e", "8c010020"], rows
        assert rows[1] == complete[0].strip(), rows  # a known row stays as it was
        assert run(None)[0] == 0
    print("device sites ok")


if __name__ == "__main__":
    main()
