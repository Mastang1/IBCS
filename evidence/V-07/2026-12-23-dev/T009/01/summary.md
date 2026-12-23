# T009 RPC 往返与服务端阶段 · V-07 证据索引

- 任务：T009（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-04 共享原件 summary](../../../../V-04/2026-12-23-dev/T009/01/summary.md)：main 分支基准提交 `bbe363e5866da6b14c0e6c38f84cbdc18b332d91`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC 09:43–09:48）

## 共享原件（位于 V-04 目录）

- [summary.md](../../../../V-04/2026-12-23-dev/T009/01/summary.md)、[environment.txt](../../../../V-04/2026-12-23-dev/T009/01/environment.txt)、[red.log](../../../../V-04/2026-12-23-dev/T009/01/red.log)、[green.log](../../../../V-04/2026-12-23-dev/T009/01/green.log)、[inspect.log](../../../../V-04/2026-12-23-dev/T009/01/inspect.log)、[verify.log](../../../../V-04/2026-12-23-dev/T009/01/verify.log)、[self-test.log](../../../../V-04/2026-12-23-dev/T009/01/self-test.log)、[git-state.txt](../../../../V-04/2026-12-23-dev/T009/01/git-state.txt)

## 输入、预期、实际

| 项 | 预期 | 实际 |
|---|---|---|
| 不同长度与内嵌零请求 | 长度为 1 至 4 字节且含零字节的请求（`11 00 22 33`、`0A 00 0B`、`0B 00 0C 0D`、`03` 等）按原长度与字节送达服务端，不截断、不改变内容 | 通过（`Rpc.ShortRequest`、`Rpc.ServerPhase`、`Rpc.ReplyTooSmall`、`Rpc.UnconnectedTimeout`、`Rpc.TimeoutRebuild` 服务端接收字节核对）；见 [green.log](../../../../V-04/2026-12-23-dev/T009/01/green.log) |
| 不同长度与内嵌零回复 | 服务端回复（`7F`、`7E 00`、`42 00 43 44`、`41 00 42`、`51 00 52`、`10 00 20 30 40`、`42 00 4F 4B` 等）按原长度与字节交付客户端，尾部输出存储不被改写 | 通过（`Rpc.*` 各用例客户端字节与哨兵核对）；见 [green.log](../../../../V-04/2026-12-23-dev/T009/01/green.log) |
| 回复与请求关联 | 连续多笔调用各自回复与自身请求对应，不串包、不重取旧回复、不自动重放请求 | 通过（`Rpc.ShortRequest` 两笔、`Rpc.ServerPhase` 两笔、`Rpc.ReplyTooSmall` 两笔、`Rpc.TimeoutRebuild` 预热/超时/重建三笔）；见 [green.log](../../../../V-04/2026-12-23-dev/T009/01/green.log) |
| 回复容量边界 | 客户端回复容量小 1 返回 `TOO_SMALL` 与准确长度、缓冲哨兵不变、整条已消费；相等容量成功 | 通过（`Rpc.ReplyTooSmall`）；见 [green.log](../../../../V-04/2026-12-23-dev/T009/01/green.log) |
| 主控供数业务与量级 | 提交长度不同且中间含 0 字节的合法输入，卡端测试算法返回可预测输出，记录典型与最大合法字节、频次与时延 | 未在本项执行（本项仅验证 RPC 透明单帧往返与长度/容量边界；模拟算法与双板量级留待场景与板端任务）；V-07 保持“未执行” |

## 结论

- 本证据只证明 V-07 主控供数所依赖的 RPC 透明单帧请求/回复字节与长度、内嵌零、不同长度、请求应答关联与回复容量边界的主机预验证部分。
- V-07 要求的测试算法、典型与最大合法输入输出字节、频次、处理延时与双板实测未在本项执行；`docs/requirements/03-verification.md` 中 V-07 保持“未执行”。未修改追溯矩阵，未执行双板验证。
