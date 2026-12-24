#!/usr/bin/env python3
"""Combine a built IBCS install and its optional SDK files in a fresh prefix."""
import argparse
import os
from pathlib import Path
import subprocess
import tarfile
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build_dir", type=Path)
    parser.add_argument("archive", type=Path, help="output .tar.gz")
    args = parser.parse_args()
    if not args.archive.name.endswith(".tar.gz"):
        parser.error("expected a .tar.gz output")
    args.archive.parent.mkdir(parents=True, exist_ok=True)
    env = os.environ.copy()
    env.pop("DESTDIR", None)
    with tempfile.TemporaryDirectory(dir=args.archive.parent.resolve()) as tmp:
        root = Path(tmp) / "ibcs-sdk"
        install = ["cmake", "--install", args.build_dir, "--prefix", root]
        subprocess.run(install, check=True, env=env)
        subprocess.run(install + ["--component", "SDK"], check=True, env=env)
        if not (root / "CMakeLists.txt").is_file():
            parser.error("SDK component missing, reconfigure the IBCS build")
        output = Path(tmp) / "sdk.tar.gz"
        with tarfile.open(output, "w:gz") as archive:
            archive.add(root, arcname=root.name)
        output.replace(args.archive)
    print("SDK:", args.archive)


if __name__ == "__main__":
    main()
