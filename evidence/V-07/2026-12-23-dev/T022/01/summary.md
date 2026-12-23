# T022 主控供数往返 · V-07 证据索引

- 任务：T022（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-03 共享原件 summary](../../../../V-03/2026-12-23-dev/T022/01/summary.md)：main 分支基准提交 `bda0aa2cf51c11beecaa6781351effbacb41d277`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC；原件时间戳约 14:41–14:53Z）
- **状态声明：V-07 仍为“未执行”；本索引仅复用 V-03 共享原件的主机预验证片段，不改变 V-07 或 V-03 状态。**

## 共享原件（位于 V-03 目录）

- [summary.md](../../../../V-03/2026-12-23-dev/T022/01/summary.md)、[environment.txt](../../../../V-03/2026-12-23-dev/T022/01/environment.txt)、[red.log](../../../../V-03/2026-12-23-dev/T022/01/red.log)、[green.log](../../../../V-03/2026-12-23-dev/T022/01/green.log)、[inspect.log](../../../../V-03/2026-12-23-dev/T022/01/inspect.log)、[verify.log](../../../../V-03/2026-12-23-dev/T022/01/verify.log)、[self-test.log](../../../../V-03/2026-12-23-dev/T022/01/self-test.log)、[git-state.txt](../../../../V-03/2026-12-23-dev/T022/01/git-state.txt)
- S04 双端工件：[s04/profile.txt](../../../../V-03/2026-12-23-dev/T022/01/s04/profile.txt)、[s04/profile.txt.host.events](../../../../V-03/2026-12-23-dev/T022/01/s04/profile.txt.host.events)、[s04/profile.txt.card.events](../../../../V-03/2026-12-23-dev/T022/01/s04/profile.txt.card.events)、[s04/pair.log](../../../../V-03/2026-12-23-dev/T022/01/s04/pair.log)

## 输入、预期、实际

| 项 | 输入 | 预期 | 实际 |
|---|---|---|---|
| 不同长度且含零字节合法输入往返 | seq 1 `41 00 FF 42`（4 字节）、seq 2 `AA 00`（2 字节）、seq 4 `10 20 30`（3 字节）、seq 12 `7E 00 7F`（3 字节）、seq 20 `55 66`（2 字节）；Event 头 46 字节 | 两端长度与逐字节内容一致；含 `00` 不被字符串截断；回复与请求 op 关联且不同长度不复用旧响应 | 通过：seq 1 请求帧 50 字节/数据 4 字节 → 回复数据 `42ff0041`（50 字节），`reply.op == request.op == 0x42524556`；seq 2 → `00aa`（48 字节）、seq 4 → `302010`（49 字节）、seq 12 → `7f007e`（49 字节）、seq 20 → `6655`（48 字节）；`Binary.Reverse` 断言通过；见共享原件 [s04/pair.log](../../../../V-03/2026-12-23-dev/T022/01/s04/pair.log)、[s04/profile.txt.host.events](../../../../V-03/2026-12-23-dev/T022/01/s04/profile.txt.host.events)、[s04/profile.txt.card.events](../../../../V-03/2026-12-23-dev/T022/01/s04/profile.txt.card.events) |
| 卡端独立计算与主控独立重算 | 反向输入与逆序循环非等长输入（seq 13：4 字节输入、目标 10；seq 14：5 字节输入、目标 3） | 卡端输出可预测；主控独立按索引重算并逐字节比对；不得依赖字符串结束符或旧响应 | 通过：card execute seq 列表 `[1,2,3,4,12,13,14,20]` 与输出 `42ff0041`/`00aa`/`302010`/`7f007e`/`42ff004142ff004142ff`/`050403`/`6655` 一致；host decision 全部按预期（OK=0，业务拒绝=1，通用拒绝=2，容量不足=3，本地超限=4）；合法请求后不同长度向量复用旧响应被 `reuse_old_response` 负对照检出 | 
| 业务拒绝与通用拒绝区分 | 空输入 seq 5/15、声明长度不符/溢出/回绕 seq 7–9、未知操作 seq 10、维度为零/溢出/超限 seq 16–18；短头 seq 6 与服务端接收区不足 seq 11 | 业务拒绝回带任务号且不计算；无法取得内容时用约定无任务号通用拒绝；调用 `call` 通信状态仍为 OK | 通过：seq 5/7/8/9/10/15/16/17/18 回 `REJECTED`（status=1）并回显 op/seq，card reject 原因分别为 `EMPTY_INPUT`/`LENGTH_INVALID`/`UNKNOWN_OP`/`ZERO_DIM`/`DIM_OVERFLOW`/`DIM_TOO_LARGE` 且无 execute；seq 6/11 回 `GENERIC_REJECT`（status=2、op=0、seq=0）且无 execute；host `call` 状态均 OK 或预期 `TOO_SMALL`/`LIMIT`；见共享原件 [red.log](../../../../V-03/2026-12-23-dev/T022/01/red.log) |

## 说明与边界

- V-07 要求真实主控与 TPU 卡之间的二进制往返（提交长度不同且中间含 0 字节的合法输入，卡端测试算法返回可预测输出，核对两端长度、逐字节内容及与请求关联）。本索引仅覆盖主机回环 TCP、模拟 S04 主机/卡端夹具的主机预验证片段；真实双板、真实算法/模型与业务量级未执行。
- 共享原件与完整输入/预期/实际见 [V-03 summary](../../../../V-03/2026-12-23-dev/T022/01/summary.md)；本索引只复用原件，不改变验证状态，V-07 保持“未执行”。
