# T016 迟到请求、旧应答与重建 · V-06 证据

- 任务：T016（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场：main 分支，基准提交 `fc364bedac0b3038eed31ecb6a7e0a907ca7d9a0`；工作区含本项新增与修改未提交，见 [git-state.txt](git-state.txt)
- 时间：2026-12-23（UTC）
- 平台：WSL2 Ubuntu 22.04.5（内核 6.18.58.1-microsoft-standard-WSL2，x86_64）；GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、Git 2.34.1、clang-format 14.0.6；主机依赖前缀 `/home/tangyp/ibcs-deps/host`（libzmq 4.3.5、cppzmq 4.10.0、GTest 1.14.0）
- 候选版本标识：`dev`（未打版本号的开发工作树，基于 `fc364be`）

## 共享原件

- [environment.txt](environment.txt)：工具链、依赖前缀、变更/未变/构建产物 SHA-256、shim NEEDED、libibcs 五符号与 shim 控制/拦截符号摘要
- [red.log](red.log)：`/tmp/ibcs-t016-negctl` 临时副本基线与六类负对照。基线副本通过（`baseline_exit=0`，4/4）；六类负对照均构建成功（`mutation_build_exit=0`）且 `check_case T016` 退出 8：`late_as_b`（夹具测试替身把 A 的迟到回复作为 B 连接应答）仅 `Rebuild.LateA` 失败，被 `reply_b==id_b` 关联断言与请求/回复计数检出（期望 B 得到 `{B1 00 22 B2}`，实际 `{A1 00 11 A2}`）；`no_hold_request`（不延迟 A 请求）`LateA` 与 `Budget` 失败；`keep_old_req`（提交超时后保留旧 REQ、不丢弃不重建）`LateA`/`LateReply`/`Fault`/`Budget` 四项失败（B 返回 `IO` 或未提交/超时）；`fault_mapping`（重建失败固定返回 `IO`）`Fault` 的 ENOMEM→`NOMEM` 断言失败（实际 `-6`、期望 `-8`）；`budget_reset`（重建后重置预算）`Budget` 失败：等待 `500ms@216795us,500ms@217440us`、耗时 `759745us` 越过 500 ms 入口截止点与上限；`clear_pending`（空闲查询清除未决标志）`LateA` 的 `aPendingAfterIdle`/`pendingA` 断言失败；临时副本已恢复并删除
- [green.log](green.log)：`configure_host build/host` 与构建（exit 0）、`check_case T016`（exit 0，4/4，约 1.97 s；`Rebuild.LateA` 279 ms、`Rebuild.LateReply` 281 ms、`Rebuild.Fault` 640 ms、`Rebuild.Budget` 725 ms）、`ctest -R '^T016$' --repeat until-fail:5`（exit 0，5/5，约 9.69 s）、`regress_host`（16/16，exit 0，约 41.3 s）、`build/m38` 重新配置构建且 `check_case T013 build/m38`（7/7，exit 0，约 3.5 s）
- [inspect.log](inspect.log)：`libibcs.so` 仍恰导出 `ibcsOpenChannel`/`ibcsCloseChannel`/`ibcsCallChannel`/`ibcsSendMessage`/`ibcsRecvMessage` 五符号；`ibcs_integration_tests` NEEDED 仅 `libibcs.so` 与系统库，无 shim；shim 仅测试构建、NEEDED 仅系统库；`src/`、`include/`、`cmake/` 无 `fault_shim`/`delay_peer` 引用；`install(TARGETS ...)` 仅安装 `ibcs` 与两个公开头及包配置，全新安装前缀仅六个允许文件，无 shim/delay_peer；默认树 16 项、`build/m38` 仅 `T013` 且 `build.ninja` 无 `delay_peer`/`rebuild`/shim/budget 目标；受保护路径（`include`、`src`、`docs/requirements`、`docs/superpowers/specs`、`docs/superpowers/plans`、`scripts`）相对 HEAD 无差异；父环境无 `LD_PRELOAD`
- [verify.log](verify.log)：`./scripts/verify.sh` 输出与 `verify_exit=0`（39 个 C/C++ 源文件基础规则/格式/编码规范机检、9 个设计文档代码块、追溯 12 轮 / 47 输入 / 30 规格 / 23 验证、CTest `T001`–`T016` 16 个用例全部执行）
- [self-test.log](self-test.log)：`./scripts/verify.sh --self-test` 输出与 `self_test_exit=0`（50 / 50）
- [git-state.txt](git-state.txt)：Git SHA、工作区状态与受保护文件无差异检查

