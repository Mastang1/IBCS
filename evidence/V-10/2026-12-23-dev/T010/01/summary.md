# T010 参数和后置条件矩阵 · V-10 证据

- 任务：T010（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场：main 分支，基准提交 `e346a6b576c4a3debb734aa947efab7d9469c648`；工作区含本项改动未提交，见 [git-state.txt](git-state.txt)
- 时间：2026-12-23（UTC 10:01–10:03）
- 平台：WSL2 Ubuntu 22.04.5（内核 6.18.58.1-microsoft-standard-WSL2，x86_64）；GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、Git 2.34.1、clang-format 14.0.6；主机依赖前缀 `/home/tangyp/ibcs-deps/host`（libzmq 4.3.5、cppzmq 4.10.0、GTest 1.14.0）
- 候选版本标识：`dev`（未打版本号的开发工作树，基于 `e346a6b`）

## 共享原件

- [environment.txt](environment.txt)：工具链、依赖前缀、依赖与源码文件 SHA-256
- [red.log](red.log)：未修改树基线 `check_case T010` 通过记录，以及 `/tmp` 临时副本三组负对照（A 移除 `src/api.cpp` `ibcsRecvMessage` 长度槽清零；B 交换 `src/channel.cpp` `sendMessage` 阶段/上限检查顺序；C 放宽 `recvMessage` 阶段守卫接受 `STREAM_TX`）的差异、编译与失败输出（`mutation_a/b/c_ctest_exit=8`）
- [green.log](green.log)：`configure_host build/host`、`check_case T010`（exit 0，`Arguments.*` 6 个 GTest 通过）、`ctest -R '^T010$' --repeat until-fail:20 --output-on-failure`（20 次通过，exit 0）、`regress_host`（10/10 通过，exit 0）
- [inspect.log](inspect.log)：`libibcs.so` 仅导出五个 C 符号（`nm -D --defined-only` 计数 5，`readelf --dyn-syms` 为五个 `GLOBAL DEFAULT FUNC`）；内部 C++ 符号均 `LOCAL`；`ibcs_contract_tests` 目标仅含 `include/` 搜索路径并链接 `libibcs.so`、`GTest::gtest_main`；CTest `T010` 注册为 `--gtest_filter=Arguments.*`、超时 120 s；`src/api.cpp`/`src/channel.cpp`/`include/`/`src/ibcs.map`/`scripts/` 相对基准提交无差异；M1/M2 守卫位置与 `invalidateChannel` 源码核对（`product_source_diff_exit=0`）
- [verify.log](verify.log)：`./scripts/verify.sh` 输出与 `verify_exit=0`（AGENTS.md 77 行、26 个 C/C++ 源文件静态规则/格式/编码规范机检、9 个设计文档代码块、追溯 12 轮 / 47 输入 / 30 规格 / 23 验证、CTest `T001`–`T010` 10 个用例全部执行）
- [self-test.log](self-test.log)：`./scripts/verify.sh --self-test` 输出与 `self_test_exit=0`（50 / 50）
- [git-state.txt](git-state.txt)：Git SHA 与工作区状态

## 输入、预期、实际

