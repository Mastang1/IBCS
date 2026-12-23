# T010 参数和后置条件矩阵 · V-12 证据索引

- 任务：T010（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-10 共享原件 summary](../../../../V-10/2026-12-23-dev/T010/01/summary.md)：main 分支基准提交 `e346a6b576c4a3debb734aa947efab7d9469c648`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC 10:01–10:03）

## 共享原件（位于 V-10 目录）

- [summary.md](../../../../V-10/2026-12-23-dev/T010/01/summary.md)、[environment.txt](../../../../V-10/2026-12-23-dev/T010/01/environment.txt)、[red.log](../../../../V-10/2026-12-23-dev/T010/01/red.log)、[green.log](../../../../V-10/2026-12-23-dev/T010/01/green.log)、[inspect.log](../../../../V-10/2026-12-23-dev/T010/01/inspect.log)、[verify.log](../../../../V-10/2026-12-23-dev/T010/01/verify.log)、[self-test.log](../../../../V-10/2026-12-23-dev/T010/01/self-test.log)、[git-state.txt](../../../../V-10/2026-12-23-dev/T010/01/git-state.txt)

## 输入、预期、实际

| 项 | 预期 | 实际 |
|---|---|---|
| 四角色合法操作与非法顺序 | `RPC_CLIENT` 就绪可 call；`RPC_SERVER` 待收可 recv、待答可 send；`STREAM_TX` 可发；`STREAM_RX` 可收；其余角色/阶段操作在访问传输前返回 `STATE`，错误后原角色合法操作仍可执行 | 通过（`Arguments.Guard` 四角色表；`Arguments.RoleSequences` RPC 待收/待答/回待收与流角色非法顺序后合法收发）；见 [green.log](../../../../V-10/2026-12-23-dev/T010/01/green.log) |
| 参数、长度槽与后置条件 | 空句柄、必填长度槽为空、非零长度/容量空数据指针返回 `INVALID`；非空长度槽进入操作先清零，其他错误保持 0；`OK`/`TOO_SMALL` 写实际或所需长度；失败不写数据缓冲 | 通过（`Arguments.ParameterGuards`、`Arguments.Guard`、`Arguments.RoleSequences`、`Arguments.Limit`、`Arguments.RebuildPhase` 中预置 99 长度槽与 `0xA5` 哨兵断言）；见 [green.log](../../../../V-10/2026-12-23-dev/T010/01/green.log) |
| 零长度、零容量、容量相等与少 1 | 零长度输入与零容量接收允许空指针；容量相等返回 `OK` 且尾部哨兵不变；少 1 返回 `TOO_SMALL`、报告所需长度、整条已消费且不锁后续接收 | 通过（`Arguments.ParameterGuards` 零长度/零容量进入 M2；`Arguments.Capacity` 流 6 例与 RPC 6 例表驱动覆盖 0/4/5/8 容量及 0 字节载荷）；见 [green.log](../../../../V-10/2026-12-23-dev/T010/01/green.log) |
| `M+1` 本地上限与阶段优先级 | 合法 `M+1` 输入在正确角色/阶段返回 `LIMIT`（零预算立即、不提交、不改变阶段）；错误角色/阶段先返回 `STATE`；待答 `LIMIT` 后可换合法回复 | 通过（`Arguments.Limit` 覆盖四角色 `LIMIT`/`STATE` 优先级与待答保持；`Arguments.RoleSequences` 待答 `M+1` 后合法回复到达）；见 [green.log](../../../../V-10/2026-12-23-dev/T010/01/green.log) |
| 失效仅可关与错误后重建 | 进入 `INVALID` 后仅 `close` 可用；客户端已提交超时进入需重建后非法操作保持阶段、下次调用重建并隔离迟到应答 | 需重建路径通过（`Arguments.RebuildPhase`）；`INVALID` 阶段经源码审计 `invalidateChannel` 后仅关闭可用，但公开单帧 API 无故障注入/独立多帧对端时不可确定性到达，留待 T013/T014/T016；见 [inspect.log](../../../../V-10/2026-12-23-dev/T010/01/inspect.log) |
| 结构边界与导出 | 仅公开头与共享库 `ibcs` 消费；版本脚本白名单导出五个 C 符号，内部符号隐藏 | 通过（`export_count=5`；`ibcs_contract_tests` 编译命令仅含 `include/` 并链接 `libibcs.so`；`src/api.cpp`/`src/channel.cpp` 相对基准无差异）；见 [inspect.log](../../../../V-10/2026-12-23-dev/T010/01/inspect.log) |
| 双通道并发隔离、其他非法端点与全部边界组合 | 两线程控制/结果通道并行、关闭隔离；既有 T007/T008 已覆盖部分端点与关闭路径 | 本项未新增双通道并行与控制/结果隔离；既有证据沿用 T007/T008；V-12 保持“未执行” |

## 结论

- 本证据证明 V-12 中四角色参数/阶段矩阵、非法顺序本地 `STATE` 且不越阶段、长度槽与缓冲后置条件、零长度/零容量/容量边界、`M+1` 本地拒绝、需重建阶段错误保持及公开头/共享库消费边界的主机预验证部分。
- V-12 要求的双通道并发隔离、关闭隔离、全部非法端点组合与双板实测未在本项完成；`docs/requirements/03-verification.md` 中 V-12 保持“未执行”。未修改追溯矩阵，未执行双板验证。
