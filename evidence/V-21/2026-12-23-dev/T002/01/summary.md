# T002 公开头与预处理配置 · V-21 证据

- 任务：T002（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场：main 分支，基准提交 `abebeb7a586e7979eaec6ca6839db07008d23223`；工作区含本项改动未提交，见 [git-state.txt](git-state.txt)
- 时间：2026-12-23（UTC 05:50–06:16）
- 平台：WSL2 Ubuntu 22.04.5（内核 6.18.58.1-microsoft-standard-WSL2，x86_64）；GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、Git 2.34.1、clang-format 14.0.6；主机依赖前缀 `/home/tangyp/ibcs-deps/host`（libzmq 4.3.5、cppzmq 4.10.0、GTest 1.14.0）
- 候选版本标识：`dev`（未打版本号的开发工作树，基于 `abebeb7`）

## 共享原件

- [environment.txt](environment.txt)：工具链、依赖前缀与文件 SHA-256、网络快照
- [red.log](red.log)：实现前 `check_case T002` 失败（`check_case_exit=8`，默认配置编译因缺少 `include/ibcs.h` 失败）
- [green.log](green.log)：`configure_host build/host`、`check_case T002`（exit 0，`PASS: T002 公开头与预处理配置`）、`regress_host`（2/2 通过，exit 0）
- [override-detail.log](override-detail.log)：覆盖构建的 `tests/unit/config.cpp` 编译命令含五个 `-D` 定义（含显式 `=0`）与 `Config.ZeroOverride` GTest 输出（`[  PASSED  ] 1 test.`）；默认构建不含该目标
- [headers-inspect.log](headers-inspect.log)：`include/ibcs.h`、`include/ibcs_config.h` 与 03 §1/§6 正文逐字一致；内部 C++ 文件 `clang-format --dry-run --Werror` 通过；无 TAB；LF；新文件 SHA-256
- [verify.log](verify.log)：`./scripts/verify.sh` 输出与 `verify_exit=0`（5 个 C/C++ 源文件静态规则、CTest `T001`/`T002` 2 个用例全部执行）
- [self-test.log](self-test.log)：`./scripts/verify.sh --self-test` 输出与 `self_test_exit=0`（40 / 40）
- [git-state.txt](git-state.txt)：Git SHA 与工作区状态

## 输入、预期、实际

| 项 | 输入 | 预期 | 实际 |
|---|---|---|---|
| 公开头来源 | `include/ibcs.h`、`include/ibcs_config.h` | 与已批准 03 §1/§6 正文逐字一致，不自增宏或函数 | 从 03 文档代码块提取对比均为 `MATCH`；见 [headers-inspect.log](headers-inspect.log) |
| 默认值 `Config.Defaults` | C11/C++17 包含 `ibcs.h`（C++ 另含 `config.hpp`） | 默认值 `4194304 4 4 1000 1` 两语言一致，M7 三个常量与宏一致 | 编译与运行输出一致；见 [green.log](green.log) |
| 边界矩阵 `Config.Matrix` | M 37/38/2147483647/2147483648；SNDHWM、RCVHWM 各 0/1/2147483646/2147483647；超时 0/4294967295/4294967296；策略 0/1/2；首次包含前 `#define` 与命令行 `-D` 两种覆盖方式，均跑 C11/C++17 | 合法域按 03 §6 接受；非法值编译失败且诊断为 `ibcs_config.h` 配置检查；两语言判定一致 | 36 组（18 值 × 2 方式 × 2 语言）全部符合；大值只编译，小值与默认运行输出一致；见 [green.log](green.log) |
| 合法表达式 `Config.Expressions` | `(5U * 1024U * 1024U)`、`(2 + 2)`、`(1000U + 0U)`、`(1 - 1)` | 按宏合法域保留 | 两种覆盖方式、两语言均编译通过 |
| 特殊拒绝 `Config.Reject` | HWM 表达式 `2 & 1`（SND/RCV）、未定义标识符（SND、M） | 编译失败且诊断为目标配置消息，不能误报工具错误 | 两语言、两种覆盖方式均按预期拒绝；策略 2 见矩阵 |
| 缺失头文件负例 `Config.MissingHeader` | 不提供 include 路径编译默认断言源 | 编译失败，且不得计为配置负例成功 | 失败原因为 `ibcs.h: No such file or directory`，分类器判定不计为负例通过 |
| 显式 0 覆盖 `Config.ZeroOverride` | `IBCS_RESULT_PREFER_LATEST=0`、`IBCS_DEFAULT_TIMEOUT_MS=0`，两语言两方式 | 编译成功，运行值 `4194304 4 4 0 0`，GTest `Config.ZeroOverride` 通过 | 直接编译与运行一致；覆盖构建 GTest `[  PASSED  ] 1 test.`；见 [green.log](green.log)、[override-detail.log](override-detail.log) |
| CMake 缓存传播 `Config.CMakeOverride` | 独立配置 `-DIBCS_MAX_MESSAGE_BYTES=38 -DIBCS_SNDHWM=1 -DIBCS_RCVHWM=2147483646 -DIBCS_DEFAULT_TIMEOUT_MS=0 -DIBCS_RESULT_PREFER_LATEST=0` | 非空字符串含显式 0 传播为编译定义，覆盖编译单元构建并运行通过 | `compile_commands.json` 含全部五个 `-D`（含 `=0`）；`ibcs_config_override_tests` 构建通过、GTest 通过 |
| 验证入口 | `./scripts/verify.sh`、`./scripts/verify.sh --self-test` | 退出码 0 | 退出码 0；2 个 CTest 用例全部执行；自测 40 / 40 |

## 结论

- T002 主机预验证通过：公开头逐字采用获批设计，默认值、覆盖值、显式 0 与非法域在 C11/C++17 两种语言、首次包含前定义与命令行覆盖两种方式下判定一致；缺失头文件不计为负例成功；CMake 缓存变量按非空字符串传播且保留显式 0；M7 配置常量一致。
- 本证据仅覆盖 V-21 的预处理默认/覆盖/非法域判定与 CMake 传播部分；V-21 要求的“显式 0 仍立即尝试”（运行时等待行为，T004 起）与库内实际生效值、V-12 的运行时角色/阶段/独占行为、V-17 的独立 C/C++ 调用方链接与五符号导出均未在本项执行。`docs/requirements/03-verification.md` 中 V-12、V-17、V-21 保持“未执行”，未修改追溯矩阵。
- 未执行双板、真实算法或性能验证。
