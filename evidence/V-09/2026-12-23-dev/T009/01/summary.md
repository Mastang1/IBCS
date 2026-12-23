# T009 RPC 往返与服务端阶段 · V-09 证据索引

- 任务：T009（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-04 共享原件 summary](../../../../V-04/2026-12-23-dev/T009/01/summary.md)：main 分支基准提交 `bbe363e5866da6b14c0e6c38f84cbdc18b332d91`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC 09:43–09:48）

## 共享原件（位于 V-04 目录）

- [summary.md](../../../../V-04/2026-12-23-dev/T009/01/summary.md)、[environment.txt](../../../../V-04/2026-12-23-dev/T009/01/environment.txt)、[red.log](../../../../V-04/2026-12-23-dev/T009/01/red.log)、[green.log](../../../../V-04/2026-12-23-dev/T009/01/green.log)、[inspect.log](../../../../V-04/2026-12-23-dev/T009/01/inspect.log)、[verify.log](../../../../V-04/2026-12-23-dev/T009/01/verify.log)、[self-test.log](../../../../V-04/2026-12-23-dev/T009/01/self-test.log)、[git-state.txt](../../../../V-04/2026-12-23-dev/T009/01/git-state.txt)

## 输入、预期、实际

| 项 | 预期 | 实际 |
|---|---|---|
| 同一等待预算 | `call` 入口只构造一次 `IBCS_DEADLINE_T`，重建、发送与接收共享该截止点；显式 0 每阶段最多非阻塞尝试一次 | 实现与调用点核对见 [inspect.log](../../../../V-04/2026-12-23-dev/T009/01/inspect.log)；`Rpc.UnconnectedTimeout` 验证 0 与 20 ms 超时，`Rpc.TimeoutRebuild` 验证 100 ms 等待预算；见 [green.log](../../../../V-04/2026-12-23-dev/T009/01/green.log) |
| 对端未上线 | 预算内返回 `TIMEOUT`、`replyLen=0`、缓冲不变；随后上线不得送达旧请求，新 `call` 成功 | 通过（`Rpc.UnconnectedTimeout`：0 与 20 ms 两次 `TIMEOUT`，服务端上线后首条接收仅为新请求 B）；见 [green.log](../../../../V-04/2026-12-23-dev/T009/01/green.log) |
| 已提交后应答超时与复位 | 请求已提交（M3 发送成功）后应答超时返回 `TIMEOUT`；旧 REQ 以零 LINGER 销毁，旧应答隔离；不自动重发；下次调用以同一端点/选项重建 REQ 后新请求成功 | 通过（`Rpc.TimeoutRebuild`：预热后请求 A 100 ms 超时，服务端迟答 `LATE` 本地 `OK` 但不交付客户端；重建后 B 成功收到 `42 00 4F 4B`）；见 [green.log](../../../../V-04/2026-12-23-dev/T009/01/green.log) |
| 未提交超时保持阶段 | 未连接发送超时不触发重建/失效，句柄仍可继续调用 | 通过（`Rpc.UnconnectedTimeout` 两次超时后同句柄仍完成新 `call`）；见 [green.log](../../../../V-04/2026-12-23-dev/T009/01/green.log) |
| 服务端回复超时失效 | 待答发送超时使应答端失效（仅可关闭） | 实现核对见 [inspect.log](../../../../V-04/2026-12-23-dev/T009/01/inspect.log)；公开接口下确定性注入未执行 |
| 请求延迟到达、信号中断与分阶段预算 | 分别延迟请求到达/应答；`EINTR` 按同一截止点重试；发送与接收分阶段消耗预算；重建失败可识别并可关闭 | 未在本项完成（请求 A 迟到应答路径已覆盖；请求到达延迟、`EINTR` 注入、重建失败注入与分阶段耗时测量未执行）；V-09 保持“未执行” |

## 结论

- 本证据证明 V-09 的超时与复位核心路径在主机上的部分预验证：未连接 `call` 的 0/短正预算超时、已提交请求超时后旧 REQ 丢弃与迟到应答隔离、下次调用重建成功、无自动重放，以及显式 0 与单预算构造。
- V-09 要求的请求到达延迟/应答延迟分别注入、等待被信号中断、重建失败注入、分阶段预算核对、对端未上线后重连多进程语义与双板实测未在本项执行；`docs/requirements/03-verification.md` 中 V-09 保持“未执行”。未修改追溯矩阵，未执行双板验证。
