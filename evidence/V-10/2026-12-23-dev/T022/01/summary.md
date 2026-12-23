# T022 主控供数往返 · V-10 证据索引

- 任务：T022（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-03 共享原件 summary](../../../../V-03/2026-12-23-dev/T022/01/summary.md)：main 分支基准提交 `bda0aa2cf51c11beecaa6781351effbacb41d277`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC；原件时间戳约 14:41–14:53Z）
- **状态声明：V-10 仍为“未执行”；本索引仅复用 V-03 共享原件的主机预验证片段，不改变 V-10 或 V-03 状态。**

## 共享原件（位于 V-03 目录）

- [summary.md](../../../../V-03/2026-12-23-dev/T022/01/summary.md)、[environment.txt](../../../../V-03/2026-12-23-dev/T022/01/environment.txt)、[red.log](../../../../V-03/2026-12-23-dev/T022/01/red.log)、[green.log](../../../../V-03/2026-12-23-dev/T022/01/green.log)、[inspect.log](../../../../V-03/2026-12-23-dev/T022/01/inspect.log)、[verify.log](../../../../V-03/2026-12-23-dev/T022/01/verify.log)、[self-test.log](../../../../V-03/2026-12-23-dev/T022/01/self-test.log)、[git-state.txt](../../../../V-03/2026-12-23-dev/T022/01/git-state.txt)
- S04 双端工件：[s04/profile.txt](../../../../V-03/2026-12-23-dev/T022/01/s04/profile.txt)、[s04/profile.txt.host.events](../../../../V-03/2026-12-23-dev/T022/01/s04/profile.txt.host.events)、[s04/profile.txt.card.events](../../../../V-03/2026-12-23-dev/T022/01/s04/profile.txt.card.events)、[s04/pair.log](../../../../V-03/2026-12-23-dev/T022/01/s04/pair.log)

## 输入、预期、实际

| 项 | 输入 | 预期 | 实际 |
|---|---|---|---|
| 回复容量相等、比所需容量小 1 与不可重取 | seq 1 主控回复容量 50 = 所需 50；seq 3 回复容量 49 = 所需 50 - 1，预填 `0xA5` 哨兵；seq 13 回复容量 64 > 所需 56 | 等长成功；少 1 返回 `TOO_SMALL`、准确所需长度 50、原接收区哨兵全部不变、已消费不可重取；下一合法请求新向量成功；多余容量尾部哨兵不变 | 通过：seq 1/2/4/12/20/13/14 等长或余量成功（seq 13 仅写 56 字节、尾部 8 字节哨兵不变）；seq 3 host 调用状态 `-4`、`recvLen=50`、哨兵不变、decision=3（`REPLY_TOO_SMALL`），随后 seq 4 `302010` 成功且未复用旧响应；见共享原件 [s04/pair.log](../../../../V-03/2026-12-23-dev/T022/01/s04/pair.log)、[s04/profile.txt.host.events](../../../../V-03/2026-12-23-dev/T022/01/s04/profile.txt.host.events) |
| 接收容量相等、少 1 与服务端待答后通用拒绝 | seq 11 卡端接收容量 49 = 整帧 50 - 1，预填哨兵；seq 6 短头 45 字节；后续 seq 12 合法请求 | 接收容量少 1 返回 `TOO_SMALL`、`actualLen=50`、接收区哨兵不变；服务端已进入待答，发送约定无任务号通用拒绝（不依赖已丢弃内容），随后通道恢复处理下一请求；短头同样通用拒绝 | 通过：seq 11 card `recv` 状态 `-4`、`len=50`、哨兵不变、reject `RECV_TOO_SMALL`(10) 并发送 `GENERIC_REJECT`（status=2、op=0、seq=0、46 字节），无 execute；seq 12 `7f007e` 正常；seq 6 短头 reject `HEADER_TOO_SHORT`(1) 并回通用拒绝，无 execute；见共享原件 [s04/profile.txt.card.events](../../../../V-03/2026-12-23-dev/T022/01/s04/profile.txt.card.events) |
| 本地最大输入大 1（M+1）与超限不计算 | seq 19 主控构造 4194305 字节（默认 M=4194304 + 1）Event 形状请求；seq 16–18 零维度/相乘溢出/目标 16 GiB | 本地 `LIMIT` 不提交、长度 0、哨兵不变、卡端无记录且不计算；维度相乘先做溢出与最大尺寸校验，失败回业务拒绝且不进入算法 | 通过：seq 19 host send `len=4194305`、状态 `-5`（`LIMIT`）、`recvLen=0`、decision=4（`LOCAL_LIMIT`）、哨兵不变；card 无 seq 19 记录且无 4194305 字节事件；seq 16–18 card reject 6/7/8 且无 execute（execute seq 列表精确为 `[1,2,3,4,12,13,14,20]`）；后续 seq 20 恢复；见共享原件 [red.log](../../../../V-03/2026-12-23-dev/T022/01/red.log)、[s04/profile.txt.card.events](../../../../V-03/2026-12-23-dev/T022/01/s04/profile.txt.card.events) |
| 哨兵覆盖、截断输出与非法计算负对照 | 临时副本变异：`overwrite_sentinel`（`callChannel` 在 `TOO_SMALL` 改写接收区）、`truncate_output`（反转输出少 1 字节）、`accept_length_mismatch`、`compute_invalid_dims`、`empty_returns_ok` | 每类变异构建成功且 `check_case T022` 退出 8，由哨兵/长度/拒绝/计算列表断言检出 | 通过：八类负对照均 `build_exit=0`、`check_exit=8`；`overwrite_sentinel` 报 `host step 3 decision 5 != 3` 与 `host reply capacity one less mismatch`；`truncate_output` 被 host recv/决策与 `Binary.Reverse` 检出；`accept_length_mismatch`/`compute_invalid_dims`/`empty_returns_ok` 被操作序列（非法帧被 execute）检出；见共享原件 [red.log](../../../../V-03/2026-12-23-dev/T022/01/red.log) |

## 说明与边界

- V-10 还要求对 `recv`/`call` 回复容量相等与小 1、对端发送 M+1 入站帧本端不交付、服务端待答时拒绝或重开、暂停消费并记录内存峰值和超时；本索引仅复用 S04 主机夹具中的回复/接收容量、哨兵不变、本地 M+1 `LIMIT`、维度上限与通用拒绝主机预验证片段（入站 M+1 与本端 `LIMIT` 另有 T013 证据），未测量双板/暂停消费内存峰值与超时量级。
- 共享原件与完整输入/预期/实际见 [V-03 summary](../../../../V-03/2026-12-23-dev/T022/01/summary.md)；本索引只复用原件，不改变验证状态，V-10 保持“未执行”。
