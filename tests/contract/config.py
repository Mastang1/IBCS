#!/usr/bin/env python3
"""T002 公开头与预处理配置：Config.ZeroOverride 与配置矩阵。

断言：
- C11 与 C++17 包含公开头时，默认值与覆盖值（首次包含前定义、命令行 -D）一致，
  C++ 的 M7 常量与宏一致。
- 合法域边界：M 38..2147483647、SNDHWM/RCVHWM 1..2147483646、
  DEFAULT_TIMEOUT_MS 0..4294967295、RESULT_PREFER_LATEST 0/1。
- 策略 2、未定义标识符及 HWM 表达式 2 & 1 编译失败且诊断为 ibcs_config.h 配置检查；
  缺失头文件不能算负例成功。
- CMake 缓存变量按非空字符串传播（含显式 0）；显式 0 专用编译单元经 GTest 运行通过。
- 仅覆盖 IBCS_DEFAULT_TIMEOUT_MS=0 的独立 CMake 构建保留该值并传播到全部
  产品编译单元，策略仍为默认值且不误建策略/超时同时为 0 的覆盖目标。

用法：
  python3 tests/contract/config.py --source REPO --prefix HOST_DEPS [--cc CC] [--cxx CXX]

仅使用 Python 标准库。
"""
from pathlib import Path
import argparse
import json
import os
import subprocess
import sys
import tempfile

REPO_ROOT = Path(__file__).resolve().parents[2]

DEFAULTS = (
    ("IBCS_MAX_MESSAGE_BYTES", 4 * 1024 * 1024),
    ("IBCS_SNDHWM", 4),
    ("IBCS_RCVHWM", 4),
    ("IBCS_DEFAULT_TIMEOUT_MS", 1000),
    ("IBCS_RESULT_PREFER_LATEST", 1),
)

ERROR_MESSAGES = {
    "IBCS_MAX_MESSAGE_BYTES": "IBCS_MAX_MESSAGE_BYTES outside 38..2147483647",
    "IBCS_SNDHWM": "IBCS HWM outside 1..2147483646",
    "IBCS_RCVHWM": "IBCS HWM outside 1..2147483646",
    "IBCS_DEFAULT_TIMEOUT_MS": "Invalid IBCS_DEFAULT_TIMEOUT_MS",
    "IBCS_RESULT_PREFER_LATEST": "IBCS_RESULT_PREFER_LATEST must be 0 or 1",
}

# 边界矩阵：宏 -> ((覆盖值, 是否合法), ...)。大值只编译。
BOUNDARY_MATRIX = (
    ("IBCS_MAX_MESSAGE_BYTES", ((37, False), (38, True), (2147483647, True), (2147483648, False))),
    ("IBCS_SNDHWM", ((0, False), (1, True), (2147483646, True), (2147483647, False))),
    ("IBCS_RCVHWM", ((0, False), (1, True), (2147483646, True), (2147483647, False))),
    ("IBCS_DEFAULT_TIMEOUT_MS", ((0, True), (4294967295, True), (4294967296, False))),
    ("IBCS_RESULT_PREFER_LATEST", ((0, True), (1, True), (2, False))),
)

# 合法表达式，按宏的合法域保留。
EXPRESSION_CASES = (
    ("IBCS_MAX_MESSAGE_BYTES", "(5U * 1024U * 1024U)", 5 * 1024 * 1024),
    ("IBCS_SNDHWM", "(2 + 2)", 4),
    ("IBCS_DEFAULT_TIMEOUT_MS", "(1000U + 0U)", 1000),
    ("IBCS_RESULT_PREFER_LATEST", "(1 - 1)", 0),
)

# 必须拒绝的特殊输入：宏、原始覆盖文本、预期诊断消息。
SPECIAL_REJECTS = (
    ("IBCS_SNDHWM", "2 & 1", "IBCS HWM outside 1..2147483646"),
    ("IBCS_RCVHWM", "2 & 1", "IBCS HWM outside 1..2147483646"),
    ("IBCS_SNDHWM", "IBCS_UNDEFINED_HWM", "IBCS HWM outside 1..2147483646"),
    ("IBCS_MAX_MESSAGE_BYTES", "IBCS_UNDEFINED_M", "IBCS_MAX_MESSAGE_BYTES outside 38..2147483647"),
)

# 小值运行核对两语言一致；超过此值只编译。
RUN_VALUE_LIMIT = 1024

