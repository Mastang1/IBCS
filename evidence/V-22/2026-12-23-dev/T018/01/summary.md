# T018 场景协议与两进程驱动 · V-22 证据索引

- 任务：T018（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-03 共享原件 summary](../../../../V-03/2026-12-23-dev/T018/01/summary.md)：main 分支基准提交 `cbb93c8eccbde60dcc1ebfe05ee2da13abc85767`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC）

## 共享原件（位于 V-03 目录）

- [summary.md](../../../../V-03/2026-12-23-dev/T018/01/summary.md)、[environment.txt](../../../../V-03/2026-12-23-dev/T018/01/environment.txt)、[red.log](../../../../V-03/2026-12-23-dev/T018/01/red.log)、[green.log](../../../../V-03/2026-12-23-dev/T018/01/green.log)、[inspect.log](../../../../V-03/2026-12-23-dev/T018/01/inspect.log)、[verify.log](../../../../V-03/2026-12-23-dev/T018/01/verify.log)、[self-test.log](../../../../V-03/2026-12-23-dev/T018/01/self-test.log)、[git-state.txt](../../../../V-03/2026-12-23-dev/T018/01/git-state.txt)、[loop/profile.txt.host.events](../../../../V-03/2026-12-23-dev/T018/01/loop/profile.txt.host.events)、[loop/profile.txt.card.events](../../../../V-03/2026-12-23-dev/T018/01/loop/profile.txt.card.events)

## 输入、预期、实际

| 项 | 预期 | 实际 |
|---|---|---|
| 单条消息无额外应用帧或前后缀（R-29 预验证片段） | 公开 API 原样传递测试夹具整帧（46 字节头 + 4 字节载荷，含内嵌 `00`），不添加 IBCS 私有头、魔数、长度前缀或裁剪；两进程观察到的请求/回复帧逐字节等于夹具编码 | 通过：主控 `send` 帧与卡端 `recv` 帧均为 `0100000000004c4f4f5000000000494e5354000000000000000100000000000000010000000000000000000000044100ff42`（50 字节）；卡端 `reply` 与主控 `recv` 帧均为 `0200000000004c4f4f5000000000494e5354000000000000000100000000000000010000000000000000000000044100ff42`（50 字节）；载荷十六进制均 `4100ff42`；见 [summary.md](../../../../V-03/2026-12-23-dev/T018/01/summary.md) 输入/预期/实际表 |
| 固定长度字段与显式长度 | 测试夹具头按网络序编码，`data_len` 等于剩余字节数；API 实参长度包含完整头；截短/伪造长度/溢出维度被拒，避免按字符串读取 | 通过：`Fixture.Decode` 与双端六向量（长度 50/50/45/46/46/49，判定 `[True, False, False, False, False, False]`）一致；负对照 `accept_forged`、`wrong_endian`、`decode_reject_all`、`card_disagree` 均被检出；见 [red.log](../../../../V-03/2026-12-23-dev/T018/01/red.log) |
| 独立 cppzmq 测试对端与双板原始字节（V-22 主体） | 使用独立 cppzmq 测试对端在四角色核对可见字节，含零长、内嵌零与不同长度，排除底层协议封装 | T012 已提供 `ibcs_peer` 独立对端与四角色核对证据；T018 仅增加两进程经公开 C ABI 的透明字节预验证，不替代独立对端或双板证据，V-22 保持“未执行” |

## 说明与边界

- V-22 要求独立 cppzmq 测试对端与双板复核；T018 的两个场景进程均链接 `ibcs`，本轮不构成独立对端证据；独立对端证据继续引用 T012。
- 共享原件与结论见 [V-03 summary](../../../../V-03/2026-12-23-dev/T018/01/summary.md)；本索引不改变验证状态。
