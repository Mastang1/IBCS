#!/usr/bin/env python3
"""T011 安装与独立链接 / T025 安装消费方四场景与回归。

断言：
- 向全新前缀安装后，前缀只含公开头 ibcs.h、ibcs_config.h、共享库 libibcs_v3.so
  与 IBCS CMake 包配置；不得含内部头、ibcs_core、shim 或 GTest。
- nm -D --defined-only 的导出集合恰为七个公开符号：ibcsOpen、
  ibcsClose、ibcsCall、
  ibcsSend、ibcsRecv、ibcsSetRequestHandler、ibcsStartServer；
  readelf 检查 GLOBAL DEFAULT FUNC、NEEDED libzmq.so.5、无源码/构建树 RPATH、
  内部 C++ 符号为 LOCAL 且实际文件摘要与构建产物一致。
- 调用方移除源码树与开发依赖搜索路径后，经 IBCS::ibcs 构建 C11 与 C++17
  独立消费方；编译与链接命令仅引用安装前缀；运行核对七函数精确类型绑定、
  角色、策略与状态码。
- 显式覆盖构建验证 core PRIVATE、ibcs PUBLIC 定义传播到导出包与消费方，
  并验证直接链接调用方显式传入匹配宏后运行通过。
- T025 模式（--t025）在默认与覆盖干净安装树构建 C11/C++17 消费方，核对
  引用七个公开函数、头来源、库加载与运行时宏值，并经 run_pair.py 驱动
  同一卡端走通 S01–S04 与本地配对发送，收集 paths_c/paths_cpp 并断言
  paths_c == paths_cpp == {"S01","S02","S03","S04"} 且 failed == skipped == 0。

用法：
  python3 tests/contract/install.py --build-dir BUILD [--source REPO]
      [--deps-prefix HOST_DEPS] [--cc CC] [--cxx CXX]
      [--t025 [--t025-artifacts DIR]]

仅使用 Python 标准库。
"""
from pathlib import Path
import argparse
import hashlib
import json
import os
import re
import shlex
import shutil
import socket
import subprocess
import sys
import tempfile

REPO_ROOT = Path(__file__).resolve().parents[2]

EXPECTED_EXPORTS = {
    "ibcsOpen",
    "ibcsClose",
    "ibcsCall",
    "ibcsSend",
    "ibcsRecv",
    "ibcsSetRequestHandler",
    "ibcsStartServer",
}
CONFIG_MACROS = (
    "IBCS_MAX_MESSAGE_BYTES",
    "IBCS_SNDHWM",
    "IBCS_RCVHWM",
    "IBCS_DEFAULT_TIMEOUT_MS",
    "IBCS_RESULT_PREFER_LATEST",
)
DEFAULT_DEFINES = {
    "IBCS_MAX_MESSAGE_BYTES": 4194304,
    "IBCS_SNDHWM": 4,
    "IBCS_RCVHWM": 4,
    "IBCS_DEFAULT_TIMEOUT_MS": 1000,
    "IBCS_RESULT_PREFER_LATEST": 1,
}
OVERRIDE_DEFINES = {
    "IBCS_MAX_MESSAGE_BYTES": 8388608,
    "IBCS_SNDHWM": 2,
    "IBCS_RCVHWM": 3,
    "IBCS_DEFAULT_TIMEOUT_MS": 0,
    "IBCS_RESULT_PREFER_LATEST": 0,
}
PRODUCT_SOURCES = (
    "/src/endpoint.cpp",
    "/src/deadline.cpp",
    "/src/context.cpp",
    "/src/stream_queue.cpp",
    "/src/transport.cpp",
    "/src/channel.cpp",
    "/src/server.cpp",
    "/src/api.cpp",
)
REMOVED_ENVIRONMENT = (
    "CMAKE_PREFIX_PATH",
    "CMAKE_TOOLCHAIN_FILE",
    "IBCS_DIR",
    "CPATH",
    "C_INCLUDE_PATH",
    "CPLUS_INCLUDE_PATH",
    "LIBRARY_PATH",
    "LD_LIBRARY_PATH",
    "PKG_CONFIG_PATH",
    "CFLAGS",
    "CXXFLAGS",
    "CPPFLAGS",
    "LDFLAGS",
    "DESTDIR",
)


def clean_env(extra=None):
    """Return an environment without source-tree or dependency search paths."""
    env = os.environ.copy()
    for name in REMOVED_ENVIRONMENT:
        env.pop(name, None)
    if extra:
        env.update(extra)
    return env


def run_command(command, timeout=180, cwd=None, env=None):
    """Run one command and merge its output for logging and diagnostics."""
    try:
        return subprocess.run(
            command,
            cwd=cwd,
            env=env,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            encoding="utf-8",
            errors="replace",
            timeout=timeout,
        )
    except (OSError, subprocess.TimeoutExpired) as exc:
        return subprocess.CompletedProcess(command, 1, "command failed: {}\n".format(exc))


def sha256_file(path):
    digest = hashlib.sha256()
    with Path(path).open("rb") as handle:
        for block in iter(lambda: handle.read(65536), b""):
            digest.update(block)
    return digest.hexdigest()


def resolve_prefixes(raw, build_dir):
    if not raw:
        raw = os.environ.get("HOST_DEPS", "")
    prefixes = []
    for item in raw.split(";"):
        item = item.strip()
        if item:
            prefixes.append(Path(item).expanduser().resolve())
    if not prefixes:
        prefixes.append(Path(build_dir).resolve() / "_deps/prefix")
    return prefixes


def runtime_env(stage, deps_prefixes):
    library_paths = [str(stage / "lib")]
    for prefix in deps_prefixes:
        lib_dir = prefix / "lib"
        if lib_dir.is_dir():
            library_paths.append(str(lib_dir))
    return clean_env({"LD_LIBRARY_PATH": ":".join(library_paths)})


def parse_nm_defined(output):
    symbols = set()
    for line in output.splitlines():
        parts = line.split()
        if len(parts) >= 2:
            symbols.add(parts[-1])
    return symbols


