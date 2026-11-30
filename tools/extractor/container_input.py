"""Normalize packaged disc inputs for the native Illbleed extractor."""
import os
import re
import shutil
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path, PureWindowsPath

IMAGES = {".gdi", ".cue", ".chd", ".cdi"}


def member(root, name):
    path = PureWindowsPath(name)
    if path.anchor or ".." in path.parts or any(
        ":" in part or part.endswith((" ", ".")) or PureWindowsPath(part).is_reserved()
        for part in path.parts
    ):
        raise ValueError(f"caminho invalido: {name}")
    return root.joinpath(*path.parts)


def unpack(source, root):
    def copy(name, reader):
        target = member(root, name)
        target.parent.mkdir(parents=True, exist_ok=True)
        with target.open("xb") as out:
            shutil.copyfileobj(reader, out, 1024 * 1024)

    if source.suffix.lower() == ".zip":
        with zipfile.ZipFile(source) as archive:
            for entry in archive.infolist():
                if not entry.is_dir():
                    with archive.open(entry) as reader:
                        copy(entry.filename, reader)
    else:
        listing = subprocess.check_output(
            ["7z", "l", "-slt", "-ba", "-sccUTF-8", "--", source], encoding="utf-8"
        )
        for block in re.split(r"\n\s*\n", listing.strip()):
            fields = dict(line.split(" = ", 1) for line in block.splitlines() if " = " in line)
            if fields.get("Attributes", "").startswith("D"):
                continue
            name = fields["Path"]
            with subprocess.Popen(["7z", "x", "-so", "-spd", "--", source, name],
                                  stdout=subprocess.PIPE) as proc:
                try:
                    copy(name, proc.stdout)
                finally:
                    proc.stdout.close()
                if proc.wait():
                    raise ValueError("falha ao extrair membro do 7z")
    images = [p for p in root.rglob("*") if p.suffix.lower() in IMAGES]
    if len(images) != 1:
        raise ValueError("esperada uma unica imagem no arquivo")
    return images[0]


def frames(value):
    m, s, f = map(int, value.split(":"))
    if m < 0 or not 0 <= s < 60 or not 0 <= f < 75:
        raise ValueError("tempo CUE invalido")
    return (60*m + s)*75 + f


def cue_to_gdi(source, work):
    # Binary CUE with INDEX 01 and optional physical INDEX 00 / virtual PREGAP.
    tracks = []
    current = None
    for line in source.read_text(encoding="utf-8-sig").splitlines():
        parts = re.findall(r'"([^"]*)"|([^\s"]+)', line)
        fields = [a or b for a, b in parts]
        if not fields:
            continue
        cmd = fields[0].upper()
        if cmd == "FILE":
            if len(fields) != 3 or fields[2].upper() != "BINARY":
                raise ValueError("FILE CUE deve ser BINARY")
            current = member(source.parent, fields[1])
        elif cmd == "TRACK":
            modes = {"AUDIO": (0, 2352), "MODE1/2352": (4, 2352), "MODE1/2048": (4, 2048),
                     "MODE2/2352": (4, 2352), "MODE2/2336": (4, 2336)}
            if current is None or fields[2].upper() not in modes:
                raise ValueError("modo de faixa CUE nao suportado")
            typ, size = modes[fields[2].upper()]
            tracks.append(dict(path=current, typ=typ, size=size, gap=0, postgap=0, mode=fields[2].upper(), index=None))
        elif cmd == "INDEX" and fields[1] == "01":
            tracks[-1]["index"] = frames(fields[2])
        elif cmd == "PREGAP":
            tracks[-1]["gap"] = frames(fields[1])
        elif cmd == "POSTGAP":
            tracks[-1]["postgap"] = frames(fields[1])
    rows, start, gaps = [], 0, 0
    last = None
    for i, t in enumerate(tracks, 1):
        p, size = t["path"], t["size"]
        if p != last:
            if last is not None:
                start += sectors
            sectors, rem = divmod(p.stat().st_size, size)
            if rem:
                raise ValueError("faixa CUE truncada")
            alias = work / f"track{i}.bin"
            try:
                os.link(p, alias)
            except OSError:
                shutil.copyfile(p, alias)
            last, prev_size = p, size
        if size != prev_size or t["index"] is None or not 0 <= t["index"] < sectors:
            raise ValueError("geometria CUE invalida")
        gaps += t["gap"]
        offset = size*t["index"]
        row_file, row_size = alias, size
        if t["mode"].startswith("MODE2/"):
            row_file = work / f"data{i}.bin"
            header = 24 if size == 2352 else 8
            with p.open("rb") as inp, row_file.open("xb") as out:
                inp.seek(offset)
                while chunk := inp.read(size * 128):
                    if len(chunk) % size:
                        raise ValueError("setor Mode 2 truncado")
                    for pos in range(0, len(chunk), size):
                        out.write(chunk[pos+header:pos+header+2048])
            offset, row_size = 0, 2048
        rows.append(f"{i} {start+gaps+t['index']} {t['typ']} {row_size} {row_file.name} {offset}")
        gaps += t["postgap"]
    target = work / "cue.gdi"
    target.write_text("\n".join([str(len(rows)), *rows]), encoding="ascii")
    return target


def main():
    exe, source, dest = map(Path, sys.argv[1:])
    if dest.exists():
        raise ValueError("destino ja existe")
    with tempfile.TemporaryDirectory(dir=dest.parent, prefix=".ib-input-") as temp:
        work = Path(temp)
        if source.suffix.lower() in {".zip", ".7z"}:
            archive_root = work / "archive"
            archive_root.mkdir()
            source = unpack(source, archive_root)
        if source.suffix.lower() == ".chd":
            target = work / "disc.gdi"
            subprocess.run([os.environ.get("IB_CHDMAN", "chdman"), "extractcd",
                            "-i", source, "-o", target], check=True)
            source = target
        elif source.suffix.lower() == ".cue":
            source = cue_to_gdi(source, work)
        if source.suffix.lower() not in {".gdi", ".cdi"}:
            raise ValueError("formato desconhecido")
        subprocess.run([exe, source, dest], check=True)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, KeyError, IndexError, subprocess.SubprocessError, zipfile.BadZipFile) as exc:
        sys.exit(str(exc))
