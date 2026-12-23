# T021 连续观测与有效空结果 · V-14 证据索引

- 任务：T021（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-05 共享原件 summary](../../../../V-05/2026-12-23-dev/T021/01/summary.md)：main 分支基准提交 `2f49341127c7113995c67a79ddad4dd1b5d460e7`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC；原件时间戳约 14:20–14:35Z）
- **状态声明：V-14 仍为“未执行”；本索引仅复用 V-05 共享原件的主机预验证片段，不改变 V-14 或 V-05 状态。**

## 共享原件（位于 V-05 目录）

- [summary.md](../../../../V-05/2026-12-23-dev/T021/01/summary.md)、[environment.txt](../../../../V-05/2026-12-23-dev/T021/01/environment.txt)、[red.log](../../../../V-05/2026-12-23-dev/T021/01/red.log)、[green.log](../../../../V-05/2026-12-23-dev/T021/01/green.log)、[inspect.log](../../../../V-05/2026-12-23-dev/T021/01/inspect.log)、[verify.log](../../../../V-05/2026-12-23-dev/T021/01/verify.log)、[self-test.log](../../../../V-05/2026-12-23-dev/T021/01/self-test.log)、[git-state.txt](../../../../V-05/2026-12-23-dev/T021/01/git-state.txt)
- S02 双端工件：[s02/profile.txt](../../../../V-05/2026-12-23-dev/T021/01/s02/profile.txt)、[s02/profile.txt.host.events](../../../../V-05/2026-12-23-dev/T021/01/s02/profile.txt.host.events)、[s02/profile.txt.card.events](../../../../V-05/2026-12-23-dev/T021/01/s02/profile.txt.card.events)、[s02/timeline.host.txt](../../../../V-05/2026-12-23-dev/T021/01/s02/timeline.host.txt)、[s02/timeline.card.txt](../../../../V-05/2026-12-23-dev/T021/01/s02/timeline.card.txt)、[s02/payloads.host.txt](../../../../V-05/2026-12-23-dev/T021/01/s02/payloads.host.txt)、[s02/payloads.card.txt](../../../../V-05/2026-12-23-dev/T021/01/s02/payloads.card.txt)

## 输入、预期、实际

| 项 | 预期 | 实际 |
|---|---|---|
| 正常负载目标数量 2、0、0、3 与两次成功空集合新序号 | 四次新推理分别产生 2、0、0、3 个目标；两个空集合均成功且带不同新观测序号，不冒充新采集 | 通过：host `adopt` run 5/seq 100 targets `[11,12]`、seq 101 `[]`、seq 102 `[]`、seq 103 `[31,32,33]`；`Result.Empty` 断言 `counts == [2,0,0,3]`、`seq[1] != seq[2]`（101 != 102）、序号严格递增、`stale_deliveries == 0`；summary `batch1Adopted=4`、`batch1EmptyAdopted=2`；见共享原件 [s02/timeline.host.txt](../../../../V-05/2026-12-23-dev/T021/01/s02/timeline.host.txt) 与 [s02/payloads.host.txt](../../../../V-05/2026-12-23-dev/T021/01/s02/payloads.host.txt) |
| 失败、停止与接收超时注入 | 业务失败作为错误拒绝，不伪造成功空帧；STOP 后与切换期旧批次不分发；接收超时区分于空集合，不凭超时判停、不伪造心跳帧或空帧 | 通过：卡端发送业务失败 seq 104（`Event.status=1`）、错误来源 seq 105（source 2）、停止后旧批次 seq 106、切换期旧批次 seq 107，host 分别 `reject_failure`/`reject_source`/`reject_stale`×2 且无观察者分发；120 ms 空闲接收返回 `-3` 并记录 `timeout`，卡端在 seq 105 与 STOP 间无 `generate`，超时前后无 `adopt`/`observe`；`stale_deliveries=0`；见共享原件 [s02/timeline.host.txt](../../../../V-05/2026-12-23-dev/T021/01/s02/timeline.host.txt)、[s02/timeline.card.txt](../../../../V-05/2026-12-23-dev/T021/01/s02/timeline.card.txt) |
| 伪造空帧或复用序号失败 | 将失败伪装为成功空帧、超时伪造空帧、复用/回退序号必须被断言检出 | 通过：初始红灯把失败当成功空帧，`check_case T021` 退出 8，`Result.Empty` counts 失败为 `[2,0,0,3,0]`；临时副本八类负对照含 `forge_empty_failure`、`reuse_seq`、`fabricate_timeout_empty`、`stale_distributed`、`adopt_pre_start`、`ignore_source`、`open_ctrl_first`、`s05_no_close_queries`，均 `build_exit=0`、`check_exit=8` 且由对应断言检出；见共享原件 [red.log](../../../../V-05/2026-12-23-dev/T021/01/red.log) |
| 产出节奏与接收/采信记录 | 分别记录生成、发送、接收与采信；卡端按步产生，主控连续 `recv` 采信，无逐帧请求 | 通过：S02 卡端 `generate` 11 次、RESULT `send` 11 次，host RESULT `recv` 11 次（另 4 次 CTRL 回复与 1 次超时），`adopt`/观察者各 6 次；CTRL 请求恰 4 次（START/STOP/START/STOP），无逐帧请求；一次超时后等待 STOP 前无新帧；事件时间线见 [s02/timeline.card.txt](../../../../V-05/2026-12-23-dev/T021/01/s02/timeline.card.txt)、[s02/timeline.host.txt](../../../../V-05/2026-12-23-dev/T021/01/s02/timeline.host.txt) |

## 说明与边界

- V-14 还要求双板正常负载产出节奏、接收记录与板端负载量级；本索引仅覆盖 S02/S05 主机回环 TCP 预验证中的目标数量、空集合新序号、失败/停止/超时与旧批次隔离片段，S05 关闭缺口按 S07 判定且本次无跨批次泄露。
- 共享原件与完整输入/预期/实际见 [V-05 summary](../../../../V-05/2026-12-23-dev/T021/01/summary.md)；本索引只复用原件，不改变验证状态，V-14 保持“未执行”。
