"""Exercise product packaging without access to test code or tools."""
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

from install import clean_env


def cmake(*args):
    subprocess.run(["cmake", *args], check=True, env=clean_env(), timeout=180)


def check_runtime(repo, top, deps, options):
    prefix = top / "private-prefix"
    shutil.copytree(deps, prefix, symlinks=True)
    real = (prefix / "lib/libzmq.so.5").resolve(strict=True)
    real.relative_to(prefix)
    original = real.read_bytes()
    build = top / "external"
    configure = ["-S", repo, "-B", build, *options, f"-DCMAKE_PREFIX_PATH={prefix}"]

    def reject(args, reason):
        result = subprocess.run(["cmake", *args], env=clean_env(), capture_output=True,
                                text=True, timeout=60)
        if not result.returncode or reason not in result.stderr:
            raise RuntimeError(f"expected rejection: {reason}, got {result.stderr}")

    # Keep the genuine CMake package and symlinks while changing the ELF file.
    real.write_bytes((top / "minimal/lib/libibcs_v3.so").read_bytes())
    reject(configure, "ELF SONAME")
    real.write_bytes(original + b"changed")
    reject(configure, "libzmq digest mismatch")
    real.write_bytes(original)
    cmake(*configure)
    cmake("--build", build)
    sdk = top / "external-sdk"
    install = ["--install", build, "--prefix", sdk]
    cmake(*install)
    component = [*install, "--component", "SDK"]
    real.write_bytes(original + b"changed after configure")
    reject(component, "libzmq changed after configuration")
    if (sdk / "lib/libzmq.so.5").exists():
        raise RuntimeError("unexpected runtime installed after rejected replacement")
    real.write_bytes(original)
    cmake(*component)
    if "DEPENDENCY_SOURCE=external-prefix" not in (sdk / "manifest.txt").read_text().splitlines():
        raise RuntimeError("external SDK claimed bundled sources")
    print("PASS: ELF SONAME, dependency digest, install-time replacement and external origin")


def main():
    repo = Path(__file__).resolve().parents[2]
    deps = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory(prefix="ibcs-product-") as tmp:
        top = Path(tmp)
        src = top / "library"
        src.mkdir()
        for folder in ("include", "src", "cmake", "third_party"):
            shutil.copytree(repo / folder, src / folder)
        shutil.copy2(repo / "CMakeLists.txt", src)
        build = top / "standalone"
        options = ["--no-warn-unused-cli", "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release",
                   "-DCMAKE_DISABLE_FIND_PACKAGE_Python3=ON",
                   "-DCMAKE_DISABLE_FIND_PACKAGE_GTest=ON"]
        cmake("-S", src, "-B", build, *options, f"-DCMAKE_PREFIX_PATH={deps}")
        cmake("--build", build)
        cmake("--install", build, "--prefix", top / "minimal")
        if not (top / "minimal/lib/libibcs_v3.so").is_file():
            raise RuntimeError("standalone install missing")
        targets = (build / "build.ninja").read_text()
        if any(t in targets for t in ("ibcs_peer", "ibcs_scenario_", "ibcs_unit_tests",
                                     "GTest::", "ibcs_fault_shim", "ibcs_contract_tests")):
            raise RuntimeError("test targets in product")
        if (build / "CTestTestfile.cmake").exists():
            raise RuntimeError("product registered tests")
        check_runtime(repo, top, deps, options)
        # An explicitly selected empty prefix must not reuse warm package paths.
        empty = top / "empty"
        empty.mkdir()
        rejected = subprocess.run(["cmake", "-S", src, "-B", build,
                                   f"-DCMAKE_PREFIX_PATH={empty}"], env=clean_env(),
                                  capture_output=True, text=True, timeout=30)
        if not rejected.returncode or "missing ZeroMQ" not in rejected.stderr:
            raise RuntimeError("empty prefix was not rejected after a valid one")
        print("PASS: independent production build without SDK, tests, GTest or Python lookup")
        (top / "CMakeLists.txt").write_text("""cmake_minimum_required(VERSION 3.16)
project(inside LANGUAGES C)
set(IBCS_DEFAULT_TIMEOUT_MS 0)
set(IBCS_SNDHWM 7)
set(IBCS_RESULT_PREFER_LATEST 0)
set(CMAKE_PREFIX_PATH "/unused-parent-prefix")
set(ZeroMQ_DIR "parent" CACHE PATH "Must survive IBCS")
add_subdirectory(library)
if(DEFINED CACHE{IBCS_DEFAULT_TIMEOUT_MS} OR DEFINED CACHE{IBCS_SNDHWM})
  message(FATAL_ERROR "embedded IBCS added cache entries to parent")
endif()
get_target_property(definitions IBCS::ibcs INTERFACE_COMPILE_DEFINITIONS)
if(NOT "IBCS_DEFAULT_TIMEOUT_MS=0" IN_LIST definitions OR NOT "IBCS_SNDHWM=7" IN_LIST definitions
   OR NOT "IBCS_RESULT_PREFER_LATEST=0" IN_LIST definitions)
  message(FATAL_ERROR "parent IBCS settings ignored: ${definitions}")
endif()
get_property(parent CACHE ZeroMQ_DIR PROPERTY VALUE)
if(NOT parent STREQUAL "parent" OR NOT CMAKE_PREFIX_PATH STREQUAL "/unused-parent-prefix")
  message(FATAL_ERROR "dependency configuration leaked to parent")
endif()
add_executable(client client.c)
target_link_libraries(client PRIVATE IBCS::ibcs)
""")
        shutil.copy2(repo / "sdk/examples/rpc_client.c", top / "client.c")
        build = top / "embedded"
        # Verify both the first configure and reconfiguration with an existing cache.
        for _ in range(2):
            cmake("-S", top, "-B", build, *options, f"-DIBCS_DEPS_PREFIX={deps}")
        cmake("--build", build)
        commands = subprocess.check_output(["ninja", "-C", build, "-t", "commands"],
                                           text=True, env=clean_env()).splitlines()
        for unit in ("api.cpp", "stream_queue.cpp", "client.c"):
            lines = [line for line in commands if line.endswith("/" + unit)]
            flags = ("-DIBCS_DEFAULT_TIMEOUT_MS=0", "-DIBCS_SNDHWM=7",
                     "-DIBCS_RESULT_PREFER_LATEST=0")
            if len(lines) != 1 or not all(flag in lines[0].split() for flag in flags):
                raise RuntimeError(f"missing parent overrides on {unit}: {lines}")
        cmake("--install", build, "--prefix", top / "parent")
        if (top / "parent").exists():
            raise RuntimeError("embedded library added install rules")
        print("PASS: embedded IBCS::ibcs preserves C parent settings and macro overrides")


if __name__ == "__main__":
    main()
