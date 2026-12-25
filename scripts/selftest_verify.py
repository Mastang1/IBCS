"""verify.sh 自测脚本。仅使用 Python 标准库，兼容 Python 3.8+。

用法: python scripts/selftest_verify.py scripts/verify.sh
在临时目录构造最小仓库，模拟文件缺失、错误引用、参数错误、审批状态与 C/C++ 静态规则。
"""
from pathlib import Path
import os
import shutil
import subprocess
import sys
import tempfile

BASH = shutil.which("bash") or os.environ.get("BASH") or "bash"
VERIFY_SOURCE = None
REAL_ROOT = Path(__file__).resolve().parents[1]

CLEAN_CURSOR = (
    "---\n"
    "alwaysApply: true\n"
    "---\n"
    "遵循仓库根目录 AGENTS.md，不要在本目录复制第二份规则。\n"
)
DRAFT_SPEC = (
    "---\n"
    "date: 2026-12-22\n"
    "status: draft\n"
    "---\n"
    "\n"
    "# Spec\n"
    "\n"
    "Body.\n"
)
APPROVED_SPEC = (
    "---\n"
    "date: 2026-12-22\n"
    "status: approved\n"
    "approved: 2026-12-22\n"
    "scope: test\n"
    "---\n"
    "\n"
    "# Spec\n"
)


def write_text(path, text):
    path.parent.mkdir(parents=True, exist_ok=True)
    with open(str(path), "w", encoding="utf-8", newline="\n") as handle:
        handle.write(text)


def make_repo(root):
    root = Path(root)
    files = {
        "AGENTS.md": "# Test AGENTS\n",
        "CLAUDE.md": "@AGENTS.md\n",
        ".cursor/rules/project.mdc": CLEAN_CURSOR,
        "docs/architecture.md": "# Architecture\n",
        "docs/conventions.md": "# Conventions\n",
        "docs/build.md": "# Build\n",
        "docs/testing.md": "# Testing\n",
        "docs/superpowers/README.md": "# Superpowers\n",
        "docs/superpowers/handoffs/STATUS.md": "# STATUS\n",
        "docs/superpowers/handoffs/README.md": "# Handoff\n",
        "docs/superpowers/handoffs/NEXT.md": "# Next\n",
        "docs/superpowers/plans/README.md": "# Plans\n",
        "docs/superpowers/specs/2026-12-22-spec.md": DRAFT_SPEC,
        "docs/requirements/README.md": "# Requirements\n",
        "docs/requirements/01-input.md": "# Input\n",
        "docs/requirements/02-spec.md": "# Spec\n",
        "docs/requirements/03-verification.md": "# Verification\n",
        "docs/requirements/check.py": "print('OK: stub trace check')\n",
    }
    for rel, content in files.items():
        write_text(root / rel, content)
    verify_dst = root / "scripts" / "verify.sh"
    verify_dst.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(VERIFY_SOURCE, str(verify_dst))
    style_src = REAL_ROOT / ".clang-format"
    if style_src.is_file():
        shutil.copyfile(str(style_src), str(root / ".clang-format"))
    else:
        write_text(
            root / ".clang-format",
            "BasedOnStyle: Google\nIndentWidth: 4\nColumnLimit: 100\nUseTab: Never\n",
        )
    doc_format_src = REAL_ROOT / "scripts" / "check_doc_code_format.py"
    if doc_format_src.is_file():
        shutil.copyfile(
            str(doc_format_src), str(root / "scripts" / "check_doc_code_format.py")
        )
    coding_standard_src = REAL_ROOT / "scripts" / "check_coding_standard.py"
    if coding_standard_src.is_file():
        shutil.copyfile(
            str(coding_standard_src),
            str(root / "scripts" / "check_coding_standard.py"),
        )


def add_plan(root):
    write_text(Path(root) / "docs/superpowers/plans/2026-12-22-plan.md", "# Plan\n")


def set_spec(root, content, name="2026-12-22-spec.md"):
    write_text(Path(root) / "docs/superpowers/specs" / name, content)


CASES = []


def case(name, expect_code, setup=None, contains=None, args=(), env_setup=None):
    CASES.append((name, expect_code, setup, contains, args, env_setup))


# 基础与参数
case("基线仓库通过", 0)
case("未知参数返回 1", 1, contains="未知参数", args=("--bogus",))

