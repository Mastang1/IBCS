#!/usr/bin/env python3
"""Claude Code Stop hook：步骤完成后验证、提交并 push。

由 .claude/settings.json 的 Stop hook 调用，从 stdin 读取事件 JSON。
完成信号：<git-dir>/ibcs-step.json（由完成步骤的 Agent 写入）且 STATUS.md 有改动。
验证：Windows 宿主经 WSL 运行 ./scripts/verify.sh，Linux/WSL 直接运行；
若本步改动 scripts/verify.sh 或 scripts/selftest_verify.py（或 marker 指定 self_test=true），
再运行 --self-test。失败不提交，退出码 2 并把原因反馈给 Claude。
无 marker 或 stop_hook_active 为真时静默退出 0。
提交信息含 Agent 提供的功能摘要与自动生成的基线信息（计划版本、基线提交、依据、验证、证据）。
"""

import json
import os
import platform
import re
import subprocess
import sys
import tempfile
from pathlib import Path

CO_AUTHOR_TRAILER = "Co-Authored-By: Claude Code <noreply@anthropic.com>"
MARKER_NAME = "ibcs-step.json"
STATUS_PATH = "docs/superpowers/handoffs/STATUS.md"
PLAN_DIR = "docs/superpowers/plans"
WSL_DISTRO = os.environ.get("IBCS_WSL_DISTRO", "Ubuntu-22.04")


class StepError(Exception):
    """步骤提交前置条件或外部命令失败。"""


def tail(text, limit=1500):
    text = (text or "").strip()
    return text if len(text) <= limit else text[-limit:]


def git(root, *args):
    command = [
        "git",
        "-c",
        "core.autocrlf=true",
        "-c",
        "core.safecrlf=false",
        "-c",
        "core.quotepath=false",
        *args,
    ]
    env = os.environ.copy()
    env.setdefault("GIT_TERMINAL_PROMPT", "0")
    env.setdefault("GIT_PAGER", "cat")
    return subprocess.run(
        command,
        cwd=str(root),
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
        encoding="utf-8",
        errors="replace",
        env=env,
    )


def git_ok(root, *args):
    result = git(root, *args)
    if result.returncode != 0:
        raise StepError(
            "git {} 失败（exit {}）：\n{}".format(
                " ".join(args), result.returncode, tail(result.stdout)
            )
        )
    return result.stdout.strip()


def find_repo(payload):
    candidates = []
    if isinstance(payload, dict):
        for key in ("cwd", "project_dir"):
            value = payload.get(key)
            if value:
                candidates.append(value)
    value = os.environ.get("CLAUDE_PROJECT_DIR")
    if value:
        candidates.append(value)
    candidates.append(os.getcwd())
    for candidate in candidates:
        path = Path(candidate)
        if not path.is_dir():
            continue
        result = subprocess.run(
            ["git", "rev-parse", "--show-toplevel"],
            cwd=str(path),
            stdout=subprocess.PIPE,
            stderr=subprocess.DEVNULL,
            text=True,
            encoding="utf-8",
            errors="replace",
        )
        if result.returncode == 0 and result.stdout.strip():
            return Path(result.stdout.strip())
    return None


def load_marker(path):
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except Exception as exc:  # noqa: BLE001 - 需要把任何解析错误反馈给 Agent
        raise StepError("无法解析步骤 marker {}: {}".format(path, exc))
    if not isinstance(data, dict):
        raise StepError("步骤 marker 必须是 JSON 对象")
    task = data.get("task")
    title = data.get("title")
    features = data.get("features")
    if not isinstance(task, str) or not task.strip():
        raise StepError("步骤 marker 缺少非空 task")
    if not isinstance(title, str) or not title.strip():
        raise StepError("步骤 marker 缺少非空 title")
    if (
        not isinstance(features, list)
        or not features
        or not all(isinstance(item, str) and item.strip() for item in features)
    ):
        raise StepError("步骤 marker 缺少非空 features 字符串数组")
    if "evidence" in data and (
        not isinstance(data["evidence"], list)
        or not all(isinstance(item, str) for item in data["evidence"])
    ):
        raise StepError("步骤 marker evidence 必须是字符串数组")
    if "basis" in data and not isinstance(data["basis"], str):
        raise StepError("步骤 marker basis 必须是字符串")
    if "self_test" in data and not isinstance(data["self_test"], bool):
        raise StepError("步骤 marker self_test 必须是布尔值")
    return data


