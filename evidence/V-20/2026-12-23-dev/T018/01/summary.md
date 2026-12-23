# T018 场景协议与两进程驱动 · V-20 证据索引

- 任务：T018（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-03 共享原件 summary](../../../../V-03/2026-12-23-dev/T018/01/summary.md)：main 分支基准提交 `cbb93c8eccbde60dcc1ebfe05ee2da13abc85767`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC）

## 共享原件（位于 V-03 目录）

- [summary.md](../../../../V-03/2026-12-23-dev/T018/01/summary.md)、[environment.txt](../../../../V-03/2026-12-23-dev/T018/01/environment.txt)、[red.log](../../../../V-03/2026-12-23-dev/T018/01/red.log)、[green.log](../../../../V-03/2026-12-23-dev/T018/01/green.log)、[inspect.log](../../../../V-03/2026-12-23-dev/T018/01/inspect.log)、[verify.log](../../../../V-03/2026-12-23-dev/T018/01/verify.log)、[self-test.log](../../../../V-03/2026-12-23-dev/T018/01/self-test.log)、[git-state.txt](../../../../V-03/2026-12-23-dev/T018/01/git-state.txt)、[loop/profile.txt](../../../../V-03/2026-12-23-dev/T018/01/loop/profile.txt)

## 输入、预期、实际

| 项 | 预期 | 实际 |
|---|---|---|
| 应用协议与库职责分离（R-27 预验证片段） | 测试业务头、操作/实例/批次/序号、状态和事件文件由测试应用/夹具定义；IBCS 仅透明传递字节与通信状态，不解析载荷、不新增私有消息头、不重放；测试夹具编码不进入产品库 | 通过：46 字节头与 `encode`/`decode` 仅位于 `tests/scenarios/wire.{hpp,cpp}` 及 `tests/unit/wire.cpp`；`include/` 与 `src/` 相对 HEAD 无差异；场景程序仅调用五个公开入口；loop 请求/回复整帧在两端逐字节一致，事件文件分别由 host/card 应用写入；见 [inspect.log](../../../../V-03/2026-12-23-dev/T018/01/inspect.log)、[green.log](../../../../V-03/2026-12-23-dev/T018/01/green.log) |
| 通信状态与业务状态分开记录 | 事件记录保留通信操作状态与夹具业务字段；卡端就绪/收/答与主控发/收/关闭分别记录，库不承担业务状态机或日志 API | 通过：双端事件逐条含 `operation`/`status`（IBCS 通信或解码判定）与夹具字段 `kind`/`event_status`/`op`/`instance`/`run`/`source`/`seq`；主机驱动核对两端一致判定与整帧内容；库无日志 API、无业务线程；见 [loop/profile.txt.host.events](../../../../V-03/2026-12-23-dev/T018/01/loop/profile.txt.host.events)、[loop/profile.txt.card.events](../../../../V-03/2026-12-23-dev/T018/01/loop/profile.txt.card.events) |
| 七项取舍走查与板端分工（V-20 主体） | 按架构 §3.1 核对本地入队、远端业务拒绝、命令已执行回复超时三类记录，及双板恢复/其他通道可用性 | 本项未执行；当前仅覆盖测试协议夹具与 loop 通信职责边界的主机预验证，不含 S03/S06 业务拒绝/超时场景或双板记录，不作 V-20 通过依据 |

## 说明与边界

- V-20 要求分层职责走查及三类记录；本索引仅复用 T018 主机预验证中协议归属与通信/业务状态分离的片段，V-20 保持“未执行”。
- 共享原件与结论见 [V-03 summary](../../../../V-03/2026-12-23-dev/T018/01/summary.md)；本索引不改变验证状态。
