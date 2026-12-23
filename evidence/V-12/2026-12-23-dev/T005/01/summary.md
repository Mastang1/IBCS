# T005 共享 context · V-12 证据索引

- 任务：T005（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-08 共享原件 summary](../../../../V-08/2026-12-23-dev/T005/01/summary.md)：main 分支基准提交 `72e6e335865ccf5ba3091bbe3cd180c622ab211e`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC 08:09–08:13）

## 共享原件（位于 V-08 目录）

- [summary.md](../../../../V-08/2026-12-23-dev/T005/01/summary.md)、[environment.txt](../../../../V-08/2026-12-23-dev/T005/01/environment.txt)、[red.log](../../../../V-08/2026-12-23-dev/T005/01/red.log)、[green.log](../../../../V-08/2026-12-23-dev/T005/01/green.log)、[core-inspect.log](../../../../V-08/2026-12-23-dev/T005/01/core-inspect.log)、[verify.log](../../../../V-08/2026-12-23-dev/T005/01/verify.log)、[self-test.log](../../../../V-08/2026-12-23-dev/T005/01/self-test.log)、[git-state.txt](../../../../V-08/2026-12-23-dev/T005/01/git-state.txt)

## 输入、预期、实际

| 项 | 预期 | 实际 |
|---|---|---|
| 进程内共享 context 引用 | 并发首次调用两线程与后续调用返回同一稳定引用 | 通过；见 [green.log](../../../../V-08/2026-12-23-dev/T005/01/green.log) |
| 句柄/通道并发隔离的上下文基础 | 不同线程各自 socket 共享 context，关闭其一后 context 引用稳定，无全局收发锁或共享 socket | 通过（单元级）；见 [green.log](../../../../V-08/2026-12-23-dev/T005/01/green.log) 与 [core-inspect.log](../../../../V-08/2026-12-23-dev/T005/01/core-inspect.log) |

## 结论

- 本证据只证明 M6 共享 context 单元在并发首次使用与独立 socket 稳定性方面符合 06 §5.7，属 V-12 的主机预验证部分。
- V-12 要求的四角色合法/非法操作、端点拒绝、REQ/REP 与 PUSH/PULL 方向、每 RPC 单在途、独立通道并行与关闭隔离、无新增运行时 QoS 接口等运行时行为未在本项执行；`docs/requirements/03-verification.md` 中 V-12 保持“未执行”。未修改追溯矩阵，未执行双板验证。
