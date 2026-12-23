# T012 独立对端核对透明传输 · V-03 证据

- 任务：T012（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场：main 分支，基准提交 `911c8bb95f55842957f0d3c9e7df2baefbe6a935`；工作区含本项新增与修改未提交，见 [git-state.txt](git-state.txt)
- 时间：2026-12-23（UTC 10:30–10:43）
- 平台：WSL2 Ubuntu 22.04.5（内核 6.18.58.1-microsoft-standard-WSL2，x86_64）；GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、Git 2.34.1、clang-format 14.0.6；主机依赖前缀 `/home/tangyp/ibcs-deps/host`（libzmq 4.3.5、cppzmq 4.10.0、GTest 1.14.0）
- 候选版本标识：`dev`（未打版本号的开发工作树，基于 `911c8bb`）

## 共享原件

- [environment.txt](environment.txt)：工具链、依赖前缀与依赖/源码/构建产物 SHA-256
- [red.log](red.log)：实现前红灯（`tests/tools/peer.cpp` 仅探针与参数错误占位，构建成功、`Wire.*` 5/5 行为失败，`check_case_exit=8`）与负对照（`/tmp/ibcs-t012-negctl` 基线通过；在独立对端 `sendFrame` 给所有发送的返回值追加一个 `0x5A` 字节后构建成功、`Wire.NoEnvelope`/`Wire.RpcInjectedReply`/`Wire.RpcServerWithPeerClient`/`Wire.StreamRxWithPeerPush` 4/5 断言失败，`mutation_check_case_exit=8`）
- [green.log](green.log)：`configure_host build/host`、`check_case T012`（exit 0，`Wire.*` 5/5 通过，约 0.5 s）、`ctest -R '^T012$' --repeat until-fail:20`（20 次通过，exit 0）、`regress_host`（12/12 通过，exit 0）
- [inspect.log](inspect.log)：`ibcs_peer` 依赖（NEEDED 仅 `libzmq.so.5` 等系统库，无 `libibcs.so`）、`ibcs_integration_tests` 依赖与编译/链接命令（仅 `tests/` 与公开 `include/`，链接 `libibcs.so` 与 GTest，无 `src/`/直接 cppzmq/libzmq）、`libibcs.so` 五符号导出、ZeroMQ 使用范围（仅 `src/context.hpp`、`src/transport.cpp`、`tests/tools/peer.cpp`）、向量定义与断言、`Wire.*` 用例列表
- [verify.log](verify.log)：`./scripts/verify.sh` 输出与 `verify_exit=0`（31 个 C/C++ 源文件静态规则/格式/编码规范机检、9 个设计文档代码块、追溯 12 轮 / 47 输入 / 30 规格 / 23 验证、CTest `T001`–`T012` 12 个用例全部执行）
- [self-test.log](self-test.log)：`./scripts/verify.sh --self-test` 输出与 `self_test_exit=0`（50 / 50）
- [git-state.txt](git-state.txt)：Git SHA、工作区状态与受保护文件无差异检查

## 输入、预期、实际

| 项 | 输入 | 预期 | 实际 |
|---|---|---|---|
| `Wire.NoEnvelope`（无信封与 RPC 双向透明） | IBCS `RPC_CLIENT` 对独立 peer `rep echo`；向量为空、`5A`、`41 00 FF 42`、255/256/300 字节模式 | `observed == input`、`more == false`、`observed.size() == input.size()`；IBCS 回复与请求逐字节一致，长度准确；peer 观察记录不包含 libzmq 空分隔帧或 ZMTP 帧头 | 通过：5 个向量往返一致，观察记录长度/内容/MORE 与输入相同；见 [green.log](green.log)、[inspect.log](inspect.log) |
| RPC 独立返回值与反向对接 | `Wire.RpcInjectedReply`：peer `rep inject` 按 stdin 注入与请求不同的回复字节；`Wire.RpcServerWithPeerClient`：peer `req inject` 向 IBCS `RPC_SERVER` 发送请求并观察其回复 | 请求与回复长度/内容逐字节一致且不互相派生；peer 观察回复 `more == false`；零长与含 `00` 向量正常；服务端收到请求后应答，peer 逐条记录 | 通过：两用例均覆盖同一 6 个向量；IBCS 与 peer 两端长度、内容和 MORE 一致；见 [green.log](green.log) |
| 流两端分别换 peer | `Wire.StreamTxWithPeerPull`：IBCS `STREAM_TX` 对 peer `pull capture`；`Wire.StreamRxWithPeerPush`：peer `push inject` 对 IBCS `STREAM_RX` | 每帧为单帧应用消息，长度/内容/MORE 两端一致；0、1、255、256、300 字节及含 `00` 向量无截断、前后缀或额外帧；发送后有限 LINGER 保证末帧到达 | 通过：两方向均覆盖 6 个向量，peer 观察记录（含 256/300 字节跨过 255 字节短长度边界）与 IBCS 接收缓冲一致，尾部哨兵不变；见 [green.log](green.log)、[inspect.log](inspect.log) |
| 独立对端一字节负对照 | `/tmp/ibcs-t012-negctl` 临时副本基线；随后在 peer `sendFrame` 将每个发送帧末尾追加 `0x5A` 字节 | 基线 `check_case T012` 退出 0；变异构建成功但断言必须拒绝（长度/内容不符或 `TOO_SMALL`），不能仍通过 | 通过：基线 `baseline_check_case_exit=0`；变异 `mutation_build_exit=0`、`mutation_check_case_exit=8`，`Wire.NoEnvelope`、`Wire.RpcInjectedReply`、`Wire.RpcServerWithPeerClient`、`Wire.StreamRxWithPeerPush` 4/5 失败（如观察或回复长度 1/2/5/256/257 与期望 0/1/4/255/256 不符、末字节 `0x5A` 与哨兵 `0xA5` 不符）；`Wire.StreamTxWithPeerPull` 因 peer 仅接收不发送而不受该变异影响；见 [red.log](red.log) |
| 产品/对端边界与独立构建 | `ldd`、`readelf -d`、`build.ninja` 链接/编译命令、`grep` 源码 include | `ibcs_peer` 不链接 `ibcs`（NEEDED 仅 `libzmq.so.5` 等系统库）；`ibcs_integration_tests` 只经公开头与共享库 `ibcs` 及 GTest 消费，不含 `src/` 与直接 cppzmq/libzmq；`libibcs.so` 仍恰导出五个 C 符号；产品仅 M3/M6 与独立测试对端接触 ZeroMQ | 通过：`ibcs_peer` NEEDED `libzmq.so.5`/`libstdc++.so.6`/`libgcc_s.so.1`/`libc.so.6`，无 `libibcs.so`；`ibcs_integration_tests` NEEDED `libibcs.so` 等，链接行仅 `libibcs.so`、`libgtest_main.a`、`libgtest.a`，编译含 `tests/` 与公开 `include/` 且无 `src/`；`libibcs.so` 导出 `ibcsOpenChannel`/`ibcsCloseChannel`/`ibcsCallChannel`/`ibcsSendMessage`/`ibcsRecvMessage` 五符号；`<zmq.hpp>` 仅出现在 `src/context.hpp`、`src/transport.cpp` 与 `tests/tools/peer.cpp`；见 [inspect.log](inspect.log) |
| 回归与验证入口 | `check_case T012`、`--repeat until-fail:20`、`regress_host`、`./scripts/verify.sh`、`./scripts/verify.sh --self-test` | 全部退出 0；`T001`–`T012` 12 个 CTest 全部执行；自测 50 项通过；T001 探针入口保持可用 | 通过：`check_case_exit=0`；重复 20 次通过；`regress_host_exit=0`（12/12，含 `T001` 探针）；`verify_exit=0`（31 个源文件、9 个代码块、12 个 CTest）；`self_test_exit=0`（50/50）；见 [green.log](green.log)、[verify.log](verify.log)、[self-test.log](self-test.log) |

