# T006 四角色创建与回滚 · V-08 证据

- 任务：T006（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场：main 分支，基准提交 `bfd9e8f422b26a982d557443bc631657bcda9006`；工作区含本项改动未提交，见 [git-state.txt](git-state.txt)
- 时间：2026-12-23（UTC 08:37–08:41）
- 平台：WSL2 Ubuntu 22.04.5（内核 6.18.58.1-microsoft-standard-WSL2，x86_64）；GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、Git 2.34.1、clang-format 14.0.6；主机依赖前缀 `/home/tangyp/ibcs-deps/host`（libzmq 4.3.5、cppzmq 4.10.0、GTest 1.14.0）
- 候选版本标识：`dev`（未打版本号的开发工作树，基于 `bfd9e8f`）

## 共享原件

- [environment.txt](environment.txt)：工具链、依赖前缀、文件 SHA-256
- [red.log](red.log)：实现前占位实现（`open` 恒返回 `IBCS_IO`）运行 `check_case T006` 失败（`check_case_exit=8`，`SocketOpen.*` 8 个用例中 6 个打开类用例因返回 `IO` 而行为断言失败；独立于传输实现的 `PortReselect` 与 `InvalidRole` 通过）
- [green.log](green.log)：`configure_host build/host`、`check_case T006`（exit 0，`SocketOpen.*` 8 个 GTest 通过）、`regress_host`（6/6 通过，exit 0）
- [core-inspect.log](core-inspect.log)：`ibcs_core` 中 `IBCS_SOCKET_T` 的 `open`/`closeNormal`/`closeFailure`/析构符号为 `GLOBAL HIDDEN`，无 `send`/`recv` 假成功桩；仅 M3/M6 源码包含 `<zmq.hpp>`；`ibcs_unit_tests` 链接前缀内 `libzmq.so.5`；源码行显示选项顺序、`IMMEDIATE` 仅 REQ 与绑定/连接方向
- [verify.log](verify.log)：`./scripts/verify.sh` 输出与 `verify_exit=0`（19 个 C/C++ 源文件静态规则/格式/编码规范机检、9 个设计文档代码块、CTest `T001`–`T006` 6 个用例全部执行）
- [self-test.log](self-test.log)：`./scripts/verify.sh --self-test` 输出与 `self_test_exit=0`（50 / 50）
- [git-state.txt](git-state.txt)：Git SHA 与工作区状态

## 输入、预期、实际

