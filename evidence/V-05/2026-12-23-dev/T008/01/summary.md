# T008 单帧流与非阻塞等待 · V-05 证据

- 任务：T008（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场：main 分支，基准提交 `58f7d8f25d6e4b4bcc002e0b5e72d7f2db93a3eb`；工作区含本项改动未提交，见 [git-state.txt](git-state.txt)
- 时间：2026-12-23（UTC 09:14–09:21）
- 平台：WSL2 Ubuntu 22.04.5（内核 6.18.58.1-microsoft-standard-WSL2，x86_64）；GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、Git 2.34.1、clang-format 14.0.6；主机依赖前缀 `/home/tangyp/ibcs-deps/host`（libzmq 4.3.5、cppzmq 4.10.0、GTest 1.14.0）
- 候选版本标识：`dev`（未打版本号的开发工作树，基于 `58f7d8f`）

## 共享原件

- [environment.txt](environment.txt)：工具链、依赖前缀、依赖与源码文件 SHA-256
- [red.log](red.log)：实现前占位实现（`src/transport.cpp` 流 `send`/`recv`、`src/channel.cpp` 流 `sendMessage`/`recvMessage`、`src/api.cpp` 两 C 入口恒返回 `IBCS_IO`）运行 `check_case T008` 失败（`check_case_exit=8`，`Stream.*` 7 个 GTest 全部因行为断言失败，编译与链接正常；日志于测试源码最终 clang-format 排版前采集，行号略有偏移，断言与用例未变）
- [green.log](green.log)：`configure_host build/host`、`check_case T008`（exit 0，`Stream.*` 7 个 GTest 通过）、`ctest -R '^T008$' --repeat until-fail:20`（20 次通过，exit 0）、`regress_host`（8/8 通过，exit 0）
- [inspect.log](inspect.log)：`libibcs.so` 仅导出 `ibcsOpenChannel`/`ibcsCloseChannel`/`ibcsSendMessage`/`ibcsRecvMessage` 四个 C 符号（`nm -D --defined-only` 计数 4，`readelf --dyn-syms` 为四个 `GLOBAL DEFAULT FUNC`）；`ibcsCallChannel` 无定义；内部 C++ 符号仅存在于 `.symtab` 且为 `LOCAL`；`ibcs_core` 的 `IBCS_SOCKET_T::send`/`recv`、`sendMessage`/`recvMessage` 为 `GLOBAL HIDDEN`；`waitReady`/`invalidateChannel` 为文件内 `LOCAL`；`ibcs_contract_tests` 仅含 `include/` 搜索路径并链接 `libibcs.so`；`NEEDED libzmq.so.5`；仅 M3 `src/transport.cpp` 与 M6 `src/context.hpp` 包含 `<zmq.hpp>`；`PROTOCOL`/`IO`/`NOMEM` 失效清理调用点核对；公开头、需求、设计、脚本与版本脚本未修改
- [verify.log](verify.log)：`./scripts/verify.sh` 输出与 `verify_exit=0`（AGENTS.md 77 行、24 个 C/C++ 源文件静态规则/格式/编码规范机检、9 个设计文档代码块、CTest `T001`–`T008` 8 个用例全部执行）
- [self-test.log](self-test.log)：`./scripts/verify.sh --self-test` 输出与 `self_test_exit=0`（50 / 50）
- [git-state.txt](git-state.txt)：Git SHA 与工作区状态

## 输入、预期、实际