PRINT_SOURCE = """#include "ibcs.h"
#include <stdio.h>
int main(void) {
    printf("%llu %d %d %llu %d\\n",
           (unsigned long long)(IBCS_MAX_MESSAGE_BYTES),
           (int)(IBCS_SNDHWM), (int)(IBCS_RCVHWM),
           (unsigned long long)(IBCS_DEFAULT_TIMEOUT_MS),
           (int)(IBCS_RESULT_PREFER_LATEST));
    return 0;
}
"""


def run_command(command, timeout=120, cwd=None, env=None):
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


def assert_source(language, expected, define_lines=(), include_config_header=False):
    keyword = "static_assert" if language == "cxx" else "_Static_assert"
    lines = list(define_lines)
    lines.append('#include "ibcs.h"')
    if include_config_header:
        lines.append('#include "config.hpp"')
    for name, value in expected:
        lines.append('{}(({}) == {}ULL, "{}");'.format(keyword, name, value, name))
    if include_config_header:
        lines.append(
            "static_assert(ibcs::internal::IBCS_CONFIG_MAX_MESSAGE_BYTES == "
            'static_cast<std::uint32_t>(IBCS_MAX_MESSAGE_BYTES), "M7 M");'
        )
        lines.append(
            'static_assert(ibcs::internal::IBCS_CONFIG_SNDHWM == '
            'static_cast<std::uint32_t>(IBCS_SNDHWM), "M7 SNDHWM");'
        )
        lines.append(
            'static_assert(ibcs::internal::IBCS_CONFIG_RCVHWM == '
            'static_cast<std::uint32_t>(IBCS_RCVHWM), "M7 RCVHWM");'
        )
    return "\n".join(lines) + "\n"


def expected_print(expected):
    values = dict(expected)
    return "{} {} {} {} {}".format(
        values["IBCS_MAX_MESSAGE_BYTES"],
        values["IBCS_SNDHWM"],
        values["IBCS_RCVHWM"],
        values["IBCS_DEFAULT_TIMEOUT_MS"],
        values["IBCS_RESULT_PREFER_LATEST"],
    )


def define_text(define_lines):
    return "".join(line + "\n" for line in define_lines)


def compile_source(
    workdir, compiler, language, source, include_dirs, defines=(), execute=False, name="check"
):
    suffix = ".c" if language == "c" else ".cpp"
    source_path = Path(workdir) / (name + suffix)
    source_path.write_text(source, encoding="utf-8")
    command = [compiler, "-std=c11" if language == "c" else "-std=c++17"]
    for include_dir in include_dirs:
        command.append("-I" + str(include_dir))
    for macro, value in defines:
        command.append("-D{}={}".format(macro, value))
    if execute:
        binary = Path(workdir) / (name + ".out")
        command += [str(source_path), "-o", str(binary)]
        result = run_command(command, timeout=60)
        if result.returncode != 0:
            return result
        return run_command([str(binary)], timeout=30)
    command.append("-fsyntax-only")
    command.append(str(source_path))
    return run_command(command, timeout=60)


def negative_rejected(result, expected_message):
    if result.returncode == 0:
        return "编译意外成功"
    output = result.stdout
    if "No such file or directory" in output:
        return "失败原因是缺失头文件"
    if expected_message not in output:
        return "缺少预期诊断: {}".format(expected_message)
    return None


def include_dirs_for(args):
    return [args.source / "include", args.source / "src"]


def check_defaults(args, workdir):
    include_dirs = include_dirs_for(args)
    expected = list(DEFAULTS)
    outputs = {}
    for language, compiler in (("c", args.cc), ("cxx", args.cxx)):
        source = assert_source(language, expected, include_config_header=(language == "cxx"))
        result = compile_source(
            workdir, compiler, language, source, include_dirs, name="default-" + language
        )
        if result.returncode != 0:
            print("FAIL: 默认配置编译失败（{}）".format(language))
            print(result.stdout[-2000:])
            return False
        run = compile_source(
            workdir,
            compiler,
            language,
            PRINT_SOURCE,
            include_dirs,
            execute=True,
            name="print-default-" + language,
        )
        if run.returncode != 0:
            print("FAIL: 默认配置运行失败（{}）".format(language))
            print(run.stdout[-2000:])
            return False
        outputs[language] = run.stdout.strip()
    expected_text = expected_print(expected)
    if outputs["c"] != expected_text or outputs["cxx"] != expected_text:
        print(
            "FAIL: 默认值两语言不一致或与设计不符: c={} cxx={} expect={}".format(
                outputs["c"], outputs["cxx"], expected_text
            )
        )
        return False
    print("CASE Config.Defaults: C11/C++17 默认值一致 {}（M7 常量一致）".format(expected_text))
    return True


