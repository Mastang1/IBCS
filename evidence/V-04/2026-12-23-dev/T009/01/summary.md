# T009 RPC 往返与服务端阶段 · V-04 证据

- 任务：T009（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场：main 分支，基准提交 `bbe363e5866da6b14c0e6c38f84cbdc18b332d91`；工作区含本项改动未提交，见 [git-state.txt](git-state.txt)
- 时间：2026-12-23（UTC 09:43–09:48）
- 平台：WSL2 Ubuntu 22.04.5（内核 6.18.58.1-microsoft-standard-WSL2，x86_64）；GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、Git 2.34.1、clang-format 14.0.6；主机依赖前缀 `/home/tangyp/ibcs-deps/host`（libzmq 4.3.5、cppzmq 4.10.0、GTest 1.14.0）
- 候选版本标识：`dev`（未打版本号的开发工作树，基于 `bbe363e`）

## 共享原件

- [environment.txt](environment.txt)：工具链、依赖前缀、依赖与源码文件 SHA-256
- [red.log](red.log)：实现前占位实现（`src/channel.cpp` 的 `callChannel` 与 `src/api.cpp` 的 `ibcsCallChannel` 恒返回 `IBCS_IO`，REP 分支仍按 T008 拒绝 `RPC_SERVER`）运行 `check_case T009` 失败（`check_case_exit=8`，`Rpc.*` 6 个 GTest 全部因行为断言失败，编译与链接正常）
- [green.log](green.log)：`configure_host build/host`、`check_case T009`（exit 0，`Rpc.*` 6 个 GTest 通过）、`ctest -R '^T009$' --repeat until-fail:20 --output-on-failure`（20 次通过，exit 0）、`regress_host`（9/9 通过，exit 0）
- [inspect.log](inspect.log)：`libibcs.so` 仅导出 `ibcsOpenChannel`/`ibcsCloseChannel`/`ibcsCallChannel`/`ibcsSendMessage`/`ibcsRecvMessage` 五个 C 符号（`nm -D --defined-only` 计数 5，`readelf --dyn-syms` 为五个 `GLOBAL DEFAULT FUNC`）；内部 C++ 符号（含 `callChannel`/`sendMessage`/`recvMessage`/`IBCS_SOCKET_T` 与匿名 `releaseSocket`/`invalidateChannel`/`markNeedsRebuild`）仅存在于 `.symtab` 且为 `LOCAL`；`ibcs_core` 的 `callChannel`/`sendMessage`/`recvMessage` 为 `GLOBAL HIDDEN`；`ibcs_contract_tests` 仅含 `include/` 搜索路径并链接 `libibcs.so`、`GTest::gtest_main`；`NEEDED libzmq.so.5`；仅 M3 `src/transport.cpp` 与 M6 `src/context.hpp` 包含 `<zmq.hpp>`，M1/M2 不接触 ZeroMQ 类型；T009 CTest 过滤器为 `Rpc.*`、超时 120 s；公开头、需求、设计、脚本与版本脚本未修改
- [verify.log](verify.log)：`./scripts/verify.sh` 输出与 `verify_exit=0`（AGENTS.md 77 行、25 个 C/C++ 源文件静态规则/格式/编码规范机检、9 个设计文档代码块、追溯 12 轮 / 47 输入 / 30 规格 / 23 验证、CTest `T001`–`T009` 9 个用例全部执行）
- [self-test.log](self-test.log)：`./scripts/verify.sh --self-test` 输出与 `self_test_exit=0`（50 / 50）
- [git-state.txt](git-state.txt)：Git SHA 与工作区状态

## 输入、预期、实际