| 项 | 输入 | 预期 | 实际 |
|---|---|---|---|
| 空消息 `Stream.Empty` | 配对 `STREAM_TX`/`STREAM_RX` 后 `ibcsSendMessage(tx, nullptr, 0, ms)`，`ibcsRecvMessage(rx, nullptr, 0, &receivedLen, ms)`（`ms=2000`，长度槽预置 123） | 均返回 `IBCS_OK`，`receivedLen == 0` | 通过；见 [green.log](green.log) |
| 未连接发送 `Stream.UnconnectedSend` | 仅打开 `STREAM_TX`（PUSH 绑定，无 PULL）时以 `timeoutMs=0` 与 `20 ms` 发送 `41 00 FF 42`；随后在同端点打开 `STREAM_RX` 再发送同一载荷并接收 | 两次未连接发送均返回 `IBCS_TIMEOUT`；句柄仍可发，后一消息 `OK` 且收到恰为 `41 00 FF 42`，无旧超时消息 | 通过（短预算实际耗时约 21 ms）；见 [green.log](green.log) |
| 空接收后传载荷 `Stream.ImmediateRecvThenPayload` | 配对后先以 `timeoutMs=0` 接收（缓冲区 8 字节预填 `0xA5`），再发送 `41 00 FF 42` 并以 2000 ms 接收 | 首次 `IBCS_TIMEOUT`、长度槽 0、缓冲区全哨兵；随后 `IBCS_OK`、长度 4、前 4 字节相符、第 5 字节仍为哨兵 | 通过；见 [green.log](green.log) |
| 长度与内嵌零 `Stream.PayloadLengths` | 依次发送空载荷（空指针）、`{00}`、`{41 00 FF 42}`、`{01 02 00 04 00 06}`、256 字节 `00..FF` 模式；另发非空指针零长与零长空指针帧，接收缓冲区 300 字节预填哨兵 | 每条均 `OK`、长度相等、逐字节一致、长度之后哨兵不变；非空指针零长帧接收 `OK` 且长度 0、缓冲区不变 | 通过；见 [green.log](green.log) |
| 容量不足与零容量 `Stream.TooSmallConsumes` | 发送 5 字节 `{10 00 20 30 40}`；以 4 字节缓冲（哨兵 `0xA5`）接收；随后立即接收；再发送 `{51 00 52}`；再以零容量空指针接收 5 字节与空消息 | `TOO_SMALL`、长度槽 5、缓冲区不变；下一立即接收 `TIMEOUT` 且长度 0（整条已消费不可重取）；后续 3 字节正常 `OK`；零容量接收 5 字节 `TOO_SMALL` 长度 5；零容量接收空消息 `OK` 长度 0 | 通过；见 [green.log](green.log) |
| 方向、参数与本地上限 `Stream.DirectionAndLimits` | `rx` 上发送、`tx` 上接收；空通道、`len>0` 空数据、空长度槽、`cap>0` 空数据；`STREAM_TX` 发送 `M+1` 字节与 `STREAM_RX` 发送 `M+1` 字节；`RPC_CLIENT` 上 send/recv；`RPC_SERVER` 未收先发 | 方向错误均 `STATE` 且长度槽清零、不提交消息；空参数 `INVALID` 且长度槽清零；`STREAM_TX` 的 `M+1` 返回 `LIMIT` 且不提交，接收角色超长先返回 `STATE`；随后合法消息完整到达；`RPC_CLIENT` send/recv 与 `RPC_SERVER` 未收先发均 `STATE` | 通过（`M=4194304`，`M+1` 以 4194305 字节缓冲提交）；见 [green.log](green.log) |
| 两独占线程就绪同步 `Stream.ThreadedExchange` | 主线程选新回环端点；发送线程与接收线程各自打开、使用并关闭自己的 `STREAM_TX`/`STREAM_RX`；互斥量/条件变量等待两通道打开后，接收线程先做 `timeoutMs=0` 空接收并报告，再通知发送线程发送 `41 00 FF 42` 与空消息；无固定睡眠 | 两道打开 `OK`；空接收 `TIMEOUT` 且长度 0；载荷 4 字节相符、尾字节哨兵不变；空消息 `OK` 长度 0；两端关闭 `OK`；连续 20 次运行通过 | 通过（单次约 0–1 ms，20 次无失败）；见 [green.log](green.log) |
| 单预算等待与非阻塞 | `IBCS_SOCKET_T::send`/`recv` 源码与行为 | `dontwait` 收发、可变 poll 项与 chrono 毫秒重载；显式 0 每阶段最多一次尝试；`EAGAIN`/`EINTR`/虚假就绪/分片返回 0 按同一 `IBCS_DEADLINE_T` 重算；有值且长度为 0 视为成功 | 通过（`Stream.Empty`、`Stream.UnconnectedSend`、`Stream.ImmediateRecvThenPayload` 与 [inspect.log](inspect.log) 源码行核对）；`EINTR` 实际注入留待后续故障注入任务 |
| `PROTOCOL`/`IO`/`NOMEM` 失效清理 | `src/transport.cpp`/`src/channel.cpp` 源码核对 | 接收先查 `more()` 返回 `PROTOCOL` 且不复制；`ENOMEM`/`std::bad_alloc`→`NOMEM`、其余→`IO`；M2 对 `PROTOCOL`/`IO`/`NOMEM` 以零 LINGER 关闭并置 `INVALID`，后续操作 `STATE`，关闭释放句柄 | 实现与调用点见 [inspect.log](inspect.log)；公开 C ABI 无故障注入手段，确定性多帧/错误注入与独立对端原始字节核对未在本项执行，留待后续任务 |
| `libibcs.so` 导出与公开消费边界 | `nm`/`readelf`/`ldd` 与编译命令检查 | 仅导出已实现 4 个 C 符号；`ibcsCallChannel` 未定义；内部符号隐藏；契约测试仅见 `include/` 与 `libibcs.so` | 通过；见 [inspect.log](inspect.log) |
| 红灯（占位实现） | 六个流函数占位恒返回 `IBCS_IO` | `Stream.*` 7 个用例均因预期行为缺失失败（非依赖/路径/框架错误） | `check_case_exit=8`，7 个 GTest 全部行为断言失败；见 [red.log](red.log) |
| 回归与验证入口 | `regress_host`、`./scripts/verify.sh`、`./scripts/verify.sh --self-test` | 退出码 0 | `regress_host` 8/8；`verify.sh` 退出码 0（24 个源码文件、8 个 CTest 全部执行）；自测 50 / 50；见 [green.log](green.log)、[verify.log](verify.log)、[self-test.log](self-test.log) |

## 结论

- T008 主机预验证通过：`IBCS_SOCKET_T::send`/`recv` 以非阻塞 cppzmq 收发、可变 poll 项与 chrono 毫秒重载在同一单调预算下等待，零长度消息有值即成功，接收先检查 `more()` 再比较容量且仅成功时复制；M2 在 `STREAM_TX`/`STREAM_RX` 上校验方向、阶段与 `M+1` 上限，超时保持可用，`PROTOCOL`/`IO`/`NOMEM` 走零 LINGER 故障关闭并失效；M1 新增两 C 入口并先清零长度槽；`libibcs.so` 仅新增导出 `ibcsSendMessage`/`ibcsRecvMessage`（当前 4 个 C 符号，`ibcsCallChannel` 仍未定义）。
- 本证据仅覆盖 V-05/V-09/V-10/V-12/V-22 中单帧流收发原语、非阻塞预算行为、本地长度/容量边界与流方向的公开接口主机预验证部分；`callChannel` 与 RPC_SERVER/REQ 路径（T009 起）、`EINTR`/`IO`/`NOMEM` 确定性故障注入、独立 cppzmq 对端原始字节核对（V-22 完整判据）、持续高频推送、双板真实链路与性能均未在本项执行。`docs/requirements/03-verification.md` 中 V-05、V-09、V-10、V-12、V-22 保持“未执行”，未修改追溯矩阵。
