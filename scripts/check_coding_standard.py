#!/usr/bin/env python3
"""检查自写 C/C++ 源文件的辰至半导体编程规范 V0.3 可机检规则。

检查项：
- 单行不超过 80 字符（Rule 3.3）；
- 禁止直接调用 printf 或 assert（Rule 9.6、9.8）；
- 禁止使用 union 关键字（MISRA C:2012 Rule 19.2）；
- C 语言文件（*.c、*.h）禁止 // 注释（Rule 4.2）。

文件列表从标准输入按行读取（相对仓库根或绝对路径），仅使用标准库。
"""
from pathlib import Path
import argparse
import re
import sys

MAX_LINE = 80
CALL_PATTERNS = (
    ("printf", re.compile(r"(?<![A-Za-z0-9_])printf\s*\(")),
    ("assert", re.compile(r"(?<![A-Za-z0-9_])assert\s*\(")),
)
UNION_PATTERN = re.compile(r"(?<![A-Za-z0-9_])union(?![A-Za-z0-9_])")


def scan(text, is_c_file):
    """Strip comments/strings for token checks and locate // comments in C."""
    stripped = []
    line_comment_lines = []
    state = "code"
    line = 1
    i = 0
    while i < len(text):
        ch = text[i]
        nxt = text[i + 1] if i + 1 < len(text) else ""
        if state == "code":
            if ch == "/" and nxt == "*":
                state = "block"
                stripped.extend((" ", " "))
                i += 2
                continue
            if ch == "/" and nxt == "/":
                state = "line"
                if is_c_file:
                    line_comment_lines.append(line)
                stripped.extend((" ", " "))
                i += 2
                continue
            if ch in ('"', "'"):
                state = ch
                stripped.append(" ")
                i += 1
                continue
            if ch == "\n":
                line += 1
            stripped.append(ch)
            i += 1
            continue
        if state == "block":
            if ch == "*" and nxt == "/":
                state = "code"
                stripped.extend((" ", " "))
                i += 2
                continue
            stripped.append("\n" if ch == "\n" else " ")
            if ch == "\n":
                line += 1
            i += 1
            continue
        if state == "line":
            if ch == "\n":
                state = "code"
                line += 1
                stripped.append("\n")
            else:
                stripped.append(" ")
            i += 1
            continue
        # String or character literal.
        if ch == "\\" and nxt:
            stripped.extend((" ", " "))
            if nxt == "\n":
                line += 1
            i += 2
            continue
        if ch == state:
            state = "code"
            stripped.append(" ")
            i += 1
            continue
        if ch == "\n":
            line += 1
            stripped.append("\n")
            i += 1
            continue
        stripped.append(" ")
        i += 1
    return "".join(stripped), line_comment_lines


def check_file(path, root):
    errors = []
    rel = path.relative_to(root).as_posix()
    text = path.read_text(encoding="utf-8", errors="replace")
    for number, line in enumerate(text.splitlines(), 1):
        if len(line) > MAX_LINE:
            errors.append(
                "{}:{}: 行宽 {} 超过 {} 字符".format(rel, number, len(line), MAX_LINE)
            )
    stripped, line_comments = scan(text, path.suffix in (".c", ".h"))
    for number, line in enumerate(stripped.splitlines(), 1):
        for name, pattern in CALL_PATTERNS:
            if pattern.search(line):
                errors.append("{}:{}: 禁止直接调用 {}".format(rel, number, name))
        if UNION_PATTERN.search(line):
            errors.append("{}:{}: 禁止使用 union 关键字".format(rel, number))
    for number in line_comments:
        errors.append("{}:{}: C 文件禁止 // 注释，使用 /* */".format(rel, number))
    return errors


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", default=".")
    args = parser.parse_args()
    root = Path(args.root).resolve()
    paths = []
    for raw in sys.stdin.read().splitlines():
        item = raw.strip()
        if not item:
            continue
        candidate = Path(item)
        if not candidate.is_absolute():
            candidate = root / candidate
        paths.append(candidate)
    all_errors = []
    for path in paths:
        try:
            rel_path = path.resolve().relative_to(root)
        except ValueError:
            all_errors.append("{}: 文件不在仓库根目录内".format(path))
            continue
        if not path.is_file():
            all_errors.append("{}: 文件不存在".format(rel_path))
            continue
        all_errors.extend(check_file(path, root))
    if all_errors:
        for item in all_errors:
            print("FAIL: {}".format(item))
        print(
            "FAIL: 编码规范机检未通过（{} 处 / {} 个文件）".format(
                len(all_errors), len(paths)
            )
        )
        return 1
    print("OK: 编码规范机检通过 ({} 个文件)".format(len(paths)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