# 必需文档存在/非空
case("缺少必需文档", 1,
     setup=lambda r: (Path(r) / "docs/testing.md").unlink(),
     contains="docs/testing.md")
case("必需文档为空", 1,
     setup=lambda r: write_text(Path(r) / "docs/architecture.md", ""),
     contains="为空")

# AGENTS.md 行数
case("AGENTS.md 100 行通过", 0,
     setup=lambda r: write_text(Path(r) / "AGENTS.md", "line\n" * 100))
case("AGENTS.md 101 行失败", 1,
     setup=lambda r: write_text(Path(r) / "AGENTS.md", "line\n" * 101),
     contains="超过 100 行")

# 入口引用
case("CLAUDE.md 多一行失败", 1,
     setup=lambda r: write_text(Path(r) / "CLAUDE.md", "@AGENTS.md\nextra\n"),
     contains="CLAUDE.md")
case("CLAUDE.md 引用错误失败", 1,
     setup=lambda r: write_text(Path(r) / "CLAUDE.md", "AGENTS.md\n"),
     contains="CLAUDE.md")
case("Cursor 规则缺少 alwaysApply 失败", 1,
     setup=lambda r: write_text(
         Path(r) / ".cursor/rules/project.mdc",
         CLEAN_CURSOR.replace("alwaysApply: true", "alwaysApply: false")),
     contains="project.mdc")
case("Cursor 规则引用错误失败", 1,
     setup=lambda r: write_text(
         Path(r) / ".cursor/rules/project.mdc",
         "---\nalwaysApply: true\n---\n遵循 docs/conventions.md，不要在本目录复制第二份规则。\n"),
     contains="project.mdc")

# 计划与规格审批状态
case("计划 + 仅草稿规格失败", 1,
     setup=add_plan, contains="status: approved")
case("计划 + 批准规格通过", 0,
     setup=lambda r: (add_plan(r), set_spec(r, APPROVED_SPEC)))
case("正文示例 status: approved 不计", 1,
     setup=lambda r: (add_plan(r), set_spec(
         r, DRAFT_SPEC + "\n示例:\nstatus: approved\n")),
     contains="status: approved")
case("计划 + superseded 规格失败", 1,
     setup=lambda r: (add_plan(r), set_spec(
         r, "---\ndate: 2026-12-22\nstatus: superseded\n---\n# Spec\n")),
     contains="status: approved")
case("计划 + 重复 status 字段失败", 1,
     setup=lambda r: (add_plan(r), set_spec(
         r, "---\ndate: 2026-12-22\nstatus: draft\nstatus: approved\n---\n# Spec\n")),
     contains="status: approved")
case("计划 + 两份规格其一批准通过", 0,
     setup=lambda r: (add_plan(r),
                      set_spec(r, DRAFT_SPEC, "2026-12-22-spec-a.md"),
                      set_spec(r, APPROVED_SPEC, "2026-12-22-spec-b.md")))
case("无计划时草稿规格通过", 0)

# 设计文档元数据与职责边界
case("设计文档缺少 date 元数据失败", 1,
     setup=lambda r: set_spec(r, "---\nstatus: draft\n---\n# Spec\n"),
     contains="设计文档元数据")
case("设计文档缺少 status 元数据失败", 1,
     setup=lambda r: set_spec(r, "---\ndate: 2026-12-22\n---\n# Spec\n"),
     contains="设计文档元数据")
case("设计文档 status 非法值失败", 1,
     setup=lambda r: set_spec(r, "---\ndate: 2026-12-22\nstatus: wip\n---\n# Spec\n"),
     contains="设计文档元数据")
case("设计文档重复 status 失败", 1,
     setup=lambda r: set_spec(
         r, "---\ndate: 2026-12-22\nstatus: draft\nstatus: approved\n---\n# Spec\n"),
     contains="设计文档元数据")
case("设计文档含下一步章节失败", 1,
     setup=lambda r: set_spec(r, DRAFT_SPEC + "\n## 下一步\n\n执行。\n"),
     contains="职责外")
case("设计文档含任务清单失败", 1,
     setup=lambda r: set_spec(r, DRAFT_SPEC + "\n这是任务清单。\n"),
     contains="职责外")
case("设计文档含评审要点章节失败", 1,
     setup=lambda r: set_spec(r, DRAFT_SPEC + "\n### 评审要点\n\n1. 看这里。\n"),
     contains="职责外")
