# T014 关闭及分配故障 · V-08 证据

- 任务：T014（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场：main 分支，基准提交 `bd36b9bd06c796fe71b46b666719a8b7e3b4856e`；工作区含本项新增与修改未提交，见 [git-state.txt](git-state.txt)
- 时间：2026-12-23（UTC）
- 平台：WSL2 Ubuntu 22.04.5（内核 6.18.58.1-microsoft-standard-WSL2，x86_64）；GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、Git 2.34.1、clang-format 14.0.6；主机依赖前缀 `/home/tangyp/ibcs-deps/host`（libzmq 4.3.5、cppzmq 4.10.0、GTest 1.14.0）
- 候选版本标识：`dev`（未打版本号的开发工作树，基于 `bd36b9b`）

## 共享原件

- [environment.txt](environment.txt)：工具链、依赖前缀、变更/未变/构建产物 SHA-256 与 shim 隔离摘要
- [red.log](red.log)：完整注入实现前的直通 shim 红灯摘要（`Fault.Close`/`OpenSocket`/`CtrlSurvives`/`ReplSend` 因未命中与状态不符失败），加 `/tmp/ibcs-t014-negctl` 临时副本基线通过（`negctl_baseline_exit=0`）；负对照 A 禁用故障匹配后 5 个依赖注入的用例失败（`negctl_unhit_exit=8`，未命中必须失败）；负对照 B 将 `closeNormal` 的 LINGER 失败吞为 `OK` 后 `Fault.Close` 与 `Fault.CtrlSurvives` 失败（`negctl_close_swallow_exit=8`）；负对照 C 移除 `closeChannel` 清槽后 6 个用例的关闭槽检查失败（`negctl_slot_not_cleared_exit=8`）；临时副本已删除，无崩溃
- [green.log](green.log)：`configure_host build/host`、`check_case T014`（exit 0，6/6，约 0.23 s）、重复 5 次（均 exit 0）、`regress_host` 14/14（exit 0，约 37 s）、`build/m38` 重新配置构建且 `check_case T013 build/m38` 7/7（exit 0，约 3.4 s）
- [inspect.log](inspect.log)：shim 与测试链接命令含 `-ldl`、`ldd`/`readelf` 无 shim 与 libzmq 直接 `NEEDED`、测试二进制无 shim `NEEDED`、`nm` 显示 `libibcs.so` 恰五导出、产品/公开头无 `ibcs_fault_shim`/`LD_PRELOAD` 引用、默认树 14 项且 `build/m38` 仅 `T013` 且无 shim/fault 目标、全新安装前缀仅含公开头/`libibcs.so`/包配置、父环境无 `LD_PRELOAD`、受保护路径相对 HEAD 无差异
- [verify.log](verify.log)：`./scripts/verify.sh` 输出与 `verify_exit=0`（35 个 C/C++ 源文件静态规则/格式/编码规范机检、9 个设计文档代码块、追溯 12 轮 / 47 输入 / 30 规格 / 23 验证、CTest `T001`–`T014` 14 个用例全部执行）
- [self-test.log](self-test.log)：`./scripts/verify.sh --self-test` 输出与 `self_test_exit=0`（50 / 50）
- [git-state.txt](git-state.txt)：Git SHA、工作区状态与受保护文件无差异检查

## 输入、预期、实际

