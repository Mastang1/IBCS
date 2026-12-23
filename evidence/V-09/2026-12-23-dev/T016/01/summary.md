# T016 迟到请求、旧应答与重建 · V-09 证据索引

- 任务：T016（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-06 共享原件 summary](../../../../V-06/2026-12-23-dev/T016/01/summary.md)：main 分支基准提交 `fc364bedac0b3038eed31ecb6a7e0a907ca7d9a0`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC）

## 共享原件（位于 V-06 目录）

- [summary.md](../../../../V-06/2026-12-23-dev/T016/01/summary.md)、[environment.txt](../../../../V-06/2026-12-23-dev/T016/01/environment.txt)、[red.log](../../../../V-06/2026-12-23-dev/T016/01/red.log)、[green.log](../../../../V-06/2026-12-23-dev/T016/01/green.log)、[inspect.log](../../../../V-06/2026-12-23-dev/T016/01/inspect.log)、[verify.log](../../../../V-06/2026-12-23-dev/T016/01/verify.log)、[self-test.log](../../../../V-06/2026-12-23-dev/T016/01/self-test.log)、[git-state.txt](../../../../V-06/2026-12-23-dev/T016/01/git-state.txt)

## 输入、预期、实际

| 项 | 预期 | 实际 |
|---|---|---|
| 延迟 A 请求到达时 B 查询不复用 A 迟答（`Rebuild.LateA`） | A 提交后超时由库丢弃旧 REQ 隔离迟答；原句柄重建新 REQ 提交查询 B 只得到 `id_b`；A 只在 B 返回空闲后到达执行 1 次，A 回复仅走旧连接丢弃；未决标志保留；不自动重发 A | 通过：事件顺序 `handshake@1→buffered A→handshake@2→B request→B reply→A request→A execute→A reply(-1)`；`reply_b==id_b`、`executions_a==1`、`a_pending_after_idle` 为真、A 缓冲/交付各 1 次、`zmq_socket` 调用 2 次；见 [green.log](../../../../V-06/2026-12-23-dev/T016/01/green.log) 与 [red.log](../../../../V-06/2026-12-23-dev/T016/01/red.log)（`late_as_b`、`clear_pending`、`no_hold_request` 检出） |
| 延迟 A 回复、旧连接断开后回复并回待收（`Rebuild.LateReply`） | 库已提交超时销毁旧 REQ；对端执行 A 后旧连接关闭，再释放延迟回复并回待收；随后 B 不得获得 A 答案 | 通过：事件顺序 `execute@1(A)→oldClosed@1→reply@1(A,-1)→awaitReceive@1→B request→B reply`；`reply_b==id_b`、`executions_a==1`、B 连接无 A 回复；见 [green.log](../../../../V-06/2026-12-23-dev/T016/01/green.log) 与 [red.log](../../../../V-06/2026-12-23-dev/T016/01/red.log)（`keep_old_req` 检出） |
| 重建失败可识别并可关闭，且 B 未提交（`Rebuild.Fault`） | 重建 `zmq_socket` 分配失败返回 `NOMEM`，其他不可恢复故障返回 `IO`；两者使句柄仅可关闭、无 B 提交、不重发 A | 通过：单独注入 ENOMEM/EFAULT 分别返回 `NOMEM`/`IO`、命中 1 次且记录匹配、`zmq_send` 0 次、对端无 B 观察、A 仅观察 1 次、再次调用 `STATE` 后关闭 `OK`；见 [green.log](../../../../V-06/2026-12-23-dev/T016/01/green.log) 与 [red.log](../../../../V-06/2026-12-23-dev/T016/01/red.log)（`fault_mapping` 检出） |
| 重建计入 B 预算（`Rebuild.Budget`） | 重建与发送/接收共享 M1 入口单一单调截止点，重建耗时不得重置预算 | 通过：重建 `zmq_socket` 注入 200 ms 延迟直通，500 ms 预算下 B 接收等待 `284ms@216713us,283ms@217378us`，总耗时约 `509555us` 未越过截止点；`budget_reset` 负对照等待 500 ms、耗时约 760 ms 被检出；见 [green.log](../../../../V-06/2026-12-23-dev/T016/01/green.log) 与 [red.log](../../../../V-06/2026-12-23-dev/T016/01/red.log) |

## 说明与边界

- V-09 另要求 `timeoutMs=0`、极小值、分阶段预算、EINTR 中断重试与未上线场景；T015 已覆盖单预算/离线/中断，本项覆盖延迟请求到达、延迟应答、重建失败与重建预算主机片段。双板链路、T020 实际场景状态机复核与四场景门禁未在本项执行，夹具不作直连证据，V-09 保持“未执行”。
- 共享原件与结论见 [V-06 summary](../../../../V-06/2026-12-23-dev/T016/01/summary.md)；本索引仅复用原件，不改变验证状态。