case("设计文档普通后续用语通过", 0,
     setup=lambda r: set_spec(r, DRAFT_SPEC + "\n后续接收继续处理。\n"))
case("设计文档代码块内示例不误报", 0,
     setup=lambda r: set_spec(r, DRAFT_SPEC + "\n```text\n## 下一步\n```\n"))

# C/C++ 基础静态规则、强制格式与编码规范机检
CLEAN_CPP = "#ifndef DEMO_H\n#define DEMO_H\n#define DEMO_MAX (1U)\n#endif\n"
DOC_OK_CPP = "int add(int a, int b)\n{\n    return a + b;\n}\n"
case("自写 C++ 源码洁净通过", 0,
     setup=lambda r: write_text(Path(r) / "src/demo.cpp", CLEAN_CPP),
     contains="1 个文件")
case("自写 C++ 源码格式合规通过", 0,
     setup=lambda r: write_text(Path(r) / "src/demo.cpp", CLEAN_CPP),
     contains="源码格式检查通过 (1 个文件)")
case("编码规范机检通过", 0,
     setup=lambda r: write_text(Path(r) / "src/demo.cpp", CLEAN_CPP),
     contains="编码规范机检通过 (1 个文件)")
case("自写 C++ 源码格式不合规失败", 1,
     setup=lambda r: write_text(Path(r) / "src/demo.cpp", "int  main( ){return 0;}\n"),
     contains="格式不符合")
case("编码规范行宽超过 80 失败", 1,
     setup=lambda r: write_text(
         Path(r) / "src/demo.cpp",
         'const char *longText = "' + "x" * 90 + '";\n'),
     contains="行宽")
case("编码规范禁止直接 printf 失败", 1,
     setup=lambda r: write_text(
         Path(r) / "src/demo.cpp",
         'int main()\n{\n    printf("x\\n");\n    return 0;\n}\n'),
     contains="禁止直接调用 printf")
case("编码规范禁止 union 失败", 1,
     setup=lambda r: write_text(
         Path(r) / "src/demo.cpp", "union Data\n{\n    int a;\n};\n"),
     contains="禁止使用 union")
case("编码规范 C 文件禁止 // 注释失败", 1,
     setup=lambda r: write_text(
         Path(r) / "src/demo.h",
         "#ifndef DEMO_H\n#define DEMO_H\n#define DEMO_MAX (1U)\n// note\n#endif\n"),
     contains="C 文件禁止 // 注释")
case("设计文档 C++ 代码块格式合规通过", 0,
     setup=lambda r: set_spec(r, DRAFT_SPEC + "\n```cpp\n" + DOC_OK_CPP + "```\n"),
     contains="代码块格式通过")
case("设计文档 C++ 代码块格式不合规失败", 1,
     setup=lambda r: set_spec(
         r, DRAFT_SPEC + "\n```c\nint  add( int a,int b ){return a+b;}\n```\n"),
     contains="代码块格式不符合")
case("缺少 clang-format 返回 2", 2,
     env_setup=lambda r: {"CLANG_FORMAT": str(Path(r) / "missing-clang-format")},
     contains="TOOL-MISSING")
case("自写 C++ 源码含 TAB 失败", 1,
     setup=lambda r: write_text(Path(r) / "src/demo.cpp", "int a;\n\tint b;\n"),
     contains="TAB")
case("保留宏名 __ 前缀失败", 1,
     setup=lambda r: write_text(Path(r) / "src/demo.h", "#define __DEMO 1\n"),
     contains="保留宏名")
case("保留宏名 _ 加大写字母失败", 1,
     setup=lambda r: write_text(Path(r) / "src/demo.h", "#define _Demo 1\n"),
     contains="保留宏名")
case("普通宏名 _小写 通过", 0,
     setup=lambda r: write_text(Path(r) / "src/demo.h", "#define _demo 1\n"),
     contains="1 个文件")
case("refs/ 目录排除", 0,
     setup=lambda r: write_text(Path(r) / "refs/src/vendor.cpp", "\tint x;\n"),
     contains="未发现自写 C/C++ 源码")
case("build/ 目录排除", 0,
     setup=lambda r: write_text(Path(r) / "build/gen.cpp", "\tint x;\n"),
     contains="未发现自写 C/C++ 源码")
