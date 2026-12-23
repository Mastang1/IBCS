# T020 启停、查询和未决操作 · V-09 证据索引

- 任务：T020（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-06 共享原件 summary](../../../../V-06/2026-12-23-dev/T020/01/summary.md)：main 分支基准提交 `b03a40632d6d04c04240afd6ae39329e78f1abc0`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC；原件时间戳约 14:03–14:10Z）
- **状态声明：V-09 仍为“未执行”；本索引仅复用 V-06 共享原件的主机预验证片段，不把 S06 时序夹具当作 V-18/V-19 直连证据，也不改变 V-09 或 V-06 状态。**

## 共享原件（位于 V-06 目录）

- [summary.md](../../../../V-06/2026-12-23-dev/T020/01/summary.md)、[environment.txt](../../../../V-06/2026-12-23-dev/T020/01/environment.txt)、[red.log](../../../../V-06/2026-12-23-dev/T020/01/red.log)、[green.log](../../../../V-06/2026-12-23-dev/T020/01/green.log)、[inspect.log](../../../../V-06/2026-12-23-dev/T020/01/inspect.log)、[verify.log](../../../../V-06/2026-12-23-dev/T020/01/verify.log)、[self-test.log](../../../../V-06/2026-12-23-dev/T020/01/self-test.log)、[git-state.txt](../../../../V-06/2026-12-23-dev/T020/01/git-state.txt)
- S03 双端工件：[s03/profile.txt](../../../../V-06/2026-12-23-dev/T020/01/s03/profile.txt)、[s03/profile.txt.host.events](../../../../V-06/2026-12-23-dev/T020/01/s03/profile.txt.host.events)、[s03/profile.txt.card.events](../../../../V-06/2026-12-23-dev/T020/01/s03/profile.txt.card.events)、[s03/timeline.txt](../../../../V-06/2026-12-23-dev/T020/01/s03/timeline.txt)、[s03/payloads.txt](../../../../V-06/2026-12-23-dev/T020/01/s03/payloads.txt)
- S06 双端工件：[s06/profile.txt](../../../../V-06/2026-12-23-dev/T020/01/s06/profile.txt)、[s06/profile.txt.host.events](../../../../V-06/2026-12-23-dev/T020/01/s06/profile.txt.host.events)、[s06/profile.txt.card.events](../../../../V-06/2026-12-23-dev/T020/01/s06/profile.txt.card.events)、[s06/timeline.txt](../../../../V-06/2026-12-23-dev/T020/01/s06/timeline.txt)、[s06/payloads.txt](../../../../V-06/2026-12-23-dev/T020/01/s06/payloads.txt)

## 输入、预期、实际

| 项 | 预期 | 实际 |
|---|---|---|
| A 超时后同一句柄重建新 REQ 查询 B，旧回复不串入 B（S06 延迟请求到达） | A 提交后超时，库隔离旧 REQ 与迟到回复；原句柄重建新 REQ 提交 B 只得到 B 自己的空闲答复；A 只在 B 空闲后执行一次，A 回复仅走旧连接且不重发；空闲采样不清除未决、冲突受阻 | 通过：夹具事件次序 `buffered A@1→handshake@2→B request/reply@2(IDLE/0)→A request/execute/reply@1(outcome=-1)`；主控 A `call=-3`、`result_unknown=1`、`pending_a=1`，B 空闲后仍保留未决并本地阻止冲突 START（`conflicting_starts=0`），等待标记后查询得 `RUNNING/7`、观测 `7/702` 并解除未决；`executions_A=1`、A 未重发，host B 回复帧与卡端 B 回复帧一致；见共享原件 [s06/timeline.txt](../../../../V-06/2026-12-23-dev/T020/01/s06/timeline.txt) |
| 已执行但回包超时；旧连接断开后延迟回复（S06 延迟回复） | 主控超时记结果未知且不直接声明启动失败；旧连接关闭后释放的 A 回复写旧连接失败并回待收；随后 B 不得获得 A 的答案；A 仅执行一次 | 通过：次序 `A request/execute@1→old closed@1→A reply@1(outcome=-1)→await receive@1→handshake@2→B request/reply@2(RUNNING/8,8/802)`；主控 seq 6 `call=-3`、`start_failure=0`、`result_unknown=1`、`pending_a=1`，seq 7 QUERY B 得 `RUNNING/8` 与自身观测 `8/802`，`pending_a=0`、`old_reply_into_b=0`；`executions_A=1`；见共享原件 [s06/timeline.txt](../../../../V-06/2026-12-23-dev/T020/01/s06/timeline.txt) |
| 空闲采样不清除未决操作（S03 与 S06） | 在 START 已受理/未决时 QUERY 返回空闲，不得清除 pending 或放行冲突 START；不自动重试 | 通过：S03 seq 20 空闲采样后 `accepted=1 running=0 pending_a=1`、卡端真实状态 `STARTING/10` 后执行到 `RUNNING/10`，seq 21 冲突受阻、`auto_retries=0`；S06 seq 1 同样 `accepted=1 running=0 pending_a=1`、seq 2 受阻；负对照 `clear_pending_on_idle`、`auto_retry_a` 均被对应断言检出；见共享原件 [red.log](../../../../V-06/2026-12-23-dev/T020/01/red.log) |
| 单预算与重建行为与 T016 一致 | S06 使用同一 IBCS 单预算与重建语义；T016 `Rebuild.Budget`/`Rebuild.Fault` 等既有重建验证继续通过 | 通过：S06 A 显式 500 ms 预算超时、原句柄重建后 B 成功且连接数 2；`regress_host` 20/20 中 `T016` 1.99 s 通过（4 个 `Rebuild.*` 含重建延迟计入 500 ms 单预算）；本轮未修改产品预算/重建逻辑；见共享原件 [green.log](../../../../V-06/2026-12-23-dev/T020/01/green.log) |

## 说明与边界

- V-09 还要求 `timeoutMs=0`、极小值、分阶段预算、EINTR 中断重试、离线与重建失败注入；T004/T009/T015/T016 已覆盖这些主机片段，本索引对应 T020 的实际场景状态机与旧回复隔离片段。S06 夹具仅用于故障实验，不作 V-18/V-19 或双板直连证据；真实双板、PCIe 与四场景门禁未执行，V-09 保持“未执行”。
- 共享原件与完整输入/预期/实际见 [V-06 summary](../../../../V-06/2026-12-23-dev/T020/01/summary.md)；本索引仅复用原件，不改变验证状态。