def wsl_path(path):
    text = str(path)
    if text.startswith("/"):
        return text
    match = re.match(r"^([A-Za-z]):[\\/](.*)$", text)
    if not match:
        raise StepError("无法将路径转换为 WSL 路径: {}".format(text))
    return "/mnt/{}/{}".format(match.group(1).lower(), match.group(2).replace("\\", "/"))


def run_verify_command(root, extra_args):
    if platform.system() == "Windows":
        wsl_root = wsl_path(root)
        shell_command = "cd '{}' && ./scripts/verify.sh {}".format(
            wsl_root, " ".join(extra_args)
        ).strip()
        command = ["wsl.exe", "-d", WSL_DISTRO, "--", "bash", "-lc", shell_command]
    else:
        command = ["bash", "scripts/verify.sh", *extra_args]
    return subprocess.run(
        command,
        cwd=str(root),
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
        encoding="utf-8",
        errors="replace",
    )


def verify_step(root, step):
    result = run_verify_command(root, [])
    if result.returncode != 0:
        raise StepError(
            "验证失败：./scripts/verify.sh exit {}：\n{}".format(
                result.returncode, tail(result.stdout)
            )
        )
    changed = git_ok(
        root, "status", "--porcelain", "--", "scripts/verify.sh", "scripts/selftest_verify.py"
    )
    need_self_test = bool(changed) or bool(step.get("self_test"))
    selftest_exit = None
    selftest_counts = ""
    if need_self_test:
        selftest = run_verify_command(root, ["--self-test"])
        if selftest.returncode != 0:
            raise StepError(
                "自测失败：./scripts/verify.sh --self-test exit {}：\n{}".format(
                    selftest.returncode, tail(selftest.stdout)
                )
            )
        selftest_exit = selftest.returncode
        match = re.search(r"自测结果:\s*(\d+)\s*/\s*(\d+)\s*通过", selftest.stdout)
        if match:
            selftest_counts = "{}/{}".format(match.group(1), match.group(2))
    return {
        "verify_exit": result.returncode,
        "selftest_exit": selftest_exit,
        "selftest_counts": selftest_counts,
    }


def latest_plan(root):
    plans = [
        path for path in (root / PLAN_DIR).glob("*.md") if path.name != "README.md"
    ]
    return max(plans, key=lambda path: path.stat().st_mtime) if plans else None


def parse_plan_info(text):
    version_match = re.search(
        r"\*\*版本\*\*[ \t\u3000]*([^·\n]+?)[ \t\u3000]*·", text
    )
    version = version_match.group(1).strip() if version_match else ""
    if not version:
        return ""
    scope_match = re.search(r"范围[ \t\u3000]*(T\d+[–-]T\d+)", text)
    scope = scope_match.group(1).replace(" ", "") if scope_match else ""
    if scope:
        return "IBCS 实施计划 {}（{}）".format(version, scope)
    return "IBCS 实施计划 {}".format(version)


def parse_task_basis(text, task):
    for line in text.splitlines():
        stripped = line.strip()
        if not stripped.startswith("|"):
            continue
        cells = [cell.strip() for cell in stripped.strip("|").split("|")]
        if len(cells) >= 5 and re.search(r"\[" + re.escape(task) + r"\]", cells[0]):
            return cells[4]
    return ""


def collect_evidence(root):
    paths = []
    for line in git_ok(root, "status", "--porcelain").splitlines():
        if len(line) < 4:
            continue
        path = line[3:].strip().strip('"')
        if " -> " in path:
            path = path.split(" -> ")[-1].strip().strip('"')
        if path.startswith("evidence/") and path not in paths:
            paths.append(path)
    return paths