case("third_party/ 目录排除", 0,
     setup=lambda r: write_text(Path(r) / "third_party/lib.cpp", "\tint x;\n"),
     contains="未发现自写 C/C++ 源码")
case("生成代码文件排除", 0,
     setup=lambda r: write_text(Path(r) / "src/demo.generated.cpp", "\tint x;\n"),
     contains="未发现自写 C/C++ 源码")


# 产品构建与主机测试接入
# Each synthetic project is written once and configured explicitly. Avoid
# Ninja's timestamp-driven regeneration loop in these short-lived fixtures.
# Real product builds retain the normal CMake regeneration rules.
MIN_CMAKE = (
    "cmake_minimum_required(VERSION 3.16)\n"
    "set(CMAKE_SUPPRESS_REGENERATION ON)\n"
    "project(p NONE)\n"
)
FAKE_DEPS = (
    "lib/cmake/ZeroMQ/ZeroMQConfig.cmake",
    "share/cmake/cppzmq/cppzmqConfig.cmake",
    "lib/cmake/GTest/GTestConfig.cmake",
)


def add_fake_deps(root):
    write_text(Path(root) / "CMakeLists.txt", MIN_CMAKE)
    deps = Path(root) / "deps"
    for rel in FAKE_DEPS:
        write_text(deps / rel, "# stub\n")
    return {"HOST_DEPS": str(deps)}


def fake_deps_env(root):
    return {"HOST_DEPS": str(Path(root) / "deps")}


def setup_no_tests(root):
    write_text(Path(root) / "tests/CMakeLists.txt", MIN_CMAKE + "enable_testing()\n")
    add_fake_deps(root)


def setup_one_test(root):
    write_text(
        Path(root) / "tests/CMakeLists.txt",
        MIN_CMAKE
        + "enable_testing()\n"
        + 'add_test(NAME dummy COMMAND "${CMAKE_COMMAND}" -E true)\n',
    )
    add_fake_deps(root)


def setup_skipped_test(root):
    write_text(
        Path(root) / "tests/CMakeLists.txt",
        MIN_CMAKE
        + "enable_testing()\n"
        + "add_test(NAME skip COMMAND /bin/false)\n"
        + "set_tests_properties(skip PROPERTIES SKIP_RETURN_CODE 1)\n",
    )
    add_fake_deps(root)


case("原文档副本（无产品构建）通过", 0,
     contains="产品构建检查跳过")
case("产品构建缺依赖返回 2", 2,
     setup=lambda r: write_text(Path(r) / "CMakeLists.txt", MIN_CMAKE),
     contains="TOOL-MISSING",
     env_setup=lambda r: {"HOST_DEPS": str(Path(r) / "missing-deps")})
case("产品构建未注册测试失败", 1,
     setup=setup_no_tests, contains="未注册任何用例", env_setup=fake_deps_env)
case("产品构建跳过用例失败", 1,
     setup=setup_skipped_test, contains="跳过", env_setup=fake_deps_env)
def fake_tree_test(lines, name, command, skip):
    lines.append("  add_test(NAME {} COMMAND {})".format(name, command))
    if skip:
        lines.append(
            "  set_tests_properties({} PROPERTIES SKIP_RETURN_CODE 1)".format(
                name
            )
        )


def setup_special_trees(
    root,
    default_tests=(("T013", False), ("T023", False)),
    m38_tests=(("T013", False),),
    ordered_tests=(("T023", False),),
    default_recursive=False,
    scenario_targets=True,
):
    lines = [
        MIN_CMAKE.strip(),
        "enable_testing()",
        'if("${IBCS_MAX_MESSAGE_BYTES}" STREQUAL "38")',
    ]
    for name, skip in m38_tests:
        command = (
            "/bin/false"
            if skip
            else '"${CMAKE_COMMAND}" -E true'
        )
        fake_tree_test(lines, name, command, skip)
    lines.append('elseif("${IBCS_RESULT_PREFER_LATEST}" STREQUAL "0")')
    for name, skip in ordered_tests:
        command = (
            "/bin/false"
            if skip
            else '"${CMAKE_COMMAND}" -E true'
        )
        fake_tree_test(lines, name, command, skip)
    lines.append("else()")
    for name, skip in default_tests:
        if default_recursive:
            command = 'bash "${CMAKE_SOURCE_DIR}/../scripts/verify.sh"'
            skip = False
        else:
            command = (
                "/bin/false"
                if skip
                else '"${CMAKE_COMMAND}" -E true'
            )
        fake_tree_test(lines, name, command, skip)
    lines.append("endif()")
    if scenario_targets:
        lines.extend(
            [
                'if(NOT "${IBCS_MAX_MESSAGE_BYTES}" STREQUAL "38")',
                '  add_custom_target(ibcs_scenario_host COMMAND '
                '"${CMAKE_COMMAND}" -E true)',
                '  add_custom_target(ibcs_scenario_card COMMAND '
                '"${CMAKE_COMMAND}" -E true)',
                "endif()",
            ]
        )
    write_text(Path(root) / "tests/CMakeLists.txt", "\n".join(lines) + "\n")
    add_fake_deps(root)


