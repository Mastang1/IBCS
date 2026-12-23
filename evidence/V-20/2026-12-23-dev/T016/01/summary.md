# T016 迟到请求、旧应答与重建 · V-20 证据索引

- 任务：T016（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-06 共享原件 summary](../../../../V-06/2026-12-23-dev/T016/01/summary.md)：main 分支基准提交 `fc364bedac0b3038eed31ecb6a7e0a907ca7d9a0`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC）

## 共享原件（位于 V-06 目录）

- [summary.md](../../../../V-06/2026-12-23-dev/T016/01/summary.md)、[environment.txt](../../../../V-06/2026-12-23-dev/T016/01/environment.txt)、[red.log](../../../../V-06/2026-12-23-dev/T016/01/red.log)、[green.log](../../../../V-06/2026-12-23-dev/T016/01/green.log)、[inspect.log](../../../../V-06/2026-12-23-dev/T016/01/inspect.log)、[verify.log](../../../../V-06/2026-12-23-dev/T016/01/verify.log)、[self-test.log](../../../../V-06/2026-12-23-dev/T016/01/self-test.log)、[git-state.txt](../../../../V-06/2026-12-23-dev/T016/01/git-state.txt)

## 输入、预期、实际

| 项 | 预期 | 实际 |
|---|---|---|
| 通信与业务状态分离；已执行但回复超时由应用保留未知 | 库只返回 `TIMEOUT`/`NOMEM`/`IO` 等通信结果，不推断远端执行；应用未决标志不因一次空闲查询解除，不自动重放 | 通过：`Rebuild.LateA` 中 A 超时后 B 查询返回空闲，测试驱动 `a_pending_after_idle` 与 `pendingA` 保留，A 仅在释放后执行 1 次且 A 回复丢弃；`Rebuild.LateReply` 覆盖“已执行但回复超时”记录，B 只得到自身答复；`clear_pending` 负对照被检出；见 [green.log](../../../../V-06/2026-12-23-dev/T016/01/green.log) 与 [red.log](../../../../V-06/2026-12-23-dev/T016/01/red.log) |
| 库不解析业务载荷、不重发、不新增私有消息头或业务线程；夹具仅测试使用 | IBCS 透传原始字节，旧 REQ 由库丢弃并按原端点重建；重发/冲突决策归应用；测试夹具和 shim 不进入产品/安装 | 通过：`src/`、`include/`、`cmake/` 无 `delay_peer`/`fault_shim` 引用；`libibcs.so` 仍仅五符号；安装前缀仅公开头/库/包配置；`Rebuild.Fault` 无 `zmq_send` 且对端无 B 观察；`Rebuild.LateA` 记 A 未重发；见 [inspect.log](../../../../V-06/2026-12-23-dev/T016/01/inspect.log) 与 [green.log](../../../../V-06/2026-12-23-dev/T016/01/green.log) |
| 分层职责与单在途恢复 | M2 决定丢弃旧 REQ/重建/失效；M3 负责 socket 与单帧传输；M5 提供单一截止点；重建失败仅可关闭，重建耗时计入 B 预算 | 通过：`Rebuild.Fault` ENOMEM→`NOMEM`/EFAULT→`IO`、仅可关闭；`Rebuild.Budget` 200 ms 重建延迟计入 500 ms 单预算（接收等待约 283/284 ms）；见 [green.log](../../../../V-06/2026-12-23-dev/T016/01/green.log) 与 [red.log](../../../../V-06/2026-12-23-dev/T016/01/red.log)（`budget_reset`/`keep_old_req`/`fault_mapping` 检出） |

## 说明与边界

- V-20 另要求按架构 §3.1 逐项核对七项取舍，并分别检查本地入队、远端业务拒绝、命令已执行但回复超时三类记录；本项覆盖延迟请求/旧应答、已执行但回复超时与重建失败的主机片段，远端业务拒绝、T020 实际场景状态机复核与真实双板记录留待 T020/T030 及双板证据，V-20 保持“未执行”。
- 时序夹具仅用于故障实验，不能计作 V-18 或 V-19 真实直连证据；共享原件与结论见 [V-06 summary](../../../../V-06/2026-12-23-dev/T016/01/summary.md)；本索引仅复用原件，不改变验证状态。