def compose_message(step, plan_info, base_sha, verify_info, evidence):
    lines = ["{} {}".format(step["task"].strip(), step["title"].strip()), "", "功能:"]
    lines.extend("- {}".format(feature.strip()) for feature in step["features"])
    lines.extend(["", "基线:"])
    if plan_info:
        lines.append("- 计划: {}".format(plan_info))
    lines.append("- 基线提交: {}".format(base_sha))
    basis = step.get("basis", "").strip() if isinstance(step.get("basis"), str) else ""
    if basis:
        lines.append("- 依据: {}".format(basis))
    verify_text = "./scripts/verify.sh exit {}".format(verify_info["verify_exit"])
    if verify_info.get("selftest_exit") is not None:
        verify_text += "；./scripts/verify.sh --self-test exit {}".format(
            verify_info["selftest_exit"]
        )
        if verify_info.get("selftest_counts"):
            verify_text += "（{}）".format(verify_info["selftest_counts"])
    lines.append("- 验证: {}".format(verify_text))
    if evidence:
        lines.append("- 证据: {}".format("、".join(evidence)))
    lines.extend(["", CO_AUTHOR_TRAILER])
    return "\n".join(lines) + "\n"


def commit_and_push(root, marker, step):
    status_changed = git(root, "status", "--porcelain", "--", STATUS_PATH)
    if status_changed.returncode != 0 or not status_changed.stdout.strip():
        raise StepError(
            "{} 未更新；完成步骤需先写回 STATUS.md（marker 保留）".format(STATUS_PATH)
        )
    dirty = git(root, "status", "--porcelain")
    if dirty.returncode != 0 or not dirty.stdout.strip():
        raise StepError("工作区无改动，但存在步骤 marker；请检查后删除 marker")

    verify_info = verify_step(root, step)
    plan_file = latest_plan(root)
    plan_text = (
        plan_file.read_text(encoding="utf-8", errors="replace") if plan_file else ""
    )
    plan_info = parse_plan_info(plan_text)
    task = step["task"].strip()
    basis = parse_task_basis(plan_text, task) if re.fullmatch(r"T\d{3}", task) else ""
    if not basis:
        basis = step.get("basis", "")
    evidence = step.get("evidence") or collect_evidence(root)
    message_step = dict(step)
    message_step["basis"] = basis
    base_sha = git_ok(root, "rev-parse", "HEAD")
    message = compose_message(message_step, plan_info, base_sha, verify_info, evidence)

    git_ok(root, "add", "-A")
    temp_path = None
    try:
        with tempfile.NamedTemporaryFile(
            "w", encoding="utf-8", suffix=".txt", delete=False
        ) as handle:
            handle.write(message)
            temp_path = handle.name
        commit = git(root, "commit", "-F", temp_path)
        if commit.returncode != 0:
            raise StepError("git commit 失败（exit {}）：\n{}".format(commit.returncode, tail(commit.stdout)))
    finally:
        if temp_path:
            try:
                os.unlink(temp_path)
            except OSError:
                pass
    commit_sha = git_ok(root, "rev-parse", "--short", "HEAD")
    marker.unlink()
    push = git(root, "push", "origin", "HEAD")
    if push.returncode != 0:
        sys.stderr.write(
            "step_commit: 已提交 {} 但 push 失败（exit {}）：\n{}\n".format(
                commit_sha, push.returncode, tail(push.stdout)
            )
        )
        return 2
    print("step_commit: 已提交 {} 并 push 到 origin（{}）".format(commit_sha, task))
    return 0


def configure_stdio():
    """Force UTF-8 stdio regardless of the Windows console code page."""
    for stream in (sys.stdout, sys.stderr):
        if hasattr(stream, "reconfigure"):
            stream.reconfigure(encoding="utf-8", errors="replace")


def parse_hook_input(raw_bytes):
    """Decode hook stdin as UTF-8; empty input yields an empty payload."""
    text = raw_bytes.decode("utf-8")
    return json.loads(text) if text.strip() else {}


def process(payload):
    if not isinstance(payload, dict) or payload.get("stop_hook_active"):
        return 0
    root = find_repo(payload)
    if root is None:
        return 0
    git_dir_out = git(root, "rev-parse", "--absolute-git-dir")
    if git_dir_out.returncode != 0:
        return 0
    marker = Path(git_dir_out.stdout.strip()) / MARKER_NAME
    if not marker.is_file():
        return 0
    step = load_marker(marker)
    return commit_and_push(root, marker, step)


