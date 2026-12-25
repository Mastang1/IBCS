#!/usr/bin/env python3
"""Run the build entry point and recipe shell tasks on Linux, without BitBake."""
import os
from pathlib import Path
import platform
import re
import shlex
import shutil
import subprocess
import tempfile

from sdk import OUTPUT, run_pair

ROOT = Path(__file__).resolve().parents[2]
BUILD = ROOT / "scripts/build.sh"
RECIPE = ROOT / "yocto/ibcs/ibcs_3.0.bb"


def run(*args, **kwargs):
    subprocess.run(args, check=True, **kwargs)


def check_script(work, toolchain):
    build = work / "product"
    stage = work / "local SDK"
    run(BUILD, "--help", cwd=work)
    for args in (["--unknown"], ["--jobs", "0"], ["--toolchain"],
                 ["--toolchain", "absent.cmake"]):
        if subprocess.run([BUILD, *args], cwd=work).returncode != 2:
            raise RuntimeError(f"expected argument error for {args}")
    env = dict(os.environ, BUILD_DIR=str(build), JOBS="4",
               TOOLCHAIN_FILE="overridden.cmake")
    run(BUILD, "--toolchain", toolchain, "--install-dir", stage, "--sdk",
        cwd=work, env=env)
    for dep in ("libzmq", "cppzmq"):
        cache = build / f"_deps/{dep}-prefix/src/{dep}-build/CMakeCache.txt"
        if str(toolchain) not in cache.read_text():
            raise RuntimeError(f"toolchain missing from {dep}")
    if "DEPENDENCY_SOURCE=bundled-archives" not in (stage / "manifest.txt").read_text():
        raise RuntimeError("expected offline SDK")
    # Never silently reuse the cross cache for a native build.
    if subprocess.run([BUILD, "--build-dir", build], cwd=work).returncode == 0:
        raise RuntimeError("cross cache reused")
    minimal = work / "minimal"
    run(BUILD, "--build-dir", work / "native", "--deps-prefix",
        build / "_deps/prefix", cwd=work, env=dict(os.environ, INSTALL_DIR=str(minimal)))
    if not (minimal / "lib/libibcs_v3.so").is_file() or (minimal / "manifest.txt").exists():
        raise RuntimeError("minimal installation failed")
    print("PASS: build.sh CLI, cache isolation, SDK and external dependencies")


