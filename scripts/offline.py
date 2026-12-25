"""Cold-start acceptance, invoked by verify.sh --offline inside unshare -Urn."""
import os
from pathlib import Path
import shutil
import site
import socket
import subprocess
import sys
import tempfile


def main():
    # Check isolation before even bringing up lo. No change to host networking.
    if [name for _, name in socket.if_nameindex()] != ["lo"]:
        raise SystemExit("FAIL: expected a new network namespace with only lo")
    subprocess.run(["ip", "link", "set", "lo", "up"], check=True)
    subprocess.run(["ip", "-br", "address"], check=True)
    for version in ("-4", "-6"):
        if subprocess.check_output(["ip", version, "route", "show", "default"]):
            raise SystemExit("FAIL: unexpected default route")
    fmt = Path(sys.argv[1]).resolve()
    # A pip wrapper needs its old HOME. Use the same native executable directly.
    if fmt == Path(site.USER_BASE) / "bin/clang-format":
        native = Path(site.getusersitepackages()) / "clang_format/data/bin/clang-format"
        if native.is_file():
            fmt = native
    with tempfile.TemporaryDirectory(prefix="ibcs-offline-") as tmp:
        root = Path(tmp)
        home = root / "home"
        home.mkdir()
        for name in ("AGENTS.md", "CLAUDE.md", "GLOSSARY.md", "CMakeLists.txt", ".clang-format"):
            shutil.copy2(name, root)
        for name in (".cursor", "cmake", "docs", "evidence", "include", "scripts",
                     "sdk", "src", "tests", "third_party", "yocto"):
            shutil.copytree(name, root / name, ignore=shutil.ignore_patterns("__pycache__"))
        env = dict(HOME=str(home), PATH="/usr/sbin:/usr/bin:/sbin:/bin",
                   LANG="C.UTF-8", CLANG_FORMAT=str(fmt),
                   CMAKE_BUILD_PARALLEL_LEVEL=os.environ.get("CMAKE_BUILD_PARALLEL_LEVEL") or "4")
        print(f"OFFLINE: lo only, no default routes, empty HOME={home}, no build/.git/refs", flush=True)
        for args in ([], ["--self-test"]):
            subprocess.run(["bash", "scripts/verify.sh", *args], cwd=root, env=env, check=True)
        # The performance self-check created a separate Release build without tests.
        release = root / "build/performance/release"
        if (release / "_deps/prefix/lib/cmake/GTest").exists():
            raise SystemExit("FAIL: test library in production prefix")
        subprocess.run(["python3", "-B", "tests/contract/product.py",
                        str(release / "_deps/prefix")], cwd=root, env=env, check=True)
        subprocess.run(["python3", "-B", "tests/contract/sdk.py", "--build-dir", str(release)],
                       cwd=root, env=env, check=True)
        subprocess.run(["python3", "-B", "tests/contract/delivery.py"],
                       cwd=root, env=env, check=True)
        print("PASS: offline host tests, self-tests and relocated Release SDK")


if __name__ == "__main__":
    try:
        main()
    except subprocess.CalledProcessError as exc:
        print(f"FAIL: {exc}", file=sys.stderr)
        sys.exit(exc.returncode)