def parse_readelf_symbols(output):
    entries = []
    pattern = re.compile(
        r"^\s*\d+:\s+([0-9a-fA-F]+)\s+(\d+)\s+(\S+)\s+(\S+)\s+(\S+)\s+(\S+)\s+(\S+)\s*$"
    )
    for line in output.splitlines():
        match = pattern.match(line)
        if match:
            entries.append(
                {
                    "value": match.group(1),
                    "size": match.group(2),
                    "type": match.group(3),
                    "bind": match.group(4),
                    "vis": match.group(5),
                    "ndx": match.group(6),
                    "name": match.group(7),
                }
            )
    return entries


def parse_dynamic_section(output):
    needed = []
    rpaths = []
    sonames = []
    for line in output.splitlines():
        match = re.search(r"\(NEEDED\)\s+Shared library: \[([^\]]+)\]", line)
        if match:
            needed.append(match.group(1))
        match = re.search(
            r"\((?:RPATH|RUNPATH)\)\s+Library (?:rpath|runpath): \[([^\]]*)\]",
            line,
        )
        if match:
            rpaths.append(match.group(1))
        match = re.search(r"\(SONAME\)\s+Library soname: \[([^\]]+)\]", line)
        if match:
            sonames.append(match.group(1))
    return needed, rpaths, sonames


def relative_files(prefix):
    files = []
    for item in prefix.rglob("*"):
        if item.is_file() or item.is_symlink():
            files.append(item.relative_to(prefix).as_posix())
    return sorted(files)


def contains_forbidden_path(text, forbidden_paths):
    for raw in forbidden_paths:
        if not raw:
            continue
        value = str(raw).rstrip("/")
        if value and (value in text):
            return value
    return None


def check_layout(label, stage, source):
    required = {
        "include/ibcs.h",
        "include/ibcs_config.h",
        "lib/libibcs_v3.so",
        "lib/cmake/IBCS/IBCSConfig.cmake",
        "lib/cmake/IBCS/IBCSTargets.cmake",
    }
    files = set(relative_files(stage))
    missing = sorted(required - files)
    if missing:
        print(
            "FAIL: {} 安装前缀缺少必要文件: {}（实际 {}）".format(
                label, missing, sorted(files)
            )
        )
        return False
    allowed = set(required)
    for rel in files:
        if rel.startswith("lib/cmake/IBCS/IBCSTargets-") and rel.endswith(".cmake"):
            allowed.add(rel)
    extra = sorted(files - allowed)
    if extra:
        print("FAIL: {} 安装前缀出现意外文件: {}".format(label, extra))
        return False
    header_names = sorted(
        item.relative_to(stage / "include").as_posix()
        for item in (stage / "include").iterdir()
    )
    if header_names != ["ibcs.h", "ibcs_config.h"]:
        print("FAIL: {} 公开头不完整或含私有头: {}".format(label, header_names))
        return False
    for name in ("ibcs.h", "ibcs_config.h"):
        installed = stage / "include" / name
        expected = source / "include" / name
        if sha256_file(installed) != sha256_file(expected):
            print("FAIL: {} 安装头 {} 与源码公开头不一致".format(label, name))
            return False
    lib_path = stage / "lib" / "libibcs_v3.so"
    if not lib_path.is_file() or lib_path.is_symlink():
        print("FAIL: {} libibcs_v3.so 不是独立常规文件".format(label))
        return False
    for rel in files:
        lower = rel.lower()
        if "ibcs_core" in lower or "shim" in lower or "gtest" in lower or "gmock" in lower:
            print("FAIL: {} 安装前缀泄漏禁止产物: {}".format(label, rel))
            return False
    print(
        "CASE Install.Layout({}): 全新前缀仅含公开头、libibcs_v3.so 与 IBCS 包配置（{} 个文件），"
        "无内部头/core/shim/GTest".format(label, len(files))
    )
    return True


def check_targets_file(label, stage, expected_defines):
    targets_path = stage / "lib" / "cmake" / "IBCS" / "IBCSTargets.cmake"
    text = targets_path.read_text(encoding="utf-8", errors="replace")
    if "IBCS::ibcs" not in text:
        print("FAIL: {} IBCSTargets.cmake 未导出 IBCS::ibcs".format(label))
        return False
    if "${_IMPORT_PREFIX}/include" not in text:
        print("FAIL: {} IBCS::ibcs 未导出安装 include 目录".format(label))
        return False
    for forbidden in ("ibcs_core", "GTest", "gtest", "cppzmq", "libzmq", "shim"):
        if forbidden in text:
            print("FAIL: {} 导出目标泄漏依赖或内部项: {}".format(label, forbidden))
            return False
    if expected_defines:
        for name, value in expected_defines.items():
            token = "{}={}".format(name, value)
            if token not in text:
                print("FAIL: {} 导出目标缺少编译定义 {}".format(label, token))
                return False
    else:
        for name in CONFIG_MACROS:
            if name + "=" in text:
                print("FAIL: {} 默认导出目标不应含宏定义 {}".format(label, name))
                return False
    return True