def check_recipe(work, toolchain):
    build = work / "recipe-build"
    # Exercise the real POSIX bodies. This does not parse metadata or run package QA.
    text = RECIPE.read_text()
    # Only the product sources and example .c files are required by the recipe.
    src = work / "ibcs-3.0"
    src.mkdir()
    shutil.copy2(ROOT / "CMakeLists.txt", src)
    for name in ("cmake", "include", "src", "third_party", "sdk/examples"):
        shutil.copytree(ROOT / name, src / name)
    env = dict(os.environ, WORKDIR=str(work), S=str(src), B=str(build),
               prefix="/usr", includedir="/usr/include", bindir="/usr/bin",
               CC="gcc -pipe", CPPFLAGS="-D_FORTIFY_SOURCE=2", CFLAGS="-O2",
               LDFLAGS="-Wl,--as-needed", OECMAKE_GENERATOR="Ninja")
    extra = re.search(r'^EXTRA_OECMAKE \+= "([^"]+)"', text, re.M)
    cxxflags = re.search(r'^CXXFLAGS:append = "([^"]+)"', text, re.M)
    flags = "-O2" + (cxxflags[1].replace("${B}", str(build)) if cxxflags else "")
    run("cmake", "-S", src, "-B", build, "-G", env["OECMAKE_GENERATOR"],
        "-DCMAKE_INSTALL_PREFIX=/usr", "-DCMAKE_BUILD_TYPE=",
        f"-DCMAKE_TOOLCHAIN_FILE={toolchain}", *shlex.split(extra[1]),
        env=dict(env, CXXFLAGS=flags, CMAKE_BUILD_PARALLEL_LEVEL="4"))
    run("cmake", "--build", build)

    def task(name):
        match = re.search(r"^" + re.escape(name) + r"\(\) \{\n(.*?)^\}$",
                          text, re.M | re.S)
        if not match:
            raise RuntimeError(f"missing task {name}")
        run("sh", "-ec", match[1], cwd=build, env=env)

    task("do_compile:append")
    for dirname in ("lib", "lib64"):
        dest = work / ("image-" + dirname)
        env.update(D=str(dest), baselib=dirname, libdir="/usr/" + dirname)
        # Model the cmake class installation before the recipe's append task.
        run("cmake", "--install", build, env=dict(env, DESTDIR=str(dest)))
        task("do_install:append")
        lib = dest / "usr" / dirname
        zmq = lib / "libzmq.so.5"
        if zmq.resolve(strict=True).parent != lib or os.path.isabs(os.readlink(zmq)):
            raise RuntimeError("bad ZeroMQ SONAME link")
        expected = {lib / "libibcs_v3.so", zmq, zmq.resolve(),
                    dest / "usr/include/ibcs.h", dest / "usr/include/ibcs_config.h"}
        expected.update(dest / "usr/bin" / ("ibcs_" + name) for name in OUTPUT)
        expected.update((lib / "cmake/IBCS").glob("*.cmake"))
        actual = {p for p in dest.rglob("*") if p.is_file() or p.is_symlink()}
        if actual != expected:
            raise RuntimeError(f"unexpected or missing install files: {actual ^ expected}")
        for binary in (lib / "libibcs_v3.so", zmq):
            if os.fsencode(work) in binary.read_bytes():
                raise RuntimeError(f"embedded build path in {binary}")
            dynamic = subprocess.check_output(["readelf", "-d", binary], text=True)
            if "[libzmq.so.5]" not in dynamic or "RPATH" in dynamic or "RUNPATH" in dynamic:
                raise RuntimeError(dynamic)
        app = work / ("consumer-" + dirname)
        run("cmake", "-S", ROOT / "tests/contract/consumer", "-B", app,
            "-G", "Ninja", f"-DIBCS_DIR={lib}/cmake/IBCS")
        run("cmake", "--build", app)
        runtime = dict(os.environ, LD_LIBRARY_PATH=str(lib))
        for lang in ("c", "cpp"):
            program = app / ("ibcs_consumer_" + lang)
            paths = subprocess.check_output(["ldd", program], env=runtime, text=True)
            for soname in ("libibcs_v3.so", "libzmq.so.5"):
                if f"{soname} => {lib}/{soname} " not in paths:
                    raise RuntimeError(paths)
            run(program, env=runtime, timeout=15)
        aliases = work / ("bin-" + dirname)
        aliases.mkdir()
        for name in OUTPUT:
            program = dest / "usr/bin" / ("ibcs_" + name)
            dynamic = subprocess.check_output(["readelf", "-d", program], text=True)
            if "[libibcs_v3.so]" not in dynamic or "RPATH" in dynamic or "RUNPATH" in dynamic:
                raise RuntimeError(dynamic)
            (aliases / name).symlink_to(program)
        run_pair(aliases, "rpc_server", "rpc_client", runtime)
        run_pair(aliases, "stream_tx", "stream_rx", runtime)
        print(f"PASS: recipe shell tasks, {dirname}, C/C++ consumers and 4 installed examples")


if __name__ == "__main__":
    missing = [str(p) for p in (BUILD, RECIPE) if not p.is_file()]
    if missing:
        raise SystemExit(f"Missing delivery files: {missing}")
    with tempfile.TemporaryDirectory(prefix="ibcs-delivery-") as tmp:
        folder = Path(tmp)
        toolchain = folder / "toolchain.cmake"
        toolchain.write_text("set(CMAKE_SYSTEM_NAME Linux)\n"
                             f"set(CMAKE_SYSTEM_PROCESSOR {platform.machine()})\n"
                             "set(CMAKE_SYSROOT /)\n"
                             "set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)\n")
        check_script(folder, toolchain)
        check_recipe(folder, toolchain)
