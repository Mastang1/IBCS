# T014 关闭及分配故障 · V-20 证据索引

- 任务：T014（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-08 共享原件 summary](../../../../V-08/2026-12-23-dev/T014/01/summary.md)：main 分支基准提交 `bd36b9bd06c796fe71b46b666719a8b7e3b4856e`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC）

## 共享原件（位于 V-08 目录）

- [summary.md](../../../../V-08/2026-12-23-dev/T014/01/summary.md)、[environment.txt](../../../../V-08/2026-12-23-dev/T014/01/environment.txt)、[red.log](../../../../V-08/2026-12-23-dev/T014/01/red.log)、[green.log](../../../../V-08/2026-12-23-dev/T014/01/green.log)、[inspect.log](../../../../V-08/2026-12-23-dev/T014/01/inspect.log)、[verify.log](../../../../V-08/2026-12-23-dev/T014/01/verify.log)、[self-test.log](../../../../V-08/2026-12-23-dev/T014/01/self-test.log)、[git-state.txt](../../../../V-08/2026-12-23-dev/T014/01/git-state.txt)

## 输入、预期、实际

| 项 | 预期 | 实际 |
|---|---|---|
| 分层与职责边界在本项测试中的体现 | 故障注入仅存在于测试构建的 `ibcs_fault_shim` 并由测试子进程 `LD_PRELOAD` 加载，不进入产品、公开头或安装前缀；库不重放、不解析业务载荷 | 通过：`inspect.log` 显示产品/公开头无 shim 引用、测试二进制无 shim `NEEDED`、安装前缀仅公开头/库/包配置、`libibcs.so` 仅五导出；`Fault.*` 只调用公开五函数并验证通信状态（`IO`/`NOMEM`/`TIMEOUT`/`STATE`），未引入私有头、重放或业务解析 |
| 待答 REP 超时与首次错误保留 | REP 发送超时进入失效，关闭不影响先前错误，应用可区分通信状态并关闭重开 | 通过：`Fault.ReplSend` 返回 `TIMEOUT` 后仅可关闭、关闭返回 `OK`、无 LINGER 重设；`Fault.CtrlSurvives` 显示独立通道继续工作；见 [green.log](../../../../V-08/2026-12-23-dev/T014/01/green.log) |
| 本地入队、远端业务拒绝、已执行未回包三类记录与七项裁剪走查 | 需应用层记录/实测 | 本项未执行；留待场景与双板验证（T020/T030/T032 及 T036），V-20 保持“未执行” |

## 说明与边界

- T014 仅为主机故障注入预验证，未新增公开接口、运行时 QoS、私有消息头、业务重放、日志 API 或库内业务线程，也未修改产品源码；V-20 要求的三类记录、应用分发与架构 §3.1 七项取舍的人工走查未在本项完成。
- 共享原件与结论见 [V-08 summary](../../../../V-08/2026-12-23-dev/T014/01/summary.md)；本索引仅复用原件，不改变验证状态。