def check_matrix(args, workdir):
    include_dirs = include_dirs_for(args)
    defaults = dict(DEFAULTS)
    groups = 0
    for macro, values in BOUNDARY_MATRIX:
        for value, legal in values:
            for mechanism in ("define", "commandline"):
                verdicts = {}
                for language, compiler in (("c", args.cc), ("cxx", args.cxx)):
                    if mechanism == "define":
                        define_lines = ["#define {} {}".format(macro, value)]
                        defines = []
                    else:
                        define_lines = []
                        defines = [(macro, value)]
                    stem = "matrix-{}-{}-{}-{}".format(macro, value, mechanism, language)
                    if legal:
                        expected = [
                            (name, value if name == macro else default)
                            for name, default in DEFAULTS
                        ]
                        source = assert_source(
                            language, expected, define_lines, include_config_header=(language == "cxx")
                        )
                        result = compile_source(
                            workdir, compiler, language, source, include_dirs, defines, name=stem
                        )
                        ok = result.returncode == 0
                        if ok and (value == defaults[macro] or value <= RUN_VALUE_LIMIT):
                            program = define_text(define_lines) + PRINT_SOURCE
                            run = compile_source(
                                workdir,
                                compiler,
                                language,
                                program,
                                include_dirs,
                                defines,
                                execute=True,
                                name="run-" + stem,
                            )
                            ok = (
                                run.returncode == 0
                                and run.stdout.strip() == expected_print(expected)
                            )
                            if not ok:
                                print(run.stdout[-1500:])
                        if not ok:
                            print(
                                "FAIL: 合法边界未通过 {}={} ({}/{}): exit {}".format(
                                    macro, value, mechanism, language, result.returncode
                                )
                            )
                            print(result.stdout[-1500:])
                            return False
                        verdicts[language] = True
                    else:
                        source = assert_source(
                            language,
                            [(name, defaults[name]) for name, _ in DEFAULTS],
                            define_lines,
                            include_config_header=(language == "cxx"),
                        )
                        result = compile_source(
                            workdir, compiler, language, source, include_dirs, defines, name=stem
                        )
                        reason = negative_rejected(result, ERROR_MESSAGES[macro])
                        if reason is not None:
                            print(
                                "FAIL: 非法边界未被正确拒绝 {}={} ({}/{}): {}".format(
                                    macro, value, mechanism, language, reason
                                )
                            )
                            print(result.stdout[-1500:])
                            return False
                        verdicts[language] = False
                if verdicts["c"] != verdicts["cxx"]:
                    print(
                        "FAIL: 两语言判定不一致 {}={} ({})".format(macro, value, mechanism)
                    )
                    return False
                groups += 1
    print(
        "CASE Config.Matrix: 边界矩阵 {} 组（M 37/38/2147483647/2147483648，"
        "收发 HWM 0/1/2147483646/2147483647，超时 0/4294967295/4294967296，"
        "策略 0/1/2；两种覆盖方式，C11/C++17 一致）".format(groups)
    )
    return True


def check_expressions(args, workdir):
    include_dirs = include_dirs_for(args)
    for macro, expression, value in EXPRESSION_CASES:
        expected = [
            (name, value if name == macro else default) for name, default in DEFAULTS
        ]
        for mechanism in ("define", "commandline"):
            for language, compiler in (("c", args.cc), ("cxx", args.cxx)):
                if mechanism == "define":
                    define_lines = ["#define {} {}".format(macro, expression)]
                    defines = []
                else:
                    define_lines = []
                    defines = [(macro, expression)]
                source = assert_source(
                    language, expected, define_lines, include_config_header=(language == "cxx")
                )
                result = compile_source(
                    workdir,
                    compiler,
                    language,
                    source,
                    include_dirs,
                    defines,
                    name="expr-{}-{}".format(macro, mechanism),
                )
                if result.returncode != 0:
                    print(
                        "FAIL: 合法表达式被拒绝 {}={} ({}/{})".format(
                            macro, expression, mechanism, language
                        )
                    )
                    print(result.stdout[-1500:])
                    return False
    print("CASE Config.Expressions: 合法覆盖表达式在 C11/C++17 与两种覆盖方式下编译通过")
    return True


