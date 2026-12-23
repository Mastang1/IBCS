# T009 RPC 往返与服务端阶段 · V-06 证据索引

- 任务：T009（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-04 共享原件 summary](../../../../V-04/2026-12-23-dev/T009/01/summary.md)：main 分支基准提交 `bbe363e5866da6b14c0e6c38f84cbdc18b332d91`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC 09:43–09:48）

## 共享原件（位于 V-04 目录）

- [summary.md](../../../../V-04/2026-12-23-dev/T009/01/summary.md)、[environment.txt](../../../../V-04/2026-12-23-dev/T009/01/environment.txt)、[red.log](../../../../V-04/2026-12-23-dev/T009/01/red.log)、[green.log](../../../../V-04/2026-12-23-dev/T009/01/green.log)、[inspect.log](../../../../V-04/2026-12-23-dev/T009/01/inspect.log)、[verify.log](../../../../V-04/2026-12-23-dev/T009/01/verify.log)、[self-test.log](../../../../V-04/2026-12-23-dev/T009/01/self-test.log)、[git-state.txt](../../../../V-04/2026-12-23-dev/T009/01/git-state.txt)

## 输入、预期、实际

| 项 | 预期 | 实际 |
|---|---|---|
| 控制类一问一答 | `RPC_CLIENT` 一次 `call` 对应 `RPC_SERVER` 一次 `recv` 与一次 `send`；答复按长度与字节完整交付，调用方再解码业务结果 | 通过（`Rpc.ShortRequest`、`Rpc.ServerPhase`、`Rpc.ReplyTooSmall`）；见 [green.log](../../../../V-04/2026-12-23-dev/T009/01/green.log) |
| 服务端拒绝超长请求后仍答复 | 服务端接收容量不足返回 `TOO_SMALL` 与所需长度、不交付请求内容但已消费请求并进入待答；应用发送一次通用拒绝，客户端收到完整拒绝；重复接收在本地 `STATE` 不消费后续请求 | 通过（`Rpc.ShortRequest`：4 字节请求遇 3 字节缓冲，拒绝 `7F` 送达，下一笔请求正常）；见 [green.log](../../../../V-04/2026-12-23-dev/T009/01/green.log) |
| 控制回复被拒 | 客户端回复缓冲不足时 `call` 返回 `TOO_SMALL` 与准确长度，不把旧回复重取或自动重发；下一笔调用独立成功 | 通过（`Rpc.ReplyTooSmall`）；见 [green.log](../../../../V-04/2026-12-23-dev/T009/01/green.log) |
| 待答期间非法/超限回复 | `INVALID`/`LIMIT` 不提交且保持待答，可改发合法回复；回复成功后回到待收 | 通过（`Rpc.ServerPhase`）；见 [green.log](../../../../V-04/2026-12-23-dev/T009/01/green.log) |
| 超时结果未知、无自动重放与重建 | 已提交请求超时返回 `TIMEOUT`、不推断远端执行；旧 REQ 丢弃并隔离迟到应答；后续调用重建后提交新请求成功；未连接超时不留存请求 | 通过（`Rpc.TimeoutRebuild`、`Rpc.UnconnectedTimeout`）；见 [green.log](../../../../V-04/2026-12-23-dev/T009/01/green.log) |
| 业务控制闭环（启动/查询/停止/拒绝） | 主控识别实际状态与失败原因，覆盖立即完成、先受理后经查询确认运行、启动被拒绝；双板实测 | 未在本项执行（需应用业务协议与模拟/真实卡端场景；本项仅验证库的 RPC 控制原语）；V-06 保持“未执行” |

## 结论

- 本证据只证明 V-06 控制类往返所依赖的 RPC 一问一答、容量不足仍待答与通用拒绝、待答阶段保持/换答、客户端超时隔离与重建、回复容量不足不可重取等库原语的主机预验证部分。
- V-06 要求的业务控制闭环状态转换、报文与调用间隔量级、双板真实链路与性能未在本项执行；`docs/requirements/03-verification.md` 中 V-06 保持“未执行”。未修改追溯矩阵，未执行双板验证。