| 项 | 输入 | 预期 | 实际 |
|---|---|---|---|
| `Arguments.Guard` 种子 | `STREAM_TX` 句柄，4 字节缓冲预填 `0xA5`，`actualLen` 预置 99，`ibcsRecvMessage(tx, buffer, 4, &actualLen, 0)` | 返回 `IBCS_STATE`；`actualLen == 0`；缓冲全部保持 `0xA5` 不被写 | 通过（`Arguments.Guard` 1 ms）；见 [green.log](green.log) |
| 四角色非法操作矩阵与阶段保持 | 表驱动 `RPC_CLIENT`（call 合法，send/recv 非法）、`RPC_SERVER` 待收（call/send 非法，recv 合法）、`STREAM_TX`（call/recv 非法，send 合法）、`STREAM_RX`（call/send 非法，recv 合法）；每次非法操作使用有效参数与预置 99 长度槽，随后执行该角色合法操作（0 预算） | 非法 call/send/recv 均返回 `STATE`，长度槽清零，输出缓冲全哨兵不变；错误后合法操作返回 `TIMEOUT`（未连接/空闲）而非 `STATE`，证明未越阶段且未提交数据 | 通过（`Arguments.Guard`、`Arguments.RoleSequences` 4 ms）；见 [green.log](green.log) |
| M1 参数守卫与零长度/零容量空指针 | 空句柄 call/send/recv（含 0 长度/0 容量）；`replyLen`/`actualLen` 为空；请求/回复/发送/接收非零长度配空指针；零长度请求/回复、零容量接收配空指针 | 空句柄、缺必填长度槽、非零长度空数据指针均 `INVALID`，非空长度槽清零，数据不变；零长度/零容量允许空指针并进入 M2，空闲/未连接时 `TIMEOUT` 且长度清零 | 通过（`Arguments.ParameterGuards` 0 ms）；缓冲哨兵与长度槽断言全部成立；见 [green.log](green.log) |
| RPC 服务端/客户端与流非法顺序 | 配对独占线程：服务端待收调 call/send 与空数据 recv，待答调 call、重复 recv、零容量 recv、空数据 send、`M+1` send，再合法回复并回到待收；客户端就绪先 send/recv 非法再两次合法 call；流 `STREAM_TX`/`STREAM_RX` 互相非法 call/send/recv 后合法收发 | 待收/待答非法操作 `STATE`、`INVALID`/`LIMIT` 保持待答阶段并可换合法回复；回复成功后回到待收；客户端非法 send/recv `STATE` 且合法调用成功；流角色拒绝后合法数据完整到达且未提交被拒数据 | 通过（`Arguments.RoleSequences` 4 ms）；服务端先收 A、再收 B，客户端仅收到各自回复，哨兵不变；见 [green.log](green.log) |
| `M+1` 合法缓冲本地拒绝 | 分配并填充合法 `M+1`（4 MiB + 1）字节缓冲；`STREAM_TX` 发送、`RPC_CLIENT` call（0 预算）、`RPC_SERVER` 待答发送返回 `LIMIT`；其余角色/阶段携带 `M+1` 返回 `STATE`；随后合法发送/调用 | `LIMIT`/`STATE` 均在本地判定且零预算立即返回；被拒 `M+1` 不提交；待答 `LIMIT` 保持待答并可发送合法回复；之后合法帧/请求是服务端或接收端收到的唯一数据 | 通过（`Arguments.Limit` 3 ms）；服务端首发即合法请求 `05 00 06`，待答 `M+1` 后合法回复 `61 00 62 63` 到达；见 [green.log](green.log) |
| 零容量/相等/少 1/更大/空帧 | 流接收与 RPC 请求/回复表驱动：载荷 5 字节与 0 字节，容量 0、4（少 1）、5（相等）、8（更大）组合；缓冲预填哨兵 | 载荷长度不超过容量返回 `OK` 并复制完整载荷、尾部哨兵不变；容量不足返回 `TOO_SMALL`、报告完整所需长度、整条已消费（随后立即接收 `TIMEOUT`）、缓冲全哨兵不变；零容量空帧 `OK` 长度 0 | 通过（`Arguments.Capacity` 2 ms）；流 6 例与 RPC 6 例服务端接收及客户端回复全部符合；见 [green.log](green.log) |
| 需重建阶段错误与后续合法重建 | 预热 PONG 后请求 A 以 100 ms 预算等待被服务端暂扣的回复 → `TIMEOUT`（需重建）；随后非法 send/recv、空请求 call、`M+1` call；再放行迟到回复并调用 B | 需重建句柄上非法操作返回 `STATE`/`INVALID`/`LIMIT`，长度槽清零、缓冲哨兵不变；合法 B 调用重建 REQ 并仅收到 B 的回复，迟到 A 回复被隔离；服务端依次只收 A、B | 通过（`Arguments.RebuildPhase` 109 ms）；B 回复 `42 00 4F 4B`，服务端晚答 `LATE` 未串包；见 [green.log](green.log) |
| `失效仅可关` 状态 | 公开单帧 API 与源码审计（`invalidateChannel`、`releaseSocket`、角色/阶段守卫、`closeChannel`） | 公开 API 能确定性到达时验证“仅 close 可用”；不能确定性到达时如实说明并留待故障注入/独立对端任务 | `invalidateChannel` 以 `closeFailure` 零 LINGER 释放 socket 并置 `INVALID`，三个操作入口对 `INVALID`/其他角色返回 `STATE`，`closeChannel` 释放无 socket 句柄并清槽；公开单帧 API 无故障注入时无法确定性到达 `INVALID`（`PROTOCOL` 需多帧对端、REP 回复 `TIMEOUT` 需注入 `EAGAIN`、重建失败需注入），未伪造覆盖，留待 T013/T014/T016；见 [inspect.log](inspect.log) |
| 红灯/负对照 | 先审计确认 T007–T009 已实现所需 M1/M2 守卫，未破坏正确实现制造假红；未修改树基线运行 `check_case T010`；再在 `/tmp/ibcs-t010-negctl` 临时副本做三组负对照并构建运行 `ctest -V -R '^T010$'` | 基线按预期通过；每组负对照仅产生行为断言失败（非依赖/路径/框架错误）且被矩阵检出；临时副本删除、产品源码不变 | 基线 `check_case_exit=0`；A 移除 `*actualLen = 0U` 后 6/6 失败；B 将 `M+1` 上限检查提前到阶段守卫前导致 `Arguments.Limit` 1/6 失败（收到 `LIMIT` 而非 `STATE`）；C 放宽 `recvMessage` 阶段守卫后 `Guard`/`RoleSequences` 2/6 失败；三组编译 `build_exit=0`、`mutation_*_ctest_exit=8`；见 [red.log](red.log) |
| 回归与验证入口 | `check_case T010`、重复 20 次、`regress_host`、`./scripts/verify.sh`、`./scripts/verify.sh --self-test`、`nm`/`readelf`/编译命令检查 | 退出码 0；10 个 CTest 全过；导出恰五个 C 符号 | `check_case` 0（`Arguments.*` 6 个通过）；重复 20 次通过；`regress_host` 10/10；`verify.sh` 退出码 0（26 个源码文件、9 个代码块、10 个 CTest 全部执行）；自测 50/50；`export_count=5`、`product_source_diff_exit=0`；见 [green.log](green.log)、[verify.log](verify.log)、[self-test.log](self-test.log)、[inspect.log](inspect.log) |