def check_special_rejects(args, workdir):
    include_dirs = include_dirs_for(args)
    defaults = list(DEFAULTS)
    for macro, raw, message in SPECIAL_REJECTS:
        for mechanism in ("define", "commandline"):
            for language, compiler in (("c", args.cc), ("cxx", args.cxx)):
                if mechanism == "define":
                    define_lines = ["#define {} {}".format(macro, raw)]
                    defines = []
                else:
                    define_lines = []
                    defines = [(macro, raw)]
                source = assert_source(
                    language, defaults, define_lines, include_config_header=(language == "cxx")
                )
                result = compile_source(
                    workdir,
                    compiler,
                    language,
                    source,
                    include_dirs,
                    defines,
                    name="reject-{}-{}".format(macro, mechanism),
                )
                reason = negative_rejected(result, message)
                if reason is not None:
                    print(
                        "FAIL: 特殊非法输入未被正确拒绝 {}={} ({}/{}): {}".format(
                            macro, raw, mechanism, language, reason
                        )
                    )
                    print(result.stdout[-1500:])
                    return False
    print("CASE Config.Reject: 未定义标识符及 HWM 表达式 2 & 1 按配置诊断被拒绝（C11/C++17 一致）")
    return True


def check_missing_header(args, workdir):
    source = assert_source("c", list(DEFAULTS))
    result = compile_source(
        workdir, args.cc, "c", source, include_dirs=(), name="missing-header"
    )
    if result.returncode == 0:
        print("FAIL: 无 include 路径时竟然编译成功")
        return False
    output = result.stdout
    if "No such file or directory" not in output or "ibcs.h" not in output:
        print("FAIL: 无 include 路径失败原因不是缺失头文件")
        print(output[-1500:])
        return False
    if negative_rejected(result, ERROR_MESSAGES["IBCS_MAX_MESSAGE_BYTES"]) is None:
        print("FAIL: 缺失头文件被误判为配置负例成功")
        return False
    print("CASE Config.MissingHeader: 缺失头文件编译失败且不计为配置负例")
    return True


def check_zero_override_direct(args, workdir):
    include_dirs = include_dirs_for(args)
    zero_macros = ("IBCS_RESULT_PREFER_LATEST", "IBCS_DEFAULT_TIMEOUT_MS")
    expected = [(name, 0 if name in zero_macros else default) for name, default in DEFAULTS]
    for mechanism in ("define", "commandline"):
        for language, compiler in (("c", args.cc), ("cxx", args.cxx)):
            if mechanism == "define":
                define_lines = [
                    "#define IBCS_RESULT_PREFER_LATEST 0",
                    "#define IBCS_DEFAULT_TIMEOUT_MS 0",
                ]
                defines = []
            else:
                define_lines = []
                defines = [("IBCS_RESULT_PREFER_LATEST", 0), ("IBCS_DEFAULT_TIMEOUT_MS", 0)]
            source = assert_source(
                language, expected, define_lines, include_config_header=(language == "cxx")
            )
            result = compile_source(
                workdir,
                compiler,
                language,
                source,
                include_dirs,
                defines,
                name="zero-{}-{}".format(language, mechanism),
            )
            if result.returncode != 0:
                print("FAIL: 显式 0 覆盖编译失败（{} / {}）".format(language, mechanism))
                print(result.stdout[-2000:])
                return False
            program = define_text(define_lines) + PRINT_SOURCE
            run = compile_source(
                workdir,
                compiler,
                language,
                program,
                include_dirs,
                defines,
                execute=True,
                name="print-zero-{}-{}".format(language, mechanism),
            )
            if run.returncode != 0 or run.stdout.strip() != expected_print(expected):
                print(
                    "FAIL: 显式 0 覆盖运行值不符（{} / {}）: {}".format(
                        language, mechanism, run.stdout.strip()
                    )
                )
                return False
    print("CASE Config.ZeroOverride: 显式 0 覆盖在 C11/C++17 与两种覆盖方式下静态断言与运行值一致")
    return True


