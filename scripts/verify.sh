#!/usr/bin/env bash
# IBCS 唯一验证入口。
# 用法: ./scripts/verify.sh [--offline | --self-test | --perf PROFILE]
# 常规退出码: 0 通过; 1 检查失败; 2 缺工具。性能模式另见 docs/performance.md。

set -u

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$SCRIPT_DIR/.." && pwd)" || { echo "FAIL: 无法定位仓库根目录" >&2; exit 1; }
cd "$ROOT" || { echo "FAIL: 无法进入仓库根目录 $ROOT" >&2; exit 1; }

if [ "${IBCS_VERIFY_ACTIVE:-}" = "1" ]; then
    echo "FAIL: 禁止嵌套运行 verify.sh（检测到验证入口递归调用）" >&2
    exit 1
fi

if [ "${1:-}" = "--perf" ]; then
    command -v python3 >/dev/null || { echo "TOOL-MISSING: python3" >&2; exit 2; }
    export IBCS_VERIFY_ACTIVE=1
    shift
    if [ "${1:-}" = "audit" ]; then
        shift
        exec python3 -B scripts/perf/audit/__init__.py "$@"
    fi
    exec python3 -B scripts/perf/runner.py "$@"
fi

MODE="verify"
if [ "$#" -gt 0 ]; then
    if [ "$#" -eq 1 ] && [ "$1" = "--self-test" ]; then
        MODE="self-test"
    elif [ "$#" -eq 1 ] && [ "$1" = "--offline" ]; then
        MODE="offline"
    else
        echo "FAIL: 未知参数: $*（用法: ./scripts/verify.sh [--offline | --self-test | --perf PROFILE]）" >&2
        exit 1
    fi
fi

for tool in bash grep awk find; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        echo "TOOL-MISSING: 缺少必要工具 $tool" >&2
        exit 2
    fi
done

PYTHON=""
for candidate in python3 python; do
    if command -v "$candidate" >/dev/null 2>&1; then
        if "$candidate" -c 'import sys; raise SystemExit(0 if sys.version_info >= (3, 9) else 1)' >/dev/null 2>&1; then
            PYTHON="$candidate"
            break
        fi
    fi
done
if [ -z "$PYTHON" ]; then
    echo "TOOL-MISSING: 缺少 Python 3.9+" >&2
    exit 2
fi

# 格式检查工具：优先使用 CLANG_FORMAT 指定的可执行文件，其次 PATH 与 ~/.local/bin。
CLANG_FORMAT_BIN=""
if [ -n "${CLANG_FORMAT:-}" ]; then
    if [ -x "$CLANG_FORMAT" ]; then
        CLANG_FORMAT_BIN="$CLANG_FORMAT"
    fi
elif command -v clang-format >/dev/null 2>&1; then
    CLANG_FORMAT_BIN="$(command -v clang-format)"
elif [ -x "$HOME/.local/bin/clang-format" ]; then
    CLANG_FORMAT_BIN="$HOME/.local/bin/clang-format"
fi
if [ -z "$CLANG_FORMAT_BIN" ]; then
    echo "TOOL-MISSING: 缺少必要工具 clang-format（安装到 PATH 或 ~/.local/bin，或设置 CLANG_FORMAT）" >&2
    exit 2
fi

if [ "$MODE" = "offline" ]; then
    for tool in unshare ip; do
        command -v "$tool" >/dev/null || { echo "TOOL-MISSING: $tool" >&2; exit 2; }
    done
    exec unshare -Urn "$PYTHON" -B scripts/offline.py "$CLANG_FORMAT_BIN"
fi