| 项 | 输入 | 预期 | 实际 |
|---|---|---|---|
| 服务端容量不足仍待答 `Rpc.ShortRequest` | 客户端请求 `11 00 22 33`（4 字节）；服务端 3 字节缓冲预填 `0xA5` 接收，随后以容量 3、`timeoutMs=0` 重复接收；服务端发送 1 字节通用拒绝 `7F`；第二笔请求 `05 00 06` 时发送 `42 00 43 44` | 首次接收 `TOO_SMALL`、所需长度 4、缓冲哨兵不变；重复接收本地 `STATE` 且不消费下一请求；客户端收到 1 字节 `7F`（尾字节哨兵不变）；第二笔正常 `OK`、长度 4、逐字节相符且尾部哨兵不变 | 通过（`Rpc.ShortRequest` 2 ms）；见 [green.log](green.log) |
| 入口指针与长度槽 `Rpc.EntryGuards` | `replyLen` 为空、空通道、`requestLen=2` 空请求、`replyCap=4` 空回复缓冲 | 均返回 `INVALID`；非空 `replyLen` 在进入操作时先清零并保持 0；回复缓冲全哨兵不变 | 通过（`Rpc.EntryGuards` 0 ms）；见 [green.log](green.log) |
| 未收先答、待答拒绝与换答 `Rpc.ServerPhase` | `RPC_SERVER` 未收请求即发送 `01 02`；收到请求 `01 00 02` 后待答时发送空数据 `len=1`（`INVALID`）与 `M+1` 数据（`LIMIT`），随后发送合法回复 `7E 00`；进入待收后再发送一次（`STATE`）；再收第二请求 `03` 并回 `41 00 42` | 未收先答 `STATE` 且不提交；待答时 `INVALID`/`LIMIT` 不改变待答阶段且不提交；合法换答 `OK` 回待收；待收再发 `STATE`；后续请求与回复正常；客户端收到 `7E 00` 与 `41 00 42`（尾部哨兵不变） | 通过（`Rpc.ServerPhase` 3 ms）；见 [green.log](green.log) |
| 客户端回复容量小 1 `Rpc.ReplyTooSmall` | 客户端请求 `01 00`，服务端回复 5 字节 `10 00 20 30 40`，客户端 4 字节缓冲（8 字节存储预填哨兵）；随后新请求 `02 00 03`，服务端回复 3 字节 `51 00 52`，客户端 3 字节容量 | 首次 `TOO_SMALL`、`replyLen=5`、输出缓冲 8 字节全哨兵不变、整条回复已消费；后续新请求 `OK`、`replyLen=3`、回复为第二笔内容而非旧回复或请求重放；服务端两笔收到原始请求字节 | 通过（`Rpc.ReplyTooSmall` 1 ms）；见 [green.log](green.log) |
| 未连接超时后上线 `Rpc.UnconnectedTimeout` | 仅打开 `RPC_CLIENT` 无对端；同一请求分别以 `timeoutMs=0` 与 `20 ms` 调用；随后同端点启动 `RPC_SERVER` 并再次调用新请求 `0C 00 0D 0E` | 两次未连接调用均 `TIMEOUT`、`replyLen=0`、缓冲全哨兵且无旧请求留存；服务端上线后首条接收仅为新请求 `0C 00 0D 0E`，回复 `61 00 62 63` 正常到达 | 通过（`Rpc.UnconnectedTimeout` 约 149–175 ms，连接等待计入 `call` 预算，非固定睡眠）；见 [green.log](green.log) |
| 已提交请求超时与重建 `Rpc.TimeoutRebuild` | 预热 `PING`/`PONG` 后，请求 A `0A 00 0B` 以 `100 ms` 预算调用，服务端收到 A 后暂不回复；客户端 `TIMEOUT` 后服务端才发送迟到回复 `LATE`（本地 `OK`）；随后同一客户端句柄新请求 B `0B 00 0C 0D` | A 返回 `TIMEOUT`、`replyLen=0`、缓冲哨兵不变；旧 REQ 以零 LINGER 丢弃并标记需重建；B 调用重建新 REQ 后成功，客户端仅收到 B 的回复 `42 00 4F 4B`，未收到迟到 `LATE`；服务端先收 A 后收 B，无自动重放 | 通过（`Rpc.TimeoutRebuild` 约 106–109 ms）；见 [green.log](green.log) |
| 单预算、提交分界与阶段机 | `src/channel.cpp`/`src/api.cpp` 源码与公开行为 | M1 每个 `call` 入口构造一次 `IBCS_DEADLINE_T` 并传给重建、发送与接收；M3 发送成功为提交分界；未提交超时保持 `READY`，已提交回复超时释放旧 REQ 置 `NEEDS_REBUILD`，重建失败用 `NOMEM`/`IO` 失效且不提交；REP 待收 `OK`/`TOO_SMALL` 进待答、`TIMEOUT` 保持待收，待答发送 `OK` 回待收、`TIMEOUT`/`IO`/`NOMEM` 失效；不启用 `ZMQ_REQ_RELAXED`/`ZMQ_REQ_CORRELATE`、不自动重放 | 行为由 `Rpc.*` 覆盖；实现与调用点核对见 [inspect.log](inspect.log)；`callChannel` 重建失败注入、`PROTOCOL`/`IO`/`NOMEM` 确定性注入与独立对端原始字节核对未在本项执行 |
| 五函数真实定义与导出边界 | `nm`/`readelf`/`ldd` 与编译命令检查 | 五个公开 C 符号均为真实定义且 `GLOBAL DEFAULT`；内部 C++ 符号隐藏；契约测试仅见 `include/` 与共享库 `ibcs` | 通过；见 [inspect.log](inspect.log) |
| 红灯（占位实现） | `callChannel` 与 `ibcsCallChannel` 占位恒返回 `IBCS_IO`，REP 分支未实现 | `Rpc.*` 6 个用例均因预期行为缺失失败（非依赖/路径/框架错误） | `check_case_exit=8`，6 个 GTest 全部行为断言失败；见 [red.log](red.log) |
| 回归与验证入口 | `check_case T009`、重复 20 次、`regress_host`、`./scripts/verify.sh`、`./scripts/verify.sh --self-test` | 退出码 0 | `check_case` 0（6 个通过）；重复 20 次通过；`regress_host` 9/9；`verify.sh` 退出码 0（25 个源码文件、9 个 CTest 全部执行）；自测 50 / 50；见 [green.log](green.log)、[verify.log](verify.log)、[self-test.log](self-test.log) |

