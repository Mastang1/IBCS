"""IBCS traceability check. Standard library only. Run from any directory."""
import argparse
import hashlib
from pathlib import Path
import re
import sys

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
MATRIX = HERE / "04-trace.md"


def require(ok, msg):
    if not ok:
        raise ValueError(msg)


def read(path):
    return path.read_text(encoding="utf-8-sig")


def ids(field):
    return [] if field == "-" else [i.strip() for i in field.split(",")]


def rows(doc, prefix, size, header):
    data = {}
    fence = None
    for n, line in enumerate(doc.splitlines(), 1):
        stripped = line.lstrip()
        if fence is None:
            if stripped.startswith("~~~"):
                fence = "~~~"
                continue
            if stripped.startswith("```"):
                fence = "```"
                continue
        else:
            if stripped.startswith(fence):
                fence = None
            continue
        if not line.startswith("|"):
            continue
        fields = [x.strip() for x in line.strip("|").split("|")]
        key = fields[0]
        if key == header or set(key) <= {"-", ":"}:
            continue
        if prefix == "IN" and (key == "轮次" or re.fullmatch(r"U[0-9]+\.Q[0-9]+", key)):
            continue
        require(len(fields) == size and all(fields), f"{prefix} line {n}: invalid columns")
        require(re.fullmatch(prefix + r"-[0-9]{2,}", key), f"invalid ID {key}")
        require(key not in data, f"duplicate ID {key}")
        data[key] = fields[1:]
    require(data, f"no {prefix} rows")
    return data


def reverse(left, right, idx):
    mapping = {k: [] for k in left}
    for key, fields in right.items():
        refs = ids(fields[idx])
        require(refs and len(refs) == len(set(refs)), f"{key}: missing or duplicate references")
        for ref in refs:
            require(ref in left, f"{key}: unknown reference {ref}")
            mapping[ref].append(key)
    missing = [k for k, v in mapping.items() if not v]
    require(not missing, f"uncovered IDs {missing}")
    return mapping


def verify():
    paths = [HERE / n for n in ("01-input.md", "02-spec.md", "03-verification.md")]
    original, spec, tests = map(read, paths)
    # A turn can span several lines.
    turns = re.findall(r"^### (U[0-9]+) [^\n]+\n\n~~~text\n([\s\S]+?)\n~~~$", original, re.M)
    require(len(turns) == len(dict(turns)) == original.count("~~~text") and turns, "invalid source blocks")
    ins = rows(original, "IN", 5, "输入")
    req = rows(spec, "R", 6, "规格")
    checks = rows(tests, "V", 7, "验证")
    reverse(dict(turns), ins, 0)
    forward = reverse(ins, req, 1)
    coverage = reverse(req, checks, 0)
    adrs = {x.name[:4]: x for x in (HERE.parent / "adr").glob("[0-9][0-9][0-9][0-9]-*.md")}
    tracked = set(paths + [ROOT / "GLOSSARY.md"])
    for k, (_, level, *_) in ins.items():
        require(level in "P0 硬性 约束 偏好 授权 探索 假设".split(), f"{k}: invalid strength")
        if level == "P0":
            require(any(req[r][0] == "P0" for r in forward[k]), f"{k}: P0 lost")
    for k, (kind, sources, adr, *_) in req.items():
        require(kind in "P0 硬性 决策 推导 候选 待确认 交付".split(), f"{k}: invalid type")
        if kind in ("P0", "硬性"):
            allowed = {"P0"} if kind == "P0" else {"硬性", "约束", "P0"}
            require(any(ins[i][1] in allowed for i in ids(sources)), f"{k}: unsupported strength")
        require(kind != "决策" or adr != "-", f"{k}: missing decision")
        for ref in ids(adr):
            require(ref in adrs, f"{k}: missing ADR {ref}")
            tracked.add(adrs[ref])
    for k, (refs, method, criterion, target, status, evidence) in checks.items():
        require(status in "未执行 待评审 待确认 阻塞 已通过 失败".split(), f"{k}: invalid status")
        if any(req[r][0] == "待确认" for r in ids(refs)):
            require(status == "待确认", f"{k}: unresolved requirement")
        if status in ("已通过", "失败"):
            require(target != "-" and evidence != "-", f"{k}: execution requires target and evidence")
        for item in ids(target) + ids(evidence):
            path = (ROOT / item).resolve()
            require(ROOT in path.parents and path.is_file() and path.stat().st_size, f"{k}: missing file {item}")
            require(path != MATRIX, f"{k}: matrix cannot be evidence")
            if item in ids(evidence):
                tracked.add(path)

    def digest(p):
        return hashlib.sha256(p.read_bytes().replace(b"\r\n", b"\n")).hexdigest()

    stamp = "".join(p.relative_to(ROOT).as_posix() + digest(p) for p in sorted(tracked, key=lambda x: x.relative_to(ROOT).as_posix()))
    checksum = hashlib.sha256(stamp.encode()).hexdigest()
    out = ["# 双向追溯矩阵", "", "由 check.py 生成。请编辑来源文件，再重新生成矩阵。",
           "", "[原始输入](01-input.md) · [规格](02-spec.md) · [验收与证据](03-verification.md)",
           "", f"来源、规格、验证、已引 ADR、词汇表及已引用证据摘要 SHA-256 · {checksum}", "",
           "## 从用户输入查规格与验证", "",
           "| 原文 | 输入 | 强度 | 含义 | 对应规格 | 验证 |", "|---|---|---|---|---|---|"]
    for k, (turn, level, label, _) in ins.items():
        cases = sorted({v for r in forward[k] for v in coverage[r]})
        out.append(f"| {turn} | {k} | {level} | {label} | {', '.join(forward[k])} | {', '.join(cases)} |")
    out.extend(["", "## 从规格和验证反查用户原话", "",
                "| 规格 | 级别 | 输入 | 轮次 | ADR | 验证及现状 |", "|---|---|---|---|---|---|"])
    for k, (kind, refs, adr, label, _) in req.items():
        turns_for_req = sorted({u for i in ids(refs) for u in ids(ins[i][0])})
        status = "、".join(v + " " + checks[v][4] for v in coverage[k])
        out.append(f"| {k} {label} | {kind} | {refs} | {', '.join(turns_for_req)} | {adr} | {status} |")
    passed = sum(v[4] == "已通过" for v in checks.values())
    print(f"{len(turns)} turns / {len(ins)} inputs / {len(req)} specifications / {len(checks)} checks / {passed} recorded passes")
    return "\n".join(out) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--write", action="store_true", help="regenerate 04-trace.md after validation")
    args = parser.parse_args()
    result = verify()
    if args.write:
        MATRIX.write_bytes(result.encode("utf-8"))
    require(MATRIX.exists() and read(MATRIX) == result, "outdated 04-trace.md; review changes before --write")
    print("OK: trace structure and matrix only; no product tests run")


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError) as error:
        print(f"FAIL: {error}", file=sys.stderr)
        sys.exit(1)
