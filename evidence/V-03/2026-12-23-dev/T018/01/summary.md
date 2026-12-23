# T018 场景协议与两进程驱动 · V-03 证据

- 任务：T018（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场：main 分支，基准提交 `cbb93c8eccbde60dcc1ebfe05ee2da13abc85767`；工作区含本项新增与修改未提交，见 [git-state.txt](git-state.txt)
- 时间：2026-12-23（UTC）
- 平台：WSL2 Ubuntu 22.04.5（内核 6.18.58.1-microsoft-standard-WSL2，x86_64）；GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、Git 2.34.1、clang-format 14.0.6；主机依赖前缀 `/home/tangyp/ibcs-deps/host`（libzmq 4.3.5、cppzmq 4.10.0、GTest 1.14.0）
- 候选版本标识：`dev`（未打版本号的开发工作树，基于 `cbb93c8`）

## 共享原件

- [environment.txt](environment.txt)：工具链、依赖前缀与固定版本校验值、变更/未变源文件与二进制 SHA-256、`libibcs.so` 五符号导出、场景程序直接 `NEEDED`、loop 工件摘要
- [red.log](red.log)：初始红说明与 `/tmp/ibcs-t018-negctl` 临时副本基线和五类负对照。基线副本通过（`negctl_baseline_exit=0`，`Fixture.Decode` 1/1 与 loop 双进程通过）；五类变异均构建成功（`mutation_build_exit=0`）且检查退出 1：`decode_reject_all`（缺失解码行为，`Fixture.Decode` 失败、双端判定均不符预期）、`accept_forged`（移除长度校验，协议与双端判定失败）、`wrong_endian`（头字段错误字节序，协议与 loop 帧失败）、`card_disagree`（仅卡端翻转向量 1 判定，被 `host/card decode verdicts differ: [True, False, False, False, False, False] vs [True, True, False, False, False, False]` 检出）、`hang_card`（卡端挂起 30 s，10 s 就绪超时后回收，无残留 `ibcs_scenario_card`/`ibcs_scenario_host` 进程）；临时副本与变异工件已删除
- [green.log](green.log)：`build_pair build/host` 退出 0；`check_case T018` 退出 0（`Fixture.Decode` 1/1 与 loop 双进程，0.16 s）；`run_pair.py --artifacts-dir .../loop` 退出 0；`ctest -R '^T018$' --repeat until-fail:5` 5/5 通过；`regress_host` 18/18 通过（`T001`–`T018`，约 41 s）；`build/m38` 仅注册 `T013`、`m38_scenario_target_refs=0`、`T013` 7/7 通过（约 3.4 s）
- [inspect.log](inspect.log)：`libibcs.so` 恰导出 `ibcsOpenChannel`/`ibcsCloseChannel`/`ibcsCallChannel`/`ibcsSendMessage`/`ibcsRecvMessage` 五符号；`ibcs_scenario_host`/`ibcs_scenario_card` 直接 `NEEDED` 仅 `libibcs.so`、`libstdc++.so.6`、`libgcc_s.so.1`、`libc.so.6`（`ldd` 另见经 `libibcs.so` 传递的 `libzmq.so.5` 与 `libm.so.6`），无 GTest；场景编译命令仅 `-I.../include`（公开头），无 `src/`/`gtest`/`cppzmq`/`zmq.hpp`，链接仅 `libibcs.so`；四场景源文件无内部头/GTest/ZeroMQ 引用；`build/m38` 仅 `T013` 且 `build.ninja` 无场景目标；`include`、`src`、`cmake`、需求、设计规格、实施计划相对 HEAD 无差异（`protected_product_diff_exit=0`）；`scripts/verify.sh` 仅新增 7 行场景目标显式构建保护；loop 负载与双端事件原件
- [verify.log](verify.log)：`./scripts/verify.sh` 退出 0（45 个自写 C/C++ 源文件基础规则/格式/编码规范机检、9 个设计文档代码块、追溯 12 轮 / 47 输入 / 30 规格 / 23 验证、`OK: 已显式构建场景目标 ibcs_scenario_host / ibcs_scenario_card`、CTest `T001`–`T018` 18 个用例全部执行）
- [self-test.log](self-test.log)：`./scripts/verify.sh --self-test` 退出 0（50 / 50）
- [git-state.txt](git-state.txt)：Git SHA、工作区状态、差异统计与受保护路径差异检查
- [loop/](loop/)：最终 `pair loop` 运行的双端工件——[profile.txt](loop/profile.txt)（负载与共享校验向量文件）、[profile.txt.host.events](loop/profile.txt.host.events)、[profile.txt.card.events](loop/profile.txt.card.events)、`profile.txt.card.ready`、host/card stdout/stderr 日志

## 输入、预期、实际