# 独立特殊树（最小限额 T013 / 顺序策略 T023）由外层配置、构建并运行，
# CTest 内部不递归调用本脚本；每棵树只允许注册并执行对应单例用例。
run_special_tree() {
    label="$1"
    tree="$2"
    config_args="$3"
    test_name="$4"
    build_scenarios="$5"
    rm -rf "$tree"
    if ! cmake -S tests -UIBCS_DEPS_PREFIX -B "$tree" -G Ninja -DCMAKE_BUILD_TYPE=Debug \
        -DCMAKE_PREFIX_PATH="$HOST_DEPS" $config_args; then
        echo "FAIL: ${label}配置失败（$tree）"
        return 1
    fi
    if ! cmake --build "$tree"; then
        echo "FAIL: ${label}构建失败（$tree）"
        return 1
    fi
    if [ "$build_scenarios" -eq 1 ] && [ -f "$tree/build.ninja" ] && grep -q 'ibcs_scenario_host' "$tree/build.ninja"; then
        if ! cmake --build "$tree" --target ibcs_scenario_host ibcs_scenario_card; then
            echo "FAIL: ${label}场景目标构建失败（$tree）"
            return 1
        fi
        echo "OK: ${label}已显式构建场景目标 ibcs_scenario_host / ibcs_scenario_card"
    fi
    tree_list=$(cd "$tree" && ctest -N 2>/dev/null)
    tree_registered=$(printf '%s\n' "$tree_list" | awk '/Total Tests:/ { print $3 }')
    case "$tree_registered" in
        ''|*[!0-9]*) tree_registered=0 ;;
    esac
    if [ "$tree_registered" -ne 1 ]; then
        echo "FAIL: ${label}应仅注册 1 个用例（${test_name}），实际 ${tree_registered} 个"
        return 1
    fi
    if ! printf '%s\n' "$tree_list" | grep -Eq "Test[[:space:]]+#[0-9]+: ${test_name}$"; then
        echo "FAIL: ${label}未注册预期用例 ${test_name}"
        return 1
    fi
    tree_output=$(cd "$tree" && ctest --output-on-failure 2>&1)
    tree_rc=$?
    printf '%s\n' "$tree_output"
    tree_summary=$(printf '%s\n' "$tree_output" | sed -n \
        's/^\([0-9][0-9]*\)% tests passed, \([0-9][0-9]*\) tests failed out of \([0-9][0-9]*\).*/\1 \2 \3/p' | tail -n 1)
    if [ "$tree_rc" -ne 0 ] || [ -z "$tree_summary" ]; then
        echo "FAIL: ${label}测试执行失败（退出码 $tree_rc）"
        return 1
    fi
    set -- $tree_summary
    tree_pct=$1
    tree_failed=$2
    tree_ran=$3
    if [ "$tree_pct" -ne 100 ] || [ "$tree_failed" -ne 0 ] || [ "$tree_ran" -ne "$tree_registered" ]; then
        echo "FAIL: ${label}测试用例计数不符（注册 $tree_registered，执行 $tree_ran，失败 $tree_failed）"
        return 1
    fi
    if printf '%s\n' "$tree_output" | grep -qE 'The following tests did not run:|\*\*\*Skipped|\*\*\*Not Run'; then
        echo "FAIL: ${label}存在跳过、禁用或未运行用例"
        return 1
    fi
    echo "OK: ${label}通过 (${test_name} ${tree_registered} 个用例全部执行)"
    return 0
}

if [ "$MODE" = "self-test" ]; then
    if [ ! -f "$SCRIPT_DIR/selftest_verify.py" ]; then
        echo "FAIL: 缺少自测脚本 scripts/selftest_verify.py" >&2
        exit 1
    fi
    if "$PYTHON" "$SCRIPT_DIR/selftest_verify.py" "$SCRIPT_DIR/verify.sh"; then
        "$PYTHON" -B tests/contract/offline.py || exit 1
        "$PYTHON" -B -m unittest discover -s tests/performance -p 'test_*.py' || exit 1
        "$PYTHON" -B scripts/perf/runner.py self-check || exit 1
        echo "SELF-TEST PASS: 验证脚本结构与行为符合预期"
        exit 0
    fi
    echo "SELF-TEST FAIL" >&2
    exit 1
fi

export IBCS_VERIFY_ACTIVE=1

FAILED=0
product_checked=0

# 1. 必需文档存在且非空
REQUIRED_DOCS=(
    "AGENTS.md"
    "CLAUDE.md"
    ".cursor/rules/project.mdc"
    "docs/architecture.md"
    "docs/conventions.md"
    "docs/build.md"
    "docs/testing.md"
    "docs/superpowers/README.md"
    "docs/superpowers/handoffs/STATUS.md"
    "docs/superpowers/handoffs/README.md"
    "docs/superpowers/handoffs/NEXT.md"
    "docs/requirements/README.md"
    "docs/requirements/01-input.md"
    "docs/requirements/02-spec.md"
    "docs/requirements/03-verification.md"
    "docs/requirements/check.py"
)
doc_errors=0
for doc in "${REQUIRED_DOCS[@]}"; do
    if [ ! -f "$doc" ]; then
        echo "FAIL: 缺少必需文档 $doc"
        doc_errors=$((doc_errors + 1))
    elif ! grep -q '[^[:space:]]' "$doc"; then
        echo "FAIL: 必需文档为空 $doc"
        doc_errors=$((doc_errors + 1))
    fi
