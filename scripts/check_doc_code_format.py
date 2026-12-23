#!/usr/bin/env python3
"""检查设计文档中的 C/C++ 代码块是否符合仓库 .clang-format（强制格式规则）。

用法:
  python3 scripts/check_doc_code_format.py --root REPO --clang-format PATH --style PATH

扫描 docs/superpowers/specs/*.md 中标记为 c、cpp、c++、h、hpp、cc 的围栏代码块，
逐个以 clang-format --dry-run --Werror --style=file:<style> 检查；不合规退出 1。
仅使用 Python 标准库。
"""
from pathlib import Path
import argparse
import os
import re
import subprocess
import sys
import tempfile

from check_coding_standard import CALL_PATTERNS, UNION_PATTERN, scan

FENCE_RE = re.compile(r"^(\s*)(`{3,}|~{3,})\s*([A-Za-z0-9+_-]*)\s*$")
C_LANGS = {"c", "cpp", "c++", "h", "hpp", "cc"}


def iter_code_blocks(lines):
    i = 0
    while i < len(lines):
        match = FENCE_RE.match(lines[i])
        if not match:
            i += 1
            continue
        fence = match.group(2)
        lang = match.group(3).lower()
        close = re.compile(
            r"^\s*" + re.escape(fence[0]) + "{" + str(len(fence)) + r",}\s*$"
        )
        j = i + 1
        body = []
        while j < len(lines) and not close.match(lines[j]):
            body.append(lines[j])
            j += 1
        yield i + 1, lang, body
        i = j + 1


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", default=str(Path(__file__).resolve().parents[1]))
    parser.add_argument("--clang-format", required=True)
    parser.add_argument("--style", required=True)
    args = parser.parse_args()
    root = Path(args.root)
    style = Path(args.style)
    if not style.is_file():
        print("FAIL: 缺少格式配置文件 {}".format(style))
        return 1

    specs = sorted((root / "docs/superpowers/specs").glob("*.md"))
    blocks = 0
    errors = 0
    for path in specs:
        lines = path.read_text(encoding="utf-8").splitlines()
        for line_no, lang, body in iter_code_blocks(lines):
            if lang not in C_LANGS:
                continue
            blocks += 1
            suffix = ".cpp" if lang in ("cpp", "c++", "hpp") else ".c"
            handle = tempfile.NamedTemporaryFile(
                "w", suffix=suffix, delete=False, encoding="utf-8"
            )
            try:
                handle.write("\n".join(body) + "\n")
                handle.close()
                result = subprocess.run(
                    [
                        args.clang_format,
                        "--dry-run",
                        "--Werror",
                        "--style=file:" + str(style),
                        handle.name,
                    ],
                    stdout=subprocess.PIPE,
                    stderr=subprocess.STDOUT,
                    text=True,
                    encoding="utf-8",
                    errors="replace",
                )
            finally:
                os.unlink(handle.name)
            if result.returncode != 0:
                rel = path.relative_to(root).as_posix()
                print(
                    "FAIL: 设计文档 C/C++ 代码块格式不符合 .clang-format: {}:{} ({})".format(
                        rel, line_no, lang
                    )
                )
                for line in (result.stdout or "").strip().splitlines()[:5]:
                    print("  " + line)
                errors += 1
            rel = path.relative_to(root).as_posix()
            for offset, block_line in enumerate(body):
                if len(block_line) > 80:
                    print(
                        "FAIL: 设计文档 C/C++ 代码块行宽 {} 超过 80 字符: {}:{}".format(
                            len(block_line), rel, line_no + 1 + offset
                        )
                    )
                    errors += 1
            stripped, line_comments = scan(
                "\n".join(body) + "\n", lang in ("c", "h")
            )
            for offset, stripped_line in enumerate(stripped.splitlines()):
                for name, pattern in CALL_PATTERNS:
                    if pattern.search(stripped_line):
                        print(
                            "FAIL: 设计文档 C/C++ 代码块禁止直接调用 {}: {}:{}".format(
                                name, rel, line_no + 1 + offset
                            )
                        )
                        errors += 1
                if UNION_PATTERN.search(stripped_line):
                    print(
                        "FAIL: 设计文档 C/C++ 代码块禁止使用 union: {}:{}".format(
                            rel, line_no + 1 + offset
                        )
                    )
                    errors += 1
            for comment_line in line_comments:
                print(
                    "FAIL: 设计文档 C 代码块禁止 // 注释: {}:{}".format(
                        rel, line_no + comment_line
                    )
                )
                errors += 1
    if errors:
        print(
            "FAIL: 设计文档 C/C++ 代码块格式检查未通过（{} 个失败 / {} 个代码块）".format(
                errors, blocks
            )
        )
        return 1
    print("OK: 设计文档 C/C++ 代码块格式通过 ({} 个代码块)".format(blocks))
    return 0


if __name__ == "__main__":
    sys.exit(main())