def check_library(label, stage, project_build_dir, deps_prefixes, source):
    lib_path = stage / "lib" / "libibcs_v3.so"
    env = clean_env()
    nm = run_command(["nm", "-D", "--defined-only", str(lib_path)], env=env)
    if nm.returncode != 0:
        print("FAIL: {} nm 检查失败: {}".format(label, nm.stdout[-1500:]))
        return None
    exported = parse_nm_defined(nm.stdout)
    if exported != EXPECTED_EXPORTS:
        print(
            "FAIL: {} 动态导出集合与七函数白名单不符: 实际 {} 期望 {}".format(
                label, sorted(exported), sorted(EXPECTED_EXPORTS)
            )
        )
        return None
    case_name = (
        "Install.Exports"
        if label == "default"
        else "Install.Exports({})".format(label)
    )
    print(
        "CASE {}: 导出恰好七个公开符号（nm -D --defined-only count={}）".format(
            case_name, len(exported)
        )
    )

    dyn = run_command(["readelf", "--dyn-syms", "-W", str(lib_path)], env=env)
    if dyn.returncode != 0:
        print("FAIL: {} readelf --dyn-syms 失败: {}".format(label, dyn.stdout[-1500:]))
        return None
    dyn_entries = parse_readelf_symbols(dyn.stdout)
    defined_entries = [entry for entry in dyn_entries if entry["ndx"] != "UND"]
    defined_names = {entry["name"] for entry in defined_entries}
    if defined_names != EXPECTED_EXPORTS:
        print(
            "FAIL: {} 动态符号表已定义项不符: {}".format(label, sorted(defined_names))
        )
        return None
    for entry in defined_entries:
        if (
            entry["type"] != "FUNC"
            or entry["bind"] != "GLOBAL"
            or entry["vis"] != "DEFAULT"
        ):
            print("FAIL: {} 导出项属性不符: {}".format(label, entry))
            return None

    full = run_command(["readelf", "-Ws", str(lib_path)], env=env)
    if full.returncode != 0:
        print("FAIL: {} readelf -Ws 失败: {}".format(label, full.stdout[-1500:]))
        return None
    full_entries = parse_readelf_symbols(full.stdout)
    internal_entries = [
        entry
        for entry in full_entries
        if entry["ndx"] != "UND"
        and ("_ZN4ibcs8internal" in entry["name"] or "_ZN12_GLOBAL__N_1" in entry["name"])
    ]
    if not internal_entries:
        print("FAIL: {} 未在符号表中找到内部实现符号，检查方式可能失效".format(label))
        return None
    for entry in internal_entries:
        if entry["bind"] != "LOCAL":
            print("FAIL: {} 内部符号非 LOCAL: {}".format(label, entry))
            return None

    dynamic = run_command(["readelf", "-d", str(lib_path)], env=env)
    if dynamic.returncode != 0:
        print("FAIL: {} readelf -d 失败: {}".format(label, dynamic.stdout[-1500:]))
        return None
    needed, rpaths, sonames = parse_dynamic_section(dynamic.stdout)
    if "libzmq.so.5" not in needed:
        print("FAIL: {} 安装库 NEEDED 缺少 libzmq.so.5: {}".format(label, needed))
        return None
    for name in needed:
        lower = name.lower()
        if any(token in lower for token in ("gtest", "gmock", "shim", "ibcs_core")):
            print("FAIL: {} 安装库 NEEDED 含禁止依赖: {}".format(label, name))
            return None
    forbidden_paths = [str(source), str(project_build_dir)] + [
        str(prefix) for prefix in deps_prefixes
    ]
    for raw_path in rpaths:
        hit = contains_forbidden_path(raw_path, forbidden_paths)
        if hit is not None:
            print(
                "FAIL: {} 安装库 RPATH/RUNPATH 含源码、构建或依赖路径 {}: {}".format(
                    label, hit, raw_path
                )
            )
            return None
    if sonames != ["libibcs_v3.so"]:
        print("FAIL: {} 安装库 SONAME 不符: {}".format(label, sonames))
        return None

    built_lib = project_build_dir / "libibcs_v3.so"
    if not built_lib.is_file():
        print("FAIL: {} 构建树缺少 libibcs_v3.so: {}".format(label, built_lib))
        return None
    if lib_path.stat().st_size != built_lib.stat().st_size:
        print("FAIL: {} 安装库大小与构建产物不一致".format(label))
        return None
    digest = sha256_file(lib_path)
    built_digest = sha256_file(built_lib)
    print(
        "CASE Install.Library({}): 七个 GLOBAL DEFAULT FUNC、内部 C++ 符号 LOCAL，"
        "NEEDED 含 libzmq.so.5 且无源码/构建树 RPATH，installed_sha256={} "
        "build_sha256={}".format(label, digest, built_digest)
    )
    return digest


def read_compile_commands(build_dir):
    path = build_dir / "compile_commands.json"
    try:
        return json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError) as exc:
        print("FAIL: 无法读取 {}: {}".format(path, exc))
        return None


def entries_for_suffix(entries, suffix):
    normalized = suffix.replace("\\", "/")
    matches = []
    for entry in entries:
        file_path = str(entry.get("file", "")).replace("\\", "/")
        if file_path.endswith(normalized):
            matches.append(entry)
    return matches


def entry_command(entry):
    return entry.get("command") or " ".join(entry.get("arguments", []))


def extract_include_dirs(command):
    tokens = shlex.split(command)
    include_dirs = []
    index = 0
    while index < len(tokens):
        token = tokens[index]
        if token in ("-I", "-isystem", "-iquote"):
            if index + 1 < len(tokens):
                include_dirs.append(tokens[index + 1])
                index += 2
                continue
        elif token.startswith("-I") and len(token) > 2:
            include_dirs.append(token[2:])
        elif token.startswith("-isystem") and len(token) > len("-isystem"):
            include_dirs.append(token[len("-isystem") :])
        index += 1
    return include_dirs


def target_link_command(build_dir, target):
    result = run_command(
        ["ninja", "-C", str(build_dir), "-t", "commands", target], timeout=60
    )
    if result.returncode != 0:
        return None, result
    lines = [line.strip() for line in result.stdout.splitlines() if line.strip()]
    if not lines:
        return None, result
    return lines[-1], result


def local_endpoint():
    """Select a loopback port for one independent consumer run."""
    with socket.socket() as port:
        port.bind(("127.0.0.1", 0))
        return f"tcp://127.0.0.1:{port.getsockname()[1]}"


