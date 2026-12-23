# T013 容量边界与多帧污染 · V-10 证据

- 任务：T013（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场：main 分支，基准提交 `7cd4e1a6a114e94d9fcdbb8017f6b526374e1b92`；工作区含本项新增与修改未提交，见 [git-state.txt](git-state.txt)
- 时间：2026-12-23（UTC 10:45–11:05）
- 平台：WSL2 Ubuntu 22.04.5（内核 6.18.58.1-microsoft-standard-WSL2，x86_64）；GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、Git 2.34.1、clang-format 14.0.6；主机依赖前缀 `/home/tangyp/ibcs-deps/host`（libzmq 4.3.5、cppzmq 4.10.0、GTest 1.14.0）
- 候选版本标识：`dev`（未打版本号的开发工作树，基于 `7cd4e1a`）

## 共享原件

- [environment.txt](environment.txt)：工具链、依赖前缀、变更/未变/构建产物 SHA-256
- [red.log](red.log)：`/tmp/ibcs-t013-negctl` 临时副本基线通过（`negctl_baseline_exit=0`）；负对照 A 将 `src/transport.cpp` 容量检查移到 `message.more()` 前，构建成功但仅 `Frame.MoreFirst` 失败（`negctl_capacity_first_exit=8`，返回 `TOO_SMALL`、所需长度 4，优先判 `PROTOCOL` 的断言失败）；负对照 B 让 `tests/tools/peer.cpp` 的 `sendFrameWithMore` 始终不置 MORE，构建成功但 `Frame.MoreFirst` 与 `Frame.PartialFirstWait` 失败（`negctl_peer_more_off_exit=8`）
- [green.log](green.log)：`configure_host build/host`、`check_case T013`（exit 0，6/6，约 3.4 s）、默认树重复 5 次、`configure_host build/m38 -DIBCS_MAX_MESSAGE_BYTES=38`、`check_case T013 build/m38`（exit 0，7/7，约 3.3 s）、m38 重复 5 次、`regress_host`（13/13，exit 0），详见 [green.log](green.log)
- [inspect.log](inspect.log)：m38 缓存 `IBCS_MAX_MESSAGE_BYTES:STRING=38`；m38 仅定义 `libibcs_core.a`、`libibcs.so`、`ibcs_peer`、`ibcs_integration_tests`（仅 `frame.cpp` 与 `peer_process.cpp`）且仅注册 CTest `T013`；产品与 `frame.cpp` 编译定义含 `-DIBCS_MAX_MESSAGE_BYTES=38`，独立 `ibcs_peer` 编译 DEFINES 为 `<none>` 且源码无 `ibcs` 包含；peer `ZMQ_MAXMSGSIZE` 常量为 67108864（64 MiB）；`libibcs.so` 仍仅导出五个 C 符号；默认树 13 个 CTest；`small_limit.py` 仅经 `run_command` 调测试二进制；受保护文件无差异
- [verify.log](verify.log)：`./scripts/verify.sh` 输出与 `verify_exit=0`（32 个 C/C++ 源文件静态规则/格式/编码规范机检、9 个设计文档代码块、追溯 12 轮 / 47 输入 / 30 规格 / 23 验证、CTest `T001`–`T013` 13 个用例全部执行）
- [self-test.log](self-test.log)：`./scripts/verify.sh --self-test` 输出与 `self_test_exit=0`（50 / 50）
- [git-state.txt](git-state.txt)：Git SHA、工作区状态与受保护文件无差异检查

## 输入、预期、实际

