# T008 单帧流与非阻塞等待 · V-10 证据索引

- 任务：T008（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-05 共享原件 summary](../../../../V-05/2026-12-23-dev/T008/01/summary.md)：main 分支基准提交 `58f7d8f25d6e4b4bcc002e0b5e72d7f2db93a3eb`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC 09:14–09:21）

## 共享原件（位于 V-05 目录）

- [summary.md](../../../../V-05/2026-12-23-dev/T008/01/summary.md)、[environment.txt](../../../../V-05/2026-12-23-dev/T008/01/environment.txt)、[red.log](../../../../V-05/2026-12-23-dev/T008/01/red.log)、[green.log](../../../../V-05/2026-12-23-dev/T008/01/green.log)、[inspect.log](../../../../V-05/2026-12-23-dev/T008/01/inspect.log)、[verify.log](../../../../V-05/2026-12-23-dev/T008/01/verify.log)、[self-test.log](../../../../V-05/2026-12-23-dev/T008/01/self-test.log)、[git-state.txt](../../../../V-05/2026-12-23-dev/T008/01/git-state.txt)

## 输入、预期、实际

| 项 | 预期 | 实际 |
|---|---|---|
| 本地超限 `M+1` | 发送 `M+1` 字节在读写前返回 `LIMIT` 且不提交；接收角色超长先返回 `STATE` | 通过（`M=4194304`，`Stream.DirectionAndLimits`）；见 [green.log](../../../../V-05/2026-12-23-dev/T008/01/green.log) |
| 入站越界 `M+1` | 对端配置更大发送 `M+1` 时本端不交付，表现为 `IO` 或 `TIMEOUT` | 未在本项执行（需独立大上限对端；`ZMQ_MAXMSGSIZE=M` 已在 T006 设置） |
| 接收容量小 1 | 5 字节消息遇 4 字节缓冲返回 `TOO_SMALL`、所需长度 5、哨兵不变，整条已消费不可重取，后续消息正常接收 | 通过（`Stream.TooSmallConsumes`）；见 [green.log](../../../../V-05/2026-12-23-dev/T008/01/green.log) |
| 零容量接收 | 零容量接收非空消息返回 `TOO_SMALL` 与所需长度；接收空消息返回 `OK` 长度 0 | 通过（`Stream.TooSmallConsumes`、`Stream.Empty`）；见 [green.log](../../../../V-05/2026-12-23-dev/T008/01/green.log) |
| 容量相等 | 缓冲容量等于消息长度时 `OK` 且长度相符 | 通过（`Stream.TooSmallConsumes` 3 字节消息与 3 字节缓冲）；见 [green.log](../../../../V-05/2026-12-23-dev/T008/01/green.log) |
| `call` 回复容量与多帧优先 | `call` 回复 `TOO_SMALL`、完整多帧 `PROTOCOL` 优先于容量、服务端待答拒绝/重开、暂停消费与内存峰值 | 未在本项执行（`callChannel`/RPC_SERVER 留待 T009；多帧对端与内存测量留待后续任务） |
| 多帧协议检查实现 | 接收先查 `more()` 返回 `PROTOCOL` 且不复制，再比较容量 | 源码核对见 [inspect.log](../../../../V-05/2026-12-23-dev/T008/01/inspect.log)；确定性多帧注入未执行 |
| 流方向与参数 | 错误方向 `STATE`、空参数 `INVALID`、长度槽清零且不提交网络操作 | 通过（`Stream.DirectionAndLimits`）；见 [green.log](../../../../V-05/2026-12-23-dev/T008/01/green.log) |

## 结论

- 本证据只证明流接收的容量小 1/相等/零容量、`TOO_SMALL` 消费整条与哨兵不变，以及流发送 `M+1` 本地 `LIMIT` 与方向/参数拒绝，属 V-10 的主机预验证部分。
- V-10 要求的完整 `M`/`M+1` 边界、入站越界不交付、`call` 回复容量、服务端待答处理、暂停消费与内存峰值未在本项执行；`docs/requirements/03-verification.md` 中 V-10 保持“未执行”。未修改追溯矩阵，未执行双板验证。
