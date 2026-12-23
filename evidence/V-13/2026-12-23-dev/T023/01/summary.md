# T023 双配置慢消费与背压 · V-13 证据索引

- 任务：T023（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-10 共享原件 summary](../../../../V-10/2026-12-23-dev/T023/01/summary.md)：main 分支基准提交 `7a2f31e11236d79787e6b2811592bc2d646eb0e1`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC；环境快照时间约 15:25Z）
- **状态声明：V-13 仍为“未执行”；本索引仅复用 V-10 共享原件的主机预验证片段，不改变 V-13 或 V-10 状态。**

## 共享原件（位于 V-10 目录）

- [summary.md](../../../../V-10/2026-12-23-dev/T023/01/summary.md)、[environment.txt](../../../../V-10/2026-12-23-dev/T023/01/environment.txt)、[red.log](../../../../V-10/2026-12-23-dev/T023/01/red.log)、[green.log](../../../../V-10/2026-12-23-dev/T023/01/green.log)、[inspect.log](../../../../V-10/2026-12-23-dev/T023/01/inspect.log)、[verify.log](../../../../V-10/2026-12-23-dev/T023/01/verify.log)、[self-test.log](../../../../V-10/2026-12-23-dev/T023/01/self-test.log)、[git-state.txt](../../../../V-10/2026-12-23-dev/T023/01/git-state.txt)
- 默认树双端工件：[s07-default/profile.txt](../../../../V-10/2026-12-23-dev/T023/01/s07-default/profile.txt)、[s07-default/profile.txt.host.events](../../../../V-10/2026-12-23-dev/T023/01/s07-default/profile.txt.host.events)、[s07-default/profile.txt.card.events](../../../../V-10/2026-12-23-dev/T023/01/s07-default/profile.txt.card.events)、[s07-default/pair.log](../../../../V-10/2026-12-23-dev/T023/01/s07-default/pair.log)
- 顺序树双端工件：[s07-ordered/profile.txt](../../../../V-10/2026-12-23-dev/T023/01/s07-ordered/profile.txt)、[s07-ordered/profile.txt.host.events](../../../../V-10/2026-12-23-dev/T023/01/s07-ordered/profile.txt.host.events)、[s07-ordered/profile.txt.card.events](../../../../V-10/2026-12-23-dev/T023/01/s07-ordered/profile.txt.card.events)、[s07-ordered/pair.log](../../../../V-10/2026-12-23-dev/T023/01/s07-ordered/pair.log)

## 输入、预期、实际

| 项 | 输入 | 预期 | 实际 |
|---|---|---|---|
| 默认择新：可跳过旧观测且不被旧值覆盖 | 默认树（`IBCS_RESULT_PREFER_LATEST=1`）同批次 run 1 产生 seq 1–5 后升级载荷至 3 MiB 压力；主控暂停至背压与 CTRL 覆盖反馈后按每轮至多 4 条恢复消费 | 默认可跳过旧观测；可见更新有效值不得被旧值覆盖；记录缺口、拒绝、等待与内存 | 通过：本次 `accepted_seq=[4, 8, 12, 17, 19, 20, 21, 22, 23, 24, 25]`，严格递增唯一，`superseded=13`、`gaps=14`、`rejections=0`；最终当前状态为收到最新 seq 25，旧观测只记 `supersede`，未回写；卡端仅覆盖 1 条发送超时未提交的待发旧值（seq 15 → 16），成功发送 24 条；见共享原件 [s07-default/pair.log](../../../../V-10/2026-12-23-dev/T023/01/s07-default/pair.log) |
| 顺序配置：校验已接收序列与过载反馈 | `build/ordered`（`IBCS_RESULT_PREFER_LATEST=0`）运行同一 S07；seq 15 发送超时 | 顺序配置不主动跳过或乱序，过载有明确反馈；校验已接收序列；已接收任务无静默消失 | 通过：卡端 `send` seq 15 返回 `-3` 并记 `overload`/`pause_upstream`/`retry` 各 1 次、`overwrite=0`，重试同一 seq 15 成功后发送至 25（25/25）；主控 `accepted_seq=[1..25]` 连续、`gaps=0`、`superseded=0`、`rejections=0`；CTRL 查询回复携带背压/过载/暂停计数且暂停期间可见；见共享原件 [s07-ordered/pair.log](../../../../V-10/2026-12-23-dev/T023/01/s07-ordered/pair.log) |
| 两种构建 RPC 完整与记录缺口、内存、等待 | 两构建分别显式构建场景目标；主控控制线程并行 QUERY，卡端控制回复；记录等待/到达间隔、CTRL 延迟与 VmHWM | 两种构建均核对 RPC 无误跳（`rpc_missing == 0`），记录缺口、内存与等待；无跨板可比时钟时不虚构帧龄 | 通过：默认树 CTRL 170/170、查询 168，`rpc_missing=0`，等待 131 ms，CTRL 延迟峰值 2682 us，峰值 RSS host 24252 KiB/card 22344 KiB；顺序树 CTRL 131/131、查询 129，`rpc_missing=0`，等待 133 ms，CTRL 延迟峰值 2558 us，峰值 RSS host 24280 KiB/card 22428 KiB；`no_cross_board_clock=true`，仅记录本地间隔与序号；见共享原件 [green.log](../../../../V-10/2026-12-23-dev/T023/01/green.log)、[inspect.log](../../../../V-10/2026-12-23-dev/T023/01/inspect.log) |
| 负对照检出策略偏差 | 临时副本变异：最新选最旧、旧值回写状态、顺序重用序号、顺序静默丢弃且无过载反馈、不触发背压仍继续、RPC 回复缺失、跨批次混入 | 各变异构建成功且 `check_case T023` 退出 8，由对应断言检出 | 通过：七类 S07 变异（含默认树与顺序树适用场景）均被 `SlowConsumer.Order`、每轮最新选择、连续交付、过载/暂停/重试、背压标记、RPC 断言或跨批次校验检出；见共享原件 [red.log](../../../../V-10/2026-12-23-dev/T023/01/red.log) |

## 说明与边界

- V-13 要求真实双板链路与业务流程量级下的两种宏配置实测；本索引仅复用 S07 主机回环 TCP、测试夹具双进程预验证片段，未测量双板、真实业务载荷/频率、允许帧龄、板端内存或控制时延阈值。
- 共享原件与完整输入/预期/实际见 [V-10 summary](../../../../V-10/2026-12-23-dev/T023/01/summary.md)；本索引只复用原件，不改变验证状态，V-13 保持“未执行”。
