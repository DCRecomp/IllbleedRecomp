from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
import sys
import zipfile

exe = Path(sys.argv[1]).resolve()


def reject(image, output, reason):
    run = subprocess.run([exe, image, output], capture_output=True)
    assert run.returncode != 0, image
    assert reason.encode() in run.stderr, run.stderr
    assert not output.exists(), output


with TemporaryDirectory(dir=Path.cwd()) as work:
    root = Path(work)
    dest = root / "output"
    descriptor = root / "test.gdi"
    descriptor.write_text("1\n1 0 4 2048 missing.bin 0\n")
    reject(descriptor, dest, "abrir")
    (root / "missing.bin").write_bytes(bytes(2047))
    reject(descriptor, dest, "truncada")
    descriptor.write_text("1\n1 0 4 2048 ../outside.bin 0\n")
    reject(descriptor, dest, "caminho")
    archive = root / "test.zip"
    with zipfile.ZipFile(archive, "w") as z:
        z.writestr("../escape.gdi", "1")
    reject(archive, dest, "caminho")
    assert not (root / "escape.gdi").exists()

    # Minimal synthetic ISO with the right catalog identity and a different executable.
    raw = bytearray(700 * 2048)
    for off, width, value in [(0,16,b"SEGA SEGAKATANA"), (48,8,b" U"),
                              (56,8,b"0"), (64,10,b"T46001N"), (74,6,b"V1.002"),
                              (96,16,b"1ST_READ.BIN")]:
        raw[off:off+width] = value.ljust(width,b" ")
    def record(lba, size, name, is_dir=False):
        row = bytearray(33+len(name))
        row[0] = len(row)
        row[2:6] = lba.to_bytes(4,"little")
        row[10:14] = size.to_bytes(4,"little")
        row[25] = 2 if is_dir else 0
        row[32] = len(name)
        row[33:] = name
        return row
    pvd = 16*2048
    raw[pvd:pvd+6] = b"\x01CD001"
    directory = record(17,2048,b"\x00",True)
    raw[pvd+156:pvd+156+len(directory)] = directory
    boot = record(18,1390308,b"1ST_READ.BIN;1")
    raw[17*2048:17*2048+len(boot)] = boot
    (root / "data.bin").write_bytes(raw)
    descriptor.write_text("1\n1 0 4 2048 data.bin 0\n")
    reject(descriptor, dest, "hash do executavel divergente")