| 项 | 输入 | 预期 | 实际 |
|---|---|---|---|
| 固定 46 字节网络序头与往返（`Fixture.Decode`） | `kind=0x12,status=0x34`，`op=0x0102030405060708`、`instance=0x1112131415161718`、`run=0x2122232425262728`、`source=0x3132333435363738`、`seq=0x4142434445464748`，载荷 `41 00 FF 42`；另测全零字段空载荷 | 编码恰 50 字节（46 头 + 4 载荷），头逐字节为大端序、`data_len=00 00 00 04`；解码回原字段与载荷；`EXPECT_FALSE(decode(truncated,out)); ASSERT_TRUE(decode(encode(in),out)); EXPECT_EQ(out.data,in.data);` | 通过：`Fixture.Decode` 1/1；期望头字节数组与编码逐字节相等；报文整帧 `0100000000004c4f4f5000000000494e5354000000000000000100000000000000010000000000000000000000044100ff42`；见 [green.log](green.log)、[red.log](red.log) |
| 截短与错误长度/溢出维度拒绝（`Fixture.Decode` 与共享向量） | 45 字节截短头、10 字节短头、空串、`data_len` 大 1（5 对 4）、截短体（49 字节）、尾随 1 字节、`data_len=0xFFFFFFFF`、`data_len=0xFFFFFFD6`（`46+data_len` 回绕）；含 `00` 载荷 | 全部拒绝且失败不修改输出事件；仅合法 50 字节帧接受 | 通过：6 条共享向量长度 `[50, 50, 45, 46, 46, 49]`、判定 `[True, False, False, False, False, False]`，两进程一致且与预期一致；`Fixture.Decode` 失败后输出保持 `op=0xDEADBEEF`；`accept_forged`/`wrong_endian` 负对照被检出；见 [green.log](green.log)、[red.log](red.log)、[loop/profile.txt](loop/profile.txt) |
| 两进程对同一向量一致判定 | 同一 PROFILE 被卡端与主控读取，各自对六条 `vector_hex` 运行 `decode` 并在独立事件文件记录 `operation=decode` 的 `seq`/`len`/`status`/`frame_hex`/`data_hex` | 两进程对同一向量给出一致判定且等于预期；仅卡端改用不同判定时必须被驱动检出 | 通过：host 与 card 各 6 条 decode 事件 `frame_hex` 与 PROFILE 向量逐字节一致、判定同为 `[True, False, False, False, False, False]`；`card_disagree` 负对照输出 `host/card decode verdicts differ` 并退出 1；见 [loop/profile.txt.host.events](loop/profile.txt.host.events)、[loop/profile.txt.card.events](loop/profile.txt.card.events)、[red.log](red.log) |
| `loop` 两进程经公开 C ABI 收发合法 Event | `ibcs_scenario_card loop CTRL JOB RESULT PROFILE` 先绑定 JOB 并写就绪标记，随后 `ibcs_scenario_host loop ...` 打开 JOB RPC 客户端并调用 `ibcsCallChannel` 发送 50 字节合法 Event（载荷 `41 00 FF 42`） | 卡端先就绪再启动主控；两独立 PID 进程退出 0；请求与回复整帧 50 字节，回复 `kind=2`、固定字段回显、载荷逐字节一致；双端独立事件文件记录操作、实例、批次、序号、长度、状态与本地单调时间 | 通过：端口 `ctrl=127.0.0.1:56121 job=127.0.0.1:57009 result=127.0.0.1:44061`（attempts=1，三者互异）；`card_pid=269597 card_exit=0 host_pid=269600 host_exit=0 ready_before_host=true`；请求帧 `0100000000004c4f4f5000000000494e5354000000000000000100000000000000010000000000000000000000044100ff42`，回复帧 `0200000000004c4f4f5000000000494e5354000000000000000100000000000000010000000000000000000000044100ff42`；host 操作序列 `6×decode, open, send, recv, close`，card 为 `6×decode, open, ready, recv, reply, close`，`open/ready/send/recv/reply/close` 状态均 0；card 事件时间 `open=105321129172750 < ready=105321131487833 < host open=105321152421954`，host 与 card 事件时间各自单调；见 [green.log](green.log)、[loop/](loop/) |
| 场景配置与驱动约束 | PROFILE 记录 `case=loop`、`source=1`、`count=1`、`input_bytes=4`、`output_bytes=4`、`interval_ms=0`、`processing_ms=0`、`pause_at=-1`、`payload_hex=4100ff42` 与 6 条 `vector_hex`；驱动同时绑定分配 3 个回环端口，竞争重选上限 32 次；场景上限随 `IBCS_MAX_MESSAGE_BYTES` 静态校验且按 `46+payload<=M` 拒绝超限 | 负载文件按运行创建并容纳完整载荷；控制/JOB/RESULT 端口互不相同；卡端就绪后才启动主控；结束或超时回收子进程并清理临时目录（`--artifacts-dir` 保留工件） | 通过：`ports attempts=1` 且三端点互异；PROFILE 字段与向量见 [loop/profile.txt](loop/profile.txt)，`validateLoopProfile` 校验 `input_bytes==output_bytes==4`、`46+4<=M` 与向量上限；临时目录缺省清理；`hang_card` 负对照 10 s 就绪超时后返回失败且无残留场景进程；见 [green.log](green.log)、[red.log](red.log) |
| `verify.sh` 接入与构建范围 | 场景目标为 `EXCLUDE_FROM_ALL`；`verify.sh` 在 `build/verify` 全量构建后、CTest 前按 `build.ninja` 检测显式构建两场景目标；CTest `T018` 直接调用 `run_pair.py` 且不调用 `verify.sh` | `verify.sh` 构建场景目标并运行 18 项 CTest 全通过；`--self-test` 保持 50/50；`build/m38` 不声明场景目标 | 通过：`verify.log` 显示 `OK: 已显式构建场景目标 ibcs_scenario_host / ibcs_scenario_card` 与 18/18；`self-test.log` 50/50；`build/m38` 仅 `T013` 且 `m38_scenario_target_refs=0`，`T013` 7/7；`scripts/verify.sh` 仅新增 7 行场景构建分支；见 [verify.log](verify.log)、[self-test.log](self-test.log)、[inspect.log](inspect.log) |

