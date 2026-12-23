# T021 连续观测与有效空结果 · V-20 证据索引

- 任务：T021（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-05 共享原件 summary](../../../../V-05/2026-12-23-dev/T021/01/summary.md)：main 分支基准提交 `2f49341127c7113995c67a79ddad4dd1b5d460e7`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC；原件时间戳约 14:20–14:35Z）
- **状态声明：V-20 仍为“未执行”；本索引仅复用 V-05 共享原件的主机分层职责预验证片段，不把回环场景夹具当作双板或 V-18/V-19 直连证据，也不改变 V-20 或 V-05 状态。**

## 共享原件（位于 V-05 目录）

- [summary.md](../../../../V-05/2026-12-23-dev/T021/01/summary.md)、[environment.txt](../../../../V-05/2026-12-23-dev/T021/01/environment.txt)、[red.log](../../../../V-05/2026-12-23-dev/T021/01/red.log)、[green.log](../../../../V-05/2026-12-23-dev/T021/01/green.log)、[inspect.log](../../../../V-05/2026-12-23-dev/T021/01/inspect.log)、[verify.log](../../../../V-05/2026-12-23-dev/T021/01/verify.log)、[self-test.log](../../../../V-05/2026-12-23-dev/T021/01/self-test.log)、[git-state.txt](../../../../V-05/2026-12-23-dev/T021/01/git-state.txt)
- S02/S05 双端工件：[s02/timeline.host.txt](../../../../V-05/2026-12-23-dev/T021/01/s02/timeline.host.txt)、[s02/timeline.card.txt](../../../../V-05/2026-12-23-dev/T021/01/s02/timeline.card.txt)、[s02/profile.txt.host.events](../../../../V-05/2026-12-23-dev/T021/01/s02/profile.txt.host.events)、[s02/profile.txt.card.events](../../../../V-05/2026-12-23-dev/T021/01/s02/profile.txt.card.events)、[s05/timeline.host.txt](../../../../V-05/2026-12-23-dev/T021/01/s05/timeline.host.txt)、[s05/timeline.card.txt](../../../../V-05/2026-12-23-dev/T021/01/s05/timeline.card.txt)

## 输入、预期、实际（职责边界）

| 项 | 预期 | 实际 |
|---|---|---|
| 单接收者与应用内分发 | PUSH 发往唯一 PULL，主控应用把合格结果分发给两个本地观察者；IBCS 不解析业务载荷 | 通过：每端仅一个 RESULT 通道（卡 STREAM_TX、主控 STREAM_RX）；S02 host 逐帧 `recv` 后经 `adopt` 分发为 `observe_a`/`observe_b` 各 6 次且帧逐字节一致，无第二个接收者；业务观测/决策载荷仅定义于测试夹具 `tests/scenarios/result.{hpp,cpp}` 的 `Event.data`；见共享原件 [s02/timeline.host.txt](../../../../V-05/2026-12-23-dev/T021/01/s02/timeline.host.txt) 与 [inspect.log](../../../../V-05/2026-12-23-dev/T021/01/inspect.log) |
| 通信状态、业务失败与本地采信分开 | 业务失败/拒绝以业务载荷或 Event 状态表达，通信调用仍可 `OK`；超时为通信 `TIMEOUT` 且不伪造空集合；旧批次由应用隔离 | 通过：S02 业务失败 seq 104 以 `Event.status=1` 记录，host 采信层 `reject_failure` 且通信 `recv` 状态 0；接收空闲 120 ms 为通信 `-3`，host 记 `timeout` 且不产生 `adopt`/`observe`；`revoke` 先于 STOP 且旧批次 `reject_stale`，`stale_deliveries=0`；S05 RESULT 关闭不发送 STOP、CTRL 查询保持 `RUNNING`；见共享原件 [s02/timeline.host.txt](../../../../V-05/2026-12-23-dev/T021/01/s02/timeline.host.txt)、[s05/timeline.host.txt](../../../../V-05/2026-12-23-dev/T021/01/s05/timeline.host.txt) |
| 不重放、不隐式动作、无新增库内线程或 QoS | IBCS 不自动重发业务帧/命令、不解析算法载荷；应用自行管理通道开关与线程；产品库不新增业务线程、QoS 或私有消息头 | 通过：S02 每帧由卡端显式生成/发送、主控显式接收，无自动重发或逐帧请求（CTRL 恰 4 次）；S05 控制与结果线程均为测试应用线程，分别独占句柄并自行 close/reopen；产品 `src/`/`include/`/`cmake/` 相对 HEAD 无差异，`libibcs.so` 仍恰导出五 C 符号；见共享原件 [environment.txt](../../../../V-05/2026-12-23-dev/T021/01/environment.txt)、[inspect.log](../../../../V-05/2026-12-23-dev/T021/01/inspect.log)、[git-state.txt](../../../../V-05/2026-12-23-dev/T021/01/git-state.txt) |
| 场景/夹具边界与构建依赖 | 场景程序仅含公开头并链接 `libibcs.so`，不依赖 GTest、内部头或直接 cppzmq；业务协议与模拟均属测试夹具（R-29） | 通过：`ibcs_scenario_host`/`ibcs_scenario_card` 直接 `NEEDED` 仅 `libibcs.so` 与系统库（无 GTest），`ldd` 经 `libibcs.so` 加载依赖前缀 `libzmq.so.5`；场景源禁用引用计数 0；无产品源码修改；见共享原件 [inspect.log](../../../../V-05/2026-12-23-dev/T021/01/inspect.log) |

## 说明与边界

- V-20 要求按架构 §3.1 核对七项取舍并分别检查本地入队、远端业务拒绝、命令已执行但回复超时记录，另需双板记录；本索引仅覆盖 T021 主机场景的结果接收、失败/超时/停止注入与 S05 生命周期职责边界预验证（本地入队/远端业务拒绝/命令执行后回复超时的命令侧记录另见 T020 索引），真实双板与四场景门禁未执行，V-20 保持“未执行”。
- 共享原件与完整输入/预期/实际见 [V-05 summary](../../../../V-05/2026-12-23-dev/T021/01/summary.md)；本索引只复用原件，不改变验证状态。
