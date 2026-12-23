# T002 公开头与预处理配置 · V-21 证据（运行 02：格式统一与强制 clang-format 规则）

- 任务：T002 后续格式统一（用户 2026-12-23 指示；[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md) 的 T002 交付物格式同步）
- 现场：main 分支，基准提交 `c3f761ec472759205552398839b282219a63e468`；工作区含本项改动未提交，见 [git-state.txt](git-state.txt)
- 时间：2026-12-23（UTC 06:23–06:36）
- 平台：WSL2 Ubuntu 22.04.5（x86_64）；GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；主机依赖前缀 `/home/tangyp/ibcs-deps/host`
- 候选版本标识：`dev`（开发工作树，基于 `c3f761e`）

## 共享原件

- [environment.txt](environment.txt)：工具链、依赖前缀与仓库根 `.clang-format` 快照
- [selftest-red.log](selftest-red.log)：新增自测用例后旧验证逻辑 40 / 45 通过（5 项新用例按预期失败）
- [verify-format-red.log](verify-format-red.log)：`verify.sh` 加入格式检查后、格式化前真实仓库失败（2 个公开头、9 个设计文档 C/C++ 代码块格式不合规）
- [headers-sync.log](headers-sync.log)：公开头与 03 §1/§6 格式化代码块逐字 `MATCH`；06 §6.1 与 03 §1 一致；5 个自写源文件与 9 个设计文档代码块 `clang-format --dry-run --Werror` 通过；新文件 SHA-256
- [verify.log](verify.log)：最终 `./scripts/verify.sh` 输出与 `verify_exit=0`
- [self-test.log](self-test.log)：`./scripts/verify.sh --self-test` 输出与 `self_test_exit=0`（45 / 45）
- [git-state.txt](git-state.txt)：Git SHA 与工作区状态

## 输入、预期、实际

| 项 | 输入 | 预期 | 实际 |
|---|---|---|---|
| 设计文档 C/C++ 代码块格式 | `docs/superpowers/specs/` 全部 C/C++ 代码块（03 2 个、06 7 个） | 符合仓库根 `.clang-format`，仅空白/换行变化不改语义 | 格式化后 9 / 9 通过；`git diff` 仅代码块行变化；见 [headers-sync.log](headers-sync.log) |
| 自写 C/C++ 源文件格式 | `include/ibcs.h`、`include/ibcs_config.h`、`src/config.hpp`、`tests/tools/deps.cpp`、`tests/unit/config.cpp` | 全部符合 `.clang-format` | 5 / 5 通过；见 [headers-sync.log](headers-sync.log) |
| 公开头与设计代码块同步 | 03 §1/§6 代码块格式化结果 | 公开头逐字一致；06 §6.1 与 03 §1 一致 | `VERBATIM include/ibcs.h: MATCH`、`VERBATIM include/ibcs_config.h: MATCH`、`06 §6.1 block == 03 §1 block: True` |
| `verify.sh` 强制格式检查 | 未格式化的 2 个公开头与 9 个代码块 | 失败并列出文件/位置 | 格式化前 `verify_exit=1`，逐项 `FAIL: 源码格式不符合 .clang-format` / `FAIL: 设计文档 C/C++ 代码块格式不符合 .clang-format`；见 [verify-format-red.log](verify-format-red.log) |
| 自测扩充 | 新增源码格式合规/不合规、设计文档代码块合规/不合规、缺少 clang-format 返回 2 共 5 项 | 新用例在旧逻辑红灯、新逻辑绿灯 | 旧逻辑 40 / 45；新逻辑 45 / 45；见 [selftest-red.log](selftest-red.log)、[self-test.log](self-test.log) |
| 回归 | `./scripts/verify.sh`（含 CTest `T001`/`T002`） | 退出码 0，2 个用例全部执行 | `verify_exit=0`，“C/C++ 源码格式检查通过 (5 个文件)”“设计文档 C/C++ 代码块格式通过 (9 个代码块)”“主机构建与测试通过 (2 个用例全部执行)”；见 [verify.log](verify.log) |

## 结论

- 设计的 9 个 C/C++ 代码块与当前全部 5 个自写 C/C++ 源文件已统一遵循仓库 `.clang-format`；公开头与设计代码块逐字同步；`verify.sh` 已强制检查自写源码与设计文档代码块格式，缺少 clang-format 退出 2；自测覆盖扩至 45 项并通过。
- 本项仅调整格式与验证规则，未改变设计语义、接口签名、需求确认等级或任何 V 项状态（V-12、V-17、V-21 仍为“未执行”），未修改追溯矩阵；未执行双板验证。