def check_binary_runtime(
    label, binary, stage, deps_prefixes, source, project_build_dir, *, probe=False
):
    env_run = runtime_env(stage, deps_prefixes)
    run = run_command([str(binary)], timeout=30, env=env_run)
    if run.returncode != 0:
        print(
            "FAIL: {} 消费方 {} 退出码 {}: {}".format(
                label, binary.name, run.returncode, run.stdout[-1500:]
            )
        )
        return False
    if not probe:
        rpc = run_command([str(binary), local_endpoint()], timeout=30, env=env_run)
        if rpc.returncode != 0:
            print(f"FAIL: {label} {binary.name} 回调收答失败 {rpc.returncode}: {rpc.stdout[-1500:]}")
            return False
        print(f"CASE Install.Callback({label},{binary.name}): 空请求与单字节自动应答通过")
    ldd = run_command(["ldd", str(binary)], timeout=30, env=env_run)
    if ldd.returncode != 0:
        print("FAIL: {} ldd {} 失败: {}".format(label, binary.name, ldd.stdout[-1500:]))
        return False
    if "not found" in ldd.stdout:
        print("FAIL: {} {} 存在未解析依赖: {}".format(label, binary.name))
        print(ldd.stdout[-1500:])
        return False
    libcs_match = re.search(r"libibcs_v3\.so\s*=>\s*(\S+)", ldd.stdout)
    expected_libcs = (stage / "lib" / "libibcs_v3.so").resolve()
    if (
        libcs_match is None
        or Path(libcs_match.group(1)).resolve() != expected_libcs
    ):
        print("FAIL: {} {} 未加载安装前缀 libibcs_v3.so".format(label, binary.name))
        print(ldd.stdout[-1500:])
        return False
    zmq_match = re.search(r"libzmq\.so\.5\s*=>\s*(\S+)", ldd.stdout)
    expected_zmq = None
    for prefix in deps_prefixes:
        candidate = prefix / "lib" / "libzmq.so.5"
        if candidate.exists() or candidate.is_symlink():
            expected_zmq = candidate.resolve()
            break
    if (
        zmq_match is None
        or expected_zmq is None
        or Path(zmq_match.group(1)).resolve() != expected_zmq
    ):
        print("FAIL: {} {} 未解析到依赖前缀的 libzmq.so.5".format(label, binary.name))
        print(ldd.stdout[-1500:])
        return False
    forbidden = [str(source), str(project_build_dir)]
    # Only the exact libzmq path checked above may reside under the local
    # dependency tree. Keep all other loader paths and RPATH checks strict.
    other_paths = ldd.stdout[:zmq_match.start(1)] + ldd.stdout[zmq_match.end(1):]
    hit = contains_forbidden_path(other_paths, forbidden)
    if hit is not None:
        print(
            "FAIL: {} {} ldd 含源码或构建树搜索路径 {}: {}".format(
                label, binary.name, hit
            )
        )
        return False
    for token in ("gtest", "gmock", "shim", "ibcs_core"):
        if token in ldd.stdout.lower():
            print("FAIL: {} {} ldd 出现禁止项: {}".format(label, binary.name, token))
            return False

    readelf = run_command(["readelf", "-d", str(binary)], timeout=30, env=env_run)
    if readelf.returncode != 0:
        print(
            "FAIL: {} readelf -d {} 失败: {}".format(
                label, binary.name, readelf.stdout[-1500:]
            )
        )
        return False
    needed, rpaths, _ = parse_dynamic_section(readelf.stdout)
    if "libibcs_v3.so" not in needed:
        print("FAIL: {} {} NEEDED 缺少 libibcs_v3.so: {}".format(label, binary.name, needed))
        return False
    for name in needed:
        lower = name.lower()
        if any(
            token in lower
            for token in ("gtest", "gmock", "shim", "ibcs_core", "libzmq")
        ):
            print("FAIL: {} {} NEEDED 含禁止依赖: {}".format(label, binary.name, name))
            return False
    for raw_path in rpaths:
        hit = contains_forbidden_path(raw_path, forbidden)
        if hit is not None:
            print(
                "FAIL: {} {} RPATH/RUNPATH 含源码、构建或依赖路径 {}: {}".format(
                    label, binary.name, hit, raw_path
                )
            )
            return False
    return True