case("产品构建测试全部通过", 0,
     setup=setup_one_test, contains="主机构建与测试通过 (1 个用例全部执行)",
     env_setup=fake_deps_env)
case("独立树外层调度：最小限额树通过", 0,
     setup=setup_special_trees,
     contains="最小限额树通过 (T013 1 个用例全部执行)",
     env_setup=fake_deps_env)
case("独立树外层调度：顺序策略树通过", 0,
     setup=setup_special_trees,
     contains="顺序策略树通过 (T023 1 个用例全部执行)",
     env_setup=fake_deps_env)
case("独立树外层调度：顺序树构建场景目标", 0,
     setup=setup_special_trees,
     contains="顺序策略树已显式构建场景目标",
     env_setup=fake_deps_env)
case("最小限额树用例数不符失败", 1,
     setup=lambda r: setup_special_trees(
         r, m38_tests=(("T013", False), ("T023", False))),
     contains="最小限额树应仅注册 1 个用例",
     env_setup=fake_deps_env)
case("顺序策略树跳过用例失败", 1,
     setup=lambda r: setup_special_trees(
         r, ordered_tests=(("T023", True),)),
     contains="顺序策略树存在跳过",
     env_setup=fake_deps_env)
case("顺序策略树注册数不符失败", 1,
     setup=lambda r: setup_special_trees(r, ordered_tests=()),
     contains="顺序策略树应仅注册 1 个用例",
     env_setup=fake_deps_env)
case("嵌套验证入口被拒绝失败", 1,
     setup=lambda r: setup_special_trees(r, default_recursive=True),
     contains="递归",
     env_setup=fake_deps_env)


def run_verify(root, args, env_setup=None):
    command = [BASH, "scripts/verify.sh"] + list(args)
    env = os.environ.copy()
    env.pop("HOST_DEPS", None)
    env.pop("IBCS_VERIFY_ACTIVE", None)
    if env_setup is not None:
        env.update(env_setup(root))
    proc = subprocess.run(
        command,
        cwd=str(root),
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
        encoding="utf-8",
        errors="replace",
        env=env,
    )
    return proc.returncode, proc.stdout or ""


def main():
    global VERIFY_SOURCE
    if len(sys.argv) != 2:
        print("用法: python scripts/selftest_verify.py scripts/verify.sh")
        return 1
    verify_path = Path(sys.argv[1]).resolve()
    if not verify_path.is_file():
        print("FAIL: 找不到 verify.sh: {}".format(verify_path))
        return 1
    VERIFY_SOURCE = verify_path

    failures = []
    for name, expect_code, setup, contains, args, env_setup in CASES:
        with tempfile.TemporaryDirectory(prefix="ibcs-verify-selftest-") as tmp:
            root = Path(tmp)
            make_repo(root)
            if setup is not None:
                setup(root)
            code, output = run_verify(root, args, env_setup)
            ok = code == expect_code
            if ok and contains is not None and contains not in output:
                ok = False
            if ok:
                print("PASS: {}".format(name))
            else:
                failures.append(name)
                print("FAIL: {} (期望退出码 {}, 实际 {})".format(name, expect_code, code))
                if contains is not None and contains not in output:
                    print("  期望输出包含: {}".format(contains))
                for line in output.strip().splitlines():
                    print("  | {}".format(line))

    total = len(CASES)
    print("自测结果: {} / {} 通过".format(total - len(failures), total))
    if failures:
        print("失败用例: {}".format(", ".join(failures)))
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
