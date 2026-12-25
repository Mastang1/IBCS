#!/usr/bin/env python3
"""T013 容量边界与多帧污染：Frame 边界用例驱动与构建核对。

断言：
- 依据 CMAKE 缓存识别当前树的消息上限 M；M=38 的最小限额树必须包含
  Frame.MinimumHandshake，并在产品与边界测试编译单元中生效
  -DIBCS_MAX_MESSAGE_BYTES=38；独立 peer 不受该上限约束。
- 默认树按当前 M 运行通用 0、M、M+1 与多帧边界用例。
- GTest 列表与预期用例名、数量完全一致；直接运行该测试二进制（不嵌套调用
  ctest 或 verify.sh），退出码为 0 且所有用例均执行并通过，无跳过或禁用。
- 外层 CTest 负责调度本脚本；本脚本不在同一测试内递归启动自身。

用法：
  python3 tests/contract/small_limit.py --build-dir BUILD --binary BINARY

仅使用 Python 标准库。
"""
from pathlib import Path
import argparse
import subprocess
import sys

REPO_ROOT = Path(__file__).resolve().parents[2]

COMMON_TESTS = (
    "Frame.MoreFirst",
    "Frame.PartialFirstWait",
    "Frame.StreamSizes",
    "Frame.RpcClientSizes",
    "Frame.RpcServerSizes",
    "Frame.TooSmallConsumes",
)
MINIMUM_TESTS = (
    "Frame.MinimumHandshake",
)
REQUIRED_OBJECT_SUFFIXES = (
    "/ibcs_core.dir/stream_queue.cpp.o",
    "/ibcs_core.dir/transport.cpp.o",
    "/ibcs_core.dir/channel.cpp.o",
    "/ibcs_api.dir/api.cpp.o",
    "/ibcs_integration_tests.dir/integration/frame.cpp.o",
)
PEER_OBJECT_SUFFIX = "/ibcs_peer.dir/tools/peer.cpp.o"
RUN_PREFIX = "[ RUN      ] "
OK_PREFIX = "[       OK ] "
FAILED_PREFIX = "[  FAILED  ] "


def run_command(command, timeout=120, cwd=None):
    """Run one command and merge output for logging and diagnostics."""
    try:
        return subprocess.run(
            command,
            cwd=cwd,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            encoding="utf-8",
            errors="replace",
            timeout=timeout,
        )
    except (OSError, subprocess.TimeoutExpired) as exc:
        return subprocess.CompletedProcess(
            command, 1, "command failed: {}\n".format(exc)
        )


def parse_cmake_cache(path):
    """Return cache entries as name -> value strings."""
    values = {}
    try:
        text = Path(path).read_text(encoding="utf-8", errors="replace")
    except OSError as exc:
        print("FAIL: 无法读取 CMakeCache.txt: {}".format(exc))
        return None
    for line in text.splitlines():
        if not line or line.startswith("#") or line.startswith("//"):
            continue
        if "=" not in line:
            continue
        name_type, value = line.split("=", 1)
        name = name_type.split(":", 1)[0]
        values[name] = value
    return values


def parse_build_defines(path):
    """Return target -> DEFINES value from build.ninja."""
    defines = {}
    try:
        text = Path(path).read_text(encoding="utf-8", errors="replace")
    except OSError as exc:
        print("FAIL: 无法读取 build.ninja: {}".format(exc))
        return None
    current = None
    for line in text.splitlines():
        if line.startswith("build "):
            target = line[len("build "):].split(":", 1)[0].strip()
            current = target
            defines[current] = ""
        elif current is not None and line.startswith("  DEFINES = "):
            defines[current] = line[len("  DEFINES = "):].strip()
    return defines


def find_defines(defines, suffix):
    """Return DEFINES values of object targets ending with suffix."""
    return [
        value
        for target, value in defines.items()
        if target.endswith(suffix)
    ]


