# T014 关闭及分配故障 · V-09 证据索引

- 任务：T014（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-08 共享原件 summary](../../../../V-08/2026-12-23-dev/T014/01/summary.md)：main 分支基准提交 `bd36b9bd06c796fe71b46b666719a8b7e3b4856e`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC）

## 共享原件（位于 V-08 目录）

- [summary.md](../../../../V-08/2026-12-23-dev/T014/01/summary.md)、[environment.txt](../../../../V-08/2026-12-23-dev/T014/01/environment.txt)、[red.log](../../../../V-08/2026-12-23-dev/T014/01/red.log)、[green.log](../../../../V-08/2026-12-23-dev/T014/01/green.log)、[inspect.log](../../../../V-08/2026-12-23-dev/T014/01/inspect.log)、[verify.log](../../../../V-08/2026-12-23-dev/T014/01/verify.log)、[self-test.log](../../../../V-08/2026-12-23-dev/T014/01/self-test.log)、[git-state.txt](../../../../V-08/2026-12-23-dev/T014/01/git-state.txt)

## 输入、预期、实际

| 项 | 预期 | 实际 |
|---|---|---|
| 待答 REP 的零预算发送 `EAGAIN` | 对 `zmq_send` 注入一次 `EAGAIN`，`timeoutMs=0` 返回 `TIMEOUT`；通道失效后仅可关闭；关闭不设置 LINGER 且首次错误保留 | 通过：`Fault.ReplSend` 断言 `TIMEOUT`、命中 1 次与命中记录、随后发送/接收 `STATE`、关闭 `OK`、`zmq_setsockopt` 调用数 0 且首次错误仍为 `TIMEOUT`；见 [green.log](../../../../V-08/2026-12-23-dev/T014/01/green.log) |
| 分配与不可恢复错误映射 | 初次 `zmq_socket` 与 `zmq_msg_recv` 的 `ENOMEM` 返回 `NOMEM`、`EFAULT` 返回 `IO`，输出槽/长度槽与缓冲后置条件保持 | 通过：`Fault.OpenSocket`、`Fault.RecvFault` 两例均断言状态、空槽/长度 0、缓冲不变与命中记录；见 [green.log](../../../../V-08/2026-12-23-dev/T014/01/green.log) |
| 关闭及清理失败保留首次错误与负对照 | 健康关闭 LINGER 失败返回 `IO` 并清槽；关闭/故障路径不覆盖先前错误；未命中注入必须失败 | 通过：`Fault.Close`/`Fault.CtrlSurvives`/`Fault.ReplSend` 与负对照 A/B/C（`negctl_unhit_exit=8`、`negctl_close_swallow_exit=8`、`negctl_slot_not_cleared_exit=8`）；见 [red.log](../../../../V-08/2026-12-23-dev/T014/01/red.log) |

## 说明与边界

- V-09 还要求延迟请求到达/应答、信号中断按同一截止点重试、对端离线不排队、A 超时后 B 不受 A 迟答影响及重建失败可识别；本项仅覆盖 REP 待答零预算 `EAGAIN` 与分配/关闭错误保留片段，上述场景留待 T015/T016 与双板验证，V-09 保持“未执行”。
- 共享原件与结论见 [V-08 summary](../../../../V-08/2026-12-23-dev/T014/01/summary.md)；本索引仅复用原件，不改变验证状态。
