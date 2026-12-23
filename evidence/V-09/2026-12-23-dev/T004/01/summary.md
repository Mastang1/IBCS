# T004 单调等待预算 · V-09 证据

- 任务：T004（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场：main 分支，基准提交 `eb1f639eda5bde0e5a50f17f908ea133f2e02aad`；工作区含本项改动未提交，见 [git-state.txt](git-state.txt)
- 时间：2026-12-23（UTC 07:24–07:28）
- 平台：WSL2 Ubuntu 22.04.5（内核 6.18.58.1-microsoft-standard-WSL2，x86_64）；GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、Git 2.34.1、clang-format 14.0.6；主机依赖前缀 `/home/tangyp/ibcs-deps/host`（libzmq 4.3.5、cppzmq 4.10.0、GTest 1.14.0）
- 候选版本标识：`dev`（未打版本号的开发工作树，基于 `eb1f639`）

## 共享原件

- [environment.txt](environment.txt)：工具链、依赖前缀、文件 SHA-256
- [red.log](red.log)：实现前占位实现 `check_case T004` 失败（`check_case_exit=8`，`IBCS_DEADLINE_T.*` 5 个用例因行为断言失败）
- [green.log](green.log)：`configure_host build/host`、`check_case T004`（exit 0，`IBCS_DEADLINE_T.*` 5 个 GTest 通过）、`regress_host`（4/4 通过，exit 0）
- [verify.log](verify.log)：`./scripts/verify.sh` 输出与 `verify_exit=0`（11 个 C/C++ 源文件静态规则/格式/编码规范机检、9 个设计文档代码块、CTest `T001`–`T004` 4 个用例全部执行）
- [self-test.log](self-test.log)：`./scripts/verify.sh --self-test` 输出与 `self_test_exit=0`（50 / 50）
- [git-state.txt](git-state.txt)：Git SHA 与工作区状态

## 输入、预期、实际

| 项 | 输入 | 预期 | 实际 |
|---|---|---|---|
| 取整与截断 `IBCS_DEADLINE_T.Slice` | `IBCS_DEADLINE_T(0,100)` 在 `nowNs=0/1/25000000/70000000/99999999/100000000/150000000`；`IBCS_DEADLINE_T(0,UINT32_MAX).remainingMs(0)`；`IBCS_DEADLINE_T(0,100).remainingMs(70000000)` | 70 ms 处剩 30 ms（不按两份预算误算）；`UINT32_MAX` 毫秒截到 `INT_MAX`；剩 1 ns 向上取整为 1 ms；恰好到期为 0 且 `expired` 为真；之后保持 0 | 通过；见 [green.log](green.log) |
| 分片与中断 `InterruptedSlices` | 固定起点 `1000000000` ns、预算 50 ms，7 个递增时刻（含 `+1` ns 与截止前后 1 ns） | 剩余依次 50/50/40/25/1/0/0，单调不增，不重置截止点；`expired` 与剩余为 0 一致 | 通过；见 [green.log](green.log) |
| 显式 0 与正预算耗尽 `ZeroBudget` | `(500,0)`、`(500,1)`、以 `nowNs()` 构造的 `(0)` | 显式 0：`immediate()` 为真、起点即 `expired`、剩余 0；正预算：到期前 1 ns 剩 1 ms、到期为 0，且 `immediate()` 前后均为假 | 通过；见 [green.log](green.log) |
| 饱和 `Saturate` | 起点 `UINT64_MAX−5`、预算 100 ms；`(0,UINT32_MAX)` | 加法饱和于 `UINT64_MAX` 不回绕；起点剩 5 ns 得 1 ms、`UINT64_MAX−1` 剩 1 ms、`UINT64_MAX` 到期为 0；巨大预算截到 `INT_MAX` | 通过；见 [green.log](green.log) |
| 时钟换算 `MonotonicNow` | 连续两次 `nowNs()`；`IBCS_DEADLINE_T(60000)` 以 `nowNs()` 查询 | 单调不减；60 s 预算未立即到期且剩余在 1–60000 ms | 通过；见 [green.log](green.log) |
| `ibcs_core` 集成 | `src/deadline.cpp` 并入 `ibcs_core`，单测链接 core | 与 T003 相同的隐藏 PIC 静态库属性与一致的配置定义 | `verify.log` 构建输出显示 `ibcs_core.dir/src/deadline.cpp.o` 与 `tests/unit/deadline.cpp.o` 构建链接通过 |
| 回归与验证入口 | `regress_host`、`./scripts/verify.sh`、`./scripts/verify.sh --self-test` | 退出码 0 | `regress_host` 4/4；`verify.sh` 退出码 0；自测 50 / 50；见 [green.log](green.log)、[verify.log](verify.log)、[self-test.log](self-test.log) |

## 结论

- T004 主机预验证通过：`IBCS_DEADLINE_T` 按 06 §5.6/§6.3 以 `steady_clock` 纳秒与饱和加法构造截止点，`remainingMs` 比较后作差、先除 1000000 再按余数上取整并截到 `INT32_MAX`；零预算、向上取整、饱和与多次分片/中断共享同一截止点均通过，显式 0 与正预算耗尽可区分。
- 本证据仅覆盖 V-09 的等待预算算术与分片/中断共享截止点部分；V-09 要求的请求/应答延迟到达、模拟重建失败、A 超时后 B 与迟答隔离、对端未上线时预算内返回 `TIMEOUT`、无自动重发等运行时行为未在本项执行。`docs/requirements/03-verification.md` 中 V-09 保持“未执行”，未修改追溯矩阵。
- 未执行双板、真实网络路由或性能验证。