def check_build_defines(build_dir, cache_m):
    """Verify limits propagated to product, frame tests and peer boundary."""
    build_ninja = build_dir / "build.ninja"
    defines = parse_build_defines(build_ninja)
    if defines is None:
        return False
    expected = None
    if cache_m:
        expected = "-DIBCS_MAX_MESSAGE_BYTES=" + cache_m
    for suffix in REQUIRED_OBJECT_SUFFIXES:
        matches = find_defines(defines, suffix)
        if len(matches) != 1:
            print("FAIL: build.ninja 中缺少唯一编译单元 {}".format(suffix))
            return False
        flags = matches[0]
        if expected is not None and expected not in flags.split():
            print(
                "FAIL: {} 未包含 {}（实际 {}）".format(suffix, expected, flags)
            )
            return False
        if expected is None and "-DIBCS_MAX_MESSAGE_BYTES" in flags:
            print(
                "FAIL: 默认树 {} 不应显式定义上限（实际 {}）".format(
                    suffix, flags
                )
            )
            return False
    peer_matches = find_defines(defines, PEER_OBJECT_SUFFIX)
    if len(peer_matches) != 1:
        print("FAIL: build.ninja 中缺少唯一独立 peer 编译单元")
        return False
    if "-DIBCS_MAX_MESSAGE_BYTES" in peer_matches[0]:
        print("FAIL: 独立 peer 不应继承 IBCS 消息上限")
        return False
    print(
        "CASE T013.BuildLimit: IBCS_MAX_MESSAGE_BYTES={} 已作用于产品、"
        "Frame 测试与独立 peer 边界".format(cache_m if cache_m else "默认头值")
    )
    return True


def parse_gtest_list(output):
    """Parse --gtest_list_tests output into full test names."""
    names = []
    suite = None
    for line in output.splitlines():
        if not line.strip():
            continue
        if line.startswith("Running main()") or line.startswith("Note:"):
            continue
        if line.startswith("Frame.") and line.rstrip().endswith("."):
            suite = line.strip()
            continue
        if suite is not None and line.startswith(" "):
            token = line.strip().split()[0]
            if token:
                names.append(suite + token)
    return names


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", required=True)
    parser.add_argument("--binary", required=True)
    args = parser.parse_args()

    build_dir = Path(args.build_dir).resolve()
    binary = Path(args.binary).resolve()
    if not binary.is_file():
        print("FAIL: 缺少边界测试可执行文件 {}".format(binary))
        return 1

    cache = parse_cmake_cache(build_dir / "CMakeCache.txt")
    if cache is None:
        return 1
    cache_m = cache.get("IBCS_MAX_MESSAGE_BYTES", "").strip()
    minimum = cache_m == "38"
    expected = list(COMMON_TESTS)
    if minimum:
        expected.extend(MINIMUM_TESTS)
    if not check_build_defines(build_dir, cache_m):
        return 1

    list_result = run_command(
        [
            str(binary),
            "--gtest_list_tests",
            "--gtest_filter=Frame.*",
            "--gtest_color=no",
        ],
        cwd=str(build_dir),
    )
    if list_result.returncode != 0:
        print("FAIL: 无法列出 Frame.* 用例（exit {}）".format(list_result.returncode))
        print(list_result.stdout[-2000:])
        return 1
    listed = parse_gtest_list(list_result.stdout)
    if listed != expected:
        print("FAIL: Frame 用例名或数量不匹配")
        print("  预期: {}".format(expected))
        print("  实际: {}".format(listed))
        return 1
    print(
        "CASE T013.TestNames: {} 个 Frame 用例名与数量匹配（{}）".format(
            len(expected), "最小限额树" if minimum else "默认树当前 M"
        )
    )

    run_result = run_command(
        [str(binary), "--gtest_filter=Frame.*", "--gtest_color=no"],
        timeout=120,
        cwd=str(build_dir),
    )
    print(run_result.stdout)
    runs = []
    oks = []
    failed = []
    for line in run_result.stdout.splitlines():
        if line.startswith(RUN_PREFIX):
            runs.append(line[len(RUN_PREFIX):].split()[0])
        elif line.startswith(OK_PREFIX):
            oks.append(line[len(OK_PREFIX):].split()[0])
        elif line.startswith(FAILED_PREFIX):
            parts = line[len(FAILED_PREFIX):].split()
            if parts:
                failed.append(parts[0])
    passed_line = "[  PASSED  ] {} tests.".format(len(expected))
    if (
        run_result.returncode != 0
        or runs != expected
        or oks != expected
        or failed
        or passed_line not in run_result.stdout
        or "SKIPPED" in run_result.stdout
        or "DISABLED" in run_result.stdout
        or "Running 0 tests" in run_result.stdout
    ):
        print(
            "FAIL: Frame 用例执行失败（exit {}，预期 {}，执行 {}，通过 {}，"
            "失败 {}）".format(
                run_result.returncode,
                len(expected),
                len(runs),
                len(oks),
                len(failed),
            )
        )
        return 1
    print(
        "CASE T013.Execution: exit=0，执行 {} 个、通过 {} 个、失败 0 个、"
        "跳过 0 个、禁用 0 个".format(len(runs), len(oks))
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