## 说明与边界

- T012 将 `ibcs_peer` 源改为 `tests/tools/peer.cpp`（删除已合并替代的 `tests/tools/deps.cpp`）：无参数保留 T001 探针（`41 00 42`，输出仍含 `probe ok: 41 00 42`）；带参数为不链接 `ibcs` 的独立 cppzmq 对端，`ROLE` 为 `req`/`rep`/`push`/`pull`（`rep`/`push` 绑定，`req`/`pull` 连接），`MODE` 为 `echo`/`capture`/`inject`。stdin 为 4 字节大端长度加测试向量；stdout 观察记录为 4 字节长度、1 字节 MORE 与载荷。REQ/REP 空分隔帧由 libzmq 生成/剥离，peer 通过 `zmq::message_t` 只观察应用 body；ZMTP Greeting/READY、帧 flags/size 与空分隔帧均不进入记录或 IBCS 载荷（05 §4/§7、R-29）。
- 新增 `tests/support/peer_process.hpp`/`peer_process.cpp`（`fork`/`execvp`、双管道、`SIGPIPE` 忽略、有界等待与析构清理）与 `tests/integration/wire.cpp`（`Wire.NoEnvelope`、`Wire.RpcInjectedReply`、`Wire.RpcServerWithPeerClient`、`Wire.StreamTxWithPeerPull`、`Wire.StreamRxWithPeerPush`）；根 `CMakeLists.txt` 建立 `ibcs_integration_tests` 并注册 CTest `T012`（`--gtest_filter=Wire.*`，超时 120 s），保留 T001 探针与其他既有用例。测试夹具仅使用 POSIX 进程控制与信号忽略以管理子进程，不引入产品代码、接口、线程或配置；未修改设计、需求、追溯矩阵、公开头、版本脚本与产品 C++ 源码。
- V-03 要求两种不同业务载荷复用同一接口且应用不直接操作底层 socket，并需 S01–S04 双板链路；本项仅以请求/流两类不同载荷经五个公开函数与独立对端验证透明字节，未执行 S01–S04 场景、目标交叉构建与双板实测，V-03 保持“未执行”。V-18 要求双板请求应答/连续推送与 PCIe 路由，本项仅提供主机侧独立对端与 libzmq/TCP 调用路径/链接证据，V-18 保持“未执行”。V-22 的独立 cppzmq 对端、RPC 双向与流单向、零长/内嵌零/不同长度、无额外应用帧/前后缀/截断及排除底层协议封装在主机范围已覆盖，但未做板端部署核对，V-22 仍保持“未执行”。

## 结论

- T012 主机预验证通过：不链接 `ibcs` 的独立 cppzmq 对端 `ibcs_peer` 保留 T001 探针入口；四角色分别与独立对端对接，0、1、255、256、300 字节及含 `00` 向量的长度、内容与 MORE 一致，未将 REQ/REP 分隔帧或 ZMTP 封装计入载荷；独立对端返回值多一字节的负对照被断言拒绝；`check_case T012`、重复 20 次、`regress_host` 12/12、`./scripts/verify.sh` 与 `--self-test` 均退出 0。
- 本证据仅覆盖 V-03/V-18/V-22 的主机预验证部分；场景与双板验证未执行，V 项保持“未执行”。
