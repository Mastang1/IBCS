# T020 启停、查询和未决操作 · V-20 证据索引

- 任务：T020（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-06 共享原件 summary](../../../../V-06/2026-12-23-dev/T020/01/summary.md)：main 分支基准提交 `b03a40632d6d04c04240afd6ae39329e78f1abc0`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC；原件时间戳约 14:03–14:10Z）
- **状态声明：V-20 仍为“未执行”；本索引仅复用 V-06 共享原件的主机分层职责预验证片段，不把 S06 时序夹具当作 V-18/V-19 直连证据，也不改变 V-20 或 V-06 状态。**

## 共享原件（位于 V-06 目录）

- [summary.md](../../../../V-06/2026-12-23-dev/T020/01/summary.md)、[environment.txt](../../../../V-06/2026-12-23-dev/T020/01/environment.txt)、[red.log](../../../../V-06/2026-12-23-dev/T020/01/red.log)、[green.log](../../../../V-06/2026-12-23-dev/T020/01/green.log)、[inspect.log](../../../../V-06/2026-12-23-dev/T020/01/inspect.log)、[verify.log](../../../../V-06/2026-12-23-dev/T020/01/verify.log)、[self-test.log](../../../../V-06/2026-12-23-dev/T020/01/self-test.log)、[git-state.txt](../../../../V-06/2026-12-23-dev/T020/01/git-state.txt)
- 双端工件：[s03/timeline.txt](../../../../V-06/2026-12-23-dev/T020/01/s03/timeline.txt)、[s03/profile.txt.host.events](../../../../V-06/2026-12-23-dev/T020/01/s03/profile.txt.host.events)、[s03/profile.txt.card.events](../../../../V-06/2026-12-23-dev/T020/01/s03/profile.txt.card.events)、[s06/timeline.txt](../../../../V-06/2026-12-23-dev/T020/01/s06/timeline.txt)、[s06/profile.txt.host.events](../../../../V-06/2026-12-23-dev/T020/01/s06/profile.txt.host.events)、[s06/profile.txt.card.events](../../../../V-06/2026-12-23-dev/T020/01/s06/profile.txt.card.events)

## 输入、预期、实际（职责边界）

| 项 | 预期 | 实际 |
|---|---|---|
| 本地发送/受理不证明远端生效 | IBCS 只返回通信状态；应用必须分别保存“服务观测”与“未决操作”，不得把本地入队或 `ACCEPTED` 当运行；`accepted != running` | 通过：S03 seq 5 START 返回 `call=0`、业务 `ACCEPTED/STARTING/7`，主控决策 `accepted=1 running=0 pending_a=1`，须 seq 7 QUERY 得 `RUNNING/7` 才解除未决；seq 20 空闲采样同样保留 `pending_a=1`，卡端真实状态快照显示 `STARTING` 后才执行到 `RUNNING`；见 [s03/timeline.txt](../../../../V-06/2026-12-23-dev/T020/01/s03/timeline.txt) |
| 远端业务拒绝与通信状态分离 | 卡端未就绪拒绝以业务应答返回，通信 `call` 仍为 `OK`；应用识别失败原因且不当作运行；IBCS 不解析业务载荷 | 通过：S03 seq 17 未就绪拒绝 `call=0`（`OK`）、业务 `REJECTED`、`accepted=0 running=0 start_failure=1`，后续查询保持 `IDLE`；卡端与主控业务载荷均为测试夹具 `control.{hpp,cpp}`，未进入 `include`/`src`/线协议；见 [s03/timeline.txt](../../../../V-06/2026-12-23-dev/T020/01/s03/timeline.txt) 与 [inspect.log](../../../../V-06/2026-12-23-dev/T020/01/inspect.log) |
| 已执行但回复超时的分层记录 | 应用区分通信 `TIMEOUT` 与远端真实已执行；不得直接声明启动失败，不自动重发；IBCS 不重放命令 | 通过：S03 seq 25 卡端先记录 `execute/state RUNNING/9`，主控 `call=-3`（`TIMEOUT`）记录 `result_unknown=1`、`start_failure=0`、`pending_a=1`，写门控后迟到回复被丢弃，seq 26 QUERY 得 `RUNNING/9` 才确认；S06 seq 0/6 同样记录未知并在重建查询后确认；`auto_retry_a` 负对照被发送/接收计数 2 检出；见共享原件 [red.log](../../../../V-06/2026-12-23-dev/T020/01/red.log) |
| 旧结果与新批次隔离 | 应用负责旧批次/旧回复隔离；STOP 后旧 `X/7` 观测不得进入下一批次 `X/8`；旧连接回复不得交给重建后的 B；库不自动重发或撤回命令 | 通过：S03 seq 11/14 的旧 `7/703`、`7/704` 均被 `OLD_BATCH` 拒绝，seq 13 新 `8/801` 采纳并保持；S06 旧回复仅在连接 1（写失败），B 在连接 2 得到自身答复，`old_reply_into_b=0`、`executions_A=1`；`accept_old_batch`、`old_reply_into_b` 负对照均被检出；见共享原件 [s03/timeline.txt](../../../../V-06/2026-12-23-dev/T020/01/s03/timeline.txt)、[s06/timeline.txt](../../../../V-06/2026-12-23-dev/T020/01/s06/timeline.txt) |
| 单接收者/业务协议与夹具边界 | 场景程序仅公开头并链接 `libibcs.so`，业务协议、状态机、时序夹具属于测试夹具（R-29）；S06 夹具只作故障实验，不作直连证据 | 通过：场景 `NEEDED` 仅 `libibcs.so` 与系统库（无 GTest），源文件禁用引用计数 0；`libibcs.so` 恰导五 C 符号；S06 使用 `delay_peer` 回环双连接夹具且输出 `fault_experiment_only=true direct_evidence=false`；产品源码 `src/`/`include/` 相对 HEAD 无差异；见 [environment.txt](../../../../V-06/2026-12-23-dev/T020/01/environment.txt)、[inspect.log](../../../../V-06/2026-12-23-dev/T020/01/inspect.log) |

## 说明与边界

- V-20 要求按架构 §3.1 核对七项取舍并分别检查本地入队、远端业务拒绝、命令已执行但回复超时记录，另需双板记录；本索引仅覆盖 T020 主机场景状态机与夹具职责边界预验证，S06 夹具不作直连证据，真实双板与四场景门禁未执行，V-20 保持“未执行”。
- 共享原件与完整输入/预期/实际见 [V-06 summary](../../../../V-06/2026-12-23-dev/T020/01/summary.md)；本索引仅复用原件，不改变验证状态。