## 说明与边界

- 测试夹具让服务端与客户端分属两个独占线程，用互斥量与条件变量同步服务端打开、迟答释放、客户端完成与收尾关闭，不使用固定睡眠；服务端在末次回复后等待客户端完成再关闭，避免测试依赖关闭后的末条送达（接口 §3 不承诺该送达）。`Rpc.TimeoutRebuild` 的 100 ms 为等待应答的超时预算，用于构造已提交请求超时。
- 产品沿用获批设计的 `std::unique_ptr` 托管/重建 socket（动态分配为设计规定，异常在 `noexcept` 边界内映射）；测试使用标准库线程与同步原语作夹具，产品库不创建线程、不接触 `zmq.hpp` 之外的传输实现。

## 结论

- T009 主机预验证通过：`callChannel`/`ibcsCallChannel` 在单一 `IBCS_DEADLINE_T` 下完成 `RPC_CLIENT` 请求应答，按 M3 发送成功划分提交，未提交超时保持就绪、已提交超时丢弃旧 REQ 并隔离迟到应答、下次调用重建成功；REP `recvMessage`/`sendMessage` 实现待收/待答阶段，容量不足的请求仍进入待答并可发送一次通用拒绝，重复接收在本地返回 `STATE`，待答时参数与上限错误保持阶段并可合法换答；客户端回复容量小 1 返回 `TOO_SMALL`、准确长度且不可重取，下一笔新请求成功；`libibcs.so` 导出全部五个 C 函数，内部符号隐藏。
- 本证据仅覆盖 V-04/V-06/V-07/V-09/V-10/V-12 中 RPC 往返、服务端阶段、单预算超时与重建、回复容量边界及 C ABI 导出主机预验证部分；V-04/V-06/V-07 的业务场景（定位、控制闭环、模拟算法二进制往返）、V-09 的请求延迟到达/信号 `EINTR`/重建失败注入/分阶段预算、V-10 的入站 `M+1` 超限/暂停消费内存峰值/多帧对端、V-12 的双通道并发隔离与双板真实链路均未在本项执行。`docs/requirements/03-verification.md` 中 V-04、V-06、V-07、V-09、V-10、V-12 保持“未执行”，未修改追溯矩阵。