| 项 | 输入 | 预期 | 实际 |
|---|---|---|---|
| 健康关闭 LINGER 失败（`Fault.Close`） | 打开健康 `STREAM_TX` 通道后重置计数并令当前线程在 `CLOSE` 阶段第一次 `zmq_setsockopt` 返回 `EINVAL`；规则只匹配目标 socket、符号、线程、阶段与序号 | `ibcsCloseChannel` 返回 `IBCS_IO`、槽置空、命中 1 次；命中记录含当前进程/线程、`CLOSE` 阶段、`zmq_setsockopt`、调用序号 1、目标 socket、errno `EINVAL`、LINGER 选项 17 与值 1000；一次性规则不再触发，另一通道正常关闭且空槽重复关闭 `OK` | 通过：6 个 `Fault.*` GTest 全部通过；命中记录各字段与选项值断言通过，第二通道关闭 `OK` 且命中数保持 1，空槽重复关闭 `OK`；`hits=1` 保证未命中会失败；见 [green.log](green.log)、[red.log](red.log) |
| 初次 `zmq_socket` 分配与不可恢复错误（`Fault.OpenSocket`） | 在 `OPEN` 阶段对当前线程首次 `zmq_socket` 分别注入 `ENOMEM` 与 `EFAULT`，输出槽初值为空 | `ENOMEM` 返回 `IBCS_NOMEM`、`EFAULT` 返回 `IBCS_IO`；句柄槽保持空、命中 1 次并记录 errno；失败后正常打开与关闭成功 | 通过：两例状态、空槽、命中与命中记录断言均通过；随后正常打开/关闭 `OK`；见 [green.log](green.log) |
| 初次 `zmq_msg_recv` 分配与不可恢复错误（`Fault.RecvFault`） | `RPC_SERVER` 打开后重置，在 `RECV` 阶段对首次 `zmq_msg_recv` 分别注入 `ENOMEM` 与 `EFAULT`；零预算接收，缓冲预填哨兵 | 分别返回 `NOMEM`/`IO`，`actualLen` 清零、缓冲不变、命中 1 次；失败后发送/接收为 `STATE` 仅可关闭，关闭保持首次错误且不设置 LINGER | 通过：两例状态、长度 0、缓冲不变、命中记录、后续 `STATE`、关闭 `OK` 与 `zmq_setsockopt` 调用数 0 断言全部通过；见 [green.log](green.log) |
| 同进程独立 CTRL 与结果通道重开（`Fault.CtrlSurvives`） | 独立对端 `rep echo` 提供 CTRL；打开 CTRL 与独立结果通道，令结果通道 `CLOSE` 阶段 LINGER 设置失败一次；随后再次调用 CTRL，重开并正常关闭结果通道 | 结果通道关闭返回 `IO`、槽空、命中 1 次；CTRL 仍收到自己的回显答复，命中数不增加；结果通道可重开并正常关闭，空槽重复关闭 `OK` | 通过：关闭结果通道 `IO`/空槽/命中 1，CTRL 两次调用均 `OK` 且逐字节回显，命中数保持 1，结果重开/关闭与空槽重复关闭均 `OK`，对端观测与退出码 0；见 [green.log](green.log) |
| 故障选择器失配（`Fault.Selectors`） | 分别以错误符号、其他线程 id、不匹配阶段、序号 2、无关 socket 指针武装规则，再正常关闭新通道 | 规则一次也不命中，关闭返回 `OK`、槽空、命中 0 | 通过：五种失配均 `OK`/空槽/命中 0；结合 `Fault.Close` 的正向命中验证五维 selector；见 [green.log](green.log) |
| 待答 REP 发送 `EAGAIN`（`Fault.ReplSend`） | `RPC_SERVER` 收到独立 `req inject` 对端请求进入待答后，重置并在 `SEND` 阶段对目标 socket 首次 `zmq_send` 注入 `EAGAIN`；以 `timeoutMs=0` 回复 | 返回 `IBCS_TIMEOUT`（首次错误保留）、命中 1 次；随后发送/接收均 `STATE`，仅可关闭；关闭返回 `OK` 且 `zmq_setsockopt` 调用数为 0；首次错误仍为 `TIMEOUT` | 通过：发送返回 `TIMEOUT`，命中 1 与记录字段通过，`zmq_send` 调用数 1、`zmq_setsockopt` 调用数 0；后续发送/接收 `STATE`、长度 0、缓冲不变；关闭 `OK` 且首次错误保持 `TIMEOUT`；见 [green.log](green.log) |
| 注入隔离与构建边界 | `LD_PRELOAD` 仅由 CTest `T014` 的 `cmake -E env` 子进程设置；检查链接、符号、安装与 `build/m38` | shim 与测试目标单独链接 `dl`；测试二进制不链接/不包含 shim；产品、公开头、安装前缀无 shim；`libibcs.so` 仍只导出五符号；`build/m38` 不构建 shim/fault 且仅注册 `T013` | 通过：见 [inspect.log](inspect.log)；父环境 `ld_preload_parent_absent`；安装前缀仅 6 个允许文件；`build/m38` 仅 `T013`；受保护路径 `protected_diff_exit=0` |
| 负对照与回归 | `/tmp/ibcs-t014-negctl` 基线、三种变异；`check_case T014` 重复 5 次；`regress_host`；`verify.sh`；`--self-test` | 基线通过；三种变异均须失败；重复与回归全部退出 0 | 通过：基线 0；禁用匹配 8（5 个注入用例失败）；吞关闭错误 8（`Close`/`CtrlSurvives` 失败）；不清槽 8（6 个用例槽检查失败）；重复 5 次 0；`regress_host` 14/14；`verify_exit=0`；`self_test_exit=0`；见 [red.log](red.log)、[green.log](green.log)、[verify.log](verify.log)、[self-test.log](self-test.log) |