def check_consumer_cmake(
    label, source, stage, project_build_dir, deps_prefixes, cc, cxx, expected_defines, workdir
):
    consumer_build = workdir / ("consumer-" + label)
    env = clean_env()
    configure = run_command(
        [
            "cmake",
            "-S",
            str(source / "tests" / "contract" / "consumer"),
            "-B",
            str(consumer_build),
            "-G",
            "Ninja",
            "-DCMAKE_BUILD_TYPE=Debug",
            "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON",
            "-DCMAKE_C_COMPILER=" + str(cc),
            "-DCMAKE_CXX_COMPILER=" + str(cxx),
            "-DIBCS_DIR=" + str(stage / "lib" / "cmake" / "IBCS"),
        ],
        timeout=180,
        env=env,
    )
    if configure.returncode != 0:
        print("FAIL: {} 消费方 CMake 配置失败:".format(label))
        print(configure.stdout[-3000:])
        return False
    build = run_command(["cmake", "--build", str(consumer_build)], timeout=180, env=env)
    if build.returncode != 0:
        print("FAIL: {} 消费方构建失败:".format(label))
        print(build.stdout[-3000:])
        return False
    entries = read_compile_commands(consumer_build)
    if entries is None:
        return False
    expected_tokens = {
        "-D{}={}".format(name, value) for name, value in expected_defines.items()
    }
    targets = (
        ("C11", "main.c", "-std=c11", "ibcs_consumer_c"),
        ("C++17", "main.cpp", "-std=c++17", "ibcs_consumer_cpp"),
    )
    for language, filename, standard_flag, target in targets:
        matches = entries_for_suffix(
            entries, "/tests/contract/consumer/" + filename
        )
        if len(matches) != 1:
            print(
                "FAIL: {} {} 编译命令数量不为 1: {}".format(
                    label, filename, len(matches)
                )
            )
            return False
        command = entry_command(matches[0])
        tokens = shlex.split(command)
        if standard_flag not in tokens:
            print(
                "FAIL: {} {} 未使用 {}: {}".format(label, filename, standard_flag, command)
            )
            return False
        include_dirs = {
            str(Path(item).resolve()) for item in extract_include_dirs(command)
        }
        expected_include = str((stage / "include").resolve())
        if include_dirs != {expected_include}:
            print(
                "FAIL: {} {} 头搜索路径不符（应仅安装前缀）: {}".format(
                    label, filename, sorted(include_dirs)
                )
            )
            return False
        forbidden_include = [
            str(source / "include"),
            str(source / "src"),
            str(project_build_dir),
        ] + [str(prefix) for prefix in deps_prefixes]
        for item in forbidden_include:
            if item in command:
                print(
                    "FAIL: {} {} 编译命令含源码/构建/依赖路径 {}: {}".format(
                        label, filename, item, command
                    )
                )
                return False
        actual_defines = {token for token in tokens if token.startswith("-DIBCS_")}
        if actual_defines != expected_tokens:
            print(
                "FAIL: {} {} 宏定义传播不符: 实际 {} 期望 {}".format(
                    label, filename, sorted(actual_defines), sorted(expected_tokens)
                )
            )
            return False
        link_line, link_result = target_link_command(consumer_build, target)
        if link_line is None:
            print(
                "FAIL: {} 无法读取 {} 链接命令: {}".format(
                    label, target, link_result.stdout[-1500:]
                )
            )
            return False
        expected_lib = str((stage / "lib" / "libibcs_v3.so").resolve())
        if expected_lib not in link_line:
            print(
                "FAIL: {} {} 链接命令未引用安装库 {}: {}".format(
                    label, target, expected_lib, link_line
                )
            )
            return False
        for item in [str(source), str(project_build_dir)] + [
            str(prefix) for prefix in deps_prefixes
        ]:
            if item in link_line:
                print(
                    "FAIL: {} {} 链接命令含源码/构建/依赖路径 {}: {}".format(
                        label, target, item, link_line
                    )
                )
                return False
        for token in ("ibcs_core", "gtest", "gmock", "shim", "libzmq"):
            if token in link_line.lower():
                print(
                    "FAIL: {} {} 链接命令含禁止项 {}: {}".format(
                        label, target, token, link_line
                    )
                )
                return False
        if not check_binary_runtime(
            label, consumer_build / target, stage, deps_prefixes, source, project_build_dir
        ):
            return False
    print(
        "CASE Install.Consumer({}): C11/C++17 经 IBCS::ibcs 仅用安装前缀编译链接"
        "并运行通过（七函数精确类型绑定、角色、策略与状态码一致、宏定义 {}）".format(
            label, "匹配" if expected_defines else "为默认值"
        )
    )
    return True


def write_config_probe(path, expected_defines, cpp):
    lines = ["/* Generated T011 config probe for explicit direct-link match. */"]
    lines.append('#include "ibcs.h"')
    keyword = "static_assert" if cpp else "_Static_assert"
    for name, value in expected_defines.items():
        lines.append(
            '{}((unsigned long long)({}) == {}ULL, "{}");'.format(
                keyword, name, value, name
            )
        )
    if cpp:
        lines.append("int main()")
        null_pointer = "nullptr"
    else:
        lines.append("int main(void)")
        null_pointer = "NULL"
    lines.append("{")
    lines.append("    IBCS_CHANNEL_T *channel = {};".format(null_pointer))
    lines.append("    return (IBCS_OK == ibcsClose(&channel)) ? 0 : 1;")
    lines.append("}")
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def check_direct_link(
    label,
    source,
    stage,
    project_build_dir,
    deps_prefixes,
    cc,
    cxx,
    expected_defines,
    explicit_defines,
    workdir,
):
    define_flags = []
    if explicit_defines:
        define_flags = [
            "-D{}={}".format(name, value) for name, value in expected_defines.items()
        ]
    include_flag = "-I" + str(stage / "include")
    lib_dir = str(stage / "lib")
    probe_c = workdir / ("direct-probe-" + label + ".c")
    probe_cpp = workdir / ("direct-probe-" + label + ".cpp")
    write_config_probe(probe_c, expected_defines, cpp=False)
    write_config_probe(probe_cpp, expected_defines, cpp=True)
    jobs = (
        (cc, "-std=c11", probe_c, workdir / ("direct-probe-c-" + label)),
        (cxx, "-std=c++17", probe_cpp, workdir / ("direct-probe-cpp-" + label)),
        (
            cc,
            "-std=c11",
            source / "tests" / "contract" / "consumer" / "main.c",
            workdir / ("direct-c-" + label),
        ),
        (
            cxx,
            "-std=c++17",
            source / "tests" / "contract" / "consumer" / "main.cpp",
            workdir / ("direct-cpp-" + label),
        ),
    )
    env = clean_env()
    for compiler, std_flag, source_path, output_path in jobs:
        command = (
            [str(compiler), std_flag, "-Wall", "-Wextra", "-Wpedantic", "-Werror"]
            + define_flags
            + [include_flag, str(source_path), "-L" + lib_dir, "-libcs_v3", "-o", str(output_path)]
        )
        compile_result = run_command(command, timeout=60, env=env)
        if compile_result.returncode != 0:
            print("FAIL: {} 直接链接编译失败: {}".format(label, source_path.name))
            print(compile_result.stdout[-2000:])
            return False
        if not check_binary_runtime(
            label, output_path, stage, deps_prefixes, source, project_build_dir,
            probe=source_path in (probe_c, probe_cpp),
        ):
            return False
    print(
        "CASE Install.DirectLink({}): C11/C++17 直接链接安装库并显式匹配宏定义 {}，运行通过".format(
            label, "匹配" if explicit_defines else "使用头文件默认值"
        )
    )
    return True


