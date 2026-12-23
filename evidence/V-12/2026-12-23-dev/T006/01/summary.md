# T006 四角色创建与回滚 · V-12 证据索引

- 任务：T006（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-08 共享原件 summary](../../../../V-08/2026-12-23-dev/T006/01/summary.md)：main 分支基准提交 `bfd9e8f422b26a982d557443bc631657bcda9006`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC 08:37–08:41）

## 共享原件（位于 V-08 目录）

- [summary.md](../../../../V-08/2026-12-23-dev/T006/01/summary.md)、[environment.txt](../../../../V-08/2026-12-23-dev/T006/01/environment.txt)、[red.log](../../../../V-08/2026-12-23-dev/T006/01/red.log)、[green.log](../../../../V-08/2026-12-23-dev/T006/01/green.log)、[core-inspect.log](../../../../V-08/2026-12-23-dev/T006/01/core-inspect.log)、[verify.log](../../../../V-08/2026-12-23-dev/T006/01/verify.log)、[self-test.log](../../../../V-08/2026-12-23-dev/T006/01/self-test.log)、[git-state.txt](../../../../V-08/2026-12-23-dev/T006/01/git-state.txt)

## 输入、预期、实际

| 项 | 预期 | 实际 |
|---|---|---|
| REQ/REP 与 PUSH/PULL 绑定方向 | `RPC_SERVER`(REP) 与 `STREAM_TX`(PUSH) 绑定，`RPC_CLIENT`(REQ) 与 `STREAM_RX`(PULL) 连接；连接角色可无对端离线打开 | 通过（单元级，原始 ZeroMQ 绑定探针与离线打开）；见 [green.log](../../../../V-08/2026-12-23-dev/T006/01/green.log) |
| 同地址有意重复绑定 | 第二次绑定返回 `IBCS_IO` 且输出为空，首个 socket 可关闭并在释放后重绑 | 通过；见 [green.log](../../../../V-08/2026-12-23-dev/T006/01/green.log) 与 [core-inspect.log](../../../../V-08/2026-12-23-dev/T006/01/core-inspect.log) |
| 四角色合法/非法操作与运行时行为 | M2 阶段 STATE、open 非法端点 INVALID、每 RPC 单在途、独立通道并行与关闭隔离、无运行时 QoS 接口 | 未在本项执行（T006 仅覆盖 M3 socket 创建与关闭）；留待 T007、后续契约与场景测试 |

## 结论

- 本证据只证明 M3 四角色 socket 类型、绑定/连接方向与重复绑定回滚符合 06 §5.4，属 V-12 的主机预验证部分。
- V-12 要求的 M2 阶段/非法顺序、端点拒绝后的 `INVALID`、单在途、独立通道并行与关闭隔离等运行时行为未在本项执行；`docs/requirements/03-verification.md` 中 V-12 保持“未执行”。未修改追溯矩阵，未执行双板验证。