## 说明与边界

- `ibcs_fault_shim` 仅为测试构建的 `SHARED` 目标（`tests/support/fault_shim.cpp`、`tests/support/fault_shim.hpp`），单独链接 `dl`，经 `RTLD_NEXT` 解析并缓存真实 `zmq_socket`/`zmq_setsockopt`/`zmq_send`/`zmq_msg_recv`；只在命中规则时返回指定 errno 并记录命中，其他调用透传真实库。规则按符号、线程、阶段、每符号调用序号（reset 后从 1 计数）与可选 socket 匹配一次性故障，便于 T015/T016 复用（`zmq_poll` 中断与重建 `zmq_socket` 不在本项测试范围）。
- CTest `T014` 另以 `FAIL_REGULAR_EXPRESSION` 拒绝 GTest 零匹配（`Running 0 tests`）、跳过（`SKIPPED`）或禁用（`DISABLED`）输出，结合逐用例断言 `hits==1` 保证未命中注入不能判通过。
- 现有 `src/transport.cpp` 与 `src/channel.cpp` 的关闭失败返回 `IO` 并清槽、`ENOMEM`/`EFAULT` 等错误映射、故障路径零 LINGER 不覆盖原错误、REP 发送超时失效等实现已满足 T014 断言；经负对照确认测试可检出错误后未修改产品源码。未修改设计、需求文档、追溯矩阵、公开头、版本脚本、`src/` 与验证脚本。
- V-08 另要求两线程同时使用 CTRL 与 RESULT 通道、关闭重开结果通道不影响控制与远端算法状态；本项仅覆盖同进程独立 CTRL 存活与关闭/重开结果通道的单线程故障案例。V-09 另要求延迟请求/应答、离线、重建失败、信号中断共享预算与 A/B 旧应答隔离；V-20 另要求本地入队、远端业务拒绝与已执行未回包三类记录及七项取舍走查。上述均未在本项执行，V-08、V-09、V-20 保持“未执行”（仅主机预验证）。

## 结论

- T014 主机预验证通过：WSL 测试子进程 `LD_PRELOAD` 加载测试专用 `ibcs_fault_shim`，`Fault.*` 6 个 GTest 全部通过并重复 5 次；健康关闭 LINGER 失败返回 `IO`、清槽、命中 1 次且命中记录完整；初次 `zmq_socket`/`zmq_msg_recv` 的 `ENOMEM` 返回 `NOMEM`、`EFAULT` 返回 `IO` 且输出槽空；同进程独立 CTRL 继续工作；空槽重复关闭 `OK`；待答 REP 的 `zmq_send` 一次 `EAGAIN` 在零预算下 `TIMEOUT`、仅可关闭且首次错误保留；三种临时副本负对照均被检出；`regress_host` 14/14、`build/m38` 的 `T013` 7/7、`verify.sh` 与 `--self-test` 均退出 0。
- 本证据仅覆盖 V-08/V-09/V-20 的主机预验证片段，不改变三项“未执行”状态，也不代表双板或四场景门禁通过。