def check_cmake_override(args, workdir):
    build_dir = Path(workdir) / "cmake-override"
    env = os.environ.copy()
    env.pop("CMAKE_PREFIX_PATH", None)
    configure = run_command(
        [
            "cmake",
            "-S",
            str(args.source),
            "-B",
            str(build_dir),
            "-G",
            "Ninja",
            "-DCMAKE_BUILD_TYPE=Debug",
            "-DCMAKE_PREFIX_PATH=" + str(args.prefix),
            "-DIBCS_BUILD_TESTS=ON",
            "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON",
            "-DIBCS_MAX_MESSAGE_BYTES=38",
            "-DIBCS_SNDHWM=1",
            "-DIBCS_RCVHWM=2147483646",
            "-DIBCS_DEFAULT_TIMEOUT_MS=0",
            "-DIBCS_RESULT_PREFER_LATEST=0",
        ],
        timeout=180,
        env=env,
    )
    if configure.returncode != 0:
        print("FAIL: CMake 覆盖配置失败")
        print(configure.stdout[-3000:])
        return False
    build = run_command(
        ["cmake", "--build", str(build_dir), "--target", "ibcs_config_override_tests"],
        timeout=180,
    )
    if build.returncode != 0:
        print("FAIL: 显式 0 覆盖编译单元构建失败")
        print(build.stdout[-3000:])
        return False
    compile_commands_path = build_dir / "compile_commands.json"
    try:
        entries = json.loads(compile_commands_path.read_text(encoding="utf-8"))
    except (OSError, ValueError) as exc:
        print("FAIL: 无法读取 compile_commands.json: {}".format(exc))
        return False
    entry = None
    for item in entries:
        if str(item.get("file", "")).replace("\\", "/").endswith("tests/unit/config.cpp"):
            entry = item
            break
    if entry is None:
        print("FAIL: compile_commands.json 中没有 tests/unit/config.cpp")
        return False
    command_text = entry.get("command") or " ".join(entry.get("arguments", []))
    expected_flags = [
        "-DIBCS_MAX_MESSAGE_BYTES=38",
        "-DIBCS_SNDHWM=1",
        "-DIBCS_RCVHWM=2147483646",
        "-DIBCS_DEFAULT_TIMEOUT_MS=0",
        "-DIBCS_RESULT_PREFER_LATEST=0",
    ]
    missing = [flag for flag in expected_flags if flag not in command_text]
    if missing:
        print("FAIL: CMake 未按非空字符串传播编译定义（缺 {}）: {}".format(missing, command_text))
        return False
    binary = build_dir / "ibcs_config_override_tests"
    run = run_command([str(binary), "--gtest_filter=Config.ZeroOverride"], cwd=str(build_dir))
    if (
        run.returncode != 0
        or "[  PASSED  ] 1 test." not in run.stdout
        or "SKIPPED" in run.stdout
        or "DISABLED" in run.stdout
    ):
        print("FAIL: Config.ZeroOverride GTest 未通过（exit {}）".format(run.returncode))
        print(run.stdout[-3000:])
        return False
    print("CASE Config.CMakeOverride: 缓存变量含显式 0 传播为编译定义，Config.ZeroOverride GTest 通过")
    return True