def check_override_build(
    source, project_build_dir, deps_prefixes, cc, cxx, workdir, default_digest
):
    override_build = workdir / "override-build"
    stage = workdir / "stage-override"
    env = clean_env()
    configure = run_command(
        [
            "cmake",
            "-S",
            str(source),
            "-B",
            str(override_build),
            "-G",
            "Ninja",
            "-DCMAKE_BUILD_TYPE=Debug",
            "-DCMAKE_PREFIX_PATH=" + ";".join(str(prefix) for prefix in deps_prefixes),
            "-DIBCS_BUILD_TESTS=OFF",
            "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON",
        ]
        + [
            "-D{}={}".format(name, value)
            for name, value in OVERRIDE_DEFINES.items()
        ],
        timeout=180,
        env=env,
    )
    if configure.returncode != 0:
        print("FAIL: 覆盖构建配置失败:")
        print(configure.stdout[-3000:])
        return False
    build = run_command(
        ["cmake", "--build", str(override_build), "--target", "ibcs"],
        timeout=300,
        env=env,
    )
    if build.returncode != 0:
        print("FAIL: 覆盖构建失败:")
        print(build.stdout[-3000:])
        return False
    entries = read_compile_commands(override_build)
    if entries is None:
        return False
    expected_tokens = {
        "-D{}={}".format(name, value) for name, value in OVERRIDE_DEFINES.items()
    }
    for suffix in PRODUCT_SOURCES:
        matches = entries_for_suffix(entries, suffix)
        if len(matches) != 1:
            print("FAIL: 覆盖构建中 {} 编译命令数量不为 1".format(suffix))
            return False
        tokens = shlex.split(entry_command(matches[0]))
        actual_defines = {token for token in tokens if token.startswith("-DIBCS_")}
        if actual_defines != expected_tokens:
            print(
                "FAIL: 覆盖构建 {} 宏定义不符: 实际 {} 期望 {}".format(
                    suffix, sorted(actual_defines), sorted(expected_tokens)
                )
            )
            return False
    print(
        "CASE Install.OverrideBuild: core PRIVATE 与 ibcs PUBLIC 五个宏定义传播到"
        "八个产品编译单元（{}）".format(
            ", ".join("{}={}".format(name, value) for name, value in OVERRIDE_DEFINES.items())
        )
    )
    install = run_command(
        ["cmake", "--install", str(override_build), "--prefix", str(stage)],
        timeout=180,
        env=env,
    )
    if install.returncode != 0:
        print("FAIL: 覆盖构建安装失败:")
        print(install.stdout[-3000:])
        return False
    if not check_layout("override", stage, source):
        return False
    if not check_targets_file("override", stage, OVERRIDE_DEFINES):
        return False
    digest = check_library(
        "override", stage, override_build, deps_prefixes, source
    )
    if digest is None:
        return False
    if digest == default_digest:
        print("FAIL: override 安装库与默认库摘要相同，未体现配置差异")
        return False
    if not check_consumer_cmake(
        "override",
        source,
        stage,
        project_build_dir,
        deps_prefixes,
        cc,
        cxx,
        OVERRIDE_DEFINES,
        workdir,
    ):
        return False
    if not check_direct_link(
        "override",
        source,
        stage,
        project_build_dir,
        deps_prefixes,
        cc,
        cxx,
        OVERRIDE_DEFINES,
        True,
        workdir,
    ):
        return False
    return True


T025_CASES = ("local", "S01", "S02", "S03", "S04")
T025_CONFIG_KEYS = {
    "max_bytes": "IBCS_MAX_MESSAGE_BYTES",
    "sndhwm": "IBCS_SNDHWM",
    "rcvhwm": "IBCS_RCVHWM",
    "timeout_ms": "IBCS_DEFAULT_TIMEOUT_MS",
    "prefer_latest": "IBCS_RESULT_PREFER_LATEST",
}


def parse_kv_fields(text):
    """Parse whitespace separated key=value tokens into a dictionary."""
    fields = {}
    for token in text.split():
        if "=" not in token:
            return None
        key, value = token.split("=", 1)
        if key in fields:
            return None
        fields[key] = value
    return fields


def check_consumer_symbols(label, language, binary):
    """Verify one consumer executable references all seven public entries."""
    result = run_command(
        ["nm", "-D", "--undefined-only", str(binary)], timeout=30, env=clean_env()
    )
    if result.returncode != 0:
        print(
            "FAIL: {} {} 消费方未定义符号检查失败: {}".format(
                label, language, result.stdout[-1500:]
            )
        )
        return False
    symbols = set()
    for line in result.stdout.splitlines():
        parts = line.split()
        if parts:
            symbols.add(parts[-1])
    ibcs_symbols = {name for name in symbols if name.startswith("ibcs")}
    if ibcs_symbols != EXPECTED_EXPORTS:
        print(
            "FAIL: {} {} 消费方引用的公开函数不符: 实际 {} 期望 {}".format(
                label, language, sorted(ibcs_symbols), sorted(EXPECTED_EXPORTS)
            )
        )
        return False
    print(
        "CASE T025.ConsumerLinks({},{}): 消费方引用恰七个公开函数 "
        "（nm -D --undefined-only）".format(label, language)
    )
    return True


def check_t025_config(label, language, configs, expected_defines):
    """Verify runtime compile-time macro values reported by one consumer."""
    expected_values = {
        key: str(expected_defines[macro])
        for key, macro in T025_CONFIG_KEYS.items()
    }
    seen_cases = set()
    for fields in configs:
        case_name = fields.get("case")
        if case_name in T025_CASES:
            seen_cases.add(case_name)
        for key, value in expected_values.items():
            actual = fields.get(key)
            if actual != value:
                print(
                    "FAIL: {} {} 消费方 {} 宏值 {}={} 期望 {}".format(
                        label, language, case_name, key, actual, value
                    )
                )
                return False
    if seen_cases != set(T025_CASES):
        print(
            "FAIL: {} {} 消费方配置记录用例不全: {} != {}".format(
                label, language, sorted(seen_cases), sorted(T025_CASES)
            )
        )
        return False
    return True


