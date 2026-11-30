"""Generate and check the native USA entry block using the owner's local image."""
import hashlib
import shutil
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
import tomllib


def main():
    action, manifest, image, program, *rest = sys.argv[1:]
    config = tomllib.loads(Path(manifest).read_text(encoding="utf-8-sig"))

    entry = format(config["load"]["entry"], "x")
    program = Path(program).resolve()
    targets = {
        "generate": (entry, entry, "us_entry", []),
        "generate-cached": (format(config["load"]["base"], "x"), "8c0d0b80", "us_cached", []),
        "generate-startup": (format(config["load"]["base"], "x"), "8c02e10c", "us_startup", []),
        "generate-startup-call": (format(config["load"]["base"], "x"), "8c067c08", "us_startup_call", []),
        "generate-routine": (format(config["load"]["base"], "x"), "8c0d23aa", "us_routine",
                             ["--indirect-target", "8c0922a0"]),
    }
    output = Path(rest[0]).resolve() if action in targets else None
    parent = output.parent if output else program.parent
    parent.mkdir(parents=True, exist_ok=True)
    # The native tools use narrow argv. Keep their file arguments relative and ASCII.
    with TemporaryDirectory(dir=parent) as temporary:
        work = Path(temporary)
        private_image = work / "image.bin"
        shutil.copyfile(image, private_image)
        with private_image.open("rb") as stream:
            if hashlib.file_digest(stream, "sha256").hexdigest() != config["input"]["first_read_sha256"]:
                raise SystemExit("Unexpected USA boot image SHA-256")
        if output:
            base, start, symbol, hints = targets[action]
            subprocess.run([program, "--input", "image.bin", "--base", base,
                            "--entry", start, "--name", symbol, *hints, "--report-flow",
                            "--output", "entry.cpp"], cwd=work, check=True)
            (work / "entry.cpp").replace(output)
        elif action == "verify":
            subprocess.run([program, "image.bin"], cwd=work, check=True, timeout=15)
        else:
            raise SystemExit(f"Unknown action {action}")


if __name__ == "__main__":
    main()
