#!/usr/bin/env python3
"""T001 主机依赖与测试入口：Deps.Exact。

断言：
- 空依赖前缀配置失败，且失败原因是找不到 ZeroMQ 包配置（即使系统装有其他版本）。
- 合法固定版本前缀配置成功，真实解析的包目录均位于该前缀内且版本精确。
- 可选 --probe 运行 ibcs_peer 探针，经本地 TCP 传送 41 00 42 并核对三字节。

用法：
  python3 tests/contract/deps.py [--prefix HOST_DEPS] [--probe PATH]

默认前缀取环境变量 HOST_DEPS，否则 build/verify/_deps/prefix。仅使用 Python 标准库。
"""
from pathlib import Path
import argparse
import os
import subprocess
import sys
import tempfile

REPO_ROOT = Path(__file__).resolve().parents[2]
EXPECTED_VERSIONS = {
    "ZeroMQ": "4.3.5",
    "cppzmq": "4.10.0",
    "GTest": "1.14.0",
}


def configure(source, build_dir, prefix):
    command = [
        "cmake",
        "-S", str(source),
        "-B", str(build_dir),
        "-G", "Ninja",
        "-DCMAKE_BUILD_TYPE=Debug",
        "-DCMAKE_PREFIX_PATH=" + str(prefix),
        "-DIBCS_BUILD_TESTS=ON",
    ]
    env = os.environ.copy()
    env.pop("CMAKE_PREFIX_PATH", None)
    try:
        return subprocess.run(
            command,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            encoding="utf-8",
            errors="replace",
            timeout=180,
            env=env,
        )
    except (OSError, subprocess.TimeoutExpired) as exc:
        return subprocess.CompletedProcess(command, 1, "configure failed: {}\n".format(exc))


def check_negative(source):
    with tempfile.TemporaryDirectory(prefix="ibcs-deps-negative-") as tmp:
        empty_prefix = Path(tmp) / "empty-prefix"
        empty_prefix.mkdir()
        build_dir = Path(tmp) / "build"
        result = configure(source, build_dir, empty_prefix)
        if result.returncode == 0:
            print("FAIL: 空依赖前缀配置竟然成功")
            return False
        if "ZeroMQ" not in result.stdout:
            print("FAIL: 空前缀失败原因不是缺少 ZeroMQ 包配置")
            print(result.stdout[-2000:])
            return False
    print("CASE Deps.Exact: 空前缀配置被拒绝（缺少 ZeroMQ 包配置）")
    return True


def check_positive(source, prefix):
    prefix_real = Path(prefix).resolve()
    with tempfile.TemporaryDirectory(prefix="ibcs-deps-positive-") as tmp:
        build_dir = Path(tmp) / "build"
        result = configure(source, build_dir, prefix_real)
        if result.returncode != 0:
            print("FAIL: 合法前缀配置失败")
            print(result.stdout[-4000:])
            return False
        output = result.stdout
        for name, version in EXPECTED_VERSIONS.items():
            expected = "IBCS dependency: {} {}".format(name, version)
            if expected not in output:
                print("FAIL: 未解析到固定版本 {}".format(expected))
                print(output[-4000:])
                return False
        cache = (build_dir / "CMakeCache.txt").read_text(encoding="utf-8", errors="replace")
        for line in cache.splitlines():
            if line.startswith(("ZeroMQ_DIR:", "cppzmq_DIR:", "GTest_DIR:")):
                name, value = line.split(":", 1)[0], line.split("=", 1)[1]
                resolved = Path(value).resolve()
                try:
                    resolved.relative_to(prefix_real)
                except ValueError:
                    print("FAIL: {}={} 不在依赖前缀 {} 内".format(name, value, prefix_real))
                    return False
    print("CASE Deps.Exact: 合法前缀配置通过，版本与路径限定在前缀内")
    return True


def check_probe(probe):
    probe_path = Path(probe)
    if not probe_path.is_file():
        print("FAIL: 探针不存在: {}".format(probe_path))
        return False
    try:
        result = subprocess.run(
            [str(probe_path)],
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            encoding="utf-8",
            errors="replace",
            timeout=60,
        )
    except (OSError, subprocess.TimeoutExpired) as exc:
        print("FAIL: 探针运行异常: {}".format(exc))
        return False
    if result.returncode != 0 or "probe ok: 41 00 42" not in result.stdout:
        print("FAIL: 探针失败，退出码 {}".format(result.returncode))
        print(result.stdout[-2000:])
        return False
    print("CASE Deps.Exact: 探针经本地 TCP 收发 41 00 42 成功")
    return True


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--prefix", default=os.environ.get(
        "HOST_DEPS", str(REPO_ROOT / "build/verify/_deps/prefix")))
    parser.add_argument("--probe", default=None)
    args = parser.parse_args()

    ok_negative = check_negative(REPO_ROOT)
    ok_positive = check_positive(REPO_ROOT, args.prefix)
    ok_probe = True
    if args.probe:
        ok_probe = check_probe(args.probe)
    if not (ok_negative and ok_positive and ok_probe):
        print("FAIL: Deps.Exact 未通过")
        return 1
    print("PASS: Deps.Exact")
    return 0


if __name__ == "__main__":
    sys.exit(main())
