# T008 单帧流与非阻塞等待 · V-12 证据索引

- 任务：T008（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-05 共享原件 summary](../../../../V-05/2026-12-23-dev/T008/01/summary.md)：main 分支基准提交 `58f7d8f25d6e4b4bcc002e0b5e72d7f2db93a3eb`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC 09:14–09:21）

## 共享原件（位于 V-05 目录）

- [summary.md](../../../../V-05/2026-12-23-dev/T008/01/summary.md)、[environment.txt](../../../../V-05/2026-12-23-dev/T008/01/environment.txt)、[red.log](../../../../V-05/2026-12-23-dev/T008/01/red.log)、[green.log](../../../../V-05/2026-12-23-dev/T008/01/green.log)、[inspect.log](../../../../V-05/2026-12-23-dev/T008/01/inspect.log)、[verify.log](../../../../V-05/2026-12-23-dev/T008/01/verify.log)、[self-test.log](../../../../V-05/2026-12-23-dev/T008/01/self-test.log)、[git-state.txt](../../../../V-05/2026-12-23-dev/T008/01/git-state.txt)

## 输入、预期、实际

| 项 | 预期 | 实际 |
|---|---|---|
| 流角色合法操作与方向 | `STREAM_TX` 可反复 send、`STREAM_RX` 可反复 recv；反向操作返回 `STATE` 且不执行网络操作 | 通过（`Stream.*` 全部正常路径及 `Stream.DirectionAndLimits`）；见 [green.log](../../../../V-05/2026-12-23-dev/T008/01/green.log) |
| 阶段校验与非法顺序 | 失效句柄仅可关闭；流角色错误方向、`RPC_CLIENT` send/recv、`RPC_SERVER` 未收先发返回 `STATE`；不良参数 `INVALID` 不改槽、不提交 | 通过（`Stream.DirectionAndLimits`）；见 [green.log](../../../../V-05/2026-12-23-dev/T008/01/green.log) |
| 超时、过小与发送失败后的阶段 | `STREAM_TX` 未入队超时保持可发；`STREAM_RX` 超时与已消费的 `TOO_SMALL` 不锁后续接收 | 通过（`Stream.UnconnectedSend`、`Stream.TooSmallConsumes`、`Stream.ImmediateRecvThenPayload`）；见 [green.log](../../../../V-05/2026-12-23-dev/T008/01/green.log) |
| `PROTOCOL`/`IO`/`NOMEM` 失效与清理 | 这些错误经零 LINGER 关闭并置 `INVALID`，仅保留关闭，保留首个错误 | 源码核对见 [inspect.log](../../../../V-05/2026-12-23-dev/T008/01/inspect.log)；确定性注入未执行 |
| 四角色完整合法操作与 RPC 单在途 | `RPC_CLIENT`/`RPC_SERVER` 请求应答与阶段流转 | 未在本项执行（`callChannel` 与 RPC_SERVER 分支留待 T009） |
| 独立通道并行与关闭隔离、句柄独占 | 两线程各自独占句柄并行收发，关闭其一不影响另一条 | 本项以两独占线程各开/用/关一配对通道通过（`Stream.ThreadedExchange`）；控制/结果双通道并发隔离待 T017 |
| 无新增运行时 QoS 接口与绑定方向 | 公开头不新增接口/配置；PUSH 绑定、PULL 连接 | 公开头未改、`resolveRole` 未改；见 [inspect.log](../../../../V-05/2026-12-23-dev/T008/01/inspect.log) 与 [git-state.txt](../../../../V-05/2026-12-23-dev/T008/01/git-state.txt) |

## 结论

- 本证据只证明流单帧收发在方向/阶段/参数/上限、超时与容量不足后的阶段保持、错误失效清理实现路径及两独占线程独占句柄约定上的主机预验证部分。
- V-12 要求的四角色完整合法操作、`callChannel` 与 RPC 阶段机、并发控制/结果双通道隔离等未在本项执行；`docs/requirements/03-verification.md` 中 V-12 保持“未执行”。未修改追溯矩阵，未执行双板验证。