## 说明与边界

- `tests/scenarios/wire.{hpp,cpp}` 仅定义测试夹具 `Bytes encode(const Event&)`、`bool decode(const Bytes&, Event&)` 及场景负载/事件记录辅助；46 字节头与网络序字段属于测试业务协议夹具，不进入 IBCS 接口、产品源码或线协议（R-29，不新增私有消息头）。`Event`/`Bytes` 为计划约定的夹具类型名，内部实际定义 `IBCS_SCENARIO_EVENT_T`/`IBCS_SCENARIO_BYTES_T` 并以别名提供。
- 场景程序只包含公开头 `ibcs.h`/`ibcs_config.h`（经 `wire.hpp`）并链接共享库 `ibcs`，不依赖 GTest、`ibcs_core`、cppzmq 或内部头；`tests/unit/wire.cpp` 属于 GTest 目标 `ibcs_unit_tests`，与场景程序分离。
- `tests/support/run_pair.py` 创建的 PROFILE 与事件文件为测试夹具格式；事件记录 `pid`/`role`/`case`/`operation`/`kind`/`event_status`/`op`/`instance`/`run`/`source`/`seq`/`event_seq`/`len`/`data_len`/`status`/`time_ns`/`data_hex`/`frame_hex`。`time_ns` 取自各进程本地 `steady_clock`；进程中事件按写入顺序单调，驱动核对单调性。
- 本轮未修改 `src/`、`include/`、`cmake/`、版本脚本、需求、设计或实施计划；`scripts/verify.sh` 为 T018 场景目标显式构建增加了 7 行保护分支，`./scripts/verify.sh --self-test` 通过（50/50）。
- T018 的 `loop` 仅验证测试协议夹具与两进程驱动；`S01`–`S08` 场景逻辑留待 T019–T024，场景程序与驱动当前只接受 `loop`。M=38 的边界测试（`build/m38`）只传原始帧，不编译 `wire.cpp` 或不涉及 46 字节事件头。
- 主机证据仅提供 V-03、V-07、V-18、V-20、V-22 的预验证片段：不使用真实主控+TPU 卡、PCIe 虚拟网卡或真实算法负载；两场景进程均链接 `ibcs` 并走本地回环 TCP，不替代 V-19 双板门禁。V-22 的独立 cppzmq 对端核对证据仍为 T012；T018 的透明字节预验证来自公开 C ABI 两进程整帧逐字节一致。
- V-03、V-07、V-18、V-20、V-22 仍保持“未执行”（仅主机预验证），未修改 `docs/requirements/04-trace.md` 或伪造 V 状态。

## 结论

- T018 主机预验证通过：`Fixture.Decode` 覆盖固定 46 字节网络序头、含 `00` 载荷往返、伪造长度大 1、截短头/体、尾随字节、`0xFFFFFFFF` 与回绕维度拒绝；两独立场景进程在同一组六向量上给出相同且符合预期的判定，经公开 C ABI 完成 `loop` 合法 Event 往返（请求/回复整帧 50 字节、载荷 `4100ff42` 逐字节一致、字段关联正确），独立事件文件、卡端先就绪、互异端口、超时回收与清理均通过；五类临时副本负对照被对应断言检出；`regress_host` 18/18、`build/m38` 的 `T013` 7/7 且无场景目标、`./scripts/verify.sh` 与 `--self-test` 均退出 0；`libibcs.so` 仍仅导出五个 C 符号，场景程序仅依赖 `libibcs.so` 与系统库而无 GTest。
- 本证据仅覆盖 V-03/V-07/V-18/V-20/V-22 的主机预验证片段，不改变五项“未执行”状态，也不代表双板、S01–S08 或四场景门禁通过。