def self_test():
    checks = []

    def check(name, condition):
        checks.append((name, bool(condition)))

    with tempfile.TemporaryDirectory(prefix="ibcs-hook-selftest-") as tmp:
        marker_path = Path(tmp) / "marker.json"
        marker_path.write_text(
            json.dumps({"task": "T002", "title": "公开头", "features": ["a"]}),
            encoding="utf-8",
        )
        check("marker valid", load_marker(marker_path)["task"] == "T002")
        marker_path.write_text(
            json.dumps({"task": "", "title": "x", "features": ["a"]}), encoding="utf-8"
        )
        rejected = False
        try:
            load_marker(marker_path)
        except StepError:
            rejected = True
        check("marker rejects empty task", rejected)
        marker_path.write_text(
            json.dumps({"task": "T002", "title": "x", "features": []}), encoding="utf-8"
        )
        rejected = False
        try:
            load_marker(marker_path)
        except StepError:
            rejected = True
        check("marker rejects empty features", rejected)

    plan_text = (
        "**版本**　v1.0 · 2026-12-23 · **已批准**（范围 T001–T036）\n\n"
        "| 编号 | x |\n|---|---|\n"
        "| [T001](#t001) | y | z | f | R-05、R-24 / S01–S04 / V-03、V-18 | ok | H |\n"
    )
    check(
        "plan info",
        parse_plan_info(plan_text) == "IBCS 实施计划 v1.0（T001–T036）",
    )
    check(
        "task basis",
        parse_task_basis(plan_text, "T001") == "R-05、R-24 / S01–S04 / V-03、V-18",
    )
    message = compose_message(
        {"task": "T002", "title": "公开头", "features": ["f1", "f2"], "basis": "R-01"},
        "IBCS 实施计划 v1.0（T001–T036）",
        "abc123",
        {"verify_exit": 0, "selftest_exit": 0, "selftest_counts": "40/40"},
        ["evidence/x"],
    )
    check("message subject", message.startswith("T002 公开头\n\n功能:\n- f1\n- f2\n"))
    check(
        "message baseline",
        "基线:\n- 计划: IBCS 实施计划 v1.0（T001–T036）\n- 基线提交: abc123\n"
        "- 依据: R-01\n- 验证: ./scripts/verify.sh exit 0；"
        "./scripts/verify.sh --self-test exit 0（40/40）\n- 证据: evidence/x" in message,
    )
    check("message trailer", message.rstrip().endswith(CO_AUTHOR_TRAILER))
    check("wsl path windows", wsl_path("C:\\a\\b") == "/mnt/c/a/b")
    check("wsl path posix", wsl_path("/tmp/a") == "/tmp/a")
    utf8_payload = '{"last_assistant_message": "测\\"引号\\"内容"}'.encode("utf-8")
    try:
        parsed = parse_hook_input(utf8_payload)
        decoded = parsed.get("last_assistant_message") == '测"引号"内容'
    except Exception:  # noqa: BLE001 - 编码或 JSON 失败都算不通过
        decoded = False
    check("hook input utf-8", decoded)
    check("hook input empty", parse_hook_input(b"") == {})

    failed = [name for name, ok in checks if not ok]
    for name, ok in checks:
        print("{}: {}".format("PASS" if ok else "FAIL", name))
    print("self-test: {} / {} 通过".format(len(checks) - len(failed), len(checks)))
    return 1 if failed else 0


def main(argv):
    configure_stdio()
    if "--self-test" in argv:
        return self_test()
    try:
        payload = parse_hook_input(sys.stdin.buffer.read())
    except Exception as exc:  # noqa: BLE001 - 把 hook 输入错误反馈给 Agent
        sys.stderr.write("step_commit: hook 输入不是合法 JSON: {}\n".format(exc))
        return 2
    try:
        return process(payload)
    except StepError as exc:
        sys.stderr.write("step_commit: {}\n".format(exc))
        return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