def run_t025_consumer_suite(
    source, build_dir, binary, stage, deps_prefixes, label, lang_key, artifacts_dir
):
    """Run one installed consumer over local send and S01-S04.

    Returns a dictionary with collected paths, failure/skip counts, local
    positive result and reported compile-time config records.
    """
    info = {
        "ok_paths": set(),
        "failed": 0,
        "skipped": 0,
        "local_ok": False,
        "configs": [],
    }
    card_lib_paths = [str(build_dir)]
    for prefix in deps_prefixes:
        lib_dir = prefix / "lib"
        if lib_dir.is_dir():
            card_lib_paths.append(str(lib_dir))
    command = [
        sys.executable,
        str(source / "tests" / "support" / "run_pair.py"),
        "--bin-dir",
        str(build_dir),
        "--consumer-bin",
        str(binary),
        "--consumer-lang",
        lang_key,
        "--card-ld-library-path",
        ":".join(card_lib_paths),
    ]
    for case_name in T025_CASES:
        command.extend(["--case", case_name])
    if artifacts_dir is not None:
        command.extend(
            ["--artifacts-dir", str(Path(artifacts_dir) / label / lang_key)]
        )
    print(
        "CASE T025.Run({},{}): {}".format(
            label, lang_key, " ".join(shlex.quote(item) for item in command)
        )
    )
    result = run_command(
        command,
        timeout=300,
        env=runtime_env(stage, deps_prefixes),
        cwd=str(source),
    )
    print(result.stdout)
    reported_fail = False
    local_seen = False
    for line in result.stdout.splitlines():
        stripped = line.strip()
        if stripped.startswith("CONSUMER_PATH "):
            fields = parse_kv_fields(stripped[len("CONSUMER_PATH ") :])
            if fields is None or fields.get("lang") != lang_key:
                continue
            status = fields.get("status")
            if status == "OK":
                info["ok_paths"].add(fields.get("path"))
            elif status == "SKIPPED":
                info["skipped"] += 1
            else:
                info["failed"] += 1
                reported_fail = True
        elif stripped.startswith("CONSUMER_LOCAL "):
            fields = parse_kv_fields(stripped[len("CONSUMER_LOCAL ") :])
            if fields is None or fields.get("lang") != lang_key:
                continue
            local_seen = True
            status = fields.get("status")
            if status == "OK" and fields.get("bytes") == "4":
                info["local_ok"] = True
            elif status == "SKIPPED":
                info["skipped"] += 1
            else:
                info["failed"] += 1
                reported_fail = True
        elif stripped.startswith("CONSUMER_CONFIG "):
            fields = parse_kv_fields(stripped[len("CONSUMER_CONFIG ") :])
            if fields is not None and fields.get("lang") == lang_key:
                info["configs"].append(fields)
    if result.returncode != 0 and not reported_fail:
        info["failed"] += 1
    if not local_seen:
        print(
            "FAIL: {} {} 消费方缺少本地配对发送结果".format(label, lang_key)
        )
        info["failed"] += 1
    return info


def write_t025_artifacts(artifacts_dir, stages, workdir, deps_prefixes):
    """Save clean install, symbol, loader and compile details for evidence."""
    art = Path(artifacts_dir).resolve()
    art.mkdir(parents=True, exist_ok=True)
    for label, stage in stages.items():
        (art / "install-files-{}.txt".format(label)).write_text(
            "\n".join(relative_files(stage)) + "\n", encoding="utf-8"
        )
        nm = run_command(
            ["nm", "-D", "--defined-only", str(stage / "lib" / "libibcs_v3.so")],
            timeout=30,
            env=clean_env(),
        )
        (art / "exports-{}.txt".format(label)).write_text(
            nm.stdout, encoding="utf-8"
        )
        for language, target in (
            ("c11", "ibcs_consumer_c"),
            ("cpp", "ibcs_consumer_cpp"),
        ):
            binary = workdir / ("consumer-" + label) / target
            ldd = run_command(
                ["ldd", str(binary)],
                timeout=30,
                env=runtime_env(stage, deps_prefixes),
            )
            (art / "ldd-{}-{}.txt".format(label, language)).write_text(
                ldd.stdout, encoding="utf-8"
            )
            symbols = run_command(
                ["nm", "-D", "--undefined-only", str(binary)],
                timeout=30,
                env=clean_env(),
            )
            (art / "consumer-symbols-{}-{}.txt".format(label, language)).write_text(
                symbols.stdout, encoding="utf-8"
            )
        compile_path = workdir / ("consumer-" + label) / "compile_commands.json"
        if compile_path.is_file():
            shutil.copyfile(
                str(compile_path),
                str(art / "compile-commands-{}.json".format(label)),
            )