## 说明与边界

- T010 是参数与后置条件矩阵任务。经逐项核对 03 §2–§4、§7 与 06 §5.2/§5.3/§6.2/§12，T007–T009 已实现 M1 空句柄、必填长度槽、非零长度空数据指针检查及长度槽先清零，M2 角色/阶段守卫先于网络操作、长度上限本地检查与阶段转换；本项未发现需要修改 `src/api.cpp`/`src/channel.cpp` 的真实缺口，产品源码与基准提交一致（`product_source_diff_exit=0`）。
- 负对照在 `/tmp/ibcs-t010-negctl` 临时副本执行，三组变异均仅改变一份源码且编译链接成功；验证后删除临时副本，工作区产品源码未改。该方式遵循实施计划执行约定 #2（已有行为先核实负对照能检出错误，不破坏正确实现制造失败）；`red.log` 同时保留未修改树基线通过记录与负对照失败记录。
- `Arguments.RoleSequences`、`Arguments.Limit`、`Arguments.Capacity`、`Arguments.RebuildPhase` 中服务端/对端分属独立线程，经互斥量与条件变量同步打开、迟答释放、客户端完成与收尾关闭，无固定睡眠；`RebuildPhase` 的 100 ms 为已提交请求等待回复的超时预算。所有输出缓冲预填 `0xA5` 哨兵并逐项检查失败不写数据；`M+1` 用例使用合法分配的 4 MiB + 1 向量，不依赖越界读或已释放指针。
- `失效仅可关` 的 `INVALID` 阶段只在 `PROTOCOL`/`IO`/`NOMEM`、待答 REP 发送超时或客户端重建失败时进入；这些路径需要故障注入（T014/T016）或独立多帧对端（T013），公开单帧 API 无法在 T010 中确定性触发。本项未伪造该用例，而是通过源码审计核对失效后仅 `close` 可用（调用入口对 `INVALID` 返回 `STATE`，`closeChannel` 清槽）并明确留待后续任务。
- 测试夹具使用标准库线程与同步原语，产品库未新增线程、公开接口、配置或动态分配；公开头、版本脚本、设计、需求与追溯矩阵未修改。所有结果仅为主机预验证，不替代 V-19 双板门禁。

## 结论

- T010 主机预验证通过：`Arguments.*` 6 个 GTest 与 CTest `T010` 覆盖 M1 指针/长度槽/空句柄守卫与长度槽清零、四角色非法 call/send/recv `STATE` 与错误后合法操作证明阶段保持、合法 `M+1` 缓冲本地 `LIMIT`/`STATE` 优先级与不提交、待答 `LIMIT` 保持阶段、零容量/少 1/相等/更大/空帧表驱动及整条消费、需重建阶段错误后合法重建与迟到应答隔离；三组负对照证明矩阵能检出缺失长度槽清零、阶段/上限顺序错误与放宽阶段守卫，且未修改产品源码。
- 本证据仅覆盖 V-10/V-12/V-17 中参数与后置条件矩阵的主机预验证部分；`PROTOCOL`/`IO`/`NOMEM` 故障注入、独立对端多帧与 `失效仅可关` 确定性到达、业务场景与双板实测未在本项执行。`docs/requirements/03-verification.md` 中 V-10、V-12、V-17 保持“未执行”，未修改追溯矩阵。
