# T013 容量边界与多帧污染 · V-22 证据索引

- 任务：T013（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-10 共享原件 summary](../../../../V-10/2026-12-23-dev/T013/01/summary.md)：main 分支基准提交 `7cd4e1a6a114e94d9fcdbb8017f6b526374e1b92`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC 10:45–11:05）

## 共享原件（位于 V-10 目录）

- [summary.md](../../../../V-10/2026-12-23-dev/T013/01/summary.md)、[environment.txt](../../../../V-10/2026-12-23-dev/T013/01/environment.txt)、[red.log](../../../../V-10/2026-12-23-dev/T013/01/red.log)、[green.log](../../../../V-10/2026-12-23-dev/T013/01/green.log)、[inspect.log](../../../../V-10/2026-12-23-dev/T013/01/inspect.log)、[verify.log](../../../../V-10/2026-12-23-dev/T013/01/verify.log)、[self-test.log](../../../../V-10/2026-12-23-dev/T013/01/self-test.log)、[git-state.txt](../../../../V-10/2026-12-23-dev/T013/01/git-state.txt)

## 输入、预期、实际

| 项 | 预期 | 实际 |
|---|---|---|
| 独立 cppzmq 对端与 IBCS 单帧透明边界 | 独立 peer 不链接 `ibcs`、不继承 IBCS 上限；边界帧仅含应用字节，无额外应用帧、前后缀或截断；排除 REQ/REP 分隔帧与 ZMTP 封装 | 通过：`tests/tools/peer.cpp` 无 `ibcs` 包含、m38 `peer.cpp.o` DEFINES 为 `<none>`、`ZMQ_MAXMSGSIZE` 64 MiB；`libibcs.so` 仍仅导出五个 C 符号；`frame.cpp` 仅包含公开 `ibcs.h` 与测试辅助头；见 [inspect.log](../../../../V-10/2026-12-23-dev/T013/01/inspect.log) |
| 流与 RPC 双向 0、M、M+1 原始帧核对 | 独立 peer 注入或观察 0、M、M+1 帧：0 与 M 为合法单帧且逐字节一致；M+1 本地 `LIMIT` 不提交；入站 M+1 不交付（仅 `IO`/`TIMEOUT`）；m38 树核对 0、38、39 | 通过：`Frame.StreamSizes`/`Frame.RpcClientSizes`/`Frame.RpcServerSizes` 在默认树与 m38 树均通过；合法载荷经 `expectPayload`/`expectObservation` 校验长度、内容与尾部哨兵，M+1 被拒且缓冲不变、peer 观察不到被拒帧；见 [green.log](../../../../V-10/2026-12-23-dev/T013/01/green.log) |
| 多帧污染与部分首段 | peer 发送 4 字节首段+尾段时，容量 3 必须先判 `PROTOCOL`、长度 0、输出不变并失效仅可关闭；只发首段时按预算 `TIMEOUT`，补尾段后判 `PROTOCOL` | 通过：`Frame.MoreFirst` 覆盖流、RPC 服务端、RPC 客户端；`Frame.PartialFirstWait` 覆盖流与 RPC 服务端；负对照 A 将 M3 改为容量优先时返回 `TOO_SMALL`/长度 4，负对照 B 关闭 peer MORE 时两用例失败；见 [green.log](../../../../V-10/2026-12-23-dev/T013/01/green.log)、[red.log](../../../../V-10/2026-12-23-dev/T013/01/red.log) |
| 常规透明传输与零长/内嵌零/多长度 | 独立 peer 核对 RPC 双向与流单向可见字节，含 0、1、255、256、300 字节及含 `00` 向量，无额外应用帧/前后缀/截断 | 由前置 T012 的 `Wire.*` 5 个 GTest 在 `regress_host` 中继续通过（13/13），本项不重复实现；见 [green.log](../../../../V-10/2026-12-23-dev/T013/01/green.log) |
| 板端部署字节记录 | 双板部署独立 peer/消费方时记录可见字节与版本 | 未在本项执行，留待 T027/T034 与 V-19 门禁；V-22 保持“未执行” |

## 结论

- 本证据证明 V-22 在主机范围内：独立 cppzmq 对端在流与 RPC 双向对 0、M、M+1（m38 即 0、38、39）可见字节与 MORE 进行核对，合法单帧无额外应用帧、前后缀或截断，M+1 不入站交付，完整多帧优先判 `PROTOCOL`、部分首段按预算等待，排除 REQ/REP 分隔帧与 ZMTP 封装；负对照可检出 M3 顺序与对端 MORE 错误。
- 未执行板端部署与真实双板字节记录，`docs/requirements/03-verification.md` 中 V-22 保持“未执行”，未修改追溯矩阵，未执行双板验证。