| 项 | 输入 | 预期 | 实际 |
|---|---|---|---|
| 容量边界与多帧优先（`Frame.MoreFirst`） | 独立 peer 对流 `push`、RPC 服务端 `req`、RPC 客户端 `rep` 发送 4 字节首段（`41 00 FF 42`，MORE=1）与 2 字节尾段；`ibcsRecvMessage`/`ibcsCallChannel` 输出容量 3 | 返回 `IBCS_PROTOCOL`，长度槽为 0，输出缓冲保持预填哨兵不变；若先检查容量会误报 `TOO_SMALL`；失效后后续 recv/send/call 为 `STATE`，仅 close 成功 | 通过：三方向均 `PROTOCOL`、`n=0`、`buffer == before`，随后非法操作 `STATE`、`ibcsCloseChannel` 返回 `OK` 并置空；负对照 A 返回 `TOO_SMALL`/长度 4 被断言拒绝；见 [green.log](green.log)、[red.log](red.log) |
| 只发首段的有限等待（`Frame.PartialFirstWait`） | peer 先仅发送带 MORE 的 4 字节首段并阻塞等待尾记录；以 150 ms 预算接收后再发送尾段 | 首段未组成完整消息时按预算返回 `TIMEOUT`、长度 0、缓冲不变；补尾段后完整多帧先判 `PROTOCOL`、长度 0、缓冲不变 | 通过：流与 RPC 服务端首轮均 `TIMEOUT`/`n=0`/缓冲不变，补尾段后 `PROTOCOL`/`n=0`/缓冲不变；负对照 B 下客户端立即收到单帧导致断言失败；见 [green.log](green.log)、[red.log](red.log) |
| M 与 M+1 本地限制（流/RPC 双向） | 当前 M（默认 4194304，m38 树为 38）：`ibcsSendMessage` 发送 0、M、M+1；`ibcsCallChannel` 请求 0、M、M+1；RPC 服务端回复 0、M、M+1 | 0 与 M 合法提交/传输；M+1 本地返回 `IBCS_LIMIT`，不提交、不交付且后续仍可用；M=38 时即核对 0、38、39 | 通过：`Frame.StreamSizes`/`RpcClientSizes`/`RpcServerSizes` 在默认树与 m38 树均通过；M+1 返回 `LIMIT`，长度槽 0、缓冲不变、peer 未观察到被拒消息，随后合法 1 字节消息/回复成功；见 [green.log](green.log)、[inspect.log](inspect.log) |
| 独立入站 M+1 不交付 | 独立 peer（`maxmsgsize` 64 MiB > 38）向流 `push`、RPC `req`、RPC `rep` 注入 M+1 帧 | 本端 `ZMQ_MAXMSGSIZE=M` 拒绝，接收只允许 `IBCS_IO` 或 `IBCS_TIMEOUT`，长度槽 0、缓冲不变、不交付 | 通过：三方向均返回 `IO` 或 `TIMEOUT`、`n=0`、缓冲哨兵不变；默认树与 m38（39 字节）均通过；见 [green.log](green.log) |
| 容量 M-1 的 `TOO_SMALL`、所需长度与整条消费 | 流接收、RPC 客户端回复、RPC 服务端请求分别注入 M 字节帧，输出容量 M-1（M=38 时为 38 对 37） | 返回 `IBCS_TOO_SMALL`，所需长度恰为 M，输出缓冲全部哨兵不变；整条消息已消费，下一帧/下一笔正常；RPC 服务端进入待答并可回复 | 通过：三方向均 `TOO_SMALL`、长度 M、全部哨兵不变；流下一帧、RPC 客户端下一笔、RPC 服务端回复后下一请求均成功；见 [green.log](green.log) |
| 完整多帧失效仅可关闭 | `Frame.MoreFirst` 中各角色收到完整两帧消息返回 `PROTOCOL` 后，继续调用非关闭入口 | 流/RPC 通道失效后 recv/send/call 返回 `STATE`（长度槽清零），仅 `ibcsCloseChannel` 返回 `OK` 并清槽 | 通过：流、RPC 服务端、RPC 客户端三方向均满足；见 [green.log](green.log) |
| 最小 M=38 握手机制（`Frame.MinimumHandshake`） | 仅 `build/m38`（`IBCS_MAX_MESSAGE_BYTES=38`）编译：四角色与独立 peer 在 M=38 下握手并收发 38 字节；另核对 0/38/39 | REQ/REP 与 PUSH/PULL 握手成功，0 与 38 字节单帧整条传输，39 本地 `LIMIT`、入站拒绝 | 通过：`Frame.MinimumHandshake` 及 m38 的 `StreamSizes`/`RpcClientSizes`/`RpcServerSizes`/`TooSmallConsumes` 7/7 通过；见 [green.log](green.log)、[inspect.log](inspect.log) |
| 回归与负对照检出 | `check_case T013`（默认/m38）、重复 5 次、`regress_host`、`verify.sh`、`--self-test`；临时副本变异 | 全部退出 0，13 个 CTest 全部执行，负对照必须失败 | 通过：默认与 m38 各重复 5 次通过；`regress_host` 13/13；`verify_exit=0`；`self_test_exit=0`；负对照 A 仅 `MoreFirst` 1 项失败、负对照 B `MoreFirst`/`PartialFirstWait` 2 项失败；见 [green.log](green.log)、[red.log](red.log)、[verify.log](verify.log)、[self-test.log](self-test.log) |

## 说明与边界

- 新增 `tests/contract/small_limit.py` 作为两树 CTest `T013` 的外层驱动：读取 `CMakeCache.txt` 与 `build.ninja` 核对 M 定义传播到产品/边界测试且独立 peer 无定义，检查 GTest 用例名与数量完全匹配，直接运行 `ibcs_integration_tests --gtest_filter=Frame.*` 并核对退出码、执行/通过/失败/跳过/禁用计数；不调用 ctest 或 verify.sh，避免同一测试递归。根 `CMakeLists.txt` 对 `-DIBCS_MAX_MESSAGE_BYTES=38` 启用最小限额树，只定义并构建产品、`ibcs_peer` 与含 `tests/integration/frame.cpp` 的集成目标，仅注册 CTest `T013`；默认树保留 T001–T012 并新增 `T013`。
- `src/transport.cpp` 的 `recv` 在 T008 已按设计先判断 `message.more()` 再比较容量，仅在 `OK` 时复制且 `TOO_SMALL` 写所需长度；经源码核对与负对照验证无需修改产品源码。`tests/tools/peer.cpp` 扩展的 `multipart`/`oversize` 模式与 64 MiB `maxmsgsize` 仅为测试对端，不链接 `ibcs`，未引入产品接口、配置、线程或私有消息头。
- V-10 同时要求暂停消费并记录内存峰值/超时以及板端容量定值；本项主机预验证只覆盖容量边界、整条消费、哨兵、超限不交付与多帧优先/部分首段预算，未测板端内存峰值、慢消费背压或真实双板，V-10 保持“未执行”（留待 T023/T033 与双板验证）。

## 结论

- T013 主机预验证通过：默认树按当前 M 运行 6 个 `Frame.*` GTest，独立 `build/m38` 最小限额树在 M=38 下运行 7 个 GTest（含最小握手），覆盖 0/M/M+1（m38 即 0/38/39）、本地 `LIMIT`、入站超限仅 `IO`/`TIMEOUT` 且不交付、容量 M-1 的 `TOO_SMALL`/所需长度/哨兵不变/整条消费、完整多帧优先 `PROTOCOL`、部分首段有限等待、失效仅可关闭；负对照确认 M3 校验顺序与对端 MORE 标志可被测试检出；`check_case T013`、`check_case T013 build/m38`、重复 5 次、`regress_host` 13/13、`verify.sh` 与 `--self-test` 均退出 0。
- 本证据仅覆盖 V-10 的主机预验证部分；板端内存/背压、慢消费暂停与双板验证未执行，V-10 保持“未执行”。
