# T015 离线与单预算 · V-12 证据索引

- 任务：T015（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-09 共享原件 summary](../../../../V-09/2026-12-23-dev/T015/01/summary.md)：main 分支基准提交 `57f4b92203af55fd24dcc84c1bd0b76cbf0b246a`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC）

## 共享原件（位于 V-09 目录）

- [summary.md](../../../../V-09/2026-12-23-dev/T015/01/summary.md)、[environment.txt](../../../../V-09/2026-12-23-dev/T015/01/environment.txt)、[red.log](../../../../V-09/2026-12-23-dev/T015/01/red.log)、[green.log](../../../../V-09/2026-12-23-dev/T015/01/green.log)、[inspect.log](../../../../V-09/2026-12-23-dev/T015/01/inspect.log)、[verify.log](../../../../V-09/2026-12-23-dev/T015/01/verify.log)、[self-test.log](../../../../V-09/2026-12-23-dev/T015/01/self-test.log)、[git-state.txt](../../../../V-09/2026-12-23-dev/T015/01/git-state.txt)

## 输入、预期、实际

| 项 | 预期 | 实际 |
|---|---|---|
| REQ 连接端 `IMMEDIATE` 先于 connect 并离线不排队 | `RPC_CLIENT` 在 bind/connect 前设置 `ZMQ_IMMEDIATE=1`；对端未上线时发送计入同一预算等待，发送前预算耗尽且可证未提交时无远端动作，新请求 B 才被 REP 收到 | 通过：`Budget.Offline` 事件记录 `zmq_setsockopt(ZMQ_IMMEDIATE=39, value=1)` 先于同 socket 的 `zmq_connect`；离线 A 100 ms 返回 `TIMEOUT`，无 `zmq_msg_recv` 尝试、无重建，启动 REP 后仅 B 被收到且 `reply_b==id_b`；`skip_immediate` 负对照被检出；见 [green.log](../../../../V-09/2026-12-23-dev/T015/01/green.log) 与 [red.log](../../../../V-09/2026-12-23-dev/T015/01/red.log) |
| 单线程句柄独占与每条 RPC 一笔在途 | 同一调用线程串行使用单个 `RPC_CLIENT` 句柄；每次 `call` 仅一笔请求在途，提交后超时丢弃旧 REQ 并在下一调用重建；显式 0 ms 不阻塞、每阶段最多一次非阻塞尝试 | 通过：`Budget.ZeroAndOne` 离线 0 ms 无 poll/无接收尝试，已连接 0 ms 提交后立即 `TIMEOUT` 且下一调用重建新 REQ 成功；100 ms 单预算测试中所有调用均在同一线程独占使用；见 [green.log](../../../../V-09/2026-12-23-dev/T015/01/green.log) |
| 无新增运行时 QoS、公开接口或导出 | 不改变公开头与五函数导出集合；shim 仅测试构建、仅由 WSL CTest 子进程 `LD_PRELOAD` 加载，不链接/安装进产品 | 通过：`protected_diff_exit=0`；`libibcs.so` 仍恰导出五个 C 符号；全新安装前缀仅含公开头/库/包配置；测试二进制无 shim `NEEDED`；见 [inspect.log](../../../../V-09/2026-12-23-dev/T015/01/inspect.log) |

## 说明与边界

- V-12 另要求四角色完整合法/非法顺序矩阵、端点格式/通配/超长拒绝、绑定/连接方向、独立通道并行执行与关闭其一不影响另一条等；本项仅覆盖 `RPC_CLIENT` 的 `IMMEDIATE` 顺序与离线单预算、单句柄单在途零/正预算行为及导出/安装隔离片段，其余由 T007–T017 与双板覆盖，V-12 保持“未执行”。
- 共享原件与结论见 [V-09 summary](../../../../V-09/2026-12-23-dev/T015/01/summary.md)；本索引仅复用原件，不改变验证状态。