done
if [ "$doc_errors" -eq 0 ]; then
    echo "OK: 必需文档存在且非空 (${#REQUIRED_DOCS[@]} 个)"
else
    FAILED=1
fi

# 2. AGENTS.md 不超过 100 行
if [ -f AGENTS.md ]; then
    agent_lines=$(awk 'END { print NR }' AGENTS.md)
    if [ "$agent_lines" -gt 100 ]; then
        echo "FAIL: AGENTS.md 为 ${agent_lines} 行，超过 100 行"
        FAILED=1
    else
        echo "OK: AGENTS.md 行数 ${agent_lines} <= 100"
    fi
fi

# 3. CLAUDE.md 与 Cursor 规则只引用根目录 AGENTS.md
if [ -f CLAUDE.md ]; then
    claude_info=$(tr -d '\r' < CLAUDE.md | awk 'NF { n++; if ($0 != "@AGENTS.md") bad=1 } END { print n + 0, bad + 0 }')
    read -r claude_count claude_bad <<< "$claude_info"
    if [ "$claude_count" -eq 1 ] && [ "$claude_bad" -eq 0 ]; then
        echo "OK: CLAUDE.md 只包含一行 @AGENTS.md"
    else
        echo "FAIL: CLAUDE.md 必须只包含一行 @AGENTS.md"
        FAILED=1
    fi
fi

if [ -f .cursor/rules/project.mdc ]; then
    cursor_clean=$(tr -d '\r' < .cursor/rules/project.mdc)
    cursor_lines=$(printf '%s\n' "$cursor_clean" | awk 'NF { n++ } END { print n + 0 }')
    cursor_bad=0
    if ! printf '%s\n' "$cursor_clean" | grep -qE '^[[:space:]]*alwaysApply:[[:space:]]*true[[:space:]]*$'; then
        cursor_bad=1
    fi
    if ! printf '%s\n' "$cursor_clean" | grep -q 'AGENTS.md'; then
        cursor_bad=1
    fi
    if ! printf '%s\n' "$cursor_clean" | grep -q '不要在本目录复制第二份规则'; then
        cursor_bad=1
    fi
    if [ "$cursor_lines" -gt 6 ]; then
        cursor_bad=1
    fi
    if [ "$cursor_bad" -eq 0 ]; then
        echo "OK: .cursor/rules/project.mdc 设置 alwaysApply: true 且只引用 AGENTS.md"
    else
        echo "FAIL: .cursor/rules/project.mdc 须 alwaysApply: true 且只写引用 AGENTS.md 的约定（最多 6 行）"
        FAILED=1
    fi
fi

# 4. 已有实现计划时，必须存在顶部元数据唯一的 status: approved 规格
spec_is_approved() {
    awk '
        BEGIN { state = 0; count = 0; approved = 0 }
        { sub(/\r$/, "") }
        NR == 1 {
            if ($0 == "---") { state = 1; next }
            exit
        }
        state == 1 {
            if ($0 == "---") { state = 2; next }
            if ($0 ~ /^status[[:space:]]*:/) {
                count++
                value = $0
                sub(/^status[[:space:]]*:[[:space:]]*/, "", value)
                sub(/[[:space:]]+$/, "", value)
                if (value == "approved") approved = 1
            }
        }
        END {
            if (state == 2 && count == 1 && approved == 1) exit 0
            exit 1
        }
    ' "$1"
}

has_plans=0
if [ -d docs/superpowers/plans ]; then
    plan_list=$(find docs/superpowers/plans -maxdepth 1 -type f ! -name 'README.md' | sort)
    if [ -n "$plan_list" ]; then
        has_plans=1
    fi
