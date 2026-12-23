# T008 单帧流与非阻塞等待 · V-09 证据索引

- 任务：T008（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-05 共享原件 summary](../../../../V-05/2026-12-23-dev/T008/01/summary.md)：main 分支基准提交 `58f7d8f25d6e4b4bcc002e0b5e72d7f2db93a3eb`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC 09:14–09:21）

## 共享原件（位于 V-05 目录）

- [summary.md](../../../../V-05/2026-12-23-dev/T008/01/summary.md)、[environment.txt](../../../../V-05/2026-12-23-dev/T008/01/environment.txt)、[red.log](../../../../V-05/2026-12-23-dev/T008/01/red.log)、[green.log](../../../../V-05/2026-12-23-dev/T008/01/green.log)、[inspect.log](../../../../V-05/2026-12-23-dev/T008/01/inspect.log)、[verify.log](../../../../V-05/2026-12-23-dev/T008/01/verify.log)、[self-test.log](../../../../V-05/2026-12-23-dev/T008/01/self-test.log)、[git-state.txt](../../../../V-05/2026-12-23-dev/T008/01/git-state.txt)

## 输入、预期、实际

| 项 | 预期 | 实际 |
|---|---|---|
| 显式 0 预算 | 未连接 PUSH 立即发送最多非阻塞尝试一次并返回 `TIMEOUT`；有消息立即接收在无数据时返回 `TIMEOUT`、长度槽 0 | 通过（`Stream.UnconnectedSend`、`Stream.ImmediateRecvThenPayload`）；见 [green.log](../../../../V-05/2026-12-23-dev/T008/01/green.log) |
| 正预算等待 | 未连接 PUSH 在正预算内按剩余时间轮询可写，耗尽返回 `TIMEOUT` 且不占用消息队列；随后同句柄可发送 | 通过（20 ms 短预算约 21 ms 返回 `TIMEOUT`，连接后发送 `OK`）；见 [green.log](../../../../V-05/2026-12-23-dev/T008/01/green.log) |
| 单一截止点与重算 | `EAGAIN`、`EINTR`、虚假就绪与分片返回 0 回到同一 `IBCS_DEADLINE_T` 重算；数据就绪后在预算内返回 | 源码核对与正常等待路径通过；见 [inspect.log](../../../../V-05/2026-12-23-dev/T008/01/inspect.log)；`EINTR` 信号中断实际注入未执行 |
| 流请求/应答超时、重建与迟答隔离 | 请求延迟到达、应答延迟、重建失败、A 超时后 B 与迟答隔离、无自动重发 | 未在本项执行（T008 仅流路径，无 RPC `callChannel`；留待 T009 及后续故障注入任务） |
| 关闭 LINGER 与故障失效 | `PROTOCOL`/`IO`/`NOMEM` 以零 LINGER 关闭并失效，后续操作 `STATE`，关闭可用 | 实现与调用点核对见 [inspect.log](../../../../V-05/2026-12-23-dev/T008/01/inspect.log)；确定性注入未执行 |

## 结论

- 本证据只证明流 `send`/`recv` 的显式 0 预算、短正预算、空接收立即超时与同一单调截止点的轮询重算实现，属 V-09 的主机预验证部分。
- V-09 要求的请求/应答各阶段延迟、重建失败、迟答隔离、信号中断注入与对端未上线语义未在本项执行；`docs/requirements/03-verification.md` 中 V-09 保持“未执行”。未修改追溯矩阵，未执行双板验证。