## 输入、预期、实际

| 项 | 输入 | 预期 | 实际 |
|---|---|---|---|
| 延迟 A 请求到达与空闲查询未决保留（`Rebuild.LateA`） | 测试内置双连接原始 TCP/ZMTP 3.1 时序夹具（`tests/support/delay_peer.hpp`/`.cpp`）在握手后缓冲 A 完整请求并保留旧连接；A 以 200 ms 预算提交后超时，原 `RPC_CLIENT` 句柄重建新 REQ 查询 B（2000 ms 预算）；B 返回空闲后再释放 A | A 返回 `IBCS_TIMEOUT`、长度槽 0、缓冲不变且 A 仅缓冲 1 次未交付/未执行；B 返回 `OK`、`reply_b==id_b`；事件顺序 `handshake@1`→`buffered@1(A)`→`handshake@2`→`request@2(B)`→`reply@2(B)`→`request@1(A)`→`execute@1(A)`→`reply@1[-1](A)`；`executions_a==1`、`a_pending_after_idle` 与 `pendingA` 保留；B 连接未收到 A 回复；A 未重发；`zmq_socket` 调用 2 次 | 通过：`LateA events=handshake@1[0,0],buffered@1[0,4],handshake@2[0,0],request@2[0,4],reply@2[0,4],request@1[0,4],execute@1[0,4],reply@1[-1,4]`；`Rebuild.LateA` 279 ms；4/4 通过，见 [green.log](green.log)、[red.log](red.log) |
| 延迟 A 回复与旧连接断开后回待收（`Rebuild.LateReply`） | 时序夹具握手后立即交付 A 给模拟 REP（executionsA=1）但延迟回复；A 200 ms 超时销毁旧 REQ 并关闭旧连接；对端观察到旧连接关闭后释放回复并回待收，再发起 B | A 返回 `TIMEOUT`、缓冲不变；旧连接关闭前回复未尝试；释放后 A 回复写旧连接失败/丢弃、`awaitingReceive==true`；随后 B 成功且 `reply_b==id_b`；事件顺序 `handshake@1`→`request@1(A)`→`execute@1(A)`→`oldClosed@1`→`reply@1[-1](A)`→`awaitReceive@1`→`handshake@2`→`request@2(B)`→`reply@2(B)`；B 连接无 A 回复；`executions_a==1` | 通过：`LateReply events=handshake@1[0,0],request@1[0,4],execute@1[0,4],oldClosed@1[0,0],reply@1[-1,4],awaitReceive@1[0,0],handshake@2[0,0],request@2[0,4],reply@2[0,4]`；`Rebuild.LateReply` 281 ms；见 [green.log](green.log)、[red.log](red.log) |
| 重建失败映射与不提交 B（`Rebuild.Fault`） | 独立 `ibcs_peer rep capture` 收到 A 且不回包使 A 提交超时；分别对重建的 `zmq_socket` 注入一次 `ENOMEM` 与 `EFAULT`（线程、阶段 CALL、序号 1） | 分别返回 `IBCS_NOMEM`/`IBCS_IO`、`replyLen=0`、缓冲不变、命中 1 次且命中记录匹配；`zmq_socket` 1 次、`setsockopt`/`connect`/`send`/`recv` 0 次；无 B 提交/对端额外观察；`pendingA` 保留；再次调用返回 `STATE`、关闭 `OK`；A 仅被对端观察一次 | 通过：`Rebuild.Fault` 640 ms；两例错误映射、命中记录、无 B 发送/观察、A 未重发与仅可关闭断言均通过；见 [green.log](green.log)、[red.log](red.log)（`fault_mapping` 检出 ENOMEM 被吞为 IO、`keep_old_req` 检出未重建） |
| 重建计入 B 单预算（`Rebuild.Budget`） | A 提交超时后句柄需重建；对重建 `zmq_socket` 注入 200 ms `IBCS_FAULT_INJECT_DELAY` 延迟直通；B 以 500 ms 单预算提交，对端保持不答 | 重建延迟计入 M1 入口截止点：B 提交成功（`zmq_send` 返回 4 字节、对端收到 B），接收等待约剩余 300 ms 而非完整 500 ms；显式截止点算术与真实耗时均在 500 ms 预算（+容差）内；`hit.mode==DELAY`、序号 1、命中 1 次；A 未交付/未重发 | 通过：`Budget budget_ms=500 elapsed_us=509555 waits=284ms@216713us,283ms@217378us`，事件 `handshake@1,buffered@1(A),handshake@2,request@2(B)`；`Rebuild.Budget` 725 ms；显式截止与真实耗时约 510 ms 均通过；见 [green.log](green.log)、[red.log](red.log)（`budget_reset` 负对照等待 500 ms、耗时约 760 ms 被检出） |
| 测试替身负对照与隔离检查 | 六类临时副本变异（迟到回复当 B、未延迟请求、保留旧 REQ、重建错误映射吞错、重建重置预算、空闲查询清除未决标志）；检查导出、安装、目标隔离与验证脚本 | 每类负对照均被对应断言检出且退出 8；夹具与 shim 仅测试构建、不安装、不链接产品；`libibcs.so` 仍仅五符号；`build/m38` 仅 `T013`；`verify.sh`、`--self-test`、`regress_host` 退出 0 | 通过：见 [red.log](red.log)、[inspect.log](inspect.log)、[green.log](green.log)、[verify.log](verify.log)、[self-test.log](self-test.log)；`regress_host` 16/16、`build/m38` 的 `T013` 7/7、`verify_exit=0`、`self_test_exit=0` |