fi
if [ "$has_plans" -eq 1 ]; then
    approved_found=0
    if [ -d docs/superpowers/specs ]; then
        for spec in docs/superpowers/specs/*.md; do
            [ -f "$spec" ] || continue
            if spec_is_approved "$spec"; then
                approved_found=$((approved_found + 1))
            fi
        done
    fi
    if [ "$approved_found" -gt 0 ]; then
        echo "OK: 存在实现计划，且找到 ${approved_found} 份顶部 status: approved 规格"
    else
        echo "FAIL: 存在实现计划，但 docs/superpowers/specs/ 中没有顶部 status: approved 的唯一规格"
        FAILED=1
    fi
else
    echo "OK: 尚无实现计划，审批标记检查跳过"
fi

# 5. 设计文档（docs/superpowers/specs/*.md）元数据与职责边界
spec_metadata_valid() {
    awk '
        BEGIN { state = 0; date_count = 0; status_count = 0; status_ok = 0 }
        { sub(/\r$/, "") }
        NR == 1 {
            if ($0 == "---") { state = 1; next }
            exit
        }
        state == 1 {
            if ($0 == "---") { state = 2; next }
            if ($0 ~ /^date[[:space:]]*:[[:space:]]*[^[:space:]]/) date_count++
            if ($0 ~ /^status[[:space:]]*:/) {
                status_count++
                value = $0
                sub(/^status[[:space:]]*:[[:space:]]*/, "", value)
                sub(/[[:space:]]+$/, "", value)
                if (value == "draft" || value == "approved" || value == "superseded") status_ok = 1
            }
        }
        END {
            if (state == 2 && date_count == 1 && status_count == 1 && status_ok == 1) exit 0
            exit 1
        }
    ' "$1"
}

