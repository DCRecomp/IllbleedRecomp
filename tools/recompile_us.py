"""Generate private C++20 from a verified Illbleed USA 1ST_READ.BIN."""
import argparse
import hashlib
from pathlib import Path
import shutil
import subprocess
import tempfile
import tomllib


def generate(image, compiler, destination):
    manifest = Path(__file__).resolve().parents[1] / "config" / "illbleed_us.toml"
    identity = tomllib.loads(manifest.read_text(encoding="utf-8-sig"))["input"]
    if destination.exists():
        raise ValueError(f"Output already exists: {destination}")
    destination.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=destination.parent) as tmp:
        stage = Path(tmp)
        source = stage / "image.bin"
        shutil.copyfile(image, source)
        with source.open("rb") as stream:
            digest = hashlib.file_digest(stream, "sha256").hexdigest()
        if source.stat().st_size != identity["first_read_size"] or digest != identity["first_read_sha256"]:
            raise ValueError("Input does not match the supported USA boot image")
        generated = stage / "cpp"
        subprocess.run([compiler.resolve(), source, generated], check=True)
        (generated / "input.sha256").write_text(digest + "\n", encoding="ascii")
        generated.rename(destination)


if __name__ == "__main__":
    args = argparse.ArgumentParser(description=__doc__)
    args.add_argument("image", type=Path)
    args.add_argument("compiler", type=Path)
    args.add_argument("destination", type=Path)
    opts = args.parse_args()
    try:
        generate(opts.image, opts.compiler, opts.destination)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        args.exit(1, f"{error}\n")