def check_timeout_zero_cmake(args, workdir):
    build_dir = Path(workdir) / "timeout-zero-cmake"
    env = os.environ.copy()
    env.pop("CMAKE_PREFIX_PATH", None)
    configure = run_command(
        [
            "cmake",
            "-S",
            str(args.source),
            "-B",
            str(build_dir),
            "-G",
            "Ninja",
            "-DCMAKE_BUILD_TYPE=Debug",
            "-DCMAKE_PREFIX_PATH=" + str(args.prefix),
            "-DIBCS_BUILD_TESTS=ON",
            "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON",
            "-DIBCS_DEFAULT_TIMEOUT_MS=0",
        ],
        timeout=180,
        env=env,
    )
    if configure.returncode != 0:
        print("FAIL: 仅显式超时 0 的 CMake 配置失败")
        print(configure.stdout[-3000:])
        return False
    try:
        cache_text = (build_dir / "CMakeCache.txt").read_text(
            encoding="utf-8", errors="replace"
        )
    except OSError as exc:
        print("FAIL: 无法读取超时 0 构建缓存: {}".format(exc))
        return False
    cache_values = {}
    for line in cache_text.splitlines():
        if ":" in line and "=" in line:
            key = line.split(":", 1)[0]
            cache_values[key] = line.split("=", 1)[1].strip()
    if cache_values.get("IBCS_DEFAULT_TIMEOUT_MS") != "0":
        print(
            "FAIL: 显式超时 0 未保留在 CMake 缓存: {!r}".format(
                cache_values.get("IBCS_DEFAULT_TIMEOUT_MS")
            )
        )
        return False
    if cache_values.get("IBCS_RESULT_PREFER_LATEST") != "":
        print(
            "FAIL: 仅覆盖超时 0 时策略缓存应保持空默认值: {!r}".format(
                cache_values.get("IBCS_RESULT_PREFER_LATEST")
            )
        )
        return False
    compile_commands_path = build_dir / "compile_commands.json"
    try:
        entries = json.loads(
            compile_commands_path.read_text(encoding="utf-8")
        )
    except (OSError, ValueError) as exc:
        print("FAIL: 无法读取仅超时 0 构建的 compile_commands.json: {}".format(exc))
        return False
    required_suffixes = (
        "src/api.cpp",
        "src/channel.cpp",
        "src/transport.cpp",
        "src/stream_queue.cpp",
        "src/context.cpp",
        "src/endpoint.cpp",
        "src/deadline.cpp",
    )
    found = {suffix: 0 for suffix in required_suffixes}
    for item in entries:
        file_path = str(item.get("file", "")).replace("\\", "/")
        command_text = item.get("command") or " ".join(
            item.get("arguments", [])
        )
        for suffix in required_suffixes:
            if file_path.endswith(suffix):
                found[suffix] += 1
                if "-DIBCS_DEFAULT_TIMEOUT_MS=0" not in command_text:
                    print(
                        "FAIL: {} 编译命令缺少显式超时 0 定义: {}".format(
                            suffix, command_text
                        )
                    )
                    return False
                if "-DIBCS_RESULT_PREFER_LATEST" in command_text:
                    print(
                        "FAIL: {} 未改策略却出现策略编译定义: {}".format(
                            suffix, command_text
                        )
                    )
                    return False
    missing = [suffix for suffix, count in found.items() if count == 0]
    if missing:
        print("FAIL: compile_commands.json 缺少产品编译单元 {}".format(missing))
        return False
    build = run_command(
        ["cmake", "--build", str(build_dir), "--target", "ibcs"],
        timeout=180,
    )
    if build.returncode != 0:
        print("FAIL: 显式超时 0 构建 ibcs 失败")
        print(build.stdout[-3000:])
        return False
    try:
        ninja_text = (build_dir / "build.ninja").read_text(
            encoding="utf-8", errors="replace"
        )
    except OSError as exc:
        print("FAIL: 无法读取 build.ninja: {}".format(exc))
        return False
    if "ibcs_config_override_tests" in ninja_text:
        print("FAIL: 仅超时 0 时误定义了策略/超时同时为 0 的覆盖目标")
        return False
    print(
        "CASE Config.TimeoutZero: 仅显式 IBCS_DEFAULT_TIMEOUT_MS=0 保留并传播到"
        " 7 个产品编译单元，策略仍为默认值"
    )
    return True


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", default=str(REPO_ROOT))
    parser.add_argument(
        "--prefix",
        default=os.environ.get("HOST_DEPS", str(REPO_ROOT / "build/verify/_deps/prefix")),
    )
    parser.add_argument("--cc", default=os.environ.get("CC", "cc"))
    parser.add_argument("--cxx", default=os.environ.get("CXX", "c++"))
    args = parser.parse_args()
    args.source = Path(args.source).resolve()

    with tempfile.TemporaryDirectory(prefix="ibcs-config-") as tmp:
        workdir = Path(tmp)
        checks = [
            lambda: check_defaults(args, workdir),
            lambda: check_matrix(args, workdir),
            lambda: check_expressions(args, workdir),
            lambda: check_special_rejects(args, workdir),
            lambda: check_missing_header(args, workdir),
            lambda: check_zero_override_direct(args, workdir),
            lambda: check_cmake_override(args, workdir),
            lambda: check_timeout_zero_cmake(args, workdir),
        ]
        for check in checks:
            if not check():
                print("FAIL: T002 公开头与预处理配置未通过")
                return 1
    print("PASS: T002 公开头与预处理配置")
    return 0


if __name__ == "__main__":
    sys.exit(main())
