# T009 RPC 往返与服务端阶段 · V-12 证据索引

- 任务：T009（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-04 共享原件 summary](../../../../V-04/2026-12-23-dev/T009/01/summary.md)：main 分支基准提交 `bbe363e5866da6b14c0e6c38f84cbdc18b332d91`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC 09:43–09:48）

## 共享原件（位于 V-04 目录）

- [summary.md](../../../../V-04/2026-12-23-dev/T009/01/summary.md)、[environment.txt](../../../../V-04/2026-12-23-dev/T009/01/environment.txt)、[red.log](../../../../V-04/2026-12-23-dev/T009/01/red.log)、[green.log](../../../../V-04/2026-12-23-dev/T009/01/green.log)、[inspect.log](../../../../V-04/2026-12-23-dev/T009/01/inspect.log)、[verify.log](../../../../V-04/2026-12-23-dev/T009/01/verify.log)、[self-test.log](../../../../V-04/2026-12-23-dev/T009/01/self-test.log)、[git-state.txt](../../../../V-04/2026-12-23-dev/T009/01/git-state.txt)

## 输入、预期、实际

| 项 | 预期 | 实际 |
|---|---|---|
| 四角色合法操作与方向 | `RPC_CLIENT` 就绪可反复 `call`，`RPC_SERVER` 待收可 `recv`、待答可 `send`，流角色沿用 T008；错误角色/阶段返回 `STATE` 且不执行网络操作 | 通过（`Rpc.*` 正常往返与 `Rpc.ServerPhase` 未收先答/待收再发 `STATE`、`Rpc.ShortRequest` 待答重复接收 `STATE`）；见 [green.log](../../../../V-04/2026-12-23-dev/T009/01/green.log) |
| 待答阶段与非法顺序 | 待答时 `INVALID`/`LIMIT` 保持待答可换合法回复；`TOO_SMALL` 进入待答可回复通用拒绝；回复成功回待收；客户端已提交超时后下次调用前重建 | 通过（`Rpc.ServerPhase`、`Rpc.ShortRequest`、`Rpc.TimeoutRebuild`）；见 [green.log](../../../../V-04/2026-12-23-dev/T009/01/green.log) |
| 参数与指针保护 | 空通道、空 `replyLen`、非零长度空请求/回复返回 `INVALID`，非空长度槽先清零，失败不改数据缓冲 | 通过（`Rpc.EntryGuards`、`Rpc.ReplyTooSmall`、`Rpc.TimeoutRebuild`）；见 [green.log](../../../../V-04/2026-12-23-dev/T009/01/green.log) |
| 每条 RPC 一个在途、句柄单线程独占 | 同一 `RPC_CLIENT` 句柄一次 `call` 未返回前不发起下一请求；测试中客户端与服务端分属两个独占线程，各自从 open 到 close 持有自己的句柄，以条件变量同步 | 通过（全部 `Rpc.*` 均为同步 `call`；每个用例客户端由主线程持有、服务端由独立线程持有并于该线程关闭）；见 [green.log](../../../../V-04/2026-12-23-dev/T009/01/green.log) |
| 五函数真实定义与导出 | 公开函数集合恰为 `ibcsOpenChannel`、`ibcsCloseChannel`、`ibcsCallChannel`、`ibcsSendMessage`、`ibcsRecvMessage`；内部 C++ 符号隐藏；无新增公开接口/运行时 QoS | 通过（`nm`/`readelf` 五个 `GLOBAL DEFAULT` C 符号，内部符号 `LOCAL`；公开头与版本脚本未改）；见 [inspect.log](../../../../V-04/2026-12-23-dev/T009/01/inspect.log) |
| 绑定/连接方向与独立通道并行隔离 | REQ connect、REP bind；两线程分别使用控制与结果通道同时收发、关闭其一不影响另一条 | 绑定/连接方向沿用 T006 `resolveRole` 未改；本项仅验证 RPC 配对独占线程；双通道并行与控制/结果隔离留待并发场景任务 |
| 其他非法端点与合同项 | 非法格式、通配地址与超长端点 `INVALID` | 已见 T003/T007；本项未新增；V-12 保持“未执行” |

## 结论

- 本证据证明 V-12 中 RPC 客户端/服务端的合法操作与阶段转换、非法顺序本地 `STATE`、入口指针保护、每 RPC 单在途与句柄单线程独占约定、五个 C 符号真实导出及无新增运行时 QoS 接口的主机预验证部分。
- V-12 要求的四角色完整组合、双通道并发隔离、关闭隔离、非法端点全矩阵（原 T003/T007 已有部分主机证据）与双板实测未在本项完成；`docs/requirements/03-verification.md` 中 V-12 保持“未执行”。未修改追溯矩阵，未执行双板验证。