## 说明与边界

- `tests/support/delay_peer.hpp`/`delay_peer.cpp` 为测试内置双连接原始 TCP ZMTP 3.1 NULL 时序夹具：回环监听，完成 Greeting/READY 握手，按连接记录 `handshake`/`buffered`/`request`/`execute`/`reply`/`oldClosed`/`awaitReceive` 事件；首连接可缓冲 A 完整请求并保留旧连接直到 B 完成后释放，或执行 A 后等旧连接关闭再释放延迟回复并回到待收；其余连接按请求回显或保持不答。夹具仅用于故障实验，不作 V-18/V-19 真实直连证据，T020 将用实际场景状态机复核同一时序。
- `tests/support/fault_shim.hpp`/`fault_shim.cpp` 新增 `IBCS_FAULT_INJECT_DELAY`：命中后按 `delayMs` 延迟再透传真实调用并记录 `injected=1` 事件，命中记录 `mode=DELAY`；既有 `ERRNO`/`POLL_ZERO`/`POLL_READY` 与选择器语义不变，shim 仍仅测试构建且不安装。
- `Rebuild.LateA` 在测试驱动中显式保留 `pendingA`（`recordIdleQueryB` 仅采样 `aPendingAfterIdle` 而不清除），对应审阅重点“查询 B 返回空闲之后才到达 START A，不能解除 A 的未决状态”；`Rebuild.Fault` 同时断言 B 重建失败后未决标志仍保留。
- `src/channel.cpp` 的旧 REQ 零 LINGER 丢弃、同端点重建、失败映射 `NOMEM`/`IO`、共享入口截止点与失效仅可关闭实现经全部断言与六类负对照验证无需修改；未修改设计、需求文档、追溯矩阵、公开头、版本脚本、`src/` 与验证脚本。
- V-06 另要求双板 S03 控制闭环（启动、受理、查询生效、停止、拒绝、实际状态与失败原因）实测；本项仅覆盖主机 S03/S06 相关的延迟请求、空闲查询未决保留与旧应答隔离片段，真实双板与四场景门禁未执行，V-06 保持“未执行”（仅主机预验证）。

## 结论

- T016 主机预验证通过：测试内置双连接 ZMTP 时序夹具与 `Rebuild.*` 4 个 GTest 全部通过并 `--repeat until-fail:5` 5/5 通过；延迟 A 请求/回复、`reply_b==id_b`、`executions_a==1`、`a_pending_after_idle`、B 不收到 A、A 未重发、重建 ENOMEM→`NOMEM`/EFAULT→`IO` 且 B 未提交/仅可关闭、重建计入 B 单预算均已验证；六类临时副本负对照均被对应断言检出；`regress_host` 16/16、`build/m38` 的 `T013` 7/7、`verify.sh` 与 `--self-test` 均退出 0。
- 本证据仅覆盖 V-06/V-09/V-20 的主机预验证片段，不改变三项“未执行”状态，也不代表双板或四场景门禁通过。
