#!/usr/bin/env python3
"""T304: install, relocate and run the standalone C examples on Linux."""
import argparse
from pathlib import Path
import subprocess
import sys
import tempfile

from install import clean_env, local_endpoint, relative_files, resolve_prefixes, sha256_file


OUTPUT = {
    "rpc_client": "rpc_client: echo verified (41 00 FF 42)",
    "rpc_server": "rpc_server: echo submitted",
    "stream_tx": "stream_tx: 3 frames submitted",
    "stream_rx": "stream_rx: 3 frames verified (0, 1, 2)",
}


def check_layout(root, source):
    copies = {"CMakeLists.txt", "docs/api-reference.md", "docs/quick-start.md",
              "docs/integration-manual.md"}
    copies.update("examples/" + name + ".c" for name in OUTPUT)
    files = set(relative_files(root))
    package = "lib/cmake/IBCS/"
    configs = {p for p in files if p.startswith(package + "IBCSTargets-")
               and p.endswith(".cmake")}
    headers = {"include/ibcs.h", "include/ibcs_config.h"}
    expected = copies | configs | headers | {
        "lib/libibcs_v3.so", package + "IBCSConfig.cmake", package + "IBCSTargets.cmake"
    }
    if len(configs) != 1 or expected != files:
        raise RuntimeError(f"invalid SDK manifest: {sorted(files)}")
    for name in copies | headers:
        base = source if name in headers else source / "sdk"
        if (root / name).read_bytes() != (base / name).read_bytes():
            raise RuntimeError(f"incorrect copy: {name}")
    print(f"PASS: {len(files)} SDK files, public headers, examples and manuals match")


def run_pair(binary, first, second, env):
    endpoint = local_endpoint()
    options = dict(env=env, cwd=binary, text=True, stdout=subprocess.PIPE,
                   stderr=subprocess.STDOUT)
    with subprocess.Popen([binary / first, endpoint], **options) as peer:
        try:
            client = subprocess.run([binary / second, endpoint], timeout=12, **options)
            output, _ = peer.communicate(timeout=12)
        finally:
            if peer.poll() is None:
                peer.kill()
    for name, code, result in [(first, peer.returncode, output),
                               (second, client.returncode, client.stdout)]:
        if code or result.strip() != OUTPUT[name]:
            raise RuntimeError(f"{name} exited {code}: {result}")
        print(result.strip())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", required=True, type=Path)
    parser.add_argument("--deps-prefix")
    parser.add_argument("--save", type=Path, help="retain the verified archive")
    args = parser.parse_args()
    source = Path(__file__).resolve().parents[2]
    deps = resolve_prefixes(args.deps_prefix, args.build_dir)
    env = clean_env({"LD_LIBRARY_PATH": ":".join(str(p / "lib") for p in deps)})
    with tempfile.TemporaryDirectory(prefix="ibcs sdk ") as tmp:
        work = Path(tmp)
        archive = work / "ibcs-sdk.tar.gz"
        subprocess.run([sys.executable, source / "scripts/package_sdk.py",
                        args.build_dir.resolve(), archive], check=True, env=clean_env())
        subprocess.run(["tar", "-xzf", archive], cwd=work, check=True)
        root = (work / "ibcs-sdk").rename(work / "relocated SDK")
        check_layout(root, source)
        binary = work / "clean build"
        subprocess.run(["cmake", "-S", root, "-B", binary, "-G", "Ninja",
                        "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON"], check=True, cwd=work, env=env)
        subprocess.run(["cmake", "--build", binary], check=True, cwd=work, env=env)
        commands = (binary / "compile_commands.json").read_text()
        if str(source) in commands or str(root / "include") not in commands:
            raise RuntimeError("consumer must use only installed headers")
        for name in OUTPUT:
            program = binary / name
            paths = subprocess.check_output(["ldd", program], env=env, text=True)
            if "not found" in paths or f"libibcs_v3.so => {root}/lib/libibcs_v3.so " not in paths:
                raise RuntimeError(paths)
            if not any(f"libzmq.so.5 => {prefix}/lib/libzmq.so.5 " in paths for prefix in deps):
                raise RuntimeError(f"SDK loaded libzmq outside its dependency prefix: {paths}")
            if subprocess.run([program, "bad-uri"], cwd=work, env=env, timeout=10).returncode != 1:
                raise RuntimeError(f"{name} accepted invalid URI or returned the wrong exit code")
        print("PASS: all four programs load the relocated library and reject invalid URIs")
        server = binary / "rpc_server"
        symbols = subprocess.check_output(
            ["nm", "-D", "--undefined-only", server], text=True, env=env
        )
        names = (line.split()[-1] for line in symbols.splitlines() if line.strip())
        used = {name for name in names if name.startswith("ibcs")}
        if used != {"ibcsOpen", "ibcsSetRequestHandler", "ibcsStartServer", "ibcsClose"}:
            raise RuntimeError(f"unexpected RPC server calls: {sorted(used)}")
        idle = subprocess.run([server, local_endpoint()], cwd=work, env=env,
                              timeout=10, capture_output=True)
        if idle.returncode != 3 or idle.stdout:
            raise RuntimeError(f"expected idle server timeout, got {idle!r}")
        print("PASS: callback-only RPC server exits after a bounded idle wait")
        run_pair(binary, "rpc_server", "rpc_client", env)
        run_pair(binary, "stream_tx", "stream_rx", env)
        print("SHA256:", sha256_file(archive))
        if args.save:
            args.save.write_bytes(archive.read_bytes())


if __name__ == "__main__":
    main()
