# T015 离线与单预算 · V-20 证据索引

- 任务：T015（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-09 共享原件 summary](../../../../V-09/2026-12-23-dev/T015/01/summary.md)：main 分支基准提交 `57f4b92203af55fd24dcc84c1bd0b76cbf0b246a`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC）

## 共享原件（位于 V-09 目录）

- [summary.md](../../../../V-09/2026-12-23-dev/T015/01/summary.md)、[environment.txt](../../../../V-09/2026-12-23-dev/T015/01/environment.txt)、[red.log](../../../../V-09/2026-12-23-dev/T015/01/red.log)、[green.log](../../../../V-09/2026-12-23-dev/T015/01/green.log)、[inspect.log](../../../../V-09/2026-12-23-dev/T015/01/inspect.log)、[verify.log](../../../../V-09/2026-12-23-dev/T015/01/verify.log)、[self-test.log](../../../../V-09/2026-12-23-dev/T015/01/self-test.log)、[git-state.txt](../../../../V-09/2026-12-23-dev/T015/01/git-state.txt)

## 输入、预期、实际

| 项 | 预期 | 实际 |
|---|---|---|
| 通信状态与业务执行状态分离；超时不推断执行 | 离线且预算耗尽返回 `TIMEOUT` 且可证未提交时没有任何远端动作；已提交后的超时由库丢弃旧 REQ 隔离迟答，不自动重放，由应用按执行未知保守处理并自行核验 | 通过：`Budget.Offline` 离线 A 返回 `TIMEOUT` 且无接收尝试/重建，随后新请求 B 是 REP 唯一收到的请求；`Budget.ZeroAndOne` 已连接 0 ms 提交后 `TIMEOUT`，旧 REQ 被隔离、下一调用 C 重建新 REQ 成功；库无自动重发；见 [green.log](../../../../V-09/2026-12-23-dev/T015/01/green.log) |
| IBCS 不解析载荷、不新增私有消息头/日志 API/业务线程，仅由测试夹具记录 | 测试夹具记录 M1 入口时刻与 shim 调用事件（时间戳、poll 剩余值等），不新增产品日志 API；对端独立 cppzmq 进程，不链接 `ibcs`；shim 仅测试构建且不安装 | 通过：新增代码仅在 `tests/support/fault_shim.{hpp,cpp}` 与 `tests/integration/budget.cpp`；公开头与产品源码无差异；`libibcs.so` 导出仍为五函数；安装前缀仅公开头/库/包配置；见 [inspect.log](../../../../V-09/2026-12-23-dev/T015/01/inspect.log) |
| 单预算分层职责与显式时钟边界 | M1 入口构造一个截止点；M2/M3 的发送与接收共享该截止点，等待重算剩余而不重置；库只在本地报告 `OK`/`TIMEOUT`/`IO` 等通信结果，业务含义由应用解释 | 通过：100 ms 预算 `Budget.Split` 发送阶段用去约 70 ms 后接收只用约 30 ms；`Budget.Eintr`/`EarlyZero`/`Spurious`/`LongSlice` 等待均不越过入口截止点，`reset_budget`/`stage_reset`/`early_zero_timeout` 负对照被检出；见 [green.log](../../../../V-09/2026-12-23-dev/T015/01/green.log) 与 [red.log](../../../../V-09/2026-12-23-dev/T015/01/red.log) |

## 说明与边界

- V-20 另要求按架构 §3.1 逐项核对七项取舍，并分别记录本地入队、远端业务拒绝、命令已执行但回复超时三类记录；本项仅覆盖离线未提交、单预算通信结果与提交后超时隔离的主机片段，本地入队在流/故障用例部分覆盖，远端业务拒绝与已执行未回包留待 T016/T020/T030 与双板场景证据，V-20 保持“未执行”。
- 共享原件与结论见 [V-09 summary](../../../../V-09/2026-12-23-dev/T015/01/summary.md)；本索引仅复用原件，不改变验证状态。
