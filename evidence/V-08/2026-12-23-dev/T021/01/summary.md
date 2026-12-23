# T021 连续观测与有效空结果 · V-08 证据索引

- 任务：T021（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-05 共享原件 summary](../../../../V-05/2026-12-23-dev/T021/01/summary.md)：main 分支基准提交 `2f49341127c7113995c67a79ddad4dd1b5d460e7`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC；原件时间戳约 14:20–14:35Z）
- **状态声明：V-08 仍为“未执行”；本索引仅复用 V-05 共享原件的主机预验证片段，不改变 V-08 或 V-05 状态。**

## 共享原件（位于 V-05 目录）

- [summary.md](../../../../V-05/2026-12-23-dev/T021/01/summary.md)、[environment.txt](../../../../V-05/2026-12-23-dev/T021/01/environment.txt)、[red.log](../../../../V-05/2026-12-23-dev/T021/01/red.log)、[green.log](../../../../V-05/2026-12-23-dev/T021/01/green.log)、[inspect.log](../../../../V-05/2026-12-23-dev/T021/01/inspect.log)、[verify.log](../../../../V-05/2026-12-23-dev/T021/01/verify.log)、[self-test.log](../../../../V-05/2026-12-23-dev/T021/01/self-test.log)、[git-state.txt](../../../../V-05/2026-12-23-dev/T021/01/git-state.txt)
- S05 双端工件：[s05/profile.txt](../../../../V-05/2026-12-23-dev/T021/01/s05/profile.txt)、[s05/profile.txt.host.events](../../../../V-05/2026-12-23-dev/T021/01/s05/profile.txt.host.events)、[s05/profile.txt.card.events](../../../../V-05/2026-12-23-dev/T021/01/s05/profile.txt.card.events)、[s05/timeline.host.txt](../../../../V-05/2026-12-23-dev/T021/01/s05/timeline.host.txt)、[s05/timeline.card.txt](../../../../V-05/2026-12-23-dev/T021/01/s05/timeline.card.txt)、[s05/payloads.host.txt](../../../../V-05/2026-12-23-dev/T021/01/s05/payloads.host.txt)、[s05/payloads.card.txt](../../../../V-05/2026-12-23-dev/T021/01/s05/payloads.card.txt)

## 输入、预期、实际

| 项 | 预期 | 实际 |
|---|---|---|
| 两线程分别使用控制和持续结果通道 | 控制线程独占 CTRL 句柄、结果线程独占 RESULT 句柄；各有本地状态，同一时刻可并发查询与接收 | 通过：host `open_ctrl`/`close_ctrl` 属同一控制线程，`open_result`/`close_result` 属另一结果线程，两类属主互异；卡端控制线程与结果生产线程同样各自 `open`/`close` 同一句柄且属主互异；查询与结果帧在事件文件中独立记录并按 commandId/run/seq 关联；见共享原件 [s05/timeline.host.txt](../../../../V-05/2026-12-23-dev/T021/01/s05/timeline.host.txt)、[s05/timeline.card.txt](../../../../V-05/2026-12-23-dev/T021/01/s05/timeline.card.txt) |
| 关闭、重开 RESULT，控制请求仍得自身答复 | 结果线程置退出标志并由所有者关闭 RESULT，随后所有者重开；控制线程在关闭窗口持续 QUERY 且每笔回复属于自身请求，CTRL 不被关闭 | 通过：`close_result`#1 与 `open_result`#2 之间存在 3 次关闭窗口 QUERY（总查询 28–38 次），全部回复 `status=0`、commandId/实例与请求一致、状态 `RUNNING`/run 5；host CTRL 在 RESULT 关闭期间未关闭，全部 CTRL 请求/回复帧与卡端一一对应；`close_result=2`、`open_result=2`；见共享原件 [s05/timeline.host.txt](../../../../V-05/2026-12-23-dev/T021/01/s05/timeline.host.txt) 与 [s05/profile.txt.host.events](../../../../V-05/2026-12-23-dev/T021/01/s05/profile.txt.host.events) |
| 算法不因本地关闭被隐式停止 | 关闭/重开 RESULT 不产生 STOP 命令；关闭窗口内卡端保持运行状态并继续回答 QUERY | 通过：卡端处理 START 2 次、STOP 2 次，首个 STOP 的 commandId 大于全部关闭窗口查询 commandId；关闭窗口查询回复均为 `RUNNING/run 5`，卡端 `starts=2`、`stops=2`、查询 28 次；无隐式 STOP；见共享原件 [s05/timeline.card.txt](../../../../V-05/2026-12-23-dev/T021/01/s05/timeline.card.txt) |
| 重开后恢复接收且无串包 | 重开后核对批次继续接收，合格结果按实例/批次/来源/序号采信，旧批次与新批次不串用；共享 context 不因单通道关闭而终止 | 通过：重开后批次一继续采信 seq 100–103（关闭前 2 条 + 重开后 2 条），批次二切换前撤销资格，晚到批次一 seq 104–109 与旧批次 seq 900 被 `reject_stale` 拒绝，批二次采纳 seq 200/201（2/0 目标），`stale_deliveries=0`，观察者 A/B 各 6 次且只在新批次资格窗口内分发；控制通道全程可用；负对照 `s05_no_close_queries` 构建成功且 `check_case T021` 退出 8；见共享原件 [red.log](../../../../V-05/2026-12-23-dev/T021/01/red.log)、[green.log](../../../../V-05/2026-12-23-dev/T021/01/green.log) |

## 说明与边界

- 本索引覆盖 T021 S05 的主机回环 TCP 预验证片段（以及既有 T017 并发通道隔离仍随 `regress_host` 21/21 通过），V-08 还要求双板并发、真实算法与生命周期记录；S05 使用测试夹具产生的控制/结果流量，不代表 PCIe 虚拟网卡双板结果。
- 共享原件与完整输入/预期/实际见 [V-05 summary](../../../../V-05/2026-12-23-dev/T021/01/summary.md)；本索引只复用原件，不改变验证状态，V-08 保持“未执行”。
