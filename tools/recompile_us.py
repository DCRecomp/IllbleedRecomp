"""Generate private C++20 from the verified Illbleed USA boot file, IP.BIN and sound driver."""
import argparse
import hashlib
from pathlib import Path
import shutil
import subprocess
import tempfile
import tomllib


# The same files the Builder checks (builder/builder_core.cpp).
IP_SHA256 = "5ee423b0dbf386da07c5c61081414551c619882bd7ae931a63904f4e99f2e0f2"
DRIVER_SHA256 = "2806d17567c54e7fa8c3e7e0c560b20635ecc4cedebd3c03511ffc9778419e30"


def verified(path, expected, name):
    data = path.read_bytes()
    if hashlib.sha256(data).hexdigest() != expected:
        raise ValueError(f"Input does not match the supported USA {name}")
    return data


def generate(image, ip, driver, compiler, destination):
    config = Path(__file__).resolve().parents[1] / "config"
    manifest = config / "illbleed_us.toml"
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
        bootstrap, sound = stage / "ip.bin", stage / "manatee.bin"
        bootstrap.write_bytes(verified(ip, IP_SHA256, "IP.BIN"))
        sound.write_bytes(verified(driver, DRIVER_SHA256, "AMAZON/MANATEE.DRV")[32:])  # without the "SDRV" header
        generated = stage / "cpp"
        tool = compiler.resolve()
        # The device accesses become native service calls (tables without game data).
        subprocess.run([tool, "--sites", config / "ib15_sites_main_us.tsv", "8c010000", source, generated], check=True)
        subprocess.run([tool, "--sites", config / "ib15_sites_boot_us.tsv", "8c008000",
                        "--namespace", "ib::bootimage", bootstrap, generated / "boot"], check=True)
        subprocess.run([tool, "--arm7", sound, generated / "sound"], check=True)
        (generated / "input.sha256").write_text(digest + "\n", encoding="ascii")
        generated.rename(destination)


if __name__ == "__main__":
    args = argparse.ArgumentParser(description=__doc__)
    args.add_argument("image", type=Path)
    args.add_argument("ip", type=Path, help="IP.BIN of the same disc")
    args.add_argument("driver", type=Path, help="AMAZON/MANATEE.DRV of the same disc")
    args.add_argument("compiler", type=Path)
    args.add_argument("destination", type=Path)
    opts = args.parse_args()
    try:
        generate(opts.image, opts.ip, opts.driver, opts.compiler, opts.destination)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        args.exit(1, f"{error}\n")