| 项 | 输入 | 预期 | 实际 |
|---|---|---|---|
| 同地址重复绑定与首个可关闭 `SocketOpen.Rollback` | 回环空闲端口上先 `open(IBCS_RPC_SERVER, ep, firstSocket)` 成功，再对同一端点调用 `open(IBCS_RPC_SERVER, ep, secondSocket)`（有意重复绑定不重选端口） | 第二次返回 `IBCS_IO` 且 `secondSocket` 为空；首个 socket 仍持有且 `closeNormal()` 返回 `IBCS_OK`；关闭后同端点可重绑 | 通过；见 [green.log](green.log) |
| REP/PUSH 绑定方向 `SocketOpen.BindRoles` | 分别打开 `IBCS_RPC_SERVER`（REP）与 `IBCS_STREAM_TX`（PUSH） | 原始 ZeroMQ socket 绑定同端点返回 `EADDRINUSE`；同地址有意重复绑定及跨绑定角色抢占均返回 `IBCS_IO` 且输出为空；首个 socket 可正常关闭 | 通过；见 [green.log](green.log) |
| REQ/PULL 离线打开 `SocketOpen.ConnectRoles` | 无监听者的新建空闲端点上分别打开 `IBCS_RPC_CLIENT`（REQ connect）与 `IBCS_STREAM_RX`（PULL connect） | 两者均离线成功打开，且原始 socket 仍可绑定该端口（证明连接端未占用端点）；`closeNormal()` 返回 `IBCS_OK` | 通过；见 [green.log](green.log) |
| 互补角色配对 `SocketOpen.RolePairs` | 同一端点上先绑定角色再打开对应连接角色（RPC_SERVER/RPC_CLIENT、STREAM_TX/STREAM_RX） | 两组互补角色均成功打开并关闭 | 通过；见 [green.log](green.log) |
| 绑定失败回滚 `SocketOpen.FailureRollback` | 原始 REP socket 先占用端口，再打开 `IBCS_RPC_SERVER` | 打开返回 `IBCS_IO` 且输出为空；占用者关闭后同一端点可重新绑定（失败路径未留下部分 socket） | 通过；见 [green.log](green.log) |
| 关闭与析构清理 `SocketOpen.CloseCleanup` | 绑定角色打开后分别经析构、`closeFailure()`、`closeNormal()` 释放 | 每次释放后同一端点可再次绑定；显式关闭后析构不重复关闭 | 通过；见 [green.log](green.log) |
| 无效角色 `SocketOpen.InvalidRole` | `open(static_cast<IBCS_ROLE_E>(0), ...)` | 返回 `IBCS_IO`，输出为空，端点保持未绑定（原始 socket 可绑定） | 通过；见 [green.log](green.log) |
| 端口辅助 `SocketOpen.PortReselect` | `ports.hpp`/`ports.cpp` 由 OS 分配回环空闲端口，单测内 `openFreshEndpoint` 注入首次 `IO` 后成功、持续 `IO`、立即 `NOMEM` 的回调 | 仅 `IO` 时按上限重选新端口并使端点变化（2 次成功）；持续 `IO` 在上限 3 次后停止；`NOMEM` 不重试（1 次） | 通过；见 [green.log](green.log) |
| 选项顺序与角色映射 | 源码检查 `src/transport.cpp` | 先 `LINGER=0`，再 `maxmsgsize`（M 转 `int64_t`）、`sndhwm`、`rcvhwm`（`int`），仅 `IBCS_RPC_CLIENT` 设 `IMMEDIATE=true`；REP/PUSH 绑定、REQ/PULL 连接；`closeNormal` 设 1000 ms LINGER，失败仍关闭返回 `IO`；`closeFailure`/析构沿用零 LINGER | 源码与 [core-inspect.log](core-inspect.log) 一致；选项取值运行时效果留待 T008/T013/T023 |
| 临时唯一所有者与异常映射 | `open` 本地 `unique_ptr` 托管，成功后才移交 `out`；`ENOMEM`/`std::bad_alloc` → `NOMEM`，其余 → `IO` | 失败不交付半成品、不泄漏；异常不抛出 `noexcept` 边界 | 源码检查与释放重绑测试一致；`ENOMEM` 注入留待 T014 |
| 红灯（占位实现） | 占位 `open` 恒返回 `IBCS_IO` | `SocketOpen.*` 因预期行为缺失失败（非依赖/路径/框架错误） | `check_case_exit=8`，6 个打开类用例断言失败；见 [red.log](red.log) |
| 回归与验证入口 | `regress_host`、`./scripts/verify.sh`、`./scripts/verify.sh --self-test` | 退出码 0 | `regress_host` 6/6；`verify.sh` 退出码 0（19 个源码文件、6 个 CTest 全部执行）；自测 50 / 50；见 [green.log](green.log)、[verify.log](verify.log)、[self-test.log](self-test.log) |

## 结论

- T006 主机预验证通过：`IBCS_SOCKET_T::open` 按 06 §5.4 映射四角色 socket 类型与绑定/连接方向，先设 `LINGER=0` 再设消息上限与收发 HWM，仅 REQ 启用 `IMMEDIATE`；临时唯一所有者只在全部成功后移交 `out`，重复绑定与绑定失败均回滚且输出为空；`closeNormal`、`closeFailure` 与析构均释放端点，端口辅助在竞争时有界重选且有意重复绑定不重选。
- 本证据仅覆盖 V-08/V-12/V-18/V-21 中 M3 四角色 socket 创建、方向与回滚的主机预验证部分；`send`/`recv`（T008）、M2 句柄状态机（T007）、实际收发、阻塞/超时、配置宏覆盖下 socket 选项运行时取值、fault 注入关闭失败与双板运行均未在本项执行。`docs/requirements/03-verification.md` 中 V-08、V-12、V-18、V-21 保持“未执行”，未修改追溯矩阵。