spec_out_of_scope_lines() {
    awk '
        { sub(/\r$/, "") }
        /^[[:space:]]*(```|~~~)/ { in_code = !in_code; next }
        in_code { next }
        {
            line = $0
            if (line ~ /^#{1,6}[[:space:]]/ && line ~ /(下一步|后续计划|后续任务|任务清单|待办|交接|进度|实施计划|供后续|后续 Agent|评审要点|本轮范围|本轮完成|计划)/) {
                print FNR ": " line
                next
            }
            if (line ~ /(后续 Agent|供后续|后续详细设计任务|任务清单|下一步|交接历史|本轮完成|本轮范围|评审要点|后续计划|后续任务|待办)/) {
                print FNR ": " line
            }
        }
    ' "$1"
}

spec_doc_count=0
spec_doc_errors=0
if [ -d docs/superpowers/specs ]; then
    while IFS= read -r spec; do
        [ -n "$spec" ] || continue
        spec_doc_count=$((spec_doc_count + 1))
        if ! spec_metadata_valid "$spec"; then
            echo "FAIL: 设计文档元数据不合法（需 date 与唯一 status: draft/approved/superseded）: $spec"
            spec_doc_errors=$((spec_doc_errors + 1))
        fi
        out_of_scope=$(spec_out_of_scope_lines "$spec")
        if [ -n "$out_of_scope" ]; then
            echo "FAIL: 设计文档包含职责外计划/交接类内容: $spec"
            printf '%s\n' "$out_of_scope" | sed 's/^/  /'
            spec_doc_errors=$((spec_doc_errors + 1))
        fi
    done <<< "$(find docs/superpowers/specs -maxdepth 1 -type f -name '*.md' | sort)"
fi
if [ "$spec_doc_errors" -eq 0 ]; then
    echo "OK: 设计文档元数据与职责边界检查通过 (${spec_doc_count} 个)"
else
    FAILED=1
fi

# 6. 自写 C/C++ 源码基础静态规则
CPP_SOURCES=$(find . -type d \( \
    -name .git -o -name refs -o -name build -o -name third_party -o -name third-party \
    -o -name 3rdparty -o -name vendor -o -name external -o -name generated \
    -o -name node_modules -o -name __pycache__ -o -name .cache -o -name dist -o -name out \
    \) -prune -o -type f \( \
    -name '*.c' -o -name '*.cc' -o -name '*.cpp' -o -name '*.cxx' \
    -o -name '*.h' -o -name '*.hh' -o -name '*.hpp' -o -name '*.hxx' \
    \) ! -name '*.generated.*' ! -name '*_generated.*' ! -name '*.g.*' ! -name '*.pb.*' -print | sort)

if [ -z "$CPP_SOURCES" ]; then
    echo "OK: 未发现自写 C/C++ 源码，静态规则检查跳过"
else
    cpp_count=0
    cpp_errors=0
    while IFS= read -r src; do
        [ -n "$src" ] || continue
        cpp_count=$((cpp_count + 1))
        if awk 'index($0, "\t") { found = 1 } END { exit found ? 0 : 1 }' "$src"; then
            echo "FAIL: 源码包含 TAB: $src"
            cpp_errors=$((cpp_errors + 1))
        fi
        if grep -nE '^[[:space:]]*#[[:space:]]*define[[:space:]]+(__|_[A-Z])' "$src" >/dev/null 2>&1; then
            echo "FAIL: 定义保留宏名 (__ 或 _ 加大写字母): $src"
            cpp_errors=$((cpp_errors + 1))
        fi
    done <<< "$CPP_SOURCES"
    if [ "$cpp_errors" -eq 0 ]; then
        echo "OK: C/C++ 源码基础静态规则通过 (${cpp_count} 个文件)"
    else
        FAILED=1
    fi

    # 强制格式：自写 C/C++ 源码须符合仓库根 .clang-format。
    fmt_errors=0
    while IFS= read -r src; do
        [ -n "$src" ] || continue
        fmt_output=$("$CLANG_FORMAT_BIN" --dry-run --Werror "$src" 2>&1)
        fmt_rc=$?
        if [ "$fmt_rc" -ne 0 ]; then
            echo "FAIL: 源码格式不符合 .clang-format（运行 clang-format -i）: $src"
            printf '%s\n' "$fmt_output" | head -n 5 | sed 's/^/  /'
            fmt_errors=$((fmt_errors + 1))
        fi
    done <<< "$CPP_SOURCES"
    if [ "$fmt_errors" -eq 0 ]; then
        echo "OK: C/C++ 源码格式检查通过 (${cpp_count} 个文件)"
    else
        FAILED=1
    fi

    # 辰至半导体嵌入式软件编程规范 V0.3 的可机检规则。
    CODING_STANDARD_SCRIPT="$SCRIPT_DIR/check_coding_standard.py"
    if [ ! -f "$CODING_STANDARD_SCRIPT" ]; then
        echo "FAIL: 缺少编码规范机检脚本 scripts/check_coding_standard.py"
        FAILED=1
    elif printf '%s\n' "$CPP_SOURCES" | "$PYTHON" "$CODING_STANDARD_SCRIPT" \
            --root "$ROOT"; then
        :
    else
        FAILED=1
    fi
fi

# 6b. 设计文档中的 C/C++ 代码块格式（强制与仓库根 .clang-format 一致）
DOC_FORMAT_SCRIPT="$SCRIPT_DIR/check_doc_code_format.py"
if [ ! -f "$DOC_FORMAT_SCRIPT" ]; then
    echo "FAIL: 缺少设计文档代码块格式检查脚本 scripts/check_doc_code_format.py"
    FAILED=1
elif "$PYTHON" "$DOC_FORMAT_SCRIPT" --root "$ROOT" --clang-format "$CLANG_FORMAT_BIN" \
        --style "$ROOT/.clang-format"; then
    :
else
    FAILED=1
fi

# 7. 需求追溯检查
if [ -f docs/requirements/check.py ]; then
    if "$PYTHON" docs/requirements/check.py; then
        echo "OK: 需求追溯检查通过"
    else
        echo "FAIL: 需求追溯检查失败"
        FAILED=1
    fi
fi

# 8. 产品构建与主机测试（存在 CMakeLists.txt 后启用）
if [ -f CMakeLists.txt ]; then
    product_checked=1
    # The default tree bootstraps the vendored sources. Explicit overrides
    # retain the original preflight and never fall back to vendored/system packages.
    HOST_DEPS="${HOST_DEPS:-}"
    if [ -n "$HOST_DEPS" ]; then
        deps_missing=0
        for pkg_config in \
            "$HOST_DEPS/lib/cmake/ZeroMQ/ZeroMQConfig.cmake" \
            "$HOST_DEPS/share/cmake/cppzmq/cppzmqConfig.cmake" \
            "$HOST_DEPS/lib/cmake/GTest/GTestConfig.cmake"; do
            if [ ! -f "$pkg_config" ]; then
                deps_missing=1
            fi
        done
        if [ "$deps_missing" -ne 0 ]; then
            echo "TOOL-MISSING: 缺少主机依赖前缀 $HOST_DEPS 中的 ZeroMQ/cppzmq/GTest 固定版本包配置（设置 HOST_DEPS）" >&2
            exit 2
        fi
    fi
    tools_missing=0
    for tool in cmake ctest ninja; do
        if ! command -v "$tool" >/dev/null 2>&1; then
            echo "TOOL-MISSING: 缺少必要构建工具 $tool" >&2
            tools_missing=1
        fi
    done
    if [ "$tools_missing" -ne 0 ]; then
        exit 2
    fi

    BUILD_DIR="build/verify-tests"
    build_ok=1
    list_output=""
    if cmake -S tests -UIBCS_DEPS_PREFIX -B "$BUILD_DIR" -G Ninja -DCMAKE_BUILD_TYPE=Debug \
        -DCMAKE_PREFIX_PATH="$HOST_DEPS"; then
        HOST_DEPS="${HOST_DEPS:-$ROOT/$BUILD_DIR/_deps/prefix}"
        if ! cmake --build "$BUILD_DIR"; then
            echo "FAIL: 主机构建失败"
            build_ok=0
        elif [ -f "$BUILD_DIR/build.ninja" ] && grep -q 'ibcs_scenario_host' "$BUILD_DIR/build.ninja"; then
            if ! cmake --build "$BUILD_DIR" --target ibcs_scenario_host ibcs_scenario_card; then
                echo "FAIL: 场景目标构建失败"
                build_ok=0
            else
                echo "OK: 已显式构建场景目标 ibcs_scenario_host / ibcs_scenario_card"
            fi
        fi
    else
        echo "FAIL: 主机配置失败（CMAKE_PREFIX_PATH=$HOST_DEPS）"
        build_ok=0
    fi
    if [ "$build_ok" -eq 1 ]; then
        list_output=$(cd "$BUILD_DIR" && ctest -N 2>/dev/null)
        registered=$(printf '%s\n' "$list_output" | awk '/Total Tests:/ { print $3 }')
        case "$registered" in
            ''|*[!0-9]*) registered=0 ;;
        esac
        if [ "$registered" -eq 0 ]; then
            echo "FAIL: 主机测试未注册任何用例"
            build_ok=0
        else
            ctest_output=$(cd "$BUILD_DIR" && ctest --output-on-failure 2>&1)
            ctest_rc=$?
            printf '%s\n' "$ctest_output"
            summary=$(printf '%s\n' "$ctest_output" | sed -n \
                's/^\([0-9][0-9]*\)% tests passed, \([0-9][0-9]*\) tests failed out of \([0-9][0-9]*\).*/\1 \2 \3/p' | tail -n 1)
            if [ "$ctest_rc" -ne 0 ] || [ -z "$summary" ]; then
                echo "FAIL: 主机测试执行失败（退出码 $ctest_rc，注册 $registered 个用例）"
                build_ok=0
            else
                set -- $summary
                test_pct=$1
                test_failed=$2
                test_ran=$3
                if [ "$test_pct" -ne 100 ] || [ "$test_failed" -ne 0 ] || [ "$test_ran" -ne "$registered" ]; then
                    echo "FAIL: 主机测试用例计数不符（注册 $registered，执行 $test_ran，失败 $test_failed）"
                    build_ok=0
                elif printf '%s\n' "$ctest_output" | grep -qE 'The following tests did not run:|\*\*\*Skipped|\*\*\*Not Run'; then
                    echo "FAIL: 主机测试存在跳过、禁用或未运行用例"
                    build_ok=0
                else
                    echo "OK: 主机构建与测试通过 ($registered 个用例全部执行)"
                fi
            fi
        fi
    fi
    if [ "$build_ok" -eq 1 ] && \
        printf '%s\n' "$list_output" | grep -Eq 'Test[[:space:]]+#[0-9]+: T013$' && \
        printf '%s\n' "$list_output" | grep -Eq 'Test[[:space:]]+#[0-9]+: T023$'; then
        if ! run_special_tree "最小限额树" "build/verify-tests-m38" \
            "-DIBCS_MAX_MESSAGE_BYTES=38" "T013" 0; then
            FAILED=1
        fi
        if ! run_special_tree "顺序策略树" "build/verify-tests-ordered" \
            "-DIBCS_RESULT_PREFER_LATEST=0" "T023" 1; then
            FAILED=1
        fi
    fi
    if [ "$build_ok" -ne 1 ]; then
        FAILED=1
    fi
else
    echo "OK: 未发现 CMakeLists.txt，产品构建检查跳过"
fi

if [ "$FAILED" -ne 0 ]; then
    echo "FAILED: 验证未通过（详见以上失败项；不代表产品通过）" >&2
    exit 1
fi
if [ "$product_checked" -eq 1 ]; then
    echo "PASS: Harness 检查与主机产品构建/测试全部通过（主机结果不替代双板 V-19）"
else
    echo "PASS: Harness 检查全部通过（仅文档/结构/静态规则；未运行产品测试）"
fi
exit 0