def run_t025(source, build_dir, deps_prefixes, cc, cxx, artifacts_dir):
    """T025: clean-tree consumers over local send and four main scenarios."""
    if artifacts_dir:
        artifacts_dir = str(Path(artifacts_dir).resolve())
    expected_paths = {"S01", "S02", "S03", "S04"}
    ok_sets = {}
    failed = 0
    skipped = 0
    local_ok = {}
    with tempfile.TemporaryDirectory(prefix="ibcs-t025-") as tmp:
        workdir = Path(tmp)
        stage_default = workdir / "stage-default"
        if stage_default.exists():
            print("FAIL: 安装前缀不是全新目录")
            return 1
        install = run_command(
            ["cmake", "--install", str(build_dir), "--prefix", str(stage_default)],
            timeout=180,
            env=clean_env(),
        )
        if install.returncode != 0:
            print("FAIL: 安装默认构建失败:")
            print(install.stdout[-3000:])
            return 1
        if not check_layout("default", stage_default, source):
            return 1
        if not check_targets_file("default", stage_default, {}):
            return 1
        default_digest = check_library(
            "default", stage_default, build_dir, deps_prefixes, source
        )
        if default_digest is None:
            return 1
        if not check_consumer_cmake(
            "default",
            source,
            stage_default,
            build_dir,
            deps_prefixes,
            cc,
            cxx,
            {},
            workdir,
        ):
            return 1
        if not check_direct_link(
            "default",
            source,
            stage_default,
            build_dir,
            deps_prefixes,
            cc,
            cxx,
            DEFAULT_DEFINES,
            False,
            workdir,
        ):
            return 1
        if not check_override_build(
            source, build_dir, deps_prefixes, cc, cxx, workdir, default_digest
        ):
            return 1
        stages = {
            "default": stage_default,
            "override": workdir / "stage-override",
        }
        defines = {"default": DEFAULT_DEFINES, "override": OVERRIDE_DEFINES}
        binaries = {}
        for label in ("default", "override"):
            for language, target in (
                ("c11", "ibcs_consumer_c"),
                ("cpp", "ibcs_consumer_cpp"),
            ):
                binary = workdir / ("consumer-" + label) / target
                binaries[(label, language)] = binary
                if not check_consumer_symbols(label, language, binary):
                    return 1
        if artifacts_dir:
            write_t025_artifacts(
                artifacts_dir,
                stages,
                workdir,
                deps_prefixes,
            )
        configs = []
        for label in ("default", "override"):
            for lang_key in ("c11", "cpp"):
                info = run_t025_consumer_suite(
                    source,
                    build_dir,
                    binaries[(label, lang_key)],
                    stages[label],
                    deps_prefixes,
                    label,
                    lang_key,
                    artifacts_dir,
                )
                print(
                    "CASE T025.InstallTree({},{}): paths={} local={} "
                    "failed={} skipped={}".format(
                        label,
                        lang_key,
                        sorted(info["ok_paths"]),
                        "OK" if info["local_ok"] else "MISSING",
                        info["failed"],
                        info["skipped"],
                    )
                )
                if not check_t025_config(
                    label, lang_key, info["configs"], defines[label]
                ):
                    info["failed"] += 1
                ok_sets[(label, lang_key)] = info["ok_paths"]
                failed += info["failed"]
                skipped += info["skipped"]
                local_ok[(label, lang_key)] = info["local_ok"]
                configs.extend(info["configs"])
        paths_c = (
            ok_sets[("default", "c11")] & ok_sets[("override", "c11")]
        )
        paths_cpp = (
            ok_sets[("default", "cpp")] & ok_sets[("override", "cpp")]
        )
        print(
            "CASE Consumer.Paths: paths_c={} paths_cpp={} failed={} "
            "skipped={}".format(
                sorted(paths_c), sorted(paths_cpp), failed, skipped
            )
        )
        try:
            assert paths_c == {"S01", "S02", "S03", "S04"}, (
                "paths_c={}".format(sorted(paths_c))
            )
            assert paths_cpp == {"S01", "S02", "S03", "S04"}, (
                "paths_cpp={}".format(sorted(paths_cpp))
            )
            assert failed == 0, "failed={}".format(failed)
            assert skipped == 0, "skipped={}".format(skipped)
            assert all(local_ok.values()), "local send missing: {}".format(
                local_ok
            )
        except AssertionError as exc:
            print("FAIL: Consumer.Paths: {}".format(exc))
            return 1
        if artifacts_dir:
            art = Path(artifacts_dir).resolve()
            (art / "consumer-paths.txt").write_text(
                "paths_c={}\npaths_cpp={}\nfailed={}\nskipped={}\n"
                "local_ok={}\n".format(
                    sorted(paths_c),
                    sorted(paths_cpp),
                    failed,
                    skipped,
                    local_ok,
                ),
                encoding="utf-8",
            )
    print("PASS: T025 安装消费方四场景与回归")
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", default=str(REPO_ROOT))
    parser.add_argument("--build-dir", default=None)
    parser.add_argument("--deps-prefix", default=None)
    parser.add_argument("--cc", default=os.environ.get("CC", "cc"))
    parser.add_argument("--cxx", default=os.environ.get("CXX", "c++"))
    parser.add_argument("--t025", action="store_true")
    parser.add_argument("--t025-artifacts", default=None)
    args = parser.parse_args()
    source = Path(args.source).resolve()
    if not args.build_dir:
        print("FAIL: 必须指定 --build-dir")
        return 1
    build_dir = Path(args.build_dir).resolve()
    if not (build_dir / "CMakeCache.txt").is_file():
        print("FAIL: 构建目录未配置: {}".format(build_dir))
        return 1
    if not (build_dir / "libibcs_v3.so").is_file():
        print("FAIL: 构建目录缺少 libibcs_v3.so: {}".format(build_dir))
        return 1
    deps_prefixes = resolve_prefixes(args.deps_prefix, build_dir)
    cc = Path(args.cc).resolve() if Path(args.cc).exists() else args.cc
    cxx = Path(args.cxx).resolve() if Path(args.cxx).exists() else args.cxx

    if args.t025:
        return run_t025(
            source, build_dir, deps_prefixes, cc, cxx, args.t025_artifacts
        )

    with tempfile.TemporaryDirectory(prefix="ibcs-install-") as tmp:
        workdir = Path(tmp)
        stage_default = workdir / "stage-default"
        if stage_default.exists():
            print("FAIL: 安装前缀不是全新目录")
            return 1
        install = run_command(
            ["cmake", "--install", str(build_dir), "--prefix", str(stage_default)],
            timeout=180,
            env=clean_env(),
        )
        if install.returncode != 0:
            print("FAIL: 安装默认构建失败:")
            print(install.stdout[-3000:])
            return 1
        if not check_layout("default", stage_default, source):
            return 1
        if not check_targets_file("default", stage_default, {}):
            return 1
        default_digest = check_library(
            "default", stage_default, build_dir, deps_prefixes, source
        )
        if default_digest is None:
            return 1
        if not check_consumer_cmake(
            "default",
            source,
            stage_default,
            build_dir,
            deps_prefixes,
            cc,
            cxx,
            {},
            workdir,
        ):
            return 1
        if not check_direct_link(
            "default",
            source,
            stage_default,
            build_dir,
            deps_prefixes,
            cc,
            cxx,
            DEFAULT_DEFINES,
            False,
            workdir,
        ):
            return 1
        if not check_override_build(
            source, build_dir, deps_prefixes, cc, cxx, workdir, default_digest
        ):
            return 1
    print("PASS: T011 安装与独立链接")
    return 0


if __name__ == "__main__":
    sys.exit(main())
