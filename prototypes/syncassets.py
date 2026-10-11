#!/usr/bin/env python3
"""Prepare prototype assets from the product's maintained source files."""

import argparse
from pathlib import Path
import shutil


ASSETS = (
    "chartcolumn.svg",
    "document.svg",
    "eye.svg",
    "info.svg",
    "location.svg",
    "upload.svg",
    "fluentlicense.txt",
    "lucidelicense.txt",
)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="check generated assets without changing files")
    args = parser.parse_args()
    prototype_root = Path(__file__).resolve().parent
    source = prototype_root.parent / "src/resources/import"
    destination = prototype_root / "v1/assets/generated/import"
    missing = [name for name in ASSETS if not (source / name).is_file()]
    if missing:
        parser.error("missing source assets: " + ", ".join(missing))
    if args.check:
        stale = [name for name in ASSETS if not (destination / name).is_file()
                 or (destination / name).read_bytes() != (source / name).read_bytes()]
        if stale:
            parser.error("run python3 prototypes/syncassets.py to prepare: " + ", ".join(stale))
        print(f"All {len(ASSETS)} generated assets match their source.")
        return
    destination.mkdir(parents=True, exist_ok=True)
    for name in ASSETS:
        shutil.copyfile(source / name, destination / name)
    print(f"Prepared {len(ASSETS)} prototype assets.")


if __name__ == "__main__":
    main()
