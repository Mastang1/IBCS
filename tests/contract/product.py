"""Exercise product packaging without access to test code or tools."""
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

from install import clean_env


def cmake(*args):
    subprocess.run(["cmake", *args], check=True, env=clean_env(), timeout=180)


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
project(inside LANGUAGES C CXX)
set(CMAKE_PREFIX_PATH "/unused-parent-prefix")
set(ZeroMQ_DIR "parent" CACHE PATH "Must survive IBCS")
add_subdirectory(library)
get_property(parent CACHE ZeroMQ_DIR PROPERTY VALUE)
if(NOT parent STREQUAL "parent" OR NOT CMAKE_PREFIX_PATH STREQUAL "/unused-parent-prefix")
  message(FATAL_ERROR "dependency configuration leaked to parent")
endif()
add_executable(client client.c)
target_link_libraries(client PRIVATE IBCS::ibcs)
""")
        shutil.copy2(repo / "sdk/examples/rpc_client.c", top / "client.c")
        build = top / "embedded"
        cmake("-S", top, "-B", build, *options, f"-DIBCS_DEPS_PREFIX={deps}")
        cmake("--build", build)
        cmake("--install", build, "--prefix", top / "parent")
        if (top / "parent").exists():
            raise RuntimeError("embedded library added install rules")
        print("PASS: embedded IBCS::ibcs supports C and preserves parent configuration")


if __name__ == "__main__":
    main()
